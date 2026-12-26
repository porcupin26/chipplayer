#include "arcade/chips.h"
#include "arcade/handmade.h"
#include "arcade/snes.h"
#include "mame-chips/qsound.h"
#include "ymfm/ymfm_opl.h"
#include "ymfm/ymfm_opm.h"
#include "ymfm/ymfm_opn.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <utility>
#include <vector>
#include "atariaudio/ym2149_tables.h"
#include "asap/asap.h"
extern "C" {
#include "mame-chips/emu/cores/c140.h"
#include "mame-chips/emu/cores/c352.h"
#include "mame-chips/emu/cores/es5503.h"
#include "mame-chips/emu/cores/multipcm.h"
#include "mame-chips/emu/cores/pwm.h"
#include "mame-chips/emu/cores/rf5c68.h"
#include "mame-chips/emu/cores/saa1099_mame.h"
#include "mame-chips/emu/cores/vsu.h"
#include "mame-chips/emu/cores/x1_010.h"
#include "mame-chips/emu/cores/ymf271.h"
#include "mame-chips/emu/cores/ymz280b.h"
#include "mame-chips/emu/cores/c219.h"
#include "mame-chips/emu/cores/c6280_mame.h"
#include "mame-chips/emu/cores/gb_mame.h"
#include "mame-chips/emu/cores/iremga20.h"
#include "mame-chips/emu/cores/k051649.h"
#include "mame-chips/emu/cores/k053260.h"
#include "mame-chips/emu/cores/k054539.h"
#include "mame-chips/emu/cores/nes_apu.h"
#include "mame-chips/emu/cores/okim6258.h"
#include "mame-chips/emu/cores/okim6295.h"
#include "mame-chips/emu/cores/segapcm.h"
#include "mame-chips/emu/cores/sn764intf.h"
#include "mame-chips/emu/cores/sn76496.h"
#include "mame-chips/emu/cores/upd7759.h"
}

namespace ar {
namespace {
// --- Yamaha -----------------------------------------------------------------------------------------

// The memory with samples that some of them have
struct Link final : ymfm::ymfm_interface {
    std::vector<uint8_t> roms[3];
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t at) override {
        const auto* rom = type == ymfm::ACCESS_ADPCM_A ? &roms[0] : type == ymfm::ACCESS_ADPCM_B ? &roms[1] : nullptr;
        return rom && at < rom->size() ? (*rom)[at] : 0;
    }
    void ymfm_external_write(ymfm::access_class type, uint32_t at, uint8_t value) override { // the RAM of the YM2608 and the Y8950
        if (type != ymfm::ACCESS_ADPCM_B || at >= 1u << 18) return;
        if (roms[1].size() < 1u << 18) roms[1].resize(1u << 18);
        roms[1][at] = value;
    }
};
// The YM2608 has six drums inside. Those belong to Yamaha, so these are others: made here from sines and noise, as long as the
// chip has room for, and packed as it wants them.
const std::vector<uint8_t>& drums() {
    static const auto all = [] {
        struct Place { size_t from, to; double rate; };
        static constexpr Place places[6] = {{0, 0x1c0, 18489}, {0x1c0, 0x440, 18489}, {0x440, 0x1b80, 18489}, {0x1b80, 0x1d00, 18489}, {0x1d00, 0x1f80, 9244}, {0x1f80, 0x2000, 9244}};
        static constexpr int steps[] = {16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};
        static constexpr int moves[] = {-1, -1, -1, -1, 2, 5, 7, 9};
        const double turn = 2 * 3.14159265358979;
        std::vector<uint8_t> rom(0x2000);
        uint32_t seed = 1;
        const auto noise = [&] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return double(seed) / 2147483648. - 1; };
        for (int k = 0; k < 6; ++k) {
            const auto& p = places[k];
            const size_t count = (p.to - p.from) * 2;
            double phase = 0, other = 0, was = 0, high = 0;
            int now = 0, step = 0;
            for (size_t i = 0; i < count; ++i) {
                const double t = double(i) / p.rate, n = noise(), fast = n - was; // the second without its bass
                was = n;
                // Metal: six tones that do not fit together
                double metal = 0;
                for (double hz : {2050., 3040., 3700., 4220., 5400., 6530.}) metal += std::sin(turn * hz * t + 3 * std::sin(turn * hz * .37 * t));
                const auto tone = [&](double end, double bend, double seconds) { phase += (end + bend * std::exp(-t / seconds)) / p.rate; return std::sin(turn * phase); };
                double v = 0;
                switch (k) {
                case 0: v = tone(52, 190, .010) * std::exp(-t / .028) * 1.15 + n * .25 * std::exp(-t / .002); break;
                case 1: other += 331 / p.rate; v = (tone(178, 90, .008) * .55 + std::sin(turn * other) * .25) * std::exp(-t / .022) + (n * .5 + fast * .35) * std::exp(-t / .024); break;
                case 2: v = (metal / 6 * .55 + fast * .4) * (std::exp(-t / .19) * .8 + std::exp(-t / .02) * .35); break;
                case 3: v = (metal / 6 * .5 + fast * .55) * std::exp(-t / .011); break;
                case 4: v = tone(118, 90, .030) * std::exp(-t / .050) + n * .12 * std::exp(-t / .004); break;
                default: v = (tone(1650, 0, 1) * .6 + std::sin(turn * 480 * t) * .5 + n * .15) * std::exp(-t / .006); break;
                }
                high += .5 * (v - high);
                if (k == 1) v = .5 * v + .5 * high;
                v *= std::min(1., double(count - i) / 60) * std::min(1., double(i + 1) / 3); // no crack at either end
                const int wanted = int(std::clamp(v, -1., 1.) * 1750), by = steps[step];
                int code = std::clamp(int((std::abs(wanted - now) * 8. / by - 1) / 2 + .5), 0, 7);
                const auto after = [&] { const int d = (2 * code + 1) * by / 8; return wanted < now ? now - d : now + d; };
                while (code > 0 && std::abs(after()) > 2040) --code; // the chip would turn over
                const int next = after();
                rom[p.from + i / 2] |= uint8_t((code | (wanted < now ? 8 : 0)) << (i & 1 ? 0 : 4));
                now = next;
                step = std::clamp(step + moves[code], 0, 48);
            }
        }
        return rom;
    }();
    return all;
}
struct Own { Link link; };              // stands before the chip, which ties itself to it

