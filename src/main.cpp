// The window, the sound card, and everything else that differs between systems. SDL does most of it.
#include "ui/app.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>
#ifdef __ANDROID__
#include "engine_android.h"
#include <jni.h>
#endif

namespace {
struct Window final : ui::Platform {
    SDL_Window* window = nullptr;
    std::mutex lock;
    std::vector<std::string> chosen;   // by the file dialog, which may answer on another thread
    std::string failed;
    std::filesystem::path library;

    void openFiles() override {
        static const SDL_DialogFileFilter filters[] = {{"All files", "*"}, {"SID tunes", "sid;psid;rsid"}};
        SDL_ShowOpenFileDialog([](void* self, const char* const* files, int) {
            auto& w = *static_cast<Window*>(self);
            std::lock_guard<std::mutex> guard(w.lock);
            if (!files) w.failed = SDL_GetError();
            else for (; *files; ++files) w.chosen.emplace_back(*files);
        }, this, window, filters, SDL_arraysize(filters), nullptr, true);
    }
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

// Files picked on Android are lent for a moment, so they are copied into the player's own folder.
std::vector<std::filesystem::path> take(const std::vector<std::string>& files, [[maybe_unused]] const std::filesystem::path& library, [[maybe_unused]] std::string& error) {
    std::vector<std::filesystem::path> paths;
#ifdef __ANDROID__
    for (const auto& f : files) {
        size_t size = 0;
        void* data = SDL_LoadFile(f.c_str(), &size);
        const auto path = library / core::pathFromUtf8(core::safeFileName(nameOf(f)));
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

#ifndef __ANDROID__
#ifdef CHIPPLAYER_GAMES
std::atomic<game::Machine*> machine{nullptr};
unsigned gameCode(SDL_Keycode k) {              // libretro and SDL agree about everything that is a character
    switch (k) {
    case SDLK_UP: return 273; case SDLK_DOWN: return 274; case SDLK_RIGHT: return 275; case SDLK_LEFT: return 276;
    case SDLK_LCTRL: return 306; case SDLK_RCTRL: return 305; case SDLK_LSHIFT: return 304; case SDLK_RSHIFT: return 303; case SDLK_LALT: return 308;
    default: return k >= SDLK_F1 && k <= SDLK_F12 ? 282 + unsigned(k - SDLK_F1) : k < 128 ? unsigned(k) : 0;
    }
}
#endif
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
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail();
#ifndef __ANDROID__
    SDL_InitSubSystem(SDL_INIT_AUDIO);           // without it there is still something to see, and a message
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
    constexpr bool touch = false;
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
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, sound, &player);
    if (stream) SDL_ResumeAudioStreamDevice(stream);
    else soundError = std::string("No sound: ") + SDL_GetError();
#endif

    {
#ifdef __ANDROID__
        ui::App& app = engine.app;
        engine.attach(&platform);
#else
        ui::App app(platform, player, home / "settings.json", platform.library, touch);
        if (!soundError.empty()) app.say(soundError);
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

        SDL_Texture* texture = nullptr;
        ui::Rect usable;                         // without notches and system bars
        std::vector<std::string> dropped;
        bool visible = true, moved = true;
#ifdef __ANDROID__
        bool away = false;                       // the player is on a car's screen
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
            bool have = SDL_WaitEventTimeout(&e, visible && (busy || moved || seconds() < repaint) ? std::clamp(int(std::ceil((nextFrame - seconds()) * 1000)), 0, 30) : 100);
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
                    if (!e.key.repeat) app.gameKey(gameCode(e.key.key), e.type == SDL_EVENT_KEY_DOWN, e.key.key < 128 ? e.key.key : 0);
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
                case SDL_EVENT_DROP_COMPLETE: { std::string error; app.open(take(dropped, platform.library, error)); dropped.clear(); break; }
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
                if (!files.empty()) { const auto paths = take(files, platform.library, error); if (!paths.empty()) app.open(paths); }
                if (!error.empty()) app.say(error);
            }
#ifdef __ANDROID__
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
            if (!visible || !(news || moved) || now < nextFrame) continue;
            nextFrame = now + (touch ? 1 / 32. : 1 / 62.);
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
        engine.attach(nullptr);
#else
        platform.playing(false, "");
#endif
#ifdef CHIPPLAYER_GAMES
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
#ifdef __ANDROID__
    Engine::allowWindows();                      // it has just been forgotten
#endif
    return 0;
}
