#include "http_source.hpp"

#include <algorithm>
#include <cstring>

namespace {

struct ReadExactCtx {
    uint8_t* dst = nullptr;
    size_t capacity = 0;
    size_t written = 0;
    bool overflow = false;
};

size_t readExactCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<ReadExactCtx*>(userdata);
    size_t total = size * nmemb;
    if (ctx->written + total > ctx->capacity) {
        ctx->overflow = true;
        return 0;
    }
    std::memcpy(ctx->dst + ctx->written, ptr, total);
    ctx->written += total;
    return total;
}

struct StreamCtx {
    const std::function<bool(const uint8_t*, size_t, std::string&)>* onChunk = nullptr;
    std::atomic<bool>* cancelFlag = nullptr;
    std::string err;
    bool failed = false;
};

size_t streamCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<StreamCtx*>(userdata);
    if (ctx->cancelFlag && ctx->cancelFlag->load()) {
        return 0;
    }
    size_t total = size * nmemb;
    if (total == 0) return 0;
    if (!(*ctx->onChunk)(static_cast<const uint8_t*>(ptr), total, ctx->err)) {
        ctx->failed = true;
        return 0;
    }
    return total;
}

} // namespace

HttpSource::HttpSource(const AppConfig& cfg, std::string url)
    : cfg_(cfg), url_(std::move(url)) {}

HttpSource::~HttpSource() {
    if (headers_) {
        curl_slist_free_all(headers_);
        headers_ = nullptr;
    }
    if (curl_) {
        curl_easy_cleanup(curl_);
        curl_ = nullptr;
    }
}

bool HttpSource::ensureCurl(std::string& errOut) {
    if (!curl_) {
        curl_ = curl_easy_init();
        if (!curl_) {
            errOut = "Failed to initialize CURL";
            return false;
        }
    } else {
        curl_easy_reset(curl_);
    }

    if (headers_) {
        curl_slist_free_all(headers_);
        headers_ = nullptr;
    }
    if (!cfg_.consoleSerial.empty()) {
        std::string h = "X-Switch-Serial: " + cfg_.consoleSerial;
        headers_ = curl_slist_append(headers_, h.c_str());
    }

    curl_easy_setopt(curl_, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl_, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl_, CURLOPT_USERAGENT, "NeoCatalog/2.6.0 (Nintendo Switch)");
    curl_easy_setopt(curl_, CURLOPT_URL, url_.c_str());
    if (headers_) {
        curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, headers_);
    }
    if (!cfg_.verifySsl) {
        curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, 0L);
    }
    return true;
}

bool HttpSource::readExact(uint64_t offset, void* outBuf, size_t size, std::string& errOut) {
    if (size == 0) return true;
    if (!ensureCurl(errOut)) return false;

    std::string range = std::to_string(offset) + "-" + std::to_string(offset + size - 1);
    ReadExactCtx ctx{static_cast<uint8_t*>(outBuf), size, 0, false};
    char errBuf[CURL_ERROR_SIZE] = {0};

    curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl_, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, readExactCb);
    curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl_, CURLOPT_ERRORBUFFER, errBuf);

    CURLcode res = curl_easy_perform(curl_);
    long httpCode = 0;
    curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &httpCode);

    if (res != CURLE_OK) {
        errOut = (errBuf[0] != '\0') ? errBuf : curl_easy_strerror(res);
        return false;
    }
    if (httpCode != 206 && httpCode != 200) {
        errOut = "HTTP " + std::to_string(httpCode) + " during range read";
        return false;
    }
    if (ctx.overflow || ctx.written != size) {
        errOut = "Short range read: expected " + std::to_string(size) + ", got " + std::to_string(ctx.written);
        return false;
    }
    return true;
}

bool HttpSource::streamRange(
    uint64_t offset,
    uint64_t size,
    const std::function<bool(const uint8_t*, size_t, std::string&)>& onChunk,
    std::atomic<bool>& cancelFlag,
    std::string& errOut
) {
    if (size == 0) return true;
    if (!ensureCurl(errOut)) return false;

    std::string range = std::to_string(offset) + "-" + std::to_string(offset + size - 1);
    StreamCtx ctx{&onChunk, &cancelFlag, "", false};
    char errBuf[CURL_ERROR_SIZE] = {0};

    curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 0L);
    curl_easy_setopt(curl_, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, streamCb);
    curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl_, CURLOPT_ERRORBUFFER, errBuf);

    CURLcode res = curl_easy_perform(curl_);
    long httpCode = 0;
    curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &httpCode);

    if (cancelFlag.load()) {
        errOut = "Cancelled";
        return false;
    }
    if (ctx.failed) {
        errOut = ctx.err.empty() ? "Stream consumer failed" : ctx.err;
        return false;
    }
    if (res != CURLE_OK) {
        errOut = (errBuf[0] != '\0') ? errBuf : curl_easy_strerror(res);
        return false;
    }
    if (httpCode != 206 && httpCode != 200) {
        errOut = "HTTP " + std::to_string(httpCode) + " during stream";
        return false;
    }
    return true;
}
