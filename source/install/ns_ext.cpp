#include "ns_ext.hpp"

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
