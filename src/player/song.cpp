#include "player/song.h"
#include "amiga/tracker.h"
#include "arcade/atari.h"
#include "arcade/consoles.h"
#include "arcade/hits.h"
#include "arcade/snes.h"
#include "arcade/mdx.h"
#include "arcade/s98.h"
#include "arcade/spectrum.h"
#include "core/files.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace player {
namespace {
// Where to give up waiting for the end of a module. Amiga clocks are counted in 32 bits, which is enough for 1210 seconds.
constexpr double longestModule = 600, longestTracked = 1200;

// Joins ticks into notes. A note ends when the next one starts, its pitch moves away, or it falls silent.
class Roll {
public:
    explicit Roll(Channel& c) : channel(c) {}
    void tick(double time, bool sounding, bool trigger, float pitch, float level, bool noise) {
        if (open && (!sounding || trigger || noise != note.noise || (!noise && std::abs(pitch - note.pitch) > .7f))) close(time);
        if (!sounding) return;
        if (!open) { note = {float(time), float(time), pitch, level, noise}; open = true; }
        note.level = std::max(note.level, level);
    }
    void close(double time) {
        if (!open) return;
        open = false;
        note.end = float(time);
        if (note.end <= note.start) return;
        channel.low = std::min(channel.low, note.pitch);
        channel.high = std::max(channel.high, note.pitch);
        channel.longest = std::max(channel.longest, note.end - note.start);
        channel.notes.push_back(note);
    }
private:
    Channel& channel;
    Note note{};
    bool open = false;
};

// Follows the envelopes roughly: enough to know when a note can no longer be heard.
void sidNotes(Song& s) {
    static constexpr double attackMs[] = {2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000};
    const auto& t = s.sid;
    const double clock = t.recording.config.clock();
    s.channels.resize(t.frames.size() * sr::voices);
    for (size_t c = 0; c < t.frames.size(); ++c)
        for (int v = 0; v < sr::voices; ++v) {
            Roll roll(s.channels[c * sr::voices + size_t(v)]);
            double level = 0;
            bool rising = false;
            const auto& frames = t.frames[c];
            const size_t n = std::min(frames.size(), t.tickCycles.size());
            for (size_t i = 0; i < n; ++i) {
                const auto& f = frames[i].voice[v];
                const double at = (double(t.tickCycles[i]) - t.recording.start) / clock;
                const double next = i + 1 < n ? (double(t.tickCycles[i + 1]) - t.recording.start) / clock : at + 1 / t.info.playRate;
                const double ms = std::clamp((next - at) * 1000, .1, 200.);
                if (f.trigger) rising = true;
                if (!(f.control & sr::Gate)) rising = false;
                if (rising) {
                    level = std::min(1., level + ms / attackMs[f.ad >> 4]);
                } else {
                    const double floor = f.control & sr::Gate ? (f.sr >> 4) / 15. : 0;
                    const double decay = 3 * attackMs[f.control & sr::Gate ? f.ad & 15 : f.sr & 15];
                    if (level > floor) level = std::max(floor, level * std::exp(-4 * ms / decay));
                }
                const bool sounding = level > .04 && f.freq && (f.control & 0xf0) && !(f.control & sr::Test) && at >= 0;
                const float pitch = f.freq ? float(69 + 12 * std::log2(f.freq * clock / 16777216 / 440)) : 0.f;
                roll.tick(at, sounding, f.trigger, pitch, float(level), (f.control & sr::Noise) != 0);
                if (level >= 1) rising = false;
            }
            roll.close(s.recorded);
        }
}

void paulaNotes(Song& s) {
    const auto& t = s.module;
    const double clock = t.recording.clock();
    s.channels.resize(t.frames.size());
    for (size_t c = 0; c < t.frames.size(); ++c) {
        Roll roll(s.channels[c]);
        double position = 0;
        const auto& frames = t.frames[c];
        for (size_t i = 0; i < frames.size() && i + 1 < t.ticks.size(); ++i) {
            const auto& f = frames[i];
            const double at = t.ticks[i] / clock, length = (t.ticks[i + 1] - t.ticks[i]) / clock;
            if (f.trigger) position = 0;
            const bool plays = f.sample >= 0 && f.period > 0 && size_t(f.sample) < t.slots.slots.size();
            const auto* sample = plays ? &t.slots.slots[size_t(f.sample)] : nullptr;
            const bool sounding = plays && f.volume && (sample->loopLength || position < double(sample->data.size()));
            roll.tick(at, sounding, f.trigger, plays ? float(60 + 12 * std::log2(clock / f.period / sample->rate)) : 0.f, f.volume / 64.f, false);
            if (plays) position += length * clock / f.period;
        }
        roll.close(s.recorded);
    }
    while (s.channels.size() > pr::voices && s.channels.back().notes.empty()) s.channels.pop_back();
}

// From the registers alone: how the envelopes run decides when a note can no longer be heard.
void chipNotes(Song& s, const ar::Part& p, size_t first, std::vector<double>& gaps) {
    const auto reader = ar::Reader::of(s.arcade, p);
    const auto count = size_t(reader->count());
    std::vector<Roll> rolls;
    for (size_t v = 0; v < count; ++v) rolls.emplace_back(s.channels[first + v]);
    using Kind = ar::Kind;
    const bool opl = p.kind == Kind::Ym3812 || p.kind == Kind::Ym3526 || p.kind == Kind::Y8950 || p.kind == Kind::Ymf262 || p.kind == Kind::Ym2413;
    const double perSecond = p.kind == Kind::Ym2151 ? p.clock / 64 / 3 : p.kind == Kind::Ym2203 ? p.clock / 72 / 3 : opl ? p.clock / (p.kind == Kind::Ymf262 ? 288 : 72) / 4 : p.clock / 144 / 3; // steps of 3/32 dB
    std::vector<std::array<double, ar::maxOperators>> fall(count); // how far each envelope has gone down
    double now = 0;
    const auto show = [&](double at) {
        for (size_t i = 0; i < count; ++i) {
            const auto v = reader->voice(int(i));
            const bool struck = reader->struck(int(i));
            float level = v.level;
            if (v.shape == ar::Voice::Fm || (v.shape == ar::Voice::Noise && p.kind == Kind::Ym2151)) {
                if (struck) fall[i].fill(0);
                double least = 1024;
                for (int op = 0; op < v.operators; ++op) {
                    if (!ar::isCarrier(v, op)) continue;
                    const auto& o = v.op[size_t(op)];
                    const auto speed = [&](int rate) { const int e = std::min(63, 2 * rate + o.scale); return rate ? perSecond * std::exp2((e >> 2) - 11) * (4 + (e & 3)) / 8 : 0; };
                    double left = at - now, &f = fall[i][size_t(op)];
                    const double knee = o.sustain == 15 ? 992 : o.sustain * 32, quick = speed(o.decay);
                    if (f < knee && quick > 0) { const double needs = std::min(left, (knee - f) / quick); f += needs * quick; left -= needs; }
                    if (f >= knee) f += left * speed(o.second);
                    least = std::min(least, f + o.volume * 8);
                }
                level = std::clamp(1 - float(least) / 640, 0.f, 1.f);
            }
            rolls[i].tick(at, v.on && level > .1f, struck, v.pitch, level, v.shape == ar::Voice::Noise);
        }
        now = at;
    };
    const double finest = 1 / 240., end = s.arcade.end / ar::tickRate;
    double told = 0;
    const auto pass = [&](double at) { reader->pass(std::max(0., at - told)); told = std::max(told, at); };
    for (size_t i = 0; i <= p.writes.size();) {
        const double at = i < p.writes.size() ? p.writes[i].time / ar::tickRate : end;
        while (at - now > .05) { pass(now + .02); show(now + .02); } // so that a long note fades while nothing is written
        if (i == p.writes.size()) break;
        for (; i < p.writes.size() && p.writes[i].time / ar::tickRate < at + finest; ++i) {
            const auto& w = p.writes[i];
            pass(w.time / ar::tickRate);
            if (w.what == ar::Write::Register) reader->write(w.reg, w.value); else if (w.what == ar::Write::Memory) reader->load(p.memory[w.reg]);
        }
        if (at - now > .002) gaps.push_back(at - now);
        show(at);
    }
    for (auto& o : rolls) o.close(end);
}

void arcadeNotes(Song& s) {
    const auto& t = s.arcade;
    size_t all = 0;
    for (const auto& p : t.parts) all += size_t(ar::voicesOf(p));
    s.channels.resize(all);
    size_t at = 0;
    std::vector<double> gaps, most; // of the chip that says the most about the speed of the player
    for (const auto& p : t.parts) {
        const auto count = size_t(ar::voicesOf(p));
        const auto hits = ar::hitsOf(t, p);
        if (hits.empty()) { gaps.clear(); chipNotes(s, p, at, gaps); if (gaps.size() > most.size()) most = gaps; }
        else for (const auto& h : hits) {
            auto& c = s.channels[at];
            c.notes.push_back({float(h.start / ar::tickRate), float(h.end / ar::tickRate), h.pitch, .8f, false});
            c.low = std::min(c.low, h.pitch);
            c.high = std::max(c.high, h.pitch);
            c.longest = std::max(c.longest, c.notes.back().end - c.notes.back().start);
        }
        at += count;
    }
    if (!most.empty()) { std::nth_element(most.begin(), most.begin() + std::ptrdiff_t(most.size() / 2), most.end()); s.rate = 1 / most[most.size() / 2]; }
}

// The samples of an .mdx. Whoever stored them may have changed the signs in the name, or a server may have sent those that belong to it.
const std::vector<uint8_t>* samplesOf(pr::ModuleFile& f, const std::string& name) {
    if (const auto* exact = f.find(name)) return exact;
    const auto letters = [](const std::string& s) { std::string t; for (unsigned char c : core::lower(s)) if (std::isalnum(c) || c >= 0x80) t += char(c); return t; };
    const auto isPdx = [](const std::string& s) { return s.size() > 4 && core::lower(s.substr(s.size() - 4)) == ".pdx"; };
    const std::vector<uint8_t>* only = nullptr;
    int count = 0;
    for (const auto& [other, data] : f.others) {
        if (!isPdx(other)) continue;
        if (letters(other) == letters(name)) return &data;
        only = &data;
        ++count;
    }
    if (count == 1) return only;
    std::error_code ec;
    if (!f.folder.empty())
        for (std::filesystem::directory_iterator it(f.folder, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const auto other = core::toUtf8(it->path().filename());
            if (isPdx(other) && letters(other) == letters(name)) return f.find(other);
        }
    return nullptr;
}

bool looksLikeSid(const Source& f) {
    return f.data.size() > 0x76 && (!std::memcmp(f.data.data(), "PSID", 4) || !std::memcmp(f.data.data(), "RSID", 4));
}
}

std::string loadSong(const Source& from, const LoadOptions& o, Song& s, core::Progress* progress) {
    s = {};
    if (from.data.empty()) return "The file is empty.";
    const auto known = [&](int song) { return song >= 1 && size_t(song) <= from.lengths.size() ? from.lengths[size_t(song - 1)] : 0.; };
    const auto wanted = [&](int song) { return std::clamp((known(song) > 0 ? known(song) : o.endless) + fadeSeconds, 5., 3600.); };

    if (looksLikeSid(from)) {
        s.machine = Machine::C64;
        int song = o.song;
        if (!song) song = from.data[0x10] << 8 | from.data[0x11]; // the start song in the header
        const double all = wanted(song), run = o.seconds > 0 ? std::min(o.seconds, all) : all;
        const auto finish = [&](Song& s, bool last) {
            s.machine = Machine::C64;
            const auto& t = s.sid;
            s.title = t.info.title; s.author = t.info.author; s.released = t.info.released;
            s.format = std::string(t.info.is8580 ? "8580" : "6581") + (t.info.ntsc ? " NTSC" : " PAL") + (t.info.chips > 1 ? ", " + std::to_string(t.info.chips) + " SIDs" : "");
            s.songs = t.info.songs; s.song = t.info.song; s.rate = t.info.playRate;
            s.recorded = (t.recording.cycles - t.recording.start) / t.recording.config.clock();
            s.ended = t.ended;
            s.complete = last && (s.ended || run >= all);
            s.length = s.ended ? s.recorded : std::min(all, s.complete ? s.recorded : all);
            sidNotes(s);
        };
        const auto part = [&](sr::TuneAnalysis&& t) {
            auto early = std::make_shared<Song>();
            early->sid = std::move(t);
            finish(*early, false);
            o.partial(std::move(early));
        };
        if (!sr::analyseTune(from.data, o.song, run, s.sid, progress, o.partial ? o.every : 0, o.partial ? std::function<void(sr::TuneAnalysis&&)>(part) : nullptr))
            return s.sid.error.empty() ? "The tune cannot be played." : s.sid.error;
        finish(s, true);
        return {};
    }

    std::vector<uint8_t> plain;
    const bool packed = from.data.size() > 2 && from.data[0] == 0x1f && from.data[1] == 0x8b && pr::unpack(from.data, plain); // .vgz
    if (const auto& vgm = packed ? plain : from.data; ar::isVgm(vgm) || ar::isS98(vgm) || ar::isAtari(vgm) || ar::isSap(vgm, from.name) || ar::isSpectrum(vgm, from.name) || ar::isSpc(vgm) || ar::isConsole(vgm) || ar::isMdx(vgm, from.name)) {
        s.machine = Machine::Arcade;
        auto& t = s.arcade;
        const bool computer = !ar::isVgm(vgm) && !ar::isS98(vgm);
        const auto run = [&](int song) { return wanted(song) - fadeSeconds; };
        const ar::AtariOptions how{o.song, o.seconds, run, known};
        pr::ModuleFile beside; // it finds the samples of an .mdx
        const auto mdx = [&] {
            beside.name = from.name;
            beside.others = from.others;
            beside.folder = from.folder;
            const auto pdx = ar::pdxOf(vgm);
            return ar::readMdx(vgm, pdx.empty() ? nullptr : samplesOf(beside, pdx), how, t, progress);
        };
        if (const auto error = ar::isMdx(vgm, from.name) ? mdx() : ar::isConsole(vgm) ? ar::readConsole(vgm, how, t, progress) : ar::isSpc(vgm) ? ar::readSpc(vgm, how, t, progress) : ar::isSap(vgm, from.name) ? ar::readSap(vgm, from.name, how, t, progress) : ar::isSpectrum(vgm, from.name) ? ar::readSpectrum(vgm, from.name, how, t, progress) : computer ? ar::readAtari(vgm, how, t, progress) : ar::isS98(vgm) ? ar::readS98(vgm, t) : ar::readVgm(vgm, t); !error.empty()) return error;
        s.title = !from.title.empty() ? from.title : core::cleanUtf8(!t.title.empty() ? t.title : !t.game.empty() ? t.game : core::plainName(from.name).first);
        s.author = !from.author.empty() ? from.author : core::cleanUtf8(t.author);
        s.released = t.title.empty() && !t.game.empty() ? core::cleanUtf8(t.date) : core::cleanUtf8(t.game + (t.date.empty() || t.game.empty() ? "" : ", ") + t.date);
        s.format.clear();
        for (size_t i = 0; i < t.parts.size(); ++i) {
            size_t n = 1;
            while (i + n < t.parts.size() && t.parts[i + n].kind == t.parts[i].kind) ++n;
            s.format += (i ? ", " : "") + std::string(ar::nameOf(t.parts[i].kind));
            if (n > 1 && t.parts[i].kind != ar::Kind::Msm6258) s.format += " x " + std::to_string(n); // that one is a single chip, whose voices are mixed before
            i += n - 1;
        }
        if (!t.system.empty() && s.format.compare(0, t.system.size(), t.system) && t.system.compare(0, s.format.size(), s.format)) s.format += ", " + core::cleanUtf8(t.system);
        if (!t.silent.empty()) {
            s.remark = "stays silent: ";
            for (size_t i = 0; i < t.silent.size(); ++i) s.remark += (i ? ", " : "") + t.silent[i];
        }
        if (!computer || ar::isMdx(vgm, from.name)) t.gain = ar::evenGain(t); // the others are all of one machine, and have to stay the same when the rest arrives
        s.songs = t.songs; s.song = t.song;
        s.recorded = t.end / ar::tickRate;
        s.ended = !t.loops;
        s.complete = t.complete;
        s.length = t.length / ar::tickRate + (t.loops ? fadeSeconds : 0);
        arcadeNotes(s);
        if (t.rate > 0) s.rate = t.rate;
        return {};
    }

    s.machine = Machine::Amiga;
    pr::ModuleFile file;
    file.name = from.name;
    file.data = from.data;
    file.others = from.others;
    file.folder = from.folder;
    const double limit = std::max(longestModule, wanted(o.song ? o.song : 1)), run = o.seconds > 0 ? o.seconds : limit;
    const double tracked = o.seconds > 0 ? o.seconds : std::max(longestTracked, limit);
    if (!pr::analyseModule(file, o.song, run, tracked, s.module, progress)) return s.module.error.empty() ? "The module cannot be played." : s.module.error;
    const auto& t = s.module;
    s.title = from.title.empty() ? core::cleanUtf8(t.info.title) : from.title; s.format = core::cleanUtf8(t.info.format); s.remark = t.info.remark;
    s.names = t.names;
    s.author = from.author;
    s.songs = t.info.songs; s.song = t.info.song; s.rate = t.info.rate;
    s.recorded = t.recording.cycles / t.recording.clock();
    s.ended = t.ended;
    s.complete = s.ended || o.seconds <= 0 || run >= std::max(longestTracked, limit);
    if (known(s.song) > 0 && s.recorded > wanted(s.song)) s.ended = false; // a loop that somebody has measured
    s.length = s.ended ? s.recorded : std::min(s.complete ? s.recorded : 1e9, wanted(s.song));
    paulaNotes(s);
    return {};
}
}
