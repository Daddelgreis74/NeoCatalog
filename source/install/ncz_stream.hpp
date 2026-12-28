#pragma once

#include "container.hpp"
#include "http_source.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <switch.h>

class NczInstaller {
public:
    static bool installNczEntry(
        HttpSource& src,
        const ContainerEntry& entry,
        NcmContentStorage* storage,
        const NcmContentId* contentId,
        const NcmPlaceHolderId* placeholderId,
        const std::function<void(uint64_t deltaCompressedBytes)>& onProgress,
        std::atomic<bool>& cancelFlag,
        std::string& errOut
    );
};
