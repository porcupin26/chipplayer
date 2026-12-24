#include "arcade/mdx.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace ar {
namespace {
using Bytes = std::vector<uint8_t>;

constexpr double clockRate = 4000000;           // of the YM2151, whose second timer gives the beat
constexpr double fade = 3;                      // seconds
constexpr double longest = 1200;                // seconds to look for the place where a song begins again
constexpr size_t mostWrites = 4000000, mostSamples = 96 << 20;
constexpr int fmVoices = 8, allVoices = 16;

// --- the file -----------------------------------------------------------------------------------------------

struct Layout {
    size_t title = 0, pdx = 0, base = 0;        // where the title ends, where the name of the other file and the score begin
    size_t voices = 0;                          // the sounds, 27 bytes each
    std::array<size_t, allVoices> tracks{};
    int count = 0;
};

int word(const Bytes& d, size_t at) { return at + 1 < d.size() ? d[at] << 8 | d[at + 1] : 0; }
int offset(const Bytes& d, size_t at) { return int16_t(word(d, at)); }

bool layoutOf(const Bytes& d, Layout& l) {
    size_t at = 0;
    while (at < d.size() && d[at] != 0x1a && at < 4096) ++at; // no letter of a Japanese text has such a byte
    if (at >= d.size() || d[at] != 0x1a) return false;
    l.title = at;
    ++at;
    static constexpr char marked[] = "\0crypt\r\n\x1a"; // the songs of one game have this between, though nothing in them is hidden
    if (at + 9 < d.size() && !std::memcmp(&d[at], marked, 9)) at += 9;
    l.pdx = at;
    while (at < d.size() && d[at] && at < l.pdx + 256) ++at;
    if (at >= d.size() || d[at]) return false;
    l.base = ++at;
    if (at + 20 > d.size()) return false;
    l.voices = l.base + size_t(word(d, at));
    const int first = word(d, at + 2);
    l.count = std::min(first, word(d, at)) >= 2 + 2 * allVoices ? allVoices : fmVoices + 1; // whatever comes first, the notes or the sounds
    for (int i = 0; i < l.count; ++i) l.tracks[size_t(i)] = l.base + size_t(word(d, at + 2 + 2 * size_t(i)));
    return first >= 2 + 2 * (fmVoices + 1) && l.tracks[0] < d.size() && l.voices <= d.size();
}

// The titles are in Shift JIS. The player's letters are those of the West, so only what can be written with them is kept:
// letters, digits and signs, also in their wide form. Returns nothing when that is not most of the title.
std::string western(const Bytes& d, size_t end) {
    std::string s;
    int lost = 0;
    for (size_t i = 0; i < end; ++i) {
        const int c = d[i];
        if (c >= 0x20 && c < 0x7f) { s += char(c); continue; }
        if (c < 0x20) { if (!s.empty() && s.back() != ' ') s += ' '; continue; }
        if (c >= 0xa0 && c < 0xe0) { ++lost; continue; } // narrow kana
        const int next = i + 1 < end ? d[++i] : 0;
        if (c == 0x82 && next >= 0x4f && next <= 0x58) s += char('0' + next - 0x4f);
        else if (c == 0x82 && next >= 0x60 && next <= 0x79) s += char('A' + next - 0x60);
        else if (c == 0x82 && next >= 0x81 && next <= 0x9a) s += char('a' + next - 0x81);
        else if (c == 0x81) {
            static constexpr std::pair<int, char> signs[] = {{0x40, ' '}, {0x43, ','}, {0x44, '.'}, {0x46, ':'}, {0x47, ';'}, {0x48, '?'}, {0x49, '!'}, {0x5e, '/'}, {0x60, '~'}, {0x65, '\''}, {0x66, '\''}, {0x67, '"'}, {0x68, '"'},
                {0x69, '('}, {0x6a, ')'}, {0x6d, '['}, {0x6e, ']'}, {0x75, '"'}, {0x76, '"'}, {0x77, '"'}, {0x78, '"'}, {0x7b, '+'}, {0x7c, '-'}, {0x5b, '-'}, {0x5c, '-'}, {0x5d, '-'}, {0x81, '='}, {0x93, '%'}, {0x94, '#'}, {0x95, '&'}, {0x96, '*'}};
            for (const auto& [code, sign] : signs) if (code == next) s += sign;
        } else ++lost;
    }
    std::string tidy;
    for (char c : s) if (c != ' ' || (!tidy.empty() && tidy.back() != ' ')) tidy += c;
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    const auto letters = std::count_if(tidy.begin(), tidy.end(), [](unsigned char c) { return std::isalnum(c) != 0; });
    return letters >= 2 && letters > 2 * lost ? tidy : "";
}

// --- the samples -------------------------------------------------------------------------------------------

// Turns the samples into rows of numbers, one row for each voice, as loud as they are played there.
class Samples {
public:
    explicit Samples(const Bytes* pdx) : file(pdx) {}
    struct Place { uint32_t from = 0, count = 0; double rate = 0; };

