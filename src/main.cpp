// The window, the sound card, and everything else that differs between systems. SDL does most of it.
#include "ui/app.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#ifdef __ANDROID__
#include "engine_android.h"
#include <jni.h>
#endif
#ifdef SDL_PLATFORM_IOS
#include "ios.h"
#endif

namespace {
struct Window final : ui::Platform {
    SDL_Window* window = nullptr;
    std::mutex lock;
    std::vector<std::string> chosen;   // by the file dialog, which may answer on another thread
    std::string failed;
    std::filesystem::path library;

    bool hasDiscussions() const override { return true; }
    void discussions() override { SDL_OpenURL("https://github.com/porcupin26/chipplayer/discussions"); }
#ifdef SDL_PLATFORM_IOS
    void openFiles() override { ios::pickFiles([this](std::vector<std::string> files) { std::lock_guard<std::mutex> guard(lock); chosen.insert(chosen.end(), files.begin(), files.end()); }); }
#else
    void openFiles() override {
        static const SDL_DialogFileFilter filters[] = {{"All files", "*"}, {"SID tunes", "sid;psid;rsid"}};
        SDL_ShowOpenFileDialog([](void* self, const char* const* files, int) {
            auto& w = *static_cast<Window*>(self);
            std::lock_guard<std::mutex> guard(w.lock);
            if (!files) w.failed = SDL_GetError();
            else for (; *files; ++files) w.chosen.emplace_back(*files);
        }, this, window, filters, SDL_arraysize(filters), nullptr, true);
    }
#endif
    void typing(bool on, ui::Rect r, Text kind) override {
        SDL_StopTextInput(window); // the next field may want another keyboard
        if (!on) return;
        const float d = std::max(.1f, SDL_GetWindowPixelDensity(window));
        const SDL_Rect area{int(r.x / d), int(r.y / d), int(r.w / d), int(r.h / d)};
        SDL_SetTextInputArea(window, &area, 0);
        const auto p = SDL_CreateProperties();
        SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_TYPE_NUMBER, kind == Text::Secret ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : kind == Text::Exact ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE : SDL_TEXTINPUT_TYPE_TEXT);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);
        SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
        SDL_StartTextInputWithProperties(window, p);
        SDL_DestroyProperties(p);
    }
    std::string clipboard() override {
        char* text = SDL_GetClipboardText();
        std::string s = text ? text : "";
        SDL_free(text);
        return s.substr(0, s.find_first_of("\r\n"));
    }
    void playing(bool on, const std::string& title) override;
};

#ifdef __ANDROID__
template <class F> void withActivity(F&& f) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(16) != 0) return;
    if (auto activity = static_cast<jobject>(SDL_GetAndroidActivity())) f(env, activity, env->GetObjectClass(activity));
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->PopLocalFrame(nullptr);
}
void Window::playing(bool, const std::string&) {} // the engine sees it by itself
std::string nameOf(const std::string& uri) { // the file's own name, which says what it is
    std::string name;
    withActivity([&](JNIEnv* env, jobject activity, jclass type) {
        auto m = env->GetMethodID(type, "fileName", "(Ljava/lang/String;)Ljava/lang/String;");
        if (!m) return;
        auto s = static_cast<jstring>(env->CallObjectMethod(activity, m, env->NewStringUTF(uri.c_str())));
        if (env->ExceptionCheck() || !s) return;
        const char* text = env->GetStringUTFChars(s, nullptr);
        if (text) { name = text; env->ReleaseStringUTFChars(s, text); }
    });
    return name;
}
#else
void Window::playing(bool, const std::string& title) { SDL_SetWindowTitle(window, title.empty() ? "ChipPlayer" : (title + " - ChipPlayer").c_str()); }
#endif

#if defined(CHIPPLAYER_GAMES) && defined(__ANDROID__)
void keepEdges(bool on) {
    withActivity([&](JNIEnv* env, jobject activity, jclass type) { if (auto m = env->GetMethodID(type, "keepEdges", "(Z)V")) env->CallVoidMethod(activity, m, jboolean(on)); });
}
#endif