template <class Core> class Yamaha final : public Chip, Own, public Core {
public:
    explicit Yamaha(const Part& p) : Core(link), kind(p.kind) {
        six = kind == Kind::Ym2612 || kind == Kind::Ym2608 || (kind == Kind::Ym2610 && p.how[0]);
        rhythm = kind == Kind::Ym2608 && p.how[0];
        if constexpr (requires(Core& c) { c.set_fidelity(ymfm::OPN_FIDELITY_MIN); }) this->set_fidelity(ymfm::OPN_FIDELITY_MIN);
        clockHz = p.clock;
        if (kind == Kind::Ym2608) link.roms[0] = drums();
        restart();
        rate = this->sample_rate(uint32_t(std::lround(p.clock)));
        const double fm = kind == Kind::Ym2151 ? p.clock / 64 : kind == Kind::Ym2203 || opl2() ? p.clock / 72 : kind == Kind::Ymf262 ? p.clock / 288 : p.clock / 144;
        every = std::max(1, int(std::ceil(rate / fm - .01)));
    }
    void reset() override { restart(); regs.fill(0); pressed = 0; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg < regs.size()) regs[reg] = value;
        if (const int key = keyOf(reg, value); key >= 0) pressed |= 1u << key;
        send(reg, silenced(reg, value));
    }
    // The chip looks at the keys once for each sample. A key let go and struck again in between would not be noticed.
    int mustRun(uint16_t reg, uint16_t value) override { const int key = keyOf(reg, uint8_t(value)); return key >= 0 && pressed >> key & 1 ? every : 0; }
    void load(const Memory& m) override {
        auto& rom = link.roms[m.bank & 1];
        if (rom.size() < m.size) rom.resize(m.size);
        if (m.start < rom.size()) std::copy_n(m.data.begin(), std::min<size_t>(m.data.size(), rom.size() - m.start), rom.begin() + std::ptrdiff_t(m.start));
    }
    void sample(int32_t& left, int32_t& right) override {
        typename Core::output_data out;
        this->generate(&out, 1);
        if (++since >= every) { pressed = 0; since = 0; }
        const auto& d = out.data;
        if constexpr (Core::OUTPUTS == 1) left = right = d[0];
        else if constexpr (Core::OUTPUTS == 2 && requires { Core::rhythm_outputs; }) left = right = d[0] + d[1];
        else if constexpr (Core::OUTPUTS == 2) {
            left = kind == Kind::Ym2413 ? d[0] + d[1] : d[0];
            right = kind == Kind::Ym2413 ? left : d[1];
        } else if constexpr (Core::OUTPUTS == 3) { left = d[0] + d[2] / 2; right = d[1] + d[2] / 2; }     // two of FM and one of the PSG
        else { // YM2203: FM and three of the PSG; YMF262: four, of which two are heard
            left = kind == Kind::Ym2203 ? d[0] + (d[1] + d[2] + d[3]) / 2 : d[0];
            right = kind == Kind::Ym2203 ? left : d[1];
        }
    }
    void mute(uint32_t voices) override {
        if (silent == voices) return;
        silent = voices;
        if constexpr (std::is_same_v<Core, ymfm::ym2612>) this->m_silent = voices;
        for (size_t r = 0; r < regs.size(); ++r) if (depends(uint16_t(r))) send(uint16_t(r), silenced(uint16_t(r), regs[r]));
    }
    double fallen(int voice, int op) const override {
        if constexpr (requires { this->m_fm.debug_channel(0); }) {
            int c = voice;
            if (kind == Kind::Ym2610 && !six) { static constexpr int four[4] = {1, 2, 4, 5}; if (voice > 3) return -1; c = four[voice]; }
            if (c >= int(std::decay_t<decltype(this->m_fm)>::CHANNELS)) return -1;
            auto* channel = this->m_fm.debug_channel(uint32_t(c));
            auto* o = channel ? channel->debug_operator(uint32_t(op)) : nullptr;
            return o ? o->debug_eg_attenuation() * 96. / 1024 : -1;
        }
        return -1;
    }

