#include "config.hpp"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <jansson.h>
#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

bool ensureDirRecursive(const std::string& path) {
    if (path.empty()) return false;

    std::string normalized = path;
    while (normalized.size() > 1 && normalized.back() == '/') {
        if (normalized.size() >= 6 && normalized.substr(normalized.size() - 6) == "sdmc:/") {
            break;
        }
        normalized.pop_back();
    }

    size_t startPos = 0;
    if (normalized.rfind("sdmc:/", 0) == 0) {
        startPos = 6;
    } else if (normalized[0] == '/') {
        startPos = 1;
    }

    for (size_t i = startPos; i <= normalized.size(); ++i) {
        if (i == normalized.size() || normalized[i] == '/') {
            std::string sub = normalized.substr(0, i);
            if (!sub.empty() && sub != "sdmc:") {
                if (mkdir(sub.c_str(), 0777) != 0 && errno != EEXIST) {
                    return false;
                }
            }
        }
    }
    return true;
}

std::string sanitizeFileName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char c : name) {
        if (c < 32 || c == '\\' || c == '/' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    if (out.empty()) {
        out = "download.bin";
    }
    return out;
}

std::string normalizeServerUrl(const std::string& url) {
    std::string s = url;
    size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = s.find_last_not_of(" \t\r\n");
    s = s.substr(first, last - first + 1);

    if (s.rfind("http://", 0) != 0 && s.rfind("https://", 0) != 0) {
        s = "http://" + s;
    }
    while (s.size() > 8 && s.back() == '/') {
        s.pop_back();
    }

    // Strip browser SPA language/API suffixes if user pasted e.g. http://host:30480/de
    size_t schemeEnd = s.find("://");
    size_t pathStart = (schemeEnd != std::string::npos) ? s.find('/', schemeEnd + 3) : std::string::npos;
    if (pathStart != std::string::npos) {
        std::string path = s.substr(pathStart);
        if (path == "/de" || path == "/en" ||
            path.rfind("/de/", 0) == 0 || path.rfind("/en/", 0) == 0 ||
            path.rfind("/api/", 0) == 0 || path == "/api") {
            s = s.substr(0, pathStart);
        }
    }
    return s;
}

std::string detectSwitchSerial() {
    SetSysSerialNumber serial{};
    Result rc = setsysInitialize();
    if (R_FAILED(rc)) {
        return "";
    }
    rc = setsysGetSerialNumber(&serial);
    setsysExit();
    if (R_FAILED(rc)) {
        return "";
    }
    size_t len = strnlen(serial.number, sizeof(serial.number));
    std::string out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = static_cast<unsigned char>(serial.number[i]);
        if (std::isalnum(ch)) {
            out.push_back(static_cast<char>(std::toupper(ch)));
        }
    }
    return (out.size() >= 8) ? out : "";
}

bool loadConfig(AppConfig& out) {
    ensureDirRecursive(APP_BASE_DIR);
    ensureDirRecursive(APP_CACHE_DIR);

    json_error_t err;
    json_t* root = json_load_file(APP_CONFIG_PATH, 0, &err);
    bool migratedFromLegacy = false;
    if (!root || !json_is_object(root)) {
        if (root) json_decref(root);
        root = json_load_file("sdmc:/switch/Switch-Game-Katalog/config.json", 0, &err);
        if (root && json_is_object(root)) {
            migratedFromLegacy = true;
        } else {
            if (root) json_decref(root);
            root = json_load_file("sdmc:/switch/Gamestore/config.json", 0, &err);
            if (root && json_is_object(root)) {
                migratedFromLegacy = true;
            } else {
                if (root) json_decref(root);
                out.consoleSerial = detectSwitchSerial();
                saveConfig(out);
                return false;
            }
        }
    }

    if (json_t* v = json_object_get(root, "serverUrl"); json_is_string(v)) {
        std::string norm = normalizeServerUrl(json_string_value(v));
        if (!norm.empty()) out.serverUrl = norm;
    }
    if (json_t* v = json_object_get(root, "downloadDir"); json_is_string(v)) {
        std::string dir = json_string_value(v);
        if (!dir.empty()) {
            if (migratedFromLegacy && (dir == "sdmc:/switch/Switch-Game-Katalog/downloads" || dir == "sdmc:/switch/Gamestore/downloads")) {
                dir = out.downloadDir;
            }
            out.downloadDir = dir;
        }
    }
    if (json_t* v = json_object_get(root, "language"); json_is_string(v)) {
        std::string lang = json_string_value(v);
        if (lang == "en" || lang == "de") out.language = lang;
    }
    if (json_t* v = json_object_get(root, "installTarget"); json_is_string(v)) {
        std::string t = json_string_value(v);
        if (t == "sd" || t == "nand" || t == "download") out.installTarget = t;
    }
    if (json_t* v = json_object_get(root, "verifySsl"); json_is_boolean(v)) {
        out.verifySsl = json_boolean_value(v);
    }
    if (json_t* v = json_object_get(root, "consoleSerial"); json_is_string(v)) {
        out.consoleSerial = json_string_value(v);
    }

    bool serialDetected = false;
    if (out.consoleSerial.empty()) {
        out.consoleSerial = detectSwitchSerial();
        serialDetected = !out.consoleSerial.empty();
    }

    json_decref(root);
    if (migratedFromLegacy || serialDetected) {
        saveConfig(out);
    }
    return true;
}

bool saveConfig(const AppConfig& cfg) {
    ensureDirRecursive(APP_BASE_DIR);

    json_t* root = json_object();
    json_object_set_new(root, "serverUrl", json_string(cfg.serverUrl.c_str()));
    json_object_set_new(root, "downloadDir", json_string(cfg.downloadDir.c_str()));
    json_object_set_new(root, "language", json_string(cfg.language.c_str()));
    json_object_set_new(root, "installTarget", json_string(cfg.installTarget.c_str()));
    json_object_set_new(root, "verifySsl", json_boolean(cfg.verifySsl));
    if (!cfg.consoleSerial.empty()) {
        json_object_set_new(root, "consoleSerial", json_string(cfg.consoleSerial.c_str()));
    }

    int res = json_dump_file(root, APP_CONFIG_PATH, JSON_INDENT(2));
    json_decref(root);
    return res == 0;
}

std::string formatBytes(uint64_t bytes) {
    char buf[64];
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    if (bytes >= static_cast<uint64_t>(gb)) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / gb);
    } else if (bytes >= static_cast<uint64_t>(mb)) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / mb);
    } else if (bytes >= static_cast<uint64_t>(kb)) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / kb);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

void clearCoverCache() {
    DIR* dir = opendir(APP_CACHE_DIR);
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = std::string(APP_CACHE_DIR) + "/" + name;
        unlink(full.c_str());
    }
    closedir(dir);
}
