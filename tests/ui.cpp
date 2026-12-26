// Drives the interface without a window. With arguments it plays a file and writes pictures:
//   test-ui <file> <seconds> <width> <height> <scale> <touch 0|1> <player|local|server|info|stereo> <out.ppm>
#include "check.h"
#include "tunes.h"
#include "ui/app.h"
#ifdef CHIPPLAYER_GAMES
#include "../third_party/openmpt/include/miniz/miniz.h"
#include "core/files.h"
#endif
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <tuple>
#include <cstring>
#include <fstream>
#include <thread>

namespace {
struct Desk final : ui::Platform {
    int asked = 0;
    bool tv = false;
    bool television() const override { return tv; }
    void openFiles() override { ++asked; }
    void typing(bool, ui::Rect, Text) override {}
    std::string clipboard() override { return "tunes.example.org/"; }
    void playing(bool, const std::string&) override {}
};
void write(const ui::Canvas& c, const char* path) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << c.width() << " " << c.height() << "\n255\n";
    for (int i = 0; i < c.width() * c.height(); ++i) { const uint32_t p = c.pixels()[i]; const char rgb[] = {char(p >> 16), char(p >> 8), char(p)}; f.write(rgb, 3); }
}
size_t colours(const ui::Canvas& c) {
    std::vector<uint32_t> all(c.pixels(), c.pixels() + size_t(c.width()) * size_t(c.height()));
    std::sort(all.begin(), all.end());
    return size_t(std::unique(all.begin(), all.end()) - all.begin());
}
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
template <class F> bool wait(ui::App& app, F&& until, double seconds = 30) {
    for (const double end = now() + seconds; now() < end;) {
        app.tick(now());
        if (until()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
}

#ifdef CHIPPLAYER_GAMES
namespace {
void controls() {
    game::Machine m;
    game::Controls c;
    using game::Controls;
    CHECK(c.find(true, "k306") == game::B && c.find(true, "k27") == Controls::Key + 27 && c.find(false, "k27") == -1);
    c.hold(m, true, "k273", true); c.hold(m, true, "b11", true);
    CHECK(c.held(game::Up));
    c.hold(m, true, "k273", false);
    CHECK(c.held(game::Up));                    // the gamepad still does
    c.hold(m, true, "b11", false);
    CHECK(!c.held(game::Up));
    c.choose(true, game::B, "k32");             // it was the space bar
    CHECK(c.find(true, "k32") == game::B && c.find(true, "k306") == -1 && c.find(true, "b0") == game::B);
    CHECK(c.names(true, game::B, true) == "Space" && c.names(true, Controls::Key + 32, true).empty());
    c.choose(false, game::Start, "2.b3");
    core::Json j;
    CHECK(core::Json::parse(c.save().dump(), j));
    game::Controls again;
    again.load(j);
    CHECK(again.find(true, "k32") == game::B && again.find(false, "2.b3") == game::Start && again.find(true, "k306") == -1);
    CHECK(core::Json::parse(R"({"computers":[{"by":"k1","holds":77},{"by":7,"holds":0},{"by":"k65","holds":4}],"consoles":3})", j));
    again.load(j);                              // from somebody else
    CHECK(again.find(true, "k1") == -1 && again.find(true, "k65") == game::Up && again.find(false, "2.b3") == game::Start);
    again.usual(true);
    CHECK(again.find(true, "k306") == game::B);
}
void gameFiles() {
    using game::Shelf;
    CHECK(Shelf::isGame("Some Game.D64") && Shelf::isGame("a.nes") && !Shelf::isGame("a.sid") && !Shelf::isGame("nes"));
    CHECK(Shelf::isEmulator("vice_x64_libretro_android.so") && Shelf::isEmulator("gambatte_libretro.dll") && !Shelf::isEmulator("other_libretro.so") && !Shelf::isEmulator("vice_x64_libretro.txt"));
    CHECK(Shelf::plain("Last Game, The (Europe) [a]") == Shelf::plain("The Last_Game"));
    std::string rest;
    CHECK(Shelf::diskOf("Game (1991)(Firm)(Disk 2 of 3)[a]", rest) == 20 && rest == "Game (1991)(Firm)[a]");
    CHECK(Shelf::diskOf("Game (Disk 1 Side B)", rest) == 11 && Shelf::diskOf("Game (Europe) (Side B)", rest) == 11 && Shelf::diskOf("Game (Disk B)", rest) == 20 && Shelf::diskOf("Game (Disk 12 of 13)", rest) == 120);
    CHECK(Shelf::diskOf("Game (Disk Magazine)", rest) == 0 && Shelf::diskOf("Side by side", rest) == 0 && rest == "Side by side");
    {
        const auto at = std::filesystem::temp_directory_path() / ("chipplayer-shelf-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(at / "more");
        for (const char* f : {"Two (Side B).d64", "Two (Side A).d64", "Ten (Disk 10).d64", "Ten (Disk 2).d64", "Ten (Disk 1).d64", "One.d64", "more/Two (Side B).d64", "vice_x64_libretro.so"}) core::writeFile(at / f, "x", 1);
        Shelf s;
        s.open(at, {at});
        const auto two = s.find("Two", "", "sid"), ten = s.find("Ten", "", "sid"), one = s.find("One", "", "sid");
        CHECK(two.file.filename() == "Two (Side A).d64" && two.disks.size() == 2 && two.disks[1].filename() == "Two (Side B).d64" && two.disks[1].parent_path() == at);
        CHECK(ten.disks.size() == 3 && ten.disks[2].filename() == "Ten (Disk 10).d64" && one && one.disks.empty());
        std::filesystem::remove_all(at);
    }
    mz_zip_archive z{};
    void* packed = nullptr;
    size_t size = 0;
    CHECK(mz_zip_writer_init_heap(&z, 0, 0) && mz_zip_writer_add_mem(&z, "read me.txt", "no", 2, 1) && mz_zip_writer_add_mem(&z, "../../up/a.prg", "game", 4, 1) && mz_zip_writer_finalize_heap_archive(&z, &packed, &size));
    std::vector<uint8_t> zip(static_cast<uint8_t*>(packed), static_cast<uint8_t*>(packed) + size), out;
    mz_zip_writer_end(&z);
    mz_free(packed);
    std::string name;
    CHECK(Shelf::unzip(zip, name, out) && name == "a.prg" && std::string(out.begin(), out.end()) == "game");
    zip.resize(size / 2);
    CHECK(!Shelf::unzip(zip, name, out));
}
}
#endif

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() / ("chipplayer-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder / "sub");
    CHECK(ui::App::usualServer == "https://chipplayer.dsys.org");
    ui::App::usualServer = "http://127.0.0.1:9"; // nobody is there: the tests press CONNECT too, and must not bother the real one
    Desk desk;
    player::Player player;
    player.prepare(48000);
    std::vector<float> out(960);
#ifdef CHIPPLAYER_GAMES
    if (argc == 1) { controls(); gameFiles(); }
#endif
    if (argc == 9) {
        {
            ui::App app(desk, player, folder / "settings.json", {}, std::atoi(argv[6]));
            app.resize(std::atoi(argv[3]), std::atoi(argv[4]), std::atof(argv[5]));
            const std::string what = argv[7];
            app.open({core::pathFromUtf8(argv[1])});
            wait(app, [&] { return player.current() && player.current()->complete; });
            if (what == "local") { app.show(ui::App::Tab::Local); app.open({fs::absolute(argv[1]).parent_path()}); }
            else if (what == "bundle") { app.show(ui::App::Tab::Local); app.key(ui::Key::Escape); }
            else if (what == "server") app.show(ui::App::Tab::Server);
            else if (what == "info") app.show(ui::App::Tab::Info);
            else if (what == "stereo") app.showStereo();
            else app.showPlayer();
            player.seek(std::max(0., std::atof(argv[2]) - .2));
            for (int i = 0; i < 20; ++i) player.render(out.data(), 480);
            app.tick(now());
            const double t = now();
            for (int i = 0; i < 20; ++i) app.paint();
            std::printf("%.1f ms per picture, message: %s\n", (now() - t) * 50, app.status().c_str());
            write(app.paint(), argv[8]);
        }
        fs::remove_all(folder);
        return 0;
    }

    const auto mod = tunes::module();
    const auto sid = tunes::sid();
    CHECK(core::writeFile(folder / "test one.mod", mod.data(), mod.size()));
    CHECK(core::writeFile(folder / "Two.sid", sid.data(), sid.size()));
    CHECK(core::writeFile(folder / "notes.txt", "no", 2));
    {
        ui::App app(desk, player, folder / "settings.json");
        CHECK(app.serverField() == ui::App::usualServer && app.idle()); // typed in, but not asked
        CHECK(app.rows() == 3); // a new user sees the bundled tunes: "..", and two folders
        app.choose(1);
        CHECK(app.rows() > 40);
        app.choose(2);
        CHECK(wait(app, [&] { return player.current() != nullptr; }));
        app.open({folder});
        app.resize(1320, 850, 1);
        app.paint();
        CHECK(app.rows() == 4); // "..", sub and two tunes
        app.choose(3);
        CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::C64; }));
        CHECK(player.playing());
        for (const auto& [w, h, scale] : {std::tuple{1320, 850, 1.}, {2640, 1700, 2.}, {1080, 2340, 2.6}, {2340, 1080, 2.6}, {500, 500, 1.}, {340, 340, 1.}}) {
            app.resize(w, h, scale);
            for (auto t : {ui::App::Tab::Local, ui::App::Tab::Server, ui::App::Tab::Info, ui::App::Tab::Stats}) {
                for (bool list : {true, false}) {
                    app.show(t);
                    if (!list) app.showPlayer();
                    player.render(out.data(), 480);
                    app.tick(now());
                    CHECK(colours(app.paint()) > 50);
                    // Pressing anywhere does no harm.
                    for (double y = 3; y < h; y += 17 * scale) for (double x = 3; x < w; x += w / 11.) { app.mouseDown(x, y); app.mouseMove(x + 1, y + 1); app.mouseUp(); app.tick(now()); }
                }
            }
        }
        CHECK(desk.asked > 0);
        { // the arcade's panels, in every shape
            const auto vgm = tunes::vgm();
            CHECK(core::writeFile(folder / "sub" / "arcade.vgm", vgm.data(), vgm.size()));
            app.open({folder / "sub" / "arcade.vgm"});
            CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::Arcade; }));
            for (const auto& [w, h, scale] : {std::tuple{1320, 850, 1.}, {1080, 2340, 2.6}, {2340, 1080, 2.6}, {340, 340, 1.}}) {
                app.resize(w, h, scale);
                app.showPlayer();
                player.render(out.data(), 480);
                app.tick(now());
                CHECK(colours(app.paint()) > 50);
                for (double y = 3; y < h; y += 17 * scale) for (double x = 3; x < w; x += w / 11.) { app.mouseDown(x, y); app.mouseUp(); app.tick(now()); app.paint(); }
            }
            app.open({folder});
            app.choose(3);
            CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::C64; }));
        }
        { // the same on a phone, upright
            app.resize(1080, 2340, 1080 / 390.);
            app.showPlayer();
            app.tick(now());
            app.paint();
            const auto was = player.settings();
            double at = 0;
            for (double y = 300; y < 2000 && !at; y += 12) { app.mouseDown(130, y); app.mouseUp(); app.tick(now()); app.paint(); if (player.settings().dual.on != was.dual.on) at = y; }
            CHECK(at > 0);
            app.mouseDown(130, at); app.mouseUp();
            CHECK(player.settings().dual.on == was.dual.on);
        }
        { // DUAL SID, by its button, and a later start knows it
            app.resize(1320, 850, 1);
            app.tick(now());
            app.paint();
            const auto was = player.settings();
            app.mouseDown(960, 467); app.mouseUp();
            CHECK(player.settings().dual.on != was.dual.on);
            app.paint();
            app.mouseDown(337, 159); app.mouseUp(); // L of voice 1
            CHECK(player.settings().dual.on && player.settings().dual.side[0] == player::Side::Left);
            app.save();
            Desk other;
            player::Player second;
            ui::App again(other, second, folder / "settings.json");
            CHECK(second.settings().dual.on && second.settings().dual.side[0] == player::Side::Left && second.settings().dual.detune == player.settings().dual.detune);
        }
        app.key(ui::Key::Escape);
        app.open({folder / "test one.mod", folder / "Two.sid"});
        CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::Amiga; }));
        app.key(ui::Key::Next);
        CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::C64; }));
        { // a short tune that was asked for plays, and is not left out like a sound effect
            const auto brief = tunes::psg();
            for (const char* f : {"short 1.psg", "short 2.psg", "short 3.psg"}) CHECK(core::writeFile(folder / "sub" / f, brief.data(), brief.size()));
            app.setSkipShort(true);
            app.setRepeat(ui::App::Repeat::Off);
            app.open({folder / "sub" / "short 1.psg", folder / "sub" / "short 2.psg", folder / "sub" / "short 3.psg"});
            CHECK(wait(app, [&] { return player.current() && player.current()->format == "AY-3-8910" && player.current()->complete; }));
            CHECK(!wait(app, [&] { return app.current().name != "short 1"; }, .3));
            for (const char* f : {"short 1.psg", "short 2.psg", "short 3.psg"}) fs::remove(folder / "sub" / f);
        }
        { // from one tune to the next there is no picture of an empty player
            app.open({folder / "test one.mod"});
            CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::Amiga && player.current()->complete; }));
            app.resize(1320, 850, 1);
            const auto corner = [&] { const auto& c = app.paint(); return c.pixels()[size_t(c.width()) * 84 + 16]; }; // the list's frame, in the machine's colour
            const auto amiga = corner();
            app.open({folder / "Two.sid"});
            uint32_t other = amiga;
            int early = 0;
            CHECK(!player.current());
            CHECK(wait(app, [&] { other = corner(); early += !player.current() && other != amiga; return player.current() != nullptr; }));
            CHECK(early == 0 && corner() != amiga);
            app.open({folder / "test one.mod"});
            app.tick(now());
            CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::Amiga; }) && corner() == amiga);
        }
        { // a search can be corrected where the mistake is
            ui::App typing(desk, player, folder / "typing.json");
            typing.connect("127.0.0.1:9", "");
            typing.setSearch("comando");
            CHECK(typing.text() == "comando");
            for (int i = 0; i < 4; ++i) typing.key(ui::Key::Left);
            typing.type("m");
            CHECK(typing.text() == "commando");
            typing.key(ui::Key::Home); typing.type("\xc3\xa9 "); typing.key(ui::Key::Left); typing.key(ui::Key::Backspace);
            CHECK(typing.text() == " commando");
            typing.key(ui::Key::Delete); typing.key(ui::Key::End); typing.type("s");
            CHECK(typing.text() == "commandos");
            typing.key(ui::Key::Backspace); typing.key(ui::Key::SelectAll); typing.type("x");
            CHECK(typing.text() == "x");
            typing.key(ui::Key::Escape);
        }
        { // MINE counts what was heard, once each time it is played, and remembers it
            std::vector<float> out(2 * 4800);
            double t = now();
            const auto hear = [&](double seconds) { for (double s = 0; s < seconds; s += .1) { player.render(out.data(), 4800); app.tick(t += .1); } };
            const auto play = [&](const char* name, player::Machine machine) { app.open({folder / name}); app.setRepeat(ui::App::Repeat::Tune); CHECK(wait(app, [&] { return player.current() && player.current()->machine == machine && player.current()->complete; })); t = now(); };
            const auto counted = [&] { app.showStats(ui::App::Stats::Mine); return app.rows(); };
            app.show(ui::App::Tab::Stats);
            CHECK(counted() == 0);
            play("Two.sid", player::Machine::C64);
            hear(20);
            CHECK(counted() == 0);              // not yet
            hear(40);
            CHECK(counted() == 1);
            hear(40);
            play("test one.mod", player::Machine::Amiga);
            hear(40);
            CHECK(counted() == 2);
            play("test one.mod", player::Machine::Amiga);
            hear(40);
            app.showStats(ui::App::Stats::Mine);
            CHECK(app.rows() == 2 && app.playsOf(0) == 2 && app.playsOf(1) == 1);
            for (const auto& [w, h, scale] : {std::tuple{1320, 850, 1.}, {1080, 2340, 2.6}, {2340, 1080, 2.6}}) { app.resize(w, h, scale); CHECK(colours(app.paint()) > 20); }
            app.choose(1);
            CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::C64; }));
            Desk other;
            player::Player second;
            ui::App again(other, second, folder / "settings.json");
            again.show(ui::App::Tab::Stats);
            again.showStats(ui::App::Stats::Mine);
            CHECK(again.rows() == 2 && again.playsOf(0) == 2);
            app.setRepeat(ui::App::Repeat::Off);
            app.show(ui::App::Tab::Local);
        }
        app.open({folder / "notes.txt"});
        CHECK(wait(app, [&] { return !app.status().empty(); }));
    }
    { // swiping over a phone's screen does not disturb the music; dragging the notes moves it once, at the end
        ui::App app(desk, player, folder / "phone.json", {}, true);
        app.open({folder / "Two.sid"});
        CHECK(wait(app, [&] { return player.current() && player.current()->machine == player::Machine::C64 && player.current()->complete; }));
        app.resize(1080, 2340, 1080 / 390.);
        app.showPlayer();
        app.tick(now());
        app.paint();
        player.seek(5);
        player.play(true);
        int jumps = 0;
        const auto swipe = [&](double x, double y, double dx, double dy) {
            double before = player.position();
            const auto look = [&] {
                if (std::abs(player.position() - before) > .001) ++jumps;
                player.render(out.data(), 480);
                before = player.position();
            };
            app.mouseDown(x, y);
            look();
            for (int i = 1; i <= 20; ++i) { app.mouseMove(x + dx * i / 20, y + dy * i / 20); look(); app.tick(now()); app.paint(); }
            app.mouseUp();
            look();
        };
        for (double y = 2300; y > 700; y -= 40) swipe(500, y, 90, -600);
        CHECK(jumps == 0);
        int moved = 0;
        for (double y = 2300; y > 700; y -= 40) { jumps = 0; swipe(600, y, -300, 40); CHECK(jumps <= 1); moved += jumps; }
        CHECK(moved > 3);
        jumps = 0;
        for (double y = 2300; y > 1800; y -= 20) swipe(500, y, 0, 0); // a tap on the line does, too
        CHECK(jumps > 0);
    }
    CHECK(fs::exists(folder / "settings.json"));
    {
        const std::string own = "{\"server\": \"http://127.0.0.1:9\"}";
        CHECK(core::writeFile(folder / "own.json", own.data(), own.size()));
        ui::App app(desk, player, folder / "own.json");
        CHECK(app.serverField() == "http://127.0.0.1:9");
    }

    // With a remote control: down to the first folder's third tune, then to the buttons and back
    if (!player::bundledTunes().empty()) {
        desk.tv = true;
        ui::App app(desk, player, folder / "tv.json");
        app.resize(1280, 720, 1);
        app.paint();
        CHECK(app.rows() == 2);
        app.remote(ui::Key::Enter);
        CHECK(app.rows() > 40);
        for (auto k : {ui::Key::Down, ui::Key::Down, ui::Key::Down, ui::Key::Enter}) app.remote(k);
        CHECK(wait(app, [&] { return player.current() != nullptr; }));
        const auto first = player.current();
        app.remote(ui::Key::Down);
        app.remote(ui::Key::Enter);
        CHECK(wait(app, [&] { return player.current() && player.current() != first && player.current()->title != first->title; }));
        if (const char* path = std::getenv("TV_PICTURE")) { player.render(out.data(), 480); app.tick(now()); write(app.paint(), path); }
        // From the list to the right and down there has to be a way to the pause button.
        app.remote(ui::Key::Right);
        for (int i = 0; i < 12; ++i) app.remote(ui::Key::Down);
        if (const char* path = std::getenv("TV_PICTURE")) write(app.paint(), path);
        app.remote(ui::Key::Right); // from "previous" to "pause"
        CHECK(player.playing());
        app.remote(ui::Key::Enter);
        CHECK(!player.playing() && player.current());
        CHECK(app.back());
        CHECK(app.rows() == 2);
        CHECK(!app.back());
        // Any walk is safe, and never loses the cursor.
        const ui::Key walk[] = {ui::Key::Left, ui::Key::Right, ui::Key::Up, ui::Key::Down, ui::Key::Enter};
        uint32_t seed = 7;
        for (int i = 0; i < 3000; ++i) { seed = seed * 1664525 + 1013904223; app.remote(walk[(seed >> 16) % 5]); if (i % 7 == 0) app.tick(now()); }
        app.paint();
        while (app.back()) {}
    }
    fs::remove_all(folder);
    std::printf(failures ? "%d failed\n" : "all good\n", failures);
    return failures != 0;
}
