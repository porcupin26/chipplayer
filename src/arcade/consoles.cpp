#include "arcade/consoles.h"
#include "arcade/board.h"
#include "arcade/cpu6502.h"
#include "arcade/cpugb.h"
#include "arcade/z80.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ar {
namespace {
using Bytes = std::vector<uint8_t>;
constexpr double fade = 4;                      // seconds to run beyond the end
constexpr double first = 14;                    // the loudness of these seconds counts: they are run in any case
constexpr double brief = 2;                     // enough to know whether a song sounds at all
constexpr size_t mostWrites = 6'000'000;

int two(const Bytes& d, size_t at) { return at + 1 < d.size() ? d[at] | d[at + 1] << 8 : 0; }
std::string text(const Bytes& d, size_t at, size_t size) {
    std::string s;
    for (size_t i = 0; i < size && at + i < d.size() && d[at + i]; ++i) { const auto c = d[at + i]; if (c < 32) continue; if (c < 0x80) s += char(c); else { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); } }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s == "<?>" || s == "?" ? "" : s;
}

// The chips of a machine, and what they are told
class Tape {
public:
    explicit Tape(double clockOfTheMachine) : clock(clockOfTheMachine) {}
    int add(Kind k, double hz, double volume = 1, std::array<uint8_t, 4> how = {}) {
        Part p;
        p.kind = k; p.clock = hz; p.volume = volume; p.how = how;
        parts.push_back(std::move(p));
        used.push_back(false);
        return int(parts.size()) - 1;
    }
    void put(int part, uint64_t time, int reg, int value, bool counts = true) {
        auto& p = parts[size_t(part)];
        if (p.writes.size() >= mostWrites) { full = true; return; }
        p.writes.push_back({uint32_t(double(time) / clock * tickRate), Write::Register, uint16_t(reg), uint16_t(value)});
        if (counts) used[size_t(part)] = true;
    }
    void memory(int part, uint64_t time, uint32_t start, Bytes data) {
        auto& p = parts[size_t(part)];
        if (p.memory.size() >= 0xffff) return;
        p.memory.push_back({0, 0x10000, start, std::move(data)});
        p.writes.push_back({uint32_t(double(time) / clock * tickRate), Write::Memory, uint16_t(p.memory.size() - 1), 0});
    }
    Part& part(int i) { return parts[size_t(i)]; }
    // Parts that nobody has spoken to are left out, but never all of them.
    void into(Recording& r) {
        for (size_t i = 0; i < parts.size(); ++i) if (used[i]) r.parts.push_back(std::move(parts[i]));
        if (r.parts.empty()) r.parts.push_back(std::move(parts[0]));
    }
    bool full = false;
private:
    double clock;
    std::vector<Part> parts;
    std::vector<bool> used;
};

struct Run { double length, all, seconds; };
Run plan(const AtariOptions& o, const Recording& r) {
    double length = o.known ? o.known(r.song) : 0;
    if (length <= 0) length = o.run ? o.run(r.song) : 180;
    length = std::clamp(length, 1., 3600.);
    const double all = length + fade;
    return {length, all, o.seconds > 0 ? std::min(all, o.seconds) : all};
}

// When the last sound has gone, in seconds: a tune that ends by itself says so to nobody.
double lastSound(const Recording& r) {
    double last = 0;
    for (const auto& p : r.parts) {
        const auto reader = Reader::of(r, p);
        const int voices = reader->count();
        const double end = r.end / tickRate;
        size_t i = 0;
        double told = 0;
        for (double now = 0; now < end; now += .05) {
            for (; i < p.writes.size() && p.writes[i].time / tickRate <= now; ++i) {
                const auto& w = p.writes[i];
                const double at = w.time / tickRate;
                if (at > told) { reader->pass(at - told); told = at; }
                if (w.what == Write::Register) reader->write(w.reg, w.value);
            }
            if (now > told) { reader->pass(now - told); told = now; }
            for (int v = 0; v < voices; ++v) if (const auto o = reader->voice(v); o.on && o.level > .1f) { last = std::max(last, now); break; }
        }
    }
    return last;
}

std::string finish(Recording& r, Tape& tape, const Run& run, double played, double rate, bool known) {
    tape.into(r);
    r.rate = rate;
    r.end = uint32_t(played * tickRate);
    r.length = std::min(uint32_t(run.length * tickRate), r.end);
    r.loops = true;
    r.complete = run.seconds >= run.all || tape.full;
    if (run.seconds <= brief) return {};
    // The loudness has to be the same when more of the tune arrives, so it is taken from its beginning.
    const auto length = r.length;
    r.length = uint32_t(std::min(played, first) * tickRate);
    r.gain = 1;
    r.gain = std::clamp(evenGain(r), .25, 4.);
    r.length = length;
    if (r.complete && !known) {
        const double last = lastSound(r);
        if (last > 0 && last < played - 6) { r.length = uint32_t((last + .5) * tickRate); r.end = std::min(r.end, r.length); r.loops = false; }
    }
    return {};
}

