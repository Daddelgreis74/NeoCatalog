#pragma once

#include "config.hpp"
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
#include <vector>

class AppUI {
public:
    AppUI(SDL_Renderer* renderer, AppConfig cfg);
    ~AppUI();

    bool initFonts();
    void run();

private:
    enum class Screen {
        Catalog,
        Detail,
        Settings
    };

    enum class SortMode {
        ReleaseDesc = 0,
        TitleAsc,
        SizeDesc,
        RatingDesc
    };

    struct CoverReady {
        std::string titleId;
        std::string localPath;
    };

    SDL_Renderer* renderer_ = nullptr;
    AppConfig cfg_;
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
    SortMode sortMode_ = SortMode::ReleaseDesc;
    bool loadingCatalog_ = false;

    // Filter modal
    bool showFilterModal_ = false;
    std::vector<std::string> filterCategories_;
    int selectedFilterIdx_ = 0;

    // Detail state
    GameDetails details_;
    int selectedFileIdx_ = 0;
    bool loadingDetails_ = false;
    std::string detailError_;

    // Settings state
    AppConfig editCfg_;
    int selectedSetting_ = 0;
    std::string settingsBanner_;
    bool settingsBannerOk_ = true;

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
    std::string sortByParam() const;
    std::string sortOrderParam() const;
    std::string sortLabel() const;

    void loadCatalogPage(int page);
    void openGameDetails(const std::string& titleId);
    void openFilterModal();
    void startDownload(const GameFile& file);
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
    void handleDetailInput(u64 kDown, u64 dirPress);
    void handleSettingsInput(u64 kDown, u64 dirPress);
    void handleDownloadInput(u64 kDown);

    void render();
    void renderHeader();
    void renderFooter(const std::string& hints);
    void renderCatalog();
    void renderFilterModal();
    void renderDetail();
    void renderSettings();
    void renderDownloadModal();

    void drawRect(int x, int y, int w, int h, SDL_Color c);
    void drawRectOutline(int x, int y, int w, int h, SDL_Color c, int thickness = 2);
    void drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int maxWidth = 0);
    int drawWrappedText(TTF_Font* font, const std::string& text, int x, int y, int maxWidth, int maxLines, SDL_Color color);
    std::string truncateText(TTF_Font* font, const std::string& text, int maxWidth);
};
