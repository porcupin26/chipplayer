// The game a tune comes from, in the place of the voices and the notes. Built with CHIPPLAYER_GAMES only.
#include "core/files.h"
#include "ui/app.h"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>

namespace ui {

void App::setGames(const std::filesystem::path& games, const std::vector<std::filesystem::path>& cores, const std::filesystem::path& firmware) {
    gameSystem = firmware;
    gameFolder = games;
    gameCores = cores;
    stopLooking();
    lookingOver = false;
    looking = std::async(std::launch::async, [this, games, cores] { game::Shelf s; s.open(games, cores, &lookingOver); return s; }); // a big folder takes a while
}

bool App::keepGame(const std::string& given, const std::vector<uint8_t>& file) {
    std::string name = given;
    std::vector<uint8_t> inside;
    const auto dot = name.rfind('.');
    const bool zip = dot != std::string::npos && core::lower(name.substr(dot)) == ".zip";
    if (zip && !game::Shelf::unzip(file, name, inside)) return false;
    if (zip && game::Shelf::isGame(name)) name = given.substr(0, dot) + name.substr(name.rfind('.')); // the ZIP file often has the better name
    const bool emulator = game::Shelf::isEmulator(name);
    if ((!emulator && !game::Shelf::isGame(name)) || gameCores.empty()) return false;
    const auto& data = zip ? inside : file;
    const auto to = (emulator ? gameCores.front() : gameFolder) / core::pathFromUtf8(core::safeFileName(name));
    std::error_code e;
    std::filesystem::create_directories(to.parent_path(), e);
    std::filesystem::remove(to, e);              // one that is loaded must not change under it
    if (!core::writeFile(to, data.data(), data.size())) { say("The file could not be copied"); return true; }
    if (emulator) std::filesystem::permissions(to, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec, e); // Android wants it so
    say(emulator ? "Emulator added" : "Game added: " + name);
    setGames(gameFolder, gameCores, gameSystem);
    return true;
}

void App::stopLooking() {
    if (!looking.valid()) return;
    lookingOver = true;
    looking.get();
}

void App::gamesFound() {
    if (machine.running()) typeOn();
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
    // Several disks go in as a list. An Amiga gets each in a drive of its own, so that most games need not ask.
    const bool amiga = match.system == game::System::Amiga, several = match.disks.size() > 1;
    auto file = match.file;
    if (several) {
        std::string list;
        for (const auto& d : match.disks) list += core::toUtf8(std::filesystem::absolute(d)) + "\n";
        const auto to = gameSystem / "disks.m3u";
        if (core::writeFile(to, list.data(), list.size())) file = to;
    }
    manyDrives = amiga && several && match.disks.size() <= 4 && !oneDrive.count(match.name);
    std::map<std::string, std::string> wishes;
    if (amiga) wishes["puae_floppy_multidrive"] = manyDrives ? "enabled" : "disabled";
    if (match.system == game::System::C64) wishes["vice_floppy_multidrive"] = "disabled"; // no game looks there
    wishes["vice_crop"] = wishes["puae_crop"] = "auto"; // most games leave the border empty
    if (!machine.load(match.core, file, gameSystem, 48000, wishes)) {
        say(machine.error());
        if (resumeTune) toggle();
        return;
    }
    playing = match;
    offer("");
    gamePicture = {};
    controls.swapped = settingUp = wentAway = typeDown = false;
    toType.clear();
    letGo();
    machine.start();
    page = Page::Player;
    setFocus(Field::None);
    touchUp();
}

void App::closeGame(bool resume) {
    if (!machine.running()) return;
    typeInGame(false);
    settingUp = false;
    letGo();
    machine.stop();
    gameLarge = false;
    if (resume && resumeTune && !player.playing()) toggle();
    resumeTune = false;
    if (match) offer("PLAY GAME", [this] { startGame(); });
    touchUp();
}

// --- what is pressed ------------------------------------------------------------------------------------

bool App::computerGame() const { return game::Shelf::computer(playing.system); }

bool App::gameKey(unsigned code, bool down, uint32_t character) {
    if (!machine.running()) return false;
    const bool computer = computerGame();
    const auto what = game::Controls::key(code);
    if (settingUp) {
        if (!down || !code) return true;
        if (asked >= 0 && askedKey && (code != 27 || computer)) { controls.choose(computer, asked, what); asked = -1; save(); }
        else if (code == 27) { if (asked >= 0) asked = -1; else setUp(false); }
        touchUp();
        return true;
    }
    if (typingGame && code >= 32 && code < 127) return true; // it comes as text, too
    const bool chosen = controls.find(computer, what) >= 0;
    if (code == 27 && !chosen) { if (down) closeGame(true); return true; }
    if (chosen || !down) controls.hold(machine, computer, what, down);
    if (computer && code && !chosen) machine.key(code, down, character);
    return true;
}

void App::gameStick(const std::string& what, bool down) {
    if (!machine.running()) return;
    if (!settingUp) { controls.hold(machine, computerGame(), what, down); return; }
    if (!down || asked < 0 || askedKey) return;
    controls.choose(computerGame(), asked, what);
    asked = -1;
    save();
    touchUp();
}

void App::gameText(const std::string& text) { for (const char c : text) if (c >= 32 && c < 127) toType += c; }

// A machine looks at its keyboard 50 times a second, so letters that come at once are pressed one after another.
void App::typeOn() {
    if (toType.empty() || time < typeNext) return;
    const auto c = static_cast<unsigned char>(toType[0]);
    typeDown = !typeDown;
    machine.key(unsigned(std::tolower(c)), typeDown, c);
    if (!typeDown) toType.erase(0, 1);
    typeNext = time + .06;
}

void App::typeInGame(bool on) {
    if (on == typingGame) return;
    typingGame = on;
    const Rect a = gameArea();
    platform.typing(on, {a.x * unit, a.y * unit, a.w * unit, a.h * unit}, Platform::Text::Exact);
    touchUp();
}

void App::letGo() {
    fingers.clear();
    controls.release(machine);
}

void App::setUp(bool on) {
    if (on == settingUp) return;
    settingUp = on;
    asked = -1;
    letGo();
    typeInGame(false);
    if (on) { setupPage = 0; pausedBefore = machine.isPaused(); }
    machine.pause(on || pausedBefore);
    touchUp();
}

void App::otherDrives() {
    if (manyDrives) oneDrive.insert(playing.name); else oneDrive.erase(playing.name);
    save();
    const bool resume = resumeTune;
    match = playing;
    closeGame(false);                           // a drive cannot be connected while it runs
    startGame();
    resumeTune = resume;
    if (machine.running()) say(manyDrives ? "Started again, with a drive for each disk" : "Started again, with one drive");
}

void App::gameAway(bool away) {
    if (!machine.running() || away == wentAway) return;
    wentAway = away;
    if (away) { letGo(); awayPaused = machine.isPaused(); }
    machine.pause(away || awayPaused);
}

App::TouchPads App::touchPads() const {
    using namespace game;
    TouchPads t;
    const Rect a = gameArea();
    const bool computer = computerGame(), upright = shape == Shape::Tall;
    const double top = a.y + 44, bottom = a.bottom() - 6;
    const auto key = [](int code) { return Controls::Key + code; };
    std::vector<std::pair<int, const char*>> strip;
    if (computer) {
        strip = {{key(27), playing.system == System::C64 ? "STOP" : "ESC"}, {key(32), "SPACE"}, {key(13), "RETURN"}, {key('1'), "1"}, {key('2'), "2"},
                 {TouchPads::keyboard, "ABC"}, {key(282), "F1"}, {key(284), "F3"}, {key(286), "F5"}, {key(288), "F7"}, {key('y'), "Y"}, {key('n'), "N"}};
        if (playing.system == System::Amiga) { strip[10] = {TouchPads::leftButton, "L MOUSE"}; strip[11] = {TouchPads::rightButton, "R MOUSE"}; }
    } else strip = {{Select, "SELECT"}, {Start, "START"}};
    const bool more = playing.system == System::Snes || playing.system == System::MegaDrive;
    const double pad = upright ? 146 : 132;
    constexpr double edge = 20, side = 142;      // of the screen, where a phone takes a finger for its own; and what the buttons get
    t.sides = touchScreen && shape == Shape::Short && a.w - 2 * side >= a.h * 1.1;
    if (t.sides) {
        t.picture = {a.x + side, a.y, a.w - 2 * side, a.h};
        const double d = 122;
        t.stick = {a.x + edge - 4, a.bottom() - 10 - d, d, d};
        const double right = a.right() - edge, y = t.stick.y + d / 2;
        const auto round = [&](int what, const char* label, double cx, double cy, double d) { t.pads.push_back({{cx - d / 2, cy - d / 2, d, d}, what, label, true}); };
        if (computer) round(B, "FIRE", right - 52, y + 8, 100);
        else if (more) {
            round(B, "B", right - 60, y + 42, 46); round(A, "A", right - 20, y + 4, 46); round(Y, "Y", right - 98, y + 4, 46); round(X, "X", right - 60, y - 34, 46);
            if (playing.system == System::Snes) { round(L, "L", right - 100, y - 48, 34); round(R, "R", right - 18, y - 48, 34); }
        } else { round(B, "B", right - 90, y + 22, 58); round(A, "A", right - 26, y - 14, 58); }
        // The keys two and two, below the two rows of the menu; the first half on the left
        const double w = (side - edge - 6) / 2, h = 30, top = a.y + 8 + 2 * (h + 5) + 8;
        const size_t half = (strip.size() + 1) / 2;
        for (size_t i = 0; i < strip.size(); ++i) {
            const size_t n = i % half;
            const double x = i < half ? a.x + edge - 4 : a.right() - side + 10;
            t.pads.push_back({{x + double(n % 2) * (w + 5), top + double(n / 2) * (h + 5), w, h}, strip[i].first, strip[i].second, false});
        }
        return t;
    }
    t.stick = {a.x + 10, bottom - pad, pad, pad};
    // The buttons, on the right
    const double x = a.right() - 12, y = bottom - pad / 2, size = 58;
    const auto round = [&](int what, const char* label, double cx, double cy, double d) { t.pads.push_back({{cx - d / 2, cy - d / 2, d, d}, what, label, true}); };
    if (computer) round(B, "FIRE", x - 46, y, 88);
    else if (more) {
        round(B, "B", x - 68, y + 36, 50); round(A, "A", x - 26, y, 50); round(Y, "Y", x - 110, y, 50); round(X, "X", x - 68, y - 36, 50);
        if (playing.system == System::Snes) { round(L, "L", x - 118, y - 60, 34); round(R, "R", x - 18, y - 60, 34); }
    } else { round(B, "B", x - size * 1.6, y + 18, size); round(A, "A", x - size / 2, y - 18, size); }
    // The small ones, in one row between the two, or in rows above them
    const double left = upright ? a.x + 8 : t.stick.right() + 10, right = upright ? a.right() - 8 : x - (more ? 142 : computer ? 96 : 130);
    const size_t rows = upright && strip.size() > 6 ? 2 : 1, each = (strip.size() + rows - 1) / rows;
    const double gap = 5, h = 32, w = std::min(96., (right - left - gap * double(each - 1)) / double(each));
    const double first = upright ? t.stick.y - 12 - double(rows) * (h + gap) : bottom - h, from = left + (right - left - double(each) * w - gap * double(each - 1)) / 2;
    for (size_t i = 0; i < strip.size(); ++i)
        t.pads.push_back({{from + double(i % each) * (w + gap), first + double(i / each) * (h + gap), w, h}, strip[i].first, strip[i].second, false});
    t.picture = upright ? Rect{a.x + 6, top, a.w - 12, first - 8 - top} : Rect{left, top, right - left, first - 6 - top};
    return t;
}

bool App::gameTouch(int64_t finger, double px, double py, Finger what) {
    if (!machine.running() || settingUp || !touchScreen) return false;
    const Point p{px / unit, py / unit};
    const auto by = "f" + std::to_string(finger);
    const auto now = fingers.find(finger);
    if (what == Finger::Up) {
        if (now == fingers.end()) return false;
        for (const int pad : now->second.pads) if (pad < -2) machine.click(pad == TouchPads::rightButton, false); else controls.hold(machine, pad, by, false);
        if (const auto& f = now->second; f.mouse && time - f.since < .35 && std::hypot(p.x - f.from.x, p.y - f.from.y) < 10) machine.tap();
        fingers.erase(now);
        return true;
    }
    const auto t = touchPads();
    if (what == Finger::Down) {
        Touch f;
        f.stick = t.stick.inset(-8).contains(p.x, p.y) || (t.sides && p.x < t.stick.right() && p.y > t.stick.y); // up to the corner, as thumbs wander
        if (!f.stick) {
            for (const auto& z : t.pads) if (z.area.inset(z.round ? -6 : -2).contains(p.x, p.y)) {
                if (z.pad == TouchPads::keyboard) { typeInGame(!typingGame); return true; }
                f.pads = {z.pad};
                break;
            }
            if (f.pads.empty()) {
                if (!gameMouse() || !t.picture.contains(p.x, p.y)) return false;
                f.mouse = true;
                f.from = f.last = p;
                f.since = time;
            } else if (f.pads[0] < -2) machine.click(f.pads[0] == TouchPads::rightButton, true);
            else controls.hold(machine, f.pads[0], by, true);
        }
        fingers[finger] = f;
        if (!f.stick) return true;
    }
    const auto it = fingers.find(finger);
    if (it == fingers.end()) return false;
    if (auto& f = it->second; f.mouse) { gameMouseMoved((p.x - f.last.x) * unit, (p.y - f.last.y) * unit); f.last = p; return true; }
    if (!it->second.stick) return true;
    // Eight ways, from the middle of the stick
    const double dx = p.x - t.stick.x - t.stick.w / 2, dy = p.y - t.stick.y - t.stick.h / 2, far = std::hypot(dx, dy);
    std::vector<int> pads;
    if (far > t.stick.w * .11) {
        const double way = .38 * far;            // sin 22.5 degrees
        if (dy < -way) pads.push_back(game::Up);
        if (dy > way) pads.push_back(game::Down);
        if (dx < -way) pads.push_back(game::Left);
        if (dx > way) pads.push_back(game::Right);
    }
    for (const int pad : it->second.pads) if (std::find(pads.begin(), pads.end(), pad) == pads.end()) controls.hold(machine, pad, by, false);
    for (const int pad : pads) controls.hold(machine, pad, by, true);
    it->second.pads = pads;
    return true;
}

void App::gameMouseMoved(double dx, double dy) {
    const Rect r = touchScreen ? touchPads().picture : gameArea();
    const double one = std::max(.1, std::min(r.w, r.h * 4 / 3) * unit / 320); // pixels of ours to one of the Amiga's
    machine.mouse(dx / one * 1.2, dy / one * 1.2);
}

// --- what is seen ---------------------------------------------------------------------------------------

void App::drawGameFrame(Canvas& c) {
    const Rect a = gameArea();
    const auto under = [&](Rect r) { return gameFills() || a.contains(r.x + r.w / 2, r.y + r.h / 2); };
    buttons.erase(std::remove_if(buttons.begin(), buttons.end(), [&](const Button& b) { return under(b.area); }), buttons.end());
    sliders.erase(std::remove_if(sliders.begin(), sliders.end(), [&](const Slider& s) { return under(s.area); }), sliders.end());
    listArea = {};
    c.fill(a, 0x000000);
    if (!gameFills()) c.frame(a, 3, theme().edge);
    if (settingUp) { drawSetup(c); return; }
    const bool computer = computerGame(), upright = shape == Shape::Tall;
    struct Entry { std::string label; std::function<void()> action; bool on; };
    std::vector<Entry> all = {{"FAST", [this] { machine.hurry(!machine.hurries()); }, machine.hurries()},
                              {"PAUSE", [this] { machine.pause(!machine.isPaused()); }, machine.isPaused()}};
    if (computer) all.push_back({upright ? "SWAP" : "SWAP JOY", [this] { letGo(); controls.swapped = !controls.swapped; }, controls.swapped});
    if (const int n = machine.disks(); n > 1) all.push_back({"DISK " + std::to_string(machine.disk() + 1) + "/" + std::to_string(n), [this, n] { machine.insert((machine.disk() + 1) % n); }, false});
    all.push_back({"KEYS", [this] { setUp(true); }, false});
    if (gameLarge || (!gameFills() && !(upright && machine.disks() > 1))) all.push_back( // a phone has no room for all of them
        {gameLarge ? "SMALL" : "LARGE", [this] { letGo(); gameLarge = !gameLarge; }, false});
    all.push_back({"CLOSE", [this] { closeGame(true); }, false});
    if (touchPads().sides && touchScreen) {      // four on the left and the rest on the right, beside the picture
        const double w = 58, h = 30, left = a.x + 16, right = a.right() - 142 + 10;
        size_t onLeft = 0, onRight = 0;
        for (auto& e : all) {
            const bool there = e.label == "KEYS" || e.label == "CLOSE" || e.label[0] == '2';
            size_t& n = there ? onRight : onLeft;
            const Rect r{(there ? right : left) + double(n % 2) * (w + 5), a.y + 8 + double(n / 2) * (h + 5), w, h};
            ++n;
            button(c, r, "", std::move(e.action), e.on);
            c.text({r.x - 4, r.y, r.w + 8, r.h}, e.label, std::clamp(11. * (w - 6) / std::max(1., Canvas::textWidth(e.label, 11, Font::Bold)), 7.5, 11.), e.on ? 0x1a1714 : 0xeee4cc, Font::Bold, Align::Center);
        }
        return;
    }
    const double gap = 5, h = big ? 32 : 24, n = double(all.size()), w = upright ? (a.w - 12 - gap * (n - 1)) / n : 74;
    double x = a.right() - 6 - n * w - (n - 1) * gap;
    if (!upright) c.text({a.x + 10, a.y + 6, x - a.x - 16, h}, playing.name, 14, 0xeee4cc, Font::Bold);
    for (auto& e : all) { button(c, {x, a.y + 6, w, h}, e.label, std::move(e.action), e.on); x += w + gap; }
    if (!touchScreen) c.text({a.x + 10, a.bottom() - 22, a.w - 20, 18}, gameMouse() ? "The mouse is the Amiga's, over the picture  \xc2\xb7  Arrows and Ctrl: joystick  \xc2\xb7  KEYS shows and changes them all" : computer ? "Arrows and Ctrl: joystick 2  \xc2\xb7  Esc: RUN/STOP  \xc2\xb7  KEYS shows and changes them all" : "Arrows, Z and X  \xc2\xb7  Enter: start  \xc2\xb7  Shift: select  \xc2\xb7  Esc: back to the tune  \xc2\xb7  KEYS shows and changes them all", 11, 0x9a917f, Font::Regular, Align::Center);
}

void App::drawSetup(Canvas& c) {
    const Rect a = gameArea().inset(8);
    const bool computer = computerGame(), upright = shape == Shape::Tall;
    const auto& groups = game::Controls::groups(computer);
    const size_t count = playing.system == game::System::GameBoy ? 1 : groups.size(); // it is for one
    const bool drives = playing.system == game::System::Amiga && playing.disks.size() > 1 && playing.disks.size() <= 4;
    setupPage = std::min(setupPage, int(count) - 1);
    const double h = big ? 32 : 26, gap = 6;
    const double tabW = upright ? (a.w - gap * double(count - 1)) / double(count) : 92;
    for (size_t i = 0; i < count; ++i) button(c, {a.x + double(i) * (tabW + gap), a.y, tabW, h}, groups[i].title, [this, i] { setupPage = int(i); asked = -1; }, setupPage == int(i));
    const double foot = upright ? a.bottom() - h : a.y;
    if (drives) {                               // some games do not start with more than one drive
        const Rect r{upright ? a.x : a.right() - 3 * 74 - 2 * gap - 30, foot - (upright ? h + gap : 0), upright ? a.w : 104, h};
        button(c, r, upright ? manyDrives ? "Each disk in its own drive: tap for one drive" : "One drive: tap for a drive for each disk" : manyDrives ? "ONE DRIVE" : "MORE DRIVES", [this] { otherDrives(); });
    }
    button(c, {a.right() - 2 * 74 - gap, foot, 74, h}, "RESET", [this, computer] { controls.usual(computer); asked = -1; save(); });
    button(c, {a.right() - 74, foot, 74, h}, "DONE", [this] { setUp(false); });
    if (upright) c.text({a.x, foot, a.w - 160, h}, asked < 0 ? "Tap a field to change it" : askedKey ? "Now press a key" : "Now press a button", 11.5, 0xb5aa94);
    const auto& rows = groups[size_t(setupPage)].rows;
    const size_t columns = upright || rows.size() < 6 ? 1 : 2, each = (rows.size() + columns - 1) / columns;
    const double top = a.y + h + 8, room = (upright ? foot - 8 - (drives ? h + gap : 0) : a.bottom()) - top - 20, step = std::min(big ? 40. : 32., room / double(each));
    const double colW = std::min(460., (a.w - 20 * double(columns - 1)) / double(columns)), label = 84, field = (colW - label - gap) / 2;
    for (size_t k = 0; k < columns; ++k) {
        const double x = a.x + double(k) * (colW + 20);
        c.text({x + label, top, field, 18}, "Keyboard", 11, 0x9a917f);
        c.text({x + label + field + gap, top, field, 18}, "Gamepad", 11, 0x9a917f);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const double x = a.x + double(i / each) * (colW + 20), y = top + 20 + double(i % each) * step;
        const int pad = rows[i].first;
        c.text({x, y, label - 4, step - 4}, rows[i].second, 12, 0xeee4cc, Font::Bold);
        for (const bool keyboard : {true, false}) {
            const bool mine = asked == pad && askedKey == keyboard;
            const Rect r{x + label + (keyboard ? 0 : field + gap), y, field, step - 4};
            button(c, r, "", [this, pad, keyboard] { asked = pad; askedKey = keyboard; }, mine);
            auto text = mine ? std::string(keyboard ? "Press a key" : "Press a button") : controls.names(computer, pad, keyboard);
            const double size = Canvas::textWidth(text, 11, Font::Bold) > field - 8 ? 9 : 11;
            c.setClip(r.inset(3));
            c.text(r, text.empty() ? "\xe2\x80\x93" : text, size, mine ? 0x1a1714 : 0xeee4cc, Font::Bold, Align::Center);
            c.clearClip();
        }
    }
}

void App::drawPads(Canvas& c) {
    const auto t = touchPads();
    const auto held = [&](int pad) { return controls.held(pad); };
    const double x = t.stick.x + t.stick.w / 2, y = t.stick.y + t.stick.h / 2, r = t.stick.w / 2;
    c.circle(x, y, r, 0x26221d);
    c.circle(x, y, r - 2, 0x35302a);
    const struct { int pad; double dx, dy; } ways[] = {{game::Up, 0, -1}, {game::Down, 0, 1}, {game::Left, -1, 0}, {game::Right, 1, 0}};
    for (const auto& w : ways) {
        const double tx = x + w.dx * r * .82, ty = y + w.dy * r * .82, bx = x + w.dx * r * .6, by = y + w.dy * r * .6, s = r * .16;
        c.polygon({{tx, ty}, {bx - w.dy * s, by + w.dx * s}, {bx + w.dy * s, by - w.dx * s}}, held(w.pad) ? 0xf0a04b : 0xb5aa94);
    }
    c.ball(x + (int(held(game::Right)) - int(held(game::Left))) * r * .24, y + (int(held(game::Down)) - int(held(game::Up))) * r * .24, r * .36, 0x6b6356, 0x3a352e);
    for (const auto& z : t.pads) {
        const bool on = z.pad == TouchPads::keyboard ? typingGame : z.pad < -2 ? std::any_of(fingers.begin(), fingers.end(), [&](const auto& f) { return !f.second.pads.empty() && f.second.pads[0] == z.pad; }) : held(z.pad);
        const Rect a = z.area;
        if (z.round) c.ball(a.x + a.w / 2, a.y + a.h / 2, a.w / 2, on ? 0xf0a04b : 0x8a3a30, on ? 0xb47838 : 0x5a231c);
        else { c.gradient(a, on ? 0xf0a04b : 0x4a443c, on ? 0xb47838 : 0x38332c, 4); c.frame(a, 4, 0x5a5348); }
        const double size = z.round ? 13 : std::clamp(11 * (a.w - 6) / std::max(1., Canvas::textWidth(z.label, 11, Font::Bold)), 7.5, 11.);
        c.text({a.x - 4, a.y, a.w + 8, a.h}, z.label, size, on ? 0x1a1714 : 0xeee4cc, Font::Bold, Align::Center);
    }
}

void App::drawGame(Canvas& c) {
    if (settingUp) return;
    if (touchScreen) drawPads(c);
    machine.picture(gamePicture);
    const auto& p = gamePicture;
    if (p.w < 1 || p.h < 1) return;
    const Rect a = gameArea(), r = touchScreen ? touchPads().picture : Rect{a.x + 6, a.y + 36, a.w - 12, a.h - 62};
    const double u = c.scale(), roomW = r.w * u, roomH = r.h * u;
    double h = roomH, w = h * p.aspect;
    if (w > roomW) { w = roomW; h = w / p.aspect; }
    if (const double whole = std::floor(h / p.h) * p.h; whole > h * .8 && !(touchScreen && h / p.h > 3)) { w *= whole / h; h = whole; } // lines of the same height
    const int pw = std::max(1, int(w)), ph = std::max(1, int(h));
    const int x0 = int(r.x * u + (roomW - pw) / 2), y0 = int(r.y * u + (roomH - ph) / 2);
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
