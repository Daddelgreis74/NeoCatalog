#pragma once

#include "../config.hpp"
#include "../models.hpp"

#include <atomic>
#include <string>
#include <switch.h>

class TitleInstaller {
public:
    static bool installFromUrl(
        const AppConfig& cfg,
        const std::string& dbKey,
        const std::string& fileName,
        NcmStorageId storageId,
        DownloadState& state,
        std::atomic<bool>& cancelFlag
    );
};
