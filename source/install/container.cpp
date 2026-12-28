#include "container.hpp"

#include <cstring>

namespace {

#pragma pack(push, 1)
struct Pfs0Header {
    char magic[4];
    uint32_t fileCount;
    uint32_t stringTableSize;
    uint32_t reserved;
};

struct Pfs0FileEntry {
    uint64_t offset;
    uint64_t size;
    uint32_t stringOffset;
    uint32_t reserved;
};

struct Hfs0Header {
    char magic[4];
    uint32_t fileCount;
    uint32_t stringTableSize;
    uint32_t reserved;
};

struct Hfs0FileEntry {
    uint64_t offset;
    uint64_t size;
    uint32_t stringOffset;
    uint32_t hashedSize;
    uint64_t reserved;
    uint8_t hash[32];
};
#pragma pack(pop)

bool parseHfs0(
    HttpSource& src,
    uint64_t baseOffset,
    std::vector<ContainerEntry>& entriesOut,
    std::string& errOut
) {
    Hfs0Header hdr{};
    if (!src.readExact(baseOffset, &hdr, sizeof(hdr), errOut)) return false;
    if (std::memcmp(hdr.magic, "HFS0", 4) != 0) {
        errOut = "Invalid HFS0 magic";
        return false;
    }
    if (hdr.fileCount == 0 || hdr.fileCount > 4096 || hdr.stringTableSize > 4 * 1024 * 1024) {
        errOut = "Invalid HFS0 header counts";
        return false;
    }

    size_t entriesBytes = static_cast<size_t>(hdr.fileCount) * sizeof(Hfs0FileEntry);
    std::vector<Hfs0FileEntry> entries(hdr.fileCount);
    if (!src.readExact(baseOffset + sizeof(hdr), entries.data(), entriesBytes, errOut)) return false;

    std::vector<char> strTable(hdr.stringTableSize + 1, '\0');
    if (hdr.stringTableSize > 0) {
        if (!src.readExact(baseOffset + sizeof(hdr) + entriesBytes, strTable.data(), hdr.stringTableSize, errOut)) {
            return false;
        }
    }

    uint64_t dataStart = baseOffset + sizeof(hdr) + entriesBytes + hdr.stringTableSize;
    entriesOut.clear();
    entriesOut.reserve(hdr.fileCount);
    for (const auto& e : entries) {
        if (e.stringOffset >= hdr.stringTableSize) continue;
        std::string name(&strTable[e.stringOffset]);
        entriesOut.push_back({name, dataStart + e.offset, e.size});
    }
    return true;
}

} // namespace

bool parsePfs0(
    HttpSource& src,
    uint64_t baseOffset,
    std::vector<ContainerEntry>& entriesOut,
    std::string& errOut
) {
    Pfs0Header hdr{};
    if (!src.readExact(baseOffset, &hdr, sizeof(hdr), errOut)) return false;
    if (std::memcmp(hdr.magic, "PFS0", 4) != 0) {
        errOut = "Invalid PFS0/NSP magic";
        return false;
    }
    if (hdr.fileCount == 0 || hdr.fileCount > 4096 || hdr.stringTableSize > 4 * 1024 * 1024) {
        errOut = "Invalid PFS0 header counts";
        return false;
    }

    size_t entriesBytes = static_cast<size_t>(hdr.fileCount) * sizeof(Pfs0FileEntry);
    std::vector<Pfs0FileEntry> entries(hdr.fileCount);
    if (!src.readExact(baseOffset + sizeof(hdr), entries.data(), entriesBytes, errOut)) return false;

    std::vector<char> strTable(hdr.stringTableSize + 1, '\0');
    if (hdr.stringTableSize > 0) {
        if (!src.readExact(baseOffset + sizeof(hdr) + entriesBytes, strTable.data(), hdr.stringTableSize, errOut)) {
            return false;
        }
    }

    uint64_t dataStart = baseOffset + sizeof(hdr) + entriesBytes + hdr.stringTableSize;
    entriesOut.clear();
    entriesOut.reserve(hdr.fileCount);
    for (const auto& e : entries) {
        if (e.stringOffset >= hdr.stringTableSize) continue;
        std::string name(&strTable[e.stringOffset]);
        entriesOut.push_back({name, dataStart + e.offset, e.size});
    }
    return true;
}

bool parseXciSecureHfs0(
    HttpSource& src,
    std::vector<ContainerEntry>& entriesOut,
    std::string& errOut
) {
    uint8_t header[0x100]{};
    if (!src.readExact(0x100, header, sizeof(header), errOut)) return false;
    if (std::memcmp(header, "HEAD", 4) != 0) {
        errOut = "Invalid XCI magic";
        return false;
    }

    uint64_t rootHfs0Offset = 0;
    std::memcpy(&rootHfs0Offset, header + 0x30, sizeof(uint64_t));

    std::vector<ContainerEntry> rootPartitions;
    if (!parseHfs0(src, rootHfs0Offset, rootPartitions, errOut)) return false;

    for (const auto& part : rootPartitions) {
        if (part.name == "secure") {
            return parseHfs0(src, part.offset, entriesOut, errOut);
        }
    }

    errOut = "XCI has no 'secure' partition";
    return false;
}