// Files picked on a phone are lent for a moment, so they are copied into the player's own folder.
std::vector<std::filesystem::path> take([[maybe_unused]] ui::App& app, const std::vector<std::string>& files, [[maybe_unused]] const std::filesystem::path& library, [[maybe_unused]] std::string& error) {
    std::vector<std::filesystem::path> paths;
#ifdef SDL_PLATFORM_IOS
    for (const auto& f : files) {                // copies in a folder for passing things on, which nobody else tidies up
        const auto from = core::pathFromUtf8(f), to = library / core::pathFromUtf8(core::safeFileName(core::toUtf8(from.filename())));
        std::error_code e;
        const auto size = std::filesystem::file_size(from, e);
        if (e || !size || size > (32u << 20)) error = "A file could not be read";
        else if (!std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, e)) error = "A file could not be copied";
        else paths.push_back(to);
        std::filesystem::remove(from, e);
    }
#elif defined(__ANDROID__)
    for (const auto& f : files) {
        size_t size = 0;
        void* data = SDL_LoadFile(f.c_str(), &size);
        const auto name = nameOf(f);
        const auto path = library / core::pathFromUtf8(core::safeFileName(name));
#ifdef CHIPPLAYER_GAMES
        if (const auto* bytes = static_cast<const uint8_t*>(data); data && size && size <= (32u << 20) && app.keepGame(name, {bytes, bytes + size})) { SDL_free(data); continue; }
#endif
        if (!data || !size || size > (32u << 20)) error = "A file could not be read";
        else if (!core::writeFile(path, data, size)) error = "A file could not be copied";
        else paths.push_back(path);
        SDL_free(data);
    }
#else
    for (const auto& f : files) paths.push_back(core::pathFromUtf8(f));
#endif
    return paths;
}

#ifdef CHIPPLAYER_GAMES
std::atomic<game::Machine*> machine{nullptr};
unsigned gameCode(SDL_Keycode k) {              // libretro and SDL agree about everything that is a character
    switch (k) {
    case SDLK_UP: return 273; case SDLK_DOWN: return 274; case SDLK_RIGHT: return 275; case SDLK_LEFT: return 276;
    case SDLK_INSERT: return 277; case SDLK_HOME: return 278; case SDLK_END: return 279; case SDLK_PAGEUP: return 280; case SDLK_PAGEDOWN: return 281;
    case SDLK_RSHIFT: return 303; case SDLK_LSHIFT: return 304; case SDLK_RCTRL: return 305; case SDLK_LCTRL: return 306; case SDLK_RALT: return 307; case SDLK_LALT: return 308;
    case SDLK_KP_0: return 256; case SDLK_KP_PERIOD: return 266; case SDLK_KP_DIVIDE: return 267; case SDLK_KP_MULTIPLY: return 268; case SDLK_KP_MINUS: return 269; case SDLK_KP_PLUS: return 270; case SDLK_KP_ENTER: return 271;
    default: return k >= SDLK_F1 && k <= SDLK_F12 ? 282 + unsigned(k - SDLK_F1) : k >= SDLK_KP_1 && k <= SDLK_KP_9 ? 257 + unsigned(k - SDLK_KP_1) : k < 128 ? unsigned(k) : 0;
    }
}

