#include "ns_ext.hpp"

#include <cstdio>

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
