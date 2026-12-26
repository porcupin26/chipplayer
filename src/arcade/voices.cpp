#include "arcade/voices.h"
#include "arcade/handmade.h"
#include <algorithm>
#include <cmath>

namespace ar {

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
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
        drums = kind == Kind::Ym2610 || (kind == Kind::Ym2608 && p.how[0]) ? 6 : 0;
        delta = kind == Kind::Ym2610 || kind == Kind::Ym2608;
        ay.clock = kind == Kind::Ym2203 ? clock / 2 : clock / 4;
        pan.fill(3);
    }
    int count() const override { return fm + ssg + drums + delta; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
        if (kind == Kind::Ym2608 && drums && reg == 0x10) for (int d = 0; d < 6; ++d) if (value >> d & 1) {
            static constexpr double lengths[6] = {.048, .069, .5, .041, .138, .028};
            if (value & 0x80) left[size_t(d)] = 0; else { strike(fm + ssg + d); left[size_t(d)] = lengths[d]; }
        }
        if (kind == Kind::Ym2610 && reg == 0x100) for (int d = 0; d < 6; ++d) if (value >> d & 1) {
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
            const int d = v - fm - ssg, how = r[size_t((kind == Kind::Ym2608 ? 0x18 : 0x108) + d)];
            Voice o;
            if (kind == Kind::Ym2608) {
                static constexpr const char* names[6] = {"Bass drum", "Snare", "Cymbal", "Hi-hat", "Tom", "Rim"};
                static constexpr float places[6] = {36, 40, 58, 54, 45, 49};
                o.shape = Voice::Sample; o.name = names[d]; o.number = 1; o.on = left[size_t(d)] > 0; o.pitch = places[d];
                o.left = how & 0x80; o.right = how & 0x40;
                o.level = o.on ? loud(((63 - (r[0x11] & 63)) + (31 - (how & 31))) * .75) : 0;
                return o;
            }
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

// The same alone, in an Atari ST, a ZX Spectrum and others. Some tunes move the volume, or start the envelope anew, so fast that this makes the tone.
class AyAlone final : public Reader {
public:
    explicit AyAlone(const Part& p) { ay.clock = p.kind == Kind::Ay8910 && p.how[1] & 0x10 && p.how[0] & 0x10 ? p.clock / 2 : p.clock; }
    int count() const override { return 3; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg >= 16) return;
        ay.r[reg] = uint8_t(wide);
        if (reg == 13) { restart = clock - restarted; restarted = clock; }
        if (reg >= 8 && reg < 11) { auto& v = voices[reg - 8u]; ++v.moves; v.top = std::max(v.top, int(wide & 15)); }
    }
    void pass(double s) override {
        clock += s;
        if ((age += s) < .02) return;
        for (size_t i = 0; i < 3; ++i) {
            auto& v = voices[i];
            const int now = ay.r[8 + i] & 15;
            v.fast = v.moves > 250 * age;
            v.before = age < .04 ? v.top : now;
            v.top = now;
            v.moves = 0;
        }
        age = 0;
    }
    Voice voice(int i) const override {
        const auto& v = voices[size_t(i)];
        Ay a = ay;
        auto& volume = a.r[size_t(8 + i)];
        if (!(volume & 16)) volume = uint8_t(v.fast ? std::max(v.top, v.before) : volume & 15);
        const bool still = (a.r[7] >> i & 9) == 9 || !(a.r[size_t(2 * i)] | (a.r[size_t(2 * i + 1)] & 15)); // no tone of its own
        if (!still) return a.voice(i, "PSG");
        a.r[7] &= uint8_t(~(1 << i));
        Voice o = a.voice(i, "PSG");
        if (volume & 16) { // the envelope is the wave
            const int shape = a.r[13] & 15, period = std::max(1, a.r[11] | a.r[12] << 8);
            const bool anew = restart > 0 && restart < .02 && clock - restarted < .04;
            o.on = anew || shape == 8 || shape == 10 || shape == 12 || shape == 14;
            o.pitch = float(noteOf(anew ? 1 / restart : a.clock / 256 / period / (shape == 10 || shape == 14 ? 2 : 1)));
        } else {
            o.shape = Voice::Sample;
            o.pitch = 60;
            o.on = o.on && v.fast;
        }
        if (!o.on) o.level = 0;
        return o;
    }
private:
    struct Fast { int moves = 0, top = 0, before = 0; bool fast = false; };
    Ay ay;
    std::array<Fast, 3> voices{};
    double clock = 0, age = 0, restart = 0, restarted = -1;
};

// The OPL family: voices of two operators, or drums
class Opl final : public Reader {
public:
    Opl(const Part& p) : kind(p.kind), clock(p.clock), voices(p.kind == Kind::Ymf262 ? 18 : 9) {}
    int count() const override { return voices + (kind == Kind::Y8950); }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
    explicit Opll(double c, int voices) : clock(c), all(voices) {}
    int count() const override { return all; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
    int all;
    std::array<uint8_t, 0x40> r{};
};

class Sn final : public Reader {
public:
    explicit Sn(double c) : clock(c) { volume.fill(15); }
    int count() const override { return 4; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
    explicit Nes(double c, int voices = 5) : clock(c), all(voices) { for (auto& f : fade) f.left = 0; }
    int count() const override { return all; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg >= 0x20) return;
        static constexpr uint8_t lengths[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14, 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
        if (reg == 0x11 && value != r[reg]) moved = true;
        r[reg] = value;
        if (reg == 0x15) { for (int v = 0; v < 4; ++v) if (!(value >> v & 1)) fade[size_t(v)].level = fade[size_t(v)].left = 0; if (value & 16) { strike(4); sample = ((r[0x13] << 4) + 1) * 8 / rate(); } else sample = 0; }
        const int v = reg >> 2;
        if (v > 3) return;
        if (v < 2 && (reg & 3) >= 2) { period[size_t(v)] = r[size_t(4 * v + 2)] | (r[size_t(4 * v + 3)] & 7) << 8; if ((reg & 3) == 3) swept[size_t(v)] = 0; }
        auto& f = fade[size_t(v)];
        const int how = r[size_t(4 * v)];
        const bool steady = how & (v == 2 ? 0x80 : 0x20);
        const auto shape = [&] {
            if (v == 2) { f.every = 0; return; }
            f.every = how & 16 ? 0 : ((how & 15) + 1) / 240.;
            f.loops = steady;
            if (how & 16) f.level = how & 15;
        };
        if ((reg & 3) == 0 && (f.level > 0 || (v != 2 && how & 16 && f.left > 0))) shape(); // a note may come up from silence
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
    void pass(double s) override {
        for (size_t v = 0; v < 2; ++v) { // a pulse can slide by itself, until it is too low to sound
            const int sweep = r[4 * v + 1];
            if (!(sweep & 0x80) || !(sweep & 7) || fade[v].level <= 0 || fade[v].left <= 0) continue;
            const double step = ((sweep >> 4 & 7) + 1) / 120.;
            for (swept[v] += s; swept[v] >= step && fade[v].level > 0; swept[v] -= step) {
                period[v] += sweep & 8 ? -(period[v] >> (sweep & 7)) : period[v] >> (sweep & 7);
                if (period[v] > 0x7ff || period[v] < 8) fade[v].level = fade[v].left = 0;
            }
        }
        for (auto& f : fade) f.pass(s);
        sample = std::max(0., sample - s);
        quiet = moved ? 0 : quiet + s;
        moved = false;
    }
    Voice voice(int v) const override {
        static constexpr const char* names[] = {"PULSE", "PULSE", "TRIANGLE", "NOISE", "DPCM"};
        static constexpr float duties[] = {.125f, .25f, .5f, .75f};
        Voice o;
        o.name = all == 2 ? "MMC5" : names[v]; o.number = uint8_t(v == 1 ? 2 : 1);
        if (v == 4) { o.shape = Voice::Sample; o.on = sample > 0 || quiet < .02; o.level = o.on ? .7f : 0; o.pitch = float(60 + 12 * std::log2(rate() / 8000 )); return o; }
        o.shape = v == 2 ? Voice::Triangle : v == 3 ? Voice::Noise : Voice::Pulse;
        const auto& f = fade[size_t(v)];
        const int period = v < 2 ? this->period[size_t(v)] : r[size_t(4 * v + 2)] | (r[size_t(4 * v + 3)] & 7) << 8;
        o.level = f.left <= 0 || f.level < .5 || (v < 2 && period < 8) ? 0 : v == 2 ? .75f : loud(20 * std::log10(15 / f.level));
        o.on = o.level > 0;
        o.duty = duties[r[size_t(4 * v)] >> 6];
        o.pitch = float(v == 3 ? 96 - 3 * (r[14] & 15) : noteOf(clock / (v == 2 ? 32 : 16) / (period + 1)));
        return o;
    }
private:
    double clock;
    int all;
    std::array<uint8_t, 0x20> r{};
    std::array<Fading, 4> fade{};
    std::array<int, 2> period{};
    std::array<double, 2> swept{};
    double sample = 0, quiet = 1;
    bool moved = false;
    double rate() const { static constexpr int periods[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54}; return clock / periods[r[0x10] & 15]; }
};

class Gb final : public Reader {
public:
    explicit Gb(double c) : clock(c) {}
    int count() const override { return 4; }
    void write(uint16_t reg, uint16_t wide) override {const auto value = uint8_t(wide);  // from FF10 on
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
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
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
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        const int port = reg >> 8, at = reg & 255;
        if (port == 0 || port == 4) { if (at < 160) waves[size_t(at)] = uint8_t(((value ^ 0x80) & 255) >> 3); if (!port && at >= 96 && at < 128) waves[size_t(at + 32)] = waves[size_t(at)]; } // the last two share one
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
        o.pitch = float(noteOf(clock / 16 / ((period[size_t(2 * v)] | (period[size_t(2 * v + 1)] & 15) << 8) + 1)));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 160> waves{};
    std::array<uint8_t, 10> period{};
    std::array<uint8_t, 5> volume{};
    int keys = 0;
};

// A voice that plays samples. When it has no loop it ends after its length.
struct Player {
    double left = 0;                    // seconds
    void begin(double samples, double hz, bool loops) { left = loops ? 1e9 : hz > 0 ? std::max(.01, samples / hz) : 0; }
};
float speed(double hz) { return float(60 + 12 * std::log2(std::clamp(hz, 100., 1e6) / 8000)); } // C4 at 8 kHz

class QSoundVoices final : public Reader {
public:
    explicit QSoundVoices(double c) : rate(c / 2 / 1248) { place.fill(0x120); }
    int count() const override { return 17; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg < 0x80) {
            const size_t v = reg >> 3;
            auto& o = r[v];
            const uint16_t before = o[reg & 7];
            o[reg & 7] = wide;
            if ((reg & 7) == 1 || ((reg & 7) == 2 && !before) || ((reg & 7) == 6 && !before && wide)) fresh |= 1u << v;
        } else if (reg < 0x93) place[reg - 0x80u] = wide;
        else if (reg >= 0xd6 && reg < 0xd9 && wide) { strike(16); adpcm = .3; }
    }
    void pass(double s) override {
        for (size_t v = 0; v < 16; ++v) {
            if (fresh >> v & 1 && r[v][2] && r[v][6]) { fresh &= ~(1u << v); strike(int(v)); const double n = double(r[v][5]) - r[v][1]; p[v].begin(n > 0 ? n : 65536 + n, hz(v), r[v][4] > 0); }
            p[v].left -= s;
        }
        adpcm -= s;
    }
    Voice voice(int i) const override {
        Voice o;
        o.shape = Voice::Sample; o.name = i == 16 ? "ADPCM" : "PCM"; o.number = uint8_t(i == 16 ? 1 : i + 1);
        if (i == 16) { o.on = adpcm > 0; o.level = o.on ? .7f : 0; return o; }
        const auto v = size_t(i);
        o.on = p[v].left > 0 && r[v][6] && r[v][2];
        o.level = o.on ? loud(20 * std::log10(16384. / std::max<int>(1, r[v][6]))) : 0;
        o.pitch = speed(hz(v));
        const int at = std::clamp(int(place[v]) - 0x110, 0, 32);
        o.left = at < 30; o.right = at > 2;
        return o;
    }
private:
    double rate;
    std::array<std::array<uint16_t, 8>, 16> r{};
    std::array<uint16_t, 19> place{};
    std::array<Player, 16> p{};
    uint32_t fresh = 0;
    double adpcm = 0;
    double hz(size_t v) const { return r[v][2] / 4096. * rate; }
};

class C352Voices final : public Reader {
public:
    explicit C352Voices(double c) : rate(c / 288) {}
    int count() const override { return 32; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg < 0x100) { r[reg] = wide; return; }
        if (reg != 0x202) return;
        for (size_t v = 0; v < 32; ++v) {
            auto& flags = r[v * 8 + 3];
            if (flags & 0x4000) {
                strike(int(v));
                on[v] = true;
                p[v].begin(double(uint16_t(r[v * 8 + 6] - r[v * 8 + 5])), hz(v), flags & 2);
                flags = uint16_t(flags & ~0x4000);
            } else if (flags & 0x2000) { on[v] = false; flags = uint16_t(flags & ~0x2000); }
        }
    }
    void pass(double s) override { for (auto& o : p) o.left -= s; }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        const int l = std::max(r[v * 8] >> 8, r[v * 8 + 1] >> 8), n = std::max(r[v * 8] & 255, r[v * 8 + 1] & 255);
        Voice o;
        o.shape = r[v * 8 + 3] & 0x10 ? Voice::Noise : Voice::Sample; o.name = "PCM"; o.number = uint8_t(i + 1);
        o.on = on[v] && p[v].left > 0 && (l || n);
        o.level = o.on ? loud(20 * std::log10(255. / std::max(l, n))) : 0;
        o.left = l; o.right = n;
        o.pitch = speed(hz(v));
        return o;
    }
private:
    double rate;
    std::array<uint16_t, 0x100> r{};
    std::array<bool, 32> on{};
    std::array<Player, 32> p{};
    double hz(size_t v) const { return r[v * 8 + 2] / 65536. * rate; }
};

class RicohVoices final : public Reader {
public:
    explicit RicohVoices(double c) : clock(c) {}
    int count() const override { return 8; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg == 7) { if (value & 0x40) at = value & 7; sounding = value & 0x80; }
        else if (reg == 8) { for (int v = 0; v < 8; ++v) if (!(value >> v & 1) && off >> v & 1) strike(v); off = value; }
        else if (reg < 7) r[at][reg] = value;
    }
    Voice voice(int i) const override {
        const auto& v = r[size_t(i)];
        Voice o;
        o.shape = Voice::Sample; o.name = "PCM"; o.number = uint8_t(i + 1);
        o.left = v[1] & 15; o.right = v[1] >> 4;
        const double loudest = v[0] * std::max(v[1] & 15, v[1] >> 4) / (255. * 15);
        o.on = sounding && !(off >> i & 1) && loudest > 0;
        o.level = o.on ? loud(-20 * std::log10(loudest)) : 0;
        o.pitch = speed((v[2] | v[3] << 8) / 2048. * clock / 384);
        return o;
    }
private:
    double clock;
    std::array<std::array<uint8_t, 7>, 8> r{};
    size_t at = 0;
    int off = 255;
    bool sounding = false;
};

class YmzVoices final : public Reader {
public:
    explicit YmzVoices(double c) : rate(c / 384) {}
    int count() const override { return 8; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg > 0xff) return;
        const auto value = uint8_t(wide);
        const size_t v = reg >> 2 & 7;
        if (reg < 0x80 && (reg & 0xe3) == 1) {
            if (value & 0x80 && !(r[reg] & 0x80)) { r[reg] = value; strike(int(v)); p[v].begin(double(address(v, 0x23) - address(v, 0x20)) * ((value >> 5 & 3) == 1 ? 2 : (value >> 5 & 3) == 2 ? 1 : .5), hz(v), value & 0x10); }
            if (!(value & 0x80)) p[v].left = 0;
        }
        r[reg] = value;
    }
    void pass(double s) override { for (auto& o : p) o.left -= s; }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        Voice o;
        o.shape = Voice::Sample; o.name = "PCM"; o.number = uint8_t(i + 1);
        const int volume = r[v * 4 + 2], pan = r[v * 4 + 3] & 15;
        o.on = p[v].left > 0 && volume;
        o.level = o.on ? loud(20 * std::log10(255. / volume)) : 0;
        o.left = pan < 14; o.right = pan > 1;
        o.pitch = speed(hz(v));
        return o;
    }