private:
    Kind kind;
    double clockHz = 0;
    int every = 1, since = 0;
    bool six = false, rhythm = false;   // the YM2608's drums are used
    uint32_t pressed = 0, silent = 0;
    std::array<uint8_t, 512> regs{};
    bool opl2() const { return kind == Kind::Ym3812 || kind == Kind::Ym3526 || kind == Kind::Y8950 || kind == Kind::Ym2413; }
    bool opn() const { return kind == Kind::Ym2203 || kind == Kind::Ym2608 || kind == Kind::Ym2610 || kind == Kind::Ym2612; }
    void restart() { Core::reset(); if (kind == Kind::Ym2608) send(0x29, 0x80); } // all six voices
    void send(uint16_t reg, uint8_t value) {
        if (reg >= 0x100) {
            if constexpr (requires(Core& c) { c.write_address_hi(uint8_t(0)); c.write_data_hi(uint8_t(0)); }) { this->write_address_hi(uint8_t(reg)); this->write_data_hi(value); }
            else if constexpr (requires(Core& c) { c.write_address_hi(uint8_t(0)); }) { this->write_address_hi(uint8_t(reg)); this->write_data(value); }
            return;
        }
        this->write_address(uint8_t(reg));
        this->write_data(value);
    }
    int keyOf(uint16_t reg, uint8_t value) const {
        if (kind == Kind::Ym2151) return reg == 8 ? value & 7 : -1;
        if (opn()) return reg == 0x28 ? value & 7 : -1;
        if (kind == Kind::Ym2413) return reg >= 0x20 && reg < 0x29 ? reg - 0x20 : -1;
        const int low = reg & 255;
        return low >= 0xb0 && low < 0xb9 ? (reg >> 8) * 9 + low - 0xb0 : -1;
    }
    bool byVolume() const { return kind == Kind::Ym2203; } // it has no sides
    // A voice that is switched off keeps running. Only its way out is closed.
    bool depends(uint16_t reg) const {
        const int low = reg & 255;
        if (kind == Kind::Ym2151) return reg >= 0x20 && reg < 0x28;
        if (kind == Kind::Ym2612) return false; // see mute()
        if (opn()) return ((low & 0xfc) == 0xb4 && !byVolume()) || (reg >= 8 && reg < 11) || (byVolume() && low >= 0x40 && low < 0x50) || (kind == Kind::Ym2610 && (reg == 0x11 || (reg >= 0x108 && reg < 0x10e))) || (kind == Kind::Ym2608 && (reg == 0x101 || (reg >= 0x18 && reg < 0x1e)));
        if (kind == Kind::Ym2413) return reg >= 0x30 && reg < 0x39;
        return low >= 0x40 && low < 0x56;
    }
    uint8_t silenced(uint16_t reg, uint8_t value) const {
        if (!silent || kind == Kind::Ym2612) return value;
        const auto off = [&](int v) { return v >= 0 && silent >> v & 1; };
        const int low = reg & 255, n = low & 3, bank = reg >> 8;
        if (kind == Kind::Ym2151) return reg >= 0x20 && reg < 0x28 && off(reg & 7) ? value & 0x3f : value;
        if (kind == Kind::Ym2413) return reg >= 0x30 && reg < 0x39 && off(reg - 0x30) ? value | 15 : value;
        if (opn()) {
            const int fm = kind == Kind::Ym2203 ? 3 : six ? 6 : 4, ssg = kind == Kind::Ym2612 ? 0 : 3;
            if ((low & 0xfc) == 0xb4 && n < 3 && !byVolume()) {
                int v = bank * 3 + n;
                if (kind == Kind::Ym2610 && !six) { static constexpr int places[6] = {-1, 0, 1, -1, 2, 3}; v = places[v]; }
                return off(v) ? value & 0x3f : value;
            }
            if (byVolume() && low >= 0x40 && low < 0x50 && n < 3) return off(bank * 3 + n) ? 127 : value;
            if (ssg && reg >= 8 && reg < 11) return off(fm + reg - 8) ? 0 : value;
            if (kind == Kind::Ym2610 && reg >= 0x108 && reg < 0x10e) return off(fm + ssg + reg - 0x108) ? value & 0x3f : value;
            if (kind == Kind::Ym2610 && reg == 0x11) return off(fm + ssg + 6) ? value & 0x3f : value;
            if (kind == Kind::Ym2608 && reg >= 0x18 && reg < 0x1e && rhythm) return off(fm + ssg + reg - 0x18) ? value & 0x3f : value;
            if (kind == Kind::Ym2608 && reg == 0x101) return off(fm + ssg + (rhythm ? 6 : 0)) ? value & 0x3f : value;
            return value;
        }
        if (low >= 0x40 && low < 0x56) {
            const int o = low - 0x40, group = o / 8, place = o % 8;
            return place < 6 && off(bank * 9 + group * 3 + place % 3) ? value | 63 : value;
        }
        return value;
    }
};

