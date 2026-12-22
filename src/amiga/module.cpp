#include "module.h"
#include "amiga.h"
#include "library.h"
#include "tracker.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>

namespace pr {
namespace {

double medianOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// --- ticks ----------------------------------------------------------------------------

// Groups the register writes into calls of the replayer.
void findTicks(ModuleAnalysis& t) {
    constexpr double frame = 70937; // clocks between two pictures of a PAL screen
    std::vector<double> starts;
    double last = -1e9;
    for (const auto& e : t.recording.events) {
        if (e.type != Event::Period && e.type != Event::Volume && e.type != Event::Start) continue; // the rest comes when the chip is ready
        if (e.cycle - last > frame * .2) starts.push_back(e.cycle);
        last = e.cycle;
    }
    std::vector<double> intervals;
    for (size_t i = 1; i < starts.size(); ++i) intervals.push_back(starts[i] - starts[i - 1]);
    double period = frame;
    if (intervals.size() > 8) {
        // Many calls change nothing, so the shortest common distance counts, not the middle one.
        auto sorted = intervals;
        std::sort(sorted.begin(), sorted.end());
        const double low = sorted[sorted.size() / 10], median = medianOf(intervals);
        const double guess = median > low * 1.7 ? low : median;
        double sum = 0;
        int n = 0;
        for (double d : intervals) if (d < guess * 1.4 && d > guess * .6) { sum += d; ++n; }
        if (n) period = sum / n;
        const double calls = frame / period;
        if (calls > .96) { if (std::abs(calls - std::round(calls)) < .04 * calls) period = frame / std::round(calls); }
        else {
            // Slower than the screen: either the replayer has a tempo of its own, or it rarely changes anything. In the
            // first case the distances are multiples of this one.
            const auto fit = [&](double p) {
                int good = 0;
                for (double d : intervals) good += std::abs(d / p - std::round(d / p)) < .04 * std::max(1., std::sqrt(d / p));
                return good / double(intervals.size());
            };
            if (period > 2.2 * frame || fit(frame) > fit(period) - .1) period = frame;
        }
    }
    t.info.rate = t.recording.clock() / period;
    t.ticks.clear();
    for (size_t i = 0; i < starts.size(); ++i) {
        const double end = i + 1 < starts.size() ? starts[i + 1] : double(t.recording.cycles);
        const int copies = std::clamp(int(std::lround((end - starts[i]) / period)), 1, 3000);
        for (int k = 0; k < copies; ++k) t.ticks.push_back(uint32_t(starts[i] + (end - starts[i]) * k / copies));
    }
    if (t.ticks.empty()) t.ticks.push_back(0);
    t.ticks.push_back(std::max(t.recording.cycles, t.ticks.back() + 1));
}

// What each channel was set to at the end of every tick
void findFrames(ModuleAnalysis& t) {
    const size_t count = t.ticks.size() - 1;
    t.frames.assign(size_t(t.recording.channels), std::vector<VoiceFrame>(count));
    std::vector<VoiceFrame> now(size_t(t.recording.channels));
    size_t next = 0;
    for (size_t i = 0; i < count; ++i) {
        for (; next < t.recording.events.size() && (t.recording.events[next].cycle < t.ticks[i + 1] || i + 1 == count); ++next) {
            const auto& e = t.recording.events[next];
            auto& f = now[e.channel];
            switch (e.type) {
            case Event::Start: f.sample = t.slots.ofEvent[next]; f.trigger = true; break;
            case Event::Next: case Event::Swap: if (t.slots.ofEvent[next] >= 0) f.sample = t.slots.ofEvent[next]; break;
            case Event::Stop: f.sample = -1; f.trigger = false; break;
            case Event::Period: f.period = e.value / 256.f; break;
            case Event::Volume: f.volume = uint8_t(e.value); break;
            default: break;
            }
        }
        for (size_t c = 0; c < now.size(); ++c) {
            t.frames[c][i] = now[c];
            now[c].trigger = false;
        }
    }
}

// Puts the names of a tracker's samples on what the replayer took from the chip memory.
void nameSlots(ModuleAnalysis& t, const TrackerRun& run) {
    for (auto& slot : t.slots.slots) {
        if (!slot.name.empty() || slot.data.size() < 32) continue;
        for (const auto& s : run.samples) {
            const size_t n = std::min(s.data.size(), slot.data.size()); // replayers clear the first word
            if (s.name.empty() || n < 32 || !std::equal(s.data.begin() + 2, s.data.begin() + std::ptrdiff_t(n), slot.data.begin() + 2)) continue;
            slot.name = s.name;
            break;
        }
    }
}

bool fromTracker(const ModuleFile& file, int song, double seconds, ModuleAnalysis& t, TrackerRun& run, Progress* progress) {
    if (!runTracker(file, song, seconds, run, progress)) { t.error = run.error; return false; }
    t.info.title = run.title;
    t.info.format = run.format;
    t.info.songs = run.songs;
    t.info.song = run.song;
    t.info.channels = run.channels;
    t.info.amiga = run.amiga;
    for (const auto& in : run.instruments) t.names.push_back(in.name);
    if (std::all_of(t.names.begin(), t.names.end(), [](const std::string& n) { return n.empty(); })) {
        t.names.clear();
        for (const auto& s : run.samples) t.names.push_back(s.name);
    }
    while (!t.names.empty() && t.names.back().empty()) t.names.pop_back();
    if (run.fm) t.info.remark = "instruments for an FM chip stay silent";
    std::vector<double> lengths;
    for (size_t i = 1; i < run.ticks.size(); ++i) lengths.push_back(double(run.ticks[i]) - run.ticks[i - 1]);
    t.info.rate = std::clamp(palClock / std::max(1., medianOf(lengths)), 20., 1000.);
    return true;
}

std::string extensionless(const std::string& name) { // without the part an archive added
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) return name;
    auto type = name.substr(dot + 1);
    std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    static const std::set<std::string> packers = {"gz", "zip", "lha", "lzh", "lzx", "xz", "bz2", "pp", "z", "arc"};
    return packers.count(type) ? name.substr(0, dot) : name;
}
}

