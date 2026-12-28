#include "ui.hpp"
#include "api_client.hpp"

#include <SDL2/SDL_image.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr int CARDS_PER_PAGE = 8;
constexpr int GRID_COLS = 4;

constexpr SDL_Color COL_BG          = {15, 23, 42, 255};   // #0f172a
constexpr SDL_Color COL_SURFACE     = {30, 41, 59, 255};   // #1e293b
constexpr SDL_Color COL_SURFACE_ALT = {40, 53, 74, 255};
constexpr SDL_Color COL_HEADER      = {11, 17, 32, 255};
constexpr SDL_Color COL_BORDER      = {51, 65, 85, 255};
constexpr SDL_Color COL_ACCENT      = {139, 92, 246, 255}; // #8b5cf6
constexpr SDL_Color COL_ACCENT_SOFT = {99, 102, 241, 255};
constexpr SDL_Color COL_TEXT        = {248, 250, 252, 255};
constexpr SDL_Color COL_MUTED       = {148, 163, 184, 255};
constexpr SDL_Color COL_GREEN       = {16, 185, 129, 255};
constexpr SDL_Color COL_BLUE        = {59, 130, 246, 255};
constexpr SDL_Color COL_AMBER       = {245, 158, 11, 255};
constexpr SDL_Color COL_RED         = {239, 68, 68, 255};
constexpr SDL_Color COL_OVERLAY     = {5, 10, 20, 210};

} // namespace

AppUI::AppUI(SDL_Renderer* renderer, AppConfig cfg)
    : renderer_(renderer), cfg_(std::move(cfg)) {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad_);
    startCoverWorker();
}

AppUI::~AppUI() {
    downloadCancel_.store(true);
    joinDownloadThread();
    stopCoverWorker();
    clearTextureCache();

    if (fontTitle_) TTF_CloseFont(fontTitle_);
    if (fontHeading_) TTF_CloseFont(fontHeading_);
    if (fontBody_) TTF_CloseFont(fontBody_);
    if (fontSmall_) TTF_CloseFont(fontSmall_);
}

bool AppUI::initFonts() {
    PlFontData fontData{};
    Result rc = plGetSharedFontByType(&fontData, PlSharedFontType_Standard);
    if (R_FAILED(rc)) {
        return false;
    }

    auto openSize = [&](int pt) -> TTF_Font* {
        SDL_RWops* rw = SDL_RWFromConstMem(fontData.address, static_cast<int>(fontData.size));
        if (!rw) return nullptr;
        return TTF_OpenFontRW(rw, 1, pt);
    };

    fontTitle_ = openSize(26);
    fontHeading_ = openSize(21);
    fontBody_ = openSize(17);
    fontSmall_ = openSize(14);

    return fontTitle_ && fontHeading_ && fontBody_ && fontSmall_;
}

const char* AppUI::tr(const char* de, const char* en) const {
    return (cfg_.language == "de") ? de : en;
}

std::string AppUI::sortByParam() const {
    switch (sortMode_) {
        case SortMode::TitleAsc: return "title";
        case SortMode::SizeDesc: return "size";
        case SortMode::RatingDesc: return "rating";
        case SortMode::ReleaseDesc:
        default: return "release_date";
    }
}

std::string AppUI::sortOrderParam() const {
    return (sortMode_ == SortMode::TitleAsc) ? "asc" : "desc";
}

std::string AppUI::sortLabel() const {
    switch (sortMode_) {
        case SortMode::TitleAsc: return tr("Titel A-Z", "Title A-Z");
        case SortMode::SizeDesc: return tr("Größe", "Size");
        case SortMode::RatingDesc: return tr("Bewertung", "Rating");
        case SortMode::ReleaseDesc:
        default: return tr("Neueste", "Newest");
    }
}

void AppUI::run() {
    loadCatalogPage(1);

    while (appletMainLoop() && !quit_) {
        pumpReadyCovers();
        handleInput();
        render();
    }
}

void AppUI::loadCatalogPage(int page) {
    loadingCatalog_ = true;
    render();

    CatalogPage next = ApiClient::fetchCatalog(
        cfg_,
        page,
        CARDS_PER_PAGE,
        searchQuery_,
        activeCategory_,
        sortByParam(),
        sortOrderParam()
    );
    catalog_ = std::move(next);
    currentPage_ = catalog_.page;
    selectedCard_ = 0;
    loadingCatalog_ = false;

    for (const auto& g : catalog_.items) {
        queueCoverForGame(g);
    }
}

void AppUI::openGameDetails(const std::string& titleId) {
    loadingDetails_ = true;
    detailError_.clear();
    selectedFileIdx_ = 0;
    screen_ = Screen::Detail;
    render();

    GameDetails d;
    std::string err;
    if (ApiClient::fetchGameDetails(cfg_, titleId, d, err)) {
        details_ = std::move(d);
        queueCoverForGame(details_.summary);
    } else {
        detailError_ = err;
        details_ = GameDetails{};
    }
    loadingDetails_ = false;
}

