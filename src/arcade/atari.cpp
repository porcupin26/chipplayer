#include "arcade/atari.h"
#include "atariaudio/AtariMachine.h"
#include "atariaudio/timedb.h"
#include "atariaudio/ym2data.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace ar {
namespace {
using Bytes = std::vector<uint8_t>;
constexpr size_t largest = 16 << 20;            // of an unpacked file
constexpr size_t mostWrites = 12'000'000;       // a tune that plays samples through the volumes writes 50,000 a second
constexpr double fade = 4;                      // seconds to run beyond the end
constexpr double cpuClock = 8021247, frame = 313 * 512 / cpuClock; // of a television picture
constexpr double atariGain = 1.4;               // brings most tunes to the loudness of the other machines

uint32_t big(const Bytes& d, size_t at, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v = v << 8 | (at + size_t(i) < d.size() ? d[at + size_t(i)] : 0);
    return v;
}
bool says(const Bytes& d, size_t at, const char* text) { const auto n = std::strlen(text); return at + n <= d.size() && !std::memcmp(&d[at], text, n); }

// The next text up to its zero, from the letters of the west to UTF-8
std::string textAt(const Bytes& d, size_t& at) {
    std::string s;
    for (; at < d.size() && d[at]; ++at) {
        const auto c = d[at];
        if (s.size() > 200) continue;
        if (c < 0x80) s += char(c); else { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); }
    }
    ++at;
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

double hold(int callsPerSecond) { return frame * 50 / callsPerSecond; } // seconds from one call to the next, on the real machine

// Collects what goes to the YM2149, and leaves out what changes nothing.
class Collector final : public Ym2149c::Listener {
public:
    explicit Collector(std::vector<ar::Write>& w) : writes(w) { was.fill(-1); }
    void Wrote(int reg, uint8_t value) override {
        if (reg < 13 && was[size_t(reg)] == value) return;
        if (reg < 16) was[size_t(reg)] = value;
        if (writes.size() < mostWrites) writes.push_back({uint32_t(now), ar::Write::Register, uint16_t(reg), value});
    }
    bool full() const { return writes.size() >= mostWrites; }
    double now = 0; // ticks
private:
    std::vector<ar::Write>& writes;
    std::array<int, 16> was{};
};

// The part for a row of levels at a steady rate, which lie in the first bank
void addSamples(Recording& r, double rate) {
    if (r.banks[0].empty()) return;
    Part p;
    p.kind = Kind::Dac;
    p.clock = rate;
    p.streams.push_back({0, 0, uint32_t(r.banks[0].size() / 2), 2, false, false, false, rate, 0, 0});
    p.writes.push_back({0, Write::Stream, 0, 0});
    r.parts.push_back(std::move(p));
}
void put(Bytes& bank, int level) { bank.push_back(uint8_t(level)); bank.push_back(uint8_t(level >> 8)); }

// --- .ym -------------------------------------------------------------------------------------------------

// What happens between two calls of the play routine, driven by one of the timers
struct Effect {
    enum { None, Sid, Buzzer, Drum } type = None;
    double next = 0, period = 0;        // ticks
    int voice = 0;
    uint8_t value = 0;
    bool up = false;
    const uint8_t* data = nullptr;
    size_t size = 0, at = 0;

    void time(int divider, int count, double now) {
        static constexpr int by[8] = {0, 4, 10, 16, 50, 64, 100, 200};
        const bool ran = period > 0;
        period = by[divider & 7] * double(count ? count : 256) / 2457600 * tickRate;
        if (!ran) next = now + period;
    }
    void stop() { type = None; period = 0; }
};

class YmFile {
public:
    YmFile(const Bytes& from, Recording& to, core::Progress* p) : d(from), r(to), progress(p) {}