// Goes through the time of a tune: `each` is called for every picture, or whatever the player goes by.
template <class Each> std::string through(const Run& run, double clock, core::Progress* progress, const uint64_t& time, const Tape& tape, Each each) {
    const auto end = uint64_t(run.seconds * clock);
    for (int n = 0; time < end && !tape.full; ++n) {
        each(end);
        if (!progress || n % 16) continue;
        progress->done = float(double(time) / clock / run.all);
        if (progress->cancel) return "Stopped.";
    }
    return {};
}

// --- the NES -------------------------------------------------------------------------------------------------

class Famicom final : public Cpu6502 {
public:
    Famicom(const Bytes& file, double clock) : Cpu6502(false), tape(clock), mem(0x10000, 0) {
        chips = file[0x7b];
        nes = tape.add(Kind::Nes, clock);
        if (chips & 1) vrc6 = tape.add(Kind::Vrc6, clock);
        if (chips & 2) vrc7 = tape.add(Kind::Ym2413, 3579545, 1.2, {1});
        if (chips & 4) disk = tape.add(Kind::DiskSystem, clock);
        if (chips & 8) mmc5 = tape.add(Kind::Mmc5, clock);
        if (chips & 16) namco = tape.add(Kind::Namco163, clock);
        if (chips & 32) sunsoft = tape.add(Kind::Ay8910, clock / 2, .8, {0x10});
        const int load = two(file, 8) ? two(file, 8) : 0x8000; // some leave it out
        const bool banked = std::any_of(file.begin() + 0x70, file.begin() + 0x78, [](uint8_t b) { return b; });
        const size_t before = banked ? size_t(load & 0xfff) : 0;
        rom.assign(before, 0);
        rom.insert(rom.end(), file.begin() + 0x80, file.end());
        if (!banked) { for (size_t i = 0; i < rom.size() && load + i < 0x10000; ++i) mem[size_t(load) + i] = rom[i]; }
        else {
            for (int i = 0; i < 8; ++i) choose(8 + i, file[size_t(0x70 + i)]);
            if (chips & 4) { choose(6, file[0x76]); choose(7, file[0x77]); }
        }
        for (int reg = 0; reg < 0x14; ++reg) tape.put(nes, 0, reg, 0);
        tape.put(nes, 0, 0x15, 15);
        tape.put(nes, 0, 0x17, 0x40);
        if (disk >= 0) { tape.put(disk, 0, 0x8a, 0xe8, false); tape.put(disk, 0, 0x83, 0x80, false); tape.put(disk, 0, 0x87, 0x80, false); }
    }
    static constexpr uint16_t trap = 0x4ff0;    // where a routine returns to
    void call(int at, uint8_t with, uint8_t other) {
        a = with; x = other; y = 0;
        write(uint16_t(0x100 + s--), uint8_t((trap - 1) >> 8));
        write(uint16_t(0x100 + s--), uint8_t(trap - 1));
        pc = uint16_t(at);
    }
    Tape tape;

