#include "arcade/board.h"
#include "arcade/chips.h"
#include <algorithm>
#include <cmath>

namespace ar {
// --- one chip on its way -----------------------------------------------------------------------------

class Line {
public:
    Line(const Recording& r, const Part& p) : tune(&r), part(&p) {
        chip = Chip::of(p);
        const auto k = p.kind;
        samples = k == Kind::SegaPcm || k == Kind::Upd7759 || k == Kind::Okim6258 || k == Kind::Okim6295 || k == Kind::K054539 || k == Kind::C140 || k == Kind::C219 || k == Kind::K053260 || k == Kind::Ga20 || k == Kind::Pwm || isRow(k);
        voices = Reader::of(r, p);
        gain = float(r.gain * p.volume * .5 / 32768);
        if (chip->rate < 100) chip->rate = tickRate;
    }

    void seek(uint32_t tick) {
        chip->reset();
        for (auto& h : history) std::fill(h.begin(), h.end(), 0.f);
        made.clear();
        begun = false;
        taken = 0;
        phase = 0;
        next = 0;
        now = 0;
        loud = 0;
        for (auto& s : running) s.of = nullptr;
        voices = Reader::of(*tune, *part);
        told = 0;
        // An FM voice comes to its level soon. A sample that has begun long ago has to end before we listen.
        const double from = std::max(0., tick - (samples ? 2.5 : .6) * tickRate);
        // Keys that are down by then are struck again. Of those, only the last word counts.
        std::array<Write, 32> last{};
        const auto keyed = [&](const Write& w) {
            if (w.what != Write::Register) return -1;
            switch (part->kind) {
            case Kind::Ym2151: return w.reg == 8 ? w.value & 7 : -1;
            case Kind::Ym2612: case Kind::Ym2610: case Kind::Ym2608: case Kind::Ym2203: return w.reg == 0x28 ? w.value & 7 : w.reg == 0x100 && part->kind == Kind::Ym2610 ? 8 : -1;
            default: return -1;
            }
        };
        for (; next < part->writes.size() && part->writes[next].time < from; ++next) {
            const auto& w = part->writes[next];
            if (const int k = keyed(w); k >= 0) { last[size_t(k)] = w; voices->write(w.reg, w.value); } else carry(w, true);
        }
        for (size_t k = 0; k < 8; ++k) if (last[k].value & 0xf8) chip->write(last[k].reg, last[k].value);
        now = from;
        chip->at(from / tickRate);
        for (auto& s : running) s.catchUp(now);
        while (now < tick) advance();
        loud = 0;
    }

    // Goes on in a longer recording that begins like this one
    void move(const Recording& r, const Part& p) {
        for (auto& s : running) if (s.of) s.of = &p.streams[size_t(s.of - part->streams.data())];
        tune = &r;
        part = &p;
        chip->follow(p);
    }

    void render(float* left, float* right, int count, double rate) {
        makeFilter(rate);
        for (int i = 0; i < count; ++i) {
            for (phase += chip->rate / rate; phase >= 1; --phase) advance();
            const double at = phase * phases;
            const auto p = size_t(at);
            const float mix = float(at - double(p));
            const float *a = &filter[p * taps], *b = a + taps, *l = &history[0][head], *r = &history[1][head];
            float sl = 0, sr = 0;
            for (size_t t = 0; t < taps; ++t) { const float k = a[t] + (b[t] - a[t]) * mix; sl += k * l[t]; sr += k * r[t]; }
            if (part->side <= 0) left[i] += sl;
            if (part->side >= 0) right[i] += sr;
        }
        loud *= float(std::exp(-count / (.08 * rate)));
    }

    void advance() { // the next sample of the chip, into `history`
        if (taken == made.size()) {
            made.clear();
            taken = 0;
            for (; next < part->writes.size() && part->writes[next].time <= now; ++next) carry(part->writes[next], false);
            for (auto& s : running) while (s.of && s.at <= now) feed(s);
            clock();
        }
        const auto& one = made[taken++];
        head = (head + taps - 1) % taps;
        for (size_t s = 0; s < 2; ++s) {
            history[s][head] = history[s][head + taps] = one[s];
            loud = std::max(loud, std::abs(one[s]));
        }
    }
    double seconds() const { return now / tickRate; }
    const std::array<float, 2> latest() const { return {history[0][head], history[1][head]}; }

