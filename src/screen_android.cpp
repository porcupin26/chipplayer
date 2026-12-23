// The player on a parked car's display. ChipPlayer Screen (android/screen) has a surface there and hands it to ScreenService.java;
// here a thread paints the same player onto it that the window shows otherwise.
#include "engine_android.h"
#include <android/keycodes.h>
#include <android/native_window_jni.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

namespace net { void tellJava(const char* name, bool on); }

namespace {
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Screen final : ui::Platform {
    ANativeWindow* to;
    int w, h;
    double density;
    bool known;                                 // it only has another size
    std::atomic<bool> stop{false};
    std::thread thread;

    Screen(ANativeWindow* window, int width, int height, double d, bool again) : to(window), w(width), h(height), density(d), known(again) {
        ANativeWindow_setBuffersGeometry(to, w, h, WINDOW_FORMAT_RGBX_8888);
        Engine::get().lend(this);
        thread = std::thread([this] { run(); });
    }
    ~Screen() override {
        stop = true;
        thread.join();
        ANativeWindow_release(to);
    }

    void openFiles() override { Engine::get().app.say("Add files on the phone"); }
    void typing(bool on, ui::Rect, Text) override { net::tellJava("typing", on); }
    std::string clipboard() override { return {}; }
    void playing(bool, const std::string&) override {}

    void run() {
        auto& engine = Engine::get();
        std::vector<uint32_t> picture;
        const double began = seconds();
        {
            std::lock_guard<std::recursive_mutex> guard(engine.lock);
            engine.app.resize(w, h, density);
            if (!known && engine.app.now().any) engine.app.showPlayer();
        }
        for (double next = began; !stop;) {
            bool news;
            {
                std::lock_guard<std::recursive_mutex> guard(engine.lock);
                if (stop) break; // the window may have the player already, in another size
                news = engine.tick() || seconds() < began + 1; // the first pictures may get lost
                if (news) {
                    const auto& c = engine.app.paint();
                    picture.assign(c.pixels(), c.pixels() + size_t(w) * size_t(h));
                }
            }
            if (news) show(picture); // may wait for the display, so not with the player held
            next = std::max(next + 1 / 32., seconds());
            std::this_thread::sleep_for(std::chrono::duration<double>(std::max(0., next - seconds())));
        }
    }
    void show(const std::vector<uint32_t>& picture) {
        ANativeWindow_Buffer b;
        if (ANativeWindow_lock(to, &b, nullptr) != 0) return; // it is gone, and we shall hear of it
        for (int y = 0; y < std::min(h, b.height); ++y) {
            const uint32_t* from = picture.data() + size_t(y) * size_t(w);
            auto* line = static_cast<uint32_t*>(b.bits) + size_t(y) * size_t(b.stride);
            for (int x = 0; x < std::min(w, b.width); ++x) line[x] = 0xff000000u | (from[x] & 0xff) << 16 | (from[x] & 0xff00) | (from[x] >> 16 & 0xff);
        }
        ANativeWindow_unlockAndPost(to);
    }
};
std::unique_ptr<Screen> screen; // touched on Java's main thread only
}

extern "C" {
JNIEXPORT void JNICALL Java_io_github_porcupin26_chipplayer_Bridge_screen(JNIEnv* env, jclass, jobject surface, jint w, jint h, jfloat density) {
    const bool again = screen != nullptr;
    if (screen) {
        // First of all, as the player must not ask one that is gone. When only the size changes, as it does for a keyboard, it stays away.
        static struct Nobody final : ui::Platform {
            void openFiles() override {}
            void typing(bool, ui::Rect, Text) override {}
            std::string clipboard() override { return {}; }
            void playing(bool, const std::string&) override {}
        } nobody;
        screen->stop = true;
        Engine::get().lend(surface ? &nobody : nullptr);
        screen.reset();
    }
    if (!surface || w < 64 || h < 64 || w > 8192 || h > 8192) { Engine::get().lend(nullptr); return; }
    auto* window = ANativeWindow_fromSurface(env, surface);
    if (window) screen = std::make_unique<Screen>(window, w, h, std::clamp(double(density), .5, 6.), again);
    else Engine::get().lend(nullptr);
}
JNIEXPORT void JNICALL Java_io_github_porcupin26_chipplayer_Bridge_touch(JNIEnv*, jclass, jint what, jfloat x, jfloat y) {
    if (!screen) return;
    auto& engine = Engine::get();
    std::lock_guard<std::recursive_mutex> guard(engine.lock);
    if (what == 0) engine.app.mouseDown(x, y);
    else if (what == 1) engine.app.mouseUp();
    else engine.app.mouseMove(x, y);
}
JNIEXPORT void JNICALL Java_io_github_porcupin26_chipplayer_Bridge_typed(JNIEnv* env, jclass, jbyteArray text) {
    if (!screen || !text) return;
    std::string s(size_t(env->GetArrayLength(text)), '\0');
    env->GetByteArrayRegion(text, 0, jsize(s.size()), reinterpret_cast<jbyte*>(s.data()));
    auto& engine = Engine::get();
    std::lock_guard<std::recursive_mutex> guard(engine.lock);
    engine.app.type(s);
}
JNIEXPORT jboolean JNICALL Java_io_github_porcupin26_chipplayer_Bridge_key(JNIEnv*, jclass, jint code) {
    if (!screen) return JNI_FALSE;
    auto& engine = Engine::get();
    std::lock_guard<std::recursive_mutex> guard(engine.lock);
    if (code == AKEYCODE_BACK) return jboolean(engine.app.back());
    if (code == AKEYCODE_ENTER) engine.app.key(ui::Key::Enter);
    else if (code == AKEYCODE_DEL) engine.app.key(ui::Key::Backspace);
    return JNI_TRUE;
}
}
