#include "ncz_stream.hpp"

#include <algorithm>
#include <cstring>
#include <mbedtls/aes.h>
#include <vector>
#include <zstd.h>

namespace {

constexpr uint64_t NCA_HEADER_SIZE = 0x4000;

#pragma pack(push, 1)
struct NczSection {
    uint64_t offset;
    uint64_t size;
    uint64_t cryptoType;
    uint64_t padding1;
    uint8_t cryptoKey[16];
    uint8_t cryptoCounter[16];
};

struct NczBlockHeader {
    char magic[8]; // "NCZBLOCK"
    uint8_t version;
    uint8_t type;
    uint8_t unused;
    uint8_t blockSizeExponent;
    uint32_t numberOfBlocks;
    uint64_t decompressedSize;
};
#pragma pack(pop)

static_assert(sizeof(NczSection) == 64, "NczSection must be 64 bytes");
static_assert(sizeof(NczBlockHeader) == 24, "NczBlockHeader must be 24 bytes");

void encryptSectionSlice(
    const NczSection& sec,
    uint64_t ncaOffset,
    uint8_t* data,
    size_t len
) {
    if (sec.cryptoType != 3 && sec.cryptoType != 4) {
        return;
    }

    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, sec.cryptoKey, 128);

    uint8_t iv[16]{};
    std::memcpy(iv, sec.cryptoCounter, 8);
    uint64_t blockCounter = ncaOffset >> 4;
    for (int i = 0; i < 8; ++i) {
        iv[15 - i] = static_cast<uint8_t>((blockCounter >> (i * 8)) & 0xFF);
    }

    size_t ncOff = static_cast<size_t>(ncaOffset & 0x0F);
    uint8_t streamBlock[16]{};
    if (ncOff != 0) {
        // Initialize streamBlock for the partial first 16-byte AES-CTR block
        uint8_t zeros[16]{};
        mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, iv, streamBlock);
        (void)zeros;
        // Advance iv for next block when mbedtls increments it
        for (int i = 15; i >= 0; --i) {
            if (++iv[i] != 0) break;
        }
    }

    mbedtls_aes_crypt_ctr(&aes, len, &ncOff, iv, streamBlock, data, data);
    mbedtls_aes_free(&aes);
}

class NcaWritePipeline {
public:
    NcaWritePipeline(
        NcmContentStorage* storage,
        const NcmPlaceHolderId* placeholderId,
        std::vector<NczSection> sections
    ) : storage_(storage), placeholderId_(placeholderId), sections_(std::move(sections)) {
        buffer_.reserve(BUFFER_CAP);
    }

    bool writeHeader(const uint8_t* hdr, size_t size, std::string& errOut) {
        Result rc = ncmContentStorageWritePlaceHolder(storage_, placeholderId_, 0, hdr, size);
        if (R_FAILED(rc)) {
            errOut = "ncmContentStorageWritePlaceHolder(header) failed: 0x" + toHex(rc);
            return false;
        }
        ncaOffset_ = size;
        return true;
    }

    bool pushDecompressed(const uint8_t* data, size_t len, std::string& errOut) {
        size_t pos = 0;
        while (pos < len) {
            size_t space = BUFFER_CAP - buffer_.size();
            size_t take = std::min(space, len - pos);
            buffer_.insert(buffer_.end(), data + pos, data + pos + take);
            pos += take;
            if (buffer_.size() == BUFFER_CAP) {
                if (!flush(errOut)) return false;
            }
        }
        return true;
    }

