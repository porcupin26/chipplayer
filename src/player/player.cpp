#include "player/player.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>

namespace player {
namespace {
constexpr double firstPart = 15;   // seconds to run before the music starts; the rest follows while it plays
#ifdef __EMSCRIPTEN__
constexpr double partEvery = 3;    // a TV runs a C64 hardly faster than the real one, so it takes the music as it comes
#else
constexpr double partEvery = 0;
#endif
constexpr double margin = 1;       // never closer than this to the end of what has been run

std::pair<double, double> gains(double pan) { // equal loudness all the way
    pan = std::clamp(pan, -1., 1.);
    return {.5 * std::sqrt((1 - pan) / 2), .5 * std::sqrt((1 + pan) / 2)};
}
int shiftPulse(int width, double by) { // turns back at the ends, and leaves a pulse that is silent on purpose alone
    if (by == 0 || width <= 0 || width >= 4095) return width;
    const int w = std::abs(int(std::lround(width + by)));
    return std::clamp(w > 4095 ? 8190 - w : w, 1, 4094);
}
}

Player::Player() : paulas(size_t(pr::maxChannels / pr::voices)) {
    for (auto& s : sids) s = std::make_unique<sr::Chip>();
    for (auto& p : paulas) p.attach(&output);
    for (auto& s : scope) s.assign(View::scopeSize * 2, 0);
}
Player::~Player() { stopWorker(); }

void Player::prepare(double sampleRate) {
    std::lock_guard<std::mutex> guard(lock);
    rate = sampleRate;
    for (auto& s : sids) s->prepare(rate, {});
    output.prepare(rate);
    board.prepare(rate);
    scratch.assign(8192, 0);
}

// --- reading -----------------------------------------------------------------------------

void Player::stopWorker() {
    state.cancel = true;
    if (worker.joinable()) worker.join();
    state.cancel = false;
}

void Player::open(std::shared_ptr<const Source> next, int number) {
    if (!number) number = next->song;
    stopWorker();
    {
        std::lock_guard<std::mutex> guard(lock);
        board.open(nullptr); // it reads from the song
        now.reset();
        for (auto& p : paulas) p.reset();
        output.reset();
        kept.clear();
        for (auto& s : sids) s->reset();
        for (auto& r : regs) r.fill(0);
        running = over = false;
        place = 0;
        for (auto& s : scope) std::fill(s.begin(), s.end(), 0.f);
        for (auto& m : silent) m = false;
        for (int c = 0; c < int(silent.size()); ++c) board.mute(c, false); // it remembers them from tune to tune
        muteOn.fill(false);
        soloOn.fill(false);
    }
    song.reset();
    arrived.reset();
    failed.clear();
    error.clear();
    file = std::move(next);
    state.done = 0;
    busy = true;
    worker = std::thread([this, from = file, number, endless = set.endless] {
        LoadOptions o;
        o.song = number;
        o.endless = endless;
        const bool sid = from->data.size() > 4 && !std::memcmp(from->data.data() + 1, "SID", 3);
        if (partEvery > 0 && sid) {
            o.every = partEvery;
            o.partial = [this](std::shared_ptr<Song> s) {
                std::lock_guard<std::mutex> guard(handover);
                arrived = std::move(s);
            };
        }
        for (double seconds : {firstPart, 0.}) {
            if (o.partial && seconds > 0) continue;
            auto s = std::make_shared<Song>();
            o.seconds = seconds;
            std::string trouble;
            try {
                trouble = loadSong(*from, o, *s, &state);
            } catch (const std::exception& e) {
                trouble = e.what();
            }
            if (state.cancel) break;
            const bool last = !trouble.empty() || s->complete;
            o.song = s->song;
            {
                std::lock_guard<std::mutex> guard(handover);
                if (trouble.empty()) arrived = std::move(s); else failed = trouble;
            }
            if (last) break;
        }
        busy = false;
    });
}

bool Player::loading() const {
    if (song) return false;
    if (busy) return true;                      // looked at first: what was read is there before this ends
    std::lock_guard<std::mutex> guard(handover);
    return arrived || !failed.empty();
}
bool Player::poll() {
    std::shared_ptr<const Song> s;
    {
        std::lock_guard<std::mutex> guard(handover);
        s = std::exchange(arrived, nullptr);
        if (!failed.empty()) error = std::exchange(failed, {});
    }
    if (!s) return !error.empty();
    const bool first = !song;
    song = s;
    std::lock_guard<std::mutex> guard(lock);
    if (now && now->machine == Machine::Amiga) kept.push_back(now);
    const double was = place;
    const auto before = std::exchange(now, s); // the board still reads from it until it has the longer one
    if (s->machine == Machine::Arcade) {
        if (first) board.open(&s->arcade); else board.extend(&s->arcade, uint32_t(was * ar::tickRate));
    }
    if (first) {
        restart(0);
        running = true;
    } else if (s->machine == Machine::Amiga) {
        // The longer recording begins like the shorter one. Everything before this moment has been played.
        const auto& e = s->module.recording.events;
        next = size_t(std::partition_point(e.begin(), e.end(), [&](const pr::PaulaEvent& x) { return x.cycle < clocks; }) - e.begin());
    }
    return true;
}

// --- controls ------------------------------------------------------------------------------

void Player::play(bool on) {
    if (on && over) seek(0);
    running = on;
}
void Player::seek(double seconds) {
    std::lock_guard<std::mutex> guard(lock);
    if (!now) return;
    const double end = now->complete ? now->length : std::min(now->length, now->recorded - margin);
    restart(std::clamp(seconds, 0., std::max(0., end - .05)));
}
void Player::restart(double seconds) {
    over = false;
    place = seconds;
    gain = 0; // comes in softly
    if (now->machine == Machine::C64) sidSeek(now->sid.recording.start + uint32_t(seconds * now->sid.recording.config.clock()));
    else if (now->machine == Machine::Arcade) board.seek(uint32_t(seconds * ar::tickRate));
    else paulaSeek(seconds * now->module.recording.clock());
}
void Player::mute(int channel, bool on) { muteOn[size_t(channel)] = on; settle(); }
void Player::solo(int channel, bool on) { soloOn[size_t(channel)] = on; settle(); }
void Player::settle() {
    std::lock_guard<std::mutex> guard(lock);
    const bool any = std::any_of(soloOn.begin(), soloOn.end(), [](bool s) { return s; });
    for (int c = 0; c < int(silent.size()); ++c) {
        const bool off = any ? !soloOn[size_t(c)] : muteOn[size_t(c)];
        if (silent[size_t(c)] == off) continue;
        silent[size_t(c)] = off;
        if (!now || c >= int(now->channels.size())) continue;
        board.mute(c, off);
        if (now->machine == Machine::C64) { if (c < 9) sidChannel(c / 3, c % 3); }
        else if (now->machine == Machine::Amiga) paulaPlace(c);
    }
}
void Player::apply(const Settings& next) {
    std::lock_guard<std::mutex> guard(lock);
    set = next;
    output.setModel(set.amiga);
    if (!now) return;
    if (now->machine == Machine::C64) { for (auto& s : sids) s->configure(sidConfig()); sidPair(); }
    else if (now->machine == Machine::Amiga) for (int c = 0; c < now->module.recording.channels; ++c) paulaPlace(c);
}

// --- the C64 ---------------------------------------------------------------------------------

sr::ChipConfig Player::sidConfig() const {
    auto c = now->sid.recording.config;
    if (set.sid != SidModel::Auto) c.is8580 = set.sid == SidModel::Mos8580;
    c.digiBoost = c.is8580 && !now->sid.info.is8580; // a tune for the 6581 needs it to be heard speaking
    return c;
}
void Player::sidWrite(int chip, int reg, uint8_t value) {
    regs[size_t(chip)][size_t(reg)] = value;
    if (paired) { for (int side : {0, 1}) sidWriteSide(reg, side); return; }
    // A muted voice keeps its oscillator running for its neighbours, but its envelope stays closed.
    if (reg < 21 && silent[size_t(chip * 3 + reg / 7)]) {
        if (reg % 7 == 4) value &= 0xfe;
        if (reg % 7 == 6) value = 0;
    }
    sids[size_t(chip)]->write(reg, value);
}
// One of the two chips gets what the tune writes, moved by its half of the differences.
void Player::sidWriteSide(int reg, int side) {
    auto& chip = *sids[size_t(side)];
    const auto& raw = regs[0];
    const auto& d = set.dual;
    const double half = side ? .5 : -.5;
    const int voice = reg / 7, part = reg % 7, base = 7 * voice;
    const auto pair = [&](int low, int value) { chip.update(low, uint8_t(value)); chip.update(low + 1, uint8_t(value >> 8)); };
    if (reg < 21 && part < 2) {
        const int freq = raw[size_t(base)] | raw[size_t(base + 1)] << 8;
        pair(base, int(std::min(65535l, std::lround(freq * std::exp2(half * d.detune / 1200)))));
    } else if (reg < 21 && part < 4) {
        pair(base + 2, shiftPulse((raw[size_t(base + 2)] | raw[size_t(base + 3)] << 8) & 0xfff, half * d.pulse));
    } else if (reg < 21) {
        const auto at = d.side[size_t(voice)];
        const bool here = !silent[size_t(voice)] && (at == Side::Both || at == (side ? Side::Right : Side::Left));
        const uint8_t value = raw[size_t(reg)];
        chip.write(reg, here ? value : part == 4 ? uint8_t(value & 0xfe) : part == 6 ? uint8_t(0) : value); // as in sidWrite
    } else if (reg < 0x17) {
        const int there = int(std::clamp(((raw[0x15] & 7) | raw[0x16] << 3) + half * d.cutoff, 0., 2047.));
        chip.update(0x15, uint8_t(there & 7));
        chip.update(0x16, uint8_t(there >> 3));
    } else {
        chip.write(reg, raw[size_t(reg)]);
    }
}
// Brings the chips in line with the settings. A partner joins as an exact copy, so nothing jumps.
void Player::sidPair() {
    const bool before = paired;
    paired = set.dual.on && now->sid.recording.chips <= 1; // a tune for several SIDs is in stereo already
    if (paired && !before) sids[1]->follow(*sids[0]);
    else if (paired && set.dual.detune <= 0) for (int v = 0; v < sr::voices; ++v) sids[1]->alignOscillator(v, *sids[0]); // they have drifted apart
    if (paired) { for (int side : {0, 1}) for (int r = 0; r < sr::registerCount; ++r) sidWriteSide(r, side); }
    else if (before) for (int r = 0; r < sr::registerCount; ++r) sidWrite(0, r, regs[0][size_t(r)]);
}
void Player::sidChannel(int chip, int voice) {
    for (int r : {6, 4}) sidWrite(chip, voice * 7 + r, regs[size_t(chip)][size_t(voice * 7 + r)]);
}

// Sets the registers as they are shortly before the target, then lets the chips run up to it unheard.
void Player::sidSeek(uint32_t target) {
    const auto& r = now->sid.recording;
    const int chips = std::clamp(r.chips, 1, 3);
    paired = set.dual.on && chips == 1;
    for (int c = 0; c < (paired ? 2 : chips); ++c) {
        sids[size_t(c)]->configure(sidConfig());
        sids[size_t(c)]->reset();
        regs[size_t(c)].fill(0);
    }
    if (paired) sids[1]->follow(*sids[0]);
    next = 0;
    cycle = 0;
    const auto before = uint32_t(.4 * r.config.clock());
    if (target > before) {
        cycle = target - before;
        std::array<std::array<uint8_t, sr::registerCount>, 3> at{};
        for (; next < r.writes.size() && r.writes[next].cycle < cycle; ++next) {
            const auto& w = r.writes[next];
            if (w.chip < chips && w.reg < sr::registerCount) at[w.chip][w.reg] = w.value;
        }
        for (int c = 0; c < chips; ++c) for (int reg : {24, 23, 22, 21, 0, 1, 2, 3, 5, 6, 4, 7, 8, 9, 10, 12, 13, 11, 14, 15, 16, 17, 19, 20, 18}) sidWrite(c, reg, at[size_t(c)][size_t(reg)]);
    }
    while (cycle < target) {
        const uint32_t was = cycle;
        const double perSample = r.config.clock() / rate;
        sidRender(nullptr, nullptr, std::clamp(int((target - cycle) / perSample), 1, 4096));
        if (cycle == was) break;
    }
}

// Replays the writes with their original timing, to the cycle.
int Player::sidRender(float* left, float* right, int samples) {
    const auto& r = now->sid.recording;
    const auto& w = r.writes;
    const int chips = std::clamp(r.chips, 1, 3);
    const double perSample = r.config.clock() / rate;
    int done = 0;
    while (done < samples) {
        while (next < w.size() && w[next].cycle <= cycle) {
            const auto& e = w[next++];
            if (e.chip < chips && e.reg < sr::registerCount) sidWrite(e.chip, e.reg, e.value);
        }
        if (cycle >= r.cycles) break;
        // Never ask for more cycles than fit in the space left.
        auto cycles = uint32_t(std::max(1., std::floor((std::min(samples - done, int(scratch.size())) - 1) * perSample)));
        cycles = std::min(cycles, r.cycles - cycle);
        if (next < w.size()) cycles = std::min(cycles, w[next].cycle - cycle);
        int made = 0;
        for (int c = 0; c < (paired ? 2 : chips); ++c) {
            made = sids[size_t(c)]->clock(cycles, scratch.data());
            if (!left) continue;
            float l = chips == 1 ? 1 : c == 0 ? .9f : c == 1 ? .35f : .7f, rr = chips == 1 ? 1 : c == 0 ? .35f : c == 1 ? .9f : .7f;
            if (paired) { l = float(.5 * (c ? 1 - set.dual.width : 1 + set.dual.width)); rr = 1 - l; }
            for (int i = 0; i < made; ++i) {
                left[done + i] += scratch[size_t(i)] * (1 / 32768.f) * l;
                right[done + i] += scratch[size_t(i)] * (1 / 32768.f) * rr;
            }
        }
        cycle += cycles;
        done += made;
    }
    return done;
}

// --- the Amiga --------------------------------------------------------------------------------

// Four voices are as loud as on the Amiga. More of them share the room.
double Player::panOf(int channel) const {
    if (now->module.recording.channels <= pr::voices && std::abs(set.pan[size_t(channel)]) <= 1) return set.pan[size_t(channel)];
    return int(pans[size_t(channel)]) / 128. - 1;
}
void Player::paulaPlace(int channel) {
    const auto [l, r] = gains(panOf(channel) * set.width);
    const double loud = silent[size_t(channel)] ? 0 : std::sqrt(double(pr::voices) / std::max(pr::voices, now->module.recording.channels));
    paulas[size_t(channel / pr::voices)].setGains(channel % pr::voices, l * loud, r * loud);
}

void Player::paulaEvent(size_t index) {
    const auto& r = now->module.recording;
    const auto& e = r.events[index];
    auto& chip = paulas[size_t(e.channel / pr::voices)];
    const int v = e.channel % pr::voices;
    const int slot = e.type <= pr::Event::Swap ? now->module.slots.ofEvent[index] : -1;
    switch (e.type) {
    case pr::Event::Start: chip.start(v, r.samples[e.value], e.extra); started[e.channel] = {slot, &r.samples[e.value]}; break;
    case pr::Event::Next: chip.next(v, r.samples[e.value]); if (slot >= 0) started[e.channel] = {slot, nullptr}; break;
    case pr::Event::Swap: chip.swap(v, r.samples[e.value]); if (slot >= 0) started[e.channel] = {slot, nullptr}; break;
    case pr::Event::Stop: chip.stop(v); break;
    case pr::Event::Period: chip.setPeriod(v, std::max(e.value / 256., r.dma ? pr::shortestPeriod : 0)); break;
    case pr::Event::Volume: chip.setVolume(v, int(e.value)); break;
    case pr::Event::Pan: pans[e.channel] = e.value; paulaPlace(e.channel); break;
    case pr::Event::Attach: chip.setAttach(v, int(e.value)); break;
    case pr::Event::Led: output.setLed(e.value != 0); break;
    }
}

// Works out what each voice has come to by then, and sets the chips to it.
void Player::paulaSeek(double target) {
    const auto& r = now->module.recording;
    output.reset();
    output.setLed(false);
    output.setModel(set.amiga);
    for (auto& p : paulas) { p.reset(); p.setClock(r.clock()); }
    for (int c = 0; c < r.channels; ++c) { pans[size_t(c)] = pr::onRight(c) ? 256 : 0; started[size_t(c)] = {}; paulaPlace(c); }

    struct State { long start = -1, following = -1, period = -1, volume = -1, pan = -1, attach = -1; double position = 0, step = 428; double since = 0; };
    std::vector<State> states(static_cast<size_t>(r.channels));
    const auto move = [&](State& s, double to) {
        if (s.start >= 0) {
            s.position += (to - s.since) / s.step;
            for (;;) {
                const auto& sample = r.samples[r.events[size_t(s.start)].value];
                const double size = double(sample.data.size());
                if (s.position < size || size <= 0) break;
                if (s.following >= 0) { s.position -= size; s.start = std::exchange(s.following, -1); }
                else if (sample.loopLength) { s.position = sample.loopStart + std::fmod(s.position - sample.loopStart, double(sample.loopLength)); break; }
                else { s.start = -1; break; }
            }
        }
        s.since = to;
    };
    for (next = 0; next < r.events.size() && r.events[next].cycle < target; ++next) {
        const auto& e = r.events[next];
        auto& s = states[e.channel];
        move(s, e.cycle);
        const long i = long(next);
        switch (e.type) {
        case pr::Event::Start: s.start = i; s.following = -1; s.position = e.extra; break;
        case pr::Event::Next: s.following = i; break;
        case pr::Event::Swap: s.start = i; break;
        case pr::Event::Stop: s.start = s.following = -1; break;
        case pr::Event::Period: s.period = i; s.step = std::max(e.value / 256., r.dma ? pr::shortestPeriod : 1.); break;
        case pr::Event::Volume: s.volume = i; break;
        case pr::Event::Pan: s.pan = i; break;
        case pr::Event::Attach: s.attach = i; break;
        case pr::Event::Led: output.setLed(e.value != 0); break;
        }
    }
    for (int c = 0; c < r.channels; ++c) {
        auto& s = states[size_t(c)];
        move(s, target);
        for (long i : {s.period, s.volume, s.pan, s.attach}) if (i >= 0) paulaEvent(size_t(i));
        if (s.start < 0) continue;
        const auto& e = r.events[size_t(s.start)];
        const int slot = now->module.slots.ofEvent[size_t(s.start)];
        paulas[size_t(c / pr::voices)].start(c % pr::voices, r.samples[e.value], uint32_t(s.position));
        started[size_t(c)] = {slot, &r.samples[e.value]};
        if (s.following >= 0) paulas[size_t(c / pr::voices)].next(c % pr::voices, r.samples[r.events[size_t(s.following)].value]);
    }
    clocks = target;
}

void Player::paulaRender(float* left, float* right, int samples) {
    const auto& r = now->module.recording;
    const double perSample = r.clock() / rate;
    const size_t used = size_t((r.channels + pr::voices - 1) / pr::voices);
    for (int done = 0; done < samples;) {
        int n = std::min(samples - done, pr::Output::longest);
        for (; next < r.events.size(); ++next) {
            const auto& e = r.events[next];
            const double at = std::max(0., (e.cycle - clocks) / perSample);
            if (at >= n) break;
            if (e.type == pr::Event::Led && at >= 1) { n = int(at); break; } // the filter changes between two samples
            paulas[size_t(e.channel / pr::voices)].run(at);
            paulaEvent(next);
        }
        for (size_t c = 0; c < used; ++c) paulas[c].run(n);
        output.read(left + done, right + done, n);
        for (size_t c = 0; c < used; ++c) paulas[c].rewind(n);
        clocks += n * perSample;
        done += n;
    }
}

// --- sound -----------------------------------------------------------------------------------------

void Player::render(float* out, int frames) {
    std::fill(out, out + 2 * frames, 0.f);
    std::lock_guard<std::mutex> guard(lock);
    const float fall = float(std::exp(-frames / (.25 * rate)));
    for (float& p : peak) p *= fall;
    if (!now) return;
    const float smooth = float(1 - std::exp(-1 / (.008 * rate)));
    for (int done = 0; done < frames;) {
        if (!running && gain < 1e-4f) { gain = 0; return; }
        const double at = place, left = now->length - at;
        if (left <= 0) { over = true; running = false; return; }
        if (!now->complete && at > now->recorded - margin) return; // the rest has not arrived yet
        const int n = std::min({frames - done, 1024, std::max(1, int(std::ceil(left * rate)))});
        for (auto& m : mix) m.assign(size_t(n), 0.f);
        int made = n;
        if (now->machine == Machine::C64) {
            made = sidRender(mix[0].data(), mix[1].data(), n);
            if (made <= 0) { over = true; running = false; return; }
        } else if (now->machine == Machine::Arcade) {
            board.render(mix[0].data(), mix[1].data(), n);
        } else {
            paulaRender(mix[0].data(), mix[1].data(), n);
        }
        const float target = running ? float(set.volume * set.volume) : 0.f;
        for (int i = 0; i < made; ++i) {
            const double rest = left - i / rate;
            const float fade = now->ended || rest > fadeSeconds ? 1 : float(std::max(0., rest / fadeSeconds));
            gain += smooth * (target - gain);
            for (int side : {0, 1}) {
                const float v = mix[side][size_t(i)] * fade;
                scope[size_t(side)][head % scope[0].size()] = v;
                out[2 * (done + i) + side] = std::clamp(v * gain, -1.f, 1.f);
                peak[side] = std::max(peak[side], std::abs(v));
            }
            ++head;
        }
        place = at + made / rate;
        done += made;
    }
}

void Player::view(View& v) const {
    std::lock_guard<std::mutex> guard(lock);
    v.position = place;
    v.regs = regs;
    v.peak[0] = peak[0];
    v.peak[1] = peak[1];
    if (now && now->machine == Machine::C64) {
        v.regs = regs;
        v.is8580 = sidConfig().is8580;
        for (size_t c = 0; c < 3; ++c) for (int i = 0; i < sr::voices; ++i) v.envelope[c][size_t(i)] = c == 0 && paired ? std::max(sids[0]->envelope(i), sids[1]->envelope(i)) : sids[c]->envelope(i);
    } else if (now && now->machine == Machine::Arcade) {
        for (int c = 0, n = std::min(board.count(), int(v.voices.size())); c < n; ++c) v.voices[size_t(c)] = board.voice(c);
    } else if (now) {
        v.led = output.isLed();
        const auto& slots = now->module.slots.slots;
        for (int c = 0; c < now->module.recording.channels; ++c) {
            const auto& chip = paulas[size_t(c / pr::voices)];
            const int i = c % pr::voices;
            auto& p = v.ports[size_t(c)];
            const auto& s = started[size_t(c)];
            p.active = chip.active(i);
            p.volume = chip.volume(i);
            p.period = float(chip.period(i));
            p.pan = float(panOf(c));
            p.slot = p.active && s.slot >= 0 && size_t(s.slot) < slots.size() ? s.slot : -1;
            p.position = float(chip.position(i));
            if (p.slot < 0) continue;
            const auto& sample = slots[size_t(p.slot)];
            // Past the first pass the chip reads only the part that repeats.
            if (sample.loopLength && s.sample != chip.sample(i)) p.position = float(sample.loopStart + chip.position(i) % sample.loopLength);
        }
    }

    // Start the trace on a rising zero crossing so the waveform stands still.
    const size_t size = scope[0].size();
    const auto at = [&](int side, size_t i) { return scope[size_t(side)][i % size]; };
    size_t begin = head + size / 2;
    for (size_t i = 1; i < size / 2; ++i)
        if (at(0, head + i - 1) + at(1, head + i - 1) < 0 && at(0, head + i) + at(1, head + i) >= 0) { begin = head + i; break; }
    v.stereo = false;
    for (int i = 0; i < View::scopeSize; ++i) {
        for (int side : {0, 1}) v.scope[side][i] = at(side, begin + size_t(i));
        v.stereo = v.stereo || v.scope[0][i] != v.scope[1][i];
    }
}
}