private:
    double rate;
    std::array<uint8_t, 256> r{};
    std::array<Player, 8> p{};
    int address(size_t v, size_t from) const { return r[from + v * 4] << 16 | r[from + 0x20 + v * 4] << 8 | r[from + 0x40 + v * 4]; }
    double hz(size_t v) const { const int n = r[v * 4] | (r[v * 4 + 1] & 1) << 8; return (r[v * 4 + 1] >> 5 & 3) == 1 ? rate * ((n & 255) + 1) / 256 : rate * (n + 1) / 256; }
};

class X1Voices final : public Reader {
public:
    explicit X1Voices(double c) : clock(c), r(0x2000) {}
    int count() const override { return 16; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg >= 0x2000) return;
        const auto value = uint8_t(wide);
        const size_t v = reg >> 3;
        if (v < 16 && !(reg & 7) && value & 1 && !(r[reg] & 1)) {
            strike(int(v));
            r[reg] = value;
            p[v].begin((256. - r[v * 8 + 5] - r[v * 8 + 4]) * 4096, hz(v), value & 2);
        }
        r[reg] = value;
    }
    void pass(double s) override { for (auto& o : p) o.left -= s; }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        const bool wave = r[v * 8] & 2;
        Voice o;
        o.shape = wave ? Voice::Wave : Voice::Sample; o.name = wave ? "WAVE" : "PCM"; o.number = uint8_t(i + 1);
        const int volume = r[v * 8 + 1];
        o.left = wave || volume >> 4; o.right = wave || volume & 15;
        o.on = r[v * 8] & 1 && p[v].left > 0;
        o.level = !o.on ? 0 : wave ? .7f : loud(20 * std::log10(15. / std::max(1, std::max(volume >> 4, volume & 15))));
        if (wave) {
            for (size_t k = 0; k < 32; ++k) o.wave[k] = uint8_t(uint8_t(r[0x1000 + size_t(volume & 31) * 128 + k * 4] ^ 0x80) >> 3);
            o.pitch = float(noteOf((r[v * 8 + 2] | r[v * 8 + 3] << 8) * clock / 512 / 65536 / 2));
        } else o.pitch = speed(hz(v));
        return o;
    }
