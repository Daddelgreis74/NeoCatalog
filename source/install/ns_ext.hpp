#pragma once

#include <cstddef>
#include <string>
#include <switch.h>
#include <unordered_set>
#include <vector>

struct ContentStorageRecord {
    NcmContentMetaKey meta_record;
    u8 storage_id;
    u8 padding[7];
};

static_assert(sizeof(ContentStorageRecord) == 24, "ContentStorageRecord must be 24 bytes");

Result nsExtInitialize(void);
void nsExtExit(void);

Result nsExtCountApplicationContentMeta(u64 titleId, u32* countOut);
Result nsExtListApplicationRecordContentMeta(u64 offset, u64 titleId, ContentStorageRecord* outBuf, size_t outBufSize, u32* entriesReadOut);
Result nsExtDeleteApplicationRecord(u64 titleId);
Result nsExtPushApplicationRecord(u64 titleId, u8 lastModifiedEvent, const ContentStorageRecord* records, u32 count);

struct InstalledTitleInfo {
    uint64_t titleId = 0;
    std::string titleIdHex;
    std::string name;
    uint64_t occupiedBytes = 0;
};

Result nsExtDeleteApplicationCompletely(u64 titleId);
Result nsExtGetApplicationOccupiedSize(u64 titleId, u64* totalBytesOut);
std::unordered_set<std::string> nsExtGetInstalledAppIds();
std::vector<NcmContentMetaKey> nsExtGetInstalledMetasForApp(u64 baseTitleId);
std::vector<InstalledTitleInfo> nsExtListInstalledTitles();