    const Recording* tune;
    const Part* part;
    std::unique_ptr<Chip> chip;
    std::unique_ptr<Reader> voices;
    double told = 0;                    // seconds, up to where the voices know the time
    bool samples = false;               // it plays samples and nothing else
    float loud = 0;                     // of late

private:
    struct Running { // a stream
        const Stream* of = nullptr;
        double at = 0;                  // ticks, of the next byte
        uint32_t done = 0;
        void catchUp(double tick) {
            if (!of || at >= tick || of->rate <= 0) return;
            const auto n = uint64_t((tick - at) * of->rate / tickRate) + 1;
            at += double(n) * tickRate / of->rate;
            const uint64_t all = done + n;
            if (of->loop && of->count) done = uint32_t(all % of->count); else if (all >= of->count) of = nullptr; else done = uint32_t(all);
        }
    };
    std::vector<Running> running;
    uint16_t chosen = 0;                // the last word to register 0
    size_t next = 0;
    double now = 0;                     // ticks
    float gain = 1;
    std::vector<std::array<float, 2>> made; // usually one; more when a key is struck twice in a moment
    size_t taken = 0;
    std::array<float, 2> was{}, charge{};
    bool begun = false;

    void clock() {
        int32_t left = 0, right = 0;
        chip->sample(left, right);
        // Between a chip and the socket stands a capacitor, which lets nothing through that stays the same.
        const std::array<float, 2> in{float(left) * gain, float(right) * gain};
        if (!begun) { was = in; charge = {}; begun = true; }
        const auto keep = float(1 - 2 * 3.14159265 * 8 / chip->rate);
        for (size_t s = 0; s < 2; ++s) { charge[s] = charge[s] * keep + in[s] - was[s]; was[s] = in[s]; }
        made.push_back(charge);
        now += tickRate / chip->rate;
    }
    void carry(const Write& w, bool quick) {
        switch (w.what) {
        case Write::Register:
            if (!quick) for (int n = chip->mustRun(w.reg, w.value); n > 0; --n) clock(); // waits in `made`, so that the time stays right
            chip->due = (w.time + w.fine / 256.) / tickRate;
            chip->write(w.reg, w.value);
            if (!w.reg) chosen = w.value;
            voices->pass(w.time / tickRate - told);
            told = w.time / tickRate;
            voices->write(w.reg, w.value);
            break;
        case Write::Memory: chip->load(part->memory[w.reg]); voices->load(part->memory[w.reg]); break;
        case Write::Stream: {
            const auto& s = part->streams[w.reg];
            auto it = std::find_if(running.begin(), running.end(), [&](const Running& r) { return r.of && r.of->id == s.id; });
            if (it != running.end()) it->of = nullptr;
            if (s.stop || !s.count || s.rate <= 0) break;
            it = std::find_if(running.begin(), running.end(), [](const Running& r) { return !r.of; });
            if (it == running.end()) { running.emplace_back(); it = running.end() - 1; }
            *it = {&s, double(w.time), 0};
            break;
        }
        }
    }
    void feed(Running& r) {
        const auto& s = *r.of;
        const auto& bank = tune->banks[s.bank];
        const size_t at = s.from + size_t(s.backward ? s.count - 1 - r.done : r.done) * s.step;
        if (at < bank.size()) {
            const auto low = uint8_t(s.reg);
            if (isRow(part->kind)) {
                if (at + 1 < bank.size()) chip->write(0, uint16_t(bank[at] | bank[at + 1] << 8));
            } else if (part->kind == Kind::Pwm) { // 12 bits in two bytes, the low one first
                if (at + 1 < bank.size()) chip->write(uint16_t(s.reg & 15), uint16_t((bank[at] | bank[at + 1] << 8) & 0xfff));
            } else if (part->kind == Kind::HuC6280) { // the voice is chosen first, and afterwards the one that was
                const auto to = uint8_t(s.reg >> 8);
                if (to != 0xff && to != chosen) { chip->write(0, to); voices->write(0, to); }
                chip->write(low & 15, bank[at]);
                voices->write(low & 15, bank[at]);
                if (to != 0xff && to != chosen) { chip->write(0, chosen); voices->write(0, chosen); }
            }
            else {
                const uint16_t reg = part->kind == Kind::Ym2612 ? s.reg : low;
                chip->write(reg, bank[at]);
                voices->write(reg, bank[at]);
            }
        }
        r.at += tickRate / s.rate;
        if (++r.done >= s.count) { if (s.loop) r.done = 0; else r.of = nullptr; }
    }

    // From the chip's rate to that of the sound card
    // The faster the chip, the longer the filter has to be: it always looks at the same time.
    static constexpr size_t phases = 128;
    size_t taps = 32;
    std::vector<float> filter;
    double filterFor = 0;
    std::array<std::vector<float>, 2> history{std::vector<float>(64), std::vector<float>(64)};
    size_t head = 0;
    double phase = 0;