private:
    double clock;
    std::vector<uint8_t> r;
    std::array<Player, 16> p{};
    double hz(size_t v) const { return r[v * 8 + 2] * clock / 512 / 128; }
};

class VsuVoices final : public Reader { // the Virtual Boy's
public:
    explicit VsuVoices(double c) : clock(c) {}
    int count() const override { return 6; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg < 0xa0) { waves[reg] = value & 63; return; }
        if (reg < 0x100 || reg >= 0x160) return;
        const int v = (reg - 0x100) >> 4;
        r[size_t(reg - 0x100)] = value;
        auto& f = fade[size_t(v)];
        const auto* o = &r[size_t(v * 16)];
        if ((reg & 15) == 0) {
            if (value & 0x80) strike(v);
            f.level = value & 0x80 ? o[4] >> 4 : 0;
            f.left = value & 0x20 ? ((value & 31) + 1) / 260. : 1e9;
        }
        if ((reg & 15) == 4 && o[0] & 0x80) f.level = value >> 4;
        f.every = o[5] & 1 ? ((o[4] & 7) + 1) * .01536 : 0;
        f.way = o[4] & 8 ? 1 : -1;
        f.loops = o[5] & 2;
    }
    void pass(double s) override { for (auto& f : fade) f.pass(s); }
    Voice voice(int i) const override {
        const auto* v = &r[size_t(i * 16)];
        const auto& f = fade[size_t(i)];
        Voice o;
        o.shape = i == 5 ? Voice::Noise : Voice::Wave; o.name = i == 5 ? "NOISE" : "WAVE"; o.number = uint8_t(i == 5 ? 1 : i + 1);
        o.left = v[1] >> 4; o.right = v[1] & 15;
        const double level = f.left > 0 && v[0] & 0x80 ? f.level * std::max(v[1] >> 4, v[1] & 15) / 225. : 0;
        o.on = level > .003;
        o.level = o.on ? loud(-20 * std::log10(level)) : 0;
        for (size_t k = 0; k < 32; ++k) o.wave[k] = waves[size_t(std::min(v[6] & 15, 4)) * 32 + k] >> 1;
        const int period = 2048 - (v[2] | (v[3] & 7) << 8);
        o.pitch = float(i == 5 ? noteOf(clock / 10 / period) - 24 : noteOf(clock / 32 / period));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 0xa0> waves{};
    std::array<uint8_t, 0x60> r{};
    std::array<Fading, 6> fade{};
};