// --- the AY-3-8910 and the YM2149 ----------------------------------------------------------------------

class Ay final : public Chip {
public:
    explicit Ay(const Part& p) : fine(p.how[0] >= 0x10), atari(p.kind == Kind::AtariSt), together(atari ? 2 : 4) {
        const double clock = p.how[0] >= 0x10 && p.how[1] & 0x10 ? p.clock / 2 : p.clock;
        rate = clock / 8 / together;
        for (int i = 0; i < 32; ++i) levels[size_t(i)] = i < (fine ? 1 : 2) ? 0 : float(std::pow(10., -(31 - (fine ? i : i | 1)) * 1.5 / 20));
    }
    void reset() override { r.fill(0); r[7] = 0xff; for (auto& c : count) c = 0; out.fill(1); noise = 1; noiseCount = 0; step = 0; stepCount = 0; }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (reg >= 16) { // Atari tunes: a wave begins anew
            if (reg < 19) { out[reg - 16u] ^= 1; count[reg - 16u] = 0; }
            return;
        }
        r[reg] = value;
        if (reg == 13) { step = 0; stepCount = 0; }
    }
    void sample(int32_t& left, int32_t& right) override {
        float sum = 0;
        for (int k = 0; k < together; ++k) {
            for (size_t v = 0; v < 3; ++v) if (++count[v] >= std::max(1, r[2 * v] | (r[2 * v + 1] & 15) << 8)) { count[v] = 0; out[v] ^= 1; }
            if (++noiseCount >= 2 * std::max(1, r[6] & 31)) { noiseCount = 0; noise = noise >> 1 | ((noise ^ noise >> 3) & 1) << 16; }
            const int period = std::max(1, r[11] | r[12] << 8);
            if (++stepCount >= period) { stepCount = 0; if (++step >= 96) step -= 32 * 2; }
            if (atari) { // the three add up in a way of their own, which tunes with samples count on
                uint32_t all = 0;
                for (size_t v = 0; v < 3; ++v) {
                    const bool high = out[v] || r[7] >> v & 1 || !(r[2 * v] | (r[2 * v + 1] & 15)); // the shortest wave of all stays up
                    if (silent >> v & 1 || !high || !((noise & 1) | (r[7] >> (3 + v) & 1))) continue;
                    all |= uint32_t(r[8 + v] & 16 ? envelope() : (r[8 + v] & 15) * 2 + 1) << (5 * v);
                }
                sum += s_ym2149RecordedMixTable[all];
                continue;
            }
            for (size_t v = 0; v < 3; ++v) {
                if (silent >> v & 1 || !((out[v] | (r[7] >> v & 1)) & ((noise & 1) | (r[7] >> (3 + v) & 1)))) continue;
                sum += levels[size_t(r[8 + v] & 16 ? envelope() : (r[8 + v] & 15) * 2 + ((r[8 + v] & 15) != 0))];
            }
        }
        left = right = int32_t(sum / float(together) * (atari ? 1 : 9000));
    }
    void mute(uint32_t voices) override { silent = voices; }

private:
    bool fine, atari;
    int together;                       // of the chip's steps make one sample
    std::array<uint8_t, 16> r{};
    std::array<int, 3> count{};
    std::array<int, 3> out{};
    std::array<float, 32> levels{};
    uint32_t noise = 1, silent = 0;
    int noiseCount = 0, step = 0, stepCount = 0;
    int envelope() const { // 32 steps for a slope; the first one, and then what the shape says
        const int shape = r[13] & 15, round = step / 32, at = step % 32;
        const bool attack = shape & 4;
        if (!round) return attack ? at : 31 - at;
        if (!(shape & 8)) return 0;
        const bool alternate = shape & 2, hold = shape & 1;
        if (hold) return attack != alternate ? 31 : 0;
        const bool up = attack != (alternate && round % 2);
        return up ? at : 31 - at;
    }
};

// --- the sound of an Atari STE, as numbers ------------------------------------------------------------

class Dac final : public Chip {
public:
    explicit Dac(const Part& p) { rate = p.clock; }
    void reset() override { now = 0; }
    void write(uint16_t, uint16_t value) override { now = int16_t(value); }
    void sample(int32_t& left, int32_t& right) override { left = right = silent ? 0 : now; }
    void mute(uint32_t voices) override { silent = voices & 1; }
private:
    int now = 0;
    bool silent = false;
};

// --- samples in a Sharp X68000 --------------------------------------------------------------------------