    static constexpr double rates[] = {3906.25, 5208.33, 7812.5, 10416.67, 15625, 15625, 15625, 0}; // the last two but one: 16 and 8 bits, unpacked
    // Volumes from 0 to 15, of which 8 is the sample's own
    static constexpr int volumes[] = {2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80};
    static constexpr int scale = 3;             // of 12 bits, so that the loudest still fits into 16

    Place find(Bytes& row, int voice, int bank, int note, int speed, int volume, bool single) {
        if (!file || note < 0 || note >= 96 || rates[speed & 7] <= 0) return {};
        const auto key = std::array<int, 5>{voice, bank, note, speed, volume};
        if (const auto it = known.find(key); it != known.end()) return it->second;
        auto& place = known[key];
        const size_t at = size_t(bank * 96 + note) * 8;
        if (at + 8 > file->size()) return place;
        const auto four = [&](size_t i) { return size_t(word(*file, i)) << 16 | size_t(word(*file, i + 2)); };
        const size_t from = four(at);
        size_t size = four(at + 4);
        size = single ? std::min(size & 0xffff, size_t(0xff00)) : size & 0xffffff;
        if (!size || from >= file->size()) return place;
        size = std::min(size, file->size() - from);
        if (used > mostSamples) return place;
        place.from = uint32_t(row.size());
        place.rate = rates[speed & 7];
        const auto put = [&](int v) {
            v = std::clamp(v * volumes[volume & 15] * scale / 16, -32768, 32767);
            row.push_back(uint8_t(v));
            row.push_back(uint8_t(v >> 8));
        };
        const uint8_t* d = file->data() + from;
        if (speed == 5) for (size_t i = 0; i + 1 < size; i += 2) put(std::clamp(int(int16_t(d[i] << 8 | d[i + 1])), -2047, 2047));
        else if (speed == 6) for (size_t i = 0; i < size; ++i) put(int8_t(d[i]));
        else {
            static constexpr int steps[] = {16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};
            static constexpr int moves[] = {-1, -1, -1, -1, 2, 4, 6, 8};
            int now = 0, step = 0;
            for (size_t i = 0; i < 2 * size; ++i) {
                const int code = i & 1 ? d[i / 2] >> 4 : d[i / 2] & 15, by = steps[step];
                const int change = (by >> 3) + (code & 1 ? by >> 2 : 0) + (code & 2 ? by >> 1 : 0) + (code & 4 ? by : 0);
                now = std::clamp(code & 8 ? now - change : now + change, -2047, 2047);
                step = std::clamp(step + moves[code & 7], 0, 48);
                put(now);
            }
        }
        place.count = (uint32_t(row.size()) - place.from) / 2;
        used += row.size() - place.from;
        return place;
    }
private:
    const Bytes* file;
    std::map<std::array<int, 5>, Place> known;
    size_t used = 0;
};

// --- the driver ---------------------------------------------------------------------------------------------

// A value that swings by itself while a note is held, for the pitch or the volume
struct Swing {
    bool on = false;
    int form = 0;                               // 1: saw, 2: square, 3: triangle, 4: at random
    uint16_t period = 0, first = 0, left = 0;   // beats to the turn; the first time it may be shorter
    int32_t step = 0, now = 0;                  // the step changes its sign
    int32_t firstStep = 0, start = 0;
    void restart() { left = first; step = firstStep; now = start; }
};

struct Track {
    size_t at = 0;
    bool used = false, ended = false, looped = false;
    int sound = -1;                             // where the present one lies in the file
    bool newSound = false, newPan = false;
    int bank = 0;                               // of samples
    int volume = 8;                             // 0 to 15; or from 128 on, how much softer
    int told = -1, toldPitch = -1;              // what the chip knows
    int algorithm = 0, pan = 3, keys = 0, carriers = 0;
    int speed = 4;                              // of samples
    int gate = 8;                               // how much of a note is held
    int detune = 0, note = 0;                   // in 64ths of a semitone
    int32_t slide = 0, slid = 0;                // in 256ths more
    bool sliding = false, tied = false, fresh = false, down = false, waiting = false, again = false;
    uint8_t length = 1, held = 0;               // beats
    int delay = 0, delayed = 0;                 // beats before the key goes down
    int swingDelay = 0, swingDelayed = 0;
    Swing pitch, loudness;
    int sensitivity = 0;                        // to the chip's own vibrato
    bool sync = false;                          // starts it anew with each note
};

constexpr uint8_t keyCodes[] = {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14}; // the chip leaves out every fourth
constexpr uint8_t softer[] = {42, 40, 37, 34, 32, 29, 26, 24, 21, 18, 16, 13, 10, 8, 5, 2}; // steps of 3/4 dB for the volumes 0 to 15
constexpr uint8_t sampleVolumes[] = {15, 15, 15, 14, 14, 14, 13, 13, 13, 12, 12, 11, 11, 11, 10, 10, 10, 9, 9, 8, 8, 8, 7, 7, 7, 6, 6, 5, 5, 5, 4, 4, 4, 3, 3, 2, 2, 2, 1, 1, 1, 0, 0}; // the mixer's, for those steps
constexpr uint8_t carriersOf[] = {8, 8, 8, 8, 12, 14, 14, 15};

class Driver {
public:
    Driver(const Bytes& file, const Layout& l, const Bytes* pdx, Recording& r) : d(file), layout(l), tune(r), samples(pdx) {
        fm.kind = Kind::Ym2151;
        fm.clock = clockRate;
        for (auto& p : pcm) { p.how[0] = uint8_t(&p - pcm.data() + 1); p.kind = Kind::Msm6258; p.clock = 62500; p.volume = 10.5; } // as loud beside the other chip as X68Sound, which was measured on the machine, has it
        for (int i = 0; i < allVoices; ++i) {
            tracks[size_t(i)].at = l.tracks[size_t(i)];
            tracks[size_t(i)].used = i <= fmVoices;
        }
        for (int v = 0; v < fmVoices; ++v) put(0x38 + v, 0);
        for (int reg : {0x01, 0x0f, 0x19}) put(reg, 0);
        put(0x19, 0x80);
    }

