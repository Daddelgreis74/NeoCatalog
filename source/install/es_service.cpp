#include "es_service.hpp"

namespace {
Service g_esSrv;
}

Result esInitialize(void) {
    if (serviceIsActive(&g_esSrv)) {
        return 0;
    }
    return smGetService(&g_esSrv, "es");
}

void esExit(void) {
    serviceClose(&g_esSrv);
}

Result esImportTicket(const void* tikBuf, size_t tikSize, const void* certBuf, size_t certSize) {
    if (!serviceIsActive(&g_esSrv)) {
        Result rc = esInitialize();
        if (R_FAILED(rc)) return rc;
    }

    return serviceDispatch(
        &g_esSrv,
        1,
        .buffer_attrs = {
            SfBufferAttr_HipcMapAlias | SfBufferAttr_In,
            SfBufferAttr_HipcMapAlias | SfBufferAttr_In
        },
        .buffers = {
            { tikBuf, tikSize },
            { certBuf, certSize }
        }
    );
}
