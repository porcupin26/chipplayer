#include "amiga.h"
#include "uade/embed/embed.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>

// The replayers, built in by cmake/embed-players.cmake
struct EmbeddedFile { const char* name; const unsigned char *begin, *end; };
extern "C" const EmbeddedFile paulaFiles[];

namespace pr {
namespace {
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
const EmbeddedFile* embedded(const std::string& name) {
    const auto wanted = lower(name);
    for (const auto* f = paulaFiles; f->name; ++f) if (lower(f->name) == wanted) return f;
    return nullptr;
}

// eagleplayer.conf: a player on each line, with the prefixes it serves
const std::unordered_map<std::string, AmigaPlayer>& playersByPrefix() {
    static const auto all = [] {
        std::unordered_map<std::string, AmigaPlayer> map;
        const auto* conf = embedded("eagleplayer.conf");
        std::string text(reinterpret_cast<const char*>(conf->begin), size_t(conf->end - conf->begin));
        const auto split = [](const std::string& s, const char* marks) {
            std::vector<std::string> parts;
            for (size_t at = 0; (at = s.find_first_not_of(marks, at)) != std::string::npos;) {
                const auto end = std::min(s.find_first_of(marks, at), s.size());
                parts.push_back(s.substr(at, end - at));
                at = end;
            }
            return parts;
        };
        for (const auto& line : split(text, "\r\n")) {
            const auto words = split(line, " \t");
            if (words.empty() || words[0][0] == '#') continue;
            AmigaPlayer p;
            p.name = words[0];
            std::vector<std::string> prefixes;
            for (size_t i = 1; i < words.size(); ++i) {
                const auto& w = words[i];
                if (!w.compare(0, 9, "prefixes=")) prefixes = split(w.substr(9), ",");
                else if (!w.compare(0, 6, "epopt=")) p.options.push_back(w.substr(6));
                else if (w == "speed_hack") p.speedHack = true;
                else if (w == "ignore_player_check") p.ignoreCheck = true;
                else if (w == "broken_song_end") p.noSongEnd = true;
                else if (w == "detect_format_by_content") p.byContent = true;
            }
            if (p.name != "custom" && !embedded("players/" + p.name)) continue;
            for (const auto& x : prefixes) { p.kind = lower(x); map.emplace(p.kind, p); }
            if (p.name == "Quartet_ST") { p.kind = "4v"; map.emplace(p.kind, p); }
        }
        return map;
    }();
    return all;
}

// Notes the samples and registers behind every sound Paula makes.
class Recorder {
public:
    Recorder(ModuleFile& file, AmigaRun& run, double seconds, Progress* progress) : file(file), run(run), seconds(seconds), progress(progress) {}
    ModuleFile& file;
    AmigaRun& run;

