// Files and names, the same on every platform. Paths go through UTF-8.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace core {
std::filesystem::path pathFromUtf8(const std::string&);
std::string toUtf8(const std::filesystem::path&);
std::vector<uint8_t> readFile(const std::filesystem::path&, size_t limit); // empty on failure
bool writeFile(const std::filesystem::path&, const void* data, size_t size); // whole or not at all
std::filesystem::path homeFolder();

std::string lower(std::string);                       // ASCII only
std::string cleanUtf8(const std::string&);            // replaces control characters and broken sequences
std::string safeFileName(const std::string&);         // without folders or characters a file system refuses

bool isSidName(const std::string& fileName);
bool isTuneName(const std::string& fileName);         // SID tunes, modules and samples
// mod.Title and Title.mod both become {Title, mod}.
std::pair<std::string, std::string> plainName(const std::string& fileName);

struct FileEntry {
    std::string name, detail;
    std::filesystem::path path;
    bool folder = false;
};
// Folders first. False when it cannot be read. `all` lists files that do not look like tunes as well.
bool listFolder(const std::filesystem::path&, std::vector<FileEntry>&, bool all = false);
}
