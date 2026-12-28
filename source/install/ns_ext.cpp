#include "ns_ext.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>

namespace {

Service g_nsAppManSrv;

Service* getAppMan() {
    if (hosversionBefore(3, 0, 0)) {
        return nsGetServiceSession_ApplicationManagerInterface();
    }
    if (!serviceIsActive(&g_nsAppManSrv)) {
        nsExtInitialize();
    }
    return &g_nsAppManSrv;
}

} // namespace

Result nsExtInitialize(void) {
    if (hosversionBefore(3, 0, 0)) {
        return 0;
    }
    if (serviceIsActive(&g_nsAppManSrv)) {
        return 0;
    }
    return serviceDispatch(
        nsGetServiceSession_GetterInterface(),
        7996,
        .out_num_objects = 1,
        .out_objects = &g_nsAppManSrv
    );
}

void nsExtExit(void) {
    if (hosversionAtLeast(3, 0, 0)) {
        serviceClose(&g_nsAppManSrv);
    }
}

Result nsExtCountApplicationContentMeta(u64 titleId, u32* countOut) {
    return serviceDispatchInOut(
        getAppMan(),
        600,
        titleId,
        *countOut
    );
}

Result nsExtListApplicationRecordContentMeta(u64 offset, u64 titleId, ContentStorageRecord* outBuf, size_t outBufSize, u32* entriesReadOut) {
    const struct {
        u64 offset;
        u64 title_id;
    } in = { offset, titleId };

    return serviceDispatchInOut(
        getAppMan(),
        17,
        in,
        *entriesReadOut,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
        .buffers = { { outBuf, outBufSize } }
    );
}

Result nsExtDeleteApplicationRecord(u64 titleId) {
    return serviceDispatchIn(
        getAppMan(),
        27,
        titleId
    );
}

Result nsExtPushApplicationRecord(u64 titleId, u8 lastModifiedEvent, const ContentStorageRecord* records, u32 count) {
    const struct {
        u8 last_modified_event;
        u8 pad[7];
        u64 title_id;
    } in = { lastModifiedEvent, {0}, titleId };

    return serviceDispatchIn(
        getAppMan(),
        16,
        in,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { records, static_cast<size_t>(count) * sizeof(ContentStorageRecord) } }
    );
}

std::unordered_set<std::string> nsExtGetInstalledAppIds() {
    std::unordered_set<std::string> out;
    NsApplicationRecord batch[64]{};
    s32 offset = 0;
    s32 outCount = 0;

    while (R_SUCCEEDED(nsListApplicationRecord(batch, 64, offset, &outCount)) && outCount > 0) {
        for (s32 i = 0; i < outCount; ++i) {
            char buf[20]{};
            std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(batch[i].application_id));
            out.emplace(buf);
        }
        offset += outCount;
        if (outCount < 64) break;
    }
    return out;
}

std::vector<NcmContentMetaKey> nsExtGetInstalledMetasForApp(u64 baseTitleId) {
    std::vector<NcmContentMetaKey> out;
    u32 count = 0;
    if (R_FAILED(nsExtCountApplicationContentMeta(baseTitleId, &count)) || count == 0 || count > 512) {
        return out;
    }

    std::vector<ContentStorageRecord> records(count);
    u32 readCount = 0;
    if (R_SUCCEEDED(nsExtListApplicationRecordContentMeta(0, baseTitleId, records.data(), records.size() * sizeof(ContentStorageRecord), &readCount))) {
        out.reserve(readCount);
        for (u32 i = 0; i < readCount; ++i) {
            out.push_back(records[i].meta_record);
        }
    }
    return out;
}