// Numbers again, but with a side, and with the filters behind the chip: bass and treble are both cut.
class X68Samples final : public Chip {
public:
    explicit X68Samples(const Part& p) { rate = p.clock; }
    void reset() override { now = 0; pan = 3; in = thin = thinner = a1 = a2 = b1 = b2 = c1 = 0; }
    void write(uint16_t reg, uint16_t value) override { if (reg) pan = value; else now = int16_t(value); }
    void sample(int32_t& left, int32_t& right) override {
        const double x = now, low = x - in + (1 - 33. / 1024) * thin;
        in = x;
        const double high = low - thin + (1 - 25. / 4096) * thinner;
        thin = low;
        thinner = high;
        const double a = (26 * (high + 2 * a1 + a2) + 1537 * b1 - 617 * b2) / 1024;
        a2 = a1; a1 = high; b2 = b1;
        const double b = (356 * (a + b1) + 312 * c1) / 1024;
        b1 = a; c1 = b;
        const auto v = silent ? 0 : int32_t(b);
        left = pan & 1 ? v : 0;
        right = pan & 2 ? v : 0;
    }
    void mute(uint32_t voices) override { silent = voices & 1; }
private:
    int now = 0, pan = 3;
    double in = 0, thin = 0, thinner = 0, a1 = 0, a2 = 0, b1 = 0, b2 = 0, c1 = 0;
    bool silent = false;
};

// --- the Pokey ----------------------------------------------------------------------------------------------

// ASAP's, exact to the cycle: the voices beat against each other, and one that comes late sounds different with the rest.
class Pokey final : public Chip {
public:
    explicit Pokey(const Part& p) : clock(p.clock), pokey(ASAPPokey_New(changed, this)) { rate = clock / together; reset(); }
    ~Pokey() override { ASAPPokey_Delete(pokey); }
    void reset() override {
        level = {};
        begun = false;
        done = end = 0;
        zero = 0;
        start = 0;
        area = 0;
        before = 0;
        last = 0;
        if (pokey) ASAPPokey_Reset(pokey);
    }
    void write(uint16_t reg, uint16_t value) override {
        if (!pokey) return;
        if (reg == pokeyStart) { start = value; return; }
        if (reg > 15) return;
        if (due > 0) begin();
        if (begun && !rough) run(int64_t(due * clock - zero));
        ASAPPokey_Poke(pokey, reg, value & 255, begun ? 0 : reg == 15 ? start : 0);
    }
    void at(double seconds) override { // the place that is played next
        if (seconds <= 0) return;
        begin();
        if (rough) zero = seconds * clock - double(done); else run(int64_t(seconds * clock));
        end = before = done;
        area = 0;
    }
    // One sample behind the writes, so that each still falls into its very cycle
    void sample(int32_t& left, int32_t& right) override {
        left = right = 0;
        if (!pokey) return;
        begin();
        const auto from = end;
        run(end);
        left = right = int32_t(from == before ? now() * scale : area * scale / double(from - before));
        area = 0;
        before = from;
        end += together;
    }
    void mute(uint32_t voices) override { settle(0); silent = voices; }
private:
    static constexpr int together = 16;     // cycles make a sample
    static constexpr double scale = 20.5;   // a single voice is as loud as in the recordings of arcade boards, which mix it with other chips
    // What the four channels make together, as measured by ASAP's author
    static constexpr int16_t sums[61] = {0, 35, 73, 111, 149, 189, 228, 266, 304, 342, 379, 415, 450, 484, 516, 546, 575, 602, 628, 652, 674, 695, 715, 733, 750, 766, 782, 796, 809, 822, 834, 846,
        856, 867, 876, 886, 894, 903, 911, 918, 926, 933, 939, 946, 952, 958, 963, 969, 974, 979, 984, 988, 993, 997, 1001, 1005, 1009, 1013, 1016, 1019, 1023};
    double clock;
    ASAPPokey* pokey;
    std::array<int, 4> level{};
    uint32_t silent = 0;
    bool begun = false;
    int64_t done = 0, end = 0, before = 0;  // cycles
    double zero = 0;                        // the cycle of the tune at which `done` was 0
    int start = 0, last = 0;                // last: up to where `area` goes, from `done`
    double area = 0;                        // under the output, in this sample
    double now() const {
        int sum = 0;
        for (size_t v = 0; v < 4; ++v) if (!(silent >> v & 1)) sum += level[v];
        return sums[std::clamp(sum, 0, 60)];
    }
    void settle(int cycle) { if (cycle > last) { area += now() * (cycle - last); last = cycle; } }
    void begin() { if (!begun && pokey) { begun = true; ASAPPokey_Begin(pokey); } }
    void run(int64_t to) {
        while (done < to) {
            const int n = int(std::min<int64_t>(to - done, 30000));
            ASAPPokey_Run(pokey, n);
            settle(n);
            last = 0;
            done += n;
        }
    }
    static void changed(void* me, int channel, int change, int cycle) {
        auto& p = *static_cast<Pokey*>(me);
        p.settle(cycle);
        p.level[size_t(channel & 3)] += change;
    }
};

// --- the NES -------------------------------------------------------------------------------------------------

