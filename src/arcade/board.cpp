#include "arcade/board.h"
#include "ymfm/ymfm_opm.h"
#include "ymfm/ymfm_fm.ipp" // its templates, for a mask of voices
#include <algorithm>
#include <cmath>
extern "C" {
#include "mame-chips/emu/cores/c140.h"
#include "mame-chips/emu/cores/c219.h"
#include "mame-chips/emu/cores/iremga20.h"
#include "mame-chips/emu/cores/k053260.h"
#include "mame-chips/emu/cores/k054539.h"
#include "mame-chips/emu/cores/okim6258.h"
#include "mame-chips/emu/cores/okim6295.h"
#include "mame-chips/emu/cores/segapcm.h"
#include "mame-chips/emu/cores/upd7759.h"
}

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

// --- the chips -----------------------------------------------------------------------------------

namespace {
class Chip {
public:
    virtual ~Chip() = default;
    virtual void reset() = 0;
    virtual void write(uint16_t reg, uint8_t value) = 0;
    virtual void load(const Memory&) {}
    virtual void sample(int32_t& left, int32_t& right) = 0;
    virtual void mute(uint32_t voices) = 0;
    virtual bool mustRun(uint16_t, uint8_t) { return false; } // before this write, or an earlier one is lost
    double rate = 0;                    // may change while it plays
};

class Opm final : public Chip, Own, public ymfm::ym2151 {
public:
    explicit Opm(double clock) : ym2151(link) { rate = clock / 64; }
    void reset() override { ym2151::reset(); regs.fill(0); keys.fill(0); depth.fill(0); pressed = 0; }
    void write(uint16_t reg, uint8_t value) override {
        if (reg == 8) { keys[value & 7] = value >> 3 & 15; pressed |= uint8_t(1 << (value & 7)); }
        if (reg == 0x19) depth[value >> 7] = value & 127;
        regs[reg & 255] = value;
        write_address(uint8_t(reg));
        write_data(value);
    }
    // The chip looks at the keys once for each sample. A key let go and struck again in between would not be noticed.
    bool mustRun(uint16_t reg, uint8_t value) override { return reg == 8 && pressed >> (value & 7) & 1; }
    void sample(int32_t& left, int32_t& right) override {
        output_data out;
        m_fm.clock(fm_engine::ALL_CHANNELS);
        m_fm.output(out.clear(), 0, 32767, ~silent & 0xff);
        out.roundtrip_fp();
        left = out.data[0];
        right = out.data[1];
        pressed = 0;
    }
    void mute(uint32_t voices) override { silent = voices; }
    int attenuation(int voice, int op) const { return m_fm.debug_channel(uint32_t(voice))->debug_operator(uint32_t(op))->debug_eg_attenuation(); }
    std::array<uint8_t, 256> regs{};
    std::array<uint8_t, opmVoices> keys{};
    std::array<int, 2> depth{};
private:
    uint8_t pressed = 0;                // voices whose key has moved since the last sample
    uint32_t silent = 0;
};

// Any of MAME's
class Mame final : public Chip {
public:
    Mame(const Part& p) : kind(p.kind) {
        const DEV_DECL* all[] = {nullptr, &sndDev_SegaPCM, &sndDev_uPD7759, &sndDev_MSM6258, &sndDev_MSM6295, &sndDev_K054539, &sndDev_C140, &sndDev_C219, &sndDev_K053260, &sndDev_GA20};
        def = all[size_t(kind)]->cores[0];
        DEV_GEN_CFG plain{0, DEVRI_SRMODE_NATIVE, p.how[0], uint32_t(std::lround(p.clock)), 44100};
        SEGAPCM_CFG sega{plain, std::min<uint8_t>(p.how[0], 16), p.how[1]};
        MSM6258_CFG oki{plain, uint8_t(p.how[0] & 3), uint8_t(p.how[0] & 4 ? 4 : 3), uint8_t(p.how[0] & 8 ? 12 : 10)};
        const DEV_GEN_CFG* how = kind == Kind::SegaPcm ? &sega._genCfg : kind == Kind::Okim6258 ? &oki._genCfg : &plain;
        DEV_INFO info{};
        if (def->Start(how, &info)) return;
        chip = info.dataPtr->chipInf;
        loaded = kind == Kind::Upd7759 && p.how[0]; // Sega feeds it byte by byte, so it has no memory
        rate = info.sampleRate;
        for (const auto* f = def->rwFuncs; f && f->funcPtr; ++f) {
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A8D8) write8 = reinterpret_cast<DEVFUNC_WRITE_A8D8>(f->funcPtr);
            if (f->funcType == (RWF_REGISTER | RWF_WRITE) && f->rwType == DEVRW_A16D8) write16 = reinterpret_cast<DEVFUNC_WRITE_A16D8>(f->funcPtr);
            if (f->funcType == (RWF_MEMORY | RWF_WRITE) && f->rwType == DEVRW_MEMSIZE) resize = reinterpret_cast<DEVFUNC_WRITE_MEMSIZE>(f->funcPtr);
            if (f->funcType == (RWF_MEMORY | RWF_WRITE) && f->rwType == DEVRW_BLOCK) fill = reinterpret_cast<DEVFUNC_WRITE_BLOCK>(f->funcPtr);
        }
        // The chips keep pointers into their memory, so it gets its size once and for all, enough for every block of the file.
        for (const auto& m : p.memory) size = std::max(size, m.size);
        if (size && resize) { uint32_t whole = 1u << 12; while (whole < size) whole <<= 1; size = whole; resize(chip, size); }
        if (def->SetSRateChgCB) def->SetSRateChgCB(chip, [](void* me, uint32_t hz) { if (hz) static_cast<Mame*>(me)->rate = hz; }, this);
    }
    ~Mame() override { if (chip) def->Stop(chip); }
    void reset() override { if (chip) def->Reset(chip); }
    void write(uint16_t reg, uint8_t value) override {
        static constexpr uint16_t registers[] = {0, 0x800, 4, 0x10, 0x10, 0x230, 0x200, 0x200, 0x30, 0x20}; // by kind
        if (!chip || reg >= registers[size_t(kind)]) return;
        if (write16) write16(chip, reg, value); else if (write8) write8(chip, uint8_t(reg), value);
    }
    void load(const Memory& m) override {
        if (!chip || !resize || !fill || !size) return;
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
    void mute(uint32_t voices) override { if (chip && def->SetMuteMask) def->SetMuteMask(chip, voices); }

private:
    Kind kind;
    const DEV_DEF* def = nullptr;
    void* chip = nullptr;
    bool loaded = false;
    uint32_t size = 0;
    DEVFUNC_WRITE_A8D8 write8 = nullptr;
    DEVFUNC_WRITE_A16D8 write16 = nullptr;
    DEVFUNC_WRITE_MEMSIZE resize = nullptr;
    DEVFUNC_WRITE_BLOCK fill = nullptr;
};
}