class Saa final : public Reader {
public:
    explicit Saa(double c) : clock(c) {}
    int count() const override { return 6; }
    void write(uint16_t reg, uint16_t wide) override { if (reg < 32) r[reg] = uint8_t(wide); }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        const int l = r[v] & 15, n = r[v] >> 4, octave = r[0x10 + v / 2] >> (v & 1 ? 4 : 0) & 7;
        const bool tone = r[0x14] >> v & 1, noise = r[0x15] >> v & 1;
        Voice o;
        o.shape = noise && !tone ? Voice::Noise : Voice::Pulse; o.name = "PSG"; o.number = uint8_t(i + 1);
        o.left = l; o.right = n;
        o.on = (tone || noise) && (l || n) && r[0x1c] & 1;
        o.level = o.on ? loud(20 * std::log10(15. / std::max(l, n))) : 0;
        o.pitch = float(noteOf(clock / 512 * std::exp2(octave) / (511 - r[8 + v])));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 32> r{};
};

class MultiPcmVoices final : public Reader {
public:
    explicit MultiPcmVoices(double c) : rate(c / 224) {}
    int count() const override { return 28; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg == 1) slot = (value & 7) == 7 ? -1 : (value >> 3 & 3) * 7 + (value & 7);
        else if (reg == 2) at = value & 7;
        else if (reg == 0 && slot >= 0) {
            auto& v = r[size_t(slot)];
            if (at == 4 && value & 0x80) { strike(slot); }
            v[at] = value;
        }
    }
    Voice voice(int i) const override {
        const auto& v = r[size_t(i)];
        Voice o;
        o.shape = Voice::Sample; o.name = "PCM"; o.number = uint8_t(i + 1);
        o.on = v[4] & 0x80;
        o.level = o.on ? loud((v[5] >> 1) * .375) : 0;
        const int pan = v[0] >> 4, octave = (v[3] >> 4 ^ 8) - 8;
        o.left = pan != 7; o.right = pan != 9;
        o.pitch = speed(rate * std::exp2(octave) * (1024 + (v[2] >> 2 | (v[3] & 15) << 6)) / 1024);
        return o;
    }