class Nes final : public Chip {
public:
    explicit Nes(const Part& p) : memory(0x10000) {
        rate = p.clock / 16;
        by = float(1 - std::exp(-2 * 3.14159265 * 11000 / rate));
        chip = device_start_nesapu(uint32_t(std::lround(p.clock)), uint32_t(std::lround(rate)));
        if (chip) nesapu_set_rom(chip, memory.data());
        if (chip) nesapu_set_options(chip, 2);  // mixed as in the machine, where the triangle is as strong as a pulse
        slow = float(1 - std::exp(-2 * 3.14159265 * 37 / rate));
    }
    ~Nes() override { if (chip) device_stop_nesapu(chip); }
    void reset() override { if (chip) device_reset_nesapu(chip); fresh = true; }
    void write(uint16_t reg, uint16_t wide) override {const auto value = uint8_t(wide);  if (chip && reg < 0x18) nes_apu_write(chip, uint8_t(reg), value); }
    void load(const Memory& m) override {
        for (size_t i = 0; i < m.data.size(); ++i) if (const size_t at = m.start + i; at < memory.size()) memory[at] = m.data[i];
    }
    void sample(int32_t& left, int32_t& right) override {
        if (!chip) return;
        DEV_SMPL l = 0, r = 0, *out[2] = {&l, &r};
        nes_apu_update(chip, 1, out);
        const float in = float(l) * 1.57f;      // a pulse is as loud then as in the other chips' scale
        if (std::exchange(fresh, false)) soft = rest = in;
        soft += by * (in - soft);               // the machine's own output is as dull as this
        rest += slow * (soft - rest);           // and lets nothing through that stands still
        left = right = int32_t(soft - rest);
    }
    void mute(uint32_t voices) override { if (chip) nesapu_set_mute_mask(chip, voices); }
private:
    float rest = 0, slow = 0;
    bool fresh = true;
    std::vector<uint8_t> memory;
    void* chip = nullptr;
    float soft = 0, by = 1;
};

// --- QSound --------------------------------------------------------------------------------------------------

class Capcom final : public Chip {
public:
    explicit Capcom(const Part& p) : old(p.how[0]) { rate = p.clock / 2 / 1248; dsp.reset(); }
    void reset() override { dsp.reset(); starts.fill(0); speeds.fill(0); }
    void write(uint16_t reg, uint16_t value) override {
        if (reg > 0xff) return;
        const size_t v = reg >> 3;
        // The players that made the old recordings began a note when its speed came, or its phase.
        if (old && reg < 0x80) {
            if ((reg & 7) == 1) starts[v] = value;
            if ((reg & 7) == 2) { if (!speeds[v] && value) dsp.write(uint8_t(v << 3 | 1), starts[v]); speeds[v] = value; }
            if ((reg & 7) == 3) dsp.write(uint8_t(v << 3 | 1), starts[v]);
        }
        dsp.write(uint8_t(reg), value);
    }
    void load(const Memory& m) override {
        if (dsp.rom.size() < m.size) dsp.rom.resize(m.size);
        if (m.start < dsp.rom.size()) std::copy_n(m.data.begin(), std::min<size_t>(m.data.size(), dsp.rom.size() - m.start), dsp.rom.begin() + std::ptrdiff_t(m.start));
    }
    void sample(int32_t& left, int32_t& right) override { dsp.sample(left, right); }
    void mute(uint32_t voices) override { dsp.silent = voices | (voices >> 16 & 1 ? 7u << 16 : 0); }
private:
    QSound dsp;
    bool old;
    std::array<uint16_t, 16> starts{}, speeds{};
};

// --- MAME's --------------------------------------------------------------------------------------------------

