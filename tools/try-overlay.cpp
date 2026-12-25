// Experimental: try-overlay <games> <cores> <system folder> <title of a SID tune> <seconds> <width> <height> <scale> <touch> <folder for pictures>
// Plays a small tune of that title, starts the game it finds, and draws the player before, meanwhile and afterwards.
#include "check.h"
#include "tunes.h"
#include "ui/app.h"
#include <chrono>
#include <cstring>
#include <fstream>
#include <thread>
namespace {
struct Desk final : ui::Platform {
    void openFiles() override {}
    void typing(bool, ui::Rect, Text) override {}
    std::string clipboard() override { return ""; }
    void playing(bool, const std::string&) override {}
};
void write(const ui::Canvas& c, const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << c.width() << " " << c.height() << "\n255\n";
    for (int i = 0; i < c.width() * c.height(); ++i) { const uint32_t p = c.pixels()[i]; const char rgb[]{char(p >> 16), char(p >> 8), char(p)}; f.write(rgb, 3); }
}
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}
int main(int argc, char** argv) {
    if (argc != 11) return 2;
    const std::filesystem::path out = argv[10];
    ui::App::usualServer = "http://127.0.0.1:9";
    auto sid = tunes::sid();
    std::memset(sid.data() + 0x16, 0, 32);
    std::memcpy(sid.data() + 0x16, argv[4], std::min<size_t>(31, std::strlen(argv[4])));
    core::writeFile(out / "tune.sid", sid.data(), sid.size());
    Desk desk;
    player::Player player;
    player.prepare(48000);
    std::vector<float> s(960);
    {
        ui::App app(desk, player, out / "settings.json", {}, std::atoi(argv[9]));
        const double t = now();
        app.setGames(argv[1], argv[2], argv[3]);
        std::printf("looking through the games: %.2f s\n", now() - t);
        app.resize(std::atoi(argv[6]), std::atoi(argv[7]), std::atof(argv[8]));
        app.open({out / "tune.sid"});
        for (const double end = now() + 20; now() < end && !(player.current() && player.current()->complete); std::this_thread::sleep_for(std::chrono::milliseconds(2))) app.tick(now());
        app.tick(now());
        app.showPlayer();
        const auto run = [&](double seconds) { // like the window: sound 100 times a second, pictures 60 times
            int pictures = 0; double drawing = 0;
            const double start = now();
            for (int i = 0; now() < start + seconds; ++i) {
                if (app.gaming()) app.machine.render(s.data(), 480); else player.render(s.data(), 480);
                if (i % 5 < 3 && app.tick(now())) { const double a = now(); app.paint(); drawing += now() - a; ++pictures; }
                std::this_thread::sleep_until(std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(start + (i + 1) * .01))));
            }
            return drawing / std::max(1, pictures) * 1000;
        };
        run(1);
        write(app.paint(), (out / "1-tune.ppm").string());
        CHECK(app.gameFound());
        CHECK(player.playing());
        app.startGame();
        CHECK(app.gaming());
        CHECK(!player.playing());
        const double ms = run(std::atof(argv[5]));
        write(app.paint(), (out / "2-game.ppm").string());
        std::printf("%s: %.1f ms per picture of the whole player, %u gaps in the sound\n", app.machine.core().c_str(), ms, app.machine.gaps());
        app.gameKey('p', true, 'p'); run(.2); app.gameKey('p', false, 'p'); run(3);
        write(app.paint(), (out / "3-key.ppm").string());
        app.gameKey(27, true, 0);
        CHECK(!app.gaming());
        CHECK(player.playing());                // the tune goes on
        run(.5);
        app.startGame();                        // and once more
        CHECK(app.gaming());
        run(1);
        app.closeGame(true);
        write(app.paint(), (out / "4-after.ppm").string());
    }
    std::printf("%d wrong\n", failures);
    return failures != 0;
}
