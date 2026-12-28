#include "api_client.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <curl/curl.h>
#include <jansson.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

size_t writeToStringCallback(void* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total = size * nmemb;
    auto* str = static_cast<std::string*>(userdata);
    str->append(static_cast<const char*>(ptr), total);
    return total;
}

struct FileWriteContext {
    FILE* fp = nullptr;
    bool writeError = false;
    int lastErrno = 0;
};

size_t writeToFileCallback(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<FileWriteContext*>(userdata);
    size_t written = std::fwrite(ptr, size, nmemb, ctx->fp);
    if (written != nmemb) {
        ctx->writeError = true;
        ctx->lastErrno = errno;
        return 0;
    }
    return size * written;
}

struct ProgressContext {
    DownloadState* state = nullptr;
    std::atomic<bool>* cancelFlag = nullptr;
    std::chrono::steady_clock::time_point lastUpdate;
    uint64_t lastBytes = 0;
    double smoothedSpeed = 0.0;
};

int xferInfoCallback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t, curl_off_t) {
    auto* ctx = static_cast<ProgressContext*>(clientp);
    if (ctx->cancelFlag && ctx->cancelFlag->load()) {
        return 1; // abort transfer
    }

    auto now = std::chrono::steady_clock::now();
    double elapsedSec = std::chrono::duration<double>(now - ctx->lastUpdate).count();
    if (elapsedSec >= 0.25 || (dltotal > 0 && dlnow >= dltotal)) {
        uint64_t curBytes = dlnow > 0 ? static_cast<uint64_t>(dlnow) : 0;
        uint64_t totBytes = dltotal > 0 ? static_cast<uint64_t>(dltotal) : 0;
        if (elapsedSec > 0.05) {
            double instantSpeed = static_cast<double>(curBytes >= ctx->lastBytes ? (curBytes - ctx->lastBytes) : 0) / elapsedSec;
            ctx->smoothedSpeed = (ctx->smoothedSpeed <= 0.0) ? instantSpeed : (ctx->smoothedSpeed * 0.7 + instantSpeed * 0.3);
            ctx->lastUpdate = now;
            ctx->lastBytes = curBytes;
        }
        std::lock_guard<std::mutex> lock(ctx->state->mutex);
        ctx->state->downloadedBytes = curBytes;
        if (totBytes > 0) {
            ctx->state->totalBytes = totBytes;
        }
        ctx->state->speedBytesPerSec = ctx->smoothedSpeed;
    }
    return 0;
}

void configureCommonCurl(CURL* curl, const AppConfig& cfg, long timeoutSec) {
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Gamestore-nro/1.0.0 (Nintendo Switch)");
    if (!cfg.verifySsl) {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }
}

std::string urlEncode(CURL* curl, const std::string& value) {
    char* esc = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.size()));
    if (!esc) return value;
    std::string out(esc);
    curl_free(esc);
    return out;
}

bool httpGetString(const AppConfig& cfg, const std::string& url, std::string& bodyOut, long& httpCodeOut, std::string& errOut, long timeoutSec = 15L) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        errOut = "curl_easy_init failed";
        return false;
    }

    bodyOut.clear();
    char errBuf[CURL_ERROR_SIZE] = {0};
    configureCommonCurl(curl, cfg, timeoutSec);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToStringCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bodyOut);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);

    CURLcode res = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCodeOut);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        errOut = (errBuf[0] != '\0') ? errBuf : curl_easy_strerror(res);
        return false;
    }
    if (httpCodeOut < 200 || httpCodeOut >= 300) {
        errOut = "HTTP " + std::to_string(httpCodeOut);
        return false;
    }
    return true;
}

std::string jsonStr(json_t* obj, const char* key, const std::string& fallback = "") {
    json_t* v = json_object_get(obj, key);
    if (json_is_string(v)) return json_string_value(v);
    return fallback;
}

uint64_t jsonU64(json_t* obj, const char* key, uint64_t fallback = 0) {
    json_t* v = json_object_get(obj, key);
    if (json_is_integer(v)) {
        json_int_t iv = json_integer_value(v);
        return iv > 0 ? static_cast<uint64_t>(iv) : 0;
    }
    if (json_is_real(v)) {
        double dv = json_real_value(v);
        return dv > 0 ? static_cast<uint64_t>(dv) : 0;
    }
    return fallback;
}