void AppUI::openFilterModal() {
    filterCategories_.clear();
    filterCategories_.push_back(""); // "All"
    std::vector<std::string> fetched;
    std::string err;
    if (ApiClient::fetchTaxonomy(cfg_, fetched, err) && !fetched.empty()) {
        for (const auto& c : fetched) filterCategories_.push_back(c);
    } else {
        for (const auto& c : catalog_.availableCategories) filterCategories_.push_back(c);
    }

    selectedFilterIdx_ = 0;
    for (size_t i = 0; i < filterCategories_.size(); ++i) {
        if (filterCategories_[i] == activeCategory_) {
            selectedFilterIdx_ = static_cast<int>(i);
            break;
        }
    }
    showFilterModal_ = true;
}

void AppUI::startDownload(const GameFile& file) {
    joinDownloadThread();
    downloadCancel_.store(false);

    {
        std::lock_guard<std::mutex> lock(downloadState_.mutex);
        downloadState_.active = true;
        downloadState_.finished = false;
        downloadState_.success = false;
        downloadState_.cancelled = false;
        downloadState_.fileName = file.fileName;
        downloadState_.destPath.clear();
        downloadState_.downloadedBytes = 0;
        downloadState_.totalBytes = file.fileSize;
        downloadState_.speedBytesPerSec = 0.0;
        downloadState_.errorMessage.clear();
    }

    showDownloadModal_ = true;
    AppConfig cfgCopy = cfg_;
    std::string dbKeyCopy = file.dbKey;
    std::string fileNameCopy = file.fileName;

    downloadThread_ = std::thread([this, cfgCopy, dbKeyCopy, fileNameCopy]() {
        ApiClient::downloadGameFile(cfgCopy, dbKeyCopy, fileNameCopy, downloadState_, downloadCancel_);
    });
}

void AppUI::joinDownloadThread() {
    if (downloadThread_.joinable()) {
        downloadThread_.join();
    }
}

void AppUI::startCoverWorker() {
    coverWorkerStop_.store(false);
    coverWorker_ = std::thread([this]() {
        while (!coverWorkerStop_.load()) {
            std::pair<std::string, std::string> job;
            bool hasJob = false;
            {
                std::lock_guard<std::mutex> lock(coverMutex_);
                if (!coverQueue_.empty()) {
                    job = coverQueue_.front();
                    coverQueue_.pop();
                    hasJob = true;
                }
            }
            if (!hasJob) {
                SDL_Delay(40);
                continue;
            }
            std::string localPath = ApiClient::downloadCoverToCache(cfg_, job.second, job.first);
            if (!localPath.empty()) {
                std::lock_guard<std::mutex> lock(coverMutex_);
                coverReadyQueue_.push({job.first, localPath});
            }
        }
    });
}

void AppUI::stopCoverWorker() {
    coverWorkerStop_.store(true);
    if (coverWorker_.joinable()) {
        coverWorker_.join();
    }
}

void AppUI::queueCoverForGame(const GameSummary& g) {
    if (g.titleId.empty() || g.icon.empty()) return;
    if (coverTextures_.find(g.titleId) != coverTextures_.end()) return;

    std::lock_guard<std::mutex> lock(coverMutex_);
    coverQueue_.push({g.titleId, g.icon});
}

void AppUI::pumpReadyCovers() {
    std::vector<CoverReady> ready;
    {
        std::lock_guard<std::mutex> lock(coverMutex_);
        while (!coverReadyQueue_.empty()) {
            ready.push_back(std::move(coverReadyQueue_.front()));
            coverReadyQueue_.pop();
        }
    }
    for (const auto& item : ready) {
        if (coverTextures_.find(item.titleId) != coverTextures_.end()) continue;
        SDL_Texture* tex = IMG_LoadTexture(renderer_, item.localPath.c_str());
        if (tex) {
            coverTextures_[item.titleId] = tex;
        }
    }
}

void AppUI::clearTextureCache() {
    for (auto& kv : coverTextures_) {
        if (kv.second) SDL_DestroyTexture(kv.second);
    }
    coverTextures_.clear();
}

bool AppUI::showKeyboard(const std::string& header, const std::string& initial, std::string& out, int maxLen) {
    SwkbdConfig kbd;
    Result rc = swkbdCreate(&kbd, 0);
    if (R_FAILED(rc)) return false;

    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, header.c_str());
    swkbdConfigSetInitialText(&kbd, initial.c_str());
    swkbdConfigSetStringLenMax(&kbd, maxLen);

    char buf[512] = {0};
    rc = swkbdShow(&kbd, buf, sizeof(buf));
    swkbdClose(&kbd);

    if (R_SUCCEEDED(rc)) {
        out = std::string(buf);
        return true;
    }
    return false;
}