// Any of MAME's
class Mame final : public Chip {
public:
    Mame(const Part& p) : kind(p.kind) {
        switch (kind) {
        case Kind::SegaPcm: def = sndDev_SegaPCM.cores[0]; break;
        case Kind::Upd7759: def = sndDev_uPD7759.cores[0]; break;
        case Kind::Okim6258: def = sndDev_MSM6258.cores[0]; break;
        case Kind::Okim6295: def = sndDev_MSM6295.cores[0]; break;
        case Kind::K054539: def = sndDev_K054539.cores[0]; break;
        case Kind::C140: def = sndDev_C140.cores[0]; break;
        case Kind::C219: def = sndDev_C219.cores[0]; break;
        case Kind::K053260: def = sndDev_K053260.cores[0]; break;
        case Kind::Ga20: def = sndDev_GA20.cores[0]; break;
        case Kind::Sn76489: def = &devDef_SN76496_MAME; break;
        case Kind::HuC6280: def = &devDef_C6280_MAME; break;
        case Kind::GameBoy: def = &devDef_GB_MAME; break;
        case Kind::K051649: def = sndDev_K051649.cores[0]; break;
        case Kind::C352: def = sndDev_C352.cores[0]; break;
        case Kind::Rf5c68: case Kind::Rf5c164: def = &devDef_RF5C68_MAME; break;
        case Kind::Ymz280b: def = sndDev_YMZ280B.cores[0]; break;
        case Kind::Ymf271: def = sndDev_YMF271.cores[0]; break;
        case Kind::MultiPcm: def = sndDev_YMW258.cores[0]; break;
        case Kind::X1010: def = sndDev_X1_010.cores[0]; break;
        case Kind::Vsu: def = sndDev_VBoyVSU.cores[0]; break;
        case Kind::Saa1099: def = &devDef_SAA1099_MAME; break;
        case Kind::Es5503: def = sndDev_ES5503.cores[0]; break;
        case Kind::Pwm: def = sndDev_32X_PWM.cores[0]; break;
        default: return;
        }
        DEV_GEN_CFG plain{0, DEVRI_SRMODE_NATIVE, p.how[0], uint32_t(std::lround(p.clock)), 44100};
        SEGAPCM_CFG sega{plain, std::min<uint8_t>(p.how[0], 16), p.how[1]};
        MSM6258_CFG oki{plain, uint8_t(p.how[0] & 3), uint8_t(p.how[0] & 4 ? 4 : 3), uint8_t(p.how[0] & 8 ? 12 : 10)};
        SN76496_CFG sn{plain, uint16_t(p.how[0] | p.how[1] << 8), p.how[2], uint8_t(p.how[3] >> 1 & 1), uint8_t(p.how[3] & 8 ? 1 : 8), uint8_t(p.how[3] >> 4 & 1), uint8_t(!(p.how[3] & 1)), uint8_t(!(p.how[3] & 4)), nullptr};
        if (!sn.noiseTaps) sn.noiseTaps = 9;
        if (!sn.shiftRegWidth || sn.shiftRegWidth > 24) sn.shiftRegWidth = 16;
        sn._genCfg.flags = 0;
        const DEV_GEN_CFG* how = kind == Kind::Sn76489 ? &sn._genCfg : kind == Kind::SegaPcm ? &sega._genCfg : kind == Kind::Okim6258 ? &oki._genCfg : &plain;
        DEV_INFO info{};
        if (def->Start(how, &info)) return;
        chip = info.dataPtr; // stands first in the state of every chip
        loaded = kind == Kind::Upd7759 && p.how[0]; // Sega feeds it byte by byte, so it has no memory
        rate = info.sampleRate;
        for (const auto* f = def->rwFuncs; f && f->funcPtr; ++f) {
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A8D8) write8 = reinterpret_cast<DEVFUNC_WRITE_A8D8>(f->funcPtr);
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A16D8) write16 = reinterpret_cast<DEVFUNC_WRITE_A16D8>(f->funcPtr);
            if (f->funcType == (RWF_MEMORY | RWF_WRITE) && f->rwType == DEVRW_MEMSIZE) resize = reinterpret_cast<DEVFUNC_WRITE_MEMSIZE>(f->funcPtr);
            if (f->funcType == (RWF_MEMORY | RWF_WRITE) && f->rwType == DEVRW_BLOCK) fill = reinterpret_cast<DEVFUNC_WRITE_BLOCK>(f->funcPtr);
        }
        for (const auto* f = def->rwFuncs; f && f->funcPtr; ++f) {
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A8D16) writeWide = reinterpret_cast<void (*)(void*, UINT8, UINT16)>(f->funcPtr);
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A16D16) writeWidest = reinterpret_cast<void (*)(void*, UINT16, UINT16)>(f->funcPtr);
            if (f->funcType == (RWF_MEMORY | RWF_WRITE) && f->rwType == DEVRW_A16D8) poke = reinterpret_cast<DEVFUNC_WRITE_A16D8>(f->funcPtr);
        }
        if (kind == Kind::Rf5c68 || kind == Kind::Rf5c164) size = 0x10000;
        if (kind == Kind::Es5503) size = 0x20000;
        if (size) loaded = true;
        // The chips keep pointers into their memory, so it gets its size once and for all, enough for every block of the file.
        if (resize) for (const auto& m : p.memory) size = std::max(size, m.size);
        if (size && resize) { uint32_t whole = 1u << 12; while (whole < size) whole <<= 1; size = whole; resize(chip, size); }
        if (def->SetSRateChgCB) def->SetSRateChgCB(chip, [](void* me, uint32_t hz) { if (hz) static_cast<Mame*>(me)->rate = hz; }, this);
    }
    ~Mame() override { if (chip) def->Stop(chip); }
    void reset() override { if (chip) def->Reset(chip); }
    void write(uint16_t reg, uint16_t wide) override {
        const auto value = uint8_t(wide);
        if (!chip) return;
        if (kind == Kind::K051649) { // its registers stand behind an address
            write8(chip, uint8_t(reg >> 8 << 1), uint8_t(reg));
            write8(chip, uint8_t(reg >> 8 << 1 | 1), value);
            return;
        }
        if (reg >= intoMemory) { if (poke) poke(chip, reg & 0xfff, value); return; } // through its window
        if (reg >= registers()) return;
        switch (kind) {
        case Kind::C352: writeWidest(chip, reg, wide); return;
        case Kind::Pwm: writeWide(chip, uint8_t(reg), wide); return;
        case Kind::Ymz280b: write8(chip, 0, uint8_t(reg)); write8(chip, 1, value); return;
        case Kind::Ymf271: write8(chip, uint8_t(reg >> 8 << 1), uint8_t(reg)); write8(chip, uint8_t(reg >> 8 << 1 | 1), value); return;
        case Kind::Saa1099: write8(chip, 1, uint8_t(reg)); write8(chip, 0, value); return;
        case Kind::MultiPcm:
            if (reg >= 0x10 || reg < 3) write8(chip, uint8_t(reg), value);
            return;
        default: break;
        }
        if (write16) write16(chip, reg, value); else if (write8) write8(chip, uint8_t(reg), value);
    }
    uint16_t registers() const {
        switch (kind) {
        case Kind::SegaPcm: return 0x800;
        case Kind::Upd7759: return 4;
        case Kind::Okim6258: case Kind::Okim6295: case Kind::HuC6280: return 0x10;
        case Kind::K054539: return 0x230;
        case Kind::C140: case Kind::C219: return 0x200;
        case Kind::K053260: case Kind::GameBoy: return 0x30;
        case Kind::Ga20: return 0x20;
        case Kind::Sn76489: return 2;
        case Kind::C352: return 0x204;
        case Kind::Rf5c68: case Kind::Rf5c164: return 9;
        case Kind::Ymz280b: case Kind::Es5503: return 0x100;
        case Kind::Ymf271: return 0x800;
        case Kind::MultiPcm: return 0x13;
        case Kind::X1010: return 0x2000;
        case Kind::Vsu: return 0x200;
        case Kind::Saa1099: return 0x20;
        case Kind::Pwm: return 5;
        default: return 0;
        }
    }
    void load(const Memory& m) override {
        if (!chip || !fill || !size) return;
        if (m.start < size && !m.data.empty()) fill(chip, m.start, uint32_t(std::min<size_t>(m.data.size(), size - m.start)), m.data.data());
        loaded = true;
    }
    void sample(int32_t& left, int32_t& right) override {
        if (!chip || (!loaded && fill)) return;
        DEV_SMPL l = 0, r = 0, *out[2] = {&l, &r};
        def->Update(chip, 1, out);
        left = l;
        right = r;
    }
    void mute(uint32_t voices) override {
        const bool single = kind == Kind::Sn76489 || kind == Kind::HuC6280 || kind == Kind::GameBoy || kind == Kind::K051649 || kind == Kind::C352 || kind == Kind::Rf5c68 || kind == Kind::Rf5c164 ||
            kind == Kind::Ymz280b || kind == Kind::X1010 || kind == Kind::Vsu || kind == Kind::Saa1099 || kind == Kind::MultiPcm || kind == Kind::Es5503 || kind == Kind::Ymf271;
        if (chip && def->SetMuteMask) def->SetMuteMask(chip, single ? voices : voices ? ~0u : 0);
    }

