#include "tune.h"
#include "sidemu.h"
#include "sidplayfp/SidConfig.h"
#include "sidplayfp/SidTune.h"
#include "sidplayfp/SidTuneInfo.h"
#include "sidplayfp/sidbuilder.h"
#include "sidplayfp/sidplayfp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>

namespace sr {
namespace {
using libsidplayfp::event_clock_t;
using libsidplayfp::EVENT_CLOCK_PHI1;

// --- capture --------------------------------------------------------------------------

// Stands in for the SID chip. It notes every register write with its cycle. Some tunes read the chip back, as a random
// number or a modulation source. Only then its digital half has to run, and it catches up with all that happened.
class CaptureSid final : public libsidplayfp::sidemu {
public:
    CaptureSid(sidbuilder* builder, int chip, std::vector<SidWrite>& log) : sidemu(builder), chip(chip), log(log) { reset(0); }

    void reset(uint8_t volume) override {
        m_accessClk = 0;
        pending = waiting = 0;
        queue.clear();
        sid.reset(volume);
        // The machine sets the volume at reset. Without it a replay would thump when the tune sets it again.
        if (volume) log.push_back({0, uint8_t(chip), 0x18, volume});
    }
    void clock() override {
        const event_clock_t cycles = eventScheduler->getTime(EVENT_CLOCK_PHI1) - m_accessClk;
        m_accessClk += cycles;
        pending += cycles;
    }
    uint8_t read(uint_least8_t addr) override {
        clock();
        catchUp();
        return sid.read(addr);
    }
    void model(SidConfig::sid_model_t m, bool) override { is8580 = m == SidConfig::MOS8580; }
    bool is8580 = false;
    event_clock_t now() { return eventScheduler->getTime(EVENT_CLOCK_PHI1); }

protected:
    void write(uint_least8_t addr, uint8_t data) override {
        clock();
        queue.push_back({pending, uint8_t(addr), data}); // every write counts: reading a write-only register returns the last byte on the bus
        waiting += pending;
        pending = 0;
        if (addr < registerCount) log.push_back({uint32_t(now()), uint8_t(chip), uint8_t(addr), data});
    }

private:
    void run(event_clock_t cycles) {
        for (; cycles > 0; cycles -= 1000000) sid.run(unsigned(std::min<event_clock_t>(cycles, 1000000)));
    }
    void catchUp() {
        constexpr event_clock_t longest = 10000000; // what came before the last ten seconds no longer matters
        for (const auto& w : queue) {
            if (waiting < longest) run(w.before);
            waiting -= w.before;
            sid.write(w.reg, w.value);
        }
        queue.clear();
        waiting = 0;
        run(std::min(pending, longest));
        pending = 0;
    }
    struct Waiting { event_clock_t before; uint8_t reg, value; };
    std::vector<Waiting> queue;
    event_clock_t waiting = 0; // cycles before the writes in the queue
    const int chip;
    std::vector<SidWrite>& log;
    Readback sid;
    event_clock_t pending = 0;
};

class CaptureBuilder final : public sidbuilder {
public:
    explicit CaptureBuilder(std::vector<SidWrite>& log) : sidbuilder("ChipPlayer capture"), log(log) {}
    ~CaptureBuilder() override { remove(); }
    std::vector<CaptureSid*> chips;

protected:
    libsidplayfp::sidemu* create() override {
        // The player sets its chips up again for each configuration, always in order.
        if (sidobjs.empty()) chips.clear();
        chips.push_back(new CaptureSid(this, int(chips.size()), log));
        return chips.back();
    }
    const char* getCredits() const override { return ""; }

private:
    std::vector<SidWrite>& log;
};

// --- ticks ----------------------------------------------------------------------------

double medianOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// Groups the writes into calls of the play routine and records the registers after each call.
void buildFrames(TuneAnalysis& t, double nominal, bool ownInterrupts) {
    const auto& all = t.recording.writes;
    // Registers that carry samples are written far more often than any play routine would. They say nothing about its timing.
    std::array<size_t, 32> writes{};
    for (const auto& w : all) ++writes[w.reg];
    auto& dense = t.dense;
    for (size_t r = 0; r < dense.size(); ++r) dense[r] = double(writes[r]) > double(t.recording.cycles) / nominal * 12 * t.info.chips;
    const bool digi = dense[0x18];

    const double gap = ownInterrupts ? 1000 : std::max(600., nominal * .2);
    std::vector<double> starts;
    double last = -1e9;
    for (const auto& w : all) {
        if (dense[w.reg]) continue;
        if (w.cycle - last > gap) starts.push_back(w.cycle);
        last = w.cycle;
    }
    std::vector<double> intervals;
    for (size_t i = 1; i < starts.size(); ++i) intervals.push_back(starts[i] - starts[i - 1]);
    double period = nominal;
    if (intervals.size() > 8) {
        const double median = medianOf(intervals);
        double sum = 0;
        int n = 0;
        for (double d : intervals)
            if (d < median * 1.5 && d > median * .5) { sum += d; ++n; }
        if (n) period = sum / n;
        // Play routines are called once or several times per frame; the measurement only has to find out which.
        const double calls = nominal / period;
        if (calls < 1.08) period = nominal;
        else if (std::abs(calls - std::round(calls)) < .08 * calls) period = nominal / std::round(calls);
    }
    t.info.playRate = t.recording.config.clock() / period;

    t.frames.assign(size_t(t.info.chips), {});
    t.tickCycles.clear();
    std::vector<Frame> state(size_t(t.info.chips));
    const auto flush = [&](int copies) {
        for (size_t c = 0; c < state.size(); ++c) {
            for (int i = 0; i < copies; ++i) {
                t.frames[c].push_back(state[c]);
                for (auto& v : state[c].voice) v.trigger = false;
            }
        }
    };
    size_t burst = 0;
    for (const auto& w : all) {
        if (w.chip >= state.size()) continue;
        while (burst + 1 < starts.size() && w.cycle >= starts[burst + 1]) {
            const int ticks = int(std::lround((starts[burst + 1] - starts[burst]) / period));
            const int copies = std::clamp(ticks, 1, 2000);
            flush(copies);
            for (int i = 0; i < copies; ++i) t.tickCycles.push_back(uint32_t(starts[burst] + (starts[burst + 1] - starts[burst]) * i / copies));
            ++burst;
        }
        auto& s = state[w.chip];
        if (w.reg < 21) {
            auto& v = s.voice[w.reg / 7];
            switch (w.reg % 7) {
            case 0: v.freq = uint16_t((v.freq & 0xff00) | w.value); break;
            case 1: v.freq = uint16_t((v.freq & 0xff) | w.value << 8); break;
            case 2: v.pulse = uint16_t((v.pulse & 0xf00) | w.value); break;
            case 3: v.pulse = uint16_t((v.pulse & 0xff) | (w.value & 15) << 8); break;
            case 4:
                if ((w.value & Gate) && !(v.control & Gate)) v.trigger = true;
                if (!(w.value & Gate)) v.trigger = false;
                v.control = w.value;
                break;
            case 5: v.ad = w.value; break;
            case 6: v.sr = w.value; break;
            }
        } else if (w.reg == 0x15) s.cutoff = uint16_t((s.cutoff & 0x7f8) | (w.value & 7));
        else if (w.reg == 0x16) s.cutoff = uint16_t((s.cutoff & 7) | w.value << 3);
        else if (w.reg == 0x17) s.routing = w.value;
        else if (w.reg == 0x18) s.volume = digi ? uint8_t((w.value & 0xf0) | 15) : w.value;
    }
    flush(1);
    t.tickCycles.push_back(starts.empty() ? 0 : uint32_t(starts[burst]));
}

std::string latin1ToUtf8(const char* text) {
    std::string out;
    for (; text && *text; ++text) {
        const auto c = static_cast<unsigned char>(*text);
        if (c < 32) continue;
        if (c < 128) out += char(c);
        else { out += char(0xc0 | c >> 6); out += char(0x80 | (c & 63)); }
    }
    return out;
}
}

bool analyseTune(const std::vector<uint8_t>& file, int song, double seconds, TuneAnalysis& out, Progress* progress, double every, const std::function<void(TuneAnalysis&&)>& partial) {
    out = {};
    if (file.empty() || file.size() > maxTuneSize) {
        out.error = "This is not a SID tune.";
        return false;
    }
    SidTune tune(file.data(), uint_least32_t(file.size()));
    if (!tune.getStatus()) {
        out.error = tune.statusString();
        return false;
    }
    tune.selectSong(unsigned(std::max(0, song)));
    const auto* info = tune.getInfo();
    auto& i = out.info;
    const auto text = [&](unsigned n) { return info->numberOfInfoStrings() > n ? latin1ToUtf8(info->infoString(n)) : std::string(); };
    i.title = text(0); i.author = text(1); i.released = text(2);
    if (i.title.empty()) i.title = "Untitled";
    if (i.author.empty()) i.author = "Unknown";
    i.songs = int(info->songs());
    i.song = int(info->currentSong());

    std::vector<SidWrite> log;
    CaptureBuilder builder(log);
    {
        sidplayfp player;
        SidConfig config;
        config.sidEmulation = &builder;
        config.defaultC64Model = SidConfig::PAL;
        config.defaultSidModel = SidConfig::MOS6581;
        config.powerOnDelay = 0; // the same result every time
        config.samplingMethod = SidConfig::INTERPOLATE;
        if (!player.config(config) || !player.load(&tune)) {
            out.error = player.error();
            return false;
        }
        if (builder.chips.empty()) {
            out.error = "The tune does not use a SID chip.";
            return false;
        }
        i.chips = std::min(3, int(builder.chips.size()));
        i.is8580 = builder.chips[0]->is8580;
        i.ntsc = info->clockSpeed() == SidTuneInfo::CLOCK_NTSC;
        auto& r = out.recording;
        r.config.is8580 = i.is8580;
        r.config.ntsc = i.ntsc;
        r.chips = i.chips;

        // Cycle 0 is power-on, so a replay starts with the oscillators and envelopes in the same state.
        const size_t early = log.size();
        const auto origin = uint32_t(builder.chips[0]->now());
        const auto total = uint32_t(seconds * r.config.clock());
        r.start = r.cycles = origin;
        const double nominalFrame = i.ntsc ? 17095 : 19656;
        const bool ownInterrupts = info->playAddr() == 0;
        const auto finish = [&](TuneAnalysis& t) {
            double nominal = nominalFrame;
            if (!ownInterrupts && info->songSpeed() == SidTuneInfo::SPEED_CIA_1A) nominal = player.getCia1TimerA() + 1.;
            if (nominal < 200) nominal = nominalFrame;
            buildFrames(t, nominal, ownInterrupts);
        };
        double due = every;
        size_t seen = log.size();
        uint32_t quietSince = 0;
        for (uint32_t done = 0; done < total; done = r.cycles - origin) {
            if (progress) {
                if (progress->cancel) { out.error = "Cancelled."; return false; }
                progress->done = float(done) / float(total);
            }
            if (player.play(20000) < 0) {
                if (log.size() > early) break; // the program crashed, but what it played so far is good
                out.error = player.error();
                return false;
            }
            const auto now = uint32_t(builder.chips[0]->now());
            if (now <= r.cycles) break;
            r.cycles = now;
            if (partial && every > 0 && log.size() > early + 4 && (now - origin) / r.config.clock() >= due) {
                due += every;
                TuneAnalysis t;
                t.info = i;
                t.recording = r;
                t.recording.writes = log;
                finish(t);
                partial(std::move(t));
            }
            if (log.size() != seen) { seen = log.size(); quietSince = done; }
            else if (done - quietSince > 8 * uint32_t(r.config.clock())) { // it has ended
                out.ended = true;
                r.cycles = origin + quietSince + 2 * uint32_t(r.config.clock());
                break;
            }
        }
        r.writes = std::move(log);

        finish(out);
        player.load(nullptr);
    }
    if (progress) progress->done = 1;
    if (out.recording.writes.size() < 4) { out.error = "The tune runs, but plays nothing."; return false; }
    return true;
}
}