void AppUI::handleInput() {
    padUpdate(&pad_);
    u64 kDown = padGetButtonsDown(&pad_);
    u64 kHeld = padGetButtons(&pad_);

    const u64 dirMask = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
    u64 dirDown = kDown & dirMask;
    u64 dirHeld = kHeld & dirMask;
    u64 dirPress = dirDown;

    uint64_t now = SDL_GetTicks64();
    if (dirHeld != 0 && dirHeld == lastHeldDir_) {
        if (now - holdStartMs_ > 320 && now - lastRepeatMs_ > 110) {
            dirPress |= dirHeld;
            lastRepeatMs_ = now;
        }
    } else {
        lastHeldDir_ = dirHeld;
        holdStartMs_ = now;
        lastRepeatMs_ = now;
    }

    if (kDown & HidNpadButton_Plus) {
        if (!showDownloadModal_) {
            quit_ = true;
            return;
        }
    }

    if (showDownloadModal_) {
        handleDownloadInput(kDown);
        return;
    }
    if (showFilterModal_) {
        handleFilterInput(kDown, dirPress);
        return;
    }

    switch (screen_) {
        case Screen::Catalog:
            handleCatalogInput(kDown, dirPress);
            break;
        case Screen::Detail:
            handleDetailInput(kDown, dirPress);
            break;
        case Screen::Settings:
            handleSettingsInput(kDown, dirPress);
            break;
    }
}

void AppUI::handleCatalogInput(u64 kDown, u64 dirPress) {
    int count = static_cast<int>(catalog_.items.size());

    if (count > 0) {
        if (dirPress & HidNpadButton_AnyRight) {
            if (selectedCard_ + 1 < count) selectedCard_++;
        } else if (dirPress & HidNpadButton_AnyLeft) {
            if (selectedCard_ > 0) selectedCard_--;
        } else if (dirPress & HidNpadButton_AnyDown) {
            if (selectedCard_ + GRID_COLS < count) selectedCard_ += GRID_COLS;
        } else if (dirPress & HidNpadButton_AnyUp) {
            if (selectedCard_ - GRID_COLS >= 0) selectedCard_ -= GRID_COLS;
        }

        if (kDown & HidNpadButton_A) {
            openGameDetails(catalog_.items[selectedCard_].titleId);
            return;
        }
    }

    if ((kDown & HidNpadButton_R) && currentPage_ < catalog_.totalPages) {
        loadCatalogPage(currentPage_ + 1);
    } else if ((kDown & HidNpadButton_L) && currentPage_ > 1) {
        loadCatalogPage(currentPage_ - 1);
    } else if (kDown & HidNpadButton_Y) {
        std::string query;
        if (showKeyboard(tr("Spiel suchen...", "Search games..."), searchQuery_, query, 128)) {
            searchQuery_ = query;
            loadCatalogPage(1);
        }
    } else if (kDown & HidNpadButton_ZL) {
        if (!searchQuery_.empty() || !activeCategory_.empty()) {
            searchQuery_.clear();
            activeCategory_.clear();
            loadCatalogPage(1);
        } else {
            loadCatalogPage(currentPage_);
        }
    } else if (kDown & HidNpadButton_X) {
        openFilterModal();
    } else if (kDown & HidNpadButton_ZR) {
        int next = (static_cast<int>(sortMode_) + 1) % 4;
        sortMode_ = static_cast<SortMode>(next);
        loadCatalogPage(1);
    } else if (kDown & HidNpadButton_Minus) {
        editCfg_ = cfg_;
        selectedSetting_ = 0;
        settingsBanner_.clear();
        screen_ = Screen::Settings;
    }
}

void AppUI::handleFilterInput(u64 kDown, u64 dirPress) {
    int count = static_cast<int>(filterCategories_.size());
    if (count > 0) {
        if (dirPress & HidNpadButton_AnyDown) {
            selectedFilterIdx_ = (selectedFilterIdx_ + 1) % count;
        } else if (dirPress & HidNpadButton_AnyUp) {
            selectedFilterIdx_ = (selectedFilterIdx_ - 1 + count) % count;
        }
    }

    if (kDown & HidNpadButton_A) {
        if (selectedFilterIdx_ >= 0 && selectedFilterIdx_ < count) {
            activeCategory_ = filterCategories_[selectedFilterIdx_];
        }
        showFilterModal_ = false;
        loadCatalogPage(1);
    } else if (kDown & (HidNpadButton_B | HidNpadButton_X)) {
        showFilterModal_ = false;
    }
}

void AppUI::handleDetailInput(u64 kDown, u64 dirPress) {
    if (kDown & HidNpadButton_B) {
        screen_ = Screen::Catalog;
        return;
    }

    int fileCount = static_cast<int>(details_.files.size());
    if (fileCount > 0) {
        if (dirPress & HidNpadButton_AnyDown) {
            if (selectedFileIdx_ + 1 < fileCount) selectedFileIdx_++;
        } else if (dirPress & HidNpadButton_AnyUp) {
            if (selectedFileIdx_ > 0) selectedFileIdx_--;
        }
        if (kDown & HidNpadButton_A) {
            startDownload(details_.files[selectedFileIdx_]);
        }
    }
}

