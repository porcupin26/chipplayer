#include "arcade/atari.h"
#include "asap/asap.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace ar {
namespace {
constexpr double fade = 4;                      // seconds to run beyond the end
constexpr double sapGain = 1.9;                  // brings most tunes to the loudness of the other machines
constexpr size_t mostWrites = 12'000'000;

struct Listening {
    std::array<std::vector<Write>, 2> writes;
    std::array<std::array<int, 16>, 2> was;
    double clock = 0, frame = 0;                // cycles, to the beginning of the frame
    bool starting = true;                       // before the first frame
};
void wrote(void* user, int chip, int reg, int data, int cycle) {
    auto& l = *static_cast<Listening*>(user);
    auto& was = l.was[size_t(chip)][size_t(reg)];
    if (reg > 9 && reg != 15) return;           // the keyboard, the serial port and the interrupts
    if (was == data && reg != 9) return;        // 9 starts the timers anew
    was = data;
    if (l.starting && reg == 15) l.writes[size_t(chip)].push_back({0, Write::Register, pokeyStart, uint16_t(cycle)});
    auto& w = l.writes[size_t(chip)];
    const double exact = std::max(0., l.frame + cycle) / l.clock * tickRate;
    Write x{uint32_t(exact), Write::Register, uint16_t(reg), uint16_t(data), uint8_t((exact - std::floor(exact)) * 256)};
    if (!w.empty() && x.time < w.back().time) { x.time = w.back().time; x.fine = w.back().fine; }
    if (w.size() < mostWrites) w.push_back(x);
}
struct Gone { void operator()(ASAP* a) const { ASAP_Delete(a); } };

// Its parsers follow what the file says, so there is something before and behind it.
bool load(ASAP* asap, const char* name, const std::vector<uint8_t>& d) {
    constexpr size_t around = 0x40000;
    std::vector<uint8_t> room(d.size() + 2 * around, 0);
    std::copy(d.begin(), d.end(), room.begin() + around);
    return ASAP_Load(asap, name, room.data() + around, int(d.size()));
}

bool named(const std::string& name) {           // files of trackers have no mark of their own
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string end = name.substr(dot + 1);
    for (char& c : end) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    for (const char* e : {"cmc", "cm3", "cmr", "cms", "dmc", "dlt", "mpt", "mpd", "rmt", "tmc", "tm8", "tm2"}) if (end == e) return true;
    return false;
}
}

bool isSap(const std::vector<uint8_t>& d, const std::string& name) {
    if (d.size() > 16 && !std::memcmp(d.data(), "SAP\r\n", 5)) return true;
    if (d.size() < 16 || d.size() > 65000 || !named(name)) return false;
    const std::unique_ptr<ASAP, Gone> asap(ASAP_New());
    return asap && load(asap.get(), name.c_str(), d);
}

std::string readSap(const std::vector<uint8_t>& d, const std::string& name, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r = {};
    r.gain = sapGain;
    const std::unique_ptr<ASAP, Gone> asap(ASAP_New());
    if (!asap || d.size() > 1 << 20 || !load(asap.get(), named(name) ? name.c_str() : "tune.sap", d)) return "The file is damaged.";
    const auto* info = ASAP_GetInfo(asap.get());
    r.title = ASAPInfo_GetTitle(info);
    r.author = ASAPInfo_GetAuthor(info);
    r.date = ASAPInfo_GetDate(info);
    r.songs = ASAPInfo_GetSongs(info);
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : std::clamp(ASAPInfo_GetDefaultSong(info) + 1, 1, r.songs);
    const bool ntsc = ASAPInfo_IsNtsc(info), two = ASAPInfo_GetChannels(info) == 2;
    Listening l;
    l.clock = ntsc ? 1789772 : 1773447;
    for (auto& w : l.was) w.fill(-1);
    r.rate = l.clock / 114 / std::max(1, ASAPInfo_GetPlayerRateScanlines(info));

    const int told = ASAPInfo_GetDuration(info, r.song - 1);
    double length = o.known ? o.known(r.song) : 0;
    r.loops = told <= 0 || ASAPInfo_GetLoop(info, r.song - 1);
    if (length <= 0) length = told / 1000.;
    if (length <= 0) length = o.run ? o.run(r.song) : 180;
    length = std::clamp(length, 1., 3600.);
    const double all = length + fade, run = o.seconds > 0 ? std::min(all, o.seconds) : all;

    ASAP_Listen(asap.get(), wrote, &l);
    if (!ASAP_PlaySong(asap.get(), r.song - 1, -1)) return "The tune does not start.";
    l.starting = false;
    // What the start has written comes first.
    for (auto& w : l.writes) for (auto& x : w) x.time = x.fine = 0;
    while (l.frame < run * l.clock && std::max(l.writes[0].size(), l.writes[1].size()) < mostWrites) {
        l.frame += ASAP_RunFrame(asap.get());
        if (!progress) continue;
        progress->done = float(l.frame / l.clock / all);
        if (progress->cancel) return "Stopped.";
    }
    for (int chip = 0; chip < (two ? 2 : 1); ++chip) {
        Part p;
        p.kind = Kind::Pokey;
        p.clock = l.clock;
        p.side = two ? chip ? 1 : -1 : 0;
        p.writes = std::move(l.writes[size_t(chip)]);
        r.parts.push_back(std::move(p));
    }
    r.end = uint32_t(l.frame / l.clock * tickRate);
    r.length = std::min(uint32_t(length * tickRate), r.end);
    r.complete = run >= all || l.frame < run * l.clock;
    return {};
}
}
