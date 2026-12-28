#include "ns_ext.hpp"

Result nsExtCountApplicationContentMeta(u64 titleId, u32* countOut) {
    return serviceDispatchInOut(
        nsGetServiceSession_ApplicationManagerInterface(),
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
        nsGetServiceSession_ApplicationManagerInterface(),
        17,
        in,
        *entriesReadOut,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
        .buffers = { { outBuf, outBufSize } }
    );
}

Result nsExtDeleteApplicationRecord(u64 titleId) {
    return serviceDispatchIn(
        nsGetServiceSession_ApplicationManagerInterface(),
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
        nsGetServiceSession_ApplicationManagerInterface(),
        16,
        in,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { records, static_cast<size_t>(count) * sizeof(ContentStorageRecord) } }
    );
}
