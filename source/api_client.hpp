#pragma once

#include "config.hpp"
#include "models.hpp"

#include <atomic>
#include <string>
#include <vector>

class ApiClient {
public:
    static CatalogPage fetchCatalog(
        const AppConfig& cfg,
        int page,
        int limit,
        const std::string& search,
        const std::string& category,
        const std::string& sortBy,
        const std::string& sortOrder
    );

    static bool fetchGameDetails(
        const AppConfig& cfg,
        const std::string& titleId,
        GameDetails& out,
        std::string& errorOut
    );

    static bool fetchTaxonomy(
        const AppConfig& cfg,
        std::vector<std::string>& categoriesOut,
        std::string& errorOut
    );

    static bool testConnection(
        const AppConfig& cfg,
        int& totalGamesOut,
        std::string& errorOut
    );

    static std::string downloadCoverToCache(
        const AppConfig& cfg,
        const std::string& iconRelPath,
        const std::string& titleId
    );

    static bool downloadGameFile(
        const AppConfig& cfg,
        const std::string& dbKey,
        const std::string& fileName,
        DownloadState& state,
        std::atomic<bool>& cancelFlag
    );
};