// Gamepads, and joysticks SDL does not know as such. The first one plays with joystick 2 or as player 1, the next as the other.
class Sticks {
public:
    ~Sticks() { for (auto& d : devices) close(d); }
    void event(const SDL_Event& e, ui::App& app) {
        switch (e.type) {
        case SDL_EVENT_JOYSTICK_ADDED: {
            Device d{e.jdevice.which, nullptr, nullptr, {}};
            if (SDL_IsGamepad(d.id)) d.pad = SDL_OpenGamepad(d.id); else d.stick = SDL_OpenJoystick(d.id);
            if (d.pad || d.stick) devices.push_back(std::move(d));
            break;
        }
        case SDL_EVENT_JOYSTICK_REMOVED:
            for (size_t i = 0; i < devices.size(); ++i) if (devices[i].id == e.jdevice.which) {
                for (size_t n = i; n < devices.size(); ++n) { for (const auto& w : std::set<std::string>(devices[n].held)) app.gameStick(prefix(n) + w, false); devices[n].held.clear(); } // the others move up
                close(devices[i]);
                devices.erase(devices.begin() + long(i));
                break;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: hold(app, e.gbutton.which, true, "b" + std::to_string(e.gbutton.button), e.gbutton.down); break;
        case SDL_EVENT_JOYSTICK_BUTTON_DOWN: case SDL_EVENT_JOYSTICK_BUTTON_UP: hold(app, e.jbutton.which, false, "b" + std::to_string(e.jbutton.button), e.jbutton.down); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: axis(app, e.gaxis.which, true, e.gaxis.axis, e.gaxis.value); break;
        case SDL_EVENT_JOYSTICK_AXIS_MOTION: axis(app, e.jaxis.which, false, e.jaxis.axis, e.jaxis.value); break;
        case SDL_EVENT_JOYSTICK_HAT_MOTION:      // as the cross of a gamepad
            hold(app, e.jhat.which, false, "b11", e.jhat.value & SDL_HAT_UP); hold(app, e.jhat.which, false, "b12", e.jhat.value & SDL_HAT_DOWN);
            hold(app, e.jhat.which, false, "b13", e.jhat.value & SDL_HAT_LEFT); hold(app, e.jhat.which, false, "b14", e.jhat.value & SDL_HAT_RIGHT);
            break;
        default: break;
        }
    }

private:
    struct Device { SDL_JoystickID id; SDL_Gamepad* pad; SDL_Joystick* stick; std::set<std::string> held; };
    std::vector<Device> devices;
    static void close(Device& d) { if (d.pad) SDL_CloseGamepad(d.pad); if (d.stick) SDL_CloseJoystick(d.stick); }
    static std::string prefix(size_t n) { return n ? "2." : ""; }
    void hold(ui::App& app, SDL_JoystickID id, bool pad, const std::string& what, bool down) {
        for (size_t n = 0; n < devices.size() && n < 2; ++n) {
            auto& d = devices[n];
            if (d.id != id || pad != (d.pad != nullptr) || down == (d.held.count(what) > 0)) continue; // a gamepad reports as a joystick, too
            if (down) d.held.insert(what); else d.held.erase(what);
            app.gameStick(prefix(n) + what, down);
        }
    }
    void axis(ui::App& app, SDL_JoystickID id, bool pad, int axis, int value) {
        const auto name = "a" + std::to_string(axis);
        hold(app, id, pad, name + "-", value < -16000);
        hold(app, id, pad, name + "+", value > 16000);
    }
};
#endif
#if defined(CHIPPLAYER_GAMES) && defined(__ANDROID__)
// The tunes go through the service, which plays on without a window. A game has its sound only while it runs.
void SDLCALL gameSound(void* user, SDL_AudioStream* stream, int more, int) {
    auto& app = *static_cast<ui::App*>(user);
    float buffer[2 * 512];
    for (int frames = more / int(2 * sizeof(float)); frames > 0;) {
        const int n = std::min(frames, 512);
        app.machine.render(buffer, n);
        SDL_PutAudioStreamData(stream, buffer, n * int(2 * sizeof(float)));
        frames -= n;
    }
}
#endif
#ifndef __ANDROID__
#ifdef CHIPPLAYER_GAMES
// Where emulators may be: where the user says, beside the player's settings, and where RetroArch keeps its own.
std::vector<std::filesystem::path> emulators(const std::filesystem::path& given, const std::filesystem::path& home) {
    std::vector<std::filesystem::path> all;
    if (!given.empty()) all.push_back(given);
    all.push_back(home / "emulators");
    const auto beside = [&](const char* variable, std::initializer_list<const char*> folders) {
        if (const char* at = SDL_getenv(variable); at && *at) for (const char* f : folders) all.push_back(core::pathFromUtf8(at) / f);
    };
#if defined(_WIN32)
    beside("APPDATA", {"RetroArch/cores"});
    for (const char* f : {"C:/RetroArch-Win64/cores", "C:/RetroArch/cores"}) all.emplace_back(f);
#elif defined(__APPLE__)
    beside("HOME", {"Library/Application Support/RetroArch/cores"});
#else
    beside("HOME", {".config/retroarch/cores", ".var/app/org.libretro.RetroArch/config/retroarch/cores"});
    for (const char* f : {"/usr/lib/libretro", "/usr/lib64/libretro", "/usr/lib/x86_64-linux-gnu/libretro", "/usr/lib/aarch64-linux-gnu/libretro"}) all.emplace_back(f);
#endif
    return all;
}
#endif
void SDLCALL sound(void* user, SDL_AudioStream* stream, int more, int) {
    auto& player = *static_cast<player::Player*>(user);
    float buffer[2 * 1024];
    for (int frames = more / int(2 * sizeof(float)); frames > 0;) {
        const int n = std::min(frames, 1024);
#ifdef CHIPPLAYER_GAMES
        if (auto* m = machine.load(); m && m->running()) {
            m->render(buffer, n);
            for (int i = 0; i < 2 * n; ++i) buffer[i] *= float(player.settings().volume);
        } else
#endif
        player.render(buffer, n);
        SDL_PutAudioStreamData(stream, buffer, n * int(2 * sizeof(float)));
        frames -= n;
    }
}
#endif
}