void AppUI::handleSettingsInput(u64 kDown, u64 dirPress) {
    constexpr int NUM_ROWS = 7;
    if (dirPress & HidNpadButton_AnyDown) {
        selectedSetting_ = (selectedSetting_ + 1) % NUM_ROWS;
    } else if (dirPress & HidNpadButton_AnyUp) {
        selectedSetting_ = (selectedSetting_ - 1 + NUM_ROWS) % NUM_ROWS;
    }

    if (kDown & HidNpadButton_B) {
        screen_ = Screen::Catalog;
        return;
    }

    if (kDown & HidNpadButton_A) {
        switch (selectedSetting_) {
            case 0: {
                std::string url;
                if (showKeyboard(tr("Server-URL eingeben", "Enter Server URL"), editCfg_.serverUrl, url, 256)) {
                    std::string norm = normalizeServerUrl(url);
                    if (!norm.empty()) editCfg_.serverUrl = norm;
                }
                break;
            }
            case 1: {
                std::string dir;
                if (showKeyboard(tr("Download-Ordner", "Download Directory"), editCfg_.downloadDir, dir, 256)) {
                    if (!dir.empty()) editCfg_.downloadDir = dir;
                }
                break;
            }
            case 2:
                editCfg_.language = (editCfg_.language == "de") ? "en" : "de";
                break;
            case 3:
                editCfg_.verifySsl = !editCfg_.verifySsl;
                break;
            case 4: {
                int totalGames = 0;
                std::string err;
                if (ApiClient::testConnection(editCfg_, totalGames, err)) {
                    settingsBannerOk_ = true;
                    settingsBanner_ = std::string(tr("Verbunden! Spiele im Katalog: ", "Connected! Games in catalog: ")) + std::to_string(totalGames);
                } else {
                    settingsBannerOk_ = false;
                    settingsBanner_ = std::string(tr("Fehler: ", "Error: ")) + err;
                }
                break;
            }
            case 5:
                clearCoverCache();
                clearTextureCache();
                settingsBannerOk_ = true;
                settingsBanner_ = tr("Cover-Cache geleert.", "Cover cache cleared.");
                break;
            case 6:
                cfg_ = editCfg_;
                saveConfig(cfg_);
                screen_ = Screen::Catalog;
                loadCatalogPage(1);
                break;
        }
    }
}

void AppUI::handleDownloadInput(u64 kDown) {
    bool isFinished = false;
    {
        std::lock_guard<std::mutex> lock(downloadState_.mutex);
        isFinished = downloadState_.finished;
    }

    if (!isFinished) {
        if (kDown & HidNpadButton_B) {
            downloadCancel_.store(true);
        }
    } else {
        if (kDown & (HidNpadButton_A | HidNpadButton_B)) {
            joinDownloadThread();
            showDownloadModal_ = false;
        }
    }
}

void AppUI::render() {
    SDL_SetRenderDrawColor(renderer_, COL_BG.r, COL_BG.g, COL_BG.b, 255);
    SDL_RenderClear(renderer_);

    renderHeader();

    switch (screen_) {
        case Screen::Catalog:
            renderCatalog();
            break;
        case Screen::Detail:
            renderDetail();
            break;
        case Screen::Settings:
            renderSettings();
            break;
    }

    if (showFilterModal_) {
        renderFilterModal();
    }
    if (showDownloadModal_) {
        renderDownloadModal();
    }

    SDL_RenderPresent(renderer_);
}

void AppUI::renderHeader() {
    drawRect(0, 0, SCREEN_W, 64, COL_HEADER);
    drawRect(0, 63, SCREEN_W, 2, COL_BORDER);

    // Brand badge
    drawRect(24, 14, 36, 36, COL_ACCENT);
    drawText(fontHeading_, "G", 34, 18, COL_TEXT);
    drawText(fontTitle_, "Gamestore", 72, 16, COL_TEXT);

    if (screen_ == Screen::Catalog) {
        std::string info = cfg_.serverUrl;
        if (!searchQuery_.empty()) {
            info += "  |  " + std::string(tr("Suche: ", "Search: ")) + "\"" + searchQuery_ + "\"";
        }
        if (!activeCategory_.empty()) {
            info += "  |  " + activeCategory_;
        }
        info += "  |  " + sortLabel();
        drawText(fontSmall_, truncateText(fontSmall_, info, 680), 250, 23, COL_MUTED);

        char pageBuf[64];
        std::snprintf(pageBuf, sizeof(pageBuf), "%s %d/%d  (%d)",
                      tr("Seite", "Page"), currentPage_, catalog_.totalPages, catalog_.total);
        drawText(fontBody_, pageBuf, SCREEN_W - 230, 21, COL_TEXT);
    } else if (screen_ == Screen::Detail) {
        drawText(fontHeading_, tr("Spieldetails & Downloads", "Game Details & Downloads"), 260, 20, COL_MUTED);
    } else {
        drawText(fontHeading_, tr("Einstellungen", "Settings"), 260, 20, COL_MUTED);
    }
}