    // Goes on for one beat, and says when the next one comes.
    double beat() {
        if (fadeSpeed > 0 && !stopped && --fadeLeft <= 0) {
            fadeLeft = fadeSpeed;
            if (++faded >= 0x3e) { stopped = true; faded = 127; }
        }
        for (int i = 0; i <= fmVoices; ++i) play(i);
        if (eight) for (int i = fmVoices + 1; i < allVoices; ++i) play(i);
        now += 1024. * (256 - tempo) / clockRate * tickRate; // a new tempo counts at once
        return now;
    }
    bool over() const { return stopped || full() || std::none_of(tracks.begin(), tracks.end(), [](const Track& t) { return t.used && !t.ended; }); }
    bool full() const { return fm.writes.size() >= mostWrites; }

    const Bytes& d;
    const Layout& layout;
    Recording& tune;
    Samples samples;
    Part fm;
    std::array<Part, 8> pcm;
    std::array<Track, allVoices> tracks;
    std::array<bool, allVoices> signals{};
    double now = 0;                             // ticks
    int tempo = 200, rounds = 0;
    bool eight = false, stopped = false;        // eight voices for samples

private:
    int fadeSpeed = 0, fadeLeft = 0, faded = 0;
    uint8_t outputs = 0;                        // the bits of register 1B that have nothing to do with music
    uint16_t dice = 0x1234;

