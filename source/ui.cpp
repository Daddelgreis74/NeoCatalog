#include "ui.hpp"
#include "api_client.hpp"
#include "install/installer.hpp"

#include <SDL2/SDL_image.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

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
constexpr SDL_Color COL_CYAN        = {34, 211, 238, 255};
constexpr SDL_Color COL_OVERLAY     = {5, 10, 20, 210};

bool deletePathRecursive(const std::string& path) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) {
        return unlink(path.c_str()) == 0;
    }

    DIR* dir = opendir(path.c_str());
    if (!dir) return false;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string child = path;
        if (child.back() != '/') child.push_back('/');
        child += name;
        deletePathRecursive(child);
    }
    closedir(dir);
    return rmdir(path.c_str()) == 0;
}

bool copyFileChunked(const std::string& src, const std::string& dst) {
    FILE* in = std::fopen(src.c_str(), "rb");
    if (!in) return false;
    FILE* out = std::fopen(dst.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }

    std::vector<uint8_t> buf(1024 * 1024);
    bool ok = true;
    while (true) {
        size_t n = std::fread(buf.data(), 1, buf.size(), in);
        if (n > 0) {
            if (std::fwrite(buf.data(), 1, n, out) != n) {
                ok = false;
                break;
            }
        }
        if (n < buf.size()) {
            if (std::ferror(in)) ok = false;
            break;
        }
    }
    std::fclose(out);
    std::fclose(in);
    if (!ok) unlink(dst.c_str());
    return ok;
}

bool copyPathRecursive(const std::string& src, const std::string& dst) {
    if (src == dst) return false;
    if (dst.size() > src.size() && dst.rfind(src + "/", 0) == 0) {
        return false; // prevent copying folder into itself
    }

    struct stat st{};
    if (lstat(src.c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) {
        return copyFileChunked(src, dst);
    }

    if (mkdir(dst.c_str(), 0777) != 0 && errno != EEXIST) {
        return false;
    }

    DIR* dir = opendir(src.c_str());
    if (!dir) return false;
    struct dirent* ent;
    bool allOk = true;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string cSrc = src + "/" + name;
        std::string cDst = dst + "/" + name;
        if (!copyPathRecursive(cSrc, cDst)) {
            allOk = false;
            break;
        }
    }
    closedir(dir);
    return allOk;
}

bool movePath(const std::string& src, const std::string& dst) {
    if (src == dst) return true;
    if (dst.size() > src.size() && dst.rfind(src + "/", 0) == 0) {
        return false;
    }
    if (std::rename(src.c_str(), dst.c_str()) == 0) {
        return true;
    }
    if (!copyPathRecursive(src, dst)) {
        return false;
    }
    return deletePathRecursive(src);
}

} // namespace

AppUI::AppUI(SDL_Renderer* renderer, AppConfig cfg, std::string nroPath)
    : renderer_(renderer), cfg_(std::move(cfg)), nroPath_(std::move(nroPath)) {
    if (nroPath_.size() < 4 || nroPath_.substr(nroPath_.size() - 4) != ".nro") {
        nroPath_ = "sdmc:/switch/NeoCatalog/NeoCatalog.nro";
    }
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

std::string AppUI::sortLabel() const {
    std::string arrow = (sortOrder_ == "asc") ? " ^" : " v";
    if (sortBy_ == "title") return std::string(tr("Alphabetisch", "Alphabetical")) + arrow;
    if (sortBy_ == "size") return std::string(tr("Dateigröße", "File Size")) + arrow;
    if (sortBy_ == "rating") return std::string(tr("Bewertung", "User Rating")) + arrow;
    return std::string(tr("Release", "Release Date")) + arrow;
}

void AppUI::refreshFreeSpace() {
    s64 sdFree = 0, sdTotal = 0;
    s64 nandFree = 0, nandTotal = 0;
    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &sdFree)) && sdFree > 0) {
        freeSdBytes_ = static_cast<uint64_t>(sdFree);
    } else {
        freeSdBytes_ = 0;
    }
    if (R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_SdCard, &sdTotal)) && sdTotal > 0) {
        totalSdBytes_ = static_cast<uint64_t>(sdTotal);
    } else {
        totalSdBytes_ = 0;
    }

    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &nandFree)) && nandFree > 0) {
        freeNandBytes_ = static_cast<uint64_t>(nandFree);
    } else {
        freeNandBytes_ = 0;
    }
    if (R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_BuiltInUser, &nandTotal)) && nandTotal > 0) {
        totalNandBytes_ = static_cast<uint64_t>(nandTotal);
    } else {
        totalNandBytes_ = 0;
    }
}

void AppUI::refreshNetworkStatus() {
    NifmInternetConnectionType connType{};
    u32 wifiStrength = 0;
    NifmInternetConnectionStatus connStatus{};
    if (R_FAILED(nifmGetInternetConnectionStatus(&connType, &wifiStrength, &connStatus)) ||
        connStatus != NifmInternetConnectionStatus_Connected) {
        netStatusText_ = "Offline";
        return;
    }

    u32 ipAddr = 0;
    std::string ipStr = "0.0.0.0";
    if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ipAddr)) && ipAddr != 0) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                      ipAddr & 0xFF, (ipAddr >> 8) & 0xFF,
                      (ipAddr >> 16) & 0xFF, (ipAddr >> 24) & 0xFF);
        ipStr = buf;
    }

    if (connType == NifmInternetConnectionType_WiFi) {
        int pct = 0;
        if (wifiStrength >= 3) pct = 100;
        else if (wifiStrength == 2) pct = 66;
        else if (wifiStrength == 1) pct = 33;
        netStatusText_ = "Wi-Fi " + std::to_string(pct) + "% | " + ipStr;
    } else {
        netStatusText_ = "LAN | " + ipStr;
    }
}

void AppUI::openFileManager(const std::string& path) {
    fmTab_ = 0;
    fmConfirmDelete_ = false;
    fmConfirmUninstall_ = false;
    fmShowActions_ = false;
    fmStatusMsg_.clear();
    loadFileManagerDir(path);
    screen_ = Screen::FileManager;
}

void AppUI::loadInstalledTitlesForFm() {
    fmTitles_ = nsExtListInstalledTitles();
    if (fmTitleIdx_ >= static_cast<int>(fmTitles_.size())) {
        fmTitleIdx_ = fmTitles_.empty() ? 0 : static_cast<int>(fmTitles_.size()) - 1;
    }
    if (fmTitleIdx_ < 0) fmTitleIdx_ = 0;
}

void AppUI::loadFileManagerDir(const std::string& path) {
    fmPath_ = path;
    if (fmPath_.rfind("sdmc:/", 0) != 0) {
        fmPath_ = "sdmc:/";
    }
    while (fmPath_.size() > 6 && fmPath_.back() == '/') {
        fmPath_.pop_back();
    }

    fmEntries_.clear();
    if (fmPath_ != "sdmc:/") {
        fmEntries_.push_back({"..", true, 0});
    }

    DIR* dir = opendir(fmPath_.c_str());
    if (!dir) {
        fmSelectedIdx_ = 0;
        fmStatusMsg_ = tr("Ordner konnte nicht geöffnet werden.", "Could not open directory.");
        return;
    }

    std::vector<FsEntry> dirs;
    std::vector<FsEntry> files;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = fmPath_;
        if (full.back() != '/') full.push_back('/');
        full += name;

        struct stat st{};
        bool isDir = false;
        uint64_t sz = 0;
        if (stat(full.c_str(), &st) == 0) {
            isDir = S_ISDIR(st.st_mode);
            if (!isDir && st.st_size > 0) sz = static_cast<uint64_t>(st.st_size);
        }
        if (isDir) dirs.push_back({name, true, 0});
        else files.push_back({name, false, sz});
    }
    closedir(dir);

    auto ciLess = [](const FsEntry& a, const FsEntry& b) {
        size_t n = std::min(a.name.size(), b.name.size());
        for (size_t i = 0; i < n; ++i) {
            unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a.name[i])));
            unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b.name[i])));
            if (ca != cb) return ca < cb;
        }
        return a.name.size() < b.name.size();
    };
    std::sort(dirs.begin(), dirs.end(), ciLess);
    std::sort(files.begin(), files.end(), ciLess);

    for (auto& d : dirs) fmEntries_.push_back(std::move(d));
    for (auto& f : files) fmEntries_.push_back(std::move(f));

    if (fmSelectedIdx_ >= static_cast<int>(fmEntries_.size())) {
        fmSelectedIdx_ = fmEntries_.empty() ? 0 : static_cast<int>(fmEntries_.size()) - 1;
    }
    if (fmSelectedIdx_ < 0) fmSelectedIdx_ = 0;
}

