#include "arcade/handmade.h"
#include <algorithm>
#include <cmath>

namespace ar {
namespace {
float loud(double part) { return part > 0 ? float(std::clamp(1 + 20 * std::log10(part) / 60, 0., 1.)) : 0; }

// --- Konami's VRC6: two pulses and a sawtooth --------------------------------------------------------------

class Vrc6 final : public Chip {
public:
    explicit Vrc6(const Part& p) { rate = p.clock / together; }
    void reset() override { r.fill(0); count = {}; step = {}; sum = 0; half = false; }
    void write(uint16_t reg, uint16_t v) override {
        if (reg >= 12) return;
        r[reg] = uint8_t(v);
        if ((reg & 3) == 2 && !(v & 0x80)) { step[reg >> 2] = 0; if (reg == 10) sum = 0; }
    }
    void sample(int32_t& left, int32_t& right) override {
        int all = 0;
        for (size_t v = 0; v < 3; ++v) {
            const int period = (r[4 * v + 1] | (r[4 * v + 2] & 15) << 8) + 1;
            const bool on = r[4 * v + 2] & 0x80;
            int heard = 0;
            for (int left = together; left > 0;) {
                const int n = std::min(left, period - std::min(count[v], period - 1));
                heard += n * level(v);
                left -= n;
                if ((count[v] += n) < period) continue;
                count[v] = 0;
                if (!on) continue;
                if (v < 2) step[v] = (step[v] + 1) & 15;
                else if (half = !half; !half) { if (++step[2] > 6) { step[2] = 0; sum = 0; } else sum = (sum + (r[8] & 63)) & 255; }
            }
            if (on && !(silent >> v & 1)) all += heard;
        }
        left = right = all * 300 / together;
    }
    void mute(uint32_t voices) override { silent = voices; }
private:
    static constexpr int together = 32;
    std::array<uint8_t, 12> r{};
    std::array<int, 3> count{}, step{};
    int sum = 0;
    bool half = false;
    uint32_t silent = 0;
    int level(size_t v) const { return v == 2 ? sum >> 3 : r[4 * v] & 0x80 || step[v] <= (r[4 * v] >> 4 & 7) ? r[4 * v] & 15 : 0; }
};

class Vrc6Voices final : public Reader {
public:
    explicit Vrc6Voices(double c) : clock(c) {}
    int count() const override { return 3; }
    void write(uint16_t reg, uint16_t v) override { if (reg < 12) { if ((reg & 3) == 2 && v & 0x80 && !(r[reg] & 0x80)) strike(reg >> 2); r[reg] = uint8_t(v); } }
    Voice voice(int i) const override {
        const auto v = size_t(4 * i);
        Voice o;
        o.name = i < 2 ? "VRC6" : "SAW"; o.number = uint8_t(i < 2 ? i + 1 : 1);
        const int volume = i < 2 ? r[v] & 15 : (r[v] & 63) / 3;
        o.on = r[v + 2] & 0x80 && volume;
        o.level = o.on ? loud(std::min(15, volume) / 15.) : 0;
        o.pitch = float(noteOf(clock / (i < 2 ? 16 : 14) / ((r[v + 1] | (r[v + 2] & 15) << 8) + 1)));
        o.duty = float((r[v] >> 4 & 7) + 1) / 16;
        o.shape = i < 2 ? Voice::Pulse : Voice::Wave;
        for (size_t k = 0; k < 32; ++k) o.wave[k] = uint8_t(k);
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 12> r{};
};

// --- Namco's 163: up to eight waves, played in turns -----------------------------------------------------------

class Namco final : public Chip {
public:
    explicit Namco(const Part& p) { rate = p.clock / 15; }
    void reset() override { ram.fill(0); out.fill(0); turn = 0; }
    void write(uint16_t reg, uint16_t v) override { if (reg < 128) ram[reg] = uint8_t(v); }
    void sample(int32_t& left, int32_t& right) override {
        const int voices = (ram[0x7f] >> 4 & 7) + 1;
        if (++turn >= voices) turn = 0;
        const auto at = size_t(0x78 - 8 * turn);
        const uint32_t speed = uint32_t(ram[at] | ram[at + 2] << 8 | (ram[at + 4] & 3) << 16), length = uint32_t(256 - (ram[at + 4] & 0xfc)) << 16;
        uint32_t phase = uint32_t(ram[at + 1] | ram[at + 3] << 8 | ram[at + 5] << 16);
        phase = (phase + speed) % length;
        ram[at + 1] = uint8_t(phase); ram[at + 3] = uint8_t(phase >> 8); ram[at + 5] = uint8_t(phase >> 16);
        const int place = (int(phase >> 16) + ram[at + 6]) & 255, wave = ram[size_t(place >> 1)] >> (place & 1 ? 4 : 0) & 15;
        out[size_t(turn)] = silent >> turn & 1 ? 0 : (wave - 8) * (ram[at + 7] & 15);
        int all = 0;
        for (int v = 0; v < voices; ++v) all += out[size_t(v)];
        left = right = all * 110 / voices;
    }
    void mute(uint32_t voices) override { silent = voices; }
private:
    std::array<uint8_t, 128> ram{};
    std::array<int, 8> out{};
    int turn = 0;
    uint32_t silent = 0;
};

class NamcoVoices final : public Reader {
public:
    explicit NamcoVoices(double c) : clock(c) {}
    int count() const override { return 8; }
    void write(uint16_t reg, uint16_t v) override { if (reg < 128) ram[reg] = uint8_t(v); }
    Voice voice(int i) const override {
        const auto at = size_t(0x78 - 8 * i);
        const int voices = (ram[0x7f] >> 4 & 7) + 1, volume = ram[at + 7] & 15, length = 256 - (ram[at + 4] & 0xfc);
        const double speed = ram[at] | ram[at + 2] << 8 | (ram[at + 4] & 3) << 16;
        Voice o;
        o.name = "WAVE"; o.number = uint8_t(i + 1); o.shape = Voice::Wave;
        o.on = i < voices && volume && speed > 0;
        o.level = o.on ? loud(volume / 15.) : 0;
        o.pitch = float(noteOf(clock * speed / 15 / voices / 65536 / length));
        for (size_t k = 0; k < 32; ++k) { const int place = (int(k) * length / 32 + ram[at + 6]) & 255; o.wave[k] = uint8_t((ram[size_t(place >> 1)] >> (place & 1 ? 4 : 0) & 15) * 2); }
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 128> ram{};
};

// --- the Famicom's disk system: one wave, whose pitch another one bends ------------------------------------------
// Registers by the last two digits of their address, 40 to 8A.

struct Slope { // of a volume
    int how = 0x80, gain = 0;
    double left = 0;                    // cycles to the next step
    void write(int v, double speed) { how = v; if (v & 0x80) gain = v & 63; left = length(speed); }
    double length(double speed) const { return 8. * ((how & 63) + 1) * speed; }
    void pass(double cycles, double speed) {
        if (how & 0x80 || speed <= 0) return;
        for (left -= cycles; left <= 0; left += length(speed)) { if (how & 0x40) { if (gain < 32) ++gain; } else if (gain > 0) --gain; }
    }
};

class Disk final : public Chip {
public:
    explicit Disk(const Part& p) { rate = p.clock / 16; by = float(1 - std::exp(-2 * 3.14159265 * 2000 / rate)); }
    void reset() override { wave.fill(0); bends.fill(0); r.fill(0); r[0x3] = r[0x7] = 0x80; r[0xa] = 0xe8; volume = {}; depth = {}; counter = 0; phase = turn = 0; at = place = 0; soft = 0; held = 0; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto v = uint8_t(wide);
        if (reg >= 0x40 && reg < 0x80) { if (r[9] & 0x80) wave[reg - 0x40u] = v & 63; return; }
        if (reg < 0x80 || reg > 0x8a) return;
        r[reg & 15] = v;
        switch (reg) {
        case 0x80: volume.write(v, r[0xa]); break;
        case 0x84: depth.write(v, r[0xa]); break;
        case 0x83: if (v & 0x80) { phase = 0; at = 0; } break;
        case 0x85: counter = ((v & 127) ^ 64) - 64; break;
        case 0x87: if (v & 0x80) turn = 0; break;
        case 0x88: if (r[7] & 0x80) for (int k = 0; k < 2; ++k) { bends[place] = v & 7; place = (place + 1) & 63; } break;
        default: break;
        }
    }
    void sample(int32_t& left, int32_t& right) override {
        if (!(r[3] & 0x40)) { volume.pass(16, r[0xa]); depth.pass(16, r[0xa]); }
        const int bend = r[6] | (r[7] & 15) << 8;
        if (!(r[7] & 0x80) && bend) {
            for (turn += 16 * uint32_t(bend); turn > 0xffff; turn -= 0x10000) {
                static constexpr int by[8] = {0, 1, 2, 4, 0, -4, -2, -1};
                const int k = bends[place];
                counter = k == 4 ? 0 : (((counter + by[k]) & 127) ^ 64) - 64;
                place = (place + 1) & 63;
            }
        }
        const int pitch = r[2] | (r[3] & 15) << 8;
        if (!(r[3] & 0x80) && pitch) {
            int by = counter * depth.gain, rest = by & 15;
            by >>= 4;
            if (rest && !(by & 0x80)) by += counter < 0 ? -1 : 2;
            by = by >= 192 ? by - 256 : by < -64 ? by + 256 : by;
            by *= pitch;
            rest = by & 63;
            by = (by >> 6) + (rest >= 32);
            for (phase += 16 * uint32_t(std::max(0, pitch + by)); phase > 0xffff; phase -= 0x10000) at = (at + 1) & 63;
        }
        static constexpr int parts[4] = {30, 20, 15, 12};
        if (!(r[9] & 0x80)) held = wave[at];    // while it is written to, the last level stays
        soft += by * (float(held * std::min(volume.gain, 32) * parts[r[9] & 3]) * .19f - soft);
        left = right = silent ? 0 : int32_t(soft);
    }
    void mute(uint32_t voices) override { silent = voices & 1; }
private:
    std::array<uint8_t, 64> wave{}, bends{};
    std::array<uint8_t, 16> r{};
    Slope volume, depth;
    int counter = 0, held = 0;
    uint32_t phase = 0, turn = 0;
    size_t at = 0, place = 0;
    float soft = 0, by = 1;
    bool silent = false;
};

class DiskVoice final : public Reader {
public:
    explicit DiskVoice(double c) : clock(c) { r[3] = 0x80; r[0xa] = 0xe8; }
    int count() const override { return 1; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg >= 0x40 && reg < 0x80) { if (r[9] & 0x80) wave[(reg - 0x40u) / 2] = uint8_t((wide & 63) >> 1); return; }
        if (reg < 0x80 || reg > 0x8a) return;
        r[reg & 15] = uint8_t(wide);
        if (reg == 0x80) volume.write(wide & 255, r[0xa]);
    }
    void pass(double s) override { if (!(r[3] & 0x40)) volume.pass(s * clock, r[0xa]); }
    Voice voice(int) const override {
        Voice o;
        const int pitch = r[2] | (r[3] & 15) << 8;
        o.name = "DISK"; o.number = 1; o.shape = Voice::Wave; o.wave = wave;
        o.on = !(r[3] & 0x80) && pitch && volume.gain > 0;
        o.level = o.on ? loud(std::min(32, volume.gain) / 32.) : 0;
        o.pitch = float(noteOf(clock * pitch / 65536 / 64));
        return o;
    }
private:
    double clock;
    std::array<uint8_t, 32> wave{};
    std::array<uint8_t, 16> r{};
    Slope volume;
};

// --- the WonderSwan: four waves from its memory ---------------------------------------------------------------
// Ports from 80 on. The first can go up and down in pitch by itself, one can play samples, and one can be noise.

class Swan final : public Chip {
public:
    explicit Swan(const Part& p) { rate = p.clock / together; }
    void reset() override { ram.fill(0); r.fill(0); count = {}; at = {}; noise = 0; sweep = 0; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto v = uint8_t(wide);
        if (reg >= intoMemory) { ram[reg & 0x3fff] = v; return; }
        if (reg < 0x80 || reg >= 0xa0) return;
        r[reg & 31] = v;
        if (reg == 0x8e && v & 8) noise = 0;
        if (reg == 0x8d) sweep = 0;
    }
    void sample(int32_t& left, int32_t& right) override {
        const int how = r[0x10];
        if (how & 0x40 && r[0xc]) { // the third voice slides
            const double every = 8192. * ((r[0xd] & 31) + 1);
            for (sweep += together; sweep >= every; sweep -= every) { const int p = (period(2) + int8_t(r[0xc])) & 0x7ff; r[4] = uint8_t(p); r[5] = uint8_t(p >> 8); }
        }
        int l = 0, rr = 0;
        for (size_t v = 0; v < 4; ++v) {
            if (v == 1 && how & 0x20) { // samples through the port of its volume
                static constexpr int parts[4] = {0, 1, 1, 2};
                if (!(silent >> v & 1)) { const int s = r[9] - 128, o = r[0x14]; l += s * parts[o >> 2 & 3] * 4; rr += s * parts[o & 3] * 4; }
                continue;
            }
            if (!(how >> v & 1)) continue;
            const int round = 2048 - period(v);
            const bool hiss = v == 3 && how & 0x80;
            int heard = 0;
            for (int rest = together; rest > 0;) {
                const int n = std::min(rest, round - std::min(count[v], round - 1));
                const int level = hiss ? noise & 1 ? 15 : 0 : ram[size_t(((r[0xf] << 6) + int(v) * 16 + int(at[v] >> 1)) & 0x3fff)] >> (at[v] & 1 ? 4 : 0) & 15;
                heard += n * (2 * level - 15);
                rest -= n;
                if ((count[v] += n) < round) continue;
                count[v] = 0;
                at[v] = (at[v] + 1) & 31;
                if (hiss && r[0xe] & 0x10) {
                    static constexpr int taps[8] = {14, 10, 13, 4, 8, 6, 9, 11};
                    noise = (noise << 1 | (1 ^ (noise >> 7 & 1) ^ (noise >> taps[r[0xe] & 7] & 1))) & 0x7fff;
                }
            }
            if (silent >> v & 1) continue;
            l += heard * (r[8 + v] >> 4) / together;
            rr += heard * (r[8 + v] & 15) / together;
        }
        left = l * 28;
        right = rr * 28;
    }
    void mute(uint32_t voices) override { silent = voices; }
private:
    static constexpr int together = 64;
    std::array<uint8_t, 0x4000> ram{};
    std::array<uint8_t, 32> r{};
    std::array<int, 4> count{}, at{};
    int noise = 0;
    double sweep = 0;
    uint32_t silent = 0;
    int period(size_t v) const { return (r[2 * v] | r[2 * v + 1] << 8) & 0x7ff; }
};

class SwanVoices final : public Reader {
public:
    explicit SwanVoices(double c) : clock(c) {}
    int count() const override { return 4; }
    void write(uint16_t reg, uint16_t wide) override {
        if (reg >= intoMemory) { ram[reg & 0x3fff] = uint8_t(wide); return; }
        if (reg < 0x80 || reg >= 0xa0) return;
        if (reg == 0x90) for (int v = 0; v < 4; ++v) if (wide >> v & 1 && !(r[0x10] >> v & 1)) strike(v);
        if (reg == 0x89) moved = true;
        r[reg & 31] = uint8_t(wide);
    }
    void pass(double s) override { quiet = moved ? 0 : quiet + s; moved = false; }
    Voice voice(int i) const override {
        const auto v = size_t(i);
        const int left = r[8 + v] >> 4, right = r[8 + v] & 15, how = r[0x10];
        Voice o;
        o.name = "WAVE"; o.number = uint8_t(i + 1); o.shape = Voice::Wave;
        o.on = how >> i & 1 && (left || right);
        o.left = left; o.right = right;
        o.level = o.on ? loud(std::max(left, right) / 15.) : 0;
        o.pitch = float(noteOf(clock / 32 / (2048 - ((r[2 * v] | r[2 * v + 1] << 8) & 0x7ff))));
        for (size_t k = 0; k < 32; ++k) o.wave[k] = uint8_t((ram[((size_t(r[0xf]) << 6) + v * 16 + k / 2) & 0x3fff] >> (k & 1 ? 4 : 0) & 15) * 2);
        if (i == 3 && how & 0x80) o.shape = Voice::Noise;
        if (i == 1 && how & 0x20) { o.shape = Voice::Sample; o.name = "SAMPLES"; o.left = o.right = true; o.on = quiet < .02 && r[0x14] & 15; o.level = o.on ? .8f : 0; o.pitch = 60; }
        return o;
    }
private:
    double clock, quiet = 1;
    bool moved = false;
    std::array<uint8_t, 0x4000> ram{};
    std::array<uint8_t, 32> r{};
};
}

std::unique_ptr<Chip> handmadeChip(const Part& p) {
    switch (p.kind) {
    case Kind::Vrc6: return std::make_unique<Vrc6>(p);
    case Kind::Namco163: return std::make_unique<Namco>(p);
    case Kind::DiskSystem: return std::make_unique<Disk>(p);
    case Kind::WonderSwan: return std::make_unique<Swan>(p);
    default: return nullptr;
    }
}
std::unique_ptr<Reader> handmadeReader(const Part& p) {
    switch (p.kind) {
    case Kind::Vrc6: return std::make_unique<Vrc6Voices>(p.clock);
    case Kind::Namco163: return std::make_unique<NamcoVoices>(p.clock);
    case Kind::DiskSystem: return std::make_unique<DiskVoice>(p.clock);
    case Kind::WonderSwan: return std::make_unique<SwanVoices>(p.clock);
    default: return nullptr;
    }
}
}