    uint8_t read(uint16_t at) override {
        if (at < 0x2000) return mem[at & 0x7ff];
        if (at < 0x4000) return 0;
        if (at == 0x4015) return uint8_t((status & 15) | (time < sampleEnd ? 16 : 0));
        if (disk >= 0 && at >= 0x4040 && at < 0x4093) return at < 0x4080 ? uint8_t(mem[at] | 0x40) : at == 0x4090 ? uint8_t(0x40 | (mem[0x4080] & 63)) : at == 0x4092 ? uint8_t(0x40 | (mem[0x4084] & 63)) : 0x40;
        if (mmc5 >= 0 && (at == 0x5205 || at == 0x5206)) { const int p = mem[0x5205] * mem[0x5206]; return uint8_t(at & 1 ? p : p >> 8); }
        if (namco >= 0 && at >= 0x4800 && at < 0x5000) { const auto v = inner[place & 127]; advance(); return v; }
        return at < 0x4100 ? 0x40 : mem[at];
    }
    void write(uint16_t at, uint8_t v) override {
        if (at < 0x2000) { mem[at & 0x7ff] = v; return; }
        if (at < 0x4000) return;
        if (at < 0x4018) {
            if (at == 0x4014 || at == 0x4016) return;
            if (at == 0x4015) { if (v & 16) { if (time >= sampleEnd) sample(); } else sampleEnd = 0; status = v; }
            if (at >= 0x4010 && at < 0x4014) mem[at] = v;
            tape.put(nes, time, at & 0x1f, v);
            return;
        }
        if (disk >= 0 && at >= 0x4040 && at < 0x408b) { mem[at] = v; tape.put(disk, time, at & 0xff, v); return; }
        if (at >= 0x5ff6 && at < 0x6000) { if (at >= 0x5ff8 || disk >= 0) choose(at - 0x5ff0, v); return; }
        if (mmc5 >= 0 && at >= 0x5000 && at < 0x5016) { tape.put(mmc5, time, at & 0x1f, v); return; }
        if (namco >= 0 && at >= 0x4800 && at < 0x5000) { inner[place & 127] = v; tape.put(namco, time, place & 127, v); advance(); return; }
        if (at < 0x8000) { mem[at] = v; return; }
        if (namco >= 0 && at >= 0xf800) { place = v; return; }
        if (vrc7 >= 0 && at == 0x9010) { chosen = v; return; }
        if (vrc7 >= 0 && at == 0x9030) { tape.put(vrc7, time, chosen & 63, v); return; }
        if (vrc6 >= 0 && at >= 0x9000 && at < 0xb003 && (at & 0xfff) < 3) { tape.put(vrc6, time, ((at >> 12) - 9) * 4 + (at & 3), v); return; }
        if (sunsoft >= 0 && at >= 0xc000) { if (at < 0xe000) chosen = v; else tape.put(sunsoft, time, chosen & 15, v); return; }
        if (disk >= 0 && at < 0xe000) mem[at] = v;
    }
private:
    int chips = 0, nes = 0, vrc6 = -1, vrc7 = -1, disk = -1, mmc5 = -1, namco = -1, sunsoft = -1, chosen = 0, place = 0, status = 0;
    uint64_t sampleEnd = 0;
    Bytes mem, rom;
    std::array<uint8_t, 128> inner{};
    std::map<uint32_t, uint64_t> sent;          // samples that the chip has: where, and what they are like

    void advance() { if (place & 0x80) place = 0x80 | ((place + 1) & 127); }
    void choose(int window, int bank) {
        const size_t from = size_t(bank) << 12, to = size_t(window) << 12;
        for (size_t i = 0; i < 0x1000; ++i) mem[to + i] = from + i < rom.size() ? rom[from + i] : 0;
    }
    void sample() { // the chip reads it by itself, from what is there now
        static constexpr int speeds[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};
        const uint32_t from = 0xc000 + mem[0x4012] * 64u, size = mem[0x4013] * 16u + 1;
        sampleEnd = mem[0x4010] & 0x40 ? ~uint64_t(0) : time + uint64_t(size) * 8 * uint64_t(speeds[mem[0x4010] & 15]);
        Bytes data;
        uint64_t like = size;
        for (uint32_t i = 0; i < size; ++i) { data.push_back(mem[(from + i - (from + i > 0xffff ? 0x8000 : 0)) & 0xffff]); like = (like ^ data.back()) * 1099511628211u; }
        auto& had = sent[from];
        if (had != like) { had = like; tape.memory(nes, time, from, std::move(data)); }
    }
};

std::string readNsf(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r.songs = std::max<int>(1, d[6]);
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : std::clamp<int>(d[7], 1, r.songs);
    r.game = text(d, 0x0e, 32); r.author = text(d, 0x2e, 32); r.date = text(d, 0x4e, 32);
    r.system = "NES";
    const bool pal = (d[0x7a] & 3) == 1;
    const double clock = pal ? 1662607 : 1789773;
    const int speed = two(d, pal ? 0x78 : 0x6e), start = two(d, 0x0a), play = two(d, 0x0c);
    if (two(d, 8) && two(d, 8) < 0x6000) return "The file is damaged.";
    const double micro = speed > 200 ? speed : pal ? 19997 : 16639;
    const auto every = uint64_t(micro * clock / 1e6);
    const auto run = plan(o, r);
    Famicom c(d, clock);
    c.call(start, uint8_t(r.song - 1), pal);
    for (const auto end = std::min(uint64_t(clock * 5), uint64_t(run.seconds * clock)); c.pc != Famicom::trap && c.time < end;) c.step();
    uint64_t next = c.time;
    if (const auto error = through(run, clock, progress, c.time, c.tape, [&](uint64_t) {
        if (c.pc == Famicom::trap) c.call(play, 0, 0);
        next += every;
        while (c.time < next && c.pc != Famicom::trap) c.step();
        if (c.pc == Famicom::trap) c.time = std::max(c.time, next); else if (c.time > next + every) next = c.time;
    }); !error.empty()) return error;
    return finish(r, c.tape, run, double(c.time) / clock, 1e6 / micro, o.known && o.known(r.song) > 0);
}