void AppUI::refreshInstalledTitles() {
    installedTitleIds_ = nsExtGetInstalledAppIds();
    refreshFreeSpace();
}

bool AppUI::isGameInstalled(const std::string& titleId) const {
    if (titleId.empty()) return false;
    std::string lower = titleId;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return installedTitleIds_.find(lower) != installedTitleIds_.end();
}

bool AppUI::isFileInstalled(const GameFile& f) const {
    if (f.titleId.empty() || detailInstalledMetas_.empty()) return false;
    uint64_t fid = std::strtoull(f.titleId.c_str(), nullptr, 16);
    if (fid == 0) return false;
    uint32_t fver = static_cast<uint32_t>(std::strtoul(f.version.c_str(), nullptr, 10));

    for (const auto& meta : detailInstalledMetas_) {
        if (meta.id == fid) {
            if (f.type == "DLC") return true;
            if (meta.version >= fver) return true;
        }
    }
    return false;
}

void AppUI::run() {
    refreshInstalledTitles();
    refreshNetworkStatus();
    lastStatusRefreshMs_ = SDL_GetTicks64();
    loadCatalogPage(1);

    while (appletMainLoop() && !quit_) {
        uint64_t now = SDL_GetTicks64();
        if (now - lastStatusRefreshMs_ >= 5000) {
            refreshNetworkStatus();
            lastStatusRefreshMs_ = now;
        }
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
        activeLanguage_,
        sortBy_,
        sortOrder_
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
        uint64_t tid = std::strtoull(details_.summary.titleId.c_str(), nullptr, 16);
        detailInstalledMetas_ = (tid != 0) ? nsExtGetInstalledMetasForApp(tid) : std::vector<NcmContentMetaKey>{};
        queueCoverForGame(details_.summary);
    } else {
        detailError_ = err;
        details_ = GameDetails{};
        detailInstalledMetas_.clear();
    }
    loadingDetails_ = false;
}

void AppUI::openFilterModal() {
    filterCategories_.clear();
    filterCategories_.push_back("");
    filterLanguages_.clear();
    filterLanguages_.push_back("");

    std::vector<std::string> fetchedCats;
    std::vector<std::string> fetchedLangs;
    std::string err;
    if (ApiClient::fetchTaxonomy(cfg_, fetchedCats, fetchedLangs, err)) {
        for (const auto& c : fetchedCats) filterCategories_.push_back(c);
        for (const auto& l : fetchedLangs) filterLanguages_.push_back(l);
    }
    if (filterCategories_.size() <= 1) {
        for (const auto& c : catalog_.availableCategories) filterCategories_.push_back(c);
    }
    if (filterLanguages_.size() <= 1) {
        for (const auto& l : catalog_.availableLanguages) filterLanguages_.push_back(l);
    }

    filterTab_ = 0;
    selectedFilterIdx_ = 0;
    for (size_t i = 0; i < filterCategories_.size(); ++i) {
        if (filterCategories_[i] == activeCategory_) {
            selectedFilterIdx_ = static_cast<int>(i);
            break;
        }
    }
    showFilterModal_ = true;
}

void AppUI::openSortModal() {
    if (sortBy_ == "title") selectedSortIdx_ = 1;
    else if (sortBy_ == "size") selectedSortIdx_ = 2;
    else if (sortBy_ == "rating") selectedSortIdx_ = 3;
    else selectedSortIdx_ = 0;
    showSortModal_ = true;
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

    isSelfUpdateDownload_ = false;
    isTitleInstall_ = false;
    showDownloadModal_ = true;
    AppConfig cfgCopy = cfg_;
    std::string dbKeyCopy = file.dbKey;
    std::string fileNameCopy = file.fileName;

    downloadThread_ = std::thread([this, cfgCopy, dbKeyCopy, fileNameCopy]() {
        ApiClient::downloadGameFile(cfgCopy, dbKeyCopy, fileNameCopy, downloadState_, downloadCancel_);
    });
}

void AppUI::startInstall(const GameFile& file) {
    joinDownloadThread();
    downloadCancel_.store(false);

    NcmStorageId storageId = (cfg_.installTarget == "nand")
        ? NcmStorageId_BuiltInUser
        : NcmStorageId_SdCard;

    {
        std::lock_guard<std::mutex> lock(downloadState_.mutex);
        downloadState_.active = true;
        downloadState_.finished = false;
        downloadState_.success = false;
        downloadState_.cancelled = false;
        downloadState_.fileName = file.fileName;
        downloadState_.destPath = (storageId == NcmStorageId_BuiltInUser) ? "NAND" : "SD-Karte";
        downloadState_.downloadedBytes = 0;
        downloadState_.totalBytes = file.fileSize;
        downloadState_.speedBytesPerSec = 0.0;
        downloadState_.errorMessage.clear();
    }

    isSelfUpdateDownload_ = false;
    isTitleInstall_ = true;
    showDownloadModal_ = true;

    AppConfig cfgCopy = cfg_;
    std::string dbKeyCopy = file.dbKey;
    std::string fileNameCopy = file.fileName;

    downloadThread_ = std::thread([this, cfgCopy, dbKeyCopy, fileNameCopy, storageId]() {
        TitleInstaller::installFromUrl(cfgCopy, dbKeyCopy, fileNameCopy, storageId, downloadState_, downloadCancel_);
    });
}

