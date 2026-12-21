// A module as it lies on the disk, with the files beside it that it turned out to need.
#pragma once
#include "core/progress.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace pr {

struct ModuleFile {
    std::string name;                                    // also says what it is: mod.title or title.mod
    std::vector<uint8_t> data;
    std::map<std::string, std::vector<uint8_t>> others;  // by lower-case path from its folder; some formats keep samples apart
    std::filesystem::path folder;                        // where to look for them, empty when they came with it

    // A file by the path the replayer uses, in any case of letters, or null. Never one outside the folder.
    const std::vector<uint8_t>* find(const std::string& path);
};
constexpr size_t maxModuleSize = 32 << 20;

using core::Progress;
}
