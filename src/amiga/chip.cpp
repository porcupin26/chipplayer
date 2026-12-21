#include "chip.h"
#include <algorithm>
#include <cmath>

namespace pr {
namespace {
constexpr double pi = 3.14159265358979323846;

// Band-limited impulses at 512 positions between two samples. Their running sum is a step without aliasing.
constexpr int phases = 512;
struct Kernel {
    std::vector<float> values; // [phase][tap], with one phase more to interpolate towards
    Kernel() : values(size_t(phases + 1) * Output::taps) {
        const auto bessel = [](double x) { double sum = 1, term = 1; for (int k = 1; k < 30; ++k) { term *= x / 2 / k; sum += term * term; } return sum; };
        constexpr double cutoff = .46, beta = 8; // of the sample rate; the band above is down by 80 dB
        for (int p = 0; p <= phases; ++p) {
            double sum = 0;
            float* row = &values[size_t(p) * Output::taps];
            for (int i = 0; i < Output::taps; ++i) {
                const double x = i - Output::delay + 1 - double(p) / phases, w = x / Output::delay;
                const double sinc = std::abs(x) < 1e-9 ? 2 * cutoff : std::sin(2 * pi * cutoff * x) / (pi * x);
                const double v = std::abs(w) < 1 ? sinc * bessel(beta * std::sqrt(1 - w * w)) / bessel(beta) : 0;
                row[i] = float(v);
                sum += v;
            }
            for (int i = 0; i < Output::taps; ++i) row[i] = float(row[i] / sum); // every step arrives in full
        }
    }
};
const Kernel& kernel() { static const Kernel k; return k; }
}

// The circuit of an A500 or A1200, from the values of its parts. Both block direct current below 5 Hz.
//   A500:  360 ohm and 100 nF, 4.4 kHz. A1200: 680 ohm and 6.8 nF, 34 kHz.
//   LED filter, in both: 10 kohm, 10 kohm, 6.8 nF and 3.9 nF around an amplifier, 3.1 kHz, 12 dB per octave.
Output::Output() { for (auto& r : ring) r.assign(size_t(longest + taps + 2), 0); }

void Output::prepare(double sampleRate) {
    hz = sampleRate;
    kernel();
    highBy = 1 - std::exp(-2 * pi * 5.2 / hz);
    const double corners[] = {1 / (2 * pi * 360 * 100e-9), 1 / (2 * pi * 680 * 6.8e-9)};
    for (int i = 0; i < 2; ++i) { // the same gain as the circuit at 0 Hz and at half the sample rate
        const double pole = std::exp(-2 * pi * corners[i] / hz), top = 1 / std::sqrt(1 + std::pow(hz / 2 / corners[i], 2));
        const double sum = 1 - pole, difference = (1 + pole) * top;
        rc[i] = {(sum + difference) / 2, (sum - difference) / 2, -pole};
    }
    const double r = 10e3, c1 = 6.8e-9, c2 = 3.9e-9, corner = 1 / (2 * pi * r * std::sqrt(c1 * c2)), q = std::sqrt(c1 / c2) / 2;
    const double w = 2 * pi * corner / hz, damp = 1 / (2 * q); // Vicanek's matched design
    const double inside = std::sqrt(std::abs(1 - damp * damp)) * w;
    Two t;
    t.a1 = -2 * std::exp(-damp * w) * (damp <= 1 ? std::cos(inside) : std::cosh(inside));
    t.a2 = std::exp(-2 * damp * w);
    const double f = corner / (hz / 2), atTop = (1 - t.a1 + t.a2) * f * f / std::sqrt((1 - f * f) * (1 - f * f) + f * f / (q * q)), atZero = 1 + t.a1 + t.a2;
    t.b0 = (atZero + atTop) / 2;
    t.b1 = atZero - t.b0;
    sallenKey = t;
    reset();
}

void Output::reset() {
    for (auto& r : ring) std::fill(r.begin(), r.end(), 0.f);
    sides = {};
    at = 0;
    still = 0;
    quiet = true;
}

void Output::step(double time, double left, double right) {
    const double whole = std::floor(time), part = (time - whole) * phases;
    const int phase = int(part);
    const float between = float(part - phase);
    const float *a = &kernel().values[size_t(phase) * taps], *b = a + taps;
    const int size = int(ring[0].size());
    int i = (at + int(whole)) % size;
    const float l = float(left), r = float(right);
    for (int k = 0; k < taps; ++k) {
        const float v = a[k] + between * (b[k] - a[k]);
        ring[0][size_t(i)] += v * l;
        ring[1][size_t(i)] += v * r;
        if (++i == size) i = 0;
    }
    sides[0].target += left;
    sides[1].target += right;
    still = std::min(still, -int(whole));
    quiet = false;
}

void Output::read(float* left, float* right, int samples) {
    if (quiet) return;
    const int size = int(ring[0].size());
    const auto& one = rc[model == Model::A1200];
    float* const out[] = {left, right};
    int end = at;
    double most = 0;
    for (size_t s = 0; s < 2; ++s) {
        auto& x = sides[s];
        int i = at;
        if (still > taps) x.level = x.target; // every step is complete: drop what rounding has left
        for (int k = 0; k < samples; ++k) {
            x.level += ring[s][size_t(i)];
            ring[s][size_t(i)] = 0;
            if (++i == size) i = 0;
            double v = x.level;
            if (model != Model::Direct) {
                const double before = x.low;       // transposed, one value of state
                const double y = one.b0 * v + before;
                x.low = one.b1 * v - one.a1 * y;
                v = y;
            }
            const double f = sallenKey.b0 * v + x.led1; // runs all the time, so switching it on is smooth
            x.led1 = sallenKey.b1 * v - sallenKey.a1 * f + x.led2;
            x.led2 = -sallenKey.a2 * f;
            if (led) v = f;
            x.high += highBy * (v - x.high);
            v -= x.high;
            out[s][k] += float(v);
            if (k >= samples - 64) most = std::max(most, std::abs(v));
        }
        end = i;
    }
    at = end;
    still += samples;
    if (still > taps && most < 1e-6 && std::abs(sides[0].target) < 1e-9 && std::abs(sides[1].target) < 1e-9) reset();
}

void Paula::reset() {
    for (auto& p : ports) p = {};
    now = 0;
}

void Paula::emit(Port& p, double time) {
    const double x = p.attach ? 0 : p.level * p.volume * (1 / (128. * maxVolume)); // a modulator is not heard
    const double l = x * p.left, r = x * p.right;
    if (l == p.outLeft && r == p.outRight) return;
    output->step(time, l - p.outLeft, r - p.outRight);
    p.outLeft = l;
    p.outRight = r;
}

bool Paula::enter(Port& p, const Sample& s, uint32_t from) {
    p.sample = &s;
    p.following = nullptr;
    p.data = nullptr;
    if (from < s.data.size()) {
        p.position = from;
        p.end = uint32_t(s.data.size());
    } else if (s.loopLength) { // as ProTracker does when a start lies behind the end
        p.position = s.loopStart;
        p.end = s.loopStart + s.loopLength;
    } else {
        return false;
    }
    p.data = s.data.data();
    return true;
}

void Paula::start(int voice, const Sample& s, uint32_t from) {
    auto& p = ports[size_t(voice)];
    p.level = enter(p, s, from) ? p.data[p.position] : 0;
    p.due = now + p.period * output->rate() / clock;
    if (p.data && p.attach) modulate(voice, now);
    emit(p, now);
}
void Paula::next(int voice, const Sample& s) {
    auto& p = ports[size_t(voice)];
    if (p.data) p.following = p.sample == &s ? nullptr : &s;
    else start(voice, s, 0);
}
void Paula::swap(int voice, const Sample& s) {
    auto& p = ports[size_t(voice)];
    if (!p.data) { start(voice, s, 0); return; }
    if (!enter(p, s, s.data.empty() ? 0 : p.position % uint32_t(s.data.size()))) { p.level = 0; emit(p, now); }
}
void Paula::stop(int voice) {
    auto& p = ports[size_t(voice)];
    p.data = nullptr;
    p.sample = p.following = nullptr;
    p.level = 0;
    emit(p, now);
}
void Paula::setPeriod(int voice, double clocks) { ports[size_t(voice)].period = std::max(clocks, 16.); }
void Paula::setVolume(int voice, int volume) {
    auto& p = ports[size_t(voice)];
    p.volume = std::clamp(volume, 0, maxVolume);
    emit(p, now);
}
void Paula::setGains(int voice, double left, double right) {
    auto& p = ports[size_t(voice)];
    p.left = left;
    p.right = right;
    emit(p, now);
}
void Paula::setAttach(int voice, int bits) {
    auto& p = ports[size_t(voice)];
    if (p.attach == bits) return;
    p.attach = bits;
    emit(p, now);
}
bool Paula::uses(const Sample& s) const {
    return std::any_of(ports.begin(), ports.end(), [&](const Port& p) { return p.data && (p.sample == &s || p.following == &s); });
}

// A modulator sends its 16-bit words to the voice after it instead of sounding. With both bits set they take turns.
void Paula::modulate(int voice, double time) {
    auto& p = ports[size_t(voice)];
    if (p.position & 1 || voice + 1 >= voices || p.position + 1 >= p.end) return;
    const int word = uint8_t(p.data[p.position]) << 8 | uint8_t(p.data[p.position + 1]);
    auto& target = ports[size_t(voice + 1)];
    const bool toPeriod = p.attach == 2 || (p.attach == 3 && p.position & 2);
    if (toPeriod) target.period = word ? std::max(word, 16) : 65536;
    else { target.volume = word & 64 ? 64 : word & 63; emit(target, time); }
}

void Paula::advance(int voice) {
    auto& p = ports[size_t(voice)];
    if (++p.position >= p.end) {
        if (p.following) {
            const auto& s = *p.following;
            enter(p, s, 0);
        } else if (p.sample->loopLength) {
            p.position = p.sample->loopStart;
            p.end = p.sample->loopStart + p.sample->loopLength;
        } else {
            p.data = nullptr;
        }
    }
    p.level = p.data ? p.data[p.position] : 0;
    if (p.data && p.attach) modulate(voice, p.due);
    emit(p, p.due);
    p.due += p.period * output->rate() / clock;
}

void Paula::run(double samples) {
    if (std::any_of(ports.begin(), ports.end(), [](const Port& p) { return p.data && p.attach; })) {
        for (;;) { // one voice moves another, so they go in the order of time
            int first = -1;
            for (int v = 0; v < voices; ++v)
                if (ports[size_t(v)].data && ports[size_t(v)].due < samples && (first < 0 || ports[size_t(v)].due < ports[size_t(first)].due)) first = v;
            if (first < 0) break;
            advance(first);
        }
    } else {
        for (int v = 0; v < voices; ++v)
            while (ports[size_t(v)].data && ports[size_t(v)].due < samples) advance(v);
    }
    now = samples;
}
void Paula::rewind(double samples) {
    now -= samples;
    for (auto& p : ports) p.due -= samples;
}
}