void AppUI::startSelfUpdate() {
    joinDownloadThread();
    downloadCancel_.store(false);

    {
        std::lock_guard<std::mutex> lock(downloadState_.mutex);
        downloadState_.active = true;
        downloadState_.finished = false;
        downloadState_.success = false;
        downloadState_.cancelled = false;
        downloadState_.fileName = "NeoCatalog.nro v" + updateInfo_.latestVersion;
        downloadState_.destPath = nroPath_;
        downloadState_.downloadedBytes = 0;
        downloadState_.totalBytes = updateInfo_.assetSize;
        downloadState_.speedBytesPerSec = 0.0;
        downloadState_.errorMessage.clear();
    }

    isSelfUpdateDownload_ = true;
    isTitleInstall_ = false;
    showUpdateModal_ = false;
    showDownloadModal_ = true;

    std::string urlCopy = updateInfo_.downloadUrl;
    std::string pathCopy = nroPath_;
    downloadThread_ = std::thread([this, urlCopy, pathCopy]() {
        ApiClient::downloadSelfUpdate(urlCopy, pathCopy, downloadState_, downloadCancel_);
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
        bool autoCloseInstall = false;
        if (isTitleInstall_) {
            std::lock_guard<std::mutex> lock(downloadState_.mutex);
            autoCloseInstall = downloadState_.finished && downloadState_.success;
        }
        if (autoCloseInstall) {
            joinDownloadThread();
            showDownloadModal_ = false;
            refreshInstalledTitles();
            if (screen_ == Screen::Detail) {
                uint64_t tid = std::strtoull(details_.summary.titleId.c_str(), nullptr, 16);
                detailInstalledMetas_ = (tid != 0) ? nsExtGetInstalledMetasForApp(tid) : std::vector<NcmContentMetaKey>{};
            }
            return;
        }
        handleDownloadInput(kDown);
        return;
    }
    if (showUpdateModal_) {
        handleUpdateInput(kDown);
        return;
    }
    if (showSortModal_) {
        handleSortInput(kDown, dirPress);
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
        case Screen::FileManager:
            handleFileManagerInput(kDown, dirPress);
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
        refreshInstalledTitles();
        if (!searchQuery_.empty() || !activeCategory_.empty() || !activeLanguage_.empty()) {
            searchQuery_.clear();
            activeCategory_.clear();
            activeLanguage_.clear();
            loadCatalogPage(1);
        } else {
            loadCatalogPage(currentPage_);
        }
    } else if (kDown & HidNpadButton_X) {
        openFilterModal();
    } else if (kDown & HidNpadButton_ZR) {
        openSortModal();
    } else if (kDown & HidNpadButton_StickR) {
        openFileManager();
    } else if (kDown & HidNpadButton_Minus) {
        refreshFreeSpace();
        refreshNetworkStatus();
        editCfg_ = cfg_;
        selectedSetting_ = 0;
        settingsBanner_.clear();
        linkedUser_.clear();
        if (!editCfg_.consoleSerial.empty()) {
            bool isLinked = false;
            std::string uname;
            std::string statusErr;
            if (ApiClient::fetchConsoleStatus(editCfg_, isLinked, uname, statusErr) && isLinked) {
                linkedUser_ = uname;
            }
        }
        screen_ = Screen::Settings;
    }
}

void AppUI::handleFilterInput(u64 kDown, u64 dirPress) {
    if (kDown & (HidNpadButton_L | HidNpadButton_R)) {
        filterTab_ = (filterTab_ == 0) ? 1 : 0;
        const auto& list = (filterTab_ == 0) ? filterCategories_ : filterLanguages_;
        const std::string& active = (filterTab_ == 0) ? activeCategory_ : activeLanguage_;
        selectedFilterIdx_ = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i] == active) {
                selectedFilterIdx_ = static_cast<int>(i);
                break;
            }
        }
        return;
    }

    const auto& list = (filterTab_ == 0) ? filterCategories_ : filterLanguages_;
    int count = static_cast<int>(list.size());
    if (count > 0) {
        if (dirPress & HidNpadButton_AnyDown) {
            selectedFilterIdx_ = (selectedFilterIdx_ + 1) % count;
        } else if (dirPress & HidNpadButton_AnyUp) {
            selectedFilterIdx_ = (selectedFilterIdx_ - 1 + count) % count;
        }
    }

    if (kDown & HidNpadButton_A) {
        if (selectedFilterIdx_ >= 0 && selectedFilterIdx_ < count) {
            if (filterTab_ == 0) activeCategory_ = list[selectedFilterIdx_];
            else activeLanguage_ = list[selectedFilterIdx_];
        }
        showFilterModal_ = false;
        loadCatalogPage(1);
    } else if (kDown & (HidNpadButton_B | HidNpadButton_X)) {
        showFilterModal_ = false;
    }
}

void AppUI::handleSortInput(u64 kDown, u64 dirPress) {
    constexpr int SORT_ROWS = 5;
    if (dirPress & HidNpadButton_AnyDown) {
        selectedSortIdx_ = (selectedSortIdx_ + 1) % SORT_ROWS;
    } else if (dirPress & HidNpadButton_AnyUp) {
        selectedSortIdx_ = (selectedSortIdx_ - 1 + SORT_ROWS) % SORT_ROWS;
    }

    if (kDown & (HidNpadButton_L | HidNpadButton_R | HidNpadButton_Y)) {
        sortOrder_ = (sortOrder_ == "desc") ? "asc" : "desc";
        return;
    }

    if (kDown & HidNpadButton_A) {
        if (selectedSortIdx_ == 4) {
            sortOrder_ = (sortOrder_ == "desc") ? "asc" : "desc";
            return;
        }
        if (selectedSortIdx_ == 0) sortBy_ = "release_date";
        else if (selectedSortIdx_ == 1) sortBy_ = "title";
        else if (selectedSortIdx_ == 2) sortBy_ = "size";
        else if (selectedSortIdx_ == 3) sortBy_ = "rating";
        showSortModal_ = false;
        loadCatalogPage(1);
    } else if (kDown & (HidNpadButton_B | HidNpadButton_ZR)) {
        showSortModal_ = false;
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
            const auto& f = details_.files[selectedFileIdx_];
            std::string lowerFn = f.fileName;
            for (char& c : lowerFn) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            bool canInstall = (lowerFn.size() >= 4) &&
                (lowerFn.compare(lowerFn.size() - 4, 4, ".nsp") == 0 ||
                 lowerFn.compare(lowerFn.size() - 4, 4, ".nsz") == 0 ||
                 lowerFn.compare(lowerFn.size() - 4, 4, ".xci") == 0);

            if (canInstall && cfg_.installTarget != "download") {
                startInstall(f);
            } else {
                startDownload(f);
            }
        } else if (kDown & HidNpadButton_Y) {
            startDownload(details_.files[selectedFileIdx_]);
        }
    }
}

void AppUI::handleSettingsInput(u64 kDown, u64 dirPress) {
    constexpr int NUM_ROWS = 11;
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
            case 1:
                if (editCfg_.installTarget == "sd") editCfg_.installTarget = "nand";
                else if (editCfg_.installTarget == "nand") editCfg_.installTarget = "download";
                else editCfg_.installTarget = "sd";
                break;
            case 2: {
                std::string dir;
                if (showKeyboard(tr("Download-Ordner", "Download Directory"), editCfg_.downloadDir, dir, 256)) {
                    if (!dir.empty()) editCfg_.downloadDir = dir;
                }
                break;
            }
            case 3:
                editCfg_.language = (editCfg_.language == "de") ? "en" : "de";
                break;
            case 4:
                editCfg_.verifySsl = !editCfg_.verifySsl;
                break;
            case 5: {
                if (editCfg_.consoleSerial.empty()) {
                    editCfg_.consoleSerial = detectSwitchSerial();
                }
                if (editCfg_.consoleSerial.empty()) {
                    settingsBannerOk_ = false;
                    settingsBanner_ = tr("Switch-Seriennummer konnte nicht gelesen werden.", "Could not read Switch serial number.");
                    break;
                }
                std::string code;
                if (showKeyboard(tr("6-stelligen Kopplungscode eingeben", "Enter 6-digit pairing code"), "", code, 16)) {
                    std::string username;
                    std::string err;
                    if (ApiClient::pairConsole(editCfg_, code, username, err)) {
                        linkedUser_ = username;
                        cfg_ = editCfg_;
                        saveConfig(cfg_);
                        settingsBannerOk_ = true;
                        settingsBanner_ = std::string(tr("Konsole verbunden als: ", "Console linked as: ")) + username;
                    } else {
                        settingsBannerOk_ = false;
                        settingsBanner_ = std::string(tr("Kopplung fehlgeschlagen: ", "Pairing failed: ")) + err;
                    }
                }
                break;
            }
            case 6: {
                int totalGames = 0;
                std::string err;
                if (ApiClient::testConnection(editCfg_, totalGames, err)) {
                    settingsBannerOk_ = true;
                    settingsBanner_ = std::string(tr("Verbunden! Spiele im Katalog: ", "Connected! Games in catalog: ")) + std::to_string(totalGames);
                    bool isLinked = false;
                    std::string uname;
                    std::string statusErr;
                    if (!editCfg_.consoleSerial.empty() && ApiClient::fetchConsoleStatus(editCfg_, isLinked, uname, statusErr) && isLinked && !uname.empty()) {
                        linkedUser_ = uname;
                        settingsBanner_ += "  •  " + uname;
                    } else {
                        linkedUser_.clear();
                    }
                } else {
                    settingsBannerOk_ = false;
                    settingsBanner_ = std::string(tr("Fehler: ", "Error: ")) + err;
                }
                break;
            }
            case 7: {
                settingsBannerOk_ = true;
                settingsBanner_ = tr("Suche nach Updates auf GitHub...", "Checking GitHub for updates...");
                render();

                updateInfo_ = ApiClient::checkForUpdate(APP_VERSION_STR);
                if (!updateInfo_.error.empty()) {
                    settingsBannerOk_ = false;
                    settingsBanner_ = std::string(tr("Update-Prüfung: ", "Update check: ")) + updateInfo_.error;
                } else if (!updateInfo_.available) {
                    settingsBannerOk_ = true;
                    settingsBanner_ = std::string("NeoCatalog v") + updateInfo_.currentVersion +
                        tr(" ist aktuell!", " is up to date!");
                } else {
                    settingsBanner_.clear();
                    showUpdateModal_ = true;
                }
                break;
            }
            case 8:
                openFileManager();
                break;
            case 9:
                clearCoverCache();
                clearTextureCache();
                settingsBannerOk_ = true;
                settingsBanner_ = tr("Cover-Cache geleert.", "Cover cache cleared.");
                break;
            case 10:
                cfg_ = editCfg_;
                saveConfig(cfg_);
                screen_ = Screen::Catalog;
                loadCatalogPage(1);
                break;
        }
    }
}