    void put(int reg, int value) {
        value &= 0xff;
        reg &= 0xff;
        if (reg == 0x12) { tempo = value; return; }
        if (reg == 0x14 || reg == 0x10 || reg == 0x11) return; // the timers make no sound
        if (reg == 0x1b) outputs = value & 0xc0;
        if (!full()) fm.writes.push_back({uint32_t(now), Write::Register, uint16_t(reg), uint16_t(value)});
    }
    int next(size_t& at) const { return at < d.size() ? data(at++) : (++at, 0); }
    int data(size_t at) const { const auto it = counters.find(at); return it != counters.end() ? it->second : at < d.size() ? d[at] : 0; }
    std::map<size_t, uint8_t> counters;         // the driver counts the rounds of its loops in the score itself

    int random() { const uint32_t all = dice * 0xc549u + 12; dice = uint16_t(all); return int16_t(all >> 8); } // as the driver does

    void swing(Swing& s) {
        switch (s.form) {
        case 1: s.now += s.step; if (!--s.left) { s.left = s.period; s.now = -s.now; } break;
        case 2: s.now = s.step; if (!--s.left) { s.left = s.period; s.step = -s.step; } break;
        case 3: s.now += s.step; if (!--s.left) { s.left = s.period; s.step = -s.step; } break;
        case 4: if (!--s.left) { s.left = s.period; s.now = int16_t(random()) * int16_t(s.step); } break;
        default: break;
        }
    }
    void swell(Swing& s) { // the same for the volume, where small things differ
        const auto cut = [&] { s.now = uint16_t(s.now); };
        switch (s.form) {
        case 1: s.now += s.step; if (!--s.left) { s.left = s.period; s.now = s.start; } break;
        case 2: if (!--s.left) { s.left = s.period; s.now += s.step; s.step = -s.step; } break;
        case 3: s.now += s.step; if (!--s.left) { s.left = s.period; s.step = -s.step; } break;
        case 4: if (!--s.left) { s.left = s.period; s.now = int16_t(random()) * int16_t(s.step); } break;
        default: break;
        }
        cut();
    }
    void wait(Track& t) { // for the swinging to begin
        if (--t.swingDelayed) return;
        if (t.pitch.on) t.pitch.restart();
        if (t.loudness.on) t.loudness.restart();
    }

    void play(int i) {
        auto& t = tracks[size_t(i)];
        if (!t.used) return;
        const bool isFm = i < fmVoices;
        if (isFm) {
            if (t.sliding && !t.delayed) t.slid += t.slide;
            if (t.swingDelay && t.delayed) {}
            else if (t.swingDelay && t.swingDelayed) wait(t);
            else {
                if (t.pitch.on) swing(t.pitch);
                if (t.loudness.on) swell(t.loudness);
            }
        }
        if (t.waiting) {
            if (std::exchange(signals[size_t(i)], false)) { t.waiting = false; read(i); }
        } else {
            if (!t.tied && !--t.held) release(i);
            if (!--t.length) read(i);
        }
        if (t.fresh && !t.delayed) {
            if (isFm) {
                loadSound(i);
                tellPan(i);
                if (!t.down) {
                    t.swingDelayed = t.swingDelay;
                    if (t.swingDelayed) { t.pitch.now = 0; t.loudness.now = 0; wait(t); }
                    if (t.sync) { put(0x01, 2); put(0x01, 0); }
                }
                t.slid = 0;
                tellPitch(i);
                tellVolume(i);
            }
            strike(i);
            t.fresh = false;
            return;
        }
        if (t.fresh) --t.delayed;
        if (isFm) { tellPitch(i); tellVolume(i); }
    }

