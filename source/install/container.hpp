#pragma once

#include "http_source.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct ContainerEntry {
    std::string name;
    uint64_t offset = 0;
    uint64_t size = 0;
};

bool parsePfs0(
    HttpSource& src,
    uint64_t baseOffset,
    std::vector<ContainerEntry>& entriesOut,
    std::string& errOut
);

bool parseXciSecureHfs0(
    HttpSource& src,
    std::vector<ContainerEntry>& entriesOut,
    std::string& errOut
);