    std::string read() {
        if (says(d, 0, "YM2!") || says(d, 0, "YM3!") || says(d, 0, "YM3b")) {
            const bool loop = d[3] == 'b';
            frames = (d.size() - 4 - (loop ? 4 : 0)) / 14;
            first = 4;
            mixed = true;
            old = d[2] == '2';
            if (loop) { const size_t e = d.size() - 4; again = big(d, e, 4); if (again >= frames) again = size_t(d[e] | d[e + 1] << 8 | d[e + 2] << 16) | size_t(d[e + 3]) << 24; }
            return registers();
        }
        if (!says(d, 4, "LeOnArD!")) return "This kind of YM file cannot be played.";
        size_t at = 12;
        const auto next = [&](int bytes) { const auto v = big(d, at, bytes); at += size_t(bytes); return v; };
        const auto names = [&] { r.title = textAt(d, at); r.author = textAt(d, at); r.by = textAt(d, at); };
        if (says(d, 0, "YM5!") || says(d, 0, "YM6!")) {
            frames = next(4);
            const auto flags = next(4);
            const auto samples = next(2);
            clock = next(4);
            rate = int(next(2));
            again = next(4);
            at += next(2);
            if (samples > 64) return "The file is damaged.";
            for (uint32_t i = 0; i < samples; ++i) {
                const auto size = next(4);
                if (size > d.size() || at + size > d.size()) return "The file is damaged.";
                drums.emplace_back(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + size));
                static constexpr uint8_t steps[16] = {0, 7, 9, 10, 11, 12, 12, 13, 13, 13, 14, 14, 14, 15, 15, 15}; // as Mad Max did it
                if (!(flags & 4)) for (auto& b : drums.back()) b = steps[b >> 4];
                at += size;
            }
            names();
            first = at;
            mixed = flags & 1;
            stride = 16;
            six = d[2] == '6';
            return registers();
        }
        if (says(d, 0, "MIX1")) return mix(at);
        if (says(d, 0, "YMT1") || says(d, 0, "YMT2")) return tracker(at);
        return "This kind of YM file cannot be played.";
    }

private:
    const Bytes& d;
    Recording& r;
    core::Progress* progress;
    size_t frames = 0, again = 0, first = 0, stride = 14;
    bool mixed = false, old = false, six = false; // mixed: all of the first register, then all of the second...
    double clock = 2000000;
    int rate = 50;
    std::vector<Bytes> drums;

    int of(size_t f, int reg) const {
        const size_t at = first + (mixed ? frames * size_t(reg) + f : f * stride + size_t(reg));
        return at < d.size() ? d[at] : 0;
    }
    bool sane() { return frames && frames < 4'000'000 && rate > 0 && rate <= 2000 && first < d.size() && double(frames) / rate <= 3600; }
    void finish(double seconds, double played) {
        r.length = uint32_t(seconds * tickRate);
        r.end = uint32_t(played * tickRate);
        r.loops = true;
        r.rate = rate;
    }

    std::string registers() {
        if (!sane() || clock < 100000 || clock > 16e6) return "The file is damaged.";
        if (again >= frames) again = 0;
        Part p;
        p.kind = Kind::AtariSt;
        p.clock = clock;
        Collector out(p.writes);
        const double step = (clock == 2000000 ? hold(rate) : 1. / rate) * tickRate; // files of the CPC and the Spectrum have other clocks
        std::array<Effect, 2> effects;
        const size_t all = frames + size_t(fade * rate) + 1;
        size_t f = 0;
        for (size_t n = 0; n < all && !out.full(); ++n) {
            out.now = double(n) * step;
            if (old) call2(f, effects[0], out); else call(f, effects, out);
            const double end = double(n + 1) * step;
            for (;;) {
                Effect* soonest = nullptr;
                for (auto& e : effects) if (e.type && e.period > 0 && e.next < end && (!soonest || e.next < soonest->next)) soonest = &e;
                if (!soonest) break;
                auto& e = *soonest;
                out.now = e.next;
                e.next += e.period;
                switch (e.type) {
                case Effect::Sid: e.up = !e.up; out.Wrote(8 + e.voice, e.up ? e.value : 0); break;
                case Effect::Buzzer: out.Wrote(13, e.value); break;
                case Effect::Drum: if (e.at < e.size) out.Wrote(8 + e.voice, e.data[e.at++] & 15); else e.stop(); break;
                default: break;
                }
            }
            if (++f >= frames) f = again;
        }
        r.parts.push_back(std::move(p));
        finish(double(frames) * step / tickRate, double(all) * step / tickRate);
        return {};
    }

