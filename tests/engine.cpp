#include "check.h"
#include "core/files.h"
#include "core/json.h"
#include "player/player.h"
#include "tunes.h"
#include <chrono>
#include <cmath>
#include <thread>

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