    void memory(const uint8_t* p, size_t n) { chip = p; chipSize = n; }
    void paula(uint32_t cycle, int c, uade_embed_event what, uint32_t a, uint32_t b) {
        auto& ch = channels[size_t(c)];
        switch (what) {
        case UADE_EMBED_PERIOD: set(cycle, Event::Period, c, ch.period, a * 256); break;
        case UADE_EMBED_VOLUME: set(cycle, Event::Volume, c, ch.volume, a); break;
        case UADE_EMBED_ATTACH: set(cycle, Event::Attach, c, ch.attach, a); break;
        case UADE_EMBED_LED: set(cycle, Event::Led, 0, led, a); break;
        case UADE_EMBED_DMA: open(ch, a, b); break;
        case UADE_EMBED_BEGIN: ch.playing = true; ch.fresh = true; ch.cycle = cycle; break;
        case UADE_EMBED_FETCH: {
            const uint32_t at = a - ch.address;
            if (at + 1 >= ch.data.size() || a < ch.address) break;
            const int8_t high = int8_t(b >> 8), low = int8_t(b);
            if (ch.data[at] != high || ch.data[at + 1] != low) { ch.data[at] = high; ch.data[at + 1] = low; ch.same = false; }
            break;
        }
        case UADE_EMBED_RELOAD:
            close(ch, c);
            open(ch, a, b);
            ch.fresh = false;
            ch.cycle = cycle;
            break;
        case UADE_EMBED_STOP:
            if (ch.playing) { close(ch, c); add(cycle, Event::Stop, c, 0); }
            ch.playing = false;
            ch.last = -1;
            break;
        case UADE_EMBED_DATA: // a word from the processor: two samples long
            add(cycle, Event::Start, c, uint32_t(store({int8_t(a >> 8), int8_t(a)}, 0)));
            ch.last = -1;
            ch.playing = false;
            break;
        }
    }
    bool more(uint32_t cycle, const int16_t* samples, size_t frames, int frequency) {
        if (!sounding) {
            sounding = true;
            begin = cycle - std::min(cycle, uint32_t(double(frames) / frequency * palClock));
        }
        if (run.wantSound) for (size_t i = 0; i < 2 * frames; ++i) run.sound.push_back(samples[i] / 32768.f);
        now = cycle;
        const double done = (cycle - begin) / palClock;
        if (progress) {
            progress->done = float(std::min(1., done / seconds));
            if (progress->cancel) { run.error = "Cancelled."; return false; }
        }
        return done < seconds && !run.ended && run.error.empty() && bytes < (48u << 20) && run.recording.events.size() < 4000000;
    }
    bool mayWait(uint32_t cycle) {
        if (progress && progress->cancel) { run.error = "Cancelled."; return false; }
        if (cycle / palClock < 60) return true;
        run.error = "The replayer does not start.";
        return false;
    }
    void songEnd(uint32_t cycle, bool failed, const char* reason) {
        if (failed) { if (run.error.empty()) run.error = std::string("The replayer gave up: ") + reason + "."; }
        else if (sounding && cycle - begin > palClock) run.ended = true; // some report the end at once and play on
        now = std::max(now, cycle);
    }
    // Puts everything in order once the machine has stopped.
    void finish() {
        for (int c = 0; c < voices; ++c) if (channels[size_t(c)].playing) close(channels[size_t(c)], c);
        auto& r = run.recording;
        std::stable_sort(r.events.begin(), r.events.end(), [](const PaulaEvent& a, const PaulaEvent& b) { return a.cycle < b.cycle; });
        settle();
        for (auto& e : r.events) e.cycle -= std::min(e.cycle, begin);
        r.cycles = now - std::min(now, begin);
        r.channels = voices;
        r.dma = true;
    }

private:
    struct Channel {
        bool playing = false, fresh = false; // fresh: this pass began with a start, not at the end of another
        uint32_t address = 0, cycle = 0;
        std::vector<int8_t> data;            // what it reads in this pass
        bool same = false;                   // as the last pass
        int last = -1;                       // the sample of the last pass
        uint32_t period = ~0u, volume = ~0u, attach = 0;
    };
    double seconds;
    Progress* progress;
    const uint8_t* chip = nullptr;
    size_t chipSize = 0, bytes = 0;
    std::array<Channel, voices> channels;
    uint32_t led = 0, begin = 0, now = 0;
    bool sounding = false;
    std::unordered_multimap<uint64_t, int> known;