    void tellPitch(int v) {
        auto& t = tracks[size_t(v)];
        const int p = uint16_t(t.note + (t.slid >> 16) + (t.pitch.now >> 16));
        if (p == t.toldPitch) return;
        t.toldPitch = p;
        const int in = std::clamp(int(int16_t(p)), 0, 0x17ff);
        put(0x30 + v, in << 2 & 0xff);
        put(0x28 + v, in / 64 / 12 << 4 | keyCodes[in / 64 % 12]);
    }
    void loadSound(int v) {
        auto& t = tracks[size_t(v)];
        if (!std::exchange(t.newSound, false)) return;
        const auto at = size_t(t.sound);
        const auto b = [&](size_t k) { return at + k < d.size() ? int(d[at + k]) : 0; };
        t.algorithm = b(0) & 0x3f;
        t.carriers = carriersOf[t.algorithm & 7];
        t.keys = (b(1) << 3 | v) & 0xff;
        for (int k = 0; k < 4; ++k) put(0x40 + 8 * k + v, b(size_t(2 + k)));
        for (int k = 0; k < 4; ++k) put(0x60 + 8 * k + v, t.carriers >> k & 1 ? 0x7f : b(size_t(6 + k)));
        for (int k = 0; k < 16; ++k) put(0x80 + 8 * k + v, b(size_t(10 + k)));
        t.told = -1;
        t.newPan = true;
    }
    void tellPan(int v) {
        auto& t = tracks[size_t(v)];
        if (std::exchange(t.newPan, false)) put(0x20 + v, t.pan << 6 | t.algorithm);
    }
    void tellVolume(int v) {
        auto& t = tracks[size_t(v)];
        int by = t.volume & 0x80 ? t.volume & 0x7f : softer[t.volume & 15];
        by = std::min(by + faded, 127);
        by = std::min(by + (uint16_t(t.loudness.now) >> 8), 127);
        if (by == t.told) return;
        t.told = by;
        for (int k = 0; k < 4; ++k) {
            const size_t at = size_t(t.sound) + 6 + size_t(k);
            if (t.carriers >> k & 1) put(0x60 + 8 * k + v, std::min((t.sound >= 0 && at < d.size() ? d[at] : 0) + by, 127));
        }
    }

    void strike(int i) {
        auto& t = tracks[size_t(i)];
        if (std::exchange(t.down, true)) return;
        if (t.again) let(i);
        if (i < fmVoices) { put(0x08, t.keys); return; }
        const int volume = t.volume & 0x80 ? t.volume & 0x7f : softer[t.volume & 15], all = volume + faded;
        const auto k = size_t(i - fmVoices);
        const int pan = !eight && faded > 10 ? 0 : t.pan; // that chip cannot play softer
        auto& p = pcm[k];
        // The volume goes to the mixer in steps of its own. The chip alone has none.
        const int level = eight ? sampleVolumes[size_t(std::min(all, 42))] : 8;
        const auto place = samples.find(tune.banks[k], int(k), eight ? t.bank : 0, t.note >> 6, t.speed, level, !eight);
        if (!place.count || !pan || all > 42) { if (!pan || all > 42) hush(int(k)); return; }
        p.writes.push_back({uint32_t(now), Write::Register, 1, uint16_t(pan)});
        p.writes.push_back({uint32_t(now), Write::Stream, uint16_t(p.streams.size()), 0});
        p.streams.push_back({0, place.from, place.count, 2, false, false, false, place.rate, uint16_t(t.note >> 6), uint8_t(k)});
    }
    void hush(int k) { // a stream that stops the one before
        auto& p = pcm[size_t(k)];
        if (p.streams.empty() || p.streams.back().stop) return;
        p.writes.push_back({uint32_t(now), Write::Stream, uint16_t(p.streams.size()), 0});
        p.streams.push_back({0, 0, 0, 2, false, false, true, 0, 0, uint8_t(k)});
        p.writes.push_back({uint32_t(now), Write::Register, 0, 0});
    }
    void release(int i) {
        auto& t = tracks[size_t(i)];
        if (std::exchange(t.down, false) && !t.again) let(i);
    }
    void let(int i) { if (i < fmVoices) put(0x08, i); else hush(i - fmVoices); }

    void end(int i) {
        tracks[size_t(i)].ended = true;
    }
    void count() { // whether all have come round
        for (const auto& t : tracks) if (t.used && !t.ended && !t.looped) return;
        for (auto& t : tracks) t.looped = false;
        ++rounds;
    }

    // Up to the next note or rest
    void read(int i) {
        auto& t = tracks[size_t(i)];
        t.sliding = t.tied = false;
        for (int n = 0; n < 10000; ++n) {
            if (t.ended) { t.held = t.length = 128; return; }
            if (!item(i, t.at)) return;
        }
        t.ended = true; // it goes round and round without a note
        t.held = t.length = 128;
    }