int jsonInt(json_t* obj, const char* key, int fallback = 0) {
    json_t* v = json_object_get(obj, key);
    if (json_is_integer(v)) return static_cast<int>(json_integer_value(v));
    if (json_is_real(v)) return static_cast<int>(json_real_value(v));
    return fallback;
}

double jsonDouble(json_t* obj, const char* key, double fallback = 0.0) {
    json_t* v = json_object_get(obj, key);
    if (json_is_number(v)) return json_number_value(v);
    return fallback;
}

std::vector<std::string> jsonStringArray(json_t* obj, const char* key) {
    std::vector<std::string> out;
    json_t* arr = json_object_get(obj, key);
    if (!json_is_array(arr)) return out;
    size_t idx;
    json_t* val;
    json_array_foreach(arr, idx, val) {
        if (json_is_string(val)) {
            out.emplace_back(json_string_value(val));
        }
    }
    return out;
}

GameSummary parseGameSummary(json_t* item) {
    GameSummary g;
    g.titleId = jsonStr(item, "titleId");
    g.title = jsonStr(item, "title", g.titleId);
    g.publisher = jsonStr(item, "publisher");
    g.releaseDate = jsonStr(item, "releaseDate");
    g.descriptionEn = jsonStr(item, "descriptionEn");
    g.descriptionDe = jsonStr(item, "descriptionDe");
    g.icon = jsonStr(item, "icon");
    g.categories = jsonStringArray(item, "categories");
    g.languages = jsonStringArray(item, "languages");
    g.baseSize = jsonU64(item, "baseSize");
    g.totalSize = jsonU64(item, "totalSize");
    g.ratingAvg = jsonDouble(item, "ratingAvg");
    g.ratingCount = jsonInt(item, "ratingCount");
    g.updatesCount = jsonInt(item, "updatesCount");
    g.dlcsCount = jsonInt(item, "dlcsCount");
    return g;
}

bool fileExistsNonEmpty(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size > 0;
}

} // namespace

CatalogPage ApiClient::fetchCatalog(
    const AppConfig& cfg,
    int page,
    int limit,
    const std::string& search,
    const std::string& category,
    const std::string& sortBy,
    const std::string& sortOrder
) {
    CatalogPage res;
    res.page = page;
    res.limit = limit;

    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = "Failed to initialize CURL";
        return res;
    }

    std::string url = cfg.serverUrl + "/api/catalog?p=" + std::to_string(page) +
                      "&limit=" + std::to_string(limit) +
                      "&sb=" + urlEncode(curl, sortBy) +
                      "&so=" + urlEncode(curl, sortOrder);
    if (!search.empty()) {
        url += "&s=" + urlEncode(curl, search);
    }
    if (!category.empty()) {
        url += "&c=" + urlEncode(curl, category);
    }
    curl_easy_cleanup(curl);

    std::string body;
    long httpCode = 0;
    std::string err;
    if (!httpGetString(cfg, url, body, httpCode, err, 15L)) {
        res.error = err;
        return res;
    }

    json_error_t jerr;
    json_t* root = json_loads(body.c_str(), 0, &jerr);
    if (!root || !json_is_object(root)) {
        if (root) json_decref(root);
        res.error = "Invalid JSON response from server";
        return res;
    }

    json_t* km = json_object_get(root, "keysMissing");
    res.keysMissing = json_is_true(km);
    res.total = jsonInt(root, "total");
    res.totalGamesInLibrary = jsonInt(root, "totalGamesInLibrary", res.total);
    res.totalLibrarySizeBytes = jsonU64(root, "totalLibrarySizeBytes");
    res.page = jsonInt(root, "page", page);
    res.limit = jsonInt(root, "limit", limit);
    res.totalPages = jsonInt(root, "totalPages", 1);
    if (res.totalPages < 1) res.totalPages = 1;
    res.availableCategories = jsonStringArray(root, "availableCategories");
    res.availableLanguages = jsonStringArray(root, "availableLanguages");

    json_t* items = json_object_get(root, "items");
    if (json_is_array(items)) {
        size_t idx;
        json_t* val;
        json_array_foreach(items, idx, val) {
            if (json_is_object(val)) {
                res.items.push_back(parseGameSummary(val));
            }
        }
    }

    json_decref(root);
    return res;
}