private:
    double rate;
    std::array<std::array<uint8_t, 8>, 28> r{};
    int slot = 0;
    size_t at = 0;
};

class EnsoniqVoices final : public Reader { // of the Apple IIgs
public:
    explicit EnsoniqVoices(double c) : clock(c) { r.fill(0); for (size_t v = 0; v < 32; ++v) r[0xa0 + v] = 1; }
    int count() const override { return 32; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg > 0xff) return;
        const auto value = uint8_t(wide);
        if (reg >= 0xa0 && reg < 0xc0 && !(value & 1) && r[reg] & 1) strike(reg - 0xa0);
        r[reg] = value;
    }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        Voice o;
        o.shape = Voice::Sample; o.name = "DOC"; o.number = uint8_t(i + 1);
        o.on = !(r[0xa0 + v] & 1) && r[0x40 + v];
        o.level = o.on ? loud(20 * std::log10(255. / r[0x40 + v])) : 0;
        const int many = (r[0xe1] >> 1 & 31) + 1, resolution = r[0xc0 + v] & 7, size = 256 << (r[0xc0 + v] >> 3 & 7);
        const double hz = clock / 8 / (many + 2) * (r[v] | r[0x20 + v] << 8) / std::exp2(9 + resolution) * (size / 256.); // bytes in a second
        o.pitch = float(noteOf(hz / 256));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 256> r{};
};