void AppUI::renderFooter(const std::string& hints) {
    drawRect(0, SCREEN_H - 48, SCREEN_W, 48, COL_HEADER);
    drawRect(0, SCREEN_H - 48, SCREEN_W, 1, COL_BORDER);
    drawText(fontSmall_, hints, 28, SCREEN_H - 33, COL_MUTED);
}

void AppUI::renderCatalog() {
    if (loadingCatalog_) {
        drawText(fontHeading_, tr("Lade Katalog...", "Loading catalog..."), 520, 330, COL_TEXT);
        renderFooter(tr("[+] Beenden", "[+] Exit"));
        return;
    }

    if (!catalog_.error.empty()) {
        drawRect(180, 200, 920, 240, COL_SURFACE);
        drawRectOutline(180, 200, 920, 240, COL_RED, 2);
        drawText(fontHeading_, tr("Verbindung zum Server fehlgeschlagen", "Failed to connect to server"), 220, 235, COL_RED);
        drawText(fontBody_, catalog_.error, 220, 280, COL_TEXT, 840);
        drawText(fontBody_, std::string("Server: ") + cfg_.serverUrl, 220, 325, COL_MUTED, 840);
        drawText(fontBody_, tr("Drücke [-] für Einstellungen oder [ZL] zum Neuladen.", "Press [-] for Settings or [ZL] to retry."), 220, 375, COL_ACCENT);
        renderFooter(tr("[-] Einstellungen   [ZL] Neu laden   [+] Beenden", "[-] Settings   [ZL] Retry   [+] Exit"));
        return;
    }

    if (catalog_.keysMissing) {
        drawRect(220, 230, 840, 180, COL_SURFACE);
        drawRectOutline(220, 230, 840, 180, COL_AMBER, 2);
        drawText(fontHeading_, tr("prod.keys fehlen auf dem Server", "prod.keys missing on server"), 260, 270, COL_AMBER);
        drawText(fontBody_, tr("Bitte lade zuerst deine prod.keys im Web-Dashboard hoch.", "Please upload your prod.keys in the web dashboard first."), 260, 320, COL_TEXT, 760);
        renderFooter(tr("[-] Einstellungen   [ZL] Neu laden   [+] Beenden", "[-] Settings   [ZL] Retry   [+] Exit"));
        return;
    }

    if (catalog_.items.empty()) {
        drawText(fontHeading_, tr("Keine Spiele gefunden.", "No games found."), 520, 330, COL_MUTED);
        renderFooter(tr("[Y] Suche   [X] Filter   [ZL] Filter zurücksetzen   [-] Einstellungen   [+] Beenden",
                        "[Y] Search   [X] Filter   [ZL] Clear Filter   [-] Settings   [+] Exit"));
        return;
    }

    const int startX = 36;
    const int startY = 82;
    const int cardW = 282;
    const int cardH = 280;
    const int gapX = 24;
    const int gapY = 18;

    for (size_t i = 0; i < catalog_.items.size(); ++i) {
        int col = static_cast<int>(i) % GRID_COLS;
        int row = static_cast<int>(i) / GRID_COLS;
        int x = startX + col * (cardW + gapX);
        int y = startY + row * (cardH + gapY);
        bool selected = (static_cast<int>(i) == selectedCard_);

        drawRect(x, y, cardW, cardH, selected ? COL_SURFACE_ALT : COL_SURFACE);
        drawRectOutline(x, y, cardW, cardH, selected ? COL_ACCENT : COL_BORDER, selected ? 3 : 1);

        // Cover area (square-ish 180x180 centered)
        const int covSize = 168;
        const int covX = x + (cardW - covSize) / 2;
        const int covY = y + 12;
        auto it = coverTextures_.find(catalog_.items[i].titleId);
        if (it != coverTextures_.end() && it->second) {
            SDL_Rect dst{covX, covY, covSize, covSize};
            SDL_RenderCopy(renderer_, it->second, nullptr, &dst);
        } else {
            drawRect(covX, covY, covSize, covSize, COL_HEADER);
            drawText(fontSmall_, "NO COVER", covX + 46, covY + 75, COL_MUTED);
        }

        // Title
        std::string title = truncateText(fontBody_, catalog_.items[i].title, cardW - 24);
        drawText(fontBody_, title, x + 12, y + 190, COL_TEXT);

        // Size & Update/DLC badges
        drawText(fontSmall_, formatBytes(catalog_.items[i].totalSize), x + 12, y + 220, COL_MUTED);

        int bx = x + 12;
        int by = y + 245;
        if (catalog_.items[i].updatesCount > 0) {
            drawRect(bx, by, 68, 22, COL_BLUE);
            drawText(fontSmall_, "UPD x" + std::to_string(catalog_.items[i].updatesCount), bx + 8, by + 2, COL_TEXT);
            bx += 76;
        }
        if (catalog_.items[i].dlcsCount > 0) {
            drawRect(bx, by, 68, 22, COL_AMBER);
            drawText(fontSmall_, "DLC x" + std::to_string(catalog_.items[i].dlcsCount), bx + 8, by + 2, COL_TEXT);
        }
    }

    renderFooter(tr(
        "[A] Details  [Y] Suche  [X] Kategorie  [ZR] Sortieren  [L/R] Seite  [ZL] Reset  [-] Settings  [+] Exit",
        "[A] Details  [Y] Search  [X] Category  [ZR] Sort  [L/R] Page  [ZL] Reset  [-] Settings  [+] Exit"
    ));
}