// --- the Game Boy --------------------------------------------------------------------------------------------

class GameBoy final : public CpuGb {
public:
    explicit GameBoy(const Bytes& file) : tape(4194304), mem(0x10000, 0) {
        chip = tape.add(Kind::GameBoy, 4194304, .75);
        load = two(file, 6);
        rom.assign(size_t(load), 0);
        rom.insert(rom.end(), file.begin() + 0x70, file.end());
        size_t whole = 0x8000; // as cartridges have it, which do not look at the higher bits of a number that is too large
        while (whole < rom.size()) whole *= 2;
        rom.resize(whole, 0xff);
        std::copy(rom.begin(), rom.begin() + 0x8000, mem.begin());
        for (int n = 0; n < 0x40 && load >= 0x40; n += 8) { // those that begin at zero have it all with them
            mem[size_t(n)] = 0xc3; mem[size_t(n + 1)] = uint8_t(load + n); mem[size_t(n + 2)] = uint8_t((load + n) >> 8); }
        mem[0xff06] = file[0x0e]; mem[0xff07] = file[0x0f];
        for (const auto [reg, v] : {std::pair{0x26, 0x80}, {0x24, 0x77}, {0x25, 0xff}, {0x1a, 0x80}}) write(uint16_t(0xff00 + reg), uint8_t(v));
    }
    static constexpr uint16_t trap = 0xfea0;
    uint8_t read(uint16_t at) override { return at == 0xff26 ? uint8_t(mem[at] | 0x70) : mem[at]; }
    void write(uint16_t at, uint8_t v) override {
        if (at < 0x2000) return;
        if (at < 0x4000) {
            const size_t bank = std::max<size_t>(1, v & ((rom.size() >> 14) - 1));
            std::copy_n(rom.begin() + std::ptrdiff_t(bank << 14), 0x4000, mem.begin() + 0x4000);
            return;
        }
        if (at < 0x8000) return;
        mem[at] = v;
        if (at >= 0xff10 && at < 0xff40) tape.put(chip, time >> twice(), at - 0xff10, v);
    }
    int twice() const { return mem[0xff07] >> 7; } // the Game Boy Color's higher speed
    double every() const { // cycles of 4.19 MHz between two calls
        const int how = mem[0xff07];
        if (!(how & 4)) return 70224;
        static constexpr int steps[4] = {1024, 16, 64, 256};
        return double(steps[how & 3] * (256 - mem[0xff06])) / (1 + twice());
    }
    Tape tape;
private:
    int chip = 0, load = 0;
    Bytes mem, rom;
};

std::string readGbs(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r.songs = std::max<int>(1, d[4]);
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : std::clamp<int>(d[5], 1, r.songs);
    r.game = text(d, 0x10, 32); r.author = text(d, 0x30, 32); r.date = text(d, 0x50, 32);
    r.system = "Game Boy";
    const int load = two(d, 6);
    if (load >= 0x8000) return "The file is damaged.";
    constexpr double clock = 4194304;
    const auto run = plan(o, r);
    GameBoy c(d);
    c.sp = uint16_t(two(d, 0x0c));
    c.r[7] = uint8_t(r.song - 1);
    c.pc = GameBoy::trap;
    c.call(uint16_t(two(d, 8)));
    uint64_t time = 0;
    double next = 0;
    const auto go = [&](double until) { while (c.pc != GameBoy::trap && !c.halted && double(c.time >> c.twice()) < until) c.step(); time = c.time >> c.twice(); };
    go(clock * 5);
    next = double(time);
    const double rate = clock / c.every();
    if (const auto error = through(run, clock, progress, time, c.tape, [&](uint64_t) {
        if (c.halted) { c.halted = false; }
        else if (c.pc == GameBoy::trap) c.call(uint16_t(two(d, 0x0a)));
        next += c.every();
        go(next);
        if (c.pc == GameBoy::trap || c.halted) { if (double(time) < next) { c.time = uint64_t(next) << c.twice(); time = uint64_t(next); } }
        else next = std::max(next, double(time));
    }); !error.empty()) return error;
    return finish(r, c.tape, run, double(time) / clock, rate, o.known && o.known(r.song) > 0);
}

// --- the PC Engine --------------------------------------------------------------------------------------------

