#include "core/files.h"
#include "amiga/amiga.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace core {
namespace fs = std::filesystem;

fs::path pathFromUtf8(const std::string& s) { return fs::u8path(s); }
std::string toUtf8(const fs::path& p) { return p.u8string(); }

#ifdef _WIN32
fs::path homeFolder() {
    wchar_t buffer[MAX_PATH]{};
    return SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, buffer)) ? fs::path(buffer) : fs::path(L"C:\\");
}
#else
fs::path homeFolder() {
    const char* home = std::getenv("HOME");
    return home && *home ? fs::path(home) : fs::path("/");
}
#endif

std::vector<uint8_t> readFile(const fs::path& path, size_t limit) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file ? std::streamoff(file.tellg()) : -1;
    if (size <= 0 || uint64_t(size) > limit) return {};
    std::vector<uint8_t> data(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(data.data()), size)) return {};
    return data;
}
bool writeFile(const fs::path& path, const void* data, size_t size) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".part";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(static_cast<const char*>(data), std::streamsize(size));
        file.close();
        if (!file) { fs::remove(temporary, ec); return false; }
    }
    fs::rename(temporary, path, ec);
    if (!ec) return true;
    std::error_code ignored;
    fs::remove(temporary, ignored);
    return false;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

std::string cleanUtf8(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        bool good = n && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = (static_cast<unsigned char>(s[i + k]) & 0xc0) == 0x80;
        if (!good) { out += '?'; ++i; continue; }
        if (n > 1 || (c >= 32 && c != 127)) out.append(s, i, n);
        else out += ' ';
        i += n;
    }
    return out;
}

std::string safeFileName(const std::string& name) {
    const auto slash = name.find_last_of("/\\");
    std::string safe;
    for (char c : slash == std::string::npos ? name : name.substr(slash + 1))
        safe += static_cast<unsigned char>(c) < 32 || std::strchr(":*?\"<>|", c) ? '-' : c;
    while (!safe.empty() && (safe.back() == ' ' || safe.back() == '.')) safe.pop_back();
    if (safe.empty()) safe = "tune";
    if (safe.size() > 200) safe = safe.substr(0, 100) + safe.substr(safe.size() - 60); // both ends say what it is
    return safe;
}

namespace {
// Every name a module goes by, in front on the Amiga and at the end elsewhere
const std::set<std::string>& known() {
    static const std::set<std::string> all = [] {
        std::set<std::string> names = {
            "667", "669", "abk", "amf", "ams", "arch", "c67", "cba", "coco", "dbm", "digi", "dmf", "dsm", "dsym", "dt", "dtm", "emod", "etx", "far", "flt", "fmt", "fnk", "ftm", "gdm",
            "gmc", "gt2", "gtk", "hmn", "hvl", "ice", "imf", "ims", "it", "itgz", "itz", "j2b", "liq", "m15", "masi", "mdl", "mdz", "med", "mfp", "mgt", "mmd0", "mmd1", "mmd2", "mmd3", "mo3",
            "mod", "mptm", "mptmz", "mt2", "mtm", "musx", "nst", "okt", "okta", "plm", "psm", "pt3", "pt36", "ptm", "puma", "rtm", "s3gz", "s3m", "s3z", "sfx", "sfx2", "st26", "stim", "stk",
            "stm", "stp", "stx", "sym", "symmod", "tcb", "uax", "ult", "umx", "unic", "wow", "xm", "xmf", "xmgz", "xmz",
            "8svx", "aif", "aiff", "iff", "wav", "gz", "lha", "lzh", "lzx", "pp", "xz", "zip", "bz2", "mmcmp",
            "sid", "psid", "rsid", "vgm", "vgz", "ym", "sndh",
            "sap", "cmc", "cm3", "cmr", "cms", "dmc", "dlt", "mpt", "mpd", "rmt", "tmc", "tm8", "tm2",
            "ay", "emul", "vtx", "psg", "pt1", "pt2", "stc", "asc", "sqt", "psc", "stp2", "spc", "nsf", "gbs", "hes", "mdx", "kss", "s98", "sgc"};
        for (const auto& p : pr::amigaPrefixes()) names.insert(p);
        return names;
    }();
    return all;
}
}

bool isSidName(const std::string& name) {
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    const auto type = lower(name.substr(dot + 1));
    return type == "sid" || type == "psid" || type == "rsid";
}

std::pair<std::string, std::string> plainName(const std::string& name) {
    const auto first = name.find('.'), last = name.rfind('.');
    if (first == std::string::npos) return {name, ""};
    const bool back = known().count(lower(name.substr(last + 1))); // when both ends could say it, the extension does
    const bool front = !back && known().count(lower(name.substr(0, first)));
    if (!front && !back) return {name, ""};
    std::pair<std::string, std::string> parts = {front ? name.substr(first + 1) : name.substr(0, last), front ? name.substr(0, first) : name.substr(last + 1)};
    if (parts.first.empty()) parts.first = name;
    return parts;
}

bool isTuneName(const std::string& name) {
    const auto first = name.find('.'), last = name.rfind('.');
    if (first == std::string::npos || lower(name) == "readme.md") return false; // .md is also a replayer's name
    return known().count(lower(name.substr(last + 1))) || known().count(lower(name.substr(0, first)));
}

bool listFolder(const fs::path& folder, std::vector<FileEntry>& entries, bool all) {
    std::error_code ec;
    fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    if (ec) return false;
    for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        const auto name = toUtf8(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        if (it->is_directory(ignored)) { entries.push_back({name, "", it->path(), true}); continue; }
        const auto dot = name.find('.');
        if (dot != std::string::npos && (lower(name.substr(0, dot)) == "smpl" || lower(name.substr(name.rfind('.') + 1)) == "ins" || lower(name.substr(name.rfind('.') + 1)) == "pdx")) continue; // the second half of a module
        if (!all && !isTuneName(name)) continue;
        auto [title, type] = plainName(name);
        for (auto& c : type) c = char(std::toupper(static_cast<unsigned char>(c)));
        if (type.size() > 8) type.resize(8);
        entries.push_back({title, type, it->path(), false});
    }
    std::sort(entries.begin(), entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.folder != b.folder) return a.folder;
        const auto x = lower(a.name), y = lower(b.name);
        return x != y ? x < y : a.path < b.path;
    });
    return true;
}
}