    // One note, rest or command for a voice. False when the voice then has something to do.
    bool item(int i, size_t& at, int depth = 0) {
        auto& t = tracks[size_t(i)];
        const bool isFm = i < fmVoices;
        if (at >= d.size()) { end(i); return true; }
        const int c = next(at);
        const auto two = [&] { const int high = next(at); return high << 8 | next(at); };
        if (c < 0x80) { t.held = t.length = uint8_t(c + 1); return false; }
        if (c < 0xe0) {
            t.note = ((c & 0x7f) << 6) + 5 + t.detune;
            t.fresh = true;
            t.delayed = t.delay;
            const int length = next(at);
            t.held = uint8_t((t.gate < 0x80 ? t.gate * length >> 3 : std::max(0, t.gate + length - 256)) + 1);
            t.length = uint8_t(length + 1);
            return false;
        }
        switch (c) {
        case 0xff: put(0x12, next(at)); break;
        case 0xfe: { const int reg = next(at); put(reg, next(at)); break; }
        case 0xfd: {
            const int number = next(at);
            if (!isFm) { t.bank = number; break; }
            for (size_t s = layout.voices; s + 27 <= d.size(); s += 27) if (d[s] == number) { t.sound = int(s + 1); t.newSound = true; break; }
            break;
        }
        case 0xfc: t.pan = next(at) & 3; t.newPan = true; break;
        case 0xfb: t.volume = next(at); break;
        case 0xfa: if (t.volume & 0x80) t.volume = std::min(t.volume + 1, 0xff); else t.volume = std::max(t.volume - 1, 0); break;
        case 0xf9: if (t.volume & 0x80) t.volume = std::max(t.volume - 1, 0x80); else if (t.volume != 15) ++t.volume; break;
        case 0xf8: t.gate = next(at); break;
        case 0xf7: t.tied = true; break;
        case 0xf6: { const auto times = uint8_t(next(at)); counters[at] = times; ++at; break; }
        case 0xf5: {
            const int back = offset(d, at);
            at += 2;
            const size_t to = at + size_t(ptrdiff_t(back));
            if (to > d.size() || to < layout.base || !to) { end(i); break; }
            const auto left = uint8_t(data(to - 1) - 1);
            counters[to - 1] = left;
            if (left) at = to;
            break;
        }
        case 0xf4: {
            const int skip = word(d, at);
            at += 2;
            const size_t last = at + size_t(skip), after = last + 2, to = after + size_t(ptrdiff_t(offset(d, last)));
            if (after > d.size() || to > d.size() || !to) { end(i); break; }
            if (data(to - 1) == 1) at = after;
            break;
        }
        case 0xf3: t.detune = int16_t(two()); break;
        case 0xf2: t.slide = int16_t(two()) * 256; t.sliding = true; break;
        case 0xf1: {
            if (!data(at)) { ++at; end(i); break; }
            const int back = offset(d, at);
            at += 2;
            const size_t to = at + size_t(ptrdiff_t(back));
            if (to < layout.base || to >= d.size()) { end(i); break; }
            at = to;
            if (back < 0) { t.looped = true; count(); } // some begin with a leap to where they are
            break;
        }
        case 0xf0: t.delay = next(at); break;
        case 0xef: signals[size_t(next(at) & 15)] = true; break;
        case 0xee: if (!std::exchange(signals[size_t(i)], false)) { t.waiting = true; return false; } break;
        case 0xed: { const int v = next(at); if (isFm) put(0x0f, v); else t.speed = v & 7; break; }
        case 0xec: {
            auto& s = t.pitch;
            const int form = next(at);
            s.on = true;
            if (form & 0x80) {
                if (form & 1) s.restart(); else { s.on = false; s.now = 0; }
                break;
            }
            const int kind = form & 3;
            s.form = kind + 1;
            s.period = uint16_t(two());
            s.first = kind == 1 ? s.period : kind == 3 ? uint16_t(1) : uint16_t(s.period >> 1);
            s.firstStep = int32_t(uint32_t(int32_t(int16_t(two()))) << (form >= 4 ? 16 : 8));
            s.start = kind == 2 ? s.firstStep : 0;
            s.restart();
            break;
        }
        case 0xeb: {
            auto& s = t.loudness;
            const int form = next(at);
            s.on = true;
            if (form & 0x80) {
                if (form & 1) s.restart(); else { s.on = false; s.now = 0; }
                break;
            }
            s.form = form + 1;
            s.period = s.first = uint16_t(two());
            s.firstStep = int16_t(two());
            s.start = std::max(0, -int(int16_t(form & 1 ? s.firstStep : s.firstStep * int16_t(s.period))));
            s.restart();
            break;
        }
        case 0xea: {
            const int form = next(at);
            if (form & 0x80) { if (isFm) put(0x38 + i, form & 1 ? t.sensitivity : 0); break; }
            t.sync = form & 0x40;
            put(0x1b, (form & ~0x40) | outputs);
            put(0x18, next(at));
            put(0x19, next(at));
            put(0x19, next(at));
            t.sensitivity = next(at);
            if (isFm) put(0x38 + i, t.sensitivity);
            break;
        }
        case 0xe9: t.swingDelay = next(at); break;
        case 0xe8:
            if (layout.count <= fmVoices + 1) break;
            eight = true;
            for (int k = fmVoices + 1; k < allVoices; ++k) tracks[size_t(k)].used = true;
            break;
        case 0xe7: {
            switch (next(at)) {
            case 1: fadeSpeed = fadeLeft = next(at) / 2 + 2; break;
            case 2: at += 6; break;             // straight to the driver that mixes the samples
            case 3: t.again = next(at) != 0; break;
            case 4: { const int other = next(at) & 15; if (tracks[size_t(other)].used && depth < 4) { tracks[size_t(other)].sliding = tracks[size_t(other)].tied = false; item(other, at, depth + 1); } break; }
            case 5: { const int length = next(at); t.held = t.length = uint8_t(length + 1); t.fresh = false; strike(i); return false; }
            case 6: next(at); break;
            default: end(i);
            }
            break;
        }
        default: end(i);
        }
        return true;
    }
};
}

