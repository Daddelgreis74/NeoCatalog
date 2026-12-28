#include "installer.hpp"
#include "container.hpp"
#include "es_service.hpp"
#include "http_source.hpp"
#include "ncz_stream.hpp"
#include "ns_ext.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <curl/curl.h>
#include <vector>

namespace {

#pragma pack(push, 1)
struct PackagedContentMetaHeader {
    uint64_t titleId;
    uint32_t version;
    uint8_t type;
    uint8_t reserved1;
    uint16_t extendedHeaderSize;
    uint16_t contentCount;
    uint16_t contentMetaCount;
    uint8_t attributes;
    uint8_t storageId;
    uint16_t padding;
    uint32_t requiredDownloadSystemVersion;
    uint32_t reserved2;
};

struct PackagedContentInfo {
    uint8_t hash[32];
    NcmContentInfo contentInfo;
};
#pragma pack(pop)

static_assert(sizeof(PackagedContentMetaHeader) == 32, "PackagedContentMetaHeader must be 32 bytes");
static_assert(sizeof(PackagedContentInfo) == 56, "PackagedContentInfo must be 56 bytes");

std::string hexResult(Result rc) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(rc));
    return std::string(buf);
}

std::string toLower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string contentIdToHex(const NcmContentId& id) {
    char buf[33]{};
    for (int i = 0; i < 16; ++i) {
        std::snprintf(buf + i * 2, 3, "%02x", id.c[i]);
    }
    return std::string(buf);
}

bool hexToContentId(const std::string& hex, NcmContentId& out) {
    if (hex.size() < 32) return false;
    for (int i = 0; i < 16; ++i) {
        unsigned int byteVal = 0;
        if (std::sscanf(hex.c_str() + i * 2, "%2x", &byteVal) != 1) return false;
        out.c[i] = static_cast<u8>(byteVal);
    }
    return true;
}

std::string urlEncodeStr(const std::string& value) {
    CURL* curl = curl_easy_init();
    if (!curl) return value;
    char* esc = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.size()));
    std::string out = esc ? std::string(esc) : value;
    if (esc) curl_free(esc);
    curl_easy_cleanup(curl);
    return out;
}

void updateStage(DownloadState& state, const std::string& stageText) {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.destPath = stageText;
}

void setFailure(DownloadState& state, std::atomic<bool>& cancelFlag, const std::string& msg) {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.active = false;
    state.finished = true;
    state.success = false;
    if (cancelFlag.load()) {
        state.cancelled = true;
        state.errorMessage.clear();
    } else {
        state.errorMessage = msg;
    }
}