    void call(size_t f, std::array<Effect, 2>& effects, Collector& out) {
        static constexpr int codes[2] = {1, 3}, dividers[2] = {6, 8}, counts[2] = {14, 15};
        static constexpr uint8_t masks[14] = {255, 15, 255, 15, 255, 15, 31, 63, 31, 31, 31, 255, 255, 15};
        uint32_t skip = 0;
        int mixer = of(f, 7);
        for (size_t i = 0; i < 2 && stride == 16; ++i) {
            auto& e = effects[i];
            const int code = of(f, codes[i]), voice = (code >> 4 & 3) - 1, kind = six ? code >> 6 : i ? 1 : 0, divider = of(f, dividers[i]) >> 5, count = of(f, counts[i]);
            if (voice >= 0 && divider) {
                const int value = of(f, 8 + voice);
                if (kind == 0 || kind == 3) {
                    if (e.type == Effect::Drum) e.stop();
                    e.type = kind ? Effect::Buzzer : Effect::Sid;
                    e.voice = voice;
                    e.value = uint8_t(value & 15);
                    e.time(divider, count, out.now);
                    skip |= 1u << (8 + voice);
                    if (kind == 3) { skip &= ~(1u << (8 + voice)); } // the voice listens to the envelope
                } else if (kind == 1 && size_t(value & 31) < drums.size()) {
                    const auto& drum = drums[size_t(value & 31)];
                    e.type = Effect::Drum;
                    e.voice = voice;
                    e.data = drum.data();
                    e.size = drum.size();
                    e.at = 0;
                    e.time(divider, count, out.now);
                }
            } else if (e.type != Effect::Drum) e.stop();
            if (e.type == Effect::Drum) { skip |= 1u << (8 + e.voice); mixer |= 9 << e.voice; }
        }
        out.Wrote(7, uint8_t(mixer & 63));
        skip |= 1u << 7;
        if (!of(f, 11) && !of(f, 12)) { // some files set the envelope's speed one call too late
            out.Wrote(11, 255);
            out.Wrote(12, 255);
            skip |= 3u << 11;
        }
        for (int reg = 0; reg < 13; ++reg) {
            if (skip >> reg & 1) continue;
            int value = of(f, reg) & masks[reg];
            for (const auto& e : effects) if (e.type == Effect::Buzzer && reg == 8 + e.voice) value = 16;
            out.Wrote(reg, uint8_t(value));
        }
        if (of(f, 13) != 255) out.Wrote(13, uint8_t(of(f, 13) & 15));
    }

    // Tunes of Mad Max, which bring no samples: these are his
    void call2(size_t f, Effect& e, Collector& out) {
        if (of(f, 13) != 255) { out.Wrote(11, uint8_t(of(f, 11))); out.Wrote(12, 0); out.Wrote(13, 10); }
        if (const int n = of(f, 10) & 127, count = of(f, 12); of(f, 10) & 128 && count && n < 40) {
            e.type = Effect::Drum;
            e.voice = 2;
            e.data = ym2Bank + ym2BankOffsets[n];
            e.size = std::min<size_t>(ym2BankLens[n], sizeof ym2Bank - ym2BankOffsets[n]);
            e.at = 0;
            e.time(1, count, out.now);
        }
        const bool drum = e.type == Effect::Drum;
        static constexpr uint8_t masks[11] = {255, 15, 255, 15, 255, 15, 31, 63, 31, 31, 31};
        for (int reg = 0; reg <= (drum ? 9 : 10); ++reg) out.Wrote(reg, uint8_t((of(f, reg) | (drum && reg == 7 ? 0x24 : 0)) & masks[reg]));
    }

    // Pieces of one long sample, each with a rate of its own
    std::string mix(size_t at) {
        constexpr double to = 44100;
        const bool isSigned = big(d, at, 4) & 1;
        const size_t pieces = big(d, at + 8, 4);
        at += 12;
        if (!pieces || pieces > d.size() / 12) return "The file is damaged.";
        const size_t list = at;
        at += pieces * 12;
        r.title = textAt(d, at); r.author = textAt(d, at); r.by = textAt(d, at);
        for (size_t i = 0; i < pieces; ++i) {
            const size_t from = at + big(d, list + i * 12, 4), size = big(d, list + i * 12 + 4, 4);
            const auto repeat = std::clamp<uint32_t>(big(d, list + i * 12 + 8, 2), 1, 16), speed = big(d, list + i * 12 + 10, 2);
            if (!size || !speed || size > d.size() || from + size > d.size()) return "The file is damaged.";
            const auto level = [&](size_t k) { return int(int8_t(d[from + k] ^ (isSigned ? 0 : 128))) * 128; };
            for (uint32_t n = 0; n < repeat; ++n)
                for (double x = 0; x < double(size); x += speed / to) {
                    const auto k = size_t(x);
                    const double part = x - double(k);
                    put(r.banks[0], int(level(k) * (1 - part) + level(std::min(k + 1, size - 1)) * part));
                    if (r.banks[0].size() > size_t(to) * 2 * 1200) return "The tune is too long.";
                }
        }
        const double seconds = double(r.banks[0].size()) / 2 / to;
        rate = 50;
        finish(seconds, seconds);
        r.loops = false;
        addSamples(r, to);
        return {};
    }