class Engine final : public Cpu6502 {
public:
    static constexpr double clock = 7159090.9;
    explicit Engine(const Bytes& file) : Cpu6502(true), tape(clock), rom(0x100000, 0xff), ram(0x8000, 0) {
        chip = tape.add(Kind::HuC6280, clock / 2);
        for (int i = 0; i < 8; ++i) bank[i] = file[size_t(8 + i)];
        const size_t at = size_t(two(file, 0x18) | two(file, 0x1a) << 16) & 0xfffff;
        for (size_t i = 0; 0x20 + i < file.size() && at + i < rom.size(); ++i) rom[at + i] = file[0x20 + i];
    }
    static constexpr uint16_t trap = 0x1fff;
    uint8_t read(uint16_t at) override {
        const int b = bank[at >> 13], low = at & 0x1fff;
        if (b < 0x80) return rom[size_t(b << 13 | low)];
        if (b >= 0xf8 && b < 0xfc) return ram[size_t((b & 3) << 13 | low)]; // the SuperGrafx has four times as much, and tunes use it for themselves
        if (b != 0xff) return 0xff;
        switch (low) {
        case 0: { const bool was = picture; picture = false; return was ? 0x20 : 0; }
        case 0xc00: case 0xc01: return uint8_t(left > 0 ? (left - 1) / 1024 : 0);
        case 0x1402: return off;
        case 0x1403: return uint8_t((ticked ? 4 : 0) | (picture ? 2 : 0));
        default: return 0xff;
        }
    }
    void write(uint16_t at, uint8_t v) override {
        const int b = bank[at >> 13], low = at & 0x1fff;
        if (b >= 0xf8 && b < 0xfc) { ram[size_t((b & 3) << 13 | low)] = v; return; }
        if (b != 0xff) return;
        if (low >= 0x800 && low < 0x80a) { tape.put(chip, time, low & 15, v); return; }
        switch (low) {
        case 0: latch = v & 31; break;
        case 2: if (latch == 5) control = v; break;
        case 0xc00: reload = ((v & 127) + 1) * 1024; break;
        case 0xc01: if (v & 1 && !timer) left = reload; timer = v & 1; break;
        case 0x1402: off = v; break;
        case 0x1403: ticked = false; break;
        default: break;
        }
    }
    void video(int which, uint8_t v) override { if (which == 0) latch = v & 31; else if (which == 1 && latch == 5) control = v; }
    void go(uint64_t until) { // both sources of interrupts run along
        while (time < until) {
            if (!(p & I)) {
                if (ticked && !(off & 4)) { ticked = false; interrupt(0xfffa); }
                else if (picture && !(off & 2)) interrupt(0xfff8);
            }
            const auto before = time;
            if (pc == trap) { // nothing to do until something happens
                uint64_t next = std::min(until, nextPicture);
                if (timer && !ticked) next = std::min(next, time + uint64_t(std::max(1, left)));
                time = std::max(time + 1, next);
            } else step();
            const auto gone = int64_t(time - before);
            if (timer && (left -= int(std::min<int64_t>(gone, 1 << 24))) <= 0) { ticked = true; while (left <= 0) left += reload; }
            while (time >= nextPicture) { nextPicture += uint64_t(clock / 59.826); if (control & 8) picture = true; }
        }
    }
    Tape tape;
private:
    int chip = 0, latch = 0, control = 0, off = 0, reload = 1024, left = 0;
    bool timer = false, ticked = false, picture = false;
    uint64_t nextPicture = 119000;
    Bytes rom, ram;
};

std::string readHes(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r.songs = 256;                              // nobody says how many there are
    r.song = o.song >= 1 && o.song <= 256 ? o.song : d[5] + 1;
    if (d[0x40] >= ' ' && d[0x40] < 127) { r.game = text(d, 0x40, 32); r.author = text(d, 0x60, 32); r.date = text(d, 0x80, 32); }
    if (std::any_of(r.game.begin(), r.game.end(), [](char c) { return c < 0; })) r.game = r.author = r.date = "";
    r.system = "PC Engine";
    const auto run = plan(o, r);
    Engine c(d);
    c.a = uint8_t(r.song - 1);
    c.write(0x21ff, 0);
    c.s = 0xfd;
    { const auto high = uint16_t(0x21ff), low = uint16_t(0x21fe); c.write(high, uint8_t((Engine::trap - 1) >> 8)); c.write(low, uint8_t(Engine::trap - 1)); }
    c.pc = uint16_t(two(d, 6));
    if (const auto error = through(run, Engine::clock, progress, c.time, c.tape, [&](uint64_t end) { c.go(std::min(end, c.time + 119318)); }); !error.empty()) return error;
    return finish(r, c.tape, run, double(c.time) / Engine::clock, 0, o.known && o.known(r.song) > 0);
}

// --- machines with a Z80 ----------------------------------------------------------------------------------------

