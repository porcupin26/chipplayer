#include "arcade/s98.h"
#include "arcade/western.h"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace ar {
namespace {
constexpr uint32_t longest = uint32_t(3600 * tickRate);
constexpr size_t mostWrites = 20'000'000;
constexpr double usualClock = 7987200;          // of the YM2608 in a PC-98

struct Reader {
    const std::vector<uint8_t>& d;
    uint32_t u32(size_t at) const { return at + 4 <= d.size() ? uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24 : 0; }
};

// By the number of its type in the file. False for one that nobody knows.
bool chipOf(uint32_t type, double clock, Part& p) {
    struct Known { uint32_t type; Kind kind; double clock; };
    static constexpr Known all[] = {{1, Kind::Ay8910, 3993600}, {2, Kind::Ym2203, 3993600}, {3, Kind::Ym2612, 7670454}, {4, Kind::Ym2608, usualClock}, {5, Kind::Ym2151, 3579545}, {6, Kind::Ym2413, 3579545},
        {7, Kind::Ym3526, 3579545}, {8, Kind::Ym3812, 3579545}, {9, Kind::Ymf262, 14318180}, {15, Kind::Ay8910, 3579545}, {16, Kind::Sn76489, 3579545}};
    for (const auto& k : all) {
        if (k.type != type) continue;
        p.kind = k.kind;
        p.clock = clock >= 1e5 && clock <= 6e7 ? clock : k.clock;
        p.volume = volumeOf(k.kind);
        if (type == 1) p.how = {0x10, 0x10};     // a YM2149 that halves its clock by itself
        if (type == 15) p.clock /= 2;            // this one has to be given the half
        if (type == 16) p.how = {9, 0, 16, 0};
        return true;
    }
    return false;
}

void readTags(const std::vector<uint8_t>& d, size_t at, bool pairs, Recording& r) {
    if (!at || at >= d.size()) return;
    const auto end = std::find(d.begin() + std::ptrdiff_t(at), d.end(), uint8_t(0));
    std::string text(d.begin() + std::ptrdiff_t(at), end);
    if (!pairs) { r.title = western(text, false); return; }
    if (text.compare(0, 5, "[S98]")) return;
    text.erase(0, 5);
    const bool utf8 = !text.compare(0, 3, "\xef\xbb\xbf");
    if (utf8) text.erase(0, 3);
    for (size_t from = 0; from < text.size();) {
        const size_t line = std::min(text.find('\n', from), text.size()), equals = text.find('=', from);
        if (equals < line) {
            std::string key;
            for (size_t i = from; i < equals; ++i) if (!std::isspace(uint8_t(text[i]))) key += char(std::tolower(uint8_t(text[i])));
            const auto value = western(text.substr(equals + 1, line - equals - 1), utf8);
            if (value == "unknown" || value == "Unknown") {}
            else if (key == "title") r.title = value;
            else if (key == "artist") r.author = value;
            else if (key == "game") r.game = value;
            else if (key == "year") r.date = value;
            else if (key == "system") r.system = value;
            else if (key == "s98by") r.by = value;
        }
        from = line + 1;
    }
}
}

bool isS98(const std::vector<uint8_t>& d) { return d.size() > 0x20 && !std::memcmp(d.data(), "S98", 3) && d[3] >= '0' && d[3] <= '3'; }

std::string readS98(const std::vector<uint8_t>& d, Recording& r) {
    r = {};
    if (!isS98(d)) return "This is not an S98 file.";
    const Reader in{d};
    const int version = d[3] - '0';
    const uint32_t above = version >= 1 ? in.u32(4) : 0, below = version >= 2 ? in.u32(8) : 0;
    const double step = double(above ? above : 10) / (below ? below : 1000) * tickRate; // usually a hundredth of a second
    if (in.u32(12)) return "The S98 file is packed in a way that nobody uses.";
    if (step < 1 || step > 10 * tickRate) return "The S98 file is broken.";

    std::vector<int> partOf;                    // by the number of the device; -1 for one that stays silent
    const auto add = [&](uint32_t type, double clock) {
        Part p;
        if (chipOf(type, clock, p)) { partOf.push_back(int(r.parts.size())); r.parts.push_back(p); }
        else { partOf.push_back(-1); if (type) r.silent.push_back("chip " + std::to_string(type)); }
    };
    if (version >= 2) {
        const uint32_t count = version == 3 ? std::min(in.u32(0x1c), 64u) : 64;
        for (uint32_t i = 0; i < count && 0x30 + 16 * size_t(i) <= d.size(); ++i) {
            const uint32_t type = in.u32(0x20 + 16 * size_t(i));
            if (!type && version == 2) break;
            add(type, in.u32(0x24 + 16 * size_t(i)));
        }
    }
    if (partOf.empty()) add(4, usualClock);
    if (r.parts.empty()) return "This player has none of the sound chips in this file yet.";
    readTags(d, in.u32(0x10), version == 3, r);

    const size_t start = in.u32(0x14), loopAt = in.u32(0x18);
    if (start < 0x1c || start >= d.size()) return "The S98 file is broken.";
    std::vector<size_t> loopWrite(r.parts.size(), 0);
    double time = 0, loopTime = 0;
    bool looped = false;
    size_t writes = 0;
    for (size_t p = start; p < d.size();) {
        if (p == loopAt && loopAt) { looped = true; loopTime = time; for (size_t i = 0; i < r.parts.size(); ++i) loopWrite[i] = r.parts[i].writes.size(); }
        const uint8_t c = d[p++];
        if (c == 0xfd) break;
        if (c == 0xff) time += step;
        else if (c == 0xfe) {
            uint64_t n = 0;
            for (int shift = 0; p < d.size(); shift += 7) { const uint8_t b = d[p++]; if (shift < 35) n |= uint64_t(b & 0x7f) << shift; if (!(b & 0x80)) break; }
            time += double(n + 2) * step;
        } else {
            if (p + 2 > d.size()) break;
            const size_t device = c >> 1;
            const uint8_t reg = d[p], value = d[p + 1];
            p += 2;
            if (c >= 0x80 || device >= partOf.size() || partOf[device] < 0) continue;
            auto& to = r.parts[size_t(partOf[device])];
            if (to.kind == Kind::Sn76489) to.writes.push_back({uint32_t(time), Write::Register, uint16_t(reg == 1), value});
            else to.writes.push_back({uint32_t(time), Write::Register, uint16_t((c & 1) << 8 | reg), value});
            ++writes;
        }
        if (time > longest || writes > mostWrites) return "The S98 file is too long.";
    }
    if (!writes) return "The S98 file is silent.";
    for (size_t i = r.parts.size(); i-- > 0 && r.parts.size() > 1;) { // chips that are named and never used
        if (!r.parts[i].writes.empty()) continue;
        r.parts.erase(r.parts.begin() + std::ptrdiff_t(i));
        loopWrite.erase(loopWrite.begin() + std::ptrdiff_t(i));
    }
    finish(r, loopWrite, uint32_t(time), uint32_t(loopTime), looped);
    return {};
}
}