int main(int argc, char** argv) {
    bool check = false;                          // for the build server: start, draw for a moment, and leave
    for (int i = 1; i < argc; ++i) check = check || std::string(argv[i]) == "--check";
    const auto fail = [&] {
        SDL_Log("%s", SDL_GetError());
        if (!check) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ChipPlayer", SDL_GetError(), nullptr);
        return 1;
    };
    SDL_SetAppMetadata("ChipPlayer", CHIPPLAYER_VERSION, "io.github.porcupin26.chipplayer");
    SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_TYPE_STRING, "mediaplayer");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0"); // it plays on in the background
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Music");
    SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback"); // on iOS: also when the phone is set to silent
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail();
#ifndef __ANDROID__
    SDL_InitSubSystem(SDL_INIT_AUDIO);           // without it there is still something to see, and a message
#endif
#ifdef CHIPPLAYER_GAMES
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
#endif
    Window platform;
#ifdef __ANDROID__
    constexpr bool touch = true;
    Engine& engine = Engine::get();              // it was there before this window, and will be after it
    platform.library = engine.app.ownTunes();
#else
    char* where = SDL_GetPrefPath(nullptr, "chipplayer");
    const auto home = core::pathFromUtf8(where ? where : "");
    SDL_free(where);
#ifdef SDL_PLATFORM_IOS
    constexpr bool touch = true;
    std::error_code moved;
    std::filesystem::current_path(ios::home(), moved);
    platform.library = "Documents";              // which the Files app shows
#else
    constexpr bool touch = false;
#endif
#endif

    int w = 1320, h = 850;
    SDL_Rect desk{};
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &desk) && desk.w > 0) { w = std::min(w, desk.w * 95 / 100); h = std::min(h, desk.h * 90 / 100); }
    platform.window = SDL_CreateWindow("ChipPlayer", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer* renderer = platform.window ? SDL_CreateRenderer(platform.window, nullptr) : nullptr;
    if (!renderer) return fail();
    SDL_SetWindowMinimumSize(platform.window, 340, 340);
    SDL_SetRenderVSync(renderer, 1);

#ifndef __ANDROID__
    player::Player player;
    player.prepare(48000);
    std::string soundError;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
#ifdef SDL_PLATFORM_IOS
    SDL_AudioStream* stream = nullptr;           // only while something plays: whatever else the phone plays stops for it
#else
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, sound, &player);
    if (stream) SDL_ResumeAudioStreamDevice(stream);
    else soundError = std::string("No sound: ") + SDL_GetError();
