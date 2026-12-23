#include "arcade/spectrum.h"
#include "arcade/z80.h"
#include "ayfly/ayfly.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ar {
namespace {
using Bytes = std::vector<uint8_t>;
constexpr double fade = 4;                      // seconds to run beyond the end
constexpr double spectrumGain = 2;              // brings most tunes to the loudness of the other machines
constexpr double chipClock = 1773400;           // of the Spectrum 128
constexpr size_t mostWrites = 12'000'000;

bool says(const Bytes& d, size_t at, const char* text) { const auto n = std::strlen(text); return at + n <= d.size() && !std::memcmp(&d[at], text, n); }
bool ends(const std::string& name, const char* with) {
    const auto n = std::strlen(with);
    if (name.size() < n) return false;
    for (size_t i = 0; i < n; ++i) { const char c = name[name.size() - n + i]; if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != with[i]) return false; }
    return true;
}
std::string trimmed(std::string s) {
    s.resize(std::min(s.size(), s.find('\0')));
    for (char& c : s) if (static_cast<unsigned char>(c) >= 0x80 || static_cast<unsigned char>(c) < 32) c = ' '; // letters of the Spectrum are none of ours
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s.substr(std::min(s.size(), s.find_first_not_of(' ')));
}
uint32_t little(const Bytes& d, size_t at, int bytes) { uint32_t v = 0; while (bytes-- > 0) v = v << 8 | (at + size_t(bytes) < d.size() ? d[at + size_t(bytes)] : 0); return v; }

// What goes to one or two sound chips, without what changes nothing
class Chips {
public:
    Chips() { for (auto& w : was) w.fill(-1); }
    double now = 0; // ticks
    void write(int chip, int reg, int value) {
        static constexpr uint8_t masks[14] = {255, 15, 255, 15, 255, 15, 31, 63, 31, 31, 31, 255, 255, 15};
        if (reg < 0 || reg >= 14) return;
        value &= masks[reg];
        auto& w = writes[size_t(chip & 1)];
        auto& before = was[size_t(chip & 1)][size_t(reg)];
        if ((reg < 13 && before == value) || w.size() >= mostWrites) return;
        before = value;
        w.push_back({uint32_t(now), Write::Register, uint16_t(reg), uint16_t(value)});
    }
    bool full() const { return writes[0].size() >= mostWrites || writes[1].size() >= mostWrites; }
    void into(Recording& r, double clock, int count) {
        for (int c = 0; c < count; ++c) {
            Part p;
            p.kind = Kind::Ay8910;
            p.clock = clock;
            p.writes = std::move(writes[size_t(c)]);
            r.parts.push_back(std::move(p));
        }
    }
private:
    std::array<std::vector<Write>, 2> writes;
    std::array<std::array<int, 14>, 2> was;
};

void finish(Recording& r, double length, double played) {
    r.length = uint32_t(length * tickRate);
    r.end = uint32_t(played * tickRate);
    r.loops = true;
    r.rate = 50;
}

// --- the trackers ----------------------------------------------------------------------------------------

std::string readTracker(ayfly::Tune& tune, Recording& r, core::Progress* progress) {
    Chips out;
    tune.info.user = &out;
    tune.info.wrote = [](void* user, int chip, int reg, int value) { static_cast<Chips*>(user)->write(chip, reg, value); };
    const double calls = std::min(double(tune.info.Length), 3600. * 50), all = calls + fade * 50;
    try {
        tune.start();
        for (int n = 0; n < all && !out.full(); ++n) {
            out.now = n * tickRate / 50;
            tune.play();
            if (progress && progress->cancel) return "Stopped.";
        }
    } catch (const ayfly::Endless&) {
        return "The file is damaged.";
    }
    r.title = trimmed(tune.info.Name);
    r.author = trimmed(tune.info.Author);
    out.into(r, chipClock, tune.info.is_ts ? 2 : 1);
    finish(r, calls / 50, all / 50);
    return {};
}

// --- lists -----------------------------------------------------------------------------------------------

std::string readVtx(const Bytes& d, Recording& r) {
    const double clock = little(d, 5, 4);
    const int rate = d[9];
    size_t loop = little(d, 3, 2), at = 16;
    const auto size = little(d, 12, 4);
    const auto text = [&] { std::string s; while (at < d.size() && d[at]) s += char(d[at++]); ++at; return trimmed(s); };
    r.title = text();
    r.author = text();
    if (d[0] >= 'a') { text(); text(); text(); }
    const Bytes regs = unpackLh(d, at, size, 5);
    const size_t frames = regs.size() / 14;
    if (!frames || !rate || clock < 100000 || clock > 16e6 || double(frames) / rate > 3600) return "The file is damaged.";
    if (loop >= frames) loop = 0;
    Chips out;
    const size_t all = frames + size_t(fade * rate);
    for (size_t n = 0, f = 0; n < all; ++n) {
        out.now = double(n) * tickRate / rate;
        for (size_t reg = 0; reg < 14; ++reg) if (const int v = regs[reg * frames + f]; reg < 13 || v != 255) out.write(0, int(reg), v);
        if (++f >= frames) f = loop;
    }
    out.into(r, clock, 1);
    finish(r, double(frames) / rate, double(all) / rate);
    r.rate = rate;
    if (const auto year = little(d, 10, 2); year > 1980 && year < 2100) r.date = std::to_string(year);
    return {};
}