class Home : public Z80 {
public:
    static constexpr double clock = 3579545;
    Tape tape{clock};
    int psg = -1, scc = -1, sega = -1, fm = -1, audio = -1;
    bool stereo = false;
    static constexpr uint16_t trap = 0xffff;
    void run(int at) { sp = uint16_t(sp - 2); store(sp, uint8_t(trap)); store(uint16_t(sp + 1), uint8_t(trap >> 8)); pc = uint16_t(at); }
    void go(uint64_t until) { while (pc != trap && !halted && time < until) { if (pc < 0x38) system(); step(); } }
    virtual void system() {}            // calls to what the machine has built in
    uint8_t in(uint16_t port) override {
        const int p = port & 255;
        if (p == 0xa2) return regs[chosen & 15];
        if (p == 0xc0 && audio >= 0) { // the timers and the samples are ready whenever somebody asks, but not at once after they were told to be quiet
            const bool now = ready;
            ready = true;
            return now ? 0xfe : 0x06;
        }
        if (p == 0xfe) return paged;
        if (p == 0xf2) return uint8_t(fm >= 0 ? detect & 3 : 0xff);
        return 0;
    }
    void out(uint16_t port, uint8_t v, uint64_t at) override {
        const int p = port & 255;
        if (p == 0xa0) chosen = v;
        else if (p == 0xa1 && psg >= 0) { regs[chosen & 15] = v; tape.put(psg, at, chosen & 15, v, (chosen & 15) > 7 && v & 31 && (chosen & 15) < 11); }
        else if ((p == 0x7e || p == 0x7f || (coleco && p >= 0xe0)) && sega >= 0) tape.put(sega, at, 0, v);
        else if (p == 6 && stereo) tape.put(sega, at, 1, v);
        else if ((p == 0x7c || p == 0xf0) && fm >= 0) chosenFm = v;
        else if ((p == 0x7d || p == 0xf1) && fm >= 0) tape.put(fm, at, chosenFm & 63, v, chosenFm >= 0x20);
        else if (p == 0xf2) detect = v;
        else if (p == 0xc0 && audio >= 0) chosenAudio = v;
        else if (p == 0xc1 && audio >= 0 && chosenAudio == 4 && v & 0x80) ready = false;
        else if (p == 0xc1 && audio >= 0) tape.put(audio, at, chosenAudio, v, chosenAudio >= 0xb0);
        else if (p == 0xfe) { paged = v; bank(0, v); }
    }
    virtual void bank(int, int) {}
    bool coleco = false;
private:
    uint8_t regs[16] = {}, chosen = 0, chosenFm = 0, chosenAudio = 0, detect = 0, paged = 0;
    bool ready = false;
};

std::string play(Home& c, const Run& run, double every, int start, int again, int song, core::Progress* progress, uint16_t stack, double& played) {
    c.sp = stack;
    c.r[7] = uint8_t(song);
    c.run(start);
    c.go(std::min(uint64_t(Home::clock * 5), uint64_t(run.seconds * Home::clock)));
    double next = double(c.time);
    const auto error = through(run, Home::clock, progress, c.time, c.tape, [&](uint64_t) {
        if (c.halted) { c.halted = false; ++c.pc; }
        else if (c.pc == Home::trap) { c.sp = stack; c.run(again); }
        next += every;
        c.go(uint64_t(next));
        if (c.pc == Home::trap || c.halted) c.time = std::max(c.time, uint64_t(next)); else next = std::max(next, double(c.time));
    });
    played = double(c.time) / Home::clock;
    return error;
}