    // A tracker for samples, up to eight voices
    std::string tracker(size_t at) {
        constexpr double to = 44100;
        const auto next = [&](int bytes) { const auto v = big(d, at, bytes); at += size_t(bytes); return v; };
        struct Sample { size_t from, size, again; };
        struct Voice { const Sample* of = nullptr; double at = 0, speed = 0; int volume = 0; bool loop = false; };
        const bool second = d[3] == '2';
        const auto count = next(2);
        rate = int(next(2));
        frames = next(4);
        again = next(4);
        const auto samples = next(2), flags = next(4);
        r.title = textAt(d, at); r.author = textAt(d, at); r.by = textAt(d, at);
        if (!count || count > 8 || samples > 64) return "The file is damaged.";
        std::vector<Sample> all;
        for (uint32_t i = 0; i < samples; ++i) {
            Sample s{0, next(2), 0};
            if (second) { const auto repeat = next(2); next(2); s.again = repeat && repeat <= s.size ? s.size - repeat : 0; }
            s.from = at;
            at += s.size;
            all.push_back(s);
        }
        first = at;
        stride = count * 4;
        mixed = flags & 1;
        if (!sane()) return "The file is damaged.";
        if (again >= frames) again = 0;
        std::vector<Voice> voices(count);
        const double step = hold(rate) * to;
        const size_t whole = frames + size_t(fade * rate) + 1;
        if (double(whole) * step > to * 1200) return "The tune is too long.";
        const auto level = [&](const Sample& s, size_t k) { return double(int8_t((s.from + k < d.size() ? d[s.from + k] : 128) ^ (flags & 2 ? 0 : 128))); };
        size_t f = 0;
        for (size_t n = 0; n < whole; ++n) {
            for (uint32_t i = 0; i < count; ++i) {
                auto& v = voices[i];
                const int b = int(i) * 4, note = of(f, b), how = of(f, b + 1), speed = of(f, b + 2) << 8 | of(f, b + 3);
                if (!speed) { v.of = nullptr; continue; }
                v.speed = double(speed << (second ? flags >> 28 : 0)) / to;
                v.loop = how & 64;
                v.volume = (how & 63) * 64 / 63;
                if (note != 255) { v.of = size_t(note) < all.size() && all[size_t(note)].size ? &all[size_t(note)] : nullptr; v.at = 0; }
            }
            for (auto left = size_t(double(n + 1) * step) - size_t(double(n) * step); left; --left) {
                double sum = 0;
                for (auto& v : voices) {
                    if (!v.of) continue;
                    const auto k = size_t(v.at);
                    const double part = v.at - double(k);
                    sum += (level(*v.of, k) * (1 - part) + level(*v.of, k + 1 < v.of->size ? k + 1 : v.loop ? v.of->again : k) * part) * v.volume;
                    v.at += v.speed;
                    if (v.at < double(v.of->size)) continue;
                    if (v.loop) v.at = double(v.of->again) + std::fmod(v.at - double(v.of->size), double(v.of->size - v.of->again)); else v.of = nullptr;
                }
                put(r.banks[0], int(std::clamp(sum, -32768., 32767.)));
            }
            if (progress && progress->cancel) return "Stopped.";
            if (++f >= frames) f = again;
        }
        finish(double(frames) * step / to, double(whole) * step / to);
        addSamples(r, to);
        return {};
    }
};

// --- .sndh -----------------------------------------------------------------------------------------------