std::string readPsg(const Bytes& d, Recording& r) {
    Chips out;
    double frames = 0;
    for (size_t at = 16; at < d.size() && frames < 3600 * 50 && !out.full();) {
        const int c = d[at++];
        if (c == 0xff) ++frames;
        else if (c == 0xfe) frames += at < d.size() ? d[at++] * 4 : 0;
        else if (c == 0xfd) break;
        else if (at < d.size()) { out.now = std::max(0., frames - 1) * tickRate / 50; out.write(0, c, d[at++]); }
    }
    if (frames < 10) return "The file is damaged.";
    out.into(r, chipClock, 1);
    finish(r, frames / 50, frames / 50);
    r.loops = false;
    return {};
}

// --- programs --------------------------------------------------------------------------------------------

class Computer final : public Z80 {
public:
    explicit Computer(bool cpc) : amstrad(cpc), clock(cpc ? 4000000 : 3546900), frame(cpc ? 80000 : 70908) {}
    const bool amstrad;
    const double clock;                 // of the processor
    const uint64_t frame;               // ticks of the processor from one interrupt to the next
    Chips chips;
    bool talked = false;                // to the sound chip
    bool seemsAmstrad = false;          // it talks to the sound chip the way it is done there
    int beeps = 0;
    Bytes levels;                       // of the beeper, each the average over its time
    static constexpr double levelRate = 44100;

    uint8_t in(uint16_t port) override { return (port & 0xc002) == 0xc000 && chosen < 16 ? regs[chosen] : 0xff; }
    void out(uint16_t port, uint8_t v, uint64_t at) override {
        const int high = port >> 8;
        if (amstrad) {
            if (high >= 0xf4 && high < 0xf6) latch = v;
            else if (high >= 0xf6 && high < 0xf8) { if (v >> 6 == 3) chosen = latch; else if (v >> 6 == 2) sound(latch, at); }
            return;
        }
        if ((port & 0xff) == 0xfd) {
            if (high >= 0xc0) { chosen = v; talked = true; } else if (high >= 0x80) { sound(v, at); talked = true; }
        } else if (!(port & 1)) {
            const bool now = v & 16;
            if (now != up) { beeper(at); up = now; ++beeps; }
        } else if (!talked && high >= 0xf4 && high < 0xf8) seemsAmstrad = true;
    }
    void beeper(uint64_t until) { // brings `levels` up to there
        const double to = double(until) / clock * levelRate;
        while (heard < to) {
            const double edge = std::floor(heard) + 1, stop = std::min(edge, to);
            sum += up ? stop - heard : 0;
            heard = stop;
            if (stop < edge) break;
            const auto v = int16_t(std::lround(sum * 8000));
            levels.push_back(uint8_t(v));
            levels.push_back(uint8_t(v >> 8));
            sum = 0;
        }
    }
private:
    uint8_t chosen = 255, latch = 0, regs[16] = {};
    bool up = false;
    double heard = 0, sum = 0;          // samples of the beeper; the part of one that was up
    void sound(uint8_t v, uint64_t at) {
        if (chosen >= 16) return;
        regs[chosen] = v;
        chips.now = double(at) / clock * tickRate;
        chips.write(0, chosen, v);
    }
};

