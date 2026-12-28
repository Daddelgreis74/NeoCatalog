#pragma once

#include <cstdint>
#include <string>

struct AppConfig {
    std::string serverUrl = "http://192.168.178.100:30480";
    std::string downloadDir = "sdmc:/switch/Switch-Game-Katalog/downloads";
    std::string language = "de"; // "de" or "en"
    std::string installTarget = "sd"; // "sd", "nand", or "download"
    bool verifySsl = false;
};

constexpr const char* APP_BASE_DIR = "sdmc:/switch/Switch-Game-Katalog";
constexpr const char* APP_CACHE_DIR = "sdmc:/switch/Switch-Game-Katalog/cache";
constexpr const char* APP_CONFIG_PATH = "sdmc:/switch/Switch-Game-Katalog/config.json";

bool ensureDirRecursive(const std::string& path);
std::string sanitizeFileName(const std::string& name);
std::string normalizeServerUrl(const std::string& url);
bool loadConfig(AppConfig& out);
bool saveConfig(const AppConfig& cfg);
std::string formatBytes(uint64_t bytes);
void clearCoverCache();