class Msx final : public Home {
public:
    explicit Msx(const Bytes& file) : d(file) {
        const int how = file[0x0f], load = two(file, 4), size = two(file, 6);
        extra = file[3] == 'X' ? file[0x0e] : 0;
        if (how & 2) { sega = tape.add(Kind::Sn76489, clock, .5, {9, 0, 16}); stereo = how & 4; if (how & 1) fm = tape.add(Kind::Ym2413, clock); }
        else {
            psg = tape.add(Kind::Ay8910, clock / 2, .7);
            if (!(how & 4) && !(how & 0x80)) scc = tape.add(Kind::K051649, clock / 2, .9);
            if (how & 1) fm = tape.add(Kind::Ym2413, clock);
            if (how & 8) audio = tape.add(Kind::Y8950, clock);
        }
        std::fill(memory.begin(), memory.begin() + 0x4000, uint8_t(0xc9));
        static constexpr uint8_t bios[] = {0xd3, 0xa0, 0xf5, 0x7b, 0xd3, 0xa1, 0xf1, 0xc9, 0xd3, 0xa0, 0xdb, 0xa2, 0xc9}; // writes to the PSG, and reads
        std::copy(std::begin(bios), std::end(bios), memory.begin() + 1);
        static constexpr uint8_t ways[] = {0xc3, 1, 0, 0xc3, 9, 0};
        std::copy(std::begin(ways), std::end(ways), memory.begin() + 0x93);
        for (int i = 0; i < size && load + i < 0x10000 && size_t(0x10 + extra + i) < d.size(); ++i) memory[size_t(load + i)] = d[size_t(0x10 + extra + i)];
        banks = size_t(0x10 + extra + size);
        width = file[0x0d] & 0x80 ? 0x2000 : 0x4000;
        count = file[0x0d] & 0x7f;
        lowest = file[0x0c];
        under.assign(memory.begin() + 0x8000, memory.begin() + 0xc000);
    }
    void store(uint16_t at, uint8_t v) override {
        const bool banked = at >= 0x8000 && at < 0xc000;
        if (!banked || memoryOnly() || !shown[at >= 0xa000 && width == 0x2000]) memory[at] = v;
        if (!banked || memoryOnly()) return;
        if (at == 0x9000) bank(0, v);
        else if (at == 0xb000) bank(1, v);
        else if (scc >= 0 && ((at & 0xff00) == 0x9800 || (at & 0xff00) == 0xb800)) {
            const int low = at & 255;
            const bool plus = at & 0x2000;
            const int waves = plus ? 0xa0 : 0x80;
            if (low < waves) tape.put(scc, time, (plus ? 4 : 0) << 8 | low, v, false);
            else if (low < waves + 0x20) { const int k = low & 15; if (k < 10) tape.put(scc, time, 1 << 8 | k, v, false); else if (k < 15) tape.put(scc, time, 2 << 8 | (k - 10), v, v & 15); else tape.put(scc, time, 3 << 8, v, false); }
        }
    }
    void system() override { // the calls from one slot to another, of which there is only one here
        if (pc == 0x30 && memory[0x30] == 0xc9) { // the address stands behind the call
            const int back = memory[sp] | memory[uint16_t(sp + 1)] << 8, next = back + 3;
            store(sp, uint8_t(next));
            store(uint16_t(sp + 1), uint8_t(next >> 8));
            pc = uint16_t(memory[uint16_t(back + 1)] | memory[uint16_t(back + 2)] << 8);
        }
        else if (pc == 0x0c && memory[0x0c] == 0xc9) r[7] = memory[pair(2)];
    }
    void bank(int half, int n) override {
        const size_t to = half && width == 0x2000 ? 0xa000 : 0x8000;
        if (memoryOnly()) { // every page is memory, and keeps what is written to it
            if (n < lowest || n - lowest >= count) n = -1; // all others are one and the same
            auto& before = pages[page];
            before.assign(memory.begin() + 0x8000, memory.begin() + 0xc000);
            page = n;
            auto it = pages.find(n);
            if (it == pages.end()) {
                Bytes fresh(0x4000, 0);
                if (n >= lowest && n - lowest < count) for (size_t i = 0; i < width; ++i) if (const size_t from = banks + size_t(n - lowest) * width + i; from < d.size()) fresh[i] = d[from];
                it = pages.emplace(n, std::move(fresh)).first;
            }
            std::copy(it->second.begin(), it->second.end(), memory.begin() + 0x8000);
            return;
        }
        if (!count) return;
        n -= lowest;
        shown[half && width == 0x2000] = n >= 0 && n < count;
        for (size_t i = 0; i < width; ++i) {
            const size_t from = banks + size_t(std::max(0, n)) * width + i;
            memory[to + i] = n >= 0 && n < count ? from < d.size() ? d[from] : 0 : under[to - 0x8000 + i];
        }
    }
private:
    const Bytes& d;
    size_t extra = 0, banks = 0, width = 0x4000;
    int count = 0, lowest = 0;
    bool shown[2] = {};
    std::map<int, Bytes> pages;
    int page = -1;                      // before anybody has chosen one
    Bytes under;
    bool memoryOnly() const { return !(d[0x0f] & 2) && d[0x0f] & 4; }
};

std::string readKss(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    const bool more = d[3] == 'X' && d[0x0e] >= 0x10;
    const int low = more ? two(d, 0x18) : 0;
    r.songs = more ? std::clamp(two(d, 0x1a) - low + 1, 1, 256) : 256;
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : 1;
    r.system = d[0x0f] & 2 ? d[0x0f] & 4 ? "Game Gear" : "Master System" : "MSX";
    const auto run = plan(o, r);
    Msx c(d);
    double played = 0;
    const double rate = d[0x0f] & 0x40 ? 50 : 60;
    if (const auto error = play(c, run, Home::clock / rate, two(d, 8), two(d, 0x0a), low + r.song - 1, progress, 0xf37c, played); !error.empty()) return error;
    return finish(r, c.tape, run, played, rate, o.known && o.known(r.song) > 0);
}

