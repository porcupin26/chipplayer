#include "arcade/voices.h"
#include <algorithm>
#include <cmath>

namespace ar {
double noteOf(double hz) { return hz > 0 ? std::clamp(69 + 12 * std::log2(hz / 440), -20., 160.) : 0; }

namespace {
// Bit n of the entry for an operator: it is bent by operator n.
constexpr uint8_t bends4[8][4] = {{0, 1, 2, 4}, {0, 0, 3, 4}, {0, 0, 2, 5}, {0, 1, 0, 6}, {0, 1, 0, 4}, {0, 1, 1, 1}, {0, 1, 0, 0}, {0, 0, 0, 0}};
constexpr uint8_t carriers4[8] = {8, 8, 8, 8, 10, 14, 14, 15};
float loud(double attenuation) { return float(std::clamp(1 - attenuation / 60, 0., 1.)); } // decibels

// The fine tuning moves the pitch by a little only, and is left out.
class Opm final : public Reader {
public:
    explicit Opm(double c) : clock(c) {}
    int count() const override { return 8; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg == 8) { const int v = value & 7; const bool on = value & 0x78; if (on && !key[size_t(v)]) strike(v); key[size_t(v)] = on; }
        r[reg & 255] = value;
    }
    Voice voice(int v) const override {
        constexpr int8_t steps[16] = {0, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 9, 9, 10, 11, 12}; // C sharp first; every fourth code is unused
        constexpr int slot[4] = {0, 2, 1, 3}; // the registers have the third operator before the second
        Voice o;
        o.shape = v == 7 && r[0x0f] & 0x80 ? Voice::Noise : Voice::Fm;
        o.name = "FM"; o.number = uint8_t(v + 1); o.on = key[size_t(v)];
        const int how = r[size_t(0x20 + v)], code = r[size_t(0x28 + v)];
        o.left = how & 0x40; o.right = how & 0x80; o.algorithm = how & 7; o.feedback = how >> 3 & 7;
        double least = 16;
        for (int i = 0; i < 4; ++i) {
            const auto at = [&](int base) { return r[size_t(base + 8 * slot[i] + v)]; };
            auto& p = o.op[size_t(i)];
            p.multiple = at(0x40) & 15 ? float(at(0x40) & 15) : .5f;
            p.volume = at(0x60) & 127; p.attack = at(0x80) & 31; p.scale = uint8_t((code >> 2 & 31) >> (3 - (at(0x80) >> 6)));
            p.decay = at(0xa0) & 31; p.second = at(0xc0) & 31; p.sustain = at(0xe0) >> 4; p.release = uint8_t((at(0xe0) & 15) * 2 + 1);
            if (isCarrier(o, i)) { least = std::min(least, double(p.multiple)); o.level = std::max(o.level, loud(p.volume * .75)); }
        }
        o.pitch = float(12 * (code >> 4) + 13 + steps[code & 15] + (r[size_t(0x30 + v)] >> 2) / 64. + 12 * std::log2(least * clock / 3579545));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 256> r{};
    std::array<bool, 8> key{};
};

// The AY-3-8910, also inside the YM2203, YM2608 and YM2610
struct Ay {
    std::array<uint8_t, 16> r{};
    double clock = 0;                   // of the tone counters: they count to the period 16 times for each wave
    Voice voice(int v, const char* name) const {
        Voice o;
        const int period = r[size_t(2 * v)] | (r[size_t(2 * v + 1)] & 15) << 8, volume = r[size_t(8 + v)];
        const bool tone = !(r[7] >> v & 1), noise = !(r[7] >> (3 + v) & 1);
        o.name = name; o.number = uint8_t(v + 1);
        o.shape = noise && !tone ? Voice::Noise : Voice::Pulse;
        o.level = volume & 16 ? .7f : volume & 15 ? loud((15 - (volume & 15)) * 3) : 0;
        o.on = (tone || noise) && o.level > 0;
        if (!o.on) o.level = 0;
        o.pitch = float(o.shape == Voice::Noise ? 90 - (r[6] & 31) : noteOf(clock / 16 / std::max(1, period)));
        return o;
    }
};

// YM2203, YM2608, YM2610 and YM2612: up to six voices of four operators, and what stands beside them
class Opn final : public Reader {
public:
    Opn(const Part& p) : kind(p.kind), clock(p.clock) {
        six = kind == Kind::Ym2612 || kind == Kind::Ym2608 || p.how[0];
        fm = kind == Kind::Ym2203 ? 3 : six ? 6 : 4;
        ssg = kind == Kind::Ym2612 ? 0 : 3;
        drums = kind == Kind::Ym2610 ? 6 : 0;
        delta = kind == Kind::Ym2610 || kind == Kind::Ym2608;
        ay.clock = kind == Kind::Ym2203 ? clock / 2 : clock / 4;
        pan.fill(3);
    }
    int count() const override { return fm + ssg + drums + delta; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg == 0x28) {
            const int c = value & 3;
            if (c == 3) return;
            const int v = place(c + (value & 4 ? 3 : 0));
            if (v < 0) return;
            const bool on = value & 0xf0;
            if (on && !key[size_t(v)]) strike(v);
            key[size_t(v)] = on;
            return;
        }
        if (reg < 0x10 && ssg) ay.r[reg] = value;
        if (reg == 0x2a) { dacMoved = value != r[0x2a]; dac = value; }
        const int adpcmB = kind == Kind::Ym2608 ? 0x100 : 0x10;
        if (delta && reg == adpcmB && value & 0x80) { strike(fm + ssg + drums); bLeft = length(adpcmB); }
        if (delta && reg == adpcmB && value & 1) bLeft = 0;
        if (drums && reg == 0x100) for (int d = 0; d < 6; ++d) if (value >> d & 1) {
            if (value & 0x80) left[size_t(d)] = 0;
            else { strike(fm + ssg + d); left[size_t(d)] = (double(r[size_t(0x120 + d)] | r[size_t(0x128 + d)] << 8) - (r[size_t(0x110 + d)] | r[size_t(0x118 + d)] << 8) + 1) * 512 / (clock / 432); }
        }
        if (reg < r.size()) r[reg] = value;
        if ((reg & 0xfc) == 0xa4 || (reg & 0xfc) == 0xac) held = value; // goes in together with the low half
        if ((reg & 0xfc) == 0xa0 && (reg & 3) < 3) high[size_t(reg >> 8)][reg & 3] = r[size_t(reg + 4)];
        if ((reg & 0xfc) == 0xb4 && (reg & 3) < 3) pan[size_t((reg >> 8) * 3 + (reg & 3))] = value >> 6;
    }
    void pass(double s) override {
        for (auto& l : left) l = std::max(0., l - s);
        bLeft = std::max(0., bLeft - s);
        quiet = dacMoved ? 0 : quiet + s;
        dacMoved = false;
    }
    Voice voice(int v) const override {
        constexpr int slot[4] = {0, 8, 4, 12};
        if (v >= fm + ssg + drums) {
            const int b = kind == Kind::Ym2608 ? 0x100 : 0x10;
            Voice o;
            o.shape = Voice::Sample; o.name = "ADPCM B"; o.number = 1; o.on = bLeft > 0;
            o.left = r[size_t(b + 1)] & 0x80; o.right = r[size_t(b + 1)] & 0x40;
            o.level = o.on ? loud((255 - r[size_t(b + 11)]) / 255. * 40) : 0;
            o.pitch = float(60 + 12 * std::log2(std::max(.01, (r[size_t(b + 9)] | r[size_t(b + 10)] << 8) / 65536. * clock / 144 / 8000)));
            return o;
        }
        if (v >= fm + ssg) {
            const int d = v - fm - ssg, how = r[size_t(0x108 + d)];
            Voice o;
            o.shape = Voice::Sample; o.name = "ADPCM"; o.number = uint8_t(d + 1); o.on = left[size_t(d)] > 0;
            o.left = how & 0x80; o.right = how & 0x40;
            o.level = o.on ? loud(((63 - (r[0x101] & 63)) + (31 - (how & 31))) * .75) : 0;
            o.pitch = float(45 + (r[size_t(0x110 + d)] ^ r[size_t(0x118 + d)] << 3) % 36); // all at one speed, so their place tells them apart
            return o;
        }
        if (v >= fm) return ay.voice(v - fm, "PSG");
        Voice o;
        o.name = "FM"; o.number = uint8_t(v + 1); o.shape = Voice::Fm; o.on = key[size_t(v)];
        const int c = channel(v), bank = c / 3 << 8, n = c % 3;
        const int how = r[size_t(bank + 0xb0 + n)], word = high[size_t(c / 3)][size_t(n)] << 8 | r[size_t(bank + 0xa0 + n)], number = word & 0x7ff, block = word >> 11 & 7;
        o.algorithm = how & 7; o.feedback = how >> 3 & 7;
        if (kind != Kind::Ym2203) { o.left = pan[size_t(c)] & 2; o.right = pan[size_t(c)] & 1; }
        double least = 16;
        const int code = block << 2 | (number >> 9 & 3);
        for (int i = 0; i < 4; ++i) {
            const auto at = [&](int base) { return r[size_t(bank + base + slot[i] + n)]; };
            auto& p = o.op[size_t(i)];
            p.multiple = at(0x30) & 15 ? float(at(0x30) & 15) : .5f;
            p.volume = at(0x40) & 127; p.attack = at(0x50) & 31; p.scale = uint8_t(code >> (3 - (at(0x50) >> 6)));
            p.decay = at(0x60) & 31; p.second = at(0x70) & 31; p.sustain = at(0x80) >> 4; p.release = uint8_t((at(0x80) & 15) * 2 + 1);
            if (isCarrier(o, i)) { least = std::min(least, double(p.multiple)); o.level = std::max(o.level, loud(p.volume * .75)); }
        }
        o.pitch = float(noteOf(least * number * std::exp2(block) * clock / (kind == Kind::Ym2203 ? 72 : 144) / (1 << 21)));
        if (kind == Kind::Ym2612 && v == 5 && r[0x2b] & 0x80) { // its place is taken by samples
            o.shape = Voice::Sample; o.name = "DAC"; o.number = 1; o.on = quiet < .02 && dac != 0x80; o.pitch = 60;
            o.level = o.on ? .8f : 0;
        }
        return o;
    }
private:
    Kind kind;
    double clock;
    bool six = false;
    int fm = 6, ssg = 0, drums = 0, delta = 0;
    std::array<uint8_t, 512> r{};
    std::array<std::array<uint8_t, 3>, 2> high{};
    std::array<uint8_t, 6> pan{};
    std::array<bool, 6> key{};
    std::array<double, 6> left{};       // seconds of its sample
    double bLeft = 0, quiet = 1;
    bool dacMoved = false;
    uint8_t dac = 0x80, held = 0;
    Ay ay;
    int channel(int v) const { static constexpr int four[4] = {1, 2, 4, 5}; return kind == Kind::Ym2610 && !six ? four[v] : v; }
    int place(int c) const { for (int v = 0; v < fm; ++v) if (channel(v) == c) return v; return -1; }
    double length(int b) const {
        const double bytes = (double(r[size_t(b + 4)] | r[size_t(b + 5)] << 8) - (r[size_t(b + 2)] | r[size_t(b + 3)] << 8) + 1) * 256;
        const double hz = (r[size_t(b + 9)] | r[size_t(b + 10)] << 8) / 65536. * clock / 144;
        return r[size_t(b)] & 0x10 ? 1e9 : hz > 0 ? std::max(0., bytes * 2 / hz) : 0;
    }
};

class AyAlone final : public Reader {
public:
    AyAlone(const Part& p) { ay.clock = p.how[1] & 0x10 && p.how[0] & 0x10 ? p.clock / 2 : p.clock; }
    int count() const override { return 3; }
    void write(uint16_t reg, uint8_t value) override { if (reg < 16) ay.r[reg] = value; }
    Voice voice(int v) const override { return ay.voice(v, "PSG"); }
private:
    Ay ay;
};

// The OPL family: voices of two operators, or drums
class Opl final : public Reader {
public:
    Opl(const Part& p) : kind(p.kind), clock(p.clock), voices(p.kind == Kind::Ymf262 ? 18 : 9) {}
    int count() const override { return voices + (kind == Kind::Y8950); }
    void write(uint16_t reg, uint8_t value) override {
        const int bank = reg >> 8 & 1, low = reg & 255;
        if (low >= 0xb0 && low < 0xb9) {
            const int v = bank * 9 + low - 0xb0;
            const bool on = value & 0x20;
            if (v < voices) { if (on && !(r[reg] & 0x20)) strike(v); }
        }
        if (reg == 0xbd && value & 0x20) for (int d = 0; d < 5; ++d) if (value >> d & 1 && !(r[0xbd] >> d & 1)) strike(d == 4 ? 6 : d == 3 || d == 0 ? 7 : 8);
        if (kind == Kind::Y8950 && reg == 7 && value & 0x80) { strike(9); left = .3; }
        if (reg < r.size()) r[reg] = value;
    }
    void pass(double s) override { left = std::max(0., left - s); }
    Voice voice(int v) const override {
        constexpr int first[9] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
        Voice o;
        if (v == voices) { o.shape = Voice::Sample; o.name = "ADPCM"; o.number = 1; o.on = left > 0; o.level = o.on ? .8f : 0; return o; }
        const int bank = v / 9 << 8, n = v % 9, how = r[size_t(bank + 0xc0 + n)], b = r[size_t(bank + 0xb0 + n)];
        const bool drum = r[0xbd] & 0x20 && v >= 6 && v < 9;
        o.name = drum ? "DRUM" : "FM"; o.number = uint8_t(drum ? v - 5 : v + 1); o.shape = Voice::Fm; o.operators = 2;
        o.on = drum ? r[0xbd] & (v == 6 ? 0x10 : v == 7 ? 0x09 : 0x06) : b & 0x20;
        o.algorithm = how & 1; o.feedback = how >> 1 & 7;
        if (kind == Kind::Ymf262 && r[0x105] & 1) { o.left = how & 0x10; o.right = how & 0x20; }
        const int number = (b & 3) << 8 | r[size_t(bank + 0xa0 + n)], block = b >> 2 & 7;
        double least = 16;
        for (int i = 0; i < 2; ++i) {
            const auto at = [&](int base) { return r[size_t(bank + base + first[n] + 3 * i)]; };
            auto& p = o.op[size_t(i)];
            const int m = at(0x20) & 15;
            p.multiple = m ? float(m == 11 ? 10 : m == 13 ? 12 : m == 14 ? 15 : m) : .5f;
            p.volume = at(0x40) & 63; p.attack = uint8_t(2 * (at(0x60) >> 4)); p.decay = uint8_t(2 * (at(0x60) & 15)); p.sustain = at(0x80) >> 4; p.release = uint8_t(2 * (at(0x80) & 15));
            p.second = at(0x20) & 0x20 ? 0 : p.release; // without this bit it goes on falling
            p.scale = uint8_t((block << 1 | number >> 9) >> (at(0x20) & 0x10 ? 0 : 2));
            if (isCarrier(o, i)) { least = std::min(least, double(p.multiple)); o.level = std::max(o.level, loud(p.volume * .75)); }
        }
        o.pitch = float(noteOf(least * number * std::exp2(block) * clock / (kind == Kind::Ymf262 ? 288 : 72) / (1 << 20)));
        return o;
    }
private:
    Kind kind;
    double clock;
    int voices;
    std::array<uint8_t, 512> r{};
    double left = 0;
};

class Opll final : public Reader {
public:
    explicit Opll(double c) : clock(c) {}
    int count() const override { return 9; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg >= 0x20 && reg < 0x29 && value & 0x10 && !(r[reg] & 0x10)) strike(reg - 0x20);
        if (reg == 0x0e && value & 0x20) for (int d = 0; d < 5; ++d) if (value >> d & 1 && !(r[0x0e] >> d & 1)) strike(d == 4 ? 6 : d == 3 || d == 0 ? 7 : 8);
        if (reg < r.size()) r[reg] = value;
    }
    Voice voice(int v) const override {
        Voice o;
        const int b = r[size_t(0x20 + v)];
        const bool drum = r[0x0e] & 0x20 && v >= 6;
        o.name = drum ? "DRUM" : "FM"; o.number = uint8_t(drum ? v - 5 : v + 1); o.shape = Voice::Fm; o.operators = 2;
        o.on = drum ? r[0x0e] & (v == 6 ? 0x10 : v == 7 ? 0x09 : 0x06) : b & 0x10;
        const int volume = r[size_t(0x30 + v)] & 15;
        o.level = loud(volume * 3);
        o.op[0].volume = 40; o.op[1].volume = uint8_t(volume * 4); // most of its sounds are fixed inside the chip
        o.op[0].attack = o.op[1].attack = 28; o.op[1].release = 12; o.op[1].second = 8;
        o.pitch = float(noteOf(((b & 1) << 8 | r[size_t(0x10 + v)]) * std::exp2(b >> 1 & 7) * clock / 72 / (1 << 19)));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 0x40> r{};
};

class Sn final : public Reader {
public:
    explicit Sn(double c) : clock(c) { volume.fill(15); }
    int count() const override { return 4; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg == 1) { stereo = value; return; }
        if (value & 0x80) latch = value >> 4 & 7;
        const int v = latch >> 1;
        if (latch & 1) volume[size_t(v)] = value & 15;
        else if (v == 3) { noise = value & 7; }
        else if (value & 0x80) period[size_t(v)] = (period[size_t(v)] & 0x3f0) | (value & 15);
        else period[size_t(v)] = (period[size_t(v)] & 15) | (value & 63) << 4;
    }
    Voice voice(int v) const override {
        Voice o;
        o.name = v == 3 ? "NOISE" : "PSG"; o.number = uint8_t(v == 3 ? 1 : v + 1); o.shape = v == 3 ? Voice::Noise : Voice::Pulse;
        o.left = stereo >> (4 + v) & 1; o.right = stereo >> v & 1;
        o.level = volume[size_t(v)] == 15 ? 0 : loud(volume[size_t(v)] * 2);
        o.on = o.level > 0;
        o.pitch = float(v < 3 ? noteOf(clock / 32 / std::max(1, period[size_t(v)])) : (noise & 3) == 3 ? noteOf(clock / 32 / std::max(1, period[2])) : 96 - 12 * (noise & 3));
        return o;
    }
private:
    double clock;
    int latch = 0, noise = 0;
    uint8_t stereo = 0xff;
    std::array<int, 3> period{};
    std::array<uint8_t, 4> volume{};
};

