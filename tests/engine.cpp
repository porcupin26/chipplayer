#include "check.h"
#include "core/files.h"
#include "core/json.h"
#include "player/player.h"
#include "tunes.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <thread>
#include <tuple>

namespace {
std::shared_ptr<player::Source> source(const char* name, std::vector<uint8_t> data) {
    auto s = std::make_shared<player::Source>();
    s->name = name;
    s->data = std::move(data);
    return s;
}
bool load(player::Player& p, std::shared_ptr<player::Source> s, int song = 0) {
    p.open(std::move(s), song);
    for (int i = 0; i < 60000; ++i) {
        if (p.poll() && !p.takeError().empty()) return false;
        if (p.current() && p.current()->complete) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
std::vector<float> play(player::Player& p, double seconds) {
    std::vector<float> out(size_t(seconds * 48000) * 2);
    for (size_t at = 0; at + 512 <= out.size(); at += 512) p.render(&out[at], 256);
    return out;
}
double loudness(const std::vector<float>& v) { double s = 0; for (float x : v) s += x * x; return std::sqrt(s / double(v.size())); }
}

int main() {
    player::Player p;
    p.prepare(48000);

    // The module: notes where the pattern has them, and an end that is found
    CHECK(load(p, source("test.mod", tunes::module())));
    if (const auto s = p.current()) {
        CHECK(s->machine == player::Machine::Amiga);
        CHECK(s->title == "test module");
        CHECK(s->ended);
        CHECK(std::abs(s->length - 2 * 64 * 6 / 50.) < 1);
        CHECK(s->channels.size() == 4);
        CHECK(!s->names.empty() && s->names[0] == "square");
        CHECK(s->channels[0].notes.size() >= 32);
        CHECK(s->channels[1].notes.size() == 8);
        CHECK(loudness(play(p, 3)) > .01);
        CHECK(std::abs(p.position() - 3) < .02);
        // Seeking arrives in the same place as playing does.
        player::View a, b;
        p.view(a);
        p.seek(p.position());
        p.view(b);
        CHECK(a.ports[0].slot == b.ports[0].slot && a.ports[0].period == b.ports[0].period && a.ports[0].volume == b.ports[0].volume);
        p.mute(0, true); p.mute(1, true);
        play(p, .3);
        CHECK(loudness(play(p, 1)) < 1e-4);
        p.mute(0, false);
        CHECK(loudness(play(p, 1)) > .01);
        p.seek(s->length - .2);
        play(p, 1);
        CHECK(p.finished() && !p.playing());
        p.play(true);
        CHECK(p.position() == 0 && !p.finished());
    }

    // The SID tune: it never ends, so it gets a length and a fade
    CHECK(load(p, source("test.sid", tunes::sid())));
    if (const auto s = p.current()) {
        CHECK(s->machine == player::Machine::C64);
        CHECK(s->title == "Test tune" && s->author == "ChipPlayer" && s->songs == 2 && s->song == 1);
        CHECK(!s->ended && std::abs(s->length - 180 - player::fadeSeconds) < .5);
        CHECK(std::abs(s->rate - 50) < 1);
        CHECK(s->channels.size() == 3 && s->channels[0].notes.size() > 400 && s->channels[1].notes.empty());
        CHECK(loudness(play(p, 2)) > .01);
        player::View v;
        p.view(v);
        CHECK((v.regs[0][4] & 0xf0) == 0x40 && v.regs[0][24] == 0x0f);
        p.seek(100);
        CHECK(loudness(play(p, 1)) > .01);
        p.mute(0, true);
        play(p, .3);
        CHECK(loudness(play(p, 1)) < .003);
        p.mute(0, false);
        CHECK(loudness(play(p, 1)) > .01);
        p.play(false);
        play(p, .1);
        const double at = p.position();
        CHECK(loudness(play(p, .5)) == 0 && p.position() == at);
    }
    auto known = source("test.sid", tunes::sid());
    known->lengths = {10, 20};
    CHECK(load(p, known, 2));
    CHECK(p.current() && p.current()->song == 2 && std::abs(p.current()->length - 20 - player::fadeSeconds) < .5);

    // Two SIDs. Without any difference both sides are the same, and as loud as one.
    {
        const auto side = [](const std::vector<float>& v, int s) { double e = 0; for (size_t i = size_t(s); i < v.size(); i += 2) e += v[i] * v[i]; return std::sqrt(e / double(v.size() / 2)); };
        const auto apart = [](const std::vector<float>& v) { double d = 0; for (size_t i = 0; i + 1 < v.size(); i += 2) d = std::max(d, double(std::abs(v[i] - v[i + 1]))); return d; };
        player::Settings set = p.settings();
        CHECK(load(p, source("test.sid", tunes::sid())));
        const auto from = [&](const player::Settings& how, double at) { p.apply(how); p.seek(at); return play(p, 1); };
        const auto one = from(set, 5);
        CHECK(apart(one) == 0);
        set.dual.on = true;
        set.dual.detune = 0;
        const auto same = from(set, 5);
        CHECK(apart(same) == 0 && std::abs(loudness(same) / loudness(one) - 1) < .02);
        set.dual.detune = 10;
        CHECK(apart(from(set, 5)) > .005);
        set.dual.width = 0;
        CHECK(apart(from(set, 5)) < 1e-6);
        set.dual.width = 1;
        set.dual.side[0] = player::Side::Left; // the only voice that this tune has
        const auto left = from(set, 5);
        CHECK(side(left, 0) > .01 && side(left, 1) < side(left, 0) / 20);
        player::View v;
        set.dual.side[0] = player::Side::Right;
        const auto right = from(set, 5);
        int level = 0; // comes from the chip that plays the voice
        for (int i = 0; i < 50; ++i) { play(p, .02); p.view(v); level = std::max(level, int(v.envelope[0][0])); }
        CHECK(side(right, 1) > .01 && side(right, 0) < side(right, 1) / 20 && level > 0);
        // Switched on and off while it plays
        set.dual = {};
        set.dual.side.fill(player::Side::Both);
        p.apply(set);
        p.seek(5);
        play(p, .5);
        set.dual.on = true; p.apply(set);
        CHECK(apart(play(p, 1)) > .005);
        set.dual.on = false; p.apply(set);
        CHECK(apart(play(p, 1)) == 0);

        CHECK(load(p, source("test.mod", tunes::module())));
        set.width = 1;
        set.pan = {1, 1, 1, 1};
        const auto moved = from(set, 0);
        p.view(v);
        CHECK(side(moved, 1) > .01 && side(moved, 0) < side(moved, 1) / 20 && v.ports[0].pan == 1);
        set.pan.fill(player::Settings::ownPan);
        const auto own = from(set, 0);
        p.view(v);
        CHECK(side(own, 0) > .01 && v.ports[0].pan == -.5f);
        p.apply({});
    }

    // The arcade: a VGM file for the YM2151
    for (int c = 0; c < 16; ++c) p.mute(c, false);
    CHECK(load(p, source("test.vgm", tunes::vgm())));
    if (const auto s = p.current()) {
        CHECK(s->machine == player::Machine::Arcade && s->title == "Test tone" && s->author == "Somebody" && s->released == "A game, 1987" && s->format == "YM2151, A system");
        CHECK(!s->ended && std::abs(s->length - 1.5 - player::fadeSeconds) < .01 && s->recorded > s->length); // the loop twice, and the fade
        CHECK(s->channels.size() == 8 && s->channels[0].notes.size() >= 3 && s->channels[2].notes.empty());
        if (!s->channels[0].notes.empty() && !s->channels[1].notes.empty()) {
            const auto a = s->channels[0].notes[0], b = s->channels[1].notes[0];
            CHECK(std::abs(a.pitch - 69) < .01 && a.start == 0 && std::abs(a.end - .5) < .01 && std::abs(b.pitch - 81) < .01 && std::abs(b.start - .5) < .01);
        }
        const auto pitch = [](const std::vector<float>& v, size_t side) { // rising crossings of zero in a second
            int n = 0;
            for (size_t i = side + 2; i < v.size(); i += 2) n += v[i - 2] <= 0 && v[i] > 0;
            return n / (double(v.size()) / 2 / 48000);
        };
        const auto side = [](const std::vector<float>& v, size_t from) { double e = 0; for (size_t i = from; i < v.size(); i += 2) e += v[i] * v[i]; return std::sqrt(e / double(v.size() / 2)); };
        p.seek(.05);
        play(p, .05);
        const auto first = play(p, .3);
        CHECK(std::abs(pitch(first, 0) - 440) < 8 && side(first, 0) > .02 && side(first, 1) < 1e-4);
        p.seek(.6);
        play(p, .05);
        const auto second = play(p, .2);
        CHECK(std::abs(pitch(second, 1) - 880) < 12 && side(second, 1) > .02 && side(second, 0) < side(second, 1) / 50);
        player::View v;
        p.view(v);
        CHECK(!v.voices[0].on && v.voices[1].on && v.voices[1].op[0].level > .5f && v.stereo);
        p.mute(1, true);
        play(p, .02);
        CHECK(loudness(play(p, .05)) < 2e-3); // what stands before the output needs a moment to settle
        p.mute(1, false);
        // The loop: the same half second again
        p.seek(1.1);
        play(p, .05);
        const auto again = play(p, .2);
        CHECK(std::abs(pitch(again, 1) - 880) < 12);
    }
    { // The Atari computers
        const auto hear = [&](size_t side) {
            p.seek(.5);
            play(p, .1);
            const auto v = play(p, .5);
            int n = 0;
            for (size_t i = side + 2; i < v.size(); i += 2) n += v[i - 2] <= 0 && v[i] > 0;
            return loudness(v) > .01 ? n / .5 : 0;
        };
        const auto near = [](double a, double b) { return std::abs(a - b) < b / 50; };
        for (const auto& data : {tunes::ym(), tunes::lha(tunes::ym())}) {
            CHECK(load(p, source("test.ym", data)));
            const auto s = p.current();
            CHECK(s && s->machine == player::Machine::Arcade && s->title == "Test tone" && s->author == "Somebody" && s->format == "YM2149" && s->rate == 50);
            CHECK(std::abs(s->length - 2 - player::fadeSeconds) < .01 && s->channels.size() == 3 && s->channels[0].notes.size() == 1 && s->channels[1].notes.empty());
            CHECK(std::abs(s->channels[0].notes[0].pitch - 69) < .1 && near(hear(0), 440));
        }
        for (const auto& data : {tunes::sndh(), tunes::ice(tunes::sndh())}) {
            CHECK(load(p, source("test.sndh", data)));
            auto s = p.current();
            CHECK(s && s->title == "Test tone" && s->author == "Somebody" && s->songs == 2 && s->song == 1 && std::abs(s->length - 2 - player::fadeSeconds) < .01);
            CHECK(!s->channels[0].notes.empty() && std::abs(s->channels[0].notes[0].pitch - 69) < .1 && near(hear(0), 440));
            CHECK(load(p, source("test.sndh", data), 2));
            s = p.current();
            CHECK(s && s->song == 2 && std::abs(s->length - 3 - player::fadeSeconds) < .01 && near(hear(0), 400));
            CHECK(!s->channels[0].notes.empty() && std::abs(s->channels[0].notes.back().pitch - 67.35) < .2);
        }
        for (bool two : {false, true}) {
            CHECK(load(p, source("test.sap", tunes::sap(two))));
            const auto s = p.current();
            CHECK(s && s->title == "Test tone" && s->author == "Somebody" && s->released == "1987" && s->format == (two ? "Pokey x 2" : "Pokey") && s->ended);
            CHECK(std::abs(s->length - 2) < .01 && s->channels.size() == (two ? 8 : 4) && !s->channels[0].notes.empty() && std::abs(s->channels[0].notes[0].pitch - 69) < .1);
            CHECK(near(hear(0), 440) && near(hear(1), two ? 880 : 440));
        }
        // The Spectrum
        CHECK(load(p, source("test.ay", tunes::ay())));
        if (const auto s = p.current()) {
            CHECK(s->title == "Test tone" && s->author == "Somebody" && s->songs == 2 && s->format == "AY-3-8910" && std::abs(s->length - 2 - player::fadeSeconds) < .01);
            CHECK(!s->channels[0].notes.empty() && std::abs(s->channels[0].notes[0].pitch - 69) < .1 && near(hear(0), 440));
        }
        CHECK(load(p, source("test.ay", tunes::ay()), 2));
        if (const auto s = p.current()) CHECK(s->title == "Beeps" && s->format == "Beeper" && s->channels.size() == 1 && s->channels[0].notes.size() == 1 && near(hear(0), 440));
        CHECK(load(p, source("test.stc", tunes::stc())));
        if (const auto s = p.current()) CHECK(s->format == "AY-3-8910" && std::abs(s->length - 64 * 2 / 50. - player::fadeSeconds) < .01 && std::abs(s->channels[0].notes[0].pitch - 69) < .1 && s->channels[1].notes.empty() && near(hear(0), 440));
        for (const bool old : {true, false}) {
            CHECK(load(p, source("test.psc", tunes::psc(old))));
            if (const auto s = p.current()) CHECK(s->title == "Test tone" && std::abs(s->length - 64 * 2 / 50. - player::fadeSeconds) < .01 && s->channels[0].notes.size() == 1 && std::abs(s->channels[0].notes[0].pitch - 69) < .2 && s->channels[1].notes.empty() && near(hear(0), 440));
        }
        CHECK(load(p, source("test.psg", tunes::psg())));
        if (const auto s = p.current()) CHECK(s->ended && std::abs(s->length - 2.02) < .01 && near(hear(0), 440));
        // The PC-98, with the player's own drums
        for (const bool two : {false, true}) {
            for (int c = 0; c < 24; ++c) p.mute(c, false);
            CHECK(load(p, source("test.s98", tunes::s98(two))));
            const auto s = p.current();
            CHECK(s && s->title == "Test tone" && s->author == (two ? "Somebody" : "") && s->released.empty() && s->format == (two ? "YM2608" : "YM2608") && s->remark.empty());
            CHECK(!s->ended && std::abs(s->length - 2 - player::fadeSeconds) < .01 && s->channels.size() == 16);
            CHECK(std::abs(s->channels[6].notes[0].pitch - 69) < .15 && s->channels[9].notes.size() >= 2 && std::abs(s->channels[9].notes[0].start - .5) < .01 && s->channels[10].notes.size() >= 2 && s->channels[11].notes.empty());
            const auto after = [&](double at) { p.seek(at); const auto v = play(p, .06); double left = 0, right = 0; for (size_t i = 0; i + 1 < v.size(); i += 2) { left += v[i] * v[i]; right += v[i + 1] * v[i + 1]; } return std::pair{left, right}; };
            p.mute(6, true);
            CHECK(after(.3).first < 1e-3);
            const auto [left, right] = after(.499);
            CHECK(left > .02 && right > .01 && left > right * 1.05); // both drums are on the left, and the bass drum on the right as well
            p.mute(9, true);
            CHECK(after(.499).first > .001 && after(.499).second < 1e-4);
            p.mute(10, true);
            CHECK(after(.499).first < 1e-4);
            p.mute(6, false);
            CHECK(near(hear(0), 440));
        }
        for (int c = 0; c < 24; ++c) p.mute(c, false);
        // The Sharp X68000, whose samples are in a second file
        for (int c = 0; c < 9; ++c) p.mute(c, false);
        for (const bool drums : {true, false}) {
            auto two = source("test.MDX", tunes::mdx());
            if (drums) two->others["drums-.pdx"] = tunes::pdx(); // signs do not count
            CHECK(load(p, two));
            const auto s = p.current();
            CHECK(s && s->title == "Test tone" && s->format == (drums ? "YM2151, MSM6258, Sharp X68000" : "YM2151, Sharp X68000") && !s->ended && s->remark.empty() == drums);
            const double beat = 1024. * 56 / 4000000;
            CHECK(std::abs(s->length - 4 * 48 * beat - player::fadeSeconds) < .1);
            CHECK(s->channels.size() == (drums ? 9 : 8) && s->channels[0].notes.size() > 3 && s->channels[1].notes.empty() && std::abs(s->channels[0].notes[0].pitch - 69) < .15);
            if (drums) {
                CHECK(s->channels[8].notes.size() > 3 && std::abs(s->channels[8].notes[1].start - 48 * beat) < .01 && std::abs(s->channels[8].notes[0].end - 4096 / 15625.) < .01);
                player::View now;
                p.view(now);
                CHECK(std::string(now.voices[8].name) == "PCM" && now.voices[8].number == 1);
                const auto both = play(p, .5);
                double right = 0;
                for (size_t i = 1; i < both.size(); i += 2) right = std::max(right, double(std::abs(both[i])));
                CHECK(right > .003); // the sample alone, as the note is on the left
                p.mute(8, true);
            }
            CHECK(near(hear(0), 440)); // also after a jump, which must not wake a voice that is off
            p.mute(8, false);
        }
        // The Super Nintendo, whose machine runs along
        for (int c = 0; c < 8; ++c) p.mute(c, false);
        CHECK(load(p, source("test.spc", tunes::spc())));
        if (const auto s = p.current()) {
            CHECK(s->title == "Test tone" && s->author == "Somebody" && s->released == "A game" && s->format == "S-DSP, Super Nintendo" && s->ended && std::abs(s->length - 2) < .01);
            CHECK(s->channels.size() == 8 && s->channels[0].notes.size() == 1 && s->channels[2].notes.empty());
            CHECK(std::abs(s->channels[0].notes[0].pitch - 69) < .2 && std::abs(s->channels[1].notes[0].pitch - 81) < .2 && near(hear(0), 440) && near(hear(1), 880));
            p.mute(1, true);
            p.seek(.5);
            play(p, .1);
            const auto v = play(p, .3);
            double right = 0;
            for (size_t i = 1; i < v.size(); i += 2) right = std::max(right, double(std::abs(v[i])));
            CHECK(right < 1e-3 && loudness(v) > .01);
            p.mute(1, false);
        }
        // Mute and solo, as on a mixer
        {
            CHECK(load(p, source("test.vgm", tunes::vgmFor(0xb0, 1789773, {0xbb, 15, 3, 0xbb, 0, 72, 0xbb, 2, 36, 0xbb, 1, 0xaf, 0xbb, 3, 0xaf}))));
            const auto heard = [&] { return std::string{p.muted(0) ? '-' : '1', p.muted(1) ? '-' : '2', p.muted(2) ? '-' : '3'}; };
            CHECK(heard() == "123");
            p.mute(1, true); CHECK(heard() == "1-3");
            p.solo(0, true); CHECK(heard() == "1--");
            p.solo(1, true); CHECK(heard() == "12-" && p.mutes(1)); // solo counts for more
            p.solo(0, false); CHECK(heard() == "-2-");
            const auto loud = [&] { p.seek(.1); play(p, .1); return loudness(play(p, .3)); };
            CHECK(loud() > .01);
            p.solo(1, false); p.solo(3, true); CHECK(heard() == "---" && loud() < .003);
            p.solo(3, false); CHECK(heard() == "1-3" && loud() > .01);
            CHECK(load(p, source("test.vgm", tunes::vgmFor(0xb0, 1789773, {0xbb, 0, 72, 0xbb, 1, 0xaf}))) && heard() == "123" && !p.mutes(1)); // the next tune begins with all
        }
        // The Pokey squeezes what its voices make together: two alike are only half as loud again as one
        {
            CHECK(load(p, source("test.vgm", tunes::vgmFor(0xb0, 1789773, {0xbb, 15, 3, 0xbb, 0, 72, 0xbb, 2, 72, 0xbb, 1, 0xaf, 0xbb, 3, 0xaf}))));
            for (int c = 0; c < 5; ++c) p.mute(c, false);
            const auto loud = [&](bool both) { p.mute(1, !both); p.seek(.1); play(p, .1); return loudness(play(p, .3)); };
            const double one = loud(false), two = loud(true);
            CHECK(one > .01 && two / one > 1.45 && two / one < 1.6);
        }
        // The NES mixes its triangle as loud as a pulse
        {
            CHECK(load(p, source("test.vgm", tunes::vgmFor(0x84, 1789773, {0xb4, 0, 0xbf, 0xb4, 1, 8, 0xb4, 2, 253, 0xb4, 3, 8, 0xb4, 8, 0xff, 0xb4, 10, 126, 0xb4, 11, 8}))));
            const auto alone = [&](int voice) { for (int c = 0; c < 5; ++c) p.mute(c, c != voice); p.seek(.1); play(p, .1); return loudness(play(p, .3)); };
            const double pulse = alone(0), triangle = alone(2);
            CHECK(pulse > .01 && triangle / pulse > .8 && triangle / pulse < 1.2);
        }
        // Consoles, each with a program of its own
        for (int c = 0; c < 16; ++c) p.mute(c, false);
        for (const auto& [name, data, format, song] : {std::tuple{"test.nsf", tunes::nsf(), "NES", 1}, {"test.nsf", tunes::nsf(), "NES, RP2C33", 2}, {"test.gbs", tunes::gbs(), "Game Boy", 0}, {"test.hes", tunes::hes(), "HuC6280, PC Engine", 0},
                 {"test.kss", tunes::kss(), "K051649, MSX", 0}, {"test.sgc", tunes::sgc(), "SN76489, Master System", 0}}) {
            CHECK(load(p, source(name, data), song));
            const auto s = p.current();
            CHECK(s && s->format == format && !s->ended && std::abs(s->length - 180 - player::fadeSeconds) < .1);
            CHECK(near(hear(1), 440));
            const auto v = std::find_if(s->channels.begin(), s->channels.end(), [](const auto& c) { return !c.notes.empty(); });
            CHECK(v != s->channels.end() && std::abs(v->notes[0].pitch - 69) < .15);
            if (std::string(name) == "test.hes") CHECK(s->song == 2);
            else if (std::string(name) != "test.kss") CHECK(s->title == "Test game" && s->author == "Somebody");
        }
        player::Settings brief;
        brief.endless = 10;
        p.apply(brief);
        uint32_t seed = 9;
        for (const auto& [name, whole] : {std::pair{"a.ym", tunes::ym()}, {"a.ym", tunes::lha(tunes::ym())}, {"a.sndh", tunes::sndh()}, {"a.sndh", tunes::ice(tunes::sndh())}, {"a.sap", tunes::sap()}, {"a.ay", tunes::ay()}, {"a.stc", tunes::stc()}, {"a.psg", tunes::psg()}, {"a.spc", tunes::spc()}, {"a.nsf", tunes::nsf()}, {"a.gbs", tunes::gbs()}, {"a.hes", tunes::hes()}, {"a.kss", tunes::kss()}, {"a.sgc", tunes::sgc()}, {"a.mdx", tunes::mdx()}, {"a.s98", tunes::s98(true)}})
            for (int i = 0, all = whole.size() < 700 && whole[0] != 'Z' ? 25 : 40; i < all; ++i) {
                auto m = whole;
                for (int k = 0; k < 4; ++k) { seed = seed * 1664525 + 1013904223; m[(seed >> 8) % m.size()] = uint8_t(seed >> 4); }
                if (i % 4 == 0) m.resize((seed >> 9) % m.size() + 1);
                auto s = source(name, m);
                s->others["drums.pdx"] = i % 3 ? tunes::pdx() : m;
                load(p, s);
            }
        p.apply({});
    }
    CHECK(load(p, source("drums.vgm", tunes::vgmWithSamples())));
    if (const auto s = p.current()) {
        CHECK(s->format == "YM2151, Sega PCM, A system" && s->remark.empty() && s->channels.size() == 9 && s->channels[8].notes.size() == 1);
        if (!s->channels[8].notes.empty()) CHECK(s->channels[8].notes[0].start == 0 && std::abs(s->channels[8].notes[0].end - .5) < .05);
        for (int c = 0; c < 8; ++c) p.mute(c, true);
        p.seek(.05);
        play(p, .05);
        const auto v = play(p, .3);
        int crossings = 0;
        double right = 0;
        for (size_t i = 2; i < v.size(); i += 2) { crossings += v[i - 2] <= 0 && v[i] > 0; right = std::max(right, double(std::abs(v[i + 1]))); }
        CHECK(std::abs(crossings / .3 - 4e6 / 128 * 255 / 256 / 64) < 10 && loudness(v) > .01 && right < 1e-4);
        player::View now;
        p.view(now);
        CHECK(now.voices[8].level > .3f);
        p.mute(8, true);
        play(p, .1);
        CHECK(loudness(play(p, .1)) < 1e-3);
        for (int c = 0; c < 9; ++c) p.mute(c, false);
    }
    {
        for (const auto& whole : {tunes::vgm(), tunes::vgmWithSamples()}) {
        for (size_t cut = 3; cut < whole.size(); cut += 7 + whole.size() / 90) { auto m = whole; m.resize(cut); load(p, source("cut.vgm", m)); }
        uint32_t seed = 5;
        for (int i = 0; i < 300; ++i) { // any byte may be wrong
            auto m = whole;
            for (int k = 0; k < 4; ++k) { seed = seed * 1664525 + 1013904223; m[(seed >> 8) % m.size()] = uint8_t(seed >> 24); }
            if (load(p, source("odd.vgm", m))) play(p, .02);
        }
        auto other = whole;
        for (int i = 0; i < 4; ++i) { other[size_t(0x0c + i)] = other[size_t(0x30 + i)]; other[size_t(0x30 + i)] = 0; }
        if (whole.size() < 5000) CHECK(!load(p, source("psg.vgm", other)));
        }
    }

    // Consoles and computers: each chip plays about 440 Hz, which has to be heard and to be shown
    {
        const struct { const char* name; size_t channels, voice; ar::Voice::Shape shape; std::vector<uint8_t> file; } chips[] = {
            {"SN76489", 4, 0, ar::Voice::Pulse, tunes::vgmFor(0x0c, 3579545, {0x50, 0x9f, 0x50, 0xbf, 0x50, 0xdf, 0x50, 0xff, 0x50, 0x80 | 14, 0x50, 254 >> 4, 0x50, 0x90})},
            {"YM2612", 6, 0, ar::Voice::Fm, tunes::vgmFor(0x2c, 7670453, {0x52, 0xb0, 7, 0x52, 0xb4, 0xc0, 0x52, 0x30, 1, 0x52, 0x34, 1, 0x52, 0x38, 1, 0x52, 0x3c, 1, 0x52, 0x40, 0, 0x52, 0x44, 127, 0x52, 0x48, 127, 0x52, 0x4c, 127,
                0x52, 0x50, 31, 0x52, 0x80, 15, 0x52, 0xa4, 0x24, 0x52, 0xa0, 0x3b, 0x52, 0x28, 0xf0})},
            {"YM3812", 9, 0, ar::Voice::Fm, tunes::vgmFor(0x50, 3579545, {0x5a, 0x20, 0x21, 0x5a, 0x23, 0x21, 0x5a, 0x40, 63, 0x5a, 0x43, 0, 0x5a, 0x60, 0xf0, 0x5a, 0x63, 0xf0, 0x5a, 0x80, 15, 0x5a, 0x83, 15, 0x5a, 0xa0, 0x44, 0x5a, 0xb0, 0x32})},
            {"AY-3-8910", 3, 1, ar::Voice::Pulse, tunes::vgmFor(0x74, 1789773, {0xa0, 7, 0x3d, 0xa0, 2, 254, 0xa0, 9, 15})},
            {"NES", 5, 0, ar::Voice::Pulse, tunes::vgmFor(0x84, 1789773, {0xb4, 0, 0xbf, 0xb4, 1, 8, 0xb4, 2, 253, 0xb4, 3, 8})},
            {"NES", 5, 0, ar::Voice::Pulse, tunes::vgmFor(0x84, 1789773, {0xb4, 0, 0xb0, 0xb4, 1, 8, 0xb4, 2, 253, 0xb4, 3, 8, 0x62, 0xb4, 0, 0xbf})},
            {"NES", 5, 2, ar::Voice::Triangle, tunes::vgmFor(0x84, 1789773, {0xb4, 8, 0xff, 0xb4, 10, 126, 0xb4, 11, 8})},
            {"NES", 5, 0, ar::Voice::Pulse, tunes::vgmFor(0x84, 1789773, {0xb4, 0x15, 1, 0xb4, 0, 0xbf, 0xb4, 1, 8, 0xb4, 2, 253, 0xb4, 3, 8})},
            {"Game Boy", 4, 1, ar::Voice::Pulse, tunes::vgmFor(0x80, 4194304, {0xb3, 0x16, 0x80, 0xb3, 0x14, 0x77, 0xb3, 0x15, 0xff, 0xb3, 6, 0x80, 0xb3, 7, 0xf0, 0xb3, 8, 0xd6, 0xb3, 9, 0x86})},
        };
        for (const auto& c : chips) {
            CHECK(load(p, source("chip.vgm", c.file)));
            const auto s = p.current();
            if (!s) continue;
            CHECK(s->format == c.name && s->channels.size() == c.channels && s->channels[c.voice].notes.size() == 1);
            if (!s->channels[c.voice].notes.empty()) CHECK(std::abs(s->channels[c.voice].notes[0].pitch - 69) < .3);
            p.seek(.2);
            play(p, .1);
            const auto v = play(p, .5);
            double mean = 0;
            for (size_t i = 0; i < v.size(); i += 2) mean += v[i] / double(v.size() / 2);
            int crossings = 0;
            for (size_t i = 2; i < v.size(); i += 2) crossings += v[i - 2] <= mean && v[i] > mean;
            CHECK(std::abs(crossings / .5 - 440) < 12 && loudness(v) > .01);
            if (std::abs(crossings / .5 - 440) >= 12 || loudness(v) <= .01) std::printf("  %s: %.0f Hz, loudness %.4f\n", c.name, crossings / .5, loudness(v));
            player::View now;
            p.view(now);
            CHECK(now.voices[c.voice].shape == c.shape && now.voices[c.voice].level > .5f);
            p.mute(int(c.voice), true);
            play(p, .1);
            const auto silent = play(p, .1);
            float low = 1, high = -1;
            for (float x : silent) { low = std::min(low, x); high = std::max(high, x); }
            CHECK(high - low < .003f);
            if (high - low >= .003f) std::printf("  %s: still %.4f\n", c.name, double(high - low));
            p.mute(int(c.voice), false);
        }
        CHECK(!load(p, source("other.vgm", tunes::vgmFor(0xb8, 22579200, {0xc5, 0, 0, 0}))));
    }

    // Things that are not tunes
    CHECK(!load(p, source("x.sid", {1, 2, 3})));
    CHECK(!p.playing() && !p.loading() && !p.current());
    CHECK(!load(p, source("x.mod", std::vector<uint8_t>(5000, 0x55))));
    for (size_t cut : {60u, 200u, 1100u, 1600u}) { // broken files may play or not, but nothing else
        auto m = tunes::module();
        m.resize(cut);
        load(p, source("cut.mod", m));
        auto t = tunes::sid();
        t.resize(std::min(cut, t.size()) - 20);
        load(p, source("cut.sid", t));
    }

    CHECK(core::isTuneName("mod.title") && core::isTuneName("title.MOD") && core::isTuneName("a.sid") && !core::isTuneName("readme.txt"));
    CHECK(core::plainName("mdat.turrican").first == "turrican" && core::plainName("a.b.xm").first == "a.b" && core::plainName("Two.sid").first == "Two");
    CHECK(core::isSidName("x.SID") && !core::isSidName("sid"));
    CHECK(core::safeFileName("../../etc/passwd") == "passwd" && core::safeFileName("..") == "tune");
    core::Json j;
    CHECK(core::Json::parse("{\"a\": [1, -2.5e1, \"\\u00e9\\ud83d\\ude00\", true, null]}", j) && j["a"].items.size() == 5 && j["a"].items[1].num() == -25 && j["a"].items[2].text() == "\xc3\xa9\xf0\x9f\x98\x80");
    for (const char* bad : {"", "{", "[1,]", "{\"a\"}", "tru", "\"\\u12\"", "1 2", "[1"}) CHECK(!core::Json::parse(bad, j));
    std::printf(failures ? "%d failed\n" : "all good\n", failures);
    return failures != 0;
}