std::string readSndh(const Bytes& d, const AtariOptions& o, Recording& r, core::Progress* progress) {
    constexpr int mostSongs = 128;
    const size_t end = std::min<size_t>(d.size(), d[1] ? d[1] + 2u : big(d, 2, 2) + 2);
    int songs = 1, start = 1, rate = 50;
    std::array<double, mostSongs> seconds{};
    std::array<uint32_t, mostSongs> frames{};
    bool exact = false;
    for (size_t at = 16; at + 4 <= end;) {
        const auto number = [&] { size_t p = at + 2; const auto t = textAt(d, p); at = p; return std::atoi(t.c_str()); };
        const auto text = [&](std::string& to) { at += 4; to = textAt(d, at); };
        if (says(d, at, "#!SN")) at += 4 + size_t(songs) * 2;
        else if (says(d, at, "#!")) start = number();
        else if (says(d, at, "TITL")) text(r.title);
        else if (says(d, at, "COMM")) text(r.author);
        else if (says(d, at, "RIPP")) text(r.by);
        else if (says(d, at, "YEAR")) text(r.date);
        else if (says(d, at, "CONV")) { std::string t; text(t); }
        else if (says(d, at, "##")) {
            const auto digit = [&](size_t i) { return d[i] >= '0' && d[i] <= '9' ? d[i] - '0' : 0; };
            songs = digit(at + 2) * 10 + digit(at + 3);
            if (songs < 1 || songs > mostSongs) songs = 1;
            at += 4;
        } else if (says(d, at, "TIME")) {
            at += 4;
            at += at & 1;
            for (int i = 0; i < songs; ++i, at += 2) seconds[size_t(i)] = big(d, at, 2);
        } else if (says(d, at, "FRMS")) {
            at += 4;
            for (int i = 0; i < songs; ++i, at += 4) frames[size_t(i)] = big(d, at, 4);
            exact = true;
        } else if (says(d, at, "HDNS")) break;
        else if (says(d, at, "TA") || says(d, at, "TB") || says(d, at, "TC") || says(d, at, "TD") || says(d, at, "!V")) { if (const int n = number(); n > 0) rate = n; }
        else ++at;
    }
    rate = std::clamp(rate, 1, 2000);
    if (!exact) timedbSearch(d.data(), uint32_t(d.size()), frames.data(), mostSongs);
    r.songs = songs;
    r.song = o.song >= 1 && o.song <= songs ? o.song : std::clamp(start, 1, songs);
    r.rate = rate;

    const auto which = size_t(r.song - 1);
    const double step = std::floor(hold(rate) * tickRate);
    double length = o.known ? o.known(r.song) : 0;
    if (length <= 0) length = frames[which] ? frames[which] * step / tickRate : seconds[which];
    if (length <= 0) length = o.run ? o.run(r.song) : 180;
    length = std::clamp(length, 1., 3600.);
    const double all = (length + fade) * tickRate, run = o.seconds > 0 ? std::min(all, o.seconds * tickRate) : all;

    constexpr uint32_t place = 0x10002;         // where AtariAudio puts them: some need this very one
    constexpr double dacRate = 25033;           // half of what the STE can do; faster ones are pairs that belong together
    Part p;
    p.kind = Kind::AtariSt;
    p.clock = 2000000;
    Collector out(p.writes);
    const auto machine = std::make_unique<AtariMachine>();
    if (!machine->Startup(uint32_t(tickRate)) || !machine->Upload(d.data(), place, uint32_t(d.size()))) return "The tune does not fit into the machine.";
    machine->Listen(&out);
    if (!machine->Jsr(place, uint32_t(r.song))) return "The tune does not start.";
    auto& bank = r.banks[0];
    const auto hear = [&](double until, int level) { // the samples up to there
        const auto n = size_t(until / tickRate * dacRate) + 1;
        if (bank.empty() && !level) return;
        if (bank.empty()) bank.reserve(size_t(run / tickRate * dacRate + 2) * 2);
        for (size_t i = bank.size() / 2; i < n; ++i) put(bank, level);
    };
    double now = 0;
    while (now < run && !out.full()) {
        out.now = now;
        if (!machine->PlayerTick(place + 8)) { // it has crashed: what has been heard is all there is
            if (now < tickRate) return "The tune stops at once.";
            length = std::min(length, now / tickRate);
            break;
        }
        for (double left = step; left > 0;) {
            const auto quiet = double(machine->Quiet());
            const double n = std::min(left, quiet);
            const int level = machine->DacLevel();
            if (!bank.empty() || level) {
                if (bank.empty() && now > 0) bank.assign(size_t(now / tickRate * dacRate) * 2, 0);
                hear(now + n - 1, level);
            }
            if (n < quiet) { machine->Skip(uint32_t(n)); now += n; }
            else { machine->Skip(uint32_t(n - 1)); now += n; out.now = now; machine->Step(); }
            left -= n;
        }
        if (machine->Lost() > 200) return "The tune does not run on this machine.";
        if (progress) {
            progress->done = float(now / all);
            if (progress->cancel) return "Stopped.";
        }
    }
    r.parts.push_back(std::move(p));
    addSamples(r, dacRate);
    r.length = uint32_t(std::min(length * tickRate, out.full() ? now : 1e18));
    r.end = uint32_t(now);
    r.loops = true;
    r.complete = run >= all || now < run;
    return {};
}
}

