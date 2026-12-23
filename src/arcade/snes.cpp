#include "arcade/snes.h"
#include "arcade/voices.h"
#include "snes-spc/Snes_Spc.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace ar {
using Bytes = std::vector<uint8_t>;
struct Moments { std::vector<std::unique_ptr<Snes_Spc>> all; }; // one every few seconds, the first at the beginning

namespace {
constexpr int rate = 32000, look = rate / 200, between = 5 * rate; // samples: looks at the registers, and from one moment to the next

class Snes final : public Chip {
public:
    explicit Snes(const Part& p) : moments(p.moments), machine(std::make_unique<Snes_Spc>()) { rate = ar::rate; reset(); }
    void reset() override { at(0); }
    void write(uint16_t, uint16_t) override {} // for the screen only
    void at(double seconds) override {
        have = next = 0;
        if (!moments || moments->all.empty()) return;
        auto left = long(std::lround(std::max(0., seconds) * ar::rate));
        const auto n = std::min(size_t(left / between), moments->all.size() - 1);
        machine->copy_from(*moments->all[n]);
        machine->mute_voices(int(silent));
        for (left -= long(n) * between; left > 0; left -= block) { const int now = int(std::min<long>(left, block)); machine->play(2 * now, out); }
    }
    void follow(const Part& p) override { moments = p.moments; }
    void sample(int32_t& left, int32_t& right) override {
        if (next == have) {
            if (!moments) return;
            machine->play(2 * block, out);
            have = block;
            next = 0;
        }
        left = out[2 * next];
        right = out[2 * next + 1];
        ++next;
    }
    void mute(uint32_t voices) override { if (silent != voices) machine->mute_voices(int(silent = voices)); }
private:
    static constexpr int block = 64;
    std::shared_ptr<const Moments> moments;
    std::unique_ptr<Snes_Spc> machine;
    short out[2 * block]{};
    int have = 0, next = 0;
    uint32_t silent = 0;
};

// What a sample sounds like: its pitch, when it has one, and one round of its wave
struct Heard { uint16_t root = 0; Bytes wave; };
Heard listen(const uint8_t* ram, int start, int loop) {
    constexpr size_t enough = 6000;
    std::vector<int> v;
    v.reserve(enough + 16);
    size_t repeats = 0;
    bool looped = false;
    int one = 0, two = 0;
    for (int at = start, blocks = 0; v.size() < enough && blocks < 4000; ++blocks) {
        if (at == loop && !looped) repeats = v.size();
        const int head = ram[at & 0xffff], shift = head >> 4, filter = head >> 2 & 3;
        for (int i = 0; i < 16; ++i) {
            const int byte = ram[(at + 1 + i / 2) & 0xffff];
            int s = i & 1 ? byte & 15 : byte >> 4;
            s = (s ^ 8) - 8;
            s = shift < 13 ? s * (1 << shift) / 2 : s < 0 ? -2048 : 0;
            if (filter == 1) s += one * 15 / 16; else if (filter == 2) s += one * 61 / 32 - two * 15 / 16; else if (filter == 3) s += one * 115 / 64 - two * 13 / 16;
            s = std::clamp(s, -32768, 32767);
            two = std::exchange(one, s);
            v.push_back(s);
        }
        if (head & 1) { if (!(head & 2)) break; at = loop; looped = true; } else at += 9;
    }
    // Where it goes round for good, or what comes after the first moment
    const size_t from = looped ? std::min(repeats, v.size()) : std::min<size_t>(v.size() / 4, 1500), size = std::min<size_t>(v.size() - from, 2400);
    Heard h;
    if (size < 64) return h;
    const int* x = &v[from];
    const size_t window = std::min<size_t>(size / 2, 1000), most = std::min<size_t>(size - window, 1200);
    std::vector<double> match(most, 0);
    double best = 0;
    for (size_t lag = 8; lag < most; ++lag) {
        double both = 0, a = 1, b = 1;
        for (size_t i = 0; i < window; i += 1 + window / 400) { both += double(x[i]) * x[i + lag]; a += double(x[i]) * x[i]; b += double(x[i + lag]) * x[i + lag]; }
        match[lag] = both / std::sqrt(a * b);
    }
    size_t low = 8;
    while (low < most && match[low] > .5) ++low; // past the wave's own width
    for (size_t lag = low; lag < most; ++lag) best = std::max(best, match[lag]);
    if (best < .8) return h;
    size_t lag = low;
    while (lag + 1 < most && !(match[lag] > best * .94 && match[lag] >= match[lag + 1])) ++lag;
    double exact = double(lag);
    if (lag > low && lag + 1 < most) { const double l = match[lag - 1], m = match[lag], r = match[lag + 1], d = l - 2 * m + r; if (d < 0) exact += std::clamp(.5 * (l - r) / d, -.5, .5); }
    h.root = uint16_t(std::lround((noteOf(ar::rate / exact) + 100) * 100));
    int peak = 1;
    for (size_t i = 0; i < lag; ++i) peak = std::max(peak, std::abs(x[i]));
    for (size_t i = 0; i < 32; ++i) h.wave.push_back(uint8_t(std::clamp(15.5 + 15.5 * x[std::min(lag - 1, i * lag / 32)] / peak, 0., 31.)));
    return h;
}

std::string text(const Bytes& d, size_t at, size_t size) {
    std::string s;
    for (size_t i = 0; i < size && at + i < d.size() && d[at + i]; ++i) { const auto c = d[at + i]; if (c < 0x80) s += char(c); else { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); } }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
}

