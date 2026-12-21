#include "tracker.h"
#include "openmpt/tap.h"
#include "libxmp/tap.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace pr {
namespace {
std::string clean(const char* text, size_t size) { // to UTF-8, taking unknown bytes for Latin-1
    std::string s;
    for (size_t i = 0; i < size && text[i]; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c >= 0xa0) { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c >= 32 && c < 127) s += char(c);
        else s += ' ';
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    s.erase(0, std::min(s.find_first_not_of(' '), s.size()));
    return s;
}

// Paula plays 8 bits, and loops only forwards.
template <class F> Sample convert(int length, bool loops, int from, int to, bool bothWays, bool wholeFirst, F&& at) {
    Sample out;
    from = std::clamp(from, 0, length);
    to = std::clamp(to, from, length);
    loops = loops && to > from;
    const int end = loops && !wholeFirst ? to : length;
    const auto eight = [&](int i) { return int8_t(std::clamp((at(i) + 128) >> 8, -128, 127)); };
    out.data.reserve(size_t(end));
    for (int i = 0; i < end; ++i) out.data.push_back(eight(i));
    if (loops) {
        out.loopStart = uint32_t(from);
        out.loopLength = uint32_t(to - from);
        if (bothWays && end == to) { // there and back again
            for (int i = to - 1; i >= from; --i) out.data.push_back(eight(i));
            out.loopLength *= 2;
        }
    }
    return out;
}

struct EnvelopePoints {
    std::vector<std::pair<int, int>> points;  // tick and level 0..64
    int sustainStart = -1, sustainEnd = -1, loopStart = -1, loopEnd = -1;
    double fade = 0;                          // ticks
};
// The volume envelope tick by tick, as far as it goes while a key is held
void readEnvelope(const EnvelopePoints& e, TrackerInstrument& out) {
    if (e.points.empty()) { out.release = e.fade; return; }
    const int count = int(e.points.size());
    const auto level = [&](double x) {
        int i = 0;
        while (i + 1 < count && e.points[size_t(i + 1)].first <= x) ++i;
        const auto [x0, y0] = e.points[size_t(i)];
        if (i + 1 >= count || x <= x0) return double(y0);
        const auto [x1, y1] = e.points[size_t(i + 1)];
        return x1 > x0 ? y0 + (y1 - y0) * (x - x0) / (x1 - x0) : double(y1);
    };
    const auto x = [&](int point) { return std::max(0, e.points[size_t(std::clamp(point, 0, count - 1))].first); };
    const int last = x(count - 1);
    int end = last, loop = -1; // held at the end
    if (e.sustainStart >= 0) {
        end = x(e.sustainStart);
        if (x(e.sustainEnd) > end) { loop = end; end = x(e.sustainEnd); }
    } else if (e.loopStart >= 0 && x(e.loopEnd) > x(e.loopStart)) {
        loop = x(e.loopStart);
        end = x(e.loopEnd);
    }
    end = std::min(end, maxSteps - 1);
    for (int i = 0; i <= end; ++i) out.envelope.steps.push_back(uint8_t(std::clamp(int(std::lround(level(i))), 0, 64)));
    if (loop >= 0 && loop < end) { out.envelope.steps.pop_back(); out.envelope.loop = loop; }
    else out.envelope.loop = out.envelope.size();
    out.sustains = e.sustainStart >= 0 || loop >= 0 || out.envelope.steps.back() > 0;
    // After the key goes up the rest of the envelope runs, while the sound fades
    double rest = 0;
    if (e.sustainStart >= 0 && level(last) < 1) {
        int silent = last;
        for (int i = count - 1; i > 0 && !e.points[size_t(i)].second; --i) silent = x(i);
        rest = std::max(1, silent - end);
    }
    out.release = rest > 0 && e.fade > 0 ? std::min(rest, e.fade) : std::max(rest, e.fade);
}

// One of the two players
struct Source {
    using Voice = mpttap::Voice;
    virtual ~Source() = default;
    virtual bool open(const std::vector<uint8_t>&, TrackerRun&) = 0; // fills in all but the recording
    virtual bool start(int song) = 0;                                // from 0
    virtual bool tick(std::vector<Voice>&, std::vector<mpttap::Arpeggio>&, double& seconds, bool& led) = 0;
};

struct OpenMptSource final : Source {
    std::unique_ptr<mpttap::Module> m;
    bool open(const std::vector<uint8_t>& data, TrackerRun& run) override {
        m = mpttap::Module::open(data.data(), data.size());
        if (!m) return false;
        run.title = m->title;
        run.format = m->type;
        run.channels = std::clamp(m->channels, 1, maxChannels); // more, in a damaged file, could not be saved
        run.songs = m->songs;
        run.amiga = m->amiga;
        run.fm = m->fm;
        run.synth = m->synth;
        for (const auto& x : m->samples) {
            auto s = convert(int(x.data.size()), x.loops, x.loopStart, x.loopEnd, x.bothWays, false, [&](int i) { return int(x.data[size_t(i)]); });
            s.name = x.name;
            s.rate = std::clamp(x.rate, 10., 1e6);
            run.samples.push_back(std::move(s));
        }
        const auto add = [&](TrackerInstrument& out, int key, int sample, int note, int volume) {
            if (sample < 0 || sample >= int(run.samples.size()) || run.samples[size_t(sample)].data.empty()) return;
            out.sample[size_t(key)] = int16_t(sample);
            out.transpose[size_t(key)] = float(note - key);
            out.volume[size_t(key)] = uint8_t(std::clamp(m->samples[size_t(sample)].volume * volume / 64, 0, 64));
        };
        if (m->instruments.empty()) { // every sample is an instrument
            for (size_t i = 0; i < run.samples.size(); ++i) {
                TrackerInstrument out;
                out.name = m->samples[i].name;
                out.sample.fill(-1);
                for (int key = 0; key < 128; ++key) add(out, key, int(i), key, 64);
                run.instruments.push_back(std::move(out));
            }
        }
        for (const auto& x : m->instruments) {
            TrackerInstrument out;
            out.name = x.name;
            out.sample.fill(-1);
            for (int key = 0; key < 128; ++key) add(out, key, x.sample[key], x.note[key], x.volume);
            readEnvelope({x.envelope, x.sustainStart, x.sustainEnd, x.loopStart, x.loopEnd, x.fade}, out);
            run.instruments.push_back(std::move(out));
        }
        return true;
    }
    bool start(int song) override { m->start(song); return true; }
    bool tick(std::vector<Voice>& voices, std::vector<mpttap::Arpeggio>& arpeggios, double& seconds, bool& led) override {
        led = false;
        return m->tick(voices, arpeggios, seconds);
    }
};

struct XmpSource final : Source {
    xmp_context x = xmp_create_context();
    xmp_module_info info{};
    bool loaded = false, playing = false;
    std::vector<xmp_tap_voice> now = std::vector<xmp_tap_voice>(256);
    std::vector<unsigned> started = std::vector<unsigned>(256, 0);
    ~XmpSource() override {
        if (playing) xmp_end_player(x);
        if (loaded) xmp_release_module(x);
        xmp_free_context(x);
    }
    bool open(const std::vector<uint8_t>& data, TrackerRun& run) override {
        if (!x || data.empty() || xmp_load_module_from_memory(x, data.data(), long(data.size())) != 0) return false;
        loaded = true;
        xmp_get_module_info(x, &info);
        const auto& mod = *info.mod;
        run.title = clean(mod.name, sizeof mod.name);
        run.format = clean(mod.type, sizeof mod.type);
        run.channels = std::clamp(mod.chn, 1, 64);
        run.songs = std::max(1, info.num_sequences);
        run.amiga = xmp_tap_amiga(x) && mod.chn <= 4;
        for (int i = 0; i < mod.smp; ++i) {
            const auto& s = mod.xxs[i];
            const int channels = s.flg & XMP_SAMPLE_STEREO ? 2 : 1;
            const auto at = [&](int k) {
                int sum = 0;
                for (int c = 0; c < channels; ++c) {
                    if (s.flg & XMP_SAMPLE_16BIT) { int16_t v; std::memcpy(&v, s.data + 2 * (k * channels + c), 2); sum += v; }
                    else sum += static_cast<int8_t>(s.data[k * channels + c]) * 256;
                }
                return sum / channels;
            };
            int from = s.lps, to = s.lpe, both = s.flg & XMP_SAMPLE_LOOP_BIDIR ? 1 : 0;
            const bool held = xmp_tap_sustain_loop(x, i, &from, &to, &both) != 0; // the one that counts while a key is down
            auto out = convert(s.data ? std::max(0, s.len) : 0, held || (s.flg & XMP_SAMPLE_LOOP), from, to, both != 0, (s.flg & XMP_SAMPLE_LOOP_FULL) != 0, at);
            out.name = clean(s.name, sizeof s.name);
            out.rate = std::clamp(xmp_tap_sample_rate(x, i), 10., 1e6);
            run.samples.push_back(std::move(out));
        }
        for (int i = 0; i < mod.ins; ++i) {
            const auto& in = mod.xxi[i];
            TrackerInstrument out;
            out.name = clean(in.name, sizeof in.name);
            out.sample.fill(-1);
            for (int key = 0; key < XMP_MAX_KEYS; ++key) { // key 60 is C-5, which plays a sample unchanged
                if (in.nsm < 1 || in.map[key].ins >= in.nsm) continue;
                const auto& sub = in.sub[in.map[key].ins];
                if (sub.sid < 0 || sub.sid >= mod.smp || run.samples[size_t(sub.sid)].data.empty()) continue;
                out.sample[size_t(key)] = int16_t(sub.sid);
                out.transpose[size_t(key)] = float(in.map[key].xpo + sub.xpo + sub.fin / 128.);
                out.volume[size_t(key)] = uint8_t(std::clamp(sub.vol * 64 / std::max(1, info.vol_base), 0, 64));
            }
            EnvelopePoints e;
            if ((in.aei.flg & XMP_ENVELOPE_ON) && in.aei.npt > 0 && in.aei.npt <= XMP_MAX_ENV_POINTS) {
                for (int k = 0; k < in.aei.npt; ++k) e.points.push_back({in.aei.data[2 * k], in.aei.data[2 * k + 1]});
                if (in.aei.flg & XMP_ENVELOPE_SUS) { e.sustainStart = in.aei.sus; e.sustainEnd = in.aei.flg & XMP_ENVELOPE_SLOOP ? in.aei.sue : in.aei.sus; }
                if (in.aei.flg & XMP_ENVELOPE_LOOP) { e.loopStart = in.aei.lps; e.loopEnd = in.aei.lpe; }
            }
            e.fade = in.rls > 0 ? 65536. / in.rls : 0;
            readEnvelope(e, out);
            run.instruments.push_back(std::move(out));
        }
        return true;
    }
    bool start(int song) override {
        if (xmp_start_player(x, 8000, XMP_FORMAT_8BIT) != 0) return false;
        playing = true;
        xmp_set_player(x, XMP_PLAYER_INTERP, XMP_INTERP_NEAREST);
        xmp_set_player(x, XMP_PLAYER_MIX, 100);
        if (song > 0 && song < info.num_sequences) xmp_set_position(x, info.seq_data[song].entry_point);
        return true;
    }
    bool tick(std::vector<Voice>& voices, std::vector<mpttap::Arpeggio>& arpeggios, double& seconds, bool& led) override {
        voices.clear();
        arpeggios.clear();
        if (xmp_play_frame(x) != 0) return false;
        xmp_frame_info frame{};
        xmp_get_frame_info(x, &frame);
        if (frame.loop_count > 0) return false;
        led = xmp_tap_led(x) != 0;
        seconds = xmp_tap_frame_seconds(x);
        const int n = xmp_tap_voices(x, now.data(), int(now.size()));
        for (int i = 0; i < n; ++i) {
            const auto& from = now[size_t(i)];
            Voice v;
            if (from.channel >= 0 && !from.silent && from.rate > 0) {
                v.channel = from.channel;
                v.background = from.background != 0;
                v.restarted = from.started != started[size_t(i)];
                v.instrument = from.instrument;
                v.sample = from.sample;
                v.note = from.note;
                v.volume = from.volume / 16.;
                v.pan = from.pan + 128;
                v.rate = from.rate;
                v.position = from.position;
            }
            started[size_t(i)] = from.started;
            voices.push_back(v);
        }
        if (frame.frame == 0)
            for (int ch = 0; ch < info.mod->chn; ++ch) {
                const auto& e = frame.channel_info[ch].event;
                if (e.fxt == 0 && e.fxp) arpeggios.push_back({ch, e.fxp >> 4, e.fxp & 15});
            }
        return true;
    }
};

std::unique_ptr<Source> sourceFor(const std::vector<uint8_t>& data, TrackerRun& run) {
    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<Source> s;
        if (i) s = std::make_unique<XmpSource>(); else s = std::make_unique<OpenMptSource>();
        TrackerRun fresh;
        if (!s->open(data, fresh)) continue;
        run = std::move(fresh);
        return s;
    }
    return nullptr;
}
}

