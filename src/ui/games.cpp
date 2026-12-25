// The game a tune comes from, in the place of the voices and the notes. Built with CHIPPLAYER_GAMES only.
#include "ui/app.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace ui {

void App::setGames(const std::filesystem::path& games, const std::vector<std::filesystem::path>& cores, const std::filesystem::path& firmware) {
    gameSystem = firmware;
    stopLooking();
    lookingOver = false;
    looking = std::async(std::launch::async, [this, games, cores] { game::Shelf s; s.open(games, cores, &lookingOver); return s; }); // a big folder takes a while
}

void App::stopLooking() {
    if (!looking.valid()) return;
    lookingOver = true;
    looking.get();
}

void App::gamesFound() {
    if (!looking.valid() || looking.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    shelf = looking.get();
    if (!gaming()) matchGame();
    touchUp();
}

void App::matchGame() {
    match = {};
    offer("");
    if (!shown || !shelf.size()) return;
    const std::string file = player.source() ? player.source()->name : "";
    const auto dot = file.rfind('.');
    match = shelf.find(shown->title, file, shown->machine == player::Machine::Amiga ? "mod" : dot == std::string::npos ? "" : file.substr(dot + 1));
    if (match) offer("PLAY GAME", [this] { startGame(); });
}

void App::startGame() {
    if (!match || machine.running()) return;
    resumeTune = player.playing();
    if (resumeTune) toggle();
    if (!machine.load(match.core, match.file, gameSystem, 48000)) {
        say(machine.error());
        if (resumeTune) toggle();
        return;
    }
    playing = match;
    offer("");
    gamePicture = {};
    machine.start();
    page = Page::Player;
    setFocus(Field::None);
    touchUp();
}

void App::closeGame(bool resume) {
    if (!machine.running()) return;
    machine.stop();
    gameLarge = false;
    if (resume && resumeTune && !player.playing()) toggle();
    resumeTune = false;
    if (match) offer("PLAY GAME", [this] { startGame(); });
    touchUp();
}

bool App::gameKey(unsigned code, bool down, uint32_t character) {
    if (!machine.running()) return false;
    if (code == 27) { if (down) closeGame(true); return true; }
    const bool computer = game::Shelf::computer(playing.system);
    int pad = -1;
    switch (code) {
    case 273: pad = game::Up; break;            // libretro's numbers for the arrows
    case 274: pad = game::Down; break;
    case 275: pad = game::Right; break;
    case 276: pad = game::Left; break;
    case 306: case 305: pad = game::B; break;   // Ctrl: fire, everywhere
    case 13: pad = computer ? -1 : int(game::Start); break;
    case 303: case 304: pad = computer ? -1 : int(game::Select); break;
    case 'z': pad = computer ? -1 : int(game::B); break;
    case 'x': pad = computer ? -1 : int(game::A); break;
    case 'a': pad = computer ? -1 : int(game::Y); break;
    case 's': pad = computer ? -1 : int(game::X); break;
    default: break;
    }
    if (pad >= 0) machine.hold(game::Pad(pad), down);
    else if (computer) machine.key(code, down, character);
    return true;
}

void App::drawGameFrame(Canvas& c) {
    const Rect a = gameArea();
    if (gameLarge) { buttons.clear(); sliders.clear(); }
    c.fill(a, 0x000000);
    if (!gameLarge) c.frame(a, 3, theme().edge);
    const double y = a.y + 6, h = big ? 32 : 24, w = 76;
    button(c, {a.right() - 6 - w, y, w, h}, "CLOSE", [this] { closeGame(true); });
    button(c, {a.right() - 12 - 2 * w, y, w, h}, gameLarge ? "SMALL" : "LARGE", [this] { gameLarge = !gameLarge; });
    button(c, {a.right() - 18 - 3 * w, y, w, h}, "PAUSE", [this] { machine.pause(!machine.isPaused()); }, machine.isPaused());
    c.text({a.x + 10, y, a.w - 3 * w - 40, h}, playing.name, 14, 0xeee4cc, Font::Bold);
    const bool computer = game::Shelf::computer(playing.system);
    if (!touchScreen) c.text({a.x + 10, a.bottom() - 22, a.w - 20, 18}, computer ? "Arrows and Ctrl: joystick  \xc2\xb7  other keys: the computer's keyboard  \xc2\xb7  Esc: back to the tune" : "Arrows  \xc2\xb7  Z, X, A, S: buttons  \xc2\xb7  Enter: start  \xc2\xb7  Shift: select  \xc2\xb7  Esc: back to the tune", 11, 0x9a917f, Font::Regular, Align::Center);
}

void App::drawGame(Canvas& c) {
    machine.picture(gamePicture);
    const auto& p = gamePicture;
    if (p.w < 1 || p.h < 1) return;
    const Rect a = gameArea();
    const double top = big ? 44 : 36, bottom = touchScreen ? 6 : 26, u = c.scale();
    const double roomW = (a.w - 12) * u, roomH = (a.h - top - bottom) * u;
    double h = roomH, w = h * p.aspect;
    if (w > roomW) { w = roomW; h = w / p.aspect; }
    if (const double whole = std::floor(h / p.h) * p.h; whole > h * .8) { w *= whole / h; h = whole; } // lines of the same height
    const int pw = std::max(1, int(w)), ph = std::max(1, int(h));
    const int x0 = int((a.x + 6) * u + (roomW - pw) / 2), y0 = int((a.y + top) * u + (roomH - ph) / 2);
    std::vector<int> from(size_t(pw), 0);
    for (int x = 0; x < pw; ++x) from[size_t(x)] = int(int64_t(x) * p.w / pw);
    for (int y = 0; y < ph; ++y) {
        if (y0 + y < 0 || y0 + y >= c.height()) continue;
        const uint32_t* in = p.pixels.data() + size_t(int64_t(y) * p.h / ph) * size_t(p.w);
        uint32_t* to = c.pixels() + size_t(y0 + y) * size_t(c.width());
        for (int x = 0; x < pw; ++x) if (x0 + x >= 0 && x0 + x < c.width()) to[x0 + x] = in[from[size_t(x)]];
    }
}
}