bool readCnmtFromContentStorage(
    NcmContentStorage* storage,
    const NcmContentId* cnmtNcaId,
    std::vector<uint8_t>& cnmtBytesOut,
    std::string& errOut
) {
    char contentPath[FS_MAX_PATH]{};
    Result rc = ncmContentStorageGetPath(storage, contentPath, sizeof(contentPath), cnmtNcaId);
    if (R_FAILED(rc)) {
        errOut = "ncmContentStorageGetPath failed: " + hexResult(rc);
        return false;
    }

    FsFileSystem cnmtFs{};
    rc = fsOpenFileSystemWithId(&cnmtFs, 0, FsFileSystemType_ContentMeta, contentPath, FsContentAttributes_All);
    if (R_FAILED(rc)) {
        errOut = "fsOpenFileSystemWithId(ContentMeta) failed: " + hexResult(rc);
        return false;
    }

    char dirPath[FS_MAX_PATH]{};
    std::snprintf(dirPath, sizeof(dirPath), "/");

    FsDir dir{};
    rc = fsFsOpenDirectory(&cnmtFs, dirPath, FsDirOpenMode_ReadFiles, &dir);
    if (R_FAILED(rc)) {
        fsFsClose(&cnmtFs);
        errOut = "fsFsOpenDirectory(cnmt) failed: " + hexResult(rc);
        return false;
    }

    char cnmtPath[FS_MAX_PATH]{};
    FsDirectoryEntry dirEntry{};
    s64 entriesRead = 0;
    while (R_SUCCEEDED(fsDirRead(&dir, &entriesRead, 1, &dirEntry)) && entriesRead > 0) {
        std::string name(dirEntry.name);
        if (endsWith(toLower(name), ".cnmt")) {
            std::snprintf(cnmtPath, sizeof(cnmtPath), "/%s", dirEntry.name);
            break;
        }
    }
    fsDirClose(&dir);

    if (cnmtPath[0] == '\0') {
        fsFsClose(&cnmtFs);
        errOut = "No .cnmt file found inside meta NCA";
        return false;
    }

    FsFile file{};
    rc = fsFsOpenFile(&cnmtFs, cnmtPath, FsOpenMode_Read, &file);
    if (R_FAILED(rc)) {
        fsFsClose(&cnmtFs);
        errOut = "fsFsOpenFile(.cnmt) failed: " + hexResult(rc);
        return false;
    }

    s64 fileSize = 0;
    rc = fsFileGetSize(&file, &fileSize);
    if (R_FAILED(rc) || fileSize < static_cast<s64>(sizeof(PackagedContentMetaHeader))) {
        fsFileClose(&file);
        fsFsClose(&cnmtFs);
        errOut = "Invalid .cnmt file size";
        return false;
    }

    cnmtBytesOut.resize(static_cast<size_t>(fileSize));
    u64 bytesRead = 0;
    rc = fsFileRead(&file, 0, cnmtBytesOut.data(), static_cast<u64>(fileSize), FsReadOption_None, &bytesRead);
    fsFileClose(&file);
    fsFsClose(&cnmtFs);

    if (R_FAILED(rc) || bytesRead != static_cast<u64>(fileSize)) {
        errOut = "fsFileRead(.cnmt) failed: " + hexResult(rc);
        return false;
    }
    return true;
}

bool installSingleNca(
    HttpSource& src,
    const ContainerEntry& entry,
    const NcmContentId& ncaId,
    bool isNcz,
    NcmContentStorage* storage,
    const std::function<void(uint64_t deltaBytes)>& onProgress,
    std::atomic<bool>& cancelFlag,
    std::string& errOut
) {
    bool hasNca = false;
    Result rc = ncmContentStorageHas(storage, &hasNca, &ncaId);
    if (R_SUCCEEDED(rc) && hasNca) {
        if (onProgress) onProgress(entry.size);
        return true;
    }

    NcmPlaceHolderId phId{};
    rc = ncmContentStorageGeneratePlaceHolderId(storage, &phId);
    if (R_FAILED(rc)) {
        errOut = "ncmContentStorageGeneratePlaceHolderId failed: " + hexResult(rc);
        return false;
    }

    // Clean any stale placeholder just in case
    ncmContentStorageDeletePlaceHolder(storage, &phId);

    bool ok = false;
    if (isNcz) {
        ok = NczInstaller::installNczEntry(src, entry, storage, &ncaId, &phId, onProgress, cancelFlag, errOut);
    } else {
        rc = ncmContentStorageCreatePlaceHolder(storage, &ncaId, &phId, static_cast<s64>(entry.size));
        if (R_FAILED(rc)) {
            errOut = "ncmContentStorageCreatePlaceHolder failed: " + hexResult(rc);
            return false;
        }

        uint64_t writeOffset = 0;
        std::vector<uint8_t> writeBuf;
        constexpr size_t FLUSH_SZ = 1024 * 1024;
        writeBuf.reserve(FLUSH_SZ);

        auto flushBuf = [&](std::string& cbErr) -> bool {
            if (writeBuf.empty()) return true;
            Result wrc = ncmContentStorageWritePlaceHolder(storage, &phId, writeOffset, writeBuf.data(), writeBuf.size());
            if (R_FAILED(wrc)) {
                cbErr = "ncmContentStorageWritePlaceHolder failed: " + hexResult(wrc);
                return false;
            }
            writeOffset += writeBuf.size();
            writeBuf.clear();
            return true;
        };

        ok = src.streamRange(
            entry.offset,
            entry.size,
            [&](const uint8_t* data, size_t len, std::string& cbErr) -> bool {
                if (onProgress) onProgress(len);
                size_t pos = 0;
                while (pos < len) {
                    size_t take = std::min(FLUSH_SZ - writeBuf.size(), len - pos);
                    writeBuf.insert(writeBuf.end(), data + pos, data + pos + take);
                    pos += take;
                    if (writeBuf.size() == FLUSH_SZ) {
                        if (!flushBuf(cbErr)) return false;
                    }
                }
                return true;
            },
            cancelFlag,
            errOut
        );

        if (ok) {
            ok = flushBuf(errOut);
        }
    }

    if (!ok) {
        ncmContentStorageDeletePlaceHolder(storage, &phId);
        return false;
    }

    rc = ncmContentStorageRegister(storage, &ncaId, &phId);
    ncmContentStorageDeletePlaceHolder(storage, &phId);
    if (R_FAILED(rc)) {
        errOut = "ncmContentStorageRegister failed: " + hexResult(rc);
        return false;
    }
    return true;
}