void AppUI::handleFileManagerInput(u64 kDown, u64 dirPress) {
    if (fmConfirmDelete_) {
        if (kDown & HidNpadButton_A) {
            if (fmSelectedIdx_ >= 0 && fmSelectedIdx_ < static_cast<int>(fmEntries_.size())) {
                const auto& e = fmEntries_[fmSelectedIdx_];
                if (e.name != "..") {
                    std::string target = fmPath_;
                    if (target.back() != '/') target.push_back('/');
                    target += e.name;
                    if (deletePathRecursive(target)) {
                        fmStatusMsg_ = std::string(tr("Gelöscht: ", "Deleted: ")) + e.name;
                        refreshFreeSpace();
                        loadFileManagerDir(fmPath_);
                    } else {
                        fmStatusMsg_ = std::string(tr("Fehler beim Löschen: ", "Failed to delete: ")) + e.name;
                    }
                }
            }
            fmConfirmDelete_ = false;
        } else if (kDown & HidNpadButton_B) {
            fmConfirmDelete_ = false;
        }
        return;
    }

    if (fmConfirmUninstall_) {
        if (kDown & HidNpadButton_A) {
            if (fmTitleIdx_ >= 0 && fmTitleIdx_ < static_cast<int>(fmTitles_.size())) {
                const auto& t = fmTitles_[fmTitleIdx_];
                Result rc = nsExtDeleteApplicationCompletely(t.titleId);
                if (R_SUCCEEDED(rc)) {
                    fmStatusMsg_ = std::string(tr("Deinstalliert: ", "Uninstalled: ")) + t.name;
                    refreshInstalledTitles();
                    loadInstalledTitlesForFm();
                } else {
                    char buf[32]{};
                    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(rc));
                    fmStatusMsg_ = std::string(tr("Deinstallation fehlgeschlagen: ", "Uninstall failed: ")) + buf;
                }
            }
            fmConfirmUninstall_ = false;
        } else if (kDown & HidNpadButton_B) {
            fmConfirmUninstall_ = false;
        }
        return;
    }

    if (fmShowActions_) {
        constexpr int ACTION_ROWS = 6;
        if (dirPress & HidNpadButton_AnyDown) {
            fmActionIdx_ = (fmActionIdx_ + 1) % ACTION_ROWS;
        } else if (dirPress & HidNpadButton_AnyUp) {
            fmActionIdx_ = (fmActionIdx_ - 1 + ACTION_ROWS) % ACTION_ROWS;
        }
        if (kDown & (HidNpadButton_B | HidNpadButton_ZL)) {
            fmShowActions_ = false;
            return;
        }
        if (kDown & HidNpadButton_A) {
            fmShowActions_ = false;
            int count = static_cast<int>(fmEntries_.size());
            bool hasItem = (fmSelectedIdx_ >= 0 && fmSelectedIdx_ < count && fmEntries_[fmSelectedIdx_].name != "..");
            switch (fmActionIdx_) {
                case 0: // Copy
                    if (hasItem) {
                        fmClipOp_ = ClipboardOp::Copy;
                        fmClipName_ = fmEntries_[fmSelectedIdx_].name;
                        fmClipPath_ = fmPath_;
                        if (fmClipPath_.back() != '/') fmClipPath_.push_back('/');
                        fmClipPath_ += fmClipName_;
                        fmStatusMsg_ = std::string(tr("Kopiert: ", "Copied: ")) + fmClipName_;
                    }
                    break;
                case 1: // Cut
                    if (hasItem) {
                        fmClipOp_ = ClipboardOp::Cut;
                        fmClipName_ = fmEntries_[fmSelectedIdx_].name;
                        fmClipPath_ = fmPath_;
                        if (fmClipPath_.back() != '/') fmClipPath_.push_back('/');
                        fmClipPath_ += fmClipName_;
                        fmStatusMsg_ = std::string(tr("Ausgeschnitten: ", "Cut: ")) + fmClipName_;
                    }
                    break;
                case 2: // Paste
                    if (fmClipOp_ != ClipboardOp::None && !fmClipPath_.empty()) {
                        std::string dst = fmPath_;
                        if (dst.back() != '/') dst.push_back('/');
                        dst += fmClipName_;
                        fmStatusMsg_ = tr("Kopiere...", "Pasting...");
                        render();
                        bool ok = (fmClipOp_ == ClipboardOp::Copy)
                            ? copyPathRecursive(fmClipPath_, dst)
                            : movePath(fmClipPath_, dst);
                        if (ok) {
                            fmStatusMsg_ = std::string(tr("Eingefügt: ", "Pasted: ")) + fmClipName_;
                            if (fmClipOp_ == ClipboardOp::Cut) {
                                fmClipOp_ = ClipboardOp::None;
                                fmClipPath_.clear();
                                fmClipName_.clear();
                            }
                            refreshFreeSpace();
                            loadFileManagerDir(fmPath_);
                        } else {
                            fmStatusMsg_ = tr("Einfügen fehlgeschlagen (evtl. gleicher Pfad).", "Paste failed.");
                        }
                    }
                    break;
                case 3: // Rename
                    if (hasItem) {
                        const auto& e = fmEntries_[fmSelectedIdx_];
                        std::string newName;
                        if (showKeyboard(tr("Umbenennen", "Rename"), e.name, newName, 128) && !newName.empty() && newName != e.name) {
                            std::string oldFull = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + e.name;
                            std::string newFull = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + sanitizeFileName(newName);
                            if (std::rename(oldFull.c_str(), newFull.c_str()) == 0) {
                                fmStatusMsg_ = std::string(tr("Umbenannt in: ", "Renamed to: ")) + sanitizeFileName(newName);
                                loadFileManagerDir(fmPath_);
                            } else {
                                fmStatusMsg_ = tr("Umbenennen fehlgeschlagen.", "Rename failed.");
                            }
                        }
                    }
                    break;
                case 4: // Delete
                    if (hasItem) {
                        fmConfirmDelete_ = true;
                    }
                    break;
                case 5: { // New Folder
                    std::string folderName;
                    if (showKeyboard(tr("Neuer Ordner", "New Folder"), "", folderName, 128) && !folderName.empty()) {
                        std::string full = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + sanitizeFileName(folderName);
                        if (ensureDirRecursive(full)) {
                            fmStatusMsg_ = std::string(tr("Ordner erstellt: ", "Created folder: ")) + sanitizeFileName(folderName);
                            loadFileManagerDir(fmPath_);
                        } else {
                            fmStatusMsg_ = tr("Ordner konnte nicht erstellt werden.", "Could not create folder.");
                        }
                    }
                    break;
                }
            }
        }
        return;
    }

    // Switch between Tab 0 (SD Card) and Tab 1 (Installed Titles)
    if (kDown & (HidNpadButton_L | HidNpadButton_R)) {
        fmTab_ = (fmTab_ == 0) ? 1 : 0;
        fmStatusMsg_.clear();
        if (fmTab_ == 1) {
            loadInstalledTitlesForFm();
        }
        return;
    }

    if (fmTab_ == 1) {
        int tcount = static_cast<int>(fmTitles_.size());
        if (tcount > 0) {
            if (dirPress & HidNpadButton_AnyDown) {
                fmTitleIdx_ = (fmTitleIdx_ + 1) % tcount;
            } else if (dirPress & HidNpadButton_AnyUp) {
                fmTitleIdx_ = (fmTitleIdx_ - 1 + tcount) % tcount;
            }
            if (kDown & (HidNpadButton_A | HidNpadButton_X)) {
                fmConfirmUninstall_ = true;
                return;
            }
        }
        if (kDown & HidNpadButton_B) {
            screen_ = Screen::Catalog;
        } else if (kDown & HidNpadButton_ZL) {
            loadInstalledTitlesForFm();
            fmStatusMsg_ = tr("Titelliste aktualisiert.", "Title list refreshed.");
        }
        return;
    }

    int count = static_cast<int>(fmEntries_.size());
    if (count > 0) {
        if (dirPress & HidNpadButton_AnyDown) {
            fmSelectedIdx_ = (fmSelectedIdx_ + 1) % count;
        } else if (dirPress & HidNpadButton_AnyUp) {
            fmSelectedIdx_ = (fmSelectedIdx_ - 1 + count) % count;
        }
    }

    auto goUp = [&]() {
        if (fmPath_ == "sdmc:/") {
            screen_ = Screen::Catalog;
            return;
        }
        size_t slash = fmPath_.rfind('/');
        std::string parent = (slash != std::string::npos && slash >= 6) ? fmPath_.substr(0, slash) : "sdmc:/";
        if (parent.size() < 6) parent = "sdmc:/";
        fmSelectedIdx_ = 0;
        fmStatusMsg_.clear();
        loadFileManagerDir(parent);
    };

    if (kDown & HidNpadButton_B) {
        goUp();
        return;
    }

    if ((kDown & HidNpadButton_A) && fmSelectedIdx_ >= 0 && fmSelectedIdx_ < count) {
        const auto& e = fmEntries_[fmSelectedIdx_];
        if (e.name == "..") {
            goUp();
        } else if (e.isDir) {
            std::string next = fmPath_;
            if (next.back() != '/') next.push_back('/');
            next += e.name;
            fmSelectedIdx_ = 0;
            fmStatusMsg_.clear();
            loadFileManagerDir(next);
        }
        return;
    }

    if (kDown & HidNpadButton_ZL) {
        fmActionIdx_ = 0;
        fmShowActions_ = true;
    } else if ((kDown & HidNpadButton_X) && fmSelectedIdx_ >= 0 && fmSelectedIdx_ < count) {
        if (fmEntries_[fmSelectedIdx_].name != "..") {
            fmConfirmDelete_ = true;
        }
    } else if ((kDown & HidNpadButton_Y) && fmSelectedIdx_ >= 0 && fmSelectedIdx_ < count) {
        const auto& e = fmEntries_[fmSelectedIdx_];
        if (e.name != "..") {
            std::string newName;
            if (showKeyboard(tr("Umbenennen", "Rename"), e.name, newName, 128) && !newName.empty() && newName != e.name) {
                std::string oldFull = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + e.name;
                std::string newFull = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + sanitizeFileName(newName);
                if (std::rename(oldFull.c_str(), newFull.c_str()) == 0) {
                    fmStatusMsg_ = std::string(tr("Umbenannt in: ", "Renamed to: ")) + sanitizeFileName(newName);
                    loadFileManagerDir(fmPath_);
                } else {
                    fmStatusMsg_ = tr("Umbenennen fehlgeschlagen.", "Rename failed.");
                }
            }
        }
    } else if (kDown & HidNpadButton_ZR) {
        std::string folderName;
        if (showKeyboard(tr("Neuer Ordner", "New Folder"), "", folderName, 128) && !folderName.empty()) {
            std::string full = fmPath_ + (fmPath_.back() == '/' ? "" : "/") + sanitizeFileName(folderName);
            if (ensureDirRecursive(full)) {
                fmStatusMsg_ = std::string(tr("Ordner erstellt: ", "Created folder: ")) + sanitizeFileName(folderName);
                loadFileManagerDir(fmPath_);
            } else {
                fmStatusMsg_ = tr("Ordner konnte nicht erstellt werden.", "Could not create folder.");
            }
        }
    }
}