class OpxVoices final : public Reader { // twelve groups of four; only the first of each is shown
public:
    explicit OpxVoices(double c) : rate(c / 384) {}
    int count() const override { return 12; }
    void write(uint16_t reg, uint16_t wide) override {
        static constexpr int groups[16] = {0, 1, 2, -1, 3, 4, 5, -1, 6, 7, 8, -1, 9, 10, 11, -1};
        const auto value = uint8_t(wide);
        const int bank = reg >> 8, group = groups[reg & 15], what = reg >> 4 & 15;
        if (bank > 3 || group < 0) return;
        const size_t s = size_t(bank * 12 + group);
        if (what == 0 && value & 1) { on[s] = true; strike(group); } else if (what == 0) on[s] = false;
        r[s][size_t(what)] = value;
    }
    Voice voice(int i) const override {
        Voice o;
        o.shape = Voice::Sample; o.name = "OPX"; o.number = uint8_t(i + 1);
        size_t s = size_t(i);
        for (size_t bank = 0; bank < 4; ++bank) if (on[bank * 12 + size_t(i)]) { s = bank * 12 + size_t(i); o.on = true; break; }
        o.level = o.on ? loud((r[s][4] & 127) * .75) : 0;
        const int block = (r[s][10] >> 4 ^ 8) - 8, number = (r[s][10] & 15) << 8 | r[s][9];
        o.pitch = float(std::clamp(noteOf(rate * number * std::exp2(block) / 2048 / 64), 0., 127.));
        return o;
    }
private:
    double rate;
    std::array<std::array<uint8_t, 16>, 48> r{};
    std::array<bool, 48> on{};
};