bool ApiClient::fetchGameDetails(
    const AppConfig& cfg,
    const std::string& titleId,
    GameDetails& out,
    std::string& errorOut
) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        errorOut = "Failed to initialize CURL";
        return false;
    }
    std::string url = cfg.serverUrl + "/api/games/" + urlEncode(curl, titleId) + "?lang=" + urlEncode(curl, cfg.language);
    curl_easy_cleanup(curl);

    std::string body;
    long httpCode = 0;
    if (!httpGetString(cfg, url, body, httpCode, errorOut, 15L)) {
        return false;
    }

    json_error_t jerr;
    json_t* root = json_loads(body.c_str(), 0, &jerr);
    if (!root || !json_is_object(root)) {
        if (root) json_decref(root);
        errorOut = "Invalid JSON response";
        return false;
    }

    out.summary = parseGameSummary(root);
    out.players = jsonStr(root, "players");
    out.files.clear();

    json_t* files = json_object_get(root, "files");
    if (json_is_array(files)) {
        size_t idx;
        json_t* val;
        json_array_foreach(files, idx, val) {
            if (!json_is_object(val)) continue;
            GameFile gf;
            gf.dbKey = jsonStr(val, "dbKey");
            gf.titleId = jsonStr(val, "titleId");
            gf.fileName = jsonStr(val, "fileName");
            gf.fileSize = jsonU64(val, "fileSize");
            gf.type = jsonStr(val, "type", "Base");
            gf.version = jsonStr(val, "version", "0");
            gf.nestedPath = jsonStr(val, "nestedPath");
            out.files.push_back(std::move(gf));
        }
    }

    json_decref(root);
    return true;
}

bool ApiClient::fetchTaxonomy(
    const AppConfig& cfg,
    std::vector<std::string>& categoriesOut,
    std::string& errorOut
) {
    std::string url = cfg.serverUrl + "/api/taxonomy";
    std::string body;
    long httpCode = 0;
    if (!httpGetString(cfg, url, body, httpCode, errorOut, 10L)) {
        return false;
    }

    json_error_t jerr;
    json_t* root = json_loads(body.c_str(), 0, &jerr);
    if (!root || !json_is_object(root)) {
        if (root) json_decref(root);
        errorOut = "Invalid JSON";
        return false;
    }

    categoriesOut = jsonStringArray(root, "categories");
    json_decref(root);
    return true;
}

bool ApiClient::testConnection(
    const AppConfig& cfg,
    int& totalGamesOut,
    std::string& errorOut
) {
    CatalogPage page = fetchCatalog(cfg, 1, 1, "", "", "release_date", "desc");
    if (!page.error.empty()) {
        errorOut = page.error;
        return false;
    }
    totalGamesOut = page.totalGamesInLibrary;
    return true;
}

std::string ApiClient::downloadCoverToCache(
    const AppConfig& cfg,
    const std::string& iconRelPath,
    const std::string& titleId
) {
    if (iconRelPath.empty() || titleId.empty()) return "";
    ensureDirRecursive(APP_CACHE_DIR);

    std::string ext = ".jpg";
    size_t dotPos = iconRelPath.rfind('.');
    if (dotPos != std::string::npos) {
        std::string candidate = iconRelPath.substr(dotPos);
        if (candidate == ".png" || candidate == ".jpg" || candidate == ".jpeg" || candidate == ".webp") {
            ext = candidate;
        }
    }

    std::string safeId = sanitizeFileName(titleId);
    std::string cachePath = std::string(APP_CACHE_DIR) + "/" + safeId + ext;
    if (fileExistsNonEmpty(cachePath)) {
        return cachePath;
    }

    std::string url;
    if (iconRelPath.rfind("http://", 0) == 0 || iconRelPath.rfind("https://", 0) == 0) {
        url = iconRelPath;
    } else if (iconRelPath[0] == '/') {
        url = cfg.serverUrl + iconRelPath;
    } else {
        url = cfg.serverUrl + "/" + iconRelPath;
    }

    std::string partPath = cachePath + ".part";
    FILE* fp = std::fopen(partPath.c_str(), "wb");
    if (!fp) return "";

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::fclose(fp);
        unlink(partPath.c_str());
        return "";
    }

    FileWriteContext wctx{fp, false, 0};
    configureCommonCurl(curl, cfg, 15L);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToFileCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &wctx);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(curl);
    std::fclose(fp);

    if (res != CURLE_OK || wctx.writeError || httpCode < 200 || httpCode >= 300 || !fileExistsNonEmpty(partPath)) {
        unlink(partPath.c_str());
        return "";
    }

    unlink(cachePath.c_str());
    if (std::rename(partPath.c_str(), cachePath.c_str()) != 0) {
        unlink(partPath.c_str());
        return "";
    }
    return cachePath;
}

