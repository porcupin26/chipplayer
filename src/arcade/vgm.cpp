#include "arcade/vgm.h"
#include <algorithm>
#include <cstring>

namespace ar {
namespace {
constexpr uint32_t longest = uint32_t(3600 * tickRate);
constexpr size_t mostWrites = 20'000'000;

struct Known { int at; const char* name; };
constexpr Known others[] = {{0x0c, "SN76489"}, {0x10, "YM2413"}, {0x2c, "YM2612"}, {0x38, "Sega PCM"}, {0x40, "RF5C68"}, {0x44, "YM2203"}, {0x48, "YM2608"}, {0x4c, "YM2610"},
    {0x50, "YM3812"}, {0x54, "YM3526"}, {0x58, "Y8950"}, {0x5c, "YMF262"}, {0x60, "YMF278B"}, {0x64, "YMF271"}, {0x68, "YMZ280B"}, {0x6c, "RF5C164"}, {0x70, "PWM"}, {0x74, "AY-3-8910"},
    {0x80, "Game Boy"}, {0x84, "NES"}, {0x88, "MultiPCM"}, {0x8c, "uPD7759"}, {0x90, "OKI M6258"}, {0x98, "OKI M6295"}, {0x9c, "K051649"}, {0xa0, "K054539"}, {0xa4, "HuC6280"},
    {0xa8, "C140"}, {0xac, "K053260"}, {0xb0, "Pokey"}, {0xb4, "QSound"}, {0xb8, "SCSP"}, {0xc0, "WonderSwan"}, {0xc4, "VSU"}, {0xc8, "SAA1099"}, {0xcc, "ES5503"}, {0xd0, "ES5506"},
    {0xd8, "X1-010"}, {0xdc, "C352"}, {0xe0, "GA20"}};

struct Reader {
    const std::vector<uint8_t>& d;
    uint32_t u32(size_t at) const { return at + 4 <= d.size() ? uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24 : 0; }
    uint32_t u16(size_t at) const { return at + 2 <= d.size() ? uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 : 0; }
};

void append(std::string& s, uint32_t c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xe0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xf0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
}

// The names at the end of the file: UTF-16, each closed by a zero, in English and in Japanese
void readNames(const Reader& in, Recording& r) {
    const uint32_t from = in.u32(0x14);
    if (!from) return;
    const size_t at = size_t(from) + 0x14;
    if (in.u32(at) != 0x20336447) return; // "Gd3 "
    const size_t end = std::min(in.d.size(), at + 12 + size_t(in.u32(at + 8)));
    std::string text[11];
    int n = 0;
    for (size_t p = at + 12; p + 2 <= end && n < 11; p += 2) {
        uint32_t c = in.u16(p);
        if (!c) { ++n; continue; }
        if (c >= 0xd800 && c < 0xdc00 && p + 4 <= end && in.u16(p + 2) >= 0xdc00 && in.u16(p + 2) < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (in.u16(p + 2) - 0xdc00); p += 2; }
        if (text[n].size() < 4000) append(text[n], c >= 0xd800 && c < 0xe000 ? '?' : c);
    }
    const auto either = [&](int i) { return text[i].empty() ? text[i + 1] : text[i]; };
    r.title = either(0); r.game = either(2); r.system = either(4); r.author = either(6); r.date = text[8]; r.by = text[9];
}

// Bytes after a command that we do not carry out ourselves
int extra(uint8_t c) {
    if (c >= 0x30 && c < 0x40) return 1;
    if (c == 0x4f || c == 0x50) return 1;
    if (c >= 0x40 && c < 0x60) return 2;
    if (c == 0x68) return 11;
    if (c == 0x90 || c == 0x91 || c == 0x95) return 4;
    if (c == 0x92) return 5;
    if (c == 0x93) return 10;
    if (c == 0x94) return 1;
    if (c >= 0xa0 && c < 0xc0) return 2;
    if (c >= 0xc0 && c < 0xe0) return 3;
    if (c >= 0xe0) return 4;
    return -1;
}
}

bool isVgm(const std::vector<uint8_t>& d) { return d.size() > 0x40 && !std::memcmp(d.data(), "Vgm ", 4); }

std::string readVgm(const std::vector<uint8_t>& d, Recording& r) {
    r = {};
    if (!isVgm(d)) return "This is not a VGM file.";
    const Reader in{d};
    const uint32_t version = in.u32(8);
    const size_t start = version >= 0x150 && in.u32(0x34) ? size_t(in.u32(0x34)) + 0x34 : 0x40;
    if (start < 0x38 || start >= d.size()) return "The VGM file is broken.";
    // What follows the header proper may stand before the data, and is not made of clocks.
    const size_t more = version >= 0x170 && start >= 0xc0 && in.u32(0xbc) ? size_t(in.u32(0xbc)) + 0xbc : start, headerEnd = std::min(start, more);
    const auto clock = [&](int at) -> uint32_t { // the header was shorter in older versions
        if (size_t(at) + 4 > headerEnd || (version < 0x161 && at >= 0x80) || (version < 0x171 && at >= 0xb8) || (version < 0x151 && at >= 0x38) || (version < 0x110 && at >= 0x2c)) return 0;
        return in.u32(size_t(at));
    };
    const uint32_t opm = version < 0x110 ? in.u32(0x10) : clock(0x30); // the oldest files used the YM2413's place
    r.clock = opm & 0x3fffffff;
    if (r.clock > 0) r.opms = opm & 0x40000000 ? 2 : 1;
    for (const auto& o : others) if (clock(o.at) & 0x3fffffff && !(version < 0x110 && o.at == 0x10)) r.silent.push_back(o.name);
    if (r.clock < 100'000 || r.clock > 20'000'000) {
        std::string list;
        for (const auto& s : r.silent) list += (list.empty() ? "" : ", ") + s;
        return list.empty() ? "The VGM file names no sound chip." : "This player has no " + list + " yet.";
    }
    readNames(in, r);

    const size_t loopAt = in.u32(0x1c) ? size_t(in.u32(0x1c)) + 0x1c : 0;
    size_t loopWrite = 0;
    uint32_t time = 0, loopTime = 0;
    bool looped = false;
    for (size_t p = start; p < d.size();) {
        if (p == loopAt) { looped = true; loopWrite = r.writes.size(); loopTime = time; }
        const uint8_t c = d[p++];
        if (c == 0x66) break;
        if (c == 0x54 || c == 0xa4) {
            if (p + 2 > d.size()) break;
            if (c == 0x54 || r.opms == 2) r.writes.push_back({time, uint8_t(c == 0xa4), d[p], d[p + 1]});
            p += 2;
        } else if (c == 0x61) { time += in.u16(p); p += 2; }
        else if (c == 0x62) time += 735;
        else if (c == 0x63) time += 882;
        else if (c >= 0x70 && c < 0x80) time += (c & 15) + 1;
        else if (c >= 0x80 && c < 0x90) time += c & 15;
        else if (c == 0x67) {
            const size_t size = in.u32(p + 2) & 0x7fffffff;
            if (p + 6 > d.size() || size > d.size() - p - 6) break;
            p += 6 + size;
        } else {
            const int n = extra(c);
            if (n < 0) return "The VGM file has a command that nobody knows.";
            p += size_t(n);
        }
        if (time > longest || r.writes.size() > mostWrites) return "The VGM file is too long.";
    }
    if (r.writes.empty()) return "The VGM file is silent.";
    r.length = r.end = time;
    const uint32_t round = time - loopTime;
    if (!looped || round < tickRate / 10) return {};

    // Round again, and on into the fade
    r.loops = true;
    const size_t once = r.writes.size();
    r.length = time + round;
    r.end = r.length + uint32_t(5 * tickRate);
    for (uint32_t by = round; loopTime + by < r.end; by += round)
        for (size_t i = loopWrite; i < once; ++i) {
            auto w = r.writes[i];
            w.time += by;
            if (w.time >= r.end || r.writes.size() > mostWrites) return {};
            r.writes.push_back(w);
        }
    return {};
}
}