void AppUI::handleUpdateInput(u64 kDown) {
    if (kDown & HidNpadButton_A) {
        startSelfUpdate();
    } else if (kDown & HidNpadButton_B) {
        showUpdateModal_ = false;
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
        bool wasSuccess = false;
        {
            std::lock_guard<std::mutex> lock(downloadState_.mutex);
            wasSuccess = downloadState_.success;
        }
        if (isSelfUpdateDownload_ && wasSuccess) {
            if (kDown & HidNpadButton_A) {
                joinDownloadThread();
                showDownloadModal_ = false;
                if (envHasNextLoad()) {
                    envSetNextLoad(nroPath_.c_str(), nroPath_.c_str());
                    quit_ = true;
                }
            } else if (kDown & HidNpadButton_B) {
                joinDownloadThread();
                showDownloadModal_ = false;
            }
            return;
        }
        if (kDown & (HidNpadButton_A | HidNpadButton_B)) {
            joinDownloadThread();
            showDownloadModal_ = false;
            if (wasSuccess && isTitleInstall_) {
                refreshInstalledTitles();
                if (screen_ == Screen::Detail) {
                    uint64_t tid = std::strtoull(details_.summary.titleId.c_str(), nullptr, 16);
                    detailInstalledMetas_ = (tid != 0) ? nsExtGetInstalledMetasForApp(tid) : std::vector<NcmContentMetaKey>{};
                }
            }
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
        case Screen::FileManager:
            renderFileManager();
            break;
    }

    if (showFilterModal_) {
        renderFilterModal();
    }
    if (showSortModal_) {
        renderSortModal();
    }
    if (showUpdateModal_) {
        renderUpdateModal();
    }
    if (showDownloadModal_) {
        renderDownloadModal();
    }

    SDL_RenderPresent(renderer_);
}

void AppUI::drawStorageBar(int x, int y, int w, const std::string& label, uint64_t freeBytes, uint64_t totalBytes) {
    drawText(fontSmall_, label, x, y, COL_TEXT);

    const int barY = y + 24;
    const int barH = 8;
    drawRect(x, barY, w, barH, COL_SURFACE);
    drawRectOutline(x, barY, w, barH, COL_MUTED, 1);

    if (totalBytes > 0 && freeBytes <= totalBytes) {
        double usedRatio = static_cast<double>(totalBytes - freeBytes) / static_cast<double>(totalBytes);
        if (usedRatio < 0.0) usedRatio = 0.0;
        if (usedRatio > 1.0) usedRatio = 1.0;
        int fillW = static_cast<int>((w - 2) * usedRatio);
        if (fillW > 0) {
            SDL_Color fillCol = COL_CYAN;
            if (usedRatio > 0.95) fillCol = COL_RED;
            else if (usedRatio > 0.85) fillCol = COL_AMBER;
            drawRect(x + 1, barY + 1, fillW, barH - 2, fillCol);
        }
    }
}

void AppUI::renderHeader() {
    drawRect(0, 0, SCREEN_W, 64, COL_HEADER);
    drawRect(0, 63, SCREEN_W, 2, COL_BORDER);

    if (screen_ == Screen::FileManager) {
        drawText(fontTitle_, tr("Datei-Manager", "File Manager"), 28, 16, COL_TEXT);
        std::string relPath = (fmPath_.size() > 5) ? fmPath_.substr(5) : "/";
        drawText(fontBody_, truncateText(fontBody_, relPath, 260), 255, 20, COL_MUTED);
    } else {
        drawRect(24, 14, 36, 36, COL_ACCENT);
        drawText(fontHeading_, "N", 33, 18, COL_TEXT);
        drawText(fontTitle_, "NeoCatalog", 72, 16, COL_TEXT);
    }

    // Network status (Wi-Fi % | IP)
    drawText(fontSmall_, truncateText(fontSmall_, netStatusText_, 290), 535, 23, COL_TEXT);

    // microSD & System free space bars
    drawStorageBar(845, 13, 195, "microSD " + formatBytes(freeSdBytes_), freeSdBytes_, totalSdBytes_);
    drawStorageBar(1060, 13, 195, "System " + formatBytes(freeNandBytes_), freeNandBytes_, totalNandBytes_);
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

    // Catalog sub-bar with library stats, active filters, and page indicator
    drawRect(0, 65, SCREEN_W, 28, COL_SURFACE);
    drawRect(0, 92, SCREEN_W, 1, COL_BORDER);
    std::string info = std::to_string(catalog_.totalGamesInLibrary) + " " +
        tr("Spiele", "Games") + " • " + formatBytes(catalog_.totalLibrarySizeBytes);
    if (!searchQuery_.empty()) {
        info += "  |  " + std::string(tr("Suche: ", "Search: ")) + "\"" + searchQuery_ + "\"";
    }
    if (!activeCategory_.empty()) {
        info += "  |  " + activeCategory_;
    }
    if (!activeLanguage_.empty()) {
        info += "  |  " + activeLanguage_;
    }
    info += "  |  " + sortLabel();
    drawText(fontSmall_, truncateText(fontSmall_, info, 980), 36, 70, COL_MUTED);

    char pageBuf[64];
    std::snprintf(pageBuf, sizeof(pageBuf), "%s %d/%d  (%d)",
                  tr("Seite", "Page"), currentPage_, catalog_.totalPages, catalog_.total);
    drawText(fontSmall_, pageBuf, SCREEN_W - 210, 70, COL_TEXT);

    const int startX = 36;
    const int startY = 100;
    const int cardW = 282;
    const int cardH = 272;
    const int gapX = 24;
    const int gapY = 12;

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

        if (isGameInstalled(catalog_.items[i].titleId)) {
            drawRect(x + cardW - 104, y + 10, 94, 22, COL_GREEN);
            drawText(fontSmall_, tr("INSTALLIERT", "INSTALLED"), x + cardW - 97, y + 12, COL_TEXT);
        }

        // Title
        std::string title = truncateText(fontBody_, catalog_.items[i].title, cardW - 24);
        drawText(fontBody_, title, x + 12, y + 186, COL_TEXT);

        // Size & Update/DLC badges
        drawText(fontSmall_, formatBytes(catalog_.items[i].totalSize), x + 12, y + 214, COL_MUTED);

        int bx = x + 12;
        int by = y + 240;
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
        "[A] Details  [Y] Suche  [X] Filter  [ZR] Sort  [L/R] Seite  [ZL] Reset  [R3] Dateien  [-] Settings  [+] Exit",
        "[A] Details  [Y] Search  [X] Filter  [ZR] Sort  [L/R] Page  [ZL] Reset  [R3] Files  [-] Settings  [+] Exit"
    ));
}