void AppUI::renderFilterModal() {
    drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
    const int mx = 360;
    const int my = 90;
    const int mw = 560;
    const int mh = 540;
    drawRect(mx, my, mw, mh, COL_SURFACE);
    drawRectOutline(mx, my, mw, mh, COL_ACCENT, 2);

    drawText(fontHeading_, tr("Kategorie wählen", "Select Category"), mx + 24, my + 20, COL_TEXT);

    const int listY = my + 66;
    const int visibleRows = 11;
    int startIdx = 0;
    if (selectedFilterIdx_ >= visibleRows) {
        startIdx = selectedFilterIdx_ - visibleRows + 1;
    }

    for (int r = 0; r < visibleRows && (startIdx + r) < static_cast<int>(filterCategories_.size()); ++r) {
        int idx = startIdx + r;
        int ry = listY + r * 38;
        bool sel = (idx == selectedFilterIdx_);
        if (sel) {
            drawRect(mx + 20, ry, mw - 40, 34, COL_ACCENT);
        }
        std::string label = filterCategories_[idx].empty()
            ? std::string(tr("Alle Kategorien", "All Categories"))
            : filterCategories_[idx];
        drawText(fontBody_, label, mx + 32, ry + 6, COL_TEXT);
    }

    drawText(fontSmall_, tr("[A] Übernehmen   [B] Abbrechen", "[A] Apply   [B] Cancel"), mx + 24, my + mh - 34, COL_MUTED);
}

void AppUI::renderDetail() {
    if (loadingDetails_) {
        drawText(fontHeading_, tr("Lade Spieldetails...", "Loading game details..."), 500, 330, COL_TEXT);
        renderFooter(tr("[B] Zurück", "[B] Back"));
        return;
    }

    if (!detailError_.empty()) {
        drawText(fontHeading_, tr("Fehler beim Laden:", "Failed to load:"), 80, 140, COL_RED);
        drawText(fontBody_, detailError_, 80, 185, COL_TEXT);
        renderFooter(tr("[B] Zurück", "[B] Back"));
        return;
    }

    const auto& s = details_.summary;
    // Left cover
    drawRect(40, 88, 260, 260, COL_SURFACE);
    drawRectOutline(40, 88, 260, 260, COL_BORDER, 2);
    auto it = coverTextures_.find(s.titleId);
    if (it != coverTextures_.end() && it->second) {
        SDL_Rect dst{44, 92, 252, 252};
        SDL_RenderCopy(renderer_, it->second, nullptr, &dst);
    }

    // Metadata on right
    const int rx = 330;
    drawText(fontTitle_, truncateText(fontTitle_, s.title, 900), rx, 88, COL_TEXT);

    std::string meta = s.publisher + "  |  Title ID: " + s.titleId + "  |  " + formatBytes(s.totalSize);
    if (!s.releaseDate.empty()) meta += "  |  " + s.releaseDate;
    drawText(fontSmall_, truncateText(fontSmall_, meta, 900), rx, 128, COL_MUTED);

    std::string cats;
    for (size_t i = 0; i < s.categories.size() && i < 5; ++i) {
        if (i > 0) cats += ", ";
        cats += s.categories[i];
    }
    if (!cats.empty()) {
        drawText(fontSmall_, std::string(tr("Kategorien: ", "Categories: ")) + cats, rx, 154, COL_ACCENT);
    }

    std::string desc = (cfg_.language == "de" && !s.descriptionDe.empty()) ? s.descriptionDe : s.descriptionEn;
    if (desc.empty()) desc = tr("Keine Beschreibung verfügbar.", "No description available.");
    drawWrappedText(fontBody_, desc, rx, 186, 900, 6, COL_TEXT);

    // Files list
    const int listY = 368;
    drawText(fontHeading_, tr("Verfügbare Dateien (mit [A] auf SD herunterladen):", "Available Files (press [A] to download to SD):"), 40, listY, COL_TEXT);

    const int visibleFiles = 5;
    int startIdx = 0;
    if (selectedFileIdx_ >= visibleFiles) {
        startIdx = selectedFileIdx_ - visibleFiles + 1;
    }

    for (int r = 0; r < visibleFiles && (startIdx + r) < static_cast<int>(details_.files.size()); ++r) {
        int idx = startIdx + r;
        const auto& f = details_.files[idx];
        int fy = listY + 38 + r * 50;
        bool sel = (idx == selectedFileIdx_);

        drawRect(40, fy, SCREEN_W - 80, 44, sel ? COL_SURFACE_ALT : COL_SURFACE);
        drawRectOutline(40, fy, SCREEN_W - 80, 44, sel ? COL_ACCENT : COL_BORDER, sel ? 2 : 1);

        SDL_Color badgeCol = COL_GREEN;
        if (f.type == "Update") badgeCol = COL_BLUE;
        else if (f.type == "DLC") badgeCol = COL_AMBER;

        drawRect(52, fy + 9, 86, 26, badgeCol);
        drawText(fontSmall_, f.type, 62, fy + 13, COL_TEXT);

        std::string nameStr = truncateText(fontBody_, f.fileName, 820);
        drawText(fontBody_, nameStr, 154, fy + 11, COL_TEXT);

        std::string rightStr = "v" + f.version + "   " + formatBytes(f.fileSize);
        drawText(fontBody_, rightStr, SCREEN_W - 250, fy + 11, COL_MUTED);
    }

    renderFooter(tr("[A] Datei herunterladen   [B] Zurück zum Katalog   [+] Beenden",
                    "[A] Download file   [B] Back to catalog   [+] Exit"));
}