bool isMdx(const Bytes& d, const std::string& name) {
    if (name.size() < 4) return false;
    std::string end = name.substr(name.size() - 4);
    std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    Layout l;
    return end == ".mdx" && layoutOf(d, l);
}

std::string pdxOf(const Bytes& d) {
    Layout l;
    if (!layoutOf(d, l)) return {};
    std::string name;
    for (size_t i = l.pdx; i < l.base && d[i]; ++i) name += char(d[i]);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (name.empty()) return {};
    std::string end = name.size() > 4 ? name.substr(name.size() - 4) : "";
    std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return end == ".pdx" ? name : name + ".pdx";
}

std::string readMdx(const Bytes& d, const Bytes* pdx, const AtariOptions& o, Recording& r, core::Progress* progress) {
    r = {};
    Layout l;
    if (!layoutOf(d, l)) return "The file is damaged.";
    r.system = "Sharp X68000";
    r.title = western(d, l.title);
    Driver driver(d, l, pdx, r);

    const double known = o.known ? o.known(1) : 0;
    const double most = known > 0 ? known : longest;
    double length = 0;
    while (driver.now < most * tickRate && !driver.over()) {
        driver.beat();
        if (driver.rounds >= 2 && known <= 0) break;
        if (progress && progress->cancel) return "Stopped.";
        if (progress) progress->done = float(driver.now / tickRate / most);
    }
    r.loops = !driver.over();
    length = driver.now;
    if (known <= 0 && r.loops && driver.rounds < 2) length = std::min(length, (o.run ? o.run(1) : 180.) * tickRate); // it never comes round
    const double until = length + fade * tickRate;
    while (driver.now < until && !driver.full()) driver.beat(); // for the fade, or until the last notes have died away
    r.length = uint32_t(r.loops ? length : until);
    r.end = uint32_t(until);
    const auto& w = driver.fm.writes;
    if (std::none_of(w.begin(), w.end(), [](const Write& x) { return x.reg == 0x08 && x.value & 0x78; }) && std::all_of(driver.pcm.begin(), driver.pcm.end(), [](const Part& p) { return p.streams.empty(); })) return "There is no music in this file.";
    r.parts.push_back(std::move(driver.fm));
    for (int k = 0; k < (driver.eight ? 8 : 1); ++k) if (!driver.pcm[size_t(k)].streams.empty()) r.parts.push_back(std::move(driver.pcm[size_t(k)]));
    if (!pdx && !pdxOf(d).empty()) r.silent.push_back("the samples, whose file " + pdxOf(d) + " is not there");
    return {};
}
}