// --- unpacking -------------------------------------------------------------------------------------------

// Pack-Ice 2.4. It is read and written from the end to the beginning.
Bytes unpackIce(const Bytes& d) {
    if (!says(d, 0, "ICE!") && !says(d, 0, "Ice!")) return {};
    const size_t size = big(d, 8, 4);
    size_t from = std::min<size_t>(big(d, 4, 4), d.size());
    if (!size || size > largest || from <= 12) return {};
    Bytes out(size);
    size_t to = size;
    uint32_t bits = 0;
    int left = 0;
    bool bad = false;
    const auto byte = [&]() -> uint8_t { if (from <= 12) { bad = true; return 0; } return d[--from]; };
    const auto take = [&](int n) {
        int v = 0;
        for (; n > 0; --n) {
            if (!left) { bits = byte(); left = 8; }
            v = v << 1 | (bits >> 7 & 1);
            bits = bits << 1;
            --left;
        }
        return v;
    };
    bits = byte(); // the lowest bit that is set marks where the first ones end
    if (!bits) return {};
    left = 8;
    { uint32_t b = bits; while (!(b & 1)) { b >>= 1; --left; } --left; }
    while (!bad) {
        if (take(1)) {
            static constexpr int wide[6] = {1, 2, 2, 3, 8, 15}, most[6] = {1, 3, 3, 7, 255, 32768}, base[6] = {1, 2, 5, 8, 15, 270};
            int i = 0, n = take(wide[0]);
            while (i < 5 && n == most[i]) { ++i; n = take(wide[i]); }
            for (n += base[i]; n > 0 && to; --n) out[--to] = byte();
            if (!to) return bad ? Bytes{} : out;
        }
        static constexpr int wide[5] = {0, 0, 1, 2, 10}, base[5] = {0, 1, 2, 4, 8};
        int i = 0, away = 0;
        while (i < 4 && take(1)) ++i;
        int n = base[i] + take(wide[i]);
        if (n) {
            static constexpr int farWide[3] = {8, 5, 12}, farBase[3] = {32, 0, 288};
            int k = 0;
            while (k < 2 && take(1)) ++k;
            away = farBase[k] + take(farWide[k]);
            if (away) away += n;
        } else if (take(1)) away = 64 + take(9);
        else away = take(6);
        size_t source = to + size_t(away) + 1 + 0;
        for (n += 2; n > 0 && to; --n) {
            --source;
            const uint8_t b = source < size ? out[source] : 0;
            out[--to] = b;
        }
        if (!to) return bad ? Bytes{} : out;
    }
    return {};
}

namespace {
struct Bits { // the highest first
    const Bytes& d;
    size_t at, end;
    uint32_t have = 0;
    int left = 0, beyond = 0;
    int one() {
        if (!left) { if (at < end) have = d[at++]; else { have = 0; ++beyond; } left = 8; }
        return have >> --left & 1;
    }
    int take(int n) { int v = 0; while (n-- > 0) v = v << 1 | one(); return v; }
};
struct Codes { // Huffman's, from their lengths alone
    std::array<int, 17> count{};
    std::vector<int> sorted;
    int only = -1;
    void build(const std::vector<int>& lengths) {
        count.fill(0);
        sorted.clear();
        only = -1;
        for (int n = 1; n <= 16; ++n) for (size_t i = 0; i < lengths.size(); ++i) if (lengths[i] == n) { sorted.push_back(int(i)); ++count[size_t(n)]; }
    }
    int read(Bits& b) const {
        if (only >= 0) return only;
        int code = 0, first = 0, index = 0;
        for (size_t n = 1; n <= 16; ++n) {
            code |= b.one();
            if (code - first < count[n]) return sorted[size_t(index + code - first)];
            index += count[n];
            first = (first + count[n]) << 1;
            code <<= 1;
        }
        return -1;
    }
};
}