std::unique_ptr<Chip> snesChip(const Part& p) { return std::make_unique<Snes>(p); }

bool isSpc(const Bytes& d) { return d.size() >= Snes_Spc::spc_min_file_size && !std::memcmp(d.data(), "SNES-SPC700 Sound File Data", 27); }

std::string readSpc(const Bytes& file, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r = {};
    if (!isSpc(file)) return "The file is damaged.";
    // The notes at the front come in two forms: numbers as text, or as bytes.
    double seconds = 0, fades = 0;
    if (file[0x23] == 26) {
        r.title = text(file, 0x2e, 32);
        r.game = text(file, 0x4e, 32);
        r.by = text(file, 0x6e, 16);
        const auto number = [&](size_t at, size_t size) { // -1: it is none
            int v = 0;
            size_t i = 0;
            for (; i < size && file[at + i] >= '0' && file[at + i] <= '9'; ++i) v = v * 10 + file[at + i] - '0';
            for (size_t k = i; k < size; ++k) if (file[at + k]) return -1;
            return v;
        };
        const int a = number(0xa9, 3), b = number(0xac, 5);
        const bool asText = a >= 0 && b >= 0 && (file[0xa9] || !file[0xaa]) && !(file[0xb0] >= 'A' && !file[0xb1]);
        seconds = asText ? a : file[0xa9] | file[0xaa] << 8;
        fades = asText ? b / 1000. : (file[0xac] | file[0xad] << 8) / 1000.;
        r.author = text(file, asText ? 0xb1 : 0xb0, 32);
        if (seconds > 3600) seconds = 0;
    }
    for (size_t at = 0x10208, end = file.size(); file.size() > 0x10210 && !std::memcmp(&file[0x10200], "xid6", 4) && at + 4 <= end;) { // longer names
        const int id = file[at], kind = file[at + 1];
        const size_t size = kind ? file[at + 2] | file[at + 3] << 8 : 0;
        at += 4;
        if (size > end - at) break;
        if (id == 1) r.title = text(file, at, size); else if (id == 2) r.game = text(file, at, size); else if (id == 3) r.author = text(file, at, size);
        at += (size + 3) & ~size_t(3);
    }
    r.system = "Super Nintendo";
    double length = o.known ? o.known(1) : 0;
    if (length <= 0) length = seconds > 0 ? seconds : o.run ? o.run(1) : 180;
    length = std::clamp(length, 1., 3600.);
    r.loops = seconds <= 0 || fades > 0;
    const double all = length + 4, run = o.seconds > 0 ? std::min(all, o.seconds) : all;

    auto machine = std::make_unique<Snes_Spc>();
    machine->init();
    Bytes whole = file;
    whole.resize(std::max<size_t>(whole.size(), Snes_Spc::spc_file_size));
    if (machine->load_spc(whole.data(), long(whole.size()))) return "The file is damaged.";
    machine->clear_echo();
    auto moments = std::make_shared<Moments>();
    Part p;
    p.kind = Kind::SnesDsp;
    p.clock = 1024000;
    auto& dsp = machine->the_dsp();
    std::array<int, 128> was;
    was.fill(-1);
    std::array<int, 8> level;
    level.fill(-1);
    std::map<uint64_t, std::pair<uint16_t, int>> known;   // pitches of samples, and where their waves are
    std::array<int, 8> shown;
    shown.fill(-1);
    std::array<short, 2 * look> out;
    const long end = long(run * ar::rate);
    // The loudest half second of the first ones sets the volume: only those, so that it stays when the rest is run.
    double sum = 0, most = 0, peak = 0;
    long now = 0;
    for (; now < end; now += look) {
        if (now % between == 0) {
            moments->all.push_back(std::make_unique<Snes_Spc>());
            moments->all.back()->copy_from(*machine);
        }
        const auto time = uint32_t(double(now) / ar::rate * tickRate);
        const auto put = [&](int reg, int value) { p.writes.push_back({time, Write::Register, uint16_t(reg), uint16_t(value)}); };
        if (machine->play(2 * look, out.data())) break;
        if (now < 14 * ar::rate) {
            for (short x : out) { sum += double(x) * x; peak = std::max(peak, std::abs(double(x))); }
            if (now % (ar::rate / 2) == ar::rate / 2 - look) { most = std::max(most, sum / ar::rate); sum = 0; }
        }
        for (int reg = 0; reg < 128; ++reg) {
            const int low = reg & 15;
            if (low > 4 && low < 12 && low != 5) continue; // envelopes, and what nobody looks at
            if (const int v = dsp.read(reg); v != was[size_t(reg)] && reg != 0x4c && reg != 0x5c && reg != 0x7c) put(reg, was[size_t(reg)] = v);
        }
        const int struck = dsp.take_kon();
        for (int v = 0; v < 8; ++v) {
            if (struck >> v & 1) {
                const uint8_t* ram = machine->smp_ram();
                const int entry = (dsp.read(0x5d) << 8) + dsp.read(v * 16 + 4) * 4;
                const auto word = [&](int at) { return ram[at & 0xffff] | ram[(at + 1) & 0xffff] << 8; };
                const int start = word(entry), loop = word(entry + 2);
                uint64_t key = uint64_t(start) << 16 | uint64_t(loop);
                for (int i = 0; i < 27; ++i) key = key * 1099511628211u ^ ram[(start + i) & 0xffff];
                auto it = known.find(key);
                if (it == known.end()) {
                    auto h = listen(ram, start, loop);
                    int place = -1;
                    if (h.root && p.memory.size() < 4000) {
                        place = int(p.memory.size());
                        for (uint8_t bank = 0; bank < 8; ++bank) p.memory.push_back({bank, 32, 0, h.wave});
                    }
                    it = known.emplace(key, std::pair{h.root, place}).first;
                }
                put(0x80 + v, it->second.first);
                if (it->second.second >= 0 && shown[size_t(v)] != it->second.second) p.writes.push_back({time, Write::Memory, uint16_t((shown[size_t(v)] = it->second.second) + v), 0});
            }
            if (const int e = dsp.read(v * 16 + 8); e != level[size_t(v)]) put(0x90 + v, level[size_t(v)] = e);
        }
        if (struck) put(0xa0, struck);
        if (progress) {
            progress->done = float(double(now) / ar::rate / all);
            if (progress->cancel) return "Stopped.";
        }
    }
    most = std::max(most, sum / ar::rate);
    r.gain = most > 0 ? std::clamp(std::min(.13 / std::sqrt(most), .7 / peak) * 2 * 32768, 1., 6.) : 1;
    if (const int target = file[0x100 + 0xfa]; target && file[0x100 + 0xf1] & 1) r.rate = 8000. / target; // of the first timer, which most players go by
    p.moments = std::move(moments);
    r.parts.push_back(std::move(p));
    r.end = uint32_t(double(now) / ar::rate * tickRate);
    r.length = std::min(uint32_t(length * tickRate), r.end);
    r.complete = run >= all;
    return {};
}
}