Result nsExtDeleteApplicationCompletely(u64 titleId) {
    u32 count = 0;
    if (R_SUCCEEDED(nsExtCountApplicationContentMeta(titleId, &count)) && count > 0 && count <= 512) {
        std::vector<ContentStorageRecord> records(count);
        u32 readCount = 0;
        if (R_SUCCEEDED(nsExtListApplicationRecordContentMeta(0, titleId, records.data(), records.size() * sizeof(ContentStorageRecord), &readCount))) {
            for (u32 i = 0; i < readCount; ++i) {
                NcmStorageId sid = static_cast<NcmStorageId>(records[i].storage_id);
                if (sid != NcmStorageId_SdCard && sid != NcmStorageId_BuiltInUser) {
                    continue;
                }

                NcmContentMetaDatabase metaDb{};
                NcmContentStorage storage{};
                if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&metaDb, sid))) {
                    if (R_SUCCEEDED(ncmOpenContentStorage(&storage, sid))) {
                        std::vector<NcmContentInfo> infos(64);
                        s32 written = 0;
                        if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&metaDb, &written, infos.data(), static_cast<s32>(infos.size()), &records[i].meta_record, 0)) && written > 0) {
                            for (s32 j = 0; j < written; ++j) {
                                ncmContentStorageDelete(&storage, &infos[j].content_id);
                            }
                        }
                        ncmContentStorageClose(&storage);
                    }
                    ncmContentMetaDatabaseRemove(&metaDb, &records[i].meta_record);
                    ncmContentMetaDatabaseCommit(&metaDb);
                    ncmContentMetaDatabaseClose(&metaDb);
                }
            }
        }
    }

    return nsExtDeleteApplicationRecord(titleId);
}

Result nsExtGetApplicationOccupiedSize(u64 titleId, u64* totalBytesOut) {
    if (totalBytesOut) *totalBytesOut = 0;

    u32 count = 0;
    Result rc = nsExtCountApplicationContentMeta(titleId, &count);
    if (R_FAILED(rc) || count == 0 || count > 512) {
        return rc;
    }

    std::vector<ContentStorageRecord> records(count);
    u32 readCount = 0;
    rc = nsExtListApplicationRecordContentMeta(0, titleId, records.data(), records.size() * sizeof(ContentStorageRecord), &readCount);
    if (R_FAILED(rc)) return rc;

    u64 sum = 0;
    for (u32 i = 0; i < readCount; ++i) {
        NcmStorageId sid = static_cast<NcmStorageId>(records[i].storage_id);
        if (sid != NcmStorageId_SdCard && sid != NcmStorageId_BuiltInUser) {
            continue;
        }
        NcmContentMetaDatabase metaDb{};
        if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&metaDb, sid))) {
            std::vector<NcmContentInfo> infos(64);
            s32 written = 0;
            if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&metaDb, &written, infos.data(), static_cast<s32>(infos.size()), &records[i].meta_record, 0)) && written > 0) {
                for (s32 j = 0; j < written; ++j) {
                    u64 csz = 0;
                    ncmContentInfoSizeToU64(&infos[j], &csz);
                    sum += csz;
                }
            }
            ncmContentMetaDatabaseClose(&metaDb);
        }
    }

    if (totalBytesOut) *totalBytesOut = sum;
    return 0;
}

std::vector<InstalledTitleInfo> nsExtListInstalledTitles() {
    std::vector<InstalledTitleInfo> out;
    auto ctrl = std::make_unique<NsApplicationControlData>();
    NsApplicationRecord batch[64]{};
    s32 offset = 0;
    s32 outCount = 0;

    while (R_SUCCEEDED(nsListApplicationRecord(batch, 64, offset, &outCount)) && outCount > 0) {
        for (s32 i = 0; i < outCount; ++i) {
            u64 tid = batch[i].application_id;
            char hexBuf[20]{};
            std::snprintf(hexBuf, sizeof(hexBuf), "%016llx", static_cast<unsigned long long>(tid));

            std::string titleName = hexBuf;
            u64 actualSize = 0;
            if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, tid, ctrl.get(), sizeof(NsApplicationControlData), &actualSize))) {
                NacpLanguageEntry* langEntry = nullptr;
                if (R_SUCCEEDED(nacpGetLanguageEntry(&ctrl->nacp, &langEntry)) && langEntry && langEntry->name[0] != '\0') {
                    titleName = langEntry->name;
                }
            }

            u64 occupied = 0;
            nsExtGetApplicationOccupiedSize(tid, &occupied);

            out.push_back({tid, hexBuf, std::move(titleName), occupied});
        }
        offset += outCount;
        if (outCount < 64) break;
    }

    std::sort(out.begin(), out.end(), [](const InstalledTitleInfo& a, const InstalledTitleInfo& b) {
        size_t n = std::min(a.name.size(), b.name.size());
        for (size_t i = 0; i < n; ++i) {
            unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a.name[i])));
            unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b.name[i])));
            if (ca != cb) return ca < cb;
        }
        return a.name.size() < b.name.size();
    });

    return out;
}