    void add(uint32_t cycle, Event type, int c, uint32_t value) { run.recording.events.push_back({cycle, type, uint8_t(c), value, 0}); }
    void set(uint32_t cycle, Event type, int c, uint32_t& current, uint32_t value) {
        if (current == value) return;
        current = value;
        add(cycle, type, c, value);
    }
    void open(Channel& ch, uint32_t address, uint32_t size) {
        const uint32_t from = uint32_t(address & (chipSize - 1));
        const size_t n = std::min<size_t>(size, chipSize - from);
        const auto* p = reinterpret_cast<const int8_t*>(chip + from);
        ch.same = ch.last >= 0 && ch.address == address && run.recording.samples[size_t(ch.last)].data.size() == n &&
                  !std::memcmp(run.recording.samples[size_t(ch.last)].data.data(), p, n);
        ch.address = address;
        ch.data.assign(p, p + n);
    }
    void close(Channel& ch, int c) {
        if (ch.data.empty()) return;
        const int id = ch.same ? ch.last : store(std::move(ch.data), ch.address);
        ch.data.clear();
        if (ch.fresh || id != ch.last) add(ch.cycle, ch.fresh ? Event::Start : Event::Next, c, uint32_t(id));
        ch.last = id;
    }
    // Replaces what happened before the sound begins by the state it leads to. A voice may play already then, and some
    // replayers never start one again, so how far it has come matters.
    void settle() {
        auto& events = run.recording.events;
        const auto& samples = run.recording.samples;
        struct State { int sample = -1, following = -1; double position = 0, period = 428; uint32_t since = 0; PaulaEvent last[3]; bool set[3]{}; };
        std::array<State, voices> states;
        const auto move = [&](State& s, uint32_t to) {
            if (s.sample >= 0) {
                s.position += (to - s.since) / s.period;
                for (double size; s.position >= (size = double(samples[size_t(s.sample)].data.size())) && size > 0;) {
                    s.position -= size;
                    if (s.following >= 0) s.sample = std::exchange(s.following, -1);
                    else { s.position = std::fmod(s.position, size); break; }
                }
            }
            s.since = to;
        };
        const auto first = std::find_if(events.begin(), events.end(), [&](const PaulaEvent& e) { return e.cycle >= begin; });
        std::vector<PaulaEvent> opening, later;
        for (auto e = events.begin(); e != first; ++e) {
            auto& s = states[e->channel];
            move(s, e->cycle);
            const auto keep = [&](size_t i) { s.last[i] = *e; s.set[i] = true; };
            switch (e->type) {
            case Event::Start: s.sample = int(e->value); s.following = -1; s.position = 0; break;
            case Event::Next: s.following = int(e->value); break;
            case Event::Stop: s.sample = s.following = -1; break;
            case Event::Period: s.period = std::max(shortestPeriod, e->value / 256.); keep(0); break;
            case Event::Volume: keep(1); break;
            case Event::Attach: keep(2); break;
            default: opening.push_back(*e);
            }
        }
        for (int c = 0; c < voices; ++c) {
            auto& s = states[size_t(c)];
            move(s, begin);
            for (size_t i = 0; i < 3; ++i) if (s.set[i]) opening.push_back(s.last[i]);
            if (s.sample < 0) continue;
            // Its next step comes after the rest of the present one. Until then it is silent, for less than a period.
            const auto next = uint32_t(std::ceil(s.position));
            const uint32_t size = uint32_t(samples[size_t(s.sample)].data.size()), at = begin + uint32_t(std::lround((next - s.position) * s.period));
            if (next >= size && s.following >= 0) s.sample = std::exchange(s.following, -1);
            later.push_back({at, Event::Start, uint8_t(c), uint32_t(s.sample), next >= size ? 0 : next});
            if (s.following >= 0) later.push_back({at, Event::Next, uint8_t(c), uint32_t(s.following), 0});
        }
        events.erase(events.begin(), first);
        events.insert(events.begin(), opening.begin(), opening.end());
        for (const auto& e : later) // before anything else that happens at the same time
            events.insert(std::find_if(events.begin(), events.end(), [&](const PaulaEvent& x) { return x.cycle >= e.cycle && x.cycle > begin; }), e);
    }
    int store(std::vector<int8_t> data, uint32_t address) {
        uint64_t hash = 1469598103934665603u;
        for (int8_t v : data) hash = (hash ^ uint8_t(v)) * 1099511628211u;
        auto& samples = run.recording.samples;
        const auto range = known.equal_range(hash);
        for (auto it = range.first; it != range.second; ++it) if (samples[size_t(it->second)].data == data) return it->second;
        bytes += data.size();
        Sample s;
        s.loopLength = uint32_t(data.size());
        s.data = std::move(data);
        samples.push_back(std::move(s));
        run.address.push_back(address);
        known.emplace(hash, int(samples.size()) - 1);
        return int(samples.size()) - 1;
    }
};
}

int amigaPlayerCount() {
    int n = 0;
    for (const auto* f = paulaFiles; f->name; ++f) n += !std::strncmp(f->name, "players/", 8) && !std::strchr(f->name + 8, '/');
    return n;
}

std::vector<AmigaPlayer> allAmigaPlayers() {
    std::vector<AmigaPlayer> all;
    for (const auto& [prefix, player] : playersByPrefix()) all.push_back(player);
    return all;
}
std::vector<AmigaPlayer> amigaPlayersLike(const AmigaPlayer& player) {
    static const std::vector<std::vector<const char*>> families = {
        {"hip", "hst", "soc", "hipc", "hip7"}, {"mdat", "tfmx", "tfmx1.5", "tfhd1.5", "tfmx7v", "tfhd7v", "mdst"}, {"rh", "rho"}, {"fc13", "fc14", "bfc"},
        {"bp", "bp3"}, {"dm1", "dm2"}, {"mug", "mug2"}, {"mm4", "mm8"}, {"aon", "aon8"}, {"is", "is20"}, {"ems", "emsv6"}, {"mc", "mco"}, {"dl", "dln", "dl_deli"},
        {"jb", "jcb"}, {"sid1", "sid2"}, {"jd", "doda"}, {"qpa", "qts", "sqt"}, {"med", "octamed", "mmd3"}, {"rj", "rjp"}, {"sas", "ss"}};
    const auto& all = playersByPrefix();
    std::vector<AmigaPlayer> others;
    for (const auto& family : families) {
        const auto is = [&](const char* prefix) { const auto it = all.find(prefix); return it != all.end() && it->second.name == player.name; };
        if (std::none_of(family.begin(), family.end(), is)) continue;
        for (const char* prefix : family) if (const auto it = all.find(prefix); it != all.end() && it->second.name != player.name) others.push_back(it->second);
    }
    return others;
}
std::vector<std::string> amigaPrefixes() {
    std::vector<std::string> all;
    for (const auto& [prefix, player] : playersByPrefix()) all.push_back(prefix);
    return all;
}

AmigaPlayer findAmigaPlayer(ModuleFile& file) {
    const auto& map = playersByPrefix();
    char kind[64]{};
    if (file.data.size() < 16) return {};
    uade_embed_recognise(file.data.data(), file.data.size(), file.name.c_str(), file.find(file.name + ".nt") || file.find(file.name + ".as"), kind);
    const auto content = lower(kind);
    if (content == "reject" || content == "packed") return {};
    if (const auto it = map.find(content); !content.empty() && it != map.end()) {
        auto p = it->second;
        p.byContent = true;
        return p;
    }
    // mod.title, as on the Amiga, or title.mod
    const auto name = lower(file.name);
    const auto first = name.find('.'), last = name.rfind('.');
    if (first == std::string::npos) return {};
    for (const auto& part : {name.substr(0, first), name.substr(last + 1)}) {
        const auto it = map.find(part);
        if (it == map.end()) continue;
        if (it->second.byContent) return {}; // its content should have said so
        auto p = it->second;
        p.byContent = false;
        return p;
    }
    return {};
}

bool runAmiga(ModuleFile& file, const AmigaPlayer& player, int song, double seconds, AmigaRun& run, Progress* progress) {
    Recorder recorder(file, run, seconds, progress);
    const auto* score = embedded("score");
    const bool custom = player.name == "custom"; // the module is a program that plays itself
    const auto* program = custom ? nullptr : embedded("players/" + player.name);
    if (!score || (!custom && !program)) { run.error = "Its replayer is missing."; return false; }
    run.player = player.name;

    const int frequency = run.wantSound ? 44100 : 2000;
    std::vector<const char*> options;
    for (const auto& o : player.options) options.push_back(o.c_str());
    options.push_back(nullptr);

    uade_embed_host h{};
    h.user = &recorder;
    h.score = {"score", score->begin, size_t(score->end - score->begin)};
    if (custom) h.player = {file.name.c_str(), file.data.data(), file.data.size()};
    else {
        h.player = {player.name.c_str(), program->begin, size_t(program->end - program->begin)};
        h.module = {file.name.c_str(), file.data.data(), file.data.size()};
    }
    h.options = options.data();
    h.subsong = song;
    h.speed_hack = player.speedHack;
    h.ignore_check = player.ignoreCheck;
    h.no_song_end = player.noSongEnd;
    h.frequency = frequency;
    h.resampler = run.wantSound ? "sinc" : "none";
    // Nothing may be thrown through the emulator, which is C.
    h.load = [](void* p, const char* name, const void** data, size_t* size) noexcept {
        auto& r = *static_cast<Recorder*>(p);
        std::string path = name;
        const auto colon = path.find(':');
        if (colon != std::string::npos) {
            const auto volume = lower(path.substr(0, colon));
            path = path.substr(colon + 1);
            if (volume == "env" || volume == "s") {
                const auto* f = embedded("players/" + std::string(volume == "s" ? "S/" : "ENV/") + path);
                if (!f) return 0;
                *data = f->begin;
                *size = size_t(f->end - f->begin);
                return 1;
            }
            if (volume == "instruments") path = "instruments/" + path;
        }
        const auto* other = r.file.find(path);
        if (!other) { r.run.missing.push_back(path); return 0; }
        *data = other->data();
        *size = other->size();
        return 1;
    };
    h.audio = [](void* p, unsigned long cycle, const int16_t* samples, size_t frames) noexcept {
        auto& r = *static_cast<Recorder*>(p);
        return int(!r.more(uint32_t(cycle), samples, frames, r.run.wantSound ? 44100 : 2000));
    };
    h.waiting = [](void* p, unsigned long cycle) noexcept { return int(!static_cast<Recorder*>(p)->mayWait(uint32_t(cycle))); };
    h.paula = [](void* p, unsigned long cycle, int channel, uade_embed_event what, uint32_t a, uint32_t b) noexcept { static_cast<Recorder*>(p)->paula(uint32_t(cycle), channel, what, a, b); };
    h.memory = [](void* p, const uint8_t* chip, size_t size) noexcept { static_cast<Recorder*>(p)->memory(chip, size); };
    h.subsongs = [](void* p, int first, int last, int current) noexcept {
        auto& r = static_cast<Recorder*>(p)->run;
        r.firstSong = std::clamp(first, 0, 255);
        r.lastSong = std::clamp(last, r.firstSong, 255);
        r.song = std::clamp(current, r.firstSong, r.lastSong);
    };
    h.song_end = [](void* p, unsigned long cycle, int failed, const char* reason) noexcept { static_cast<Recorder*>(p)->songEnd(uint32_t(cycle), failed != 0, reason); };
    h.text = [](void* p, const char* kind, const char* text) noexcept {
        auto& r = static_cast<Recorder*>(p)->run;
        if (!std::strcmp(kind, "format")) r.format = text;
        else if (!std::strcmp(kind, "module")) r.title = text;
    };
    const int result = uade_embed_run(&h);
    recorder.finish();
    if (result != 0 && run.error.empty()) run.error = "The replayer could not be started.";
    return run.error.empty();
}
}