    bool flush(std::string& errOut) {
        if (buffer_.empty()) return true;

        // Re-encrypt any overlapping sections
        uint64_t bufStart = ncaOffset_;
        uint64_t bufEnd = bufStart + buffer_.size();
        for (const auto& sec : sections_) {
            uint64_t secStart = sec.offset;
            uint64_t secEnd = sec.offset + sec.size;
            if (bufEnd <= secStart || bufStart >= secEnd) continue;

            uint64_t ovStart = std::max(bufStart, secStart);
            uint64_t ovEnd = std::min(bufEnd, secEnd);
            size_t localOff = static_cast<size_t>(ovStart - bufStart);
            size_t ovLen = static_cast<size_t>(ovEnd - ovStart);
            encryptSectionSlice(sec, ovStart, buffer_.data() + localOff, ovLen);
        }

        Result rc = ncmContentStorageWritePlaceHolder(storage_, placeholderId_, ncaOffset_, buffer_.data(), buffer_.size());
        if (R_FAILED(rc)) {
            errOut = "ncmContentStorageWritePlaceHolder failed: 0x" + toHex(rc);
            return false;
        }
        ncaOffset_ += buffer_.size();
        buffer_.clear();
        return true;
    }

    uint64_t bytesWritten() const { return ncaOffset_; }

private:
    static constexpr size_t BUFFER_CAP = 1024 * 1024; // 1 MiB chunks
    NcmContentStorage* storage_;
    const NcmPlaceHolderId* placeholderId_;
    std::vector<NczSection> sections_;
    std::vector<uint8_t> buffer_;
    uint64_t ncaOffset_ = 0;

    static std::string toHex(Result rc) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%08X", static_cast<unsigned int>(rc));
        return std::string(buf);
    }
};

} // namespace

