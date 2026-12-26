// The lists and orders for cars and other places without our screen, with bundled tunes, own ones, and a server that is not there.
// With an address as argument it browses and plays from that server as well.
#include "check.h"
#include "core/files.h"
#include "tunes.h"
#include "ui/remote.h"
#include <chrono>
#include <thread>
#ifndef _WIN32
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
struct Nowhere final : ui::Platform {
    void openFiles() override {}
    void typing(bool, ui::Rect, Text) override {}
    std::string clipboard() override { return {}; }
    void playing(bool, const std::string&) override {}
};
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    using ui::Remote;
    const auto home = fs::temp_directory_path() / ("chipplayer-remote-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(home / "tunes");
    const auto sid = tunes::sid();
    CHECK(core::writeFile(home / "tunes" / "My own.sid", sid.data(), sid.size()));
    CHECK(core::writeFile(home / "tunes" / "smpl.part", "x", 1));
    ui::App::usualServer = argc > 1 ? argv[1] : "http://127.0.0.1:9";
    CHECK(Remote::cleanWords("Play Commando, by Rob Hubbard!") == "commando rob hubbard" && Remote::cleanWords(" the play ") == "the" && Remote::cleanWords("").empty());

    Nowhere nowhere;
    std::string error, title;
    std::vector<Remote::Node> nodes;
    const auto wait = [](ui::App& app, player::Player& player, auto&& until) {
        std::vector<float> out(960);
        for (const double end = now() + 120; now() < end;) { app.tick(now()); player.render(out.data(), 480); if (until()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        return false;
    };
    {
        player::Player player;
        player.prepare(48000);
        std::recursive_mutex lock;
        ui::App app(nowhere, player, home / "settings.json", home / "tunes", true);
        Remote r(app, lock, home / "recent.json");
        CHECK(r.children("/", nodes, error) && nodes.size() == 4 && nodes[0].folder);
        CHECK(r.children("recent", nodes, error) && nodes.empty());
        CHECK(r.children("bundled", nodes, error) && nodes.size() == 2 && nodes[0].folder);
        CHECK(r.children("bundled/c64", nodes, error) && nodes.size() > 40 && !nodes[0].folder);
        CHECK(app.now().title.empty() && !app.now().any && !app.now().next);
        CHECK(r.play(nodes[3].id, error) && app.now().loading && app.now().title == nodes[3].title && app.now().next);
        CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading && app.now().position > 2.1; }));
        r.remember();
        app.play(false);
        CHECK(!app.now().playing && app.now().any);
        CHECK(r.resume(error) && app.now().playing);
        app.skip(1);
        CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading; }));
        CHECK(r.children("recent", nodes, error) && nodes.size() == 1);
        CHECK(app.cover(64).width() == 64);
        CHECK(r.children("mine", nodes, error) && nodes.size() == 1 && nodes[0].title == "My own");
        CHECK(r.play(nodes[0].id, error) && wait(app, player, [&] { return app.now().playing && !app.now().loading && app.now().position > 2.1; }) && !app.now().next);
        r.remember();
        { // the tunes of a song come before the next song
            using Repeat = ui::App::Repeat;
            const auto end = [&] { // hears the last moment, and waits for what comes then
                CHECK(wait(app, player, [&] { return player.current() && player.current()->complete; }));
                app.seek(app.now().length);
                CHECK(wait(app, player, [&] { const auto n = app.now(); return n.loading || !n.any || n.position < n.length / 2; }));
            };
            const auto plays = [&](int tune, const std::string& name) { return wait(app, player, [&] { const auto n = app.now(); return n.playing && !n.loading && n.song == tune && n.title == name; }); };
            const auto own = ui::App::Playable{"My own", "", "SID", home / "tunes" / "My own.sid", {}, -1};
            auto other = own;
            other.name = "Another one";
            app.playList({own, other}, 0);
            const auto name = [&] { return app.current().name; };
            const auto title = [&] { return app.now().title; };
            CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading; }) && app.now().songs == 2 && app.now().song == 1);
            const auto shown = title();
            CHECK(plays(1, shown) && name() == "My own");
            end(); CHECK(plays(2, shown) && name() == "My own");
            app.setRepeat(Repeat::Song);
            end(); CHECK(plays(1, shown) && name() == "My own");
            app.setRepeat(Repeat::Tune);
            end(); CHECK(plays(1, shown) && name() == "My own" && app.now().repeat == Repeat::Tune);
            app.setRepeat(Repeat::Off);
            end(); CHECK(plays(2, shown) && name() == "My own");
            end(); CHECK(wait(app, player, [&] { return name() == "Another one" && app.now().playing && app.now().song == 1; }));
            app.skip(-1); // the buttons go from song to song
            CHECK(name() == "My own");
            // Sound effects are left out, whether their lengths are known before or only when they are open.
            const auto& tunes = player::bundledTunes();
            const int commando = int(std::find_if(tunes.begin(), tunes.end(), [](const auto& t) { return t.title == "Commando" && t.folder == "c64"; }) - tunes.begin());
            const auto& lengths = tunes[size_t(commando)].lengths;
            app.playList({{"Commando", "", "SID", {}, {}, commando}, other}, 0);
            CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading; }) && app.now().songs == 19);
            int before = 0, music = 0;
            for (double l : lengths) music += l >= 10;
            for (int i = 0; i < 25 && name() == "Commando"; ++i) {
                CHECK(wait(app, player, [&] { return !app.now().loading && app.now().playing && app.now().song != before; }));
                if (name() != "Commando") break;
                before = app.now().song;
                CHECK(lengths[size_t(before - 1)] >= 10);
                --music;
                end();
            }
            CHECK(music == 0 && name() == "Another one");
            app.setSkipShort(false); // now they all play
            app.playList({{"Commando", "", "SID", {}, {}, commando}, other}, 0);
            CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading && app.now().songs == 19; }));
            for (int by : {1, 1}) { app.otherSong(by); CHECK(wait(app, player, [&] { return app.now().playing && !app.now().loading; })); }
            CHECK(app.now().song == 3 && lengths[3] < 10);
            end(); CHECK(wait(app, player, [&] { return app.now().playing && app.now().song == 4; }));
            app.setSkipShort(true);
            const auto beeps = tunes::ay();
            CHECK(core::writeFile(home / "Beeps.ay", beeps.data(), beeps.size()));
            app.playList({{"Beeps", "", "AY", home / "Beeps.ay", {}, -1}, other}, 0);
            CHECK(wait(app, player, [&] { return app.now().playing && app.now().songs == 2; }) && app.now().song == 1); // it was asked for
            end(); CHECK(wait(app, player, [&] { return name() == "Another one" && app.now().playing; }));
            app.playList({{"Beeps", "", "AY", home / "Beeps.ay", {}, -1}}, 0);
            CHECK(wait(app, player, [&] { return app.now().playing && app.now().songs == 2; }));
            app.otherSong(1); CHECK(wait(app, player, [&] { return app.now().playing && app.now().song == 2; })); // so was this
            app.playList({own}, 0);
            CHECK(plays(1, shown));
            app.setRepeat(Repeat::Song); // and both are remembered
            app.setSkipShort(false);
        }
        CHECK(r.children("recent", nodes, error) && nodes.size() == 2 && nodes[0].title == "My own");
        title = nodes[1].title;
        CHECK(r.playWords("play Commando by Rob Hubbard", error) && core::lower(app.now().title) == "commando");
        CHECK(r.children("find:my own", nodes, error) && nodes.size() == 1);
        CHECK(r.children("find:commando", nodes, error) && nodes.size() > 1 && nodes[0].title == "Commando" && nodes[0].detail.find("Rob Hubbard") == 0 && nodes[0].detail.find("19 tunes") != std::string::npos); // not the bionic one
        CHECK(!r.playWords("zzzz qqqq", error) && !error.empty());
        for (const char* bad : {"", "x", "tune:", "tune:1", "tune:9999:bundled/c64", "tune:-5:mine", "tune:0:nothing", "dir:", "dir:x"}) { error.clear(); CHECK(!r.play(bad, error) && !error.empty()); }
        error.clear();
        CHECK(!r.children("nothing", nodes, error) && nodes.size() == 1 && nodes[0].folder); // a line that says why
        CHECK(app.serverAddress().empty() && r.children("server", nodes, error) && nodes.size() == 1 && nodes[0].id == "connect"); // nobody has been asked yet
        error.clear();
        const bool there = r.children("connect", nodes, error);
        CHECK(there == (argc > 1) && app.serverAddress() == ui::App::usualServer);
        if (there) {
            CHECK(nodes.size() > 3 && nodes[0].folder);
            while (nodes[0].folder && error.empty()) { std::printf("%s\n", nodes[0].id.c_str()); CHECK(r.children(std::string(nodes[0].id), nodes, error) && !nodes.empty()); if (nodes.empty()) break; }
            std::printf("%zu, %s, last %s\n", nodes.size(), nodes[0].title.c_str(), nodes.back().id.c_str());
        } else {
            CHECK(!error.empty() && nodes.size() == 1 && nodes[0].id == "again:connect");
            CHECK(!r.children("again:connect", nodes, error));
            CHECK(r.playWords("commando", error)); // the bundled one does
        }
    }
    { // another day
        player::Player player;
        player.prepare(48000);
        std::recursive_mutex lock;
        ui::App app(nowhere, player, home / "settings.json", home / "tunes", true);
        Remote r(app, lock, home / "recent.json");
        CHECK(r.children("recent", nodes, error) && nodes.size() == 2 && nodes[1].title == title && app.now().repeat == ui::App::Repeat::Song && !app.skipsShort());
        CHECK(r.children("last", nodes, error) && nodes.size() == 1 && nodes[0].title == "My own");
        CHECK(r.playWords("", error) && app.now().title == "My own" && app.now().next);
        CHECK(wait(app, player, [&] { return app.now().playing; }));
    }
    const std::string odd = "[{\"name\":\"x\"},{\"bundled\":\"gone\",\"name\":\"y\"},7,{\"path\":\"/gone\",\"name\":\"z\"}]";
    CHECK(core::writeFile(home / "recent.json", odd.data(), odd.size()));
    {
        player::Player player;
        player.prepare(48000);
        std::recursive_mutex lock;
        ui::App app(nowhere, player, home / "settings.json", home / "tunes", true);
        Remote r(app, lock, home / "recent.json");
        CHECK(r.children("recent", nodes, error) && nodes.empty() && r.resume(error) && app.now().loading);
    }