void AppUI::renderSettings() {
    const int sx = 120;
    const int sw = SCREEN_W - 240;

    struct Row {
        std::string label;
        std::string value;
    };
    std::vector<Row> rows = {
        {tr("Server-URL", "Server URL"), editCfg_.serverUrl},
        {tr("Download-Ordner", "Download Directory"), editCfg_.downloadDir},
        {tr("Sprache", "Language"), (editCfg_.language == "de") ? "Deutsch (de)" : "English (en)"},
        {tr("SSL-Zertifikat prüfen", "Verify SSL Certificate"), editCfg_.verifySsl ? tr("Ein", "On") : tr("Aus", "Off")},
        {tr("Verbindung testen", "Test Connection"), tr("Drücke [A] zum Testen", "Press [A] to test")},
        {tr("Cover-Cache leeren", "Clear Cover Cache"), tr("Drücke [A] zum Leeren", "Press [A] to clear")},
        {tr("Speichern & Neu laden", "Save & Reload"), tr("Drücke [A] zum Speichern", "Press [A] to save")}
    };

    for (size_t i = 0; i < rows.size(); ++i) {
        int ry = 100 + static_cast<int>(i) * 64;
        bool sel = (static_cast<int>(i) == selectedSetting_);
        drawRect(sx, ry, sw, 54, sel ? COL_SURFACE_ALT : COL_SURFACE);
        drawRectOutline(sx, ry, sw, 54, sel ? COL_ACCENT : COL_BORDER, sel ? 2 : 1);
        drawText(fontBody_, rows[i].label, sx + 24, ry + 15, COL_TEXT);
        drawText(fontBody_, truncateText(fontBody_, rows[i].value, 540), sx + 420, ry + 15, sel ? COL_ACCENT : COL_MUTED);
    }

    if (!settingsBanner_.empty()) {
        drawRect(sx, 570, sw, 52, COL_SURFACE);
        drawRectOutline(sx, 570, sw, 52, settingsBannerOk_ ? COL_GREEN : COL_RED, 2);
        drawText(fontBody_, truncateText(fontBody_, settingsBanner_, sw - 40), sx + 20, 585, settingsBannerOk_ ? COL_GREEN : COL_RED);
    }

    renderFooter(tr("[A] Bearbeiten / Ausführen   [B] Abbrechen   [+] Beenden",
                    "[A] Edit / Execute   [B] Cancel   [+] Exit"));
}