bool isTrackerModule(const ModuleFile& file, std::string* format) {
    TrackerRun run;
    if (!sourceFor(file.data, run)) return false;
    if (format) *format = run.format;
    return true;
}

bool unpack(const std::vector<uint8_t>& data, std::vector<uint8_t>& out) {
    void* p = nullptr;
    long n = 0;
    if (data.size() < 64 || !xmp_tap_unpack(data.data(), long(data.size()), &p, &n)) return false;
    const auto* b = static_cast<const uint8_t*>(p);
    out.assign(b, b + n);
    std::free(p);
    return !out.empty();
}

bool runTracker(const ModuleFile& file, int song, double seconds, TrackerRun& run, Progress* progress) {
    const auto source = sourceFor(file.data, run);
    if (!source) { run.error = "The module could not be read."; return false; }
    run.song = std::clamp(song, 1, run.songs);
    if (!source->start(run.song - 1)) { run.error = "The module could not be played."; return false; }

    auto& r = run.recording;
    r.samples = run.samples;
    struct Place { bool used = false; uint32_t period = 0, volume = ~0u, pan = ~0u; int sample = -1; };
    struct Known { int place = -1; bool background = false; };
    std::vector<Place> places(static_cast<size_t>(maxChannels));
    std::vector<Known> known;
    std::vector<Source::Voice> now;
    std::vector<mpttap::Arpeggio> row;
    std::map<std::tuple<int, int, int>, int> arpeggios;
    int most = run.channels;
    bool led = false, ledBefore = false;
    double time = 0;
    const auto cycle = [&] { return uint32_t(std::llround(time * palClock)); };
    const auto add = [&](Event type, int place, uint32_t value, uint32_t extra = 0) { r.events.push_back({cycle(), type, uint8_t(place), value, extra}); };
    while (time < seconds) {
        if (progress) {
            progress->done = float(time / seconds);
            if (progress->cancel) { run.error = "Cancelled."; return false; }
        }
        double lasts = 0;
        if (!source->tick(now, row, lasts, led) || lasts <= 0) { run.ended = true; break; }
        run.ticks.push_back(cycle());
        auto& notes = run.notes.emplace_back(size_t(run.channels), uint8_t(0));
        auto& playing = run.playing.emplace_back(size_t(run.channels), uint8_t(0));
        if (led != ledBefore) { ledBefore = led; add(Event::Led, 0, led); }
        known.resize(std::max(known.size(), now.size()));

        // First what ends or moves, so its place is free for what comes
        for (size_t i = 0; i < now.size(); ++i) {
            auto& k = known[i];
            if (k.place < 0 || (now[i].channel >= 0 && now[i].background == k.background)) continue;
            add(Event::Stop, k.place, 0);
            places[size_t(k.place)].used = false;
            k.place = -1;
        }
        for (size_t i = 0; i < now.size(); ++i) {
            auto& k = known[i];
            const auto& v = now[i];
            if (v.channel < 0 || v.sample < 0 || v.sample >= int(run.samples.size()) || run.samples[size_t(v.sample)].data.empty() || !(v.rate > 0)) continue;
            bool start = v.restarted;
            if (k.place < 0) {
                start = true;
                k.background = v.background;
                if (!v.background && v.channel < run.channels && !places[size_t(v.channel)].used) k.place = v.channel;
                else for (int p = run.channels; p < maxChannels && k.place < 0; ++p) if (!places[size_t(p)].used) k.place = p;
                if (k.place < 0) continue;
                most = std::max(most, k.place + 1);
            }
            auto& p = places[size_t(k.place)];
            p.used = true;
            // The registers go first, so a note begins with its own
            const double clocks = palClock / v.rate;
            const auto period = uint32_t(std::clamp(run.amiga ? std::round(clocks) * 256 : std::round(clocks * 256), 16. * 256, 65536. * 256));
            const auto volume = uint32_t(std::clamp(int(std::lround(v.volume)), 0, maxVolume)), pan = uint32_t(std::clamp(int(std::lround(v.pan)), 0, 256));
            if (period != p.period) add(Event::Period, k.place, p.period = period);
            if (volume != p.volume) add(Event::Volume, k.place, p.volume = volume);
            if (pan != p.pan) add(Event::Pan, k.place, p.pan = pan);
            if (start) add(Event::Start, k.place, uint32_t(v.sample), uint32_t(std::max(0., v.position)));
            else if (v.sample != p.sample) add(Event::Next, k.place, uint32_t(v.sample));
            p.sample = v.sample;
            if (!v.background && v.channel < run.channels) {
                playing[size_t(v.channel)] = uint8_t(std::clamp(v.instrument + 1, 0, 255));
                if (start && v.position < 1) notes[size_t(v.channel)] = uint8_t(std::clamp(v.note, 0, 127) + 1);
            }
        }
        for (const auto& a : row)
            if (a.channel < run.channels && playing[size_t(a.channel)]) ++arpeggios[{playing[size_t(a.channel)] - 1, a.first, a.second}];
        time += lasts;
    }
    run.ticks.push_back(cycle());
    r.cycles = run.ticks.back();
    r.channels = (most + voices - 1) / voices * voices;
    for (const auto& [key, uses] : arpeggios) run.arpeggios.push_back({std::get<0>(key), std::get<1>(key), std::get<2>(key), uses});
    const bool sounds = std::any_of(r.events.begin(), r.events.end(), [](const PaulaEvent& e) { return e.type == Event::Start; });
    if (!sounds) { run.error = run.fm ? "The module is made for an FM chip and has no samples." : "The module plays nothing."; return false; }
    return true;
}
}
