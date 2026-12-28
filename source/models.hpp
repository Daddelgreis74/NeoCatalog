#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct GameFile {
    std::string dbKey;
    std::string titleId;
    std::string fileName;
    uint64_t fileSize = 0;
    std::string type; // "Base", "Update", "DLC"
    std::string version;
    std::string nestedPath;
};

struct GameSummary {
    std::string titleId;
    std::string title;
    std::string publisher;
    std::string releaseDate;
    std::string descriptionEn;
    std::string descriptionDe;
    std::string icon;
    std::vector<std::string> categories;
    std::vector<std::string> languages;
    uint64_t baseSize = 0;
    uint64_t totalSize = 0;
    double ratingAvg = 0.0;
    int ratingCount = 0;
    int updatesCount = 0;
    int dlcsCount = 0;
};

struct GameDetails {
    GameSummary summary;
    std::string players;
    std::vector<GameFile> files;
};

struct CatalogPage {
    std::vector<GameSummary> items;
    int total = 0;
    int totalGamesInLibrary = 0;
    uint64_t totalLibrarySizeBytes = 0;
    int page = 1;
    int limit = 8;
    int totalPages = 1;
    bool keysMissing = false;
    std::vector<std::string> availableCategories;
    std::vector<std::string> availableLanguages;
    std::string error;
};

struct DownloadState {
    std::mutex mutex;
    bool active = false;
    bool finished = false;
    bool success = false;
    bool cancelled = false;
    std::string fileName;
    std::string destPath;
    uint64_t downloadedBytes = 0;
    uint64_t totalBytes = 0;
    double speedBytesPerSec = 0.0;
    std::string errorMessage;
};

struct UpdateInfo {
    bool available = false;
    std::string currentVersion;
    std::string latestVersion;
    std::string downloadUrl;
    std::string releaseNotes;
    uint64_t assetSize = 0;
    std::string error;
};