void AppUI::renderDownloadModal() {
    drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
    const int mx = 220;
    const int my = 180;
    const int mw = 840;
    const int mh = 340;

    drawRect(mx, my, mw, mh, COL_SURFACE);
    drawRectOutline(mx, my, mw, mh, COL_ACCENT, 2);

    bool active, finished, success, cancelled;
    std::string fileName, destPath, errMsg;
    uint64_t dlBytes, totBytes;
    double speed;
    {
        std::lock_guard<std::mutex> lock(downloadState_.mutex);
        active = downloadState_.active;
        finished = downloadState_.finished;
        success = downloadState_.success;
        cancelled = downloadState_.cancelled;
        fileName = downloadState_.fileName;
        destPath = downloadState_.destPath;
        errMsg = downloadState_.errorMessage;
        dlBytes = downloadState_.downloadedBytes;
        totBytes = downloadState_.totalBytes;
        speed = downloadState_.speedBytesPerSec;
    }

    std::string title = tr("Download läuft...", "Downloading...");
    SDL_Color titleCol = COL_TEXT;
    if (finished) {
        if (success) {
            title = tr("Download abgeschlossen!", "Download complete!");
            titleCol = COL_GREEN;
        } else if (cancelled) {
            title = tr("Download abgebrochen.", "Download cancelled.");
            titleCol = COL_AMBER;
        } else {
            title = tr("Download fehlgeschlagen", "Download failed");
            titleCol = COL_RED;
        }
    }

    drawText(fontTitle_, title, mx + 32, my + 28, titleCol);
    drawText(fontBody_, truncateText(fontBody_, fileName, mw - 64), mx + 32, my + 78, COL_TEXT);
    drawText(fontSmall_, truncateText(fontSmall_, destPath, mw - 64), mx + 32, my + 108, COL_MUTED);

    // Progress bar
    const int bx = mx + 32;
    const int by = my + 155;
    const int bw = mw - 64;
    const int bh = 28;
    drawRect(bx, by, bw, bh, COL_HEADER);
    drawRectOutline(bx, by, bw, bh, COL_BORDER, 1);

    double ratio = (totBytes > 0) ? std::min(1.0, static_cast<double>(dlBytes) / static_cast<double>(totBytes)) : 0.0;
    if (finished && success) ratio = 1.0;
    int fillW = static_cast<int>(bw * ratio);
    if (fillW > 0) {
        drawRect(bx, by, fillW, bh, success ? COL_GREEN : COL_ACCENT);
    }

    char stats[160];
    double speedMb = speed / (1024.0 * 1024.0);
    std::snprintf(stats, sizeof(stats), "%.1f%%   |   %s / %s   |   %.2f MB/s",
                  ratio * 100.0,
                  formatBytes(dlBytes).c_str(),
                  totBytes > 0 ? formatBytes(totBytes).c_str() : "?",
                  speedMb);
    drawText(fontBody_, stats, bx, by + 44, COL_TEXT);

    if (!errMsg.empty()) {
        drawText(fontSmall_, truncateText(fontSmall_, errMsg, bw), bx, by + 84, COL_RED);
    }

    std::string hint = active
        ? tr("[B] Download abbrechen", "[B] Cancel download")
        : tr("[A] / [B] Schließen", "[A] / [B] Close");
    drawText(fontBody_, hint, bx, my + mh - 46, COL_MUTED);
}

void AppUI::drawRect(int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_Rect r{x, y, w, h};
    SDL_RenderFillRect(renderer_, &r);
}

void AppUI::drawRectOutline(int x, int y, int w, int h, SDL_Color c, int thickness) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    for (int i = 0; i < thickness; ++i) {
        SDL_Rect r{x + i, y + i, w - 2 * i, h - 2 * i};
        SDL_RenderDrawRect(renderer_, &r);
    }
}

void AppUI::drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int maxWidth) {
    if (!font || text.empty()) return;
    SDL_Surface* surf = (maxWidth > 0)
        ? TTF_RenderUTF8_Blended_Wrapped(font, text.c_str(), color, static_cast<Uint32>(maxWidth))
        : TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer_, surf);
    if (tex) {
        SDL_Rect dst{x, y, surf->w, surf->h};
        SDL_RenderCopy(renderer_, tex, nullptr, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

int AppUI::drawWrappedText(TTF_Font* font, const std::string& text, int x, int y, int maxWidth, int maxLines, SDL_Color color) {
    if (!font || text.empty()) return 0;
    std::string cleaned = text;
    std::replace(cleaned.begin(), cleaned.end(), '\r', ' ');
    std::replace(cleaned.begin(), cleaned.end(), '\n', ' ');

    // Limit rough char count to avoid overflowing vertically
    const size_t approxMaxChars = static_cast<size_t>(maxLines) * 95;
    if (cleaned.size() > approxMaxChars) {
        cleaned = cleaned.substr(0, approxMaxChars - 3) + "...";
    }
    drawText(font, cleaned, x, y, color, maxWidth);
    return maxLines;
}

std::string AppUI::truncateText(TTF_Font* font, const std::string& text, int maxWidth) {
    if (!font || text.empty()) return text;
    int w = 0, h = 0;
    TTF_SizeUTF8(font, text.c_str(), &w, &h);
    if (w <= maxWidth) return text;

    std::string s = text;
    while (s.size() > 3) {
        s.pop_back();
        // Avoid cutting inside UTF-8 continuation byte
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) {
            s.pop_back();
        }
        std::string candidate = s + "...";
        TTF_SizeUTF8(font, candidate.c_str(), &w, &h);
        if (w <= maxWidth) return candidate;
    }
    return "...";
}