#endif
#endif

    {
#ifdef __ANDROID__
        ui::App& app = engine.app;
        engine.attach(&platform);
#ifdef CHIPPLAYER_GAMES
        if (!app.gaming()) {
            std::lock_guard<std::recursive_mutex> guard(engine.lock);
            const auto home = platform.library.parent_path();
            std::error_code e;
            for (const char* f : {"games", "emulators", "firmware"}) std::filesystem::create_directories(home / f, e);
            app.setGames(home / "games", {home / "emulators"}, home / "firmware");
        }
#endif
#else
        ui::App app(platform, player, home / "settings.json", platform.library, touch);
        if (!soundError.empty()) app.say(soundError);
#ifdef SDL_PLATFORM_IOS
        ios::begin(app);
        double quietSince = 0;
#endif
#ifdef CHIPPLAYER_GAMES
        {
            const auto given = [](const char* name) { const char* s = SDL_getenv(name); return core::pathFromUtf8(s ? s : ""); };
            auto games = given("CHIPPLAYER_GAMES");
            if (games.empty()) games = home / "games";
            std::error_code e;
            if (std::filesystem::is_directory(games, e)) {
                const auto system = home / "firmware";
                std::filesystem::create_directories(system, e);
                app.setGames(games, emulators(given("CHIPPLAYER_CORES"), home), system);
            }
        }
        machine = &app.machine;
#endif
#endif
        std::vector<std::filesystem::path> given;
#ifndef __ANDROID__
        for (int i = 1; i < argc; ++i) if (argv[i][0] != '-') given.push_back(core::pathFromUtf8(argv[i])); // SDL gives UTF-8 on every system
#endif
        if (!given.empty()) app.open(given);
        for (int i = 1; i < argc; ++i) {         // for pictures of it, where nothing can press the buttons
            const std::string a = argv[i];
            if (a == "--show=player") app.showPlayer();
            else if (a == "--show=server") app.show(ui::App::Tab::Server);
        }

        SDL_Texture* texture = nullptr;
        ui::Rect usable;                         // without notches and system bars
        std::vector<std::string> dropped;
        bool visible = true, moved = true;
#ifdef __ANDROID__
        bool away = false;                       // the player is on a car's screen
#endif
#ifdef CHIPPLAYER_GAMES
        Sticks sticks;
#ifdef __ANDROID__
        SDL_AudioStream* gameStream = nullptr;
        bool wide = false;                       // a game has the whole screen
#endif
#endif
        double nextFrame = 0, repaint = 0;       // the first pictures after a return may get lost, so there are more for a second
        const auto density = [&] { return double(std::max(.1f, SDL_GetWindowPixelDensity(platform.window))); };
        const auto seconds = [] { return double(SDL_GetTicksNS()) / 1e9; };
        const double started = seconds();
        int drawn = 0;
        for (bool going = true; going;) {
            if (check && seconds() > started + 3) {
                SDL_Log("%s, %s: %d pictures", SDL_GetCurrentVideoDriver(), SDL_GetRendererName(renderer), drawn);
                if (!drawn) return 1;
                break;
            }
            SDL_Event e;
#ifdef __ANDROID__
            std::unique_lock<std::recursive_mutex> mine(engine.lock); // the car and the notification use the same player
#endif
            const bool busy = app.animated();
#ifdef __ANDROID__
            mine.unlock();
#endif
            const int wait = visible && (busy || moved || seconds() < repaint) ? std::clamp(int(std::ceil((nextFrame - seconds()) * 1000)), 0, 30) : 100;
#ifdef SDL_PLATFORM_IOS
            bool have = SDL_PollEvent(&e);
            if (!have) { ios::rest(wait / 1000.); have = SDL_PollEvent(&e); } // SDL would look a thousand times a second
#else
            bool have = SDL_WaitEventTimeout(&e, wait);
#endif
#ifdef __ANDROID__
            mine.lock();
#endif
            for (; have; have = SDL_PollEvent(&e)) {
#ifdef __ANDROID__
                if (engine.lent() && (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_WHEEL ||
                                      e.type == SDL_EVENT_TEXT_INPUT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_AC_BACK))) {
                    if (e.type == SDL_EVENT_KEY_DOWN) SDL_MinimizeWindow(platform.window);
                    continue; // the player is on another screen
                }
#endif
                const auto at = [&](float x, float y) { return ui::Point{x * density() - usable.x, y * density() - usable.y}; };
#ifdef CHIPPLAYER_GAMES
                if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && app.gaming()) {
                    if (e.key.key == SDLK_AC_BACK) { if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) app.back(); }
                    else if (!e.key.repeat) app.gameKey(gameCode(e.key.key), e.type == SDL_EVENT_KEY_DOWN, e.key.key < 128 ? e.key.key : 0);
                    continue;
                }
                sticks.event(e, app);
                if (!touch && app.gameMouse()) { // over the picture the mouse is the game's, and elsewhere the player's
                    if (e.type == SDL_EVENT_MOUSE_MOTION) app.gameMouseMoved(e.motion.xrel * density(), e.motion.yrel * density());
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) app.machine.click(e.button.button == SDL_BUTTON_RIGHT, false);
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)) {
                        const auto p = at(e.button.x, e.button.y);
                        if (app.overGame(p.x, p.y)) { app.machine.click(e.button.button == SDL_BUTTON_RIGHT, true); continue; }
                    }
                }
                if (e.type == SDL_EVENT_SCREEN_KEYBOARD_HIDDEN) app.keyboardGone();
                if (e.type == SDL_EVENT_TEXT_INPUT && app.gaming()) { app.gameText(e.text.text); continue; }
                if ((e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_CANCELED) && app.gaming()) {
                    int w = 0, h = 0;
                    SDL_GetWindowSize(platform.window, &w, &h);
                    const auto p = at(e.tfinger.x * float(w), e.tfinger.y * float(h));
                    app.gameTouch(int64_t(e.tfinger.fingerID), p.x, p.y, e.type == SDL_EVENT_FINGER_DOWN ? ui::App::Finger::Down : e.type == SDL_EVENT_FINGER_MOTION ? ui::App::Finger::Moved : ui::App::Finger::Up);
                    continue;
                }
