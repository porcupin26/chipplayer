#include "capture.h"
#include "chip.h"
#include "hively/tap.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace pr {
bool isHively(const ModuleFile& f) {
    return f.data.size() > 16 && (!std::memcmp(f.data.data(), "THX", 3) || !std::memcmp(f.data.data(), "HVL", 3));
}

bool runHively(const ModuleFile& file, int song, double seconds, Capture& out, Progress* progress) {
    static std::mutex one; // the replayer keeps its wave tables and some state for the whole process
    std::lock_guard<std::mutex> guard(one);
    const std::unique_ptr<hvl_tap, void (*)(hvl_tap*)> t(hvl_tap_open(file.data.data(), file.data.size()), [](hvl_tap* x) { if (x) hvl_tap_close(x); });
    if (!t) { out.error = "The song could not be read."; return false; }
    const auto text = [](const char* s) {
        std::string r;
        for (; *s; ++s) {
            const auto c = static_cast<unsigned char>(*s);
            if (c >= 0xa0) { r += char(0xc0 | c >> 6); r += char(0x80 | (c & 63)); } else r += c >= 32 && c < 127 ? char(c) : ' ';
        }
        while (!r.empty() && r.back() == ' ') r.pop_back();
        return r;
    };
    const int channels = std::clamp(hvl_tap_channels(t.get()), 1, 16);
    out.title = text(hvl_tap_name(t.get(), 0));
    out.format = file.data[0] == 'T' ? "AHX" : "HivelyTracker";
    out.songs = hvl_tap_songs(t.get());
    out.song = std::clamp(song, 1, out.songs);
    out.rate = hvl_tap_rate(t.get());
    for (int i = 1; i <= hvl_tap_instruments(t.get()); ++i) out.names.push_back(text(hvl_tap_name(t.get(), i)));
    hvl_tap_start(t.get(), out.song - 1);

    auto& r = out.recording;
    r.channels = (channels + voices - 1) / voices * voices;
    out.frames.resize(size_t(channels));
    std::unordered_multimap<uint64_t, int> known;
    const auto store = [&](const signed char* wave) {
        // Most buffers repeat a shorter wave.
        uint32_t size = HVL_TAP_WAVE;
        for (uint32_t s : {4, 8, 16, 32, 64, 128}) if (!std::memcmp(wave, wave + s, HVL_TAP_WAVE - s)) { size = s; break; }
        uint64_t hash = size;
        for (uint32_t i = 0; i < size; ++i) hash = (hash ^ uint8_t(wave[i])) * 1099511628211u;
        const auto range = known.equal_range(hash);
        for (auto it = range.first; it != range.second; ++it) {
            const auto& d = r.samples[size_t(it->second)].data;
            if (d.size() == size && !std::memcmp(d.data(), wave, size)) return it->second;
        }
        Sample s;
        s.data.assign(wave, wave + size);
        s.loopLength = size;
        r.samples.push_back(std::move(s));
        known.emplace(hash, int(r.samples.size()) - 1);
        return int(r.samples.size()) - 1;
    };
    struct Last { int sample = -1, period = -1, volume = -1, pan = -1; unsigned started = 0; };
    std::vector<Last> last(static_cast<size_t>(channels));
    hvl_tap_voice now[16];
    const int total = int(seconds * out.rate);
    int tick = 0;
    for (bool going = true; going && tick < total; ++tick) {
        if (progress) {
            progress->done = float(tick) / float(total);
            if (progress->cancel) { out.error = "Cancelled."; return false; }
        }
        going = hvl_tap_tick(t.get(), now) != 0;
        if (!going) out.ended = true;
        const auto cycle = uint32_t(std::llround(tick / out.rate * palClock));
        out.ticks.push_back(cycle);
        for (int c = 0; c < channels; ++c) {
            const auto& v = now[c];
            auto& l = last[size_t(c)];
            const auto add = [&](Event type, uint32_t value, uint32_t extra = 0) { r.events.push_back({cycle, type, uint8_t(c), value, extra}); };
            VoiceFrame f;
            f.volume = uint8_t(v.volume);
            f.instrument = int16_t(v.instrument - 1);
            f.trigger = v.started != l.started;
            if (v.period > 0) {
                f.period = float(v.period);
                f.sample = store(v.wave);
                if (v.period != l.period) add(Event::Period, uint32_t(v.period) * 256);
                if (v.volume != l.volume) add(Event::Volume, uint32_t(v.volume));
                if (v.pan != l.pan) add(Event::Pan, uint32_t(v.pan * 256 / 255));
                const auto at = uint32_t(v.position) % uint32_t(r.samples[size_t(f.sample)].data.size());
                if (f.trigger || l.sample < 0) add(Event::Start, uint32_t(f.sample), at);
                else if (f.sample != l.sample) add(Paula::changesInPlace(r.samples[size_t(l.sample)], r.samples[size_t(f.sample)]) ? Event::Swap : Event::Next, uint32_t(f.sample));
                l = {f.sample, v.period, v.volume, v.pan, v.started};
            }
            out.frames[size_t(c)].push_back(f);
        }
    }
    out.ticks.push_back(uint32_t(std::llround(tick / out.rate * palClock)));
    r.cycles = out.ticks.back();
    if (r.samples.empty()) { out.error = "The song plays nothing."; return false; }
    return true;
}
}