class PokeyVoices final : public Reader { // of the Atari computers and arcade boards
public:
    explicit PokeyVoices(double c) : clock(c) {}
    int count() const override { return 4; }
    void write(uint16_t reg, uint16_t wide) override { if (reg < 16) r[reg] = uint8_t(wide); }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        const int how = r[2 * v + 1], all = r[8];
        const bool pair = v < 2 ? all & 0x10 : all & 8, low = pair && !(v & 1);
        Voice o;
        o.shape = how & 0x20 ? Voice::Pulse : Voice::Noise; o.name = "PSG"; o.number = uint8_t(i + 1);
        o.on = how & 15 && !low;
        o.level = o.on ? loud(20 * std::log10(15. / (how & 15))) : 0;
        const bool fast = v == 0 ? all & 0x40 : v == 2 ? all & 0x20 : pair && all & (v == 1 ? 0x40 : 0x20);
        const double base = fast ? clock : clock / (all & 1 ? 114 : 28);
        const int period = pair ? (r[2 * v] << 8 | r[2 * (v & ~size_t(1))]) + (fast ? 7 : 1) : r[2 * v] + (fast ? 4 : 1);
        o.pitch = float(noteOf(base / 2 / period));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 16> r{};
};

// The Super Nintendo's. Beside its registers, whoever runs the machine tells what cannot be seen there: see snes.cpp.
class SnesVoices final : public Reader {
public:
    int count() const override { return 8; }
    void write(uint16_t reg, uint16_t v) override {
        if (reg < 128) r[reg] = uint8_t(v);
        else if (reg < 0x88) root[reg & 7] = v;
        else if (reg >= 0x90 && reg < 0x98) level[reg & 7] = uint8_t(v);
        else if (reg == 0xa0) for (int i = 0; i < 8; ++i) if (v >> i & 1) strike(i);
    }
    void load(const Memory& m) override { if (m.bank < 8 && m.data.size() == 32) std::copy(m.data.begin(), m.data.end(), wave[m.bank].begin()); }
    Voice voice(int i) const override {
        const auto v = size_t(i), at = v * 16;
        const int left = std::abs(int(int8_t(r[at]))), right = std::abs(int(int8_t(r[at + 1]))), pitch = (r[at + 2] | r[at + 3] << 8) & 0x3fff;
        Voice o;
        o.name = "DSP"; o.number = uint8_t(i + 1);
        o.shape = r[0x3d] >> i & 1 ? Voice::Noise : root[v] ? Voice::Wave : Voice::Sample;
        o.left = left * 3 >= right; o.right = right * 3 >= left;
        const double heard = level[v] / 127. * std::max(left, right) / 127.;
        o.level = heard > 0 ? loud(-20 * std::log10(heard)) : 0;
        o.on = o.level > .12f && pitch;
        if (!o.on) o.level = 0;
        o.wave = wave[v];
        const double speed = std::max(1, pitch) / 4096.;
        o.pitch = float(o.shape == Voice::Noise ? 60 + (r[0x6c] & 31) : root[v] ? root[v] / 100. - 100 + 12 * std::log2(speed) : 60 + 12 * std::log2(speed));
        return o;
    }
private:
    std::array<uint8_t, 128> r{};
    std::array<uint16_t, 8> root{};     // hundredths of a note, with 100 notes added; 0 when it has no pitch
    std::array<uint8_t, 8> level{};
    std::array<std::array<uint8_t, 32>, 8> wave{};
};