std::string readAy(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    const auto word = [&](size_t at) { return at + 1 < d.size() ? d[at] << 8 | d[at + 1] : 0; };
    const auto follow = [&](size_t at) { return size_t(std::max<long>(0, long(at) + int16_t(word(at)))); };
    const auto text = [&](size_t at) { std::string s; for (; at < d.size() && d[at] && s.size() < 200; ++at) s += char(d[at]); return trimmed(s); };
    r.songs = d[16] + 1;
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : std::clamp(d[17] + 1, 1, r.songs);
    const size_t entry = follow(18) + size_t(r.song - 1) * 4, song = follow(entry + 2);
    if (entry + 4 > d.size() || song + 14 > d.size()) return "The file is damaged.";
    r.title = text(follow(entry));
    r.author = text(follow(12));
    const size_t points = follow(song + 10), blocks = follow(song + 12);
    const int first = word(blocks);
    if (!first || points + 6 > d.size()) return "The file is damaged.";
    const int start = word(points + 2) ? word(points + 2) : first, each = word(points + 4);

    double length = o.known ? o.known(r.song) : 0;
    if (length <= 0 && !(word(song + 4) == 50 && word(song + 6) == 50)) length = word(song + 4) / 50.; // those say it when they do not know
    if (length <= 0) length = o.run ? o.run(r.song) : 180;
    length = std::clamp(length, 1., 3600.);
    const double all = length + fade, run = o.seconds > 0 ? std::min(all, o.seconds) : all;

    for (bool cpc : {false, true}) {
        Computer c(cpc);
        auto& m = c.memory;
        std::fill(m.begin(), m.begin() + 0x100, uint8_t(0xc9));
        std::fill(m.begin() + 0x100, m.begin() + 0x4000, uint8_t(0xff));
        m[0x38] = 0xfb;
        // DI; CALL start; then for each interrupt: EI; HALT; CALL what plays
        const uint8_t with[] = {0xf3, 0xcd, uint8_t(start), uint8_t(start >> 8), 0xed, 0x56, 0xfb, 0x76, 0xcd, uint8_t(each), uint8_t(each >> 8), 0x18, 0xf7};
        const uint8_t without[] = {0xf3, 0xcd, uint8_t(start), uint8_t(start >> 8), 0xed, 0x5e, 0xfb, 0x76, 0x18, 0xfa};
        if (each) std::copy(std::begin(with), std::end(with), m.begin()); else std::copy(std::begin(without), std::end(without), m.begin());
        for (size_t at = blocks, n = 0; word(at) && n < 256; at += 6, ++n) {
            const size_t to = size_t(word(at)), from = follow(at + 4);
            for (size_t i = 0, size = size_t(word(at + 2)); i < size && to + i < 65536 && from + i < d.size(); ++i) m[to + i] = d[from + i];
        }
        for (auto* set : {c.r, c.other}) for (int i = 0; i < 8; i += 2) { set[i] = d[song + 8]; set[i + 1] = d[song + 9]; }
        std::swap(c.r[6], c.r[7]);
        std::swap(c.other[6], c.other[7]);
        c.ix = c.iy = uint16_t(word(song + 8));
        c.sp = uint16_t(word(points));
        c.i = 3;
        const auto end = uint64_t(run * c.clock);
        for (uint64_t next = c.frame; c.time < end && !c.chips.full(); next += c.frame) {
            while (c.time < next) if (c.halted) c.time = next; else c.step();
            // One who plays with interrupts off for a while misses them, but the line stays down for a moment only.
            c.interrupt();
            if (c.seemsAmstrad) break;
            if (progress && progress->cancel) return "Stopped.";
            if (progress) progress->done = float(double(c.time) / c.clock / all);
        }
        if (c.seemsAmstrad) continue;
        c.beeper(c.time);
        const bool beeps = c.beeps > 40;
        if (c.talked || cpc || !beeps) c.chips.into(r, cpc ? 1000000 : chipClock, 1);
        if (beeps) {
            Part p;
            p.kind = Kind::Beeper;
            p.clock = Computer::levelRate;
            r.banks[0] = std::move(c.levels);
            p.streams.push_back({0, 0, uint32_t(r.banks[0].size() / 2), 2, false, false, false, p.clock, 0, 0});
            p.writes.push_back({0, Write::Stream, 0, 0});
            r.parts.push_back(std::move(p));
        }
        finish(r, length, double(c.time) / c.clock);
        r.complete = run >= all;
        return {};
    }
    return "The file is damaged.";
}

bool isAy(const Bytes& d) { return d.size() > 32 && says(d, 0, "ZXAYEMUL"); }
bool isPsg(const Bytes& d) { return d.size() > 20 && says(d, 0, "PSG\x1a"); }
bool isVtx(const Bytes& d, const std::string& name) { return d.size() > 32 && ends(name, ".vtx") && (says(d, 0, "ay") || says(d, 0, "ym") || says(d, 0, "AY") || says(d, 0, "YM")); }
bool isTracker(const std::string& name) { for (const char* e : {".pt1", ".pt2", ".pt3", ".stc", ".asc", ".sqt", ".psc", ".stp", ".stp2"}) if (ends(name, e)) return true; return false; }
}

bool isSpectrum(const Bytes& d, const std::string& name) {
    if (isAy(d) || isPsg(d) || isVtx(d, name)) return true;
    if (!isTracker(name) || says(d, 0, "STP3") || says(d, 0, "FORM")) return false; // the Amiga has files of the same name
    return ayfly::Tune::open(d, name) != nullptr;
}

std::string readSpectrum(const Bytes& d, const std::string& name, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r = {};
    r.gain = spectrumGain;
    if (isAy(d)) return readAy(d, o, r, progress);
    if (isPsg(d)) return readPsg(d, r);
    if (isVtx(d, name)) return readVtx(d, r);
    const auto tune = ayfly::Tune::open(d, name);
    return tune ? readTracker(*tune, r, progress) : "The file is damaged.";
}
}