Bytes unpackLh(const Bytes& d, size_t at, size_t size, int method) {
    if (method < 4 || method > 7 || !size || size > largest || at >= d.size()) return {};
    const int places = method == 4 ? 13 : method == 5 ? 14 : method == 6 ? 16 : 17, placeBits = method < 6 ? 4 : 5;
    Bits b{d, at, d.size()}; // the size that the header gives is sometimes wrong
    Codes letters, far, small;
    const auto lengths = [&](Codes& to, int most, int wide, int special) {
        std::vector<int> n(size_t(most), 0);
        const int have = b.take(wide);
        if (!have) { const int only = b.take(wide); to.build(n); to.only = only; return only < most; }
        if (have > most) return false;
        for (int i = 0; i < have;) {
            int v = b.take(3);
            if (v == 7) while (b.one()) if (++v > 16) return false;
            n[size_t(i++)] = v;
            if (i == special) i += b.take(2);
        }
        to.build(n);
        return true;
    };
    Bytes out;
    out.reserve(size);
    for (int block = 0; out.size() < size && b.beyond < 8;) {
        if (!block) {
            block = b.take(16);
            if (!block) block = 65536;
            if (!lengths(small, 19, 5, 3)) return {};
            std::vector<int> n(510, 0);
            const int have = b.take(9);
            if (!have) { const int only = b.take(9); letters.build(n); letters.only = only; if (only >= 510) return {}; }
            else {
                if (have > 510) return {};
                for (int i = 0; i < have;) {
                    const int c = small.read(b);
                    if (c < 0) return {};
                    if (c > 2) n[size_t(i++)] = c - 2; else i += c == 0 ? 1 : c == 1 ? b.take(4) + 3 : b.take(9) + 20;
                }
                letters.build(n);
            }
            if (!lengths(far, places, placeBits, -1)) return {};
        }
        --block;
        const int c = letters.read(b);
        if (c < 0) return {};
        if (c < 256) { out.push_back(uint8_t(c)); continue; }
        int p = far.read(b);
        if (p < 0) return {};
        if (p > 1) p = (1 << (p - 1)) + b.take(p - 1);
        for (int n = c - 253; n > 0 && out.size() < size; --n) out.push_back(size_t(p) < out.size() ? out[out.size() - size_t(p) - 1] : ' ');
    }
    return out.size() == size ? out : Bytes{};
}

Bytes unpackLha(const Bytes& d) {
    if (d.size() < 24 || d[2] != '-' || d[3] != 'l' || d[4] != 'h' || d[6] != '-') return {};
    const auto little = [&](size_t at, int n) { uint32_t v = 0; while (n-- > 0) v = v << 8 | (at + size_t(n) < d.size() ? d[at + size_t(n)] : 0); return v; };
    const int method = d[5] - '0', level = d[20];
    const size_t size = little(11, 4);
    size_t at = level == 2 ? little(0, 2) : d[0] + 2u;
    if (level == 1) for (size_t extra = little(at - 2, 2); extra && at < d.size(); extra = little(at - 2, 2)) at += extra;
    if (level > 2 || !size || size > largest || at >= d.size()) return {};
    if (!method) return at + size <= d.size() ? Bytes(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + size)) : Bytes{};
    return unpackLh(d, at, size, method);
}

// --- which one is it -------------------------------------------------------------------------------------

namespace {
bool isYm(const Bytes& d) { return d.size() > 32 && (says(d, 0, "YM2!") || says(d, 0, "YM3!") || says(d, 0, "YM3b") || says(d, 4, "LeOnArD!")); }
bool isSndh(const Bytes& d) { return d.size() > 32 && d[0] == 0x60 && says(d, 12, "SNDH"); }
}

bool isAtari(const Bytes& d) {
    if (isYm(d) || isSndh(d)) return true;
    if (says(d, 0, "ICE!") || says(d, 0, "Ice!")) return isSndh(unpackIce(d));
    return says(d, 2, "-lh") && isYm(unpackLha(d));
}

std::string readAtari(const Bytes& packed, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r = {};
    r.gain = atariGain;
    Bytes plain = says(packed, 2, "-lh") ? unpackLha(packed) : unpackIce(packed);
    const Bytes& d = plain.empty() ? packed : plain;
    if (isYm(d)) return YmFile(d, r, progress).read();
    if (isSndh(d)) return readSndh(d, o, r, progress);
    return "The file is damaged.";
}
}