// A chip that plays samples, shown as one voice: see hits.h
class Whole final : public Reader {
public:
    explicit Whole(const Part& p) : kind(p.kind), number(p.how[0]) {}
    int count() const override { return 1; }
    void write(uint16_t, uint16_t) override {}
    Voice voice(int) const override { Voice o; o.shape = Voice::Sample; o.name = kind == Kind::Msm6258 ? "PCM" : nameOf(kind); o.number = number; return o; }
private:
    Kind kind;
    uint8_t number;
};
}

bool isCarrier(const Voice& v, int op) { return v.operators == 2 ? op == 1 || v.algorithm : carriers4[v.algorithm & 7] >> op & 1; }
uint8_t bentBy(const Voice& v, int op) { return v.operators == 2 ? op == 1 && !v.algorithm : bends4[v.algorithm & 7][op]; }

std::unique_ptr<Reader> Reader::of(const Recording&, const Part& p) {
    switch (p.kind) {
    case Kind::Ym2151: return std::make_unique<Opm>(p.clock);
    case Kind::Ym2612: case Kind::Ym2610: case Kind::Ym2203: case Kind::Ym2608: return std::make_unique<Opn>(p);
    case Kind::AtariSt: case Kind::Ay8910: return std::make_unique<AyAlone>(p);
    case Kind::Ym3812: case Kind::Ym3526: case Kind::Y8950: case Kind::Ymf262: return std::make_unique<Opl>(p);
    case Kind::Ym2413: return std::make_unique<Opll>(p.clock, p.how[0] ? 6 : 9); // Konami's has no drums
    case Kind::Sn76489: return std::make_unique<Sn>(p.clock);
    case Kind::Nes: return std::make_unique<Nes>(p.clock);
    case Kind::GameBoy: return std::make_unique<Gb>(p.clock);
    case Kind::HuC6280: return std::make_unique<HuC>(p.clock);
    case Kind::K051649: return std::make_unique<Scc>(p.clock);
    case Kind::QSound: return std::make_unique<QSoundVoices>(p.clock);
    case Kind::C352: return std::make_unique<C352Voices>(p.clock);
    case Kind::Rf5c68: case Kind::Rf5c164: return std::make_unique<RicohVoices>(p.clock);
    case Kind::Ymz280b: return std::make_unique<YmzVoices>(p.clock);
    case Kind::X1010: return std::make_unique<X1Voices>(p.clock);
    case Kind::Vsu: return std::make_unique<VsuVoices>(p.clock);
    case Kind::Saa1099: return std::make_unique<Saa>(p.clock);
    case Kind::MultiPcm: return std::make_unique<MultiPcmVoices>(p.clock);
    case Kind::Es5503: return std::make_unique<EnsoniqVoices>(p.clock);
    case Kind::Ymf271: return std::make_unique<OpxVoices>(p.clock);
    case Kind::SnesDsp: return std::make_unique<SnesVoices>();
    case Kind::Pokey: return std::make_unique<PokeyVoices>(p.clock);
    case Kind::Mmc5: return std::make_unique<Nes>(p.clock, 2);
    case Kind::Vrc6: case Kind::Namco163: case Kind::DiskSystem: case Kind::WonderSwan: return handmadeReader(p);
    default: return std::make_unique<Whole>(p);
    }
}
int voicesOf(const Part& p) { return Reader::of({}, p)->count(); }
}