    // Blackman-windowed sinc, a table of taps for each of the phases between two samples
    void makeFilter(double rate) {
        const double ratio = std::min(1., rate / chip->rate);
        if (filterFor == ratio) return;
        filterFor = ratio;
        const double cut = ratio * .92, pi = 3.14159265358979323846;
        const auto wanted = size_t(std::clamp(std::ceil(32 / ratio), 32., 512.));
        if (wanted != taps) {
            taps = wanted;
            head = 0;
            for (auto& h : history) h.assign(2 * taps, 0.f);
        }
        filter.assign(taps * (phases + 1), 0);
        for (size_t p = 0; p <= phases; ++p) {
            double sum = 0;
            for (size_t t = 0; t < taps; ++t) {
                const double half = double(taps) / 2, x = double(t) - half + double(p) / phases, w = (x + half) / double(taps);
                const double v = (std::abs(x) < 1e-9 ? cut : std::sin(pi * x * cut) / (pi * x)) * (w <= 0 || w >= 1 ? 0 : .42 - .5 * std::cos(2 * pi * w) + .08 * std::cos(4 * pi * w));
                filter[p * taps + t] = float(v);
                sum += v;
            }
            for (size_t t = 0; t < taps; ++t) filter[p * taps + t] /= float(sum);
        }
    }
};

// --- all of them ------------------------------------------------------------------------------------------

Board::Board() = default;
Board::~Board() = default;

void Board::open(const Recording* r) {
    lines.clear();
    tune = r;
    if (!r) return;
    for (const auto& p : r->parts) lines.push_back(std::make_unique<Line>(*r, p));
    passMutes();
    seek(0);
}
void Board::extend(const Recording* r, uint32_t tick) {
    bool same = tune && r && r->parts.size() >= lines.size();
    for (size_t i = 0; same && i < lines.size(); ++i) same = lines[i]->part->kind == r->parts[i].kind && lines[i]->part->clock == r->parts[i].clock;
    if (!same) { open(r); seek(tick); return; }
    for (size_t i = 0; i < lines.size(); ++i) lines[i]->move(*r, r->parts[i]);
    for (size_t i = lines.size(); i < r->parts.size(); ++i) { lines.push_back(std::make_unique<Line>(*r, r->parts[i])); lines.back()->seek(tick); }
    tune = r;
    passMutes();
}
void Board::seek(uint32_t tick) { for (auto& l : lines) l->seek(tick); }
void Board::render(float* left, float* right, int samples) { for (auto& l : lines) l->render(left, right, samples, rate); }

void Board::mute(int channel, bool on) {
    if (silent.size() <= size_t(channel)) silent.resize(size_t(channel) + 1);
    silent[size_t(channel)] = on;
    passMutes();
}
void Board::passMutes() {
    size_t channel = 0;
    for (auto& l : lines) {
        uint32_t mask = 0;
        for (int v = 0, n = l->voices->count(); v < n; ++v, ++channel) if (channel < silent.size() && silent[channel]) mask |= 1u << v;
        l->chip->mute(mask);
    }
}

int Board::count() const { int n = 0; for (const auto& l : lines) n += l->voices->count(); return n; }
Voice Board::voice(int channel) const {
    for (const auto& l : lines) {
        const int n = l->voices->count();
        if (channel >= n) { channel -= n; continue; }
        l->voices->pass(std::max(0., l->seconds() - l->told));
        l->told = std::max(l->told, l->seconds());
        auto v = l->voices->voice(channel);
        if (l->samples) {
            v.level = std::clamp((20 * std::log10(std::max(1e-4f, l->loud)) + 48) / 48, 0.f, 1.f);
            v.on = v.level > .05f;
        }
        if (v.shape == Voice::Fm || (v.shape == Voice::Noise && l->part->kind == Kind::Ym2151)) {
            v.level = 0;
            for (int op = 0; op < v.operators; ++op) {
                auto& o = v.op[size_t(op)];
                const double fallen = l->chip->fallen(channel, op);
                o.level = float(std::clamp(1 - ((fallen < 0 ? v.on ? 0 : 96 : fallen) + o.volume * .75) / 60, 0., 1.));
                if (isCarrier(v, op)) v.level = std::max(v.level, o.level);
            }
        }
        return v;
    }
    return {};
}

double evenGain(const Recording& r) {
    std::vector<std::unique_ptr<Line>> lines;
    for (const auto& p : r.parts) { lines.push_back(std::make_unique<Line>(r, p)); lines.back()->chip->rough = true; }
    // Listens here and there; the loudest place counts.
    const double all = r.length / tickRate, piece = .5;
    const int places = std::clamp(int(all / piece), 1, 20);
    double most = 0, peak = 0;
    for (int i = 0; i < places; ++i) {
        double sum = 0, high = 0;
        for (auto& l : lines) {
            l->seek(uint32_t(all * i / places * tickRate));
            double own = 0, top = 0;
            const int n = std::max(1, int(piece * l->chip->rate));
            for (int k = 0; k < n; ++k) {
                l->advance();
                const auto [a, b] = l->latest();
                own += a * a + b * b;
                top = std::max({top, double(std::abs(a)), double(std::abs(b))});
            }
            sum += own / 2 / n;
            high += top;
        }
        most = std::max(most, sum);
        peak = std::max(peak, high);
    }
    return most > 0 && r.gain > 0 ? std::clamp(std::min(.13 / std::sqrt(most), .7 / peak) * r.gain, .1, 8.) : 1;
}
}