private:
    Kind kind;
    const DEV_DEF* def = nullptr;
    void* chip = nullptr;
    bool loaded = false;
    uint32_t size = 0;
    DEVFUNC_WRITE_A8D8 write8 = nullptr;
    void (*writeWide)(void*, UINT8, UINT16) = nullptr;
    void (*writeWidest)(void*, UINT16, UINT16) = nullptr;
    DEVFUNC_WRITE_A16D8 poke = nullptr;
    DEVFUNC_WRITE_A16D8 write16 = nullptr;
    DEVFUNC_WRITE_MEMSIZE resize = nullptr;
    DEVFUNC_WRITE_BLOCK fill = nullptr;
};
}

std::unique_ptr<Chip> Chip::of(const Part& p) {
    switch (p.kind) {
    case Kind::Ym2151: return std::make_unique<Yamaha<ymfm::ym2151>>(p);
    case Kind::Ym2612: return std::make_unique<Yamaha<ymfm::ym2612>>(p);
    case Kind::Ym2610: if (p.how[0]) return std::make_unique<Yamaha<ymfm::ym2610b>>(p); return std::make_unique<Yamaha<ymfm::ym2610>>(p);
    case Kind::Ym2203: return std::make_unique<Yamaha<ymfm::ym2203>>(p);
    case Kind::Ym2608: return std::make_unique<Yamaha<ymfm::ym2608>>(p);
    case Kind::Ym3812: return std::make_unique<Yamaha<ymfm::ym3812>>(p);
    case Kind::Ym3526: return std::make_unique<Yamaha<ymfm::ym3526>>(p);
    case Kind::Y8950: return std::make_unique<Yamaha<ymfm::y8950>>(p);
    case Kind::Ymf262: return std::make_unique<Yamaha<ymfm::ymf262>>(p);
    case Kind::Ym2413: if (p.how[0]) return std::make_unique<Yamaha<ymfm::ds1001>>(p); return std::make_unique<Yamaha<ymfm::ym2413>>(p);
    case Kind::SnesDsp: return snesChip(p);
    case Kind::Dac: case Kind::Beeper: return std::make_unique<Dac>(p);
    case Kind::Msm6258: return std::make_unique<X68Samples>(p);
    case Kind::AtariSt: case Kind::Ay8910: return std::make_unique<Ay>(p);
    case Kind::Nes: return std::make_unique<Nes>(p);
    case Kind::Pokey: return std::make_unique<Pokey>(p);
    case Kind::QSound: return std::make_unique<Capcom>(p);
    case Kind::Mmc5: return std::make_unique<Nes>(p); // two of the same pulses, and a level for samples
    case Kind::Vrc6: case Kind::Namco163: case Kind::DiskSystem: case Kind::WonderSwan: return handmadeChip(p);
    default: return std::make_unique<Mame>(p);
    }
}
}