#endif
                switch (e.type) {
                case SDL_EVENT_QUIT: going = false; break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED: case SDL_EVENT_WINDOW_EXPOSED: moved = true; break;
                case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_HIDDEN: case SDL_EVENT_WINDOW_OCCLUDED: case SDL_EVENT_DID_ENTER_BACKGROUND: visible = false; app.save(); break;
                case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_SHOWN: case SDL_EVENT_WINDOW_MAXIMIZED: case SDL_EVENT_DID_ENTER_FOREGROUND: visible = moved = true; repaint = seconds() + 1; break;
                case SDL_EVENT_RENDER_TARGETS_RESET: case SDL_EVENT_RENDER_DEVICE_RESET: if (texture) SDL_DestroyTexture(texture); texture = nullptr; moved = true; break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.button == SDL_BUTTON_LEFT) { const auto p = at(e.button.x, e.button.y); app.mouseDown(p.x, p.y); } break;
                case SDL_EVENT_MOUSE_BUTTON_UP: if (e.button.button == SDL_BUTTON_LEFT) app.mouseUp(); break;
                case SDL_EVENT_MOUSE_MOTION: { const auto p = at(e.motion.x, e.motion.y); app.mouseMove(p.x, p.y); break; }
                case SDL_EVENT_MOUSE_WHEEL: { const auto p = at(e.wheel.mouse_x, e.wheel.mouse_y); app.wheel(p.x, p.y, e.wheel.y); break; }
                case SDL_EVENT_TEXT_INPUT: app.type(e.text.text); break;
                case SDL_EVENT_DROP_FILE: if (e.drop.data) dropped.emplace_back(e.drop.data); break;
                case SDL_EVENT_DROP_COMPLETE: { std::string error; if (const auto paths = take(app, dropped, platform.library, error); !paths.empty()) app.open(paths); dropped.clear(); break; }
                case SDL_EVENT_KEY_DOWN: {
                    const bool command = e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI), text = app.wantsText();
                    switch (e.key.key) {
                    case SDLK_AC_BACK: if (!app.back()) SDL_MinimizeWindow(platform.window); break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: app.key(ui::Key::Enter); break;
                    case SDLK_ESCAPE: app.key(ui::Key::Escape); break;
                    case SDLK_BACKSPACE: app.key(ui::Key::Backspace); break;
                    case SDLK_LEFT: app.key(ui::Key::Left); break;
                    case SDLK_RIGHT: app.key(ui::Key::Right); break;
                    case SDLK_UP: app.key(ui::Key::Up); break;
                    case SDLK_DOWN: app.key(ui::Key::Down); break;
                    case SDLK_PAGEUP: app.key(ui::Key::PageUp); break;
                    case SDLK_PAGEDOWN: app.key(ui::Key::PageDown); break;
                    case SDLK_TAB: app.key(ui::Key::Tab); break;
                    case SDLK_HOME: app.key(ui::Key::Home); break;
                    case SDLK_END: app.key(ui::Key::End); break;
                    case SDLK_DELETE: app.key(ui::Key::Delete); break;
                    case SDLK_MEDIA_PLAY_PAUSE: if (!e.key.repeat && !text) app.key(ui::Key::Space); break;
                    case SDLK_MEDIA_PLAY: app.play(true); break;
                    case SDLK_MEDIA_PAUSE: case SDLK_MEDIA_STOP: app.play(false); break;
                    case SDLK_SPACE: if (!text && !e.key.repeat) app.key(ui::Key::Space); break;
                    case SDLK_MEDIA_NEXT_TRACK: app.key(ui::Key::Next); break;
                    case SDLK_MEDIA_PREVIOUS_TRACK: app.key(ui::Key::Previous); break;
                    case SDLK_N: if (!text && !command) app.key(ui::Key::Next); break;
                    case SDLK_P: if (!text && !command) app.key(ui::Key::Previous); break;
                    case SDLK_V: if (text && command) app.key(ui::Key::Paste); break;
                    case SDLK_A: if (text && command) app.key(ui::Key::SelectAll); break;
                    case SDLK_O: if (!text && command) platform.openFiles(); break;
                    case SDLK_Q: if (command) going = false; break;
                    default: break;
                    }
                    break;
                }
                default: break;
                }
            }
            {
                std::vector<std::string> files;
                std::string error;
                {
                    std::lock_guard<std::mutex> guard(platform.lock);
                    files.swap(platform.chosen);
                    error.swap(platform.failed);
                }
                if (!files.empty()) { const auto paths = take(app, files, platform.library, error); if (!paths.empty()) app.open(paths); }
                if (!error.empty()) app.say(error);
            }
