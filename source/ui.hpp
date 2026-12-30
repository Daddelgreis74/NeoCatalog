#pragma once

#include "config.hpp"
#include "install/ns_ext.hpp"
#include "models.hpp"

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <atomic>
#include <map>
#include <mutex>
#include <queue>
#include <string>
#include <switch.h>
#include <thread>
#include <unordered_set>
#include <vector>

#ifndef APP_VERSION_STR
#define APP_VERSION_STR "1.1.0"
#endif

class AppUI {
public:
    AppUI(SDL_Renderer* renderer, AppConfig cfg, std::string nroPath);
    ~AppUI();

    bool initFonts();
    void run();

private:
    enum class Screen {
        Catalog,
        Detail,
        Settings,
        FileManager
    };

    struct FsEntry {
        std::string name;
        bool isDir = false;
        uint64_t size = 0;
    };

    struct CoverReady {
        std::string titleId;
        std::string localPath;
    };

    SDL_Renderer* renderer_ = nullptr;
    AppConfig cfg_;
    std::string nroPath_;
    PadState pad_{};

    TTF_Font* fontTitle_ = nullptr;
    TTF_Font* fontHeading_ = nullptr;
    TTF_Font* fontBody_ = nullptr;
    TTF_Font* fontSmall_ = nullptr;

    Screen screen_ = Screen::Catalog;
    bool quit_ = false;

    // Catalog state
    CatalogPage catalog_;
    int currentPage_ = 1;
    int selectedCard_ = 0;
    std::string searchQuery_;
    std::string activeCategory_;
    std::string activeLanguage_;
    std::string sortBy_ = "release_date";
    std::string sortOrder_ = "desc";
    bool loadingCatalog_ = false;

    // Filter modal (Categories & Languages)
    bool showFilterModal_ = false;
    int filterTab_ = 0; // 0 = Categories, 1 = Languages
    std::vector<std::string> filterCategories_;
    std::vector<std::string> filterLanguages_;
    int selectedFilterIdx_ = 0;

    // Sort modal
    bool showSortModal_ = false;
    int selectedSortIdx_ = 0;

    // Detail state
    GameDetails details_;
    int selectedFileIdx_ = 0;
    bool loadingDetails_ = false;
    std::string detailError_;
    std::unordered_set<std::string> installedTitleIds_;
    std::vector<NcmContentMetaKey> detailInstalledMetas_;
    uint64_t freeSdBytes_ = 0;
    uint64_t freeNandBytes_ = 0;
    uint64_t totalSdBytes_ = 0;
    uint64_t totalNandBytes_ = 0;
    std::string netStatusText_ = "Offline";
    uint64_t lastStatusRefreshMs_ = 0;

    // File Manager state
    enum class ClipboardOp {
        None,
        Copy,
        Cut
    };

    int fmTab_ = 0; // 0 = SD Card, 1 = Installed Titles
    std::string fmPath_ = "sdmc:/";
    std::vector<FsEntry> fmEntries_;
    int fmSelectedIdx_ = 0;
    bool fmConfirmDelete_ = false;
    bool fmShowActions_ = false;
    int fmActionIdx_ = 0;
    ClipboardOp fmClipOp_ = ClipboardOp::None;
    std::string fmClipPath_;
    std::string fmClipName_;
    std::vector<InstalledTitleInfo> fmTitles_;
    int fmTitleIdx_ = 0;
    bool fmConfirmUninstall_ = false;
    std::string fmStatusMsg_;

    // Settings & Self-Update state
    AppConfig editCfg_;
    int selectedSetting_ = 0;
    std::string settingsBanner_;
    bool settingsBannerOk_ = true;
    std::string linkedUser_;
    bool showUpdateModal_ = false;
    UpdateInfo updateInfo_;
    bool isSelfUpdateDownload_ = false;
    bool isTitleInstall_ = false;

    // Download state
    DownloadState downloadState_;
    std::atomic<bool> downloadCancel_{false};
    std::thread downloadThread_;
    bool showDownloadModal_ = false;

    // Cover cache & background loader
    std::map<std::string, SDL_Texture*> coverTextures_;
    std::mutex coverMutex_;
    std::queue<std::pair<std::string, std::string>> coverQueue_;
    std::queue<CoverReady> coverReadyQueue_;
    std::atomic<bool> coverWorkerStop_{false};
    std::thread coverWorker_;

    // Input repeat
    uint64_t holdStartMs_ = 0;
    uint64_t lastRepeatMs_ = 0;
    u64 lastHeldDir_ = 0;

    // Helpers
    const char* tr(const char* de, const char* en) const;
    std::string sortLabel() const;
    void refreshInstalledTitles();
    void refreshFreeSpace();
    void refreshNetworkStatus();
    void openFileManager(const std::string& path = "sdmc:/");
    void loadFileManagerDir(const std::string& path);
    void loadInstalledTitlesForFm();
    bool isGameInstalled(const std::string& titleId) const;
    bool isFileInstalled(const GameFile& f) const;

    void loadCatalogPage(int page);
    void openGameDetails(const std::string& titleId);
    void openFilterModal();
    void openSortModal();
    void startDownload(const GameFile& file);
    void startInstall(const GameFile& file);
    void startSelfUpdate();
    void joinDownloadThread();

    void startCoverWorker();
    void stopCoverWorker();
    void queueCoverForGame(const GameSummary& g);
    void pumpReadyCovers();
    void clearTextureCache();

    bool showKeyboard(const std::string& header, const std::string& initial, std::string& out, int maxLen = 256);

    void handleInput();
    void handleCatalogInput(u64 kDown, u64 dirPress);
    void handleFilterInput(u64 kDown, u64 dirPress);
    void handleSortInput(u64 kDown, u64 dirPress);
    void handleDetailInput(u64 kDown, u64 dirPress);
    void handleSettingsInput(u64 kDown, u64 dirPress);
    void handleFileManagerInput(u64 kDown, u64 dirPress);
    void handleUpdateInput(u64 kDown);
    void handleDownloadInput(u64 kDown);

    void render();
    void renderHeader();
    void renderFooter(const std::string& hints);
    void renderCatalog();
    void renderFilterModal();
    void renderSortModal();
    void renderDetail();
    void renderSettings();
    void renderFileManager();
    void renderUpdateModal();
    void renderDownloadModal();

    void drawStorageBar(int x, int y, int w, const std::string& label, uint64_t freeBytes, uint64_t totalBytes);

    void drawRect(int x, int y, int w, int h, SDL_Color c);
    void drawRectOutline(int x, int y, int w, int h, SDL_Color c, int thickness = 2);
    void drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int maxWidth = 0);
    int drawWrappedText(TTF_Font* font, const std::string& text, int x, int y, int maxWidth, int maxLines, SDL_Color color);
    std::string truncateText(TTF_Font* font, const std::string& text, int maxWidth);
};