void AppUI::renderFilterModal() {
    drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
    const int mx = 340;
    const int my = 80;
    const int mw = 600;
    const int mh = 560;
    drawRect(mx, my, mw, mh, COL_SURFACE);
    drawRectOutline(mx, my, mw, mh, COL_ACCENT, 2);

    // Tab headers: Categories | Languages
    drawRect(mx + 20, my + 16, 270, 40, filterTab_ == 0 ? COL_ACCENT : COL_HEADER);
    drawText(fontBody_, tr("Kategorien", "Categories"), mx + 100, my + 25, COL_TEXT);
    drawRect(mx + 310, my + 16, 270, 40, filterTab_ == 1 ? COL_ACCENT : COL_HEADER);
    drawText(fontBody_, tr("Sprachen", "Languages"), mx + 395, my + 25, COL_TEXT);

    const auto& list = (filterTab_ == 0) ? filterCategories_ : filterLanguages_;
    const std::string& allLabel = (filterTab_ == 0)
        ? std::string(tr("Alle Kategorien", "All Categories"))
        : std::string(tr("Alle Sprachen", "All Languages"));

    const int listY = my + 72;
    const int visibleRows = 11;
    int startIdx = 0;
    if (selectedFilterIdx_ >= visibleRows) {
        startIdx = selectedFilterIdx_ - visibleRows + 1;
    }

    for (int r = 0; r < visibleRows && (startIdx + r) < static_cast<int>(list.size()); ++r) {
        int idx = startIdx + r;
        int ry = listY + r * 38;
        bool sel = (idx == selectedFilterIdx_);
        if (sel) {
            drawRect(mx + 20, ry, mw - 40, 34, COL_ACCENT);
        }
        std::string label = list[idx].empty() ? allLabel : list[idx];
        drawText(fontBody_, label, mx + 32, ry + 6, COL_TEXT);
    }

    drawText(fontSmall_, tr("[A] Übernehmen   [L/R] Tab wechseln   [B] Abbrechen",
                            "[A] Apply   [L/R] Switch Tab   [B] Cancel"),
             mx + 24, my + mh - 34, COL_MUTED);
}

void AppUI::renderSortModal() {
    drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
    const int mx = 360;
    const int my = 150;
    const int mw = 560;
    const int mh = 400;
    drawRect(mx, my, mw, mh, COL_SURFACE);
    drawRectOutline(mx, my, mw, mh, COL_ACCENT, 2);

    drawText(fontHeading_, tr("Katalog sortieren", "Sort Catalog"), mx + 24, my + 20, COL_TEXT);

    struct SortOption {
        std::string key;
        std::string label;
    };
    std::vector<SortOption> opts = {
        {"release_date", tr("Veröffentlichungsdatum", "Release Date")},
        {"title",        tr("Alphabetisch (A-Z)", "Alphabetical (A-Z)")},
        {"size",         tr("Dateigröße", "File Size")},
        {"rating",       tr("Bewertung", "User Rating")},
        {"_order",       std::string(tr("Reihenfolge: ", "Order: ")) +
                         (sortOrder_ == "desc" ? tr("Absteigend (Desc)", "Descending (Desc)")
                                               : tr("Aufsteigend (Asc)", "Ascending (Asc)"))}
    };

    for (size_t i = 0; i < opts.size(); ++i) {
        int ry = my + 72 + static_cast<int>(i) * 52;
        bool sel = (static_cast<int>(i) == selectedSortIdx_);
        bool isActive = (opts[i].key == sortBy_);
        drawRect(mx + 24, ry, mw - 48, 44, sel ? COL_ACCENT : COL_HEADER);
        if (isActive && !sel) {
            drawRectOutline(mx + 24, ry, mw - 48, 44, COL_ACCENT, 2);
        }
        std::string text = (isActive ? "* " : "  ") + opts[i].label;
        drawText(fontBody_, text, mx + 36, ry + 11, COL_TEXT);
    }

    drawText(fontSmall_, tr("[A] Auswählen   [L/R] Reihenfolge   [B] Abbrechen",
                            "[A] Select   [L/R] Toggle Order   [B] Cancel"),
             mx + 24, my + mh - 36, COL_MUTED);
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
    bool appInstalled = isGameInstalled(s.titleId);
    drawText(fontTitle_, truncateText(fontTitle_, s.title, appInstalled ? 750 : 900), rx, 88, COL_TEXT);
    if (appInstalled) {
        drawRect(SCREEN_W - 160, 90, 120, 26, COL_GREEN);
        drawText(fontSmall_, tr("INSTALLIERT", "INSTALLED"), SCREEN_W - 146, 94, COL_TEXT);
    }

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
    drawText(fontHeading_, tr("Verfügbare Dateien ([A] Installieren / [Y] Herunterladen):", "Available Files ([A] Install / [Y] Download only):"), 40, listY, COL_TEXT);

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

        std::string nameStr = truncateText(fontBody_, f.fileName, 740);
        drawText(fontBody_, nameStr, 154, fy + 11, COL_TEXT);

        if (isFileInstalled(f)) {
            drawRect(SCREEN_W - 312, fy + 10, 50, 24, COL_GREEN);
            drawText(fontSmall_, "INST", SCREEN_W - 303, fy + 14, COL_TEXT);
        }

        std::string rightStr = "v" + f.version + "   " + formatBytes(f.fileSize);
        drawText(fontBody_, rightStr, SCREEN_W - 250, fy + 11, COL_MUTED);
    }

    renderFooter(tr("[A] Installieren   [Y] Nur herunterladen   [B] Zurück zum Katalog   [+] Beenden",
                    "[A] Install   [Y] Download only   [B] Back to catalog   [+] Exit"));
}

