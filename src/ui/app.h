// The whole interface: layout, drawing and input, with nothing specific to a window system. It takes the look of the
// machine whose tune is playing: SidReaper's panel for the C64, PaulaReaper's for the Amiga.
#pragma once
#include "core/files.h"
#include "core/json.h"
#include "net/server.h"
#include "player/bundle.h"
#include "player/player.h"
#include "ui/canvas.h"
#ifdef CHIPPLAYER_GAMES
#include "game/controls.h"
#include "game/machine.h"
#include "game/shelf.h"
#include <atomic>
#include <future>
#include <set>
#endif
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace ui {

struct Theme {
    uint32_t back, panelTop, panelBottom, groove, edge, pit;        // the case
    uint32_t cream, muted, dim;                                     // printing on it
    uint32_t screen, border, text, bright, dark;                    // the computer's own screen
    uint32_t voice[4];
    int voices;
    uint32_t left, right, accent;                                   // the scope's two traces, and other things
};

// What the interface needs from the system around it.
class Platform {
public:
    virtual ~Platform() = default;
    virtual bool television() const { return false; }    // seen from the sofa, and worked by a remote control
    virtual bool hasAbout() const { return false; }      // a page that says whose the music is
    virtual void about() {}
    virtual void reportAbuse() {}                       // shown beside the logo where there is an about page
    virtual bool hasDiscussions() const { return false; } // whether discussions() can show the project's board
    virtual void discussions() {}
    virtual void openFiles() = 0;                       // asks for files and gives them to App::open
    enum class Text { Words, Exact, Secret };           // Exact is for addresses, which no keyboard should improve
    virtual void typing(bool on, Rect field, Text) = 0; // shows or hides the keyboard on a screen; pixels
    virtual std::string clipboard() = 0;
    virtual void playing(bool on, const std::string& title) = 0;
};

enum class Key { Enter, Escape, Backspace, Space, Left, Right, Up, Down, PageUp, PageDown, Next, Previous, Paste, SelectAll, Tab, Home, End, Delete };

class App {
public:
    // `library` is a folder of the player's own, for systems whose files are not simply there to be read. Usually empty.
    App(Platform&, player::Player&, const std::filesystem::path& settingsFile, const std::filesystem::path& library = {}, bool touch = false);
    ~App();

    void resize(int pixelWidth, int pixelHeight, double displayScale);
    bool tick(double now);              // seconds; true when paint() has something new
    const Canvas& paint();
    bool animated() const { return moving; }

    // Positions are in pixels.
    void mouseDown(double x, double y);
    void mouseMove(double x, double y);
    void mouseUp();
    void wheel(double x, double y, double notches);
    void key(Key);
    void remote(Key);                   // arrows and OK move a cursor over whatever can be pressed
    void fill(const std::string&);      // the whole text of the field, from a keyboard of the system's own
    std::string text() { const auto* t = fieldText(); return t ? *t : std::string(); }
    void type(const std::string& utf8);
    bool wantsText() const { return focus != Field::None; }
    void open(const std::vector<std::filesystem::path>&);
    bool back();                        // Android's button; false when there is nowhere to go back to
    void pause() { if (player.playing()) toggle(); }
    void save();
    void say(const std::string&);

    enum class Tab { Local, Server, Info, Stats };
    enum class Stats { Top, Rising, Composers, Machines, Mine };
    void showStats(Stats);
    enum class Field { None, Address, Token, Search };
    // For the tests
    static std::string usualServer;     // typed in at first
    void show(Tab t) { leaveFormats(); tab = t; page = Page::Tunes; listScroll = 0; dirty = true; }
    void showStereo() { show(Tab::Info); stereoPage = true; }
    void showPlayer() { page = Page::Player; dirty = true; }
    void connect(const std::string& address, const std::string& token);
    int rows() const { return int(items.size()); }
    void setSearch(const std::string& s) { search = s; setFocus(Field::Search); }
    int playsOf(int row) const { return std::atoi(items[size_t(row)].plays.c_str()); }
    void choose(int row);
    bool idle() const { return !server.listing() && !server.fetching() && !player.loading(); }
    const std::string& serverField() const { return address; }
    const std::string& status() const { return message; }

    // For whoever plays without the screen: see remote.h. A song is a file; there may be several tunes in it.
    enum class Repeat { Off, Tune, Song };
    struct Playable { std::string name, detail, type; std::filesystem::path path; net::Entry entry; int bundled = -1; };
    static std::string keyOf(const Playable&);
    static core::Json written(const Playable&, const std::string& server);
    static bool read(const core::Json&, Playable&, std::string& server); // false when it is gone
    std::filesystem::path mineFile() const; // what was played here, see stats.cpp
    struct Now {
        std::string title, author, released, format, trouble; // trouble: why nothing plays
        double length = 0, position = 0;
        int song = 0, songs = 0;
        bool any = false, playing = false, loading = false, next = false, previous = false;
        Repeat repeat = Repeat::Off;
    };
    Now now() const;
    Playable current() const;           // what the list calls the tune that plays
    void playList(std::vector<Playable>, int first);
    void play(bool on) { if (shown && player.playing() != on) toggle(); }
    void skip(int by) { step(by); }
    void seek(double seconds) { player.seek(seconds); touchUp(); }
    void otherSong(int by) { changeSong(by); }
    void stopTyping() { setFocus(Field::None); }
    void setRepeat(Repeat r) { repeat = r; touchUp(); }
    void setSkipShort(bool on) { skipShort = on; touchUp(); }
    bool skipsShort() const { return skipShort; }
    Canvas cover(int size);             // a picture of the machine that plays
    const std::filesystem::path& ownTunes() const { return library; }
    std::string serverAddress() const { return server.address(); }
    std::string place() const;          // where the server's list is, for somebody who comes back
    void returnTo(const std::string& place); // before the server has answered
    // One more button beside those of the player, for something that goes with the tune. Without a label there is none.
    void offer(std::string label, std::function<void()> action = {}) { if (label != offered || action) { offered = std::move(label); accept = std::move(action); touchUp(); } }
    Rect stage() const;                 // where the voices and the notes are, for whatever is to be shown instead
    double scale() const { return unit; }
#ifdef CHIPPLAYER_GAMES
    // See games.cpp. The folders are the user's own; without them there are no games.
    void setGames(const std::filesystem::path& games, const std::vector<std::filesystem::path>& cores, const std::filesystem::path& firmware);
    bool gameFound() const { return bool(match); }
    void startGame();
    void closeGame(bool resume);
    bool gaming() const { return machine.running(); }
    bool gameKey(unsigned code, bool down, uint32_t character); // libretro's codes; false when no game runs
    void gameStick(const std::string& what, bool down); // a gamepad's part, as Controls names them
    enum class Finger { Down, Up, Moved };
    bool gameTouch(int64_t finger, double x, double y, Finger); // true when it was for the game's controls
    bool gameMouse() const { return gaming() && !settingUp && playing.system == game::System::Amiga; } // many of its games want one
    bool overGame(double x, double y) const { const Rect a = gameArea(); return Rect{a.x, a.y + 36, a.w, a.h - 36}.contains(x / unit, y / unit); }
    void gameMouseMoved(double dx, double dy); // pixels
    void gameText(const std::string&);
    void keyboardGone() { typeInGame(false); }          // the system has put it away
    bool gameWide() const { return gaming() && touchScreen && shape == Shape::Short; } // it wants the whole screen, without the phone's bars
    void gameAway(bool);                // nobody looks, so the game waits
    bool keepGame(const std::string& name, const std::vector<uint8_t>& file); // a game, an emulator, or a ZIP file with one. False: none of these.
    game::Controls controls;
    game::Machine machine;
#endif
    std::string serverToken() const { return server.address().empty() ? "" : secret; }

private:
    enum class Page { Player, Tunes };
    enum class Shape { Wide, Tall, Short };     // a desk, a phone upright, a phone on its side
    struct Item { std::string name, detail, type, plays; bool folder = false; std::filesystem::path path; net::Entry entry; bool more = false; int bundled = -1; };
    struct Button { Rect area; std::function<void()> action; };
    struct Slider { Rect area; std::function<void(double x, double y)> move; bool tune = false; }; // tune: it moves through the tune, sideways

    Platform& platform;
    player::Player& player;
    net::Server server;
    std::filesystem::path settingsFile, library;
    bool touchScreen, tv, big;                  // big: for fingers, or from afar

    Canvas base, screen;
    Shape shape = Shape::Wide;
    double W = 1320, H = 850, unit = 1, time = 0;
    bool dirty = true, moving = false;
    bool nudged = false;                        // only the cursor has moved, so the rest can stay
    Page page = Page::Tunes;
    Rect header, scopeBox, statusBox, browser, tabs, voicesArea, chipArea, stereoStrip, rollArea, transport;

    std::vector<Button> buttons;
    std::vector<Slider> sliders;
    bool dragging = false;
    Slider held;                                // the one being dragged; repainting makes new ones
    bool undecided = false;                     // a finger is on the notes or the line, and may only be passing
    double target = -1;                         // where the tune goes on when the drag ends. Going there all the time would chop up the music.
    bool pressed = false, dragList = false, travelled = false;
    Point down{0, 0}, last{0, 0};
    double lastTime = 0, speed = 0;

    // The tunes
    Tab tab = Tab::Local;
    std::vector<Item> items;                    // of the folder or the answer on show
    std::vector<Item> queue;                    // where the present tune came from
    int at = -1;
    std::filesystem::path folder;
    std::string bundle;                         // the folder of bundled tunes on show, "/" for its top, or empty
    std::string serverPath, serverQuery, serverMore, token, secret;
    std::vector<std::string> serverBack;
    std::string wanted;                         // see returnTo()
    double wantedScroll = -1;                   // while that is on its way
    net::ServerInfo info;

    // STATS
    struct Mine { Playable tune; std::string server; int count = 0; int64_t last = 0; };
    std::vector<Mine> mine;
    Stats stats = Stats::Top;
    std::string period = "all", statsOf;        // the composer or the machine whose tunes are on show, as the server calls it
    bool mineRecent = false, forgetting = false, reporting = true;
    double heard = 0, heardAt = -1, listened = 0; // seconds of the present song
    bool counted = false;
    static std::string typeOf(const std::string& file); // for the column on the right
    void loadMine();
    void saveMine() const;
    void listen(double now);
    bool offers(Stats) const;
    void listStats();
    void takeStats(const net::Listing&);
    void surprise(const net::Listing&);
    bool connected = false, setup = false, removing = false;
    double listScroll = 0;
    Rect listArea;
    int listRow = -1;                           // the remote's cursor: a row of the list, or else a place on the screen
    Point cursor{0, 0};
    Rect cursorArea() const;
    void move(int dx, int dy);
    void showRow();
    double rowHeight = 19, listHeight = 0;
    Field focus = Field::None;
    std::string address, search;
    std::string searchIn, serverIn;             // the filters that are on, with commas, and those of the answer on show; empty for everywhere
    std::vector<std::string> formats;           // the formats ticked; none for all
    std::string serverFormats;                  // those of the answer on show, with commas
    bool serverFound = false;                   // the answer on show is of a search
    bool picking = false;                       // the list of formats is open, in place of the tunes
    std::vector<Item> behind;                   // the tunes meanwhile
    double behindScroll = 0;
    int behindRow = -1;
    std::string pickedBefore;
    bool fresh = false;                         // all of the text is marked: typing replaces it
    size_t caret = 0;                           // the byte in the text before which typing goes in
    std::string message;
    double messageUntil = 0;

    player::Settings settings;
    bool fromPlayer = false;                    // where BACK leads from there
    bool stereoPage = false;                    // in place of the INFO tab
    Repeat repeat = Repeat::Off;
    int skipped = 0;                            // tunes in a row that could not be played
    std::string trouble;                        // with the one that should play
    player::View view;
    std::shared_ptr<const player::Song> shown;
    bool between = false;                       // that one is gone, and the next one on its way
    double comingSince = 0;
    bool wasPlaying = false;
    std::string offered;
    std::function<void()> accept;

#ifdef CHIPPLAYER_GAMES
    game::Shelf shelf;
    game::Found match, playing;                 // for the tune on show, and the one that runs
    game::Machine::Picture gamePicture;
    std::filesystem::path gameSystem;
    bool gameLarge = false, resumeTune = false;
    std::filesystem::path gameFolder;
    std::vector<std::filesystem::path> gameCores;
    bool settingUp = false, askedKey = false, pausedBefore = false, wentAway = false, awayPaused = false, typingGame = false, typeDown = false;
    int setupPage = 0, asked = -1;              // the control that waits for a key or a button
    bool manyDrives = false;                    // the Amiga that runs has one for each disk
    std::set<std::string> oneDrive;             // the games that do not want this
    void otherDrives();
    std::string toType;
    double typeNext = 0;
    struct Touch { std::vector<int> pads; bool stick = false, mouse = false; Point from{0, 0}, last{0, 0}; double since = 0; };
    std::map<int64_t, Touch> fingers;
    struct TouchPads {
        enum { keyboard = -2, leftButton = -3, rightButton = -4 };
        struct Pad { Rect area; int pad; const char* label; bool round; };
        Rect stick, picture;
        bool sides = false;                     // on a phone on its side: the picture from top to bottom, everything else beside it
        std::vector<Pad> pads;
    };
    TouchPads touchPads() const;
    bool computerGame() const;
    void typeOn();
    void typeInGame(bool);
    void letGo();
    void setUp(bool);
    void drawSetup(Canvas&);
    void drawPads(Canvas&);
    std::future<game::Shelf> looking;           // through the folder
    std::atomic<bool> lookingOver{false};
    void stopLooking();
    void gamesFound();
    void matchGame();
    bool gameFills() const { return gameLarge || (touchScreen && shape == Shape::Short); } // a phone on its side has no room to spare
    Rect gameArea() const { return gameFills() ? Rect{0, 0, W, H} : stage(); }
    void drawGameFrame(Canvas&);
    void drawGame(Canvas&);
#endif
    const Theme& theme() const;
    bool c64() const;
    bool arcade() const;
    void layout();
    void touchUp() { dirty = true; }

    // Browsing and playing
    void loadSettings();
    void refresh();
    void listLocal(const std::filesystem::path&);
    void listBundle(const std::string&);
    void goBack();
    void listServer(const std::string& path);
    void doSearch();
    void searchAuthor(const std::string& name); // everything by somebody, from wherever the name was seen
    std::vector<std::string> cameFrom;            // where those were, to go back to: see place(), or "stats"
    bool linksAuthors() const;
    void drawAuthors(Canvas&, Rect, const std::string& names, double size, Color, bool right);
    bool filtered(const std::string& filter) const { return ("," + searchIn + ",").find("," + filter + ",") != std::string::npos; }
    void toggleFilter(const std::string& filter);
    std::string formatList() const;             // the ticked ones with commas
    void openFormats();
    void leaveFormats();                        // back to the tunes
    void closeFormats();                        // the same, and searches if something else is ticked now
    void listFormats();
    void clearSearch() { search.clear(); formats.clear(); }
    void takeListing(const net::Listing&);
    void playItem(int index);
    void step(int by);
    void changeSong(int by);
    static constexpr double effect = 10;        // seconds: what is shorter is hardly music, and nobody wants to hear them all
    bool skipShort = true;                      // leave those out when tunes follow one another
    int passed = 0;                             // tunes of this song that began by themselves
    int tuneAfter() const;                      // the one to go on with, or 0
    void goOn();                                // to whatever comes after this tune
    void toggle();
    void changed();                             // of the settings
    void setFocus(Field);
    std::string* fieldText();

    // Drawing: what stays goes to `base`, what moves is painted over it each time.
    void drawBase(Canvas&);
    void drawLive(Canvas&);
    void drawHeader(Canvas&);
    void drawScope(Canvas&);
    void drawStatus(Canvas&);
    void drawBrowser(Canvas&);
    void drawStats(Canvas&, Rect);
    void drawItems(Canvas&, Rect, double y);
    void drawList(Canvas&, Rect in);
    void drawInfo(Canvas&, Rect in);
    void drawServerSetup(Canvas&, Rect in);
    double drawField(Canvas&, Rect, Field, const std::string& hint);
    void drawTransport(Canvas&);
    void drawTransportLive(Canvas&);
    void drawRoll(Canvas&);
    void drawChip(Canvas&, bool live);
    void drawSidChip(Canvas&, bool live);
    void drawPaulaChip(Canvas&, bool live);
    int channels() const;
    Rect cell(int channel, bool& large) const;
    void drawVoice(Canvas&, int channel, bool live);
    void drawSidVoice(Canvas&, Rect, int channel, bool live);
    void drawPaulaVoice(Canvas&, Rect, int channel, bool live);
    void drawMuteSolo(Canvas&, Rect, int channel);
    void drawSmallVoice(Canvas&, Rect, int channel, bool live);
    const ar::Voice& arcadeVoice(int channel) const;
    std::string arcadeName(int channel) const;
    void drawArcadeVoice(Canvas&, Rect, int channel, bool live);
    void drawArcadeWave(Canvas&, Rect, int channel);
    void drawAlgorithm(Canvas&, Rect, int channel);
    void drawArcadeChips(Canvas&, bool live);
    void joystick(Canvas&, double x, double y, double size);
    void logo(Canvas&, double x, double y, double size); // of the machine that plays, in a square
    void drawSidWave(Canvas&, Rect, int channel);
    void drawSample(Canvas&, Rect, int slot, Color);
    void drawSampleWave(Canvas&, Rect, int channel, Color);
    void drawEnvelope(Canvas&, Rect, int ad, int sr, int level, Color);
    std::string noteOf(int channel) const;
    double levelOf(int channel) const;

    void panel(Canvas&, Rect, const std::string& title = "", Color = 0xffffff);
    void button(Canvas&, Rect, const std::string& label, std::function<void()>, bool active = false, Color = 0x94d995);
    void screenButton(Canvas&, Rect, const std::string& label, std::function<void()>, bool active = false);
    void lamp(Canvas&, Rect, const std::string& label, bool on, Color);
    void segments(Canvas&, Rect, const std::vector<std::string>&, int chosen, Color, std::function<void(int)>);
    // A knob to turn by dragging, and the same thing as buttons, for fingers and the remote
    void dial(Canvas&, double cx, double cy, double radius, double& value, double low, double high, Color, const std::string& label, const std::string& text, bool idle = false);
    void stepper(Canvas&, Rect, const std::string& label, const std::string& text, std::function<void(int)>);
    void drawStereoPage(Canvas&, Rect in);
    void drawSidStereo(Canvas&, Rect);
    void drawStereoStrip(Canvas&);             // the same for a phone, in one line
    bool ownStereo() const { return c64() && shown && shown->sid.info.chips > 1; } // a tune for several SIDs
    void knob(Canvas&, double cx, double cy, double radius, double value, double zero, Color, const std::string& label, const std::string& text);
    void rainbow(Canvas&, double x, double y, double size);
    void ball(Canvas&, double x, double y, double radius);
};

std::string clockText(double seconds);
std::string noteName(double midi);
}