// The NES and the Game Boy let their notes fade and end by themselves.
struct Fading {
    double level = 0, every = 0, left = 1e9; // 0..15; seconds for a step, 0: none; seconds until it is cut
    int way = -1;
    bool loops = false;
    void pass(double s) {
        left -= s;
        if (left <= 0) level = 0;
        else if (every > 0) { level += way * s / every; if (level < 0) level = loops ? 15 : 0; level = std::min(level, 15.); }
    }
};

class Nes final : public Reader {
public:
    explicit Nes(double c) : clock(c) {}
    int count() const override { return 5; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg >= 0x20) return;
        static constexpr uint8_t lengths[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14, 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
        r[reg] = value;
        if (reg == 0x15) { for (int v = 0; v < 4; ++v) if (!(value >> v & 1)) fade[size_t(v)].level = 0; if (value & 16) { strike(4); sample = ((r[0x13] << 4) + 1) * 8 / rate(); } else sample = 0; }
        if (reg == 0x11) { moved = true; }
        const int v = reg >> 2;
        if (v > 3) return;
        auto& f = fade[size_t(v)];
        const int how = r[size_t(4 * v)];
        const bool steady = how & (v == 2 ? 0x80 : 0x20);
        const auto shape = [&] {
            if (v == 2) { f.every = 0; return; }
            f.every = how & 16 ? 0 : ((how & 15) + 1) / 240.;
            f.loops = steady;
            if (how & 16) f.level = how & 15;
        };
        if ((reg & 3) == 0 && f.level > 0) shape();
        if ((reg & 3) == 3 && r[0x15] >> v & 1) {
            strike(v);
            f.level = 15;
            shape();
            const double full = lengths[value >> 3] / 120.;
            f.left = steady ? 1e9 : full;
            if (v == 2 && !(how & 0x80)) f.left = std::min(f.left, (how & 127) / 240.);
            if (v == 2 && how & 0x80) f.left = (how & 127) ? 1e9 : 0;
        } else if (v == 2 && reg == 8) f.left = value & 0x80 ? (value & 127 ? 1e9 : 0) : std::min(f.left, (value & 127) / 240.);
    }
    void pass(double s) override { for (auto& f : fade) f.pass(s); sample = std::max(0., sample - s); quiet = moved ? 0 : quiet + s; moved = false; }
    Voice voice(int v) const override {
        static constexpr const char* names[] = {"PULSE", "PULSE", "TRIANGLE", "NOISE", "DPCM"};
        static constexpr float duties[] = {.125f, .25f, .5f, .75f};
        Voice o;
        o.name = names[v]; o.number = uint8_t(v == 1 ? 2 : 1);
        if (v == 4) { o.shape = Voice::Sample; o.on = sample > 0 || quiet < .02; o.level = o.on ? .7f : 0; o.pitch = float(60 + 12 * std::log2(rate() / 8000 )); return o; }
        o.shape = v == 2 ? Voice::Triangle : v == 3 ? Voice::Noise : Voice::Pulse;
        const auto& f = fade[size_t(v)];
        const int period = r[size_t(4 * v + 2)] | (r[size_t(4 * v + 3)] & 7) << 8;
        o.level = f.left <= 0 || f.level < .5 || (v < 2 && period < 8) ? 0 : v == 2 ? .75f : loud(20 * std::log10(15 / f.level));
        o.on = o.level > 0;
        o.duty = duties[r[size_t(4 * v)] >> 6];
        o.pitch = float(v == 3 ? 96 - 3 * (r[14] & 15) : noteOf(clock / (v == 2 ? 32 : 16) / (period + 1)));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 0x20> r{};
    std::array<Fading, 4> fade{};
    double sample = 0, quiet = 1;
    bool moved = false;
    double rate() const { static constexpr int periods[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54}; return clock / periods[r[0x10] & 15]; }
};

class Gb final : public Reader {
public:
    explicit Gb(double c) : clock(c) {}
    int count() const override { return 4; }
    void write(uint16_t reg, uint8_t value) override { // from FF10 on
        if (reg >= r.size()) return;
        r[reg] = value;
        if (reg >= 20) return;
        const int v = reg / 5, part = reg % 5;
        auto& f = fade[size_t(v)];
        if (v != 2 && part == 2 && !(value & 0xf8)) f.level = 0;
        if (v == 2 && reg == 10 && !(value & 0x80)) f.level = 0;
        if (v == 2 && reg == 12 && f.level > 0) f.level = loudness();
        if (part != 4 || !(value & 0x80)) return;
        strike(v);
        if (v == 2) { f.level = r[10] & 0x80 ? loudness() : 0; f.every = 0; }
        else { const int e = r[size_t(5 * v + 2)]; f.level = e & 0xf8 ? e >> 4 : 0; f.way = e & 8 ? 1 : -1; f.every = (e & 7) / 64.; }
        f.left = value & 0x40 ? (v == 2 ? 256 - r[11] : 64 - (r[size_t(5 * v + 1)] & 63)) / 256. : 1e9;
    }
    void pass(double s) override { for (auto& f : fade) f.pass(s); }
    Voice voice(int v) const override {
        static constexpr const char* names[] = {"PULSE", "PULSE", "WAVE", "NOISE"};
        static constexpr float duties[] = {.125f, .25f, .5f, .75f};
        Voice o;
        o.name = names[v]; o.number = uint8_t(v == 1 ? 2 : 1); o.shape = v == 2 ? Voice::Wave : v == 3 ? Voice::Noise : Voice::Pulse;
        const auto& f = fade[size_t(v)];
        o.level = f.left <= 0 || f.level < .5 ? 0 : loud(20 * std::log10(15 / f.level));
        o.on = o.level > 0;
        o.left = r[21] >> (4 + v) & 1; o.right = r[21] >> v & 1;
        o.duty = duties[r[size_t(5 * v + 1)] >> 6];
        if (v == 2) for (size_t i = 0; i < 32; ++i) o.wave[i] = uint8_t((r[32 + i / 2] >> (i & 1 ? 0 : 4) & 15) * 2);
        const int period = 2048 - (r[size_t(5 * v + 3)] | (r[size_t(5 * v + 4)] & 7) << 8), n = r[18];
        o.pitch = float(v == 3 ? std::clamp(110 - 6. * (n >> 4) - 2 * (n & 7), 20., 120.) : noteOf(clock / (v == 2 ? 64 : 32) / period));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 0x30> r{};
    std::array<Fading, 4> fade{};
    double loudness() const { static constexpr int parts[] = {0, 15, 7, 4}; return parts[r[12] >> 5 & 3]; }
};

class HuC final : public Reader {
public:
    explicit HuC(double c) : clock(c) {}
    int count() const override { return 6; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg == 0) { at = value & 7; return; }
        if (reg == 1) { all = value; return; }
        if (at > 5) return;
        auto& v = voices[size_t(at)];
        switch (reg) {
        case 2: v.period = (v.period & 0xf00) | value; break;
        case 3: v.period = (v.period & 0xff) | (value & 15) << 8; break;
        case 4: if (v.how & 0x40 && !(value & 0x40)) v.index = 0; v.how = value; break;
        case 5: v.pan = value; break;
        case 6: if (v.how & 0x40) v.moved = true; else if (!(v.how & 0x80)) { v.wave[v.index] = value & 31; v.index = (v.index + 1) & 31; } break;
        case 7: v.noise = value; break;
        default: break;
        }
    }
    void pass(double s) override { for (auto& v : voices) { v.quiet = v.moved ? 0 : v.quiet + s; v.moved = false; } }
    Voice voice(int i) const override {
        const auto& v = voices[size_t(i)];
        Voice o;
        o.name = "WAVE"; o.number = uint8_t(i + 1); o.shape = Voice::Wave; o.wave = v.wave;
        const int l = v.pan >> 4, r = v.pan & 15;
        o.left = l; o.right = r;
        const double down = (31 - (v.how & 31)) * 1.5 + (15 - std::max(l, r)) * 3 + (15 - std::max(all >> 4, all & 15)) * 3;
        o.on = v.how & 0x80 && down < 60;
        o.pitch = float(noteOf(clock / 32 / std::max(1, v.period ? v.period : 4096)));
        if (i >= 4 && v.noise & 0x80) { o.shape = Voice::Noise; o.pitch = float(60 + (v.noise & 31)); }
        if (v.how & 0x40) { o.shape = Voice::Sample; o.on = o.on && v.quiet < .02; o.pitch = 60; }
        o.level = o.on ? loud(down) : 0;
        return o;
    }
private:
    double clock;
    struct V { int period = 0, how = 0, pan = 0, noise = 0; size_t index = 0; std::array<uint8_t, 32> wave{}; bool moved = false; double quiet = 1; };
    std::array<V, 6> voices{};
    int at = 0, all = 0xff;
};

class Scc final : public Reader {
public:
    explicit Scc(double c) : clock(c) {}
    int count() const override { return 5; }
    void write(uint16_t reg, uint8_t value) override {
        const int port = reg >> 8, at = reg & 255;
        if (port == 0 || port == 4) { if (at < 160) waves[size_t(at)] = uint8_t(((value ^ 0x80) & 255) >> 3); }
        else if (port == 1 && at < 10) period[size_t(at)] = value;
        else if (port == 2 && at < 5) volume[size_t(at)] = value & 15;
        else if (port == 3) { for (int v = 0; v < 5; ++v) if (value >> v & 1 && !(keys >> v & 1)) strike(v); keys = value; }
    }
    Voice voice(int v) const override {
        Voice o;
        o.name = "SCC"; o.number = uint8_t(v + 1); o.shape = Voice::Wave;
        std::copy_n(waves.begin() + 32 * std::min(v, 4), 32, o.wave.begin());
        o.level = keys >> v & 1 && volume[size_t(v)] ? loud(20 * std::log10(15. / volume[size_t(v)])) : 0;
        o.on = o.level > 0;
        o.pitch = float(noteOf(clock / 32 / ((period[size_t(2 * v)] | (period[size_t(2 * v + 1)] & 15) << 8) + 1)));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 160> waves{};
    std::array<uint8_t, 10> period{};
    std::array<uint8_t, 5> volume{};
    int keys = 0;
};

// A chip that plays samples, shown as one voice: see hits.h
class Whole final : public Reader {
public:
    explicit Whole(Kind k) : kind(k) {}
    int count() const override { return 1; }
    void write(uint16_t, uint8_t) override {}
    Voice voice(int) const override { Voice o; o.shape = Voice::Sample; o.name = nameOf(kind); return o; }
private:
    Kind kind;
};
}

bool isCarrier(const Voice& v, int op) { return v.operators == 2 ? op == 1 || v.algorithm : carriers4[v.algorithm & 7] >> op & 1; }
uint8_t bentBy(const Voice& v, int op) { return v.operators == 2 ? op == 1 && !v.algorithm : bends4[v.algorithm & 7][op]; }

std::unique_ptr<Reader> Reader::of(const Recording&, const Part& p) {
    switch (p.kind) {
    case Kind::Ym2151: return std::make_unique<Opm>(p.clock);
    case Kind::Ym2612: case Kind::Ym2610: case Kind::Ym2203: case Kind::Ym2608: return std::make_unique<Opn>(p);
    case Kind::Ay8910: return std::make_unique<AyAlone>(p);
    case Kind::Ym3812: case Kind::Ym3526: case Kind::Y8950: case Kind::Ymf262: return std::make_unique<Opl>(p);
    case Kind::Ym2413: return std::make_unique<Opll>(p.clock);
    case Kind::Sn76489: return std::make_unique<Sn>(p.clock);
    case Kind::Nes: return std::make_unique<Nes>(p.clock);
    case Kind::GameBoy: return std::make_unique<Gb>(p.clock);
    case Kind::HuC6280: return std::make_unique<HuC>(p.clock);
    case Kind::K051649: return std::make_unique<Scc>(p.clock);
    default: return std::make_unique<Whole>(p.kind);
    }
}
int voicesOf(const Part& p) { return Reader::of({}, p)->count(); }
}