void AppUI::renderSettings() {
    const int sx = 120;
    const int sw = SCREEN_W - 240;

    std::string targetVal = tr("SD-Karte (Installieren)", "SD Card (Install)");
    if (editCfg_.installTarget == "nand") targetVal = tr("NAND (Installieren)", "NAND (Install)");
    else if (editCfg_.installTarget == "download") targetVal = tr("Nur herunterladen", "Download only");

    std::string consoleVal = editCfg_.consoleSerial.empty()
        ? tr("Nicht erkannt  ([A] Code)", "Not detected  ([A] Code)")
        : (linkedUser_.empty()
            ? (editCfg_.consoleSerial + tr("  ([A] Code eingeben)", "  ([A] Enter code)"))
            : (linkedUser_ + " (" + editCfg_.consoleSerial + ")"));

    struct Row {
        std::string label;
        std::string value;
    };
    std::vector<Row> rows = {
        {tr("Server-URL", "Server URL"), editCfg_.serverUrl},
        {tr("Installationsziel", "Install Target"), targetVal},
        {tr("Download-Ordner", "Download Directory"), editCfg_.downloadDir},
        {tr("Sprache", "Language"), (editCfg_.language == "de") ? "Deutsch (de)" : "English (en)"},
        {tr("SSL-Zertifikat prüfen", "Verify SSL Certificate"), editCfg_.verifySsl ? tr("Ein", "On") : tr("Aus", "Off")},
        {tr("Konsole verknüpfen", "Link Console"), consoleVal},
        {tr("Verbindung testen", "Test Connection"), tr("Drücke [A] zum Testen", "Press [A] to test")},
        {tr("Nach App-Update suchen", "Check for App Update"), std::string("v") + APP_VERSION_STR + tr("  ([A] prüfen)", "  ([A] check)")},
        {tr("Datei-Manager öffnen", "Open File Manager"), "sdmc:/"},
        {tr("Cover-Cache leeren", "Clear Cover Cache"), tr("Drücke [A] zum Leeren", "Press [A] to clear")},
        {tr("Speichern & Neu laden", "Save & Reload"), tr("Drücke [A] zum Speichern", "Press [A] to save")}
    };

    for (size_t i = 0; i < rows.size(); ++i) {
        int ry = 72 + static_cast<int>(i) * 44;
        bool sel = (static_cast<int>(i) == selectedSetting_);
        drawRect(sx, ry, sw, 38, sel ? COL_SURFACE_ALT : COL_SURFACE);
        drawRectOutline(sx, ry, sw, 38, sel ? COL_ACCENT : COL_BORDER, sel ? 2 : 1);
        drawText(fontBody_, rows[i].label, sx + 24, ry + 8, COL_TEXT);
        drawText(fontBody_, truncateText(fontBody_, rows[i].value, 540), sx + 420, ry + 8, sel ? COL_ACCENT : COL_MUTED);
    }

    if (!settingsBanner_.empty()) {
        drawRect(sx, 566, sw, 46, COL_SURFACE);
        drawRectOutline(sx, 566, sw, 46, settingsBannerOk_ ? COL_GREEN : COL_RED, 2);
        drawText(fontBody_, truncateText(fontBody_, settingsBanner_, sw - 40), sx + 20, 578, settingsBannerOk_ ? COL_GREEN : COL_RED);
    }

    renderFooter(tr("[A] Bearbeiten / Ausführen   [B] Abbrechen   [+] Beenden",
                    "[A] Edit / Execute   [B] Cancel   [+] Exit"));
}