class Master final : public Home {
public:
    explicit Master(const Bytes& file) : rom(size_t(two(file, 8)), 0) {
        const int kind = file[0x28];
        coleco = kind == 2;
        stereo = kind == 1;
        sega = coleco ? tape.add(Kind::Sn76489, clock, .5, {3, 0, 15}) : tape.add(Kind::Sn76489, clock, .5, {9, 0, 16});
        if (!coleco) fm = tape.add(Kind::Ym2413, clock);
        rom.insert(rom.end(), file.begin() + 0xa0, file.end());
        std::fill(memory.begin(), memory.end(), uint8_t(0));
        const size_t whole = coleco ? 0x10000 : 0xc000;
        std::copy_n(rom.begin(), std::min(rom.size(), whole), memory.begin());
        for (int n = 1; n < 8; ++n) { memory[size_t(n * 8)] = 0xc3; memory[size_t(n * 8 + 1)] = file[size_t(0x10 + 2 * n)]; memory[size_t(n * 8 + 2)] = file[size_t(0x11 + 2 * n)]; }
        for (int i = 0; i < 4 && !coleco; ++i) store(uint16_t(0xfffc + i), file[size_t(0x20 + i)]);
    }
    void store(uint16_t at, uint8_t v) override {
        if (coleco) { if (at >= 0x6000 && at < 0x8000) for (size_t i = 0x6000; i < 0x8000; i += 0x400) memory[i | (at & 0x3ff)] = v; return; }
        if (at < 0x8000) return;
        if (at < 0xc000) { if (ram) memory[at] = v; return; }
        memory[at] = memory[at ^ 0x2000] = v;
        if (at < 0xfffc) return;
        if (at == 0xfffc) { ram = v & 8; return; }
        const size_t to = size_t(at - 0xfffd) << 14, from = size_t(v) << 14;
        for (size_t i = to ? 0 : 0x400; i < 0x4000; ++i) memory[to + i] = from + i < rom.size() ? rom[from + i] : 0;
    }
private:
    Bytes rom;
    bool ram = false;
};

std::string readSgc(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    static constexpr const char* names[] = {"Master System", "Game Gear", "ColecoVision"};
    r.songs = std::max<int>(1, d[0x25]);
    r.song = o.song >= 1 && o.song <= r.songs ? o.song : std::clamp(d[0x24] + 1, 1, r.songs);
    r.game = text(d, 0x40, 32); r.author = text(d, 0x60, 32); r.date = text(d, 0x80, 32);
    r.system = names[std::min<int>(2, d[0x28])];
    const auto run = plan(o, r);
    Master c(d);
    double played = 0;
    const double rate = d[5] & 1 ? 50 : 59.922;
    if (const auto error = play(c, run, Home::clock / rate, two(d, 0x0a), two(d, 0x0c), r.song - 1, progress, uint16_t(two(d, 0x0e)), played); !error.empty()) return error;
    return finish(r, c.tape, run, played, rate, o.known && o.known(r.song) > 0);
}

bool says(const Bytes& d, const char* t, size_t n) { return !std::memcmp(d.data(), t, n); }
}

bool isConsole(const Bytes& d) { return d.size() > 0xb0 && d.size() < 16u << 20 && (says(d, "NESM\x1a", 5) || says(d, "GBS\x01", 4) || says(d, "HESM", 4) || says(d, "KSCC", 4) || says(d, "KSSX", 4) || says(d, "SGC\x1a", 4)); }

std::string readConsole(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    if (!isConsole(d)) return "The file is damaged.";
    const auto read = [&](const AtariOptions& how) {
        r = {};
        switch (d[0]) {
        case 'N': return readNsf(d, how, r, progress);
        case 'G': return readGbs(d, how, r, progress);
        case 'H': return readHes(d, how, r, progress);
        case 'K': return readKss(d, how, r, progress);
        default: return readSgc(d, how, r, progress);
        }
    };
    auto how = o;
    if (!how.song && (d[0] == 'H' || d[0] == 'K')) { // These do not say where the music begins, and the first number is often the one for silence.
        how.seconds = brief;
        for (int song = 0; song < 16; ++song) {
            how.song = song;
            if (!read(how).empty() || lastSound(r) > .1) break;
            if (!song) song = r.song;           // 0 was the tune's own choice
            if (song >= r.songs) break;
        }
        const bool found = lastSound(r) > .1;
        how = o;
        how.song = found ? r.song : 0;
    }
    return read(how);
}
}