#ifndef _WIN32
    { // a server takes its time: the song after this one is asked for once, and not the one after that as well
        const int slow = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in here{};
        here.sin_family = AF_INET;
        here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof here;
        CHECK(!bind(slow, reinterpret_cast<sockaddr*>(&here), size) && !listen(slow, 8) && !getsockname(slow, reinterpret_cast<sockaddr*>(&here), &size)); // it never answers
        player::Player player;
        player.prepare(48000);
        ui::App app(nowhere, player, home / "slow.json", home / "tunes", true);
        CHECK(app.skipsShort()); // as long as nobody says otherwise
        app.connect("http://127.0.0.1:" + std::to_string(ntohs(here.sin_port)), "");
        const auto far = [](const char* name) { ui::App::Playable p; p.name = name; p.entry.name = name; p.entry.files.push_back({"x.sid", std::string("files/") + name}); return p; };
        app.playList({{"My own", "", "SID", home / "tunes" / "My own.sid", {}, -1}, far("second"), far("third"), far("fourth")}, 0);
        CHECK(wait(app, player, [&] { return app.now().playing && player.current()->complete; }));
        app.otherSong(1);
        CHECK(wait(app, player, [&] { return app.now().playing && app.now().song == 2 && player.current()->complete; }));
        app.seek(app.now().length);
        CHECK(wait(app, player, [&] { return app.current().name != "My own"; }));
        for (int i = 0; i < 50; ++i) app.tick(now());
        CHECK(app.current().name == "second" && app.now().loading);
        close(slow);
    }
#endif
    fs::remove_all(home);
    std::printf(failures ? "%d failed\n" : "all good\n", failures);
    return failures != 0;
}