void AppUI::renderFileManager() {
    const int sx = 48;
    const int sw = SCREEN_W - 96;

    // Tab bar: SD Card | Installed Titles
    drawRect(0, 65, SCREEN_W, 38, COL_HEADER);
    drawRect(0, 102, SCREEN_W, 1, COL_BORDER);
    drawRect(sx, 69, 220, 30, fmTab_ == 0 ? COL_ACCENT : COL_SURFACE);
    drawText(fontBody_, tr("SD-Karte (sdmc:/)", "SD Card (sdmc:/)"), sx + 28, 74, COL_TEXT);
    drawRect(sx + 234, 69, 260, 30, fmTab_ == 1 ? COL_ACCENT : COL_SURFACE);
    drawText(fontBody_, tr("Installierte Titel", "Installed Titles"), sx + 276, 74, COL_TEXT);

    if (fmTab_ == 0 && fmClipOp_ != ClipboardOp::None) {
        std::string clipStr = std::string(fmClipOp_ == ClipboardOp::Copy ? tr("Kopiert: ", "Copied: ") : tr("Ausgeschnitten: ", "Cut: ")) + fmClipName_;
        drawText(fontSmall_, truncateText(fontSmall_, clipStr, 620), sx + 515, 76, COL_CYAN);
    } else if (fmTab_ == 1) {
        std::string cntStr = std::to_string(fmTitles_.size()) + " " + tr("Titel installiert", "titles installed");
        drawText(fontSmall_, cntStr, sx + 515, 76, COL_MUTED);
    }

    const int listY = 112;
    const int rowH = 48;
    const int visibleRows = 10;

    if (fmTab_ == 1) {
        int startIdx = 0;
        if (fmTitleIdx_ >= visibleRows) {
            startIdx = fmTitleIdx_ - visibleRows + 1;
        }
        if (fmTitles_.empty()) {
            drawText(fontHeading_, tr("Keine Spiele installiert.", "No installed titles found."), 500, 330, COL_MUTED);
        }
        for (int r = 0; r < visibleRows && (startIdx + r) < static_cast<int>(fmTitles_.size()); ++r) {
            int idx = startIdx + r;
            const auto& t = fmTitles_[idx];
            int ry = listY + r * rowH;
            bool sel = (idx == fmTitleIdx_);
            if (sel) {
                drawRect(sx, ry, sw, rowH - 4, COL_SURFACE_ALT);
                drawRectOutline(sx, ry, sw, rowH - 4, COL_CYAN, 2);
            } else {
                drawRect(sx, ry + rowH - 3, sw, 1, COL_BORDER);
            }
            drawText(fontBody_, truncateText(fontBody_, t.name, 700), sx + 20, ry + 11, sel ? COL_GREEN : COL_TEXT);
            drawText(fontSmall_, t.titleIdHex, SCREEN_W - 360, ry + 13, COL_MUTED);
            drawText(fontSmall_, formatBytes(t.occupiedBytes), SCREEN_W - 170, ry + 13, COL_TEXT);
        }
    } else {
        int startIdx = 0;
        if (fmSelectedIdx_ >= visibleRows) {
            startIdx = fmSelectedIdx_ - visibleRows + 1;
        }
        if (fmEntries_.empty()) {
            drawText(fontHeading_, tr("Ordner ist leer.", "Directory is empty."), 520, 320, COL_MUTED);
        }
        for (int r = 0; r < visibleRows && (startIdx + r) < static_cast<int>(fmEntries_.size()); ++r) {
            int idx = startIdx + r;
            const auto& e = fmEntries_[idx];
            int ry = listY + r * rowH;
            bool sel = (idx == fmSelectedIdx_);

            if (sel) {
                drawRect(sx, ry, sw, rowH - 4, COL_SURFACE_ALT);
                drawRectOutline(sx, ry, sw, rowH - 4, COL_CYAN, 2);
            } else {
                drawRect(sx, ry + rowH - 3, sw, 1, COL_BORDER);
            }

            int ix = sx + 16;
            int iy = ry + 11;
            if (e.isDir) {
                drawRect(ix, iy, 12, 5, sel ? COL_CYAN : COL_MUTED);
                drawRectOutline(ix, iy + 4, 28, 20, sel ? COL_CYAN : COL_TEXT, 2);
            } else {
                drawRectOutline(ix + 3, iy + 2, 22, 22, COL_MUTED, 1);
                drawRect(ix + 7, iy + 8, 14, 2, COL_MUTED);
                drawRect(ix + 7, iy + 14, 10, 2, COL_MUTED);
            }

            SDL_Color nameCol = (e.isDir && sel) ? COL_GREEN : COL_TEXT;
            drawText(fontBody_, truncateText(fontBody_, e.name, 820), sx + 60, ry + 11, nameCol);

            if (e.isDir) {
                drawText(fontSmall_, e.name == ".." ? "" : "<DIR>", SCREEN_W - 140, ry + 13, COL_MUTED);
            } else {
                drawText(fontSmall_, formatBytes(e.size), SCREEN_W - 180, ry + 13, COL_MUTED);
            }
        }
    }

    if (!fmStatusMsg_.empty()) {
        drawRect(sx, 616, sw, 42, COL_SURFACE);
        drawRectOutline(sx, 616, sw, 42, COL_ACCENT, 1);
        drawText(fontBody_, truncateText(fontBody_, fmStatusMsg_, sw - 32), sx + 16, 626, COL_TEXT);
    }

    if (fmShowActions_) {
        drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
        const int mx = 360;
        const int my = 140;
        const int mw = 560;
        const int mh = 420;
        drawRect(mx, my, mw, mh, COL_SURFACE);
        drawRectOutline(mx, my, mw, mh, COL_CYAN, 2);

        drawText(fontHeading_, tr("Datei-Aktionen", "File Actions"), mx + 24, my + 20, COL_TEXT);
        std::string pasteLabel = std::string(tr("Hier einfügen", "Paste here")) +
            (fmClipOp_ != ClipboardOp::None ? (" (" + fmClipName_ + ")") : tr(" (Leer)", " (Empty)"));

        std::vector<std::string> acts = {
            tr("Kopieren", "Copy"),
            tr("Ausschneiden (Verschieben)", "Cut (Move)"),
            pasteLabel,
            tr("Umbenennen", "Rename"),
            tr("Löschen", "Delete"),
            tr("Neuer Ordner", "New Folder")
        };
        for (size_t i = 0; i < acts.size(); ++i) {
            int ry = my + 70 + static_cast<int>(i) * 48;
            bool sel = (static_cast<int>(i) == fmActionIdx_);
            drawRect(mx + 24, ry, mw - 48, 40, sel ? COL_ACCENT : COL_HEADER);
            drawText(fontBody_, truncateText(fontBody_, acts[i], mw - 72), mx + 36, ry + 9, COL_TEXT);
        }
        drawText(fontSmall_, tr("[A] Ausführen   [B] / [ZL] Abbrechen", "[A] Execute   [B] / [ZL] Cancel"), mx + 24, my + mh - 36, COL_MUTED);
    }

    if (fmConfirmDelete_ && fmSelectedIdx_ >= 0 && fmSelectedIdx_ < static_cast<int>(fmEntries_.size())) {
        drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
        const int mx = 280;
        const int my = 240;
        const int mw = 720;
        const int mh = 210;
        drawRect(mx, my, mw, mh, COL_SURFACE);
        drawRectOutline(mx, my, mw, mh, COL_RED, 2);

        drawText(fontHeading_, tr("Wirklich löschen?", "Confirm Delete"), mx + 28, my + 24, COL_RED);
        drawText(fontBody_, truncateText(fontBody_, fmEntries_[fmSelectedIdx_].name, mw - 56), mx + 28, my + 74, COL_TEXT);
        drawText(fontSmall_, tr("Ordner werden rekursiv von der SD-Karte gelöscht!", "Folders will be deleted recursively from the SD card!"), mx + 28, my + 110, COL_MUTED);
        drawText(fontBody_, tr("[A] Endgültig löschen   [B] Abbrechen", "[A] Delete permanently   [B] Cancel"), mx + 28, my + mh - 46, COL_TEXT);
    }

    if (fmConfirmUninstall_ && fmTitleIdx_ >= 0 && fmTitleIdx_ < static_cast<int>(fmTitles_.size())) {
        drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
        const int mx = 260;
        const int my = 230;
        const int mw = 760;
        const int mh = 230;
        drawRect(mx, my, mw, mh, COL_SURFACE);
        drawRectOutline(mx, my, mw, mh, COL_RED, 2);

        const auto& t = fmTitles_[fmTitleIdx_];
        drawText(fontHeading_, tr("Spiel komplett deinstallieren?", "Uninstall game completely?"), mx + 28, my + 24, COL_RED);
        drawText(fontBody_, truncateText(fontBody_, t.name + "  (" + formatBytes(t.occupiedBytes) + ")", mw - 56), mx + 28, my + 72, COL_TEXT);
        drawText(fontSmall_, tr("Löscht Base, Updates & DLCs (Spielstände bleiben erhalten).", "Deletes Base, Updates & DLCs (save data is preserved)."), mx + 28, my + 112, COL_MUTED);
        drawText(fontBody_, tr("[A] Endgültig deinstallieren   [B] Abbrechen", "[A] Uninstall completely   [B] Cancel"), mx + 28, my + mh - 46, COL_TEXT);
    }

    if (fmTab_ == 1) {
        renderFooter(tr(
            "[A] / [X] Deinstallieren   [L/R] SD-Karte   [ZL] Aktualisieren   [B] Zurück   [+] Exit",
            "[A] / [X] Uninstall   [L/R] SD Card   [ZL] Refresh   [B] Back   [+] Exit"
        ));
    } else {
        renderFooter(tr(
            "[A] Öffnen  [B] Zurück  [ZL] Aktionen (Copy/Move)  [X] Löschen  [Y] Umbenennen  [L/R] Titel  [+] Exit",
            "[A] Open  [B] Back  [ZL] Actions (Copy/Move)  [X] Delete  [Y] Rename  [L/R] Titles  [+] Exit"
        ));
    }
}

void AppUI::renderUpdateModal() {
    drawRect(0, 0, SCREEN_W, SCREEN_H, COL_OVERLAY);
    const int mx = 220;
    const int my = 150;
    const int mw = 840;
    const int mh = 400;

    drawRect(mx, my, mw, mh, COL_SURFACE);
    drawRectOutline(mx, my, mw, mh, COL_ACCENT, 2);

    drawText(fontTitle_, tr("App-Update verfügbar!", "App Update Available!"), mx + 32, my + 28, COL_GREEN);

    std::string verLine = "v" + updateInfo_.currentVersion + "  ->  v" + updateInfo_.latestVersion +
        "   (" + formatBytes(updateInfo_.assetSize) + ")";
    drawText(fontHeading_, verLine, mx + 32, my + 74, COL_TEXT);
    drawText(fontSmall_, std::string(tr("Ziel: ", "Target: ")) + nroPath_, mx + 32, my + 108, COL_MUTED);

    std::string notes = updateInfo_.releaseNotes.empty()
        ? tr("Keine Release-Notes vorhanden.", "No release notes provided.")
        : updateInfo_.releaseNotes;
    drawWrappedText(fontBody_, notes, mx + 32, my + 148, mw - 64, 7, COL_TEXT);

    drawText(fontBody_, tr("[A] Update jetzt installieren   [B] Später",
                           "[A] Install update now   [B] Later"),
             mx + 32, my + mh - 48, COL_ACCENT);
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

    std::string title = isTitleInstall_
        ? tr("Installiere Spiel...", "Installing game...")
        : tr("Download läuft...", "Downloading...");
    SDL_Color titleCol = COL_TEXT;
    if (finished) {
        if (success) {
            if (isSelfUpdateDownload_) {
                title = tr("Update installiert! Bitte App neu starten.", "Update installed! Please restart the app.");
            } else if (isTitleInstall_) {
                title = tr("Installation abgeschlossen! Spiel im HOME-Menü.", "Installation complete! Check HOME Menu.");
            } else {
                title = tr("Download abgeschlossen!", "Download complete!");
            }
            titleCol = COL_GREEN;
        } else if (cancelled) {
            title = isTitleInstall_
                ? tr("Installation abgebrochen.", "Installation cancelled.")
                : tr("Download abgebrochen.", "Download cancelled.");
            titleCol = COL_AMBER;
        } else {
            title = isTitleInstall_
                ? tr("Installation fehlgeschlagen", "Installation failed")
                : tr("Download fehlgeschlagen", "Download failed");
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

    std::string hint;
    if (active) {
        hint = tr("[B] Download abbrechen", "[B] Cancel download");
    } else if (finished && success && isSelfUpdateDownload_) {
        hint = envHasNextLoad()
            ? tr("[A] App jetzt neu starten   [B] Schließen", "[A] Restart app now   [B] Close")
            : tr("[A] / [B] Schließen (bitte manuell neu starten)", "[A] / [B] Close (please restart manually)");
    } else {
        hint = tr("[A] / [B] Schließen", "[A] / [B] Close");
    }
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
