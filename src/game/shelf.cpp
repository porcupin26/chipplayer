#include "game/shelf.h"
#include "core/files.h"
#include <algorithm>
#include <cctype>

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
    using Walk = std::filesystem::recursive_directory_iterator;
    for (Walk i(where, std::filesystem::directory_options::skip_permission_denied, e), end; !e && i != end && !(stop && *stop); i.increment(e)) {
        if (!i->is_regular_file(e)) continue;
        const auto type = ending(i->path());
        for (const auto& k : kinds) {
            if (!among(k.endings, type)) continue;
            const auto name = core::toUtf8(i->path().stem());
            // Of several, the plainest name is most likely the game as it was sold; and programs start faster than disks.
            const int rank = int(name.size()) + (type == "tap" || type == "tzx" ? 100 : 0);
            auto& g = games[k.system][plain(name)];
            if (g.file.empty()) ++count;
            if (g.file.empty() || rank < g.rank) g = {i->path(), name, rank};
        }
    }
}

Found Shelf::find(const std::string& title, const std::string& fileName, const std::string& type) const {
    for (const auto& k : kinds) {
        if (!among(k.tunes, core::lower(type))) continue;
        const auto shelf = games.find(k.system);
        if (shelf == games.end()) return {};
        std::filesystem::path core;
        for (const auto& folder : cores) for (const char* end : {".so", ".dll", ".dylib"}) {
            const auto p = folder / (std::string(k.core) + "_libretro" + end);
            std::error_code e;
            if (core.empty() && std::filesystem::exists(p, e)) core = p;
        }
        if (core.empty()) return {};
        for (const auto& given : {title, core::toUtf8(core::pathFromUtf8(fileName).stem())}) {
            const auto name = plain(given);
            if (name.size() < 3) continue;
            if (const auto g = shelf->second.find(name); g != shelf->second.end()) return {k.system, g->second.file, core, g->second.name};
        }
        return {};
    }
    return {};
}
}
