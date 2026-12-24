#include "arcade/hits.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace ar {
namespace {
float noteAt(double hz) { return float(60 + 12 * std::log2(std::clamp(hz, 100., 1e6) / 8000)); }
constexpr double unknown = .25 * tickRate; // for a sample that ends by a mark in its own data
}

std::vector<Hit> hitsOf(const Recording& tune, const Part& p) {
    if (p.kind == Kind::Msm6258) { // each stream is a sample, and says by which note it is called
        std::vector<Hit> all;
        bool open = false;
        for (const auto& w : p.writes) {
            if (w.what != Write::Stream) continue;
            const auto& s = p.streams[w.reg];
            if (open) all.back().end = std::min(all.back().end, double(w.time));
            open = !s.stop && s.rate > 0;
            if (open) all.push_back({double(w.time), w.time + std::max(.02, s.count / s.rate) * tickRate, float(36 + s.reg)});
        }
        if (all.empty()) all.push_back({0, 1, 60});
        return all;
    }
    if (isRow(p.kind)) { // nobody says where a sample begins, but it can be heard
        std::vector<Hit> heard;
        const auto& b = tune.banks[0];
        const auto step = size_t(p.clock / 50);
        bool on = false;
        for (size_t i = 0; i + step <= b.size() / 2; i += step) {
            int low = 32767, high = -32768;
            for (size_t k = i; k < i + step; ++k) { const int v = int16_t(b[2 * k] | b[2 * k + 1] << 8); low = std::min(low, v); high = std::max(high, v); }
            const double at = double(i) / p.clock * tickRate, end = double(i + step) / p.clock * tickRate;
            if (high - low > 700) { if (on) heard.back().end = end; else heard.push_back({at, end, 60}); }
            on = high - low > 700;
        }
        if (heard.empty()) heard.push_back({0, 1, 60});
        return heard;
    }
    if (p.kind < Kind::SegaPcm || p.kind > Kind::Ga20) return {}; // the others have voices to read: see voices.h
    struct Voice { bool on = false; double start = 0, until = 0; float pitch = 60; };
    std::array<Voice, 32> voices{};
    std::vector<Hit> hits;
    std::vector<uint8_t> regs(0x10000, 0), rom;
    const auto r = [&](int at) -> uint32_t { return regs[size_t(at & 0xffff)]; };
    const auto stop = [&](int v, double at) {
        auto& o = voices[size_t(v)];
        if (o.on && std::min(at, o.until) > o.start) hits.push_back({o.start, std::min(at, o.until), o.pitch});
        o.on = false;
    };
    const auto start = [&](int v, double at, double hz, double seconds) { // seconds below zero: until it is told to stop
        stop(v, at);
        if (hz > 0) voices[size_t(v)] = {true, at, seconds < 0 ? 1e18 : at + std::max(.02, seconds) * tickRate, noteAt(hz)};
    };
    int command = -1;
    double okiRate = p.clock / (p.how[0] ? 132 : 165);
    static constexpr double dividers[] = {1024, 768, 512, 512};
    double rate = p.clock / dividers[p.how[0] & 3];
    // Speed and place are often written after the start, in the same moment. So these wait until all of it is there.
    std::array<bool, 32> begins{};
    double moment = 0;
    const auto settle = [&] {
        for (int v = 0; v < int(begins.size()); ++v) {
            if (!std::exchange(begins[size_t(v)], false)) continue;
            double hz = 0, bytes = 0;
            bool endless = false;
            if (p.kind == Kind::SegaPcm) {
                const uint32_t how = r(v * 8 + 0x86);
                if (how & 1) continue;
                hz = p.clock / 128 * r(v * 8 + 7) / 256;
                bytes = double((r(v * 8 + 6) + 1) << 8) - (r(v * 8 + 0x85) << 8 | r(v * 8 + 0x84));
                endless = !(how & 2);
            } else if (p.kind == Kind::Ga20) {
                const int b = v * 8;
                hz = p.clock / 4 / (256 - std::min(255u, r(b + 4)));
                bytes = double((r(b + 3) << 8 | r(b + 2)) << 4) - double((r(b + 1) << 8 | r(b)) << 4);
            } else {
                const int b = v * 16;
                hz = double(r(b + 2) << 8 | r(b + 3)) * p.clock / 576 * 2 / 65536;
                bytes = double(r(b + 8) << 8 | r(b + 9)) - (r(b + 6) << 8 | r(b + 7));
                endless = r(b + 5) & 0x10;
            }
            if (hz > 0) start(v, moment, hz, endless ? -1 : bytes > 0 ? bytes / hz : .25);
        }
    };
    for (const auto& w : p.writes) {
        const double at = w.time;
        if (at > moment) { settle(); moment = at; }
        if (w.what == Write::Memory) {
            const auto& m = p.memory[w.reg];
            if (p.kind != Kind::Okim6295) continue; // the only one with a table in its memory
            if (rom.size() < m.size) rom.resize(m.size);
            if (m.start < rom.size()) std::copy_n(m.data.begin(), std::min(m.data.size(), rom.size() - m.start), rom.begin() + std::ptrdiff_t(m.start));
            continue;
        }
        if (w.what == Write::Stream) continue; // the chip's own start and stop tell the same
        const uint32_t before = r(w.reg);
        regs[w.reg] = w.value;
        switch (p.kind) {
        default: break;
        case Kind::Okim6258:
            if (w.reg == 0x0c) rate = p.clock / dividers[w.value & 3];
            if (w.reg == 0 && w.value & 1) stop(0, at);
            else if (w.reg == 0 && w.value & 2 && !voices[0].on) start(0, at, rate, -1);
            break;
        case Kind::Okim6295:
            if (w.reg == 0x0c) okiRate = p.clock / (w.value ? 132 : 165);
            if (w.reg) break;
            if (command >= 0) {
                const size_t e = size_t(command) * 8;
                const auto address = [&](size_t i) { return i + 3 <= rom.size() ? (uint32_t(rom[i]) << 16 | uint32_t(rom[i + 1]) << 8 | rom[i + 2]) & 0x3ffff : 0; };
                const double samples = 2. * (double(address(e + 3)) - address(e) + 1);
                for (int v = 0; v < 4; ++v)
                    if (w.value >> (4 + v) & 1 && samples > 0 && (!voices[size_t(v)].on || voices[size_t(v)].until <= at)) {
                        start(v, at, okiRate, samples / okiRate);
                        voices[size_t(v)].pitch = float(40 + command % 40); // all play at one speed, so their number tells them apart
                    }
                command = -1;
            } else if (w.value & 0x80) command = w.value & 0x7f;
            else for (int v = 0; v < 4; ++v) if (w.value >> (3 + v) & 1) stop(v, at);
            break;
        case Kind::SegaPcm: {
            const int v = w.reg >> 3 & 15;
            const int which = w.reg & 0x87;
            if (which == 0x86 && w.value & 1) stop(v, at);
            else if (which == 0x86 || ((which == 0x84 || which == 0x85) && !(r(v * 8 + 0x86) & 1))) begins[size_t(v)] = true;
            break;
        }
        case Kind::K053260:
            if (w.reg != 0x28) break;
            for (int v = 0; v < 4; ++v) {
                const bool on = w.value >> v & 1, was = before >> v & 1;
                const int b = 8 + v * 8;
                if (!on && was) stop(v, at);
                if (on && !was) {
                    const double hz = p.clock / (0x1000 - ((r(b + 1) << 8 | r(b)) & 0xfff)), bytes = r(b + 3) << 8 | r(b + 2);
                    start(v, at, hz, r(0x2a) >> v & 1 ? -1 : bytes * (r(0x2a) >> (4 + v) & 1 ? 2 : 1) / std::max(1., hz));
                }
            }
            break;
        case Kind::C140: case Kind::C219: {
            const int v = w.reg >> 4;
            if (v >= 24 || (w.reg & 15) != 5) break;
            if (w.value & 0x80) begins[size_t(v)] = true; else stop(v, at);
            break;
        }
        case Kind::K054539:
            if (w.reg != 0x214 && w.reg != 0x215) break;
            for (int v = 0; v < 8; ++v) {
                if (!(w.value >> v & 1)) continue;
                if (w.reg == 0x215) stop(v, at);
                else start(v, at, p.clock / 384 * (r(v * 0x20) | r(v * 0x20 + 1) << 8 | r(v * 0x20 + 2) << 16) / 65536, r(0x201 + v * 2) & 1 ? -1 : unknown / tickRate);
            }
            break;
        case Kind::Ga20: {
            const int v = w.reg >> 3 & 3;
            if ((w.reg & 7) != 6) break;
            if (w.value & 2) begins[size_t(v)] = true; else stop(v, at);
            break;
        }
        case Kind::Upd7759: {
            auto& o = voices[0];
            if (p.how[0]) { // fed byte by byte: it speaks as long as they come
                if (w.reg != 2) break;
                if (!o.on || o.until < at) { start(0, at, 6000, .06); o.pitch = 60; }
                o.until = at + .06 * tickRate;
            } else if (w.reg == 1 && w.value && !before) { start(0, at, 6000, unknown / tickRate); o.pitch = float(40 + r(2) % 40); }
            break;
        }
        }
    }
    settle();
    for (int v = 0; v < int(voices.size()); ++v) stop(v, tune.end);
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.start < b.start; });
    return hits;
}
}