bool analyseModule(ModuleFile& file, int song, double seconds, double trackerSeconds, ModuleAnalysis& t, Progress* progress) {
    t = {};
    if (file.data.empty() || file.data.size() > maxModuleSize) { t.error = "This is not a module."; return false; }
    const auto cancelled = [&] { if (progress && progress->cancel) { t.error = "Cancelled."; return true; } return false; };

    // Work on what is inside, but keep the file itself as it is.
    ModuleFile inner = file;
    for (int i = 0; i < 3; ++i) {
        std::vector<uint8_t> raw;
        if (!unpack(inner.data, raw)) break;
        inner.data = std::move(raw);
        inner.name = extensionless(inner.name);
    }
    const auto keepOthers = [&] { file.others = inner.others; };
    const auto finish = [&] {
        keepOthers();
        auto& i = t.info;
        if (i.title.empty()) i.title = plainName(extensionless(inner.name)).first;
        if (progress) progress->done = 1;
        return t.error.empty();
    };

    Sample single;
    if (readSample(inner, single)) {
        t.info.title = single.name;
        t.info.format = "Sample";
        t.info.amiga = single.rate < 31000;
        t.recording.samples.push_back(single);
        t.recording.channels = voices;
        t.recording.events = {{0, Event::Period, 0, uint32_t(std::lround(palClock / single.rate * 256)), 0}, {0, Event::Volume, 0, maxVolume, 0}, {0, Event::Pan, 0, 128, 0}, {0, Event::Start, 0, 0, 0}};
        t.recording.cycles = uint32_t(std::min(double(single.data.size()) / single.rate, seconds) * palClock);
        t.slots = findSlots(t.recording, {});
        t.ticks = {0, t.recording.cycles};
        findFrames(t);
        t.ended = true;
        return finish();
    }

    if (isHively(inner)) {
        Capture h;
        if (!runHively(inner, std::max(1, song), seconds, h, progress)) { t.error = h.error; return false; }
        t.info.title = h.title;
        t.info.format = h.format;
        t.info.songs = h.songs;
        t.info.song = h.song;
        t.info.channels = int(h.frames.size());
        t.info.rate = h.rate;
        t.recording = std::move(h.recording);
        t.slots = findSlots(t.recording, {});
        for (auto& s : t.slots.slots) s.rate = 440 * std::exp2(-9 / 12.) * double(s.data.size()); // waveforms, so their pitch is known
        for (auto& s : t.slots.slots) if (s.data.size() > 128) s.rate = Sample::periodRate;        // all but the noise
        t.ticks = std::move(h.ticks);
        t.frames = std::move(h.frames);
        t.frames.resize(size_t(t.recording.channels), std::vector<VoiceFrame>(t.ticks.size() - 1));
        t.names = std::move(h.names);
        t.ended = h.ended;
        return finish();
    }

    // A tracker's player tells the instruments. The sound of an Amiga module comes from its own replayer when there is one.
    TrackerRun run;
    const bool tracker = fromTracker(inner, std::max(1, song), trackerSeconds, t, run, progress);
    if (cancelled()) return false;
    const auto fromRun = [&] {
        t.recording = std::move(run.recording);
        t.ticks = run.ticks;
        t.slots = findSlots(t.recording, {});
        findFrames(t);
        t.ended = run.ended;
    };
    if (tracker && !(run.amiga && run.songs == 1)) {
        fromRun();
        return finish();
    }

    auto player = findAmigaPlayer(inner);
    if (!player.name.empty()) {
        AmigaRun a;
        bool played = runAmiga(inner, player, song ? song - 1 : -1, seconds, a, progress);
        if (!played && a.recording.samples.empty()) { // some formats came in several kinds that look the same
            for (const auto& other : amigaPlayersLike(player)) {
                if (cancelled()) return false;
                AmigaRun b;
                if (!runAmiga(inner, other, song ? song - 1 : -1, seconds, b, progress)) continue;
                a = std::move(b);
                player = other;
                played = true;
                break;
            }
        }
        if (cancelled()) return false;
        // The replayer counts its songs from 0 or from 1.
        if (played && song && a.firstSong > 0) {
            AmigaRun again;
            if (runAmiga(inner, player, std::clamp(a.firstSong + song - 1, a.firstSong, a.lastSong), seconds, again, progress)) a = std::move(again);
            if (cancelled()) return false;
        }
        const auto notesIn = [](const AmigaRun& run) {
            int starts = 0;
            bool loud = false;
            for (const auto& e : run.recording.events) { starts += e.type == Event::Start; loud = loud || (e.type == Event::Volume && e.value); }
            return loud ? starts : 0;
        };
        // The first song is empty in some modules. The one with the most notes is the music then, not an effect.
        if (played && !song && !notesIn(a)) {
            int best = -1, most = 0;
            for (int other = a.firstSong; other <= std::min(a.lastSong, a.firstSong + 31); ++other) {
                AmigaRun b;
                if (other != a.song && runAmiga(inner, player, other, std::min(seconds, 20.), b, progress) && notesIn(b) > most) { most = notesIn(b); best = other; }
                if (cancelled()) return false;
            }
            AmigaRun b;
            if (best >= 0 && runAmiga(inner, player, best, seconds, b, progress)) a = std::move(b);
            if (cancelled()) return false;
        }
        const bool sounds = played && notesIn(a) > 0;
        if (sounds) {
            t.error.clear();
            t.recording = std::move(a.recording);
            t.slots = findSlots(t.recording, a.address);
            findTicks(t);
            findFrames(t);
            t.ended = a.ended;
            if (!t.ended && tracker && run.ended && run.recording.cycles < t.recording.cycles) { // the tracker's player knows better
                t.ended = true;
                t.recording.cycles = run.recording.cycles;
            }
            if (!tracker) {
                t.info.title = a.title;
                t.info.format = a.format.empty() ? a.player : a.format;
            }
            t.info.channels = voices;
            t.info.amiga = true;
            t.info.songs = std::max(1, a.lastSong - a.firstSong + 1);
            t.info.song = std::clamp(a.song - a.firstSong + 1, 1, t.info.songs);
            if (tracker) nameSlots(t, run);
            return finish();
        }
        if (!tracker) {
            t.error = a.missing.empty() ? a.error.empty() ? "The replayer plays nothing." : a.error : "A file is missing beside it: " + a.missing.front();
            return false;
        }
    }
    if (!tracker) {
        if (t.error.empty() || run.format.empty()) t.error = "This is not a module that this player knows.";
        return false;
    }
    fromRun();
    return finish();
}
}