bool pushMetaAndAppRecord(
    NcmStorageId storageId,
    NcmContentMetaDatabase* metaDb,
    const std::vector<uint8_t>& cnmtBytes,
    const NcmContentId& cnmtNcaId,
    uint64_t cnmtNcaSize,
    std::string& errOut
) {
    if (cnmtBytes.size() < sizeof(PackagedContentMetaHeader)) {
        errOut = "CNMT too small";
        return false;
    }

    PackagedContentMetaHeader pkgHdr{};
    std::memcpy(&pkgHdr, cnmtBytes.data(), sizeof(pkgHdr));

    size_t extOffset = sizeof(PackagedContentMetaHeader);
    size_t infosOffset = extOffset + pkgHdr.extendedHeaderSize;
    size_t expectedSize = infosOffset + static_cast<size_t>(pkgHdr.contentCount) * sizeof(PackagedContentInfo);
    if (cnmtBytes.size() < expectedSize) {
        errOut = "CNMT truncated";
        return false;
    }

    std::vector<NcmContentInfo> installedInfos;
    installedInfos.reserve(pkgHdr.contentCount + 1);
    for (uint16_t i = 0; i < pkgHdr.contentCount; ++i) {
        PackagedContentInfo pci{};
        std::memcpy(&pci, cnmtBytes.data() + infosOffset + i * sizeof(PackagedContentInfo), sizeof(pci));
        if (pci.contentInfo.content_type == NcmContentType_DeltaFragment) {
            continue;
        }
        installedInfos.push_back(pci.contentInfo);
    }

    // Include the Meta (.cnmt.nca) itself
    NcmContentInfo metaContentInfo{};
    metaContentInfo.content_id = cnmtNcaId;
    ncmU64ToContentInfoSize(cnmtNcaSize, &metaContentInfo);
    metaContentInfo.content_type = NcmContentType_Meta;
    metaContentInfo.id_offset = 0;
    installedInfos.push_back(metaContentInfo);

    // Build NcmContentMetaHeader + extended header + NcmContentInfo[]
    std::vector<uint8_t> dbPayload;
    dbPayload.resize(sizeof(NcmContentMetaHeader) + pkgHdr.extendedHeaderSize + installedInfos.size() * sizeof(NcmContentInfo));

    NcmContentMetaHeader dbHdr{};
    dbHdr.extended_header_size = pkgHdr.extendedHeaderSize;
    dbHdr.content_count = static_cast<u16>(installedInfos.size());
    dbHdr.content_meta_count = pkgHdr.contentMetaCount;
    dbHdr.attributes = pkgHdr.attributes;
    dbHdr.storage_id = static_cast<u8>(storageId);
    std::memcpy(dbPayload.data(), &dbHdr, sizeof(dbHdr));

    if (pkgHdr.extendedHeaderSize > 0) {
        std::memcpy(dbPayload.data() + sizeof(dbHdr), cnmtBytes.data() + extOffset, pkgHdr.extendedHeaderSize);
    }
    if (!installedInfos.empty()) {
        std::memcpy(
            dbPayload.data() + sizeof(dbHdr) + pkgHdr.extendedHeaderSize,
            installedInfos.data(),
            installedInfos.size() * sizeof(NcmContentInfo)
        );
    }

    NcmContentMetaKey metaKey{};
    metaKey.id = pkgHdr.titleId;
    metaKey.version = pkgHdr.version;
    metaKey.type = pkgHdr.type;
    metaKey.install_type = NcmContentInstallType_Full;

    Result rc = ncmContentMetaDatabaseSet(metaDb, &metaKey, dbPayload.data(), dbPayload.size());
    if (R_FAILED(rc)) {
        errOut = "ncmContentMetaDatabaseSet failed: " + hexResult(rc);
        return false;
    }

    rc = ncmContentMetaDatabaseCommit(metaDb);
    if (R_FAILED(rc)) {
        errOut = "ncmContentMetaDatabaseCommit failed: " + hexResult(rc);
        return false;
    }

    // Determine Base Application ID for NS Application Record
    u64 baseAppId = pkgHdr.titleId;
    if (pkgHdr.type == NcmContentMetaType_Patch || pkgHdr.type == NcmContentMetaType_AddOnContent) {
        if (pkgHdr.extendedHeaderSize >= sizeof(u64)) {
            std::memcpy(&baseAppId, cnmtBytes.data() + extOffset, sizeof(u64));
        } else {
            baseAppId = (pkgHdr.titleId & 0xFFFFFFFFFFFFE000ULL);
        }
    }

    u32 existingCount = 0;
    nsExtCountApplicationContentMeta(baseAppId, &existingCount);

    std::vector<ContentStorageRecord> records;
    if (existingCount > 0 && existingCount < 512) {
        records.resize(existingCount);
        u32 readCount = 0;
        if (R_SUCCEEDED(nsExtListApplicationRecordContentMeta(0, baseAppId, records.data(), records.size() * sizeof(ContentStorageRecord), &readCount))) {
            records.resize(readCount);
        } else {
            records.clear();
        }
    }

    bool replaced = false;
    for (auto& rec : records) {
        if (rec.meta_record.id == metaKey.id && rec.meta_record.type == metaKey.type) {
            rec.meta_record = metaKey;
            rec.storage_id = static_cast<u8>(storageId);
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        ContentStorageRecord newRec{};
        newRec.meta_record = metaKey;
        newRec.storage_id = static_cast<u8>(storageId);
        records.push_back(newRec);
    }

    if (existingCount > 0) {
        nsExtDeleteApplicationRecord(baseAppId);
    }

    rc = nsExtPushApplicationRecord(baseAppId, 0x03, records.data(), static_cast<u32>(records.size()));
    if (R_FAILED(rc)) {
        errOut = "nsExtPushApplicationRecord failed: " + hexResult(rc);
        return false;
    }
    return true;
}

} // namespace

