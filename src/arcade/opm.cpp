#include "arcade/opm.h"
#include "ymfm/ymfm_opm.h"
#include "ymfm/ymfm_fm.ipp" // its templates, for a mask of voices
#include <algorithm>
#include <cmath>

namespace ar {
namespace {
struct Own { ymfm::ymfm_interface link; }; // each chip ties itself to one
constexpr int slotOf[operators] = {0, 2, 1, 3}; // the registers have M2 before C1
}

int operatorRegister(int base, int op, int voice) { return base + 8 * slotOf[op] + voice; }

bool isCarrier(int algorithm, int op) {
    constexpr uint8_t carriers[8] = {8, 8, 8, 8, 10, 14, 14, 15};
    return carriers[algorithm & 7] >> op & 1;
}

double opmPitch(const uint8_t* regs, int voice, double clock) {
    constexpr int8_t steps[16] = {0, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 9, 9, 10, 11, 12}; // C sharp first; every fourth code is unused
    const int code = regs[0x28 + voice], algorithm = regs[0x20 + voice] & 7;
    double least = 16;
    for (int op = 0; op < operators; ++op)
        if (isCarrier(algorithm, op)) { const int m = regs[operatorRegister(0x40, op, voice)] & 15; least = std::min(least, m ? double(m) : .5); }
    return 12 * (code >> 4) + 13 + steps[code & 15] + (regs[0x30 + voice] >> 2) / 64. + 12 * std::log2(least * clock / 3579545);
}

struct Board::Chip final : Own, ymfm::ym2151 {
    Chip() : ym2151(link) { reset(); }
    void sample(uint32_t voices, int32_t& left, int32_t& right) {
        output_data out;
        m_fm.clock(fm_engine::ALL_CHANNELS);
        m_fm.output(out.clear(), 0, 32767, voices);
        out.roundtrip_fp();
        left += out.data[0];
        right += out.data[1];
    }
    int attenuation(int voice, int op) const { return m_fm.debug_channel(uint32_t(voice))->debug_operator(uint32_t(op))->debug_eg_attenuation(); }
};

Board::Board() { for (auto& c : chips) c = std::make_unique<Chip>(); }
Board::~Board() = default;

void Board::open(const Recording* r) {
    tune = r;
    if (!r) return;
    native = r->clock / 64;
    makeFilter();
    seek(0);
}

void Board::write(const Write& w, bool quick) {
    if (w.chip >= maxOpms) return;
    // The chip looks at the keys once for each sample. A key let go and struck again in between would not be noticed.
    if (w.reg == 8 && !quick) {
        const auto bit = uint8_t(1 << (w.value & 7));
        if (pressed[w.chip] & bit) { clock(); --phase; } // that sample comes out of the next ones
        pressed[w.chip] |= bit;
    }
    if (w.reg == 8) keys[w.chip][w.value & 7] = w.value >> 3 & 15;
    if (w.reg == 0x19 && !w.chip) depth[w.value >> 7] = w.value & 127;
    regs[w.chip][w.reg] = w.value;
    chips[w.chip]->write_address(w.reg);
    chips[w.chip]->write_data(w.value);
}

void Board::clock() {
    int32_t sum[2] = {0, 0};
    for (int c = 0; c < tune->opms; ++c) chips[size_t(c)]->sample(~(silent >> (c * opmVoices)) & 0xff, sum[0], sum[1]);
    pressed.fill(0);
    head = (head + taps - 1) % taps;
    for (size_t s = 0; s < 2; ++s) history[s][size_t(head)] = history[s][size_t(head + taps)] = float(sum[s] * tune->gain * (.5 / 32768));
    ++sample;
}

void Board::seek(uint32_t tick) {
    if (!tune) return;
    for (auto& c : chips) c->reset();
    for (auto& r : regs) r.fill(0);
    for (auto& k : keys) k.fill(0);
    for (auto& h : history) h.fill(0);
    pressed.fill(0);
    depth.fill(0);
    phase = 0;
    next = 0;
    const double perTick = native / tickRate, target = tick * perTick, from = std::max(0., target - .6 * native);
    // Everything but the keys goes in at once; keys that were down are struck again.
    std::array<std::array<Write, opmVoices>, maxOpms> last{};
    for (; next < tune->writes.size() && tune->writes[next].time * perTick < from; ++next) {
        const auto& w = tune->writes[next];
        if (w.reg == 8) last[w.chip & 1][w.value & 7] = w; else write(w, true);
    }
    for (auto& chip : last) for (auto& w : chip) if (w.value & 0x78) write(w, true);
    sample = std::floor(from);
    while (sample < target) {
        for (; next < tune->writes.size() && tune->writes[next].time * perTick <= sample; ++next) write(tune->writes[next], false);
        clock();
    }
    phase = 0;
}

// Blackman-windowed sinc, a table of taps for each of the phases between two samples
void Board::makeFilter() {
    const double ratio = rate / native;
    if (filterFor == ratio) return;
    filterFor = ratio;
    const double cut = std::min(1., ratio) * .92, pi = 3.14159265358979323846;
    filter.assign(size_t(taps * (phases + 1)), 0);
    for (int p = 0; p <= phases; ++p) {
        double sum = 0;
        for (int t = 0; t < taps; ++t) {
            const double x = t - taps / 2 + double(p) / phases, w = (x + taps / 2) / taps;
            const double v = (std::abs(x) < 1e-9 ? cut : std::sin(pi * x * cut) / (pi * x)) * (w <= 0 || w >= 1 ? 0 : .42 - .5 * std::cos(2 * pi * w) + .08 * std::cos(4 * pi * w));
            filter[size_t(p * taps + t)] = float(v);
            sum += v;
        }
        for (int t = 0; t < taps; ++t) filter[size_t(p * taps + t)] /= float(sum);
    }
}

void Board::render(float* left, float* right, int samples) {
    if (!tune) return;
    makeFilter();
    const double step = native / rate, perTick = native / tickRate;
    for (int i = 0; i < samples; ++i) {
        for (phase += step; phase >= 1; --phase) {
            for (; next < tune->writes.size() && tune->writes[next].time * perTick <= sample; ++next) write(tune->writes[next], false);
            clock();
        }
        const double at = phase * phases;
        const int p = int(at);
        const float mix = float(at - p);
        const float *a = &filter[size_t(p * taps)], *b = a + taps, *l = &history[0][size_t(head)], *r = &history[1][size_t(head)];
        float sl = 0, sr = 0;
        for (int t = 0; t < taps; ++t) { const float k = a[t] + (b[t] - a[t]) * mix; sl += k * l[t]; sr += k * r[t]; }
        left[i] += sl;
        right[i] += sr;
    }
}

double evenGain(const Recording& r) {
    Board b;
    Recording plain = r;
    plain.gain = 1;
    b.open(&plain);
    // Listens here and there; the loudest place counts.
    const double all = r.length / tickRate, piece = .5;
    const int places = std::clamp(int(all / piece), 1, 24);
    double most = 0, peak = 0;
    for (int i = 0; i < places; ++i) {
        b.seek(uint32_t(all * i / places * tickRate));
        double sum = 0;
        const int n = int(piece * b.native);
        for (int k = 0; k < n; ++k) {
            for (; b.next < plain.writes.size() && plain.writes[b.next].time * b.native / tickRate <= b.sample; ++b.next) b.write(plain.writes[b.next], false);
            b.clock();
            const double l = b.history[0][size_t(b.head)], right = b.history[1][size_t(b.head)];
            sum += l * l + right * right;
            peak = std::max({peak, std::abs(l), std::abs(right)});
        }
        most = std::max(most, sum / 2 / n);
    }
    return most > 0 ? std::clamp(std::min(.13 / std::sqrt(most), .7 / peak), .3, 8.) : 1;
}

float Board::level(int chip, int voice, int op) const {
    const int total = chips[size_t(chip)]->attenuation(voice, op) + (regs[size_t(chip)][size_t(operatorRegister(0x60, op, voice))] & 127) * 8;
    return std::clamp(1 - float(total) / 640, 0.f, 1.f); // 60 dB
}
}