// --- one chip on its way -----------------------------------------------------------------------------

class Line {
public:
    Line(const Recording& r, const Part& p) : tune(r), part(p) {
        if (p.kind == Kind::Ym2151) { auto o = std::make_unique<Opm>(p.clock); opm = o.get(); chip = std::move(o); }
        else chip = std::make_unique<Mame>(p);
        gain = float(r.gain * p.volume * .5 / 32768);
        if (chip->rate < 100) chip->rate = tickRate;
    }

    void seek(uint32_t tick) {
        chip->reset();
        for (auto& h : history) h.fill(0);
        made.clear();
        taken = 0;
        phase = 0;
        next = 0;
        now = 0;
        loud = 0;
        for (auto& s : running) s.of = nullptr;
        // An FM voice comes to its level soon. A sample that has begun long ago has to end before we listen.
        const double from = std::max(0., tick - (opm ? .6 : 2.5) * tickRate);
        std::array<Write, opmVoices> last{};
        for (; next < part.writes.size() && part.writes[next].time < from; ++next) {
            const auto& w = part.writes[next];
            if (opm && w.reg == 8) last[w.value & 7] = w; // keys that are down are struck again
            else carry(w, true);
        }
        for (const auto& w : last) if (w.value & 0x78) chip->write(w.reg, w.value);
        now = from;
        for (auto& s : running) s.catchUp(now);
        while (now < tick) advance();
        loud = 0;
    }

    void render(float* left, float* right, int samples, double rate) {
        for (int i = 0; i < samples; ++i) {
            for (phase += chip->rate / rate; phase >= 1; --phase) advance();
            makeFilter(rate);
            const double at = phase * phases;
            const int p = int(at);
            const float mix = float(at - p);
            const float *a = &filter[size_t(p * taps)], *b = a + taps, *l = &history[0][size_t(head)], *r = &history[1][size_t(head)];
            float sl = 0, sr = 0;
            for (int t = 0; t < taps; ++t) { const float k = a[t] + (b[t] - a[t]) * mix; sl += k * l[t]; sr += k * r[t]; }
            left[i] += sl;
            right[i] += sr;
        }
        loud *= float(std::exp(-samples / (.08 * rate)));
    }

