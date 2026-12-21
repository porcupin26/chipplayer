#include "modulefile.h"
#include "library.h"
#include <algorithm>
#include <cctype>

namespace pr {
namespace fs = std::filesystem;
namespace {
constexpr size_t mostFiles = 400;
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
}

const std::vector<uint8_t>* ModuleFile::find(const std::string& path) {
    std::vector<std::string> parts;
    std::string part, key;
    for (char c : path + "/") {
        if (c != '/' && c != '\\') { part += c; continue; }
        if (part == "..") return nullptr;
        if (!part.empty() && part != ".") { parts.push_back(part); key += (key.empty() ? "" : "/") + lower(part); }
        part.clear();
    }
    if (parts.empty()) return nullptr;
    if (key == lower(name)) return &data;
    if (const auto it = others.find(key); it != others.end()) return &it->second;
    if (folder.empty() || others.size() >= mostFiles) return nullptr;
    fs::path at = folder;
    std::error_code ec;
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto wanted = lower(parts[i]);
        bool found = false;
        for (fs::directory_iterator it(at, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (lower(toUtf8(it->path().filename())) != wanted) continue;
            std::error_code ignored;
            if (it->is_directory(ignored) != (i + 1 < parts.size())) continue;
            at = it->path();
            found = true;
            break;
        }
        if (!found) return nullptr;
    }
    auto bytes = readFile(at, maxModuleSize);
    if (bytes.empty()) return nullptr;
    return &(others[key] = std::move(bytes));
}
}