bool TitleInstaller::installFromUrl(
    const AppConfig& cfg,
    const std::string& dbKey,
    const std::string& fileName,
    NcmStorageId storageId,
    DownloadState& state,
    std::atomic<bool>& cancelFlag
) {
    std::string targetLabel = (storageId == NcmStorageId_BuiltInUser) ? "NAND" : "SD-Karte";
    updateStage(state, targetLabel + " • Parse Container...");

    std::string url = cfg.serverUrl + "/api/download/" + urlEncodeStr(dbKey);
    HttpSource src(cfg, url);

    std::string lowerName = toLower(fileName);
    std::vector<ContainerEntry> entries;
    std::string err;

    bool parsed = endsWith(lowerName, ".xci")
        ? parseXciSecureHfs0(src, entries, err)
        : parsePfs0(src, 0, entries, err);

    if (!parsed) {
        setFailure(state, cancelFlag, err);
        return false;
    }

    // Calculate total compressed bytes across all NCA/NCZ entries for progress bar
    uint64_t totalCompressedBytes = 0;
    std::vector<const ContainerEntry*> cnmtEntries;
    std::vector<const ContainerEntry*> ticketEntries;
    std::vector<const ContainerEntry*> certEntries;

    for (const auto& e : entries) {
        std::string el = toLower(e.name);
        if (endsWith(el, ".cnmt.nca") || endsWith(el, ".cnmt.ncz")) {
            cnmtEntries.push_back(&e);
            totalCompressedBytes += e.size;
        } else if (endsWith(el, ".nca") || endsWith(el, ".ncz")) {
            totalCompressedBytes += e.size;
        } else if (endsWith(el, ".tik")) {
            ticketEntries.push_back(&e);
        } else if (endsWith(el, ".cert")) {
            certEntries.push_back(&e);
        }
    }

    if (cnmtEntries.empty()) {
        setFailure(state, cancelFlag, "No .cnmt.nca metadata found in package");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (totalCompressedBytes > 0) state.totalBytes = totalCompressedBytes;
    }

    // 1. Import tickets if present
    if (!ticketEntries.empty() && !certEntries.empty()) {
        updateStage(state, targetLabel + " • Import Ticket...");
        for (const auto* tik : ticketEntries) {
            std::string tikBase = tik->name.substr(0, tik->name.size() - 4);
            const ContainerEntry* matchedCert = certEntries[0];
            for (const auto* cert : certEntries) {
                if (cert->name.substr(0, cert->name.size() - 5) == tikBase) {
                    matchedCert = cert;
                    break;
                }
            }
            if (tik->size > 0 && tik->size <= 64 * 1024 && matchedCert->size > 0 && matchedCert->size <= 64 * 1024) {
                std::vector<uint8_t> tikBuf(tik->size);
                std::vector<uint8_t> certBuf(matchedCert->size);
                std::string tErr;
                if (src.readExact(tik->offset, tikBuf.data(), tikBuf.size(), tErr) &&
                    src.readExact(matchedCert->offset, certBuf.data(), certBuf.size(), tErr)) {
                    esImportTicket(tikBuf.data(), tikBuf.size(), certBuf.data(), certBuf.size());
                }
            }
        }
    }

    // 2. Open NCM ContentStorage & ContentMetaDatabase
    NcmContentStorage storage{};
    Result rc = ncmOpenContentStorage(&storage, storageId);
    if (R_FAILED(rc)) {
        setFailure(state, cancelFlag, "ncmOpenContentStorage failed: " + hexResult(rc));
        return false;
    }

    NcmContentMetaDatabase metaDb{};
    rc = ncmOpenContentMetaDatabase(&metaDb, storageId);
    if (R_FAILED(rc)) {
        ncmContentStorageClose(&storage);
        setFailure(state, cancelFlag, "ncmOpenContentMetaDatabase failed: " + hexResult(rc));
        return false;
    }

    auto startClock = std::chrono::steady_clock::now();
    auto lastUiClock = startClock;
    uint64_t bytesProcessed = 0;
    uint64_t lastUiBytes = 0;
    double smoothedSpeed = 0.0;

    auto onProgress = [&](uint64_t delta) {
        bytesProcessed += delta;
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - lastUiClock).count();
        if (dt >= 0.25) {
            double inst = static_cast<double>(bytesProcessed - lastUiBytes) / dt;
            smoothedSpeed = (smoothedSpeed <= 0.0) ? inst : (smoothedSpeed * 0.7 + inst * 0.3);
            lastUiClock = now;
            lastUiBytes = bytesProcessed;

            std::lock_guard<std::mutex> lock(state.mutex);
            state.downloadedBytes = bytesProcessed;
            state.speedBytesPerSec = smoothedSpeed;
        }
    };

    // 3. Install each CNMT and its referenced NCAs
    bool allOk = true;
    for (size_t ci = 0; ci < cnmtEntries.size(); ++ci) {
        const ContainerEntry* cnmtEntry = cnmtEntries[ci];
        NcmContentId cnmtId{};
        if (!hexToContentId(cnmtEntry->name, cnmtId)) {
            err = "Invalid CNMT filename (expected hex ID): " + cnmtEntry->name;
            allOk = false;
            break;
        }
        bool cnmtIsNcz = endsWith(toLower(cnmtEntry->name), ".ncz");
        updateStage(state, targetLabel + " • Meta " + std::to_string(ci + 1) + "/" + std::to_string(cnmtEntries.size()));

        if (!installSingleNca(src, *cnmtEntry, cnmtId, cnmtIsNcz, &storage, onProgress, cancelFlag, err)) {
            allOk = false;
            break;
        }

        std::vector<uint8_t> cnmtBytes;
        if (!readCnmtFromContentStorage(&storage, &cnmtId, cnmtBytes, err)) {
            allOk = false;
            break;
        }

        PackagedContentMetaHeader pkgHdr{};
        std::memcpy(&pkgHdr, cnmtBytes.data(), sizeof(pkgHdr));
        size_t infosOffset = sizeof(PackagedContentMetaHeader) + pkgHdr.extendedHeaderSize;

        for (uint16_t i = 0; i < pkgHdr.contentCount; ++i) {
            if (cancelFlag.load()) {
                allOk = false;
                break;
            }
            PackagedContentInfo pci{};
            std::memcpy(&pci, cnmtBytes.data() + infosOffset + i * sizeof(PackagedContentInfo), sizeof(pci));
            if (pci.contentInfo.content_type == NcmContentType_DeltaFragment) {
                continue;
            }

            std::string hexId = contentIdToHex(pci.contentInfo.content_id);
            const ContainerEntry* targetEntry = nullptr;
            bool isNcz = false;
            for (const auto& e : entries) {
                std::string el = toLower(e.name);
                if (el == hexId + ".nca") {
                    targetEntry = &e;
                    isNcz = false;
                    break;
                }
                if (el == hexId + ".ncz") {
                    targetEntry = &e;
                    isNcz = true;
                    break;
                }
            }

            if (!targetEntry) {
                err = "Missing content NCA in package: " + hexId;
                allOk = false;
                break;
            }

            updateStage(state, targetLabel + " • NCA " + std::to_string(i + 1) + "/" + std::to_string(pkgHdr.contentCount) +
                        " (" + targetEntry->name.substr(0, 12) + "...)");
            if (!installSingleNca(src, *targetEntry, pci.contentInfo.content_id, isNcz, &storage, onProgress, cancelFlag, err)) {
                allOk = false;
                break;
            }
        }
        if (!allOk) break;

        s64 cnmtActualSize = 0;
        if (R_FAILED(ncmContentStorageGetSizeFromContentId(&storage, &cnmtActualSize, &cnmtId)) || cnmtActualSize <= 0) {
            cnmtActualSize = static_cast<s64>(cnmtEntry->size);
        }

        updateStage(state, targetLabel + " • Registriere Titel...");
        if (!pushMetaAndAppRecord(storageId, &metaDb, cnmtBytes, cnmtId, static_cast<uint64_t>(cnmtActualSize), err)) {
            allOk = false;
            break;
        }
    }

    ncmContentMetaDatabaseClose(&metaDb);
    ncmContentStorageClose(&storage);

    if (!allOk) {
        setFailure(state, cancelFlag, err);
        return false;
    }

    std::lock_guard<std::mutex> lock(state.mutex);
    state.active = false;
    state.finished = true;
    state.success = true;
    state.downloadedBytes = state.totalBytes;
    state.destPath = targetLabel + " • Fertig!";
    return true;
}