    void advance() { // the next sample of the chip, into `history`
        if (taken == made.size()) {
            made.clear();
            taken = 0;
            for (; next < part.writes.size() && part.writes[next].time <= now; ++next) carry(part.writes[next], false);
            for (auto& s : running) while (s.of && s.at <= now) feed(s);
            clock();
        }
        const auto& one = made[taken++];
        head = (head + taps - 1) % taps;
        for (size_t s = 0; s < 2; ++s) {
            history[s][size_t(head)] = history[s][size_t(head + taps)] = one[s];
            loud = std::max(loud, std::abs(one[s]));
        }
    }
    const std::array<float, 2> latest() const { return {history[0][size_t(head)], history[1][size_t(head)]}; }

    const Recording& tune;
    const Part& part;
    std::unique_ptr<Chip> chip;
    Opm* opm = nullptr;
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
    size_t next = 0;
    double now = 0;                     // ticks
    float gain = 1;
    std::vector<std::array<float, 2>> made; // usually one; more when a key is struck twice in a moment
    size_t taken = 0;

    void clock() {
        int32_t left = 0, right = 0;
        chip->sample(left, right);
        made.push_back({float(left) * gain, float(right) * gain});
        now += tickRate / chip->rate;
    }
    void carry(const Write& w, bool quick) {
        switch (w.what) {
        case Write::Register:
            if (!quick && chip->mustRun(w.reg, w.value)) clock(); // waits in `made`, so that the time stays right
            chip->write(w.reg, w.value);
            break;
        case Write::Memory: chip->load(part.memory[w.reg]); break;
        case Write::Stream: {
            const auto& s = part.streams[w.reg];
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
        const auto& bank = tune.banks[s.bank];
        const size_t at = s.from + size_t(s.backward ? s.count - 1 - r.done : r.done) * s.step;
        if (at < bank.size()) chip->write(s.reg, bank[at]);
        r.at += tickRate / s.rate;
        if (++r.done >= s.count) { if (s.loop) r.done = 0; else r.of = nullptr; }
    }

    // From the chip's rate to that of the sound card
    static constexpr int taps = 32, phases = 256;
    std::vector<float> filter;
    double filterFor = 0;
    std::array<std::array<float, 2 * taps>, 2> history{};
    int head = 0;
    double phase = 0;

    // Blackman-windowed sinc, a table of taps for each of the phases between two samples
    void makeFilter(double rate) {
        const double ratio = std::min(1., rate / chip->rate);
        if (filterFor == ratio) return;
        filterFor = ratio;
        const double cut = ratio * .92, pi = 3.14159265358979323846;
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
        const int n = l->opm ? opmVoices : 1;
        for (int v = 0; v < n; ++v, ++channel) if (channel < silent.size() && silent[channel]) mask |= l->opm ? 1u << v : ~0u;
        l->chip->mute(mask);
    }
}

const Line* Board::opm(int chip) const { return size_t(chip) < lines.size() && lines[size_t(chip)]->opm ? lines[size_t(chip)].get() : nullptr; }
const std::array<uint8_t, 256>& Board::registers(int chip) const {
    static const std::array<uint8_t, 256> none{};
    const auto* l = opm(chip);
    return l ? l->opm->regs : none;
}
bool Board::keyed(int chip, int voice) const { const auto* l = opm(chip); return l && l->opm->keys[size_t(voice)]; }
int Board::vibrato() const { const auto* l = opm(0); return l ? l->opm->depth[1] : 0; }
int Board::tremolo() const { const auto* l = opm(0); return l ? l->opm->depth[0] : 0; }
float Board::level(int chip, int voice, int op) const {
    const auto* l = opm(chip);
    if (!l) return 0;
    const int total = l->opm->attenuation(voice, op) + (l->opm->regs[size_t(operatorRegister(0x60, op, voice))] & 127) * 8;
    return std::clamp(1 - float(total) / 640, 0.f, 1.f); // 60 dB
}
float Board::loudness(int part) const {
    if (size_t(part) >= lines.size()) return 0;
    return std::clamp((20 * std::log10(std::max(1e-4f, lines[size_t(part)]->loud)) + 48) / 48, 0.f, 1.f);
}

double evenGain(const Recording& r) {
    std::vector<std::unique_ptr<Line>> lines;
    for (const auto& p : r.parts) lines.push_back(std::make_unique<Line>(r, p));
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
