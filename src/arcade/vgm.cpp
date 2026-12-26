#include "arcade/vgm.h"
#include <algorithm>
#include <cstring>

namespace ar {
namespace {
constexpr uint32_t longest = uint32_t(2400 * tickRate);
constexpr size_t mostWrites = 20'000'000;

struct Known {
    int at;                             // where its clock stands in the header
    const char* name;
    int kind = -1;                      // for the chips that we have
    uint8_t memory = 0;                 // the type of its data blocks
    double volume = 1;                  // as VGM players have agreed on
};
constexpr int of(Kind k) { return int(k); }
constexpr Known chips[] = {
    {0x30, "YM2151", of(Kind::Ym2151)}, {0x38, "Sega PCM", of(Kind::SegaPcm), 0x80, 1.5}, {0x8c, "uPD7759", of(Kind::Upd7759), 0x8a, 1.117}, {0x90, "OKI M6258", of(Kind::Okim6258), 0, 1.75},
    {0x98, "OKI M6295", of(Kind::Okim6295), 0x8b, 1}, {0xa0, "K054539", of(Kind::K054539), 0x8c, 1}, {0xa8, "C140", of(Kind::C140), 0x8d, 1}, {0xac, "K053260", of(Kind::K053260), 0x8e, 1},
    {0xe0, "GA20", of(Kind::Ga20), 0x93, 2.5},
    {0x2c, "YM2612", of(Kind::Ym2612), 0, 1.45}, {0x0c, "SN76489", of(Kind::Sn76489), 0, .5}, {0x4c, "YM2610", of(Kind::Ym2610), 0x82, .5}, {0x48, "YM2608", of(Kind::Ym2608), 0x81, .5}, {0x44, "YM2203", of(Kind::Ym2203)},
    {0x50, "YM3812", of(Kind::Ym3812)}, {0x54, "YM3526", of(Kind::Ym3526)}, {0x58, "Y8950", of(Kind::Y8950), 0x88}, {0x5c, "YMF262", of(Kind::Ymf262)}, {0x10, "YM2413", of(Kind::Ym2413), 0, 1},
    {0x74, "AY-3-8910", of(Kind::Ay8910)}, {0x80, "Game Boy", of(Kind::GameBoy), 0, .75}, {0x84, "NES", of(Kind::Nes)}, {0x9c, "K051649", of(Kind::K051649), 0, .75}, {0xa4, "HuC6280", of(Kind::HuC6280)},
    {0xb4, "QSound", of(Kind::QSound), 0x8f}, {0xdc, "C352", of(Kind::C352), 0x92, .25}, {0x40, "RF5C68", of(Kind::Rf5c68), 0xc0, .6875}, {0x6c, "RF5C164", of(Kind::Rf5c164), 0xc1, .5},
    {0x68, "YMZ280B", of(Kind::Ymz280b), 0x86, .594}, {0x64, "YMF271", of(Kind::Ymf271), 0x85}, {0x88, "MultiPCM", of(Kind::MultiPcm), 0x89, .25}, {0xd8, "X1-010", of(Kind::X1010), 0x91},
    {0xc4, "VSU", of(Kind::Vsu)}, {0xc8, "SAA1099", of(Kind::Saa1099)}, {0xcc, "ES5503", of(Kind::Es5503), 0xe1, .25}, {0xb0, "Pokey", of(Kind::Pokey)}, {0x70, "PWM", of(Kind::Pwm), 0, .875}, {0x60, "YMF278B"},
    {0xb8, "SCSP"}, {0xc0, "WonderSwan", of(Kind::WonderSwan)}, {0xd0, "ES5506"}};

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

namespace {
// Samples in fewer bits, or as the way from each to the next. Only those that come out as bytes.
std::vector<uint8_t> unpacked(const Reader& in, size_t at, size_t end, const std::vector<uint8_t>& table) {
    std::vector<uint8_t> out;
    if (end < at + 10) return out;
    const int how = in.d[at], wide = in.d[at + 5], narrow = in.d[at + 6], sub = in.d[at + 7], add = in.d[at + 8];
    const size_t size = in.u32(at + 1);
    if (wide != 8 || narrow < 1 || narrow > 8 || size > 32u << 20) return out;
    size_t p = at + 10, bit = 0;
    uint8_t now = uint8_t(add);
    while (out.size() < size) {
        int v = 0;
        for (int i = 0; i < narrow; ++i, ++bit) { // the high bits come first
            const size_t byte = p + bit / 8;
            if (byte >= end) return out;
            v = v << 1 | (in.d[byte] >> (7 - bit % 8) & 1);
        }
        const uint8_t found = size_t(v) < table.size() ? table[size_t(v)] : 0;
        if (how == 0) out.push_back(uint8_t(sub == 0 ? v + add : sub == 1 ? (v << (8 - narrow)) + add : found));
        else if (how == 1) out.push_back(now = uint8_t(now + found));
        else return out;
    }
    return out;
}
}

const char* nameOf(Kind k) {
    if (k == Kind::C219) return "C219";
    if (k == Kind::AtariSt) return "YM2149";
    if (k == Kind::Dac) return "Samples";
    if (k == Kind::Beeper) return "Beeper";
    if (k == Kind::Msm6258) return "MSM6258";
    if (k == Kind::SnesDsp) return "S-DSP";
    if (k == Kind::Vrc6) return "VRC6";
    if (k == Kind::Namco163) return "Namco 163";
    if (k == Kind::DiskSystem) return "RP2C33";
    if (k == Kind::Mmc5) return "MMC5";
    for (const auto& c : chips) if (c.kind == int(k)) return c.name;
    return "";
}

double volumeOf(Kind k) { for (const auto& c : chips) if (c.kind == int(k)) return c.volume; return 1; }

void finish(Recording& r, const std::vector<size_t>& loopWrite, uint32_t time, uint32_t loopTime, bool looped) {
    for (auto& p : r.parts) // whether the drums inside the chip are used
        if (p.kind == Kind::Ym2608) p.how[0] = std::any_of(p.writes.begin(), p.writes.end(), [](const Write& w) { return w.what == Write::Register && w.reg == 0x10 && w.value & 0x3f && !(w.value & 0x80); });
    r.length = r.end = time;
    const uint32_t round = time - loopTime;
    if (!looped || round < tickRate / 10) return;

    // Round again, and on into the fade
    r.loops = true;
    r.length = time + round;
    r.end = r.length + uint32_t(5 * tickRate);
    for (size_t k = 0; k < r.parts.size(); ++k) {
        auto& all = r.parts[k].writes;
        const size_t once = all.size();
        const bool changes = r.parts[k].kind == Kind::Rf5c68 || r.parts[k].kind == Kind::Rf5c164; // its memory, as the tune goes on
        bool full = false;
        for (uint32_t by = round; loopTime + by < r.end && !full; by += round)
            for (size_t i = loopWrite[k]; i < once; ++i) {
                auto w = all[i];
                w.time += by;
                if (w.time >= r.end || all.size() > mostWrites) { full = true; break; }
                if (w.what != Write::Memory || changes) all.push_back(w);
            }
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
        if (version < 0x110 && (at == 0x30 || at == 0x2c)) return in.u32(0x10); // the oldest files had one place for three chips
        if (size_t(at) + 4 > headerEnd || (version < 0x161 && at >= 0x80) || (version < 0x171 && at >= 0xb8) || (version < 0x151 && at >= 0x38) || (version < 0x110 && at >= 0x2c)) return 0;
        return in.u32(size_t(at));
    };

    std::array<std::array<int, 2>, 256> partOf; // by the place of the clock in the header
    for (auto& p : partOf) p = {-1, -1};
    int disk = -1;                      // the part of the NES that came with its disks
    for (const auto& c : chips) {
        const uint32_t word = clock(c.at);
        double hz = word & 0x3fffffff;
        if (hz <= 0) continue;
        if (c.kind < 0) { r.silent.push_back(c.name); continue; }
        Part p;
        p.kind = Kind(c.kind);
        p.volume = c.volume;
        switch (p.kind) { // the last three corrections are for old recordings, which had the rate there instead
        case Kind::SegaPcm: p.how = {d[0x3c], d[0x3e]}; break;
        case Kind::Okim6258: p.how = {d[0x94]}; break;
        case Kind::Upd7759: p.how = {uint8_t(word >> 31)}; break;
        case Kind::Okim6295: p.how = {uint8_t(word >> 31)}; break;
        case Kind::K054539: p.how = {d[0x95]}; if (hz < 1e6) hz *= 384; break;
        case Kind::C140:
            p.how = {d[0x96]};
            if (p.how[0] == 2) { p.kind = Kind::C219; if (hz == 44100) hz = 25056500; else if (hz < 1e6) hz *= 576; }
            else if (hz == 21390) hz = 12288000;
            else if (hz < 1e6) hz *= 576;
            break;
        case Kind::Ym2413: case Kind::Ym2610: p.how = {uint8_t(word >> 31)}; break;
        case Kind::Sn76489: if (version >= 0x110) p.how = {d[0x28], d[0x29], d[0x2a], uint8_t(version >= 0x151 ? d[0x2b] : 0)}; break;
        case Kind::QSound: if (hz < 5e6) { p.how = {1}; hz *= 15; } break; // old recordings, which also begin their notes in another way
        case Kind::C352: hz *= 72. / std::max<int>(1, d[0xd6]); break;
        case Kind::MultiPcm: hz *= 224. / 180; break;
        case Kind::Es5503: p.how = {uint8_t(std::clamp<int>(d[0xd4], 1, 8))}; break;
        case Kind::Ay8910: p.how = {d[0x78], d[0x79]}; break;
        default: break;
        }
        if (hz < 1e4 || hz > 1e8 || (p.kind != Kind::Upd7759 && (hz < 1e5 || hz > (p.kind == Kind::QSound ? 1e8 : 6e7)))) continue;
        p.clock = hz;
        for (int k = 0; k < (word & 0x40000000 ? 2 : 1); ++k) { partOf[size_t(c.at)][size_t(k)] = int(r.parts.size()); r.parts.push_back(p); }
        if (p.kind == Kind::Nes && word >> 31) { p.kind = Kind::DiskSystem; disk = int(r.parts.size()); r.parts.push_back(p); }
    }
    if (r.parts.empty()) {
        std::string list;
        for (const auto& s : r.silent) list += (list.empty() ? "" : ", ") + s;
        return list.empty() ? "The VGM file names no sound chip." : "This player has no " + list + " yet.";
    }
    if (more < start && in.u32(more) >= 12 && in.u32(more + 8)) { // loudness of single chips
        const size_t at = more + 8 + in.u32(more + 8);
        static constexpr uint8_t places[] = {0x0c, 0x10, 0x2c, 0x30, 0x38, 0x40, 0x44, 0x48, 0x4c, 0x50, 0x54, 0x58, 0x5c, 0x60, 0x64, 0x68, 0x6c, 0x70, 0x74, 0x80, 0x84, 0x88, 0x8c, 0x90, 0x98,
            0x9c, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4, 0xb8, 0xc0, 0xc4, 0xc8, 0xcc, 0xd0, 0xd8, 0xdc, 0xe0};
        for (int i = 0; at < start && i < d[at] && at + 5 + size_t(i) * 4 <= start; ++i) {
            const size_t e = at + 1 + size_t(i) * 4;
            const uint32_t volume = in.u16(e + 2);
            if (d[e] >= sizeof places) continue; // also those with bit 7: a part of a chip
            const int p = partOf[places[d[e]]][d[e + 1] & 1];
            if (p >= 0) r.parts[size_t(p)].volume = volume & 0x8000 ? r.parts[size_t(p)].volume * (volume & 0x7fff) / 256 : volume / 256.;
        }
    }
    readNames(in, r);

    const size_t loopAt = in.u32(0x1c) ? size_t(in.u32(0x1c)) + 0x1c : 0;
    std::vector<size_t> loopWrite(r.parts.size(), 0);
    uint32_t time = 0, loopTime = 0;
    bool looped = false;
    size_t writes = 0;
    const auto part = [&](int at, int second) { const int p = partOf[size_t(at)][size_t(second & 1)]; return p < 0 ? nullptr : &r.parts[size_t(p)]; };
    const auto put = [&](Part* p, uint16_t reg, uint16_t value) { if (p) { p->writes.push_back({time, Write::Register, reg, value}); ++writes; } };
    for (auto& p : r.parts) if (p.kind == Kind::Nes) put(&p, 0x15, 15); // some were recorded after the game had switched its voices on
    struct Source { Part* part = nullptr; uint16_t reg = 0; uint8_t bank = 0, step = 1, base = 0; double rate = 0; };
    std::array<Source, 256> sources;
    std::array<std::vector<std::pair<uint32_t, uint32_t>>, 64> pieces; // of the banks
    size_t kept = 0, dac = 0;
    std::vector<uint8_t> table;
    std::array<int, 2> window{};        // of the RF5C68 and the RF5C164, onto their memory
    const auto stream = [&](uint8_t id, uint32_t from, uint32_t bytes, uint32_t count, bool backward, bool loop, bool stop) {
        const auto& s = sources[id];
        if (!s.part || s.part->streams.size() >= 0xffff) return;
        const uint32_t step = std::max<uint32_t>(1, s.step);
        s.part->streams.push_back({id, from + s.base, bytes ? bytes / step : count, step, backward, loop, stop, s.rate, s.reg, s.bank});
        s.part->writes.push_back({time, Write::Stream, uint16_t(s.part->streams.size() - 1), 0});
        ++writes;
    };
    for (size_t p = start; p < d.size();) {
        if (p == loopAt) { looped = true; loopTime = time; for (size_t i = 0; i < r.parts.size(); ++i) loopWrite[i] = r.parts[i].writes.size(); }
        const uint8_t c = d[p++];
        if (c == 0x66) break;
        const auto byte = [&](size_t i) -> uint8_t { return p + i < d.size() ? d[p + i] : 0; };
        const uint8_t reg = byte(0) & 0x7f;
        const int second = byte(0) >> 7;
        switch (c) {
        case 0x50: put(part(0x0c, 0), 0, byte(0)); break;
        case 0x30: put(part(0x0c, 1), 0, byte(0)); break;
        case 0x4f: put(part(0x0c, 0), 1, byte(0)); break;
        case 0x3f: put(part(0x0c, 1), 1, byte(0)); break;
        case 0x51: case 0xa1: put(part(0x10, c == 0xa1), byte(0), byte(1)); break;
        case 0x52: case 0x53: case 0xa2: case 0xa3: put(part(0x2c, c >= 0xa0), uint16_t((c & 1) << 8 | byte(0)), byte(1)); break;
        case 0x55: case 0xa5: put(part(0x44, c == 0xa5), byte(0), byte(1)); break;
        case 0x56: case 0x57: case 0xa6: case 0xa7: put(part(0x48, c >= 0xa0), uint16_t((c & 1) << 8 | byte(0)), byte(1)); break;
        case 0x58: case 0x59: case 0xa8: case 0xa9: put(part(0x4c, c >= 0xa0), uint16_t((c & 1) << 8 | byte(0)), byte(1)); break;
        case 0x5a: case 0xaa: put(part(0x50, c == 0xaa), byte(0), byte(1)); break;
        case 0x5b: case 0xab: put(part(0x54, c == 0xab), byte(0), byte(1)); break;
        case 0x5c: case 0xac: put(part(0x58, c == 0xac), byte(0), byte(1)); break;
        case 0x5e: case 0x5f: case 0xae: case 0xaf: put(part(0x5c, c >= 0xa0), uint16_t((c & 1) << 8 | byte(0)), byte(1)); break;
        case 0xa0: put(part(0x74, second), reg, byte(1)); break;
        case 0xb3: put(part(0x80, second), reg, byte(1)); break;
        case 0xb4:
            if (reg < 0x20) put(part(0x84, second), reg, byte(1));
            else if (disk >= 0 && !second && reg != 0x3f) put(&r.parts[size_t(disk)], uint16_t(reg < 0x40 ? reg + 0x60 : reg), byte(1));
            break;
        case 0xbc: put(part(0xc0, second), uint16_t(0x80 | reg), byte(1)); break;
        case 0xc6: put(part(0xc0, 0), uint16_t(intoMemory | (byte(0) & 0x3f) << 8 | byte(1)), byte(2)); break;
        case 0xb9: put(part(0xa4, second), reg, byte(1)); break;
        case 0xd2: put(part(0x9c, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0xe0: dac = in.u32(p); break;
        case 0x5d: case 0xad: put(part(0x68, c == 0xad), byte(0), byte(1)); break;
        case 0xb0: put(part(0x40, second), reg, byte(1)); if (reg == 7 && !(byte(1) & 0x40)) window[0] = byte(1) & 15; break;
        case 0xb1: put(part(0x6c, second), reg, byte(1)); if (reg == 7 && !(byte(1) & 0x40)) window[1] = byte(1) & 15; break;
        case 0xb2: put(part(0x70, 0), byte(0) >> 4, uint16_t((byte(0) & 15) << 8 | byte(1))); break;
        case 0xb5: put(part(0x88, second), reg, byte(1)); break;
        case 0xbb: put(part(0xb0, second), reg, byte(1)); break;
        case 0xbd: put(part(0xc8, second), reg, byte(1)); break;
        case 0xc1: put(part(0x40, 0), uint16_t(intoMemory | (byte(0) | (byte(1) & 0x7f) << 8)), byte(2)); break;
        case 0xc2: put(part(0x6c, 0), uint16_t(intoMemory | (byte(0) | (byte(1) & 0x7f) << 8)), byte(2)); break;
        case 0xc3: { // which part of its memory the MultiPCM sees
            auto* m = part(0x88, second);
            const int which = byte(0) & 3;
            if (which == 3 && !(byte(1) & 8)) put(m, 0x10, byte(1) / 16);
            else { if (which & 2) put(m, 0x11, byte(1) / 8); if (which & 1) put(m, 0x12, byte(1) / 8); }
            break;
        }
        case 0xc4: put(part(0xb4, 0), byte(2), uint16_t(byte(0) << 8 | byte(1))); break;
        case 0xc7: put(part(0xc4, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0xc8: put(part(0xd8, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0xd1: put(part(0x64, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0xd5: put(part(0xcc, second), byte(1), byte(2)); break;
        case 0xe1: put(part(0xdc, second), uint16_t(reg << 8 | byte(1)), uint16_t(byte(2) << 8 | byte(3))); break;
        case 0x68: { // from a bank into the memory of a chip
            const uint8_t type = byte(1) & 0x7f;
            const auto three = [&](size_t i) { return uint32_t(byte(i) | byte(i + 1) << 8 | byte(i + 2) << 16); };
            auto* to = type == 1 ? part(0x40, byte(1) >> 7) : type == 2 ? part(0x6c, byte(1) >> 7) : type == 7 ? part(0x84, byte(1) >> 7) : nullptr;
            const uint32_t from = three(2), at = three(5), size = three(8) ? three(8) : 1u << 24;
            const auto& bank = r.banks[type & 63];
            if (!to || from >= bank.size() || size > bank.size() - from || to->memory.size() >= 0xffff) break;
            to->memory.push_back({0, 0x10000, type == 7 ? at : at | uint32_t(window[size_t(type - 1)]) << 12, {bank.begin() + std::ptrdiff_t(from), bank.begin() + std::ptrdiff_t(from + size)}});
            to->writes.push_back({time, Write::Memory, uint16_t(to->memory.size() - 1), 0});
            kept += size;
            if (kept > 256u << 20) return "The VGM file is too large.";
            break;
        }
        case 0x54: put(part(0x30, 0), byte(0), byte(1)); break;
        case 0xa4: put(part(0x30, 1), byte(0), byte(1)); break;
        case 0xb6: put(part(0x8c, second), reg, byte(1)); break;
        case 0xb7: put(part(0x90, second), reg, byte(1)); break;
        case 0xb8: put(part(0x98, second), reg, reg == 0x0b ? byte(1) & 0x7f : byte(1)); break;
        case 0xba: put(part(0xac, second), reg, byte(1)); break;
        case 0xbf: put(part(0xe0, second), reg, byte(1)); break;
        case 0xc0: put(part(0x38, byte(1) >> 7), uint16_t(byte(0) | (byte(1) & 0x7f) << 8), byte(2)); break;
        case 0xd3: put(part(0xa0, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0xd4: put(part(0xa8, second), uint16_t(reg << 8 | byte(1)), byte(2)); break;
        case 0x90: {
            auto& s = sources[byte(0)];
            s = {};
            static constexpr std::pair<uint8_t, uint8_t> fed[] = {{0x00, 0x0c}, {0x02, 0x2c}, {0x14, 0x84}, {0x16, 0x8c}, {0x17, 0x90}, {0x18, 0x98}, {0x1b, 0xa4}, {0x11, 0x70}}; // their places in the header
            for (const auto& [type, place] : fed) if ((byte(1) & 0x7f) == type) s.part = part(place, byte(1) >> 7);
            s.reg = uint16_t(byte(2) << 8 | byte(3)); // for the HuC6280 the voice stands in front
            break;
        }
        case 0x91: { auto& s = sources[byte(0)]; s.bank = byte(1) & 63; s.step = byte(2); s.base = byte(3); break; }
        case 0x92: sources[byte(0)].rate = std::min(in.u32(p + 1), 1'000'000u); break;
        case 0x93: {
            const uint8_t mode = byte(5) & 15;
            const uint32_t n = in.u32(p + 6), from = in.u32(p + 1);
            const auto& s = sources[byte(0)];
            const size_t left = r.banks[s.bank].size() - std::min<size_t>(r.banks[s.bank].size(), from);
            stream(byte(0), from, mode == 3 ? uint32_t(left) : mode == 15 ? n : 0, mode == 2 ? uint32_t(n * s.rate / 1000) : n, byte(5) & 16, byte(5) & 128, false);
            break;
        }
        case 0x94: for (int i = 0; i < 256; ++i) if (byte(0) == 0xff || byte(0) == i) stream(uint8_t(i), 0, 0, 0, false, false, true); break;
        case 0x95: {
            const auto& all = pieces[sources[byte(0)].bank];
            const size_t n = in.u16(p + 1);
            if (n < all.size()) stream(byte(0), all[n].first, all[n].second, 0, byte(3) & 16, byte(3) & 1, false);
            break;
        }
        default: break;
        }
        if (c == 0x61) { time += in.u16(p) * fineness; p += 2; }
        else if (c == 0x62) time += 735 * fineness;
        else if (c == 0x63) time += 882 * fineness;
        else if (c >= 0x70 && c < 0x80) time += ((c & 15) + 1) * fineness;
        else if (c >= 0x80 && c < 0x90) {
            if (dac < r.banks[0].size()) put(part(0x2c, 0), 0x2a, r.banks[0][dac++]);
            time += (c & 15) * fineness;
        }
        else if (c == 0x67) {
            const uint8_t type = byte(1);
            const uint32_t word = in.u32(p + 2);
            const size_t size = word & 0x7fffffff, at = p + 6;
            if (at > d.size() || size > d.size() - at) break;
            if (type < 0x40) {
                auto& bank = r.banks[type];
                pieces[type].push_back({uint32_t(bank.size()), uint32_t(size)});
                bank.insert(bank.end(), d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + size));
                kept += size;
            } else if (type < 0x7f) {
                const auto plain = unpacked(in, at, at + size, table);
                auto& bank = r.banks[type & 0x3f];
                pieces[type & 0x3f].push_back({uint32_t(bank.size()), uint32_t(plain.size())});
                bank.insert(bank.end(), plain.begin(), plain.end());
                kept += plain.size();
            } else if (type == 0x7f && size > 6) table.assign(d.begin() + std::ptrdiff_t(at + 6), d.begin() + std::ptrdiff_t(at + size));
            else if (type >= 0xc0 && size > 4) { // memory that can be written to
                const bool wide = type >= 0xe0;
                const size_t head = wide ? 4 : 2;
                Part* to = nullptr;
                if (type == 0xc2) to = part(0x84, int(word >> 31));
                else for (const auto& k : chips) if (k.memory == type) to = part(k.at, int(word >> 31));
                if (to && to->memory.size() < 0xffff) {
                    uint32_t place = wide ? in.u32(at) : in.u16(at);
                    if (type == 0xc0 || type == 0xc1) place |= uint32_t(window[type & 1]) << 12;
                    to->memory.push_back({0, wide ? 0x20000u : 0x10000u, place, {d.begin() + std::ptrdiff_t(at + head), d.begin() + std::ptrdiff_t(at + size)}});
                    to->writes.push_back({time, Write::Memory, uint16_t(to->memory.size() - 1), 0});
                    kept += size;
                }
            } else if (type >= 0x80 && type < 0xc0 && size >= 8) {
                for (const auto& k : chips) {
                    if (!k.memory || (k.memory != type && !(type == 0x83 && k.memory == 0x82))) continue;
                    if (auto* to = part(k.at, int(word >> 31)); to && to->memory.size() < 0xffff && in.u32(at) <= 64u << 20) {
                        kept += size;
                        to->memory.push_back({uint8_t(type == 0x83 || type == 0x81 || type == 0x88), in.u32(at), in.u32(at + 4), {d.begin() + std::ptrdiff_t(at + 8), d.begin() + std::ptrdiff_t(at + size)}});
                        to->writes.push_back({time, Write::Memory, uint16_t(to->memory.size() - 1), 0});
                    }
                }
            }
            if (kept > 256u << 20) return "The VGM file is too large.";
            p = at + size;
        } else {
            const int n = extra(c);
            if (n < 0) return "The VGM file has a command that nobody knows.";
            p += size_t(n);
        }
        if (time > longest || writes > mostWrites) return "The VGM file is too long.";
    }
    if (!writes) return "The VGM file is silent.";
    for (size_t i = r.parts.size(); i-- > 0 && r.parts.size() > 1;) { // chips that are named and never used
        const auto& all = r.parts[i].writes;
        if (std::any_of(all.begin(), all.end(), [](const Write& w) { return w.what != Write::Memory; })) continue;
        r.parts.erase(r.parts.begin() + std::ptrdiff_t(i));
        loopWrite.erase(loopWrite.begin() + std::ptrdiff_t(i));
    }
    finish(r, loopWrite, time, loopTime, looped);
    return {};
}
}
