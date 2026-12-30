#pragma once

#include "../config.hpp"

#include <atomic>
#include <cstdint>
#include <curl/curl.h>
#include <functional>
#include <string>

class HttpSource {
public:
    HttpSource(const AppConfig& cfg, std::string url);
    ~HttpSource();

    HttpSource(const HttpSource&) = delete;
    HttpSource& operator=(const HttpSource&) = delete;

    bool readExact(uint64_t offset, void* outBuf, size_t size, std::string& errOut);

    bool streamRange(
        uint64_t offset,
        uint64_t size,
        const std::function<bool(const uint8_t*, size_t, std::string&)>& onChunk,
        std::atomic<bool>& cancelFlag,
        std::string& errOut
    );

private:
    AppConfig cfg_;
    std::string url_;
    CURL* curl_ = nullptr;
    curl_slist* headers_ = nullptr;

    bool ensureCurl(std::string& errOut);
};