#ifdef __ANDROID__
#ifdef CHIPPLAYER_GAMES
            app.gameAway(!visible);
            if (app.gameWide() != wide) { wide = !wide; SDL_SetWindowFullscreen(platform.window, wide); keepEdges(wide); moved = true; repaint = seconds() + 1; }
            if (app.gaming() != (gameStream != nullptr)) {
                if (gameStream) { SDL_DestroyAudioStream(gameStream); gameStream = nullptr; }
                else {
                    SDL_InitSubSystem(SDL_INIT_AUDIO);
                    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
                    gameStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, gameSound, &app);
                    if (gameStream) SDL_ResumeAudioStreamDevice(gameStream);
                    else { app.closeGame(true); app.say(SDL_GetError()); } // the sound is its clock
                }
            }
#endif
            const double now = seconds();
            const bool news = engine.tick() || now < repaint;
            if (engine.lent()) {
                if (!away || moved) {            // say so, once
                    SDL_SetRenderDrawColor(renderer, 0x14, 0x12, 0x10, 255);
                    SDL_RenderClear(renderer);
                    const float scale = std::max(1.f, SDL_GetWindowDisplayScale(platform.window)) * 1.6f;
                    SDL_SetRenderScale(renderer, scale, scale);
                    SDL_SetRenderDrawColor(renderer, 0xee, 0xe4, 0xcc, 255);
                    SDL_RenderDebugText(renderer, 12, 60, "ChipPlayer is on the");
                    SDL_RenderDebugText(renderer, 12, 74, "car's screen.");
                    SDL_SetRenderScale(renderer, 1, 1);
                    SDL_RenderPresent(renderer);
                }
                away = true;
                moved = false;
                continue;
            }
            if (away) { away = false; moved = true; repaint = now + 1; }
