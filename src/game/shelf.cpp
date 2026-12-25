#include "game/shelf.h"
#include "core/files.h"
#include "../../third_party/openmpt/include/miniz/miniz.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>

namespace game {
namespace {
struct Kind { System system; const char* endings; const char* tunes; const char* core; }; // all of these emulators are GPL
const Kind kinds[] = {
    {System::C64, " prg d64 t64 crt tap g64 ", " sid psid rsid mus ", "vice_x64"},
    {System::Amiga, " adf ipf hdf ", " mod ahx hvl ", "puae"},
    {System::Nes, " nes ", " nsf nsfe ", "nestopia"},
    {System::GameBoy, " gb gbc ", " gbs ", "gambatte"},
    {System::Snes, " sfc smc ", " spc ", "bsnes_mercury_balanced"},
    {System::MegaDrive, " md gen smd ", " vgm vgz ", "blastem"},
    {System::Spectrum, " tzx z80 sna ", " ay ", "fuse"},
    {System::Atari8, " atr xex ", " sap ", "atari800"},
    {System::PcEngine, " pce ", " hes ", "mednafen_pce_fast"},
};
bool among(const char* list, const std::string& what) { return !what.empty() && std::string(list).find(" " + what + " ") != std::string::npos; }
std::string ending(const std::filesystem::path& p) { auto e = core::lower(core::toUtf8(p.extension())); return e.empty() ? e : e.substr(1); }
}

bool Shelf::isGame(const std::string& name) {
    const auto type = ending(core::pathFromUtf8(name));
    for (const auto& k : kinds) if (among(k.endings, type)) return true;
    return false;
}
bool Shelf::isEmulator(const std::string& name) {
    for (const auto& k : kinds) if (name.rfind(std::string(k.core) + "_libretro", 0) == 0 && among(" so dll dylib ", ending(core::pathFromUtf8(name)))) return true;
    return false;
}
bool Shelf::unzip(const std::vector<uint8_t>& zip, std::string& name, std::vector<uint8_t>& data) {
    mz_zip_archive z{};
    if (!mz_zip_reader_init_mem(&z, zip.data(), zip.size(), 0)) return false;
    bool found = false;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z) && !found; ++i) {
        mz_zip_archive_file_stat about;
        if (!mz_zip_reader_file_stat(&z, i, &about) || about.m_is_directory || !about.m_uncomp_size || about.m_uncomp_size > (32u << 20)) continue;
        std::string inside = about.m_filename;
        if (const auto at = inside.find_last_of("/\\"); at != std::string::npos) inside.erase(0, at + 1);
        if (!isGame(inside) && !isEmulator(inside)) continue;
        data.resize(size_t(about.m_uncomp_size));
        if (mz_zip_reader_extract_to_mem(&z, i, data.data(), data.size(), 0)) { name = inside; found = true; }
    }
    mz_zip_reader_end(&z);
    return found;
}

int Shelf::diskOf(const std::string& name, std::string& rest) {
    rest = name;
    int disk = 0, side = 0;
    for (const char* word : {"disk ", "disc ", "side "}) {
        const auto s = core::lower(rest);
        const auto at = s.find("(" + std::string(word)), end = s.find(')', at == std::string::npos ? 0 : at);
        if (at == std::string::npos || end == std::string::npos) continue;
        const auto inside = s.substr(at + 1, end - at - 1);    // disk 1 of 2, disk 1 side b, side a
        const auto number = [&](size_t from) {
            const char c = from < inside.size() ? inside[from] : ' ';
            if (std::isdigit(static_cast<unsigned char>(c))) return std::atoi(inside.c_str() + from);
            return c >= 'a' && c <= 'j' && (from + 1 == inside.size() || inside[from + 1] == ' ') ? c - 'a' + 1 : 0;
        };
        const int n = number(5);
        if (!n) continue;
        if (word[0] == 's') side = n;
        else {
            disk = n;
            if (const auto other = inside.find("side "); other != std::string::npos) side = number(other + 5);
        }
        rest.erase(at, end - at + 1);
    }
    return disk || side ? std::max(disk, 1) * 10 + std::max(side - 1, 0) : 0;
}

std::string Shelf::plain(const std::string& name) {
    std::string s = core::lower(name.substr(0, name.find_first_of("([")));
    for (auto& c : s) if (c == '_') c = ' ';
    for (const char* a : {"the ", "a "}) if (s.rfind(a, 0) == 0) { s.erase(0, std::string(a).size()); break; }
    if (const auto at = s.find(", the"); at != std::string::npos) s.erase(at, 5);
    std::string out;
    for (unsigned char c : s) if (std::isalnum(c) || c >= 0x80) out += char(c);
    return out;
}

void Shelf::open(const std::filesystem::path& where, const std::vector<std::filesystem::path>& emulators, const std::atomic<bool>* stop) {
    games.clear();
    count = 0;
    cores = emulators;
    std::error_code e;
    std::map<std::string, std::map<int, std::filesystem::path>> sets; // disks that belong together, by folder and what else their names say
    using Walk = std::filesystem::recursive_directory_iterator;
    for (Walk i(where, std::filesystem::directory_options::skip_permission_denied, e), end; !e && i != end && !(stop && *stop); i.increment(e)) {
        if (!i->is_regular_file(e)) continue;
        const auto type = ending(i->path());
        for (const auto& k : kinds) {
            if (!among(k.endings, type)) continue;
            const auto name = core::toUtf8(i->path().stem());
            // Of several, the plainest name is most likely the game as it was sold; and programs start faster than disks.
            const int rank = int(name.size()) + (type == "tap" || type == "tzx" ? 100 : 0);
            std::string rest;
            const int disk = diskOf(name, rest);
            if (disk) sets[core::toUtf8(i->path().parent_path() / core::pathFromUtf8(rest)) + "." + type].emplace(disk, i->path());
            auto& g = games[k.system][plain(name)];
            if (g.file.empty()) ++count;
            const int late = disk > 10 ? 1000 * disk : 0; // the first disk stands for the game
            if (g.file.empty() || rank + late < g.rank) g = {i->path(), name, rank + late, {}};
        }
    }
    for (auto& system : games) for (auto& [plainName, g] : system.second) {
        std::string rest;
        if (!diskOf(g.name, rest)) continue;
        const auto& set = sets[core::toUtf8(g.file.parent_path() / core::pathFromUtf8(rest)) + "." + ending(g.file)];
        if (set.size() > 1) for (const auto& [n, file] : set) g.disks.push_back(file);
    }
}

Found Shelf::find(const std::string& title, const std::string& fileName, const std::string& type) const {
    for (const auto& k : kinds) {
        if (!among(k.tunes, core::lower(type))) continue;
        const auto shelf = games.find(k.system);
        if (shelf == games.end()) return {};
        std::filesystem::path core;
        for (const auto& folder : cores) for (const char* end : {".so", "_android.so", ".dll", ".dylib"}) {
            const auto p = folder / (std::string(k.core) + "_libretro" + end);
            std::error_code e;
            if (core.empty() && std::filesystem::exists(p, e)) core = p;
        }
        if (core.empty()) return {};
        for (const auto& given : {title, core::toUtf8(core::pathFromUtf8(fileName).stem())}) {
            const auto name = plain(given);
            if (name.size() < 3) continue;
            if (const auto g = shelf->second.find(name); g != shelf->second.end()) return {k.system, g->second.file, core, g->second.name, g->second.disks};
        }
        return {};
    }
    return {};
}
}