bool NczInstaller::installNczEntry(
    HttpSource& src,
    const ContainerEntry& entry,
    NcmContentStorage* storage,
    const NcmContentId* contentId,
    const NcmPlaceHolderId* placeholderId,
    const std::function<void(uint64_t deltaCompressedBytes)>& onProgress,
    std::atomic<bool>& cancelFlag,
    std::string& errOut
) {
    if (entry.size < NCA_HEADER_SIZE + 16) {
        errOut = "NCZ entry too small";
        return false;
    }

    std::vector<uint8_t> ncaHeader(NCA_HEADER_SIZE);
    if (!src.readExact(entry.offset, ncaHeader.data(), NCA_HEADER_SIZE, errOut)) {
        return false;
    }
    if (onProgress) onProgress(NCA_HEADER_SIZE);

    struct {
        char magic[8];
        uint64_t sectionCount;
    } sectHdr{};
    uint64_t cursor = entry.offset + NCA_HEADER_SIZE;
    if (!src.readExact(cursor, &sectHdr, sizeof(sectHdr), errOut)) {
        return false;
    }
    cursor += sizeof(sectHdr);
    if (std::memcmp(sectHdr.magic, "NCZSECTN", 8) != 0 || sectHdr.sectionCount > 1024) {
        errOut = "Invalid NCZSECTN header";
        return false;
    }

    std::vector<NczSection> sections(static_cast<size_t>(sectHdr.sectionCount));
    if (sectHdr.sectionCount > 0) {
        size_t bytes = static_cast<size_t>(sectHdr.sectionCount) * sizeof(NczSection);
        if (!src.readExact(cursor, sections.data(), bytes, errOut)) {
            return false;
        }
        cursor += bytes;
    }

    uint64_t totalNcaSize = NCA_HEADER_SIZE;
    for (const auto& sec : sections) {
        totalNcaSize = std::max(totalNcaSize, sec.offset + sec.size);
    }

    Result rc = ncmContentStorageCreatePlaceHolder(storage, contentId, placeholderId, static_cast<s64>(totalNcaSize));
    if (R_FAILED(rc)) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(rc));
        errOut = std::string("ncmContentStorageCreatePlaceHolder failed: ") + buf;
        return false;
    }

    NcaWritePipeline pipeline(storage, placeholderId, std::move(sections));
    if (!pipeline.writeHeader(ncaHeader.data(), NCA_HEADER_SIZE, errOut)) {
        return false;
    }

    uint64_t remaining = (entry.offset + entry.size > cursor) ? (entry.offset + entry.size - cursor) : 0;
    if (remaining == 0) {
        return true;
    }

    // Check for optional NCZBLOCK header
    bool isBlock = false;
    NczBlockHeader blockHdr{};
    if (remaining >= sizeof(NczBlockHeader)) {
        if (!src.readExact(cursor, &blockHdr, sizeof(blockHdr), errOut)) {
            return false;
        }
        if (std::memcmp(blockHdr.magic, "NCZBLOCK", 8) == 0) {
            isBlock = true;
            cursor += sizeof(NczBlockHeader);
            remaining -= sizeof(NczBlockHeader);
        }
    }

    if (isBlock) {
        if (blockHdr.blockSizeExponent < 14 || blockHdr.blockSizeExponent > 30 || blockHdr.numberOfBlocks == 0) {
            errOut = "Invalid NCZBLOCK parameters";
            return false;
        }
        size_t blockSizesBytes = static_cast<size_t>(blockHdr.numberOfBlocks) * sizeof(uint32_t);
        std::vector<uint32_t> blockSizes(blockHdr.numberOfBlocks);
        if (!src.readExact(cursor, blockSizes.data(), blockSizesBytes, errOut)) {
            return false;
        }
        cursor += blockSizesBytes;

        size_t maxBlockSize = static_cast<size_t>(1ULL << blockHdr.blockSizeExponent);
        std::vector<uint8_t> compBuf;
        std::vector<uint8_t> decompBuf(maxBlockSize);
        uint64_t decompSoFar = 0;

        for (uint32_t i = 0; i < blockHdr.numberOfBlocks; ++i) {
            if (cancelFlag.load()) {
                errOut = "Cancelled";
                return false;
            }
            uint32_t cSize = blockSizes[i];
            compBuf.resize(cSize);
            if (!src.readExact(cursor, compBuf.data(), cSize, errOut)) {
                return false;
            }
            cursor += cSize;
            if (onProgress) onProgress(cSize);

            uint64_t remainingDecomp = (blockHdr.decompressedSize > decompSoFar)
                ? (blockHdr.decompressedSize - decompSoFar)
                : 0;
            size_t expectedBlockSize = static_cast<size_t>(std::min<uint64_t>(maxBlockSize, remainingDecomp));

            if (cSize == expectedBlockSize || cSize >= maxBlockSize) {
                // Incompressible block stored uncompressed (raw) in NCZBLOCK
                if (!pipeline.pushDecompressed(compBuf.data(), cSize, errOut)) {
                    return false;
                }
                decompSoFar += cSize;
            } else {
                size_t dRes = ZSTD_decompress(decompBuf.data(), maxBlockSize, compBuf.data(), cSize);
                if (ZSTD_isError(dRes)) {
                    errOut = std::string("ZSTD block error: ") + ZSTD_getErrorName(dRes);
                    return false;
                }
                if (!pipeline.pushDecompressed(decompBuf.data(), dRes, errOut)) {
                    return false;
                }
                decompSoFar += dRes;
            }
        }
        return pipeline.flush(errOut);
    }

    // Solid Zstd stream
    ZSTD_DStream* dstream = ZSTD_createDStream();
    if (!dstream) {
        errOut = "ZSTD_createDStream failed";
        return false;
    }
    ZSTD_initDStream(dstream);

    std::vector<uint8_t> outBuf(ZSTD_DStreamOutSize());
    bool ok = src.streamRange(
        cursor,
        remaining,
        [&](const uint8_t* chunk, size_t len, std::string& cbErr) -> bool {
            if (onProgress) onProgress(len);
            ZSTD_inBuffer input{chunk, len, 0};
            while (input.pos < input.size) {
                ZSTD_outBuffer output{outBuf.data(), outBuf.size(), 0};
                size_t ret = ZSTD_decompressStream(dstream, &output, &input);
                if (ZSTD_isError(ret)) {
                    cbErr = std::string("ZSTD stream error: ") + ZSTD_getErrorName(ret);
                    return false;
                }
                if (output.pos > 0) {
                    if (!pipeline.pushDecompressed(outBuf.data(), output.pos, cbErr)) {
                        return false;
                    }
                }
            }
            return true;
        },
        cancelFlag,
        errOut
    );

    ZSTD_freeDStream(dstream);
    if (!ok) return false;
    return pipeline.flush(errOut);
}