#else
            const double now = seconds();
            const bool news = app.tick(now) || now < repaint;
#endif
#ifdef SDL_PLATFORM_IOS
            if (player.playing()) {
                quietSince = 0;
                if (!stream) {
                    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, sound, &player);
                    if (stream) { ios::loud(); SDL_ResumeAudioStreamDevice(stream); }
                    else { app.play(false); app.say(std::string("No sound: ") + SDL_GetError()); }
                }
            } else if (stream) {
                if (!quietSince) quietSince = now;
                if (now > quietSince + 2) { SDL_DestroyAudioStream(stream); stream = nullptr; } // it has faded out, and others may have the loudspeaker
            }
            ios::show(app);
#endif
            if (!visible || !(news || moved) || now < nextFrame) continue;
#ifdef CHIPPLAYER_GAMES
            const bool quick = !touch || app.gaming();
#else
            const bool quick = !touch;
#endif
            nextFrame = now + (quick ? 1 / 62. : 1 / 32.);
            if (moved) {
                moved = false;
                int pw = 0, ph = 0;
                SDL_GetWindowSizeInPixels(platform.window, &pw, &ph);
                SDL_Rect safe{};
                usable = {0, 0, double(pw), double(ph)};
                if (SDL_GetWindowSafeArea(platform.window, &safe) && safe.w > 0) {
                    const double d = density();
                    usable = {std::floor(safe.x * d), std::floor(safe.y * d), std::min(std::floor(safe.w * d), double(pw)), std::min(std::floor(safe.h * d), double(ph))};
                }
#ifdef CHIPPLAYER_GAMES
                if (app.gameWide() && pw > ph) usable = {0, 0, double(pw), double(ph)}; // a game may have the corners, too
#endif
                if (touch && ph > pw) { usable.x = 0; usable.w = pw; } // at the sides there are only the strips for gestures
                const int uw = std::max(1, int(usable.w)), uh = std::max(1, int(usable.h));
                app.resize(uw, uh, std::max(.5f, SDL_GetWindowDisplayScale(platform.window)));
                if (texture) SDL_DestroyTexture(texture);
                texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, uw, uh);
                if (texture) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
            }
            const auto& picture = app.paint();
            if (texture) SDL_UpdateTexture(texture, nullptr, picture.pixels(), picture.width() * 4);
            SDL_SetRenderDrawColor(renderer, 0x14, 0x12, 0x10, 255);
            SDL_RenderClear(renderer);
            const SDL_FRect to{float(usable.x), float(usable.y), float(picture.width()), float(picture.height())};
            if (texture) SDL_RenderTexture(renderer, texture, nullptr, &to);
            if (SDL_RenderPresent(renderer)) ++drawn;
        }
#ifdef __ANDROID__
#ifdef CHIPPLAYER_GAMES
        app.closeGame(false);
        if (gameStream) SDL_DestroyAudioStream(gameStream);
#endif
        engine.attach(nullptr);
#else
        platform.playing(false, "");
#endif
#ifdef SDL_PLATFORM_IOS
        ios::end();
#endif
#if defined(CHIPPLAYER_GAMES) && !defined(__ANDROID__)
        if (stream) SDL_LockAudioStream(stream); // the sound must not ask a machine that is gone
        machine = nullptr;
        if (stream) SDL_UnlockAudioStream(stream);
#endif
        if (texture) SDL_DestroyTexture(texture);
    }
#ifndef __ANDROID__
    if (stream) SDL_DestroyAudioStream(stream);
#endif
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(platform.window);
    SDL_Quit();
#ifdef SDL_PLATFORM_IOS
    if (check) std::exit(0);                     // an app does not end by itself there
#endif
#ifdef __ANDROID__
    Engine::allowWindows();                      // it has just been forgotten
#endif
    return 0;
}