bool ApiClient::downloadGameFile(
    const AppConfig& cfg,
    const std::string& dbKey,
    const std::string& fileName,
    DownloadState& state,
    std::atomic<bool>& cancelFlag
) {
    if (!ensureDirRecursive(cfg.downloadDir)) {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        state.errorMessage = "Could not create download directory: " + cfg.downloadDir;
        return false;
    }

    std::string cleanName = sanitizeFileName(fileName);
    std::string finalPath = cfg.downloadDir;
    if (finalPath.back() != '/') finalPath.push_back('/');
    finalPath += cleanName;
    std::string partPath = finalPath + ".part";

    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.destPath = finalPath;
    }

    FILE* fp = std::fopen(partPath.c_str(), "wb");
    if (!fp) {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        state.errorMessage = "Cannot open file for writing: " + partPath;
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::fclose(fp);
        unlink(partPath.c_str());
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        state.errorMessage = "Failed to initialize CURL";
        return false;
    }

    std::string url = cfg.serverUrl + "/api/download/" + urlEncode(curl, dbKey);
    char errBuf[CURL_ERROR_SIZE] = {0};
    FileWriteContext wctx{fp, false, 0};
    ProgressContext pctx;
    pctx.state = &state;
    pctx.cancelFlag = &cancelFlag;
    pctx.lastUpdate = std::chrono::steady_clock::now();

    configureCommonCurl(curl, cfg, 0L); // no total timeout for large game files
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToFileCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &wctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferInfoCallback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &pctx);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(curl);
    std::fclose(fp);

    if (cancelFlag.load()) {
        unlink(partPath.c_str());
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        state.cancelled = true;
        state.errorMessage = "";
        return false;
    }

    if (wctx.writeError) {
        unlink(partPath.c_str());
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        if (wctx.lastErrno == EFBIG || wctx.lastErrno == ENOSPC) {
            state.errorMessage = "SD write error (disk full or FAT32 4GB file limit): " + std::string(std::strerror(wctx.lastErrno));
        } else {
            state.errorMessage = "SD write error: " + std::string(std::strerror(wctx.lastErrno));
        }
        return false;
    }

    if (res != CURLE_OK || httpCode < 200 || httpCode >= 300) {
        unlink(partPath.c_str());
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        if (res != CURLE_OK) {
            state.errorMessage = (errBuf[0] != '\0') ? errBuf : curl_easy_strerror(res);
        } else {
            state.errorMessage = "Server returned HTTP " + std::to_string(httpCode);
        }
        return false;
    }

    unlink(finalPath.c_str());
    if (std::rename(partPath.c_str(), finalPath.c_str()) != 0) {
        unlink(partPath.c_str());
        std::lock_guard<std::mutex> lock(state.mutex);
        state.active = false;
        state.finished = true;
        state.success = false;
        state.errorMessage = "Failed to rename .part file on SD card";
        return false;
    }

    std::lock_guard<std::mutex> lock(state.mutex);
    state.active = false;
    state.finished = true;
    state.success = true;
    if (state.totalBytes > 0) {
        state.downloadedBytes = state.totalBytes;
    }
    return true;
}
