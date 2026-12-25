#include "engine_android.h"
#include "core/files.h"
#include "core/json.h"
#include <SDL3/SDL_hints.h>
#include <chrono>
#include <cmath>
#include <jni.h>
#include <thread>

namespace {
JavaVM* vm = nullptr;
jclass bridge = nullptr;
Engine* engine = nullptr;
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Attached {
    JNIEnv* env = nullptr;
    bool own = false;
    Attached() {
        if (!vm || vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) return;
        own = vm->AttachCurrentThread(&env, nullptr) == JNI_OK;
    }
    ~Attached() { if (own) vm->DetachCurrentThread(); }
};
void tell(const char* name, const char* signature, bool on = false) {
    thread_local Attached here;
    auto* env = here.env;
    if (!env || !bridge) return;
    if (auto m = env->GetStaticMethodID(bridge, name, signature)) env->CallStaticVoidMethod(bridge, m, jboolean(on));
    if (env->ExceptionCheck()) env->ExceptionClear();
}
std::string textOf(JNIEnv* env, jbyteArray a) {
    std::string s(a ? size_t(env->GetArrayLength(a)) : 0, '\0');
    if (!s.empty()) env->GetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<jbyte*>(s.data()));
    return s;
}
jbyteArray bytesOf(JNIEnv* env, const std::string& s) {
    auto a = env->NewByteArray(jsize(s.size()));
    if (a) env->SetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<const jbyte*>(s.data()));
    return a;
}
}

namespace net { // for http_android.cpp
void tellJava(const char* name, bool on) { tell(name, "(Z)V", on); } // for screen_android.cpp
JNIEnv* javaHere() { thread_local Attached here; return here.env; }
jclass javaBridge() { return bridge; }
}

Engine::Engine(const std::string& home)
    : app((player.prepare(48000), platform), player, core::pathFromUtf8(home) / "settings.json", core::pathFromUtf8(home) / "tunes", true),
      remote(app, lock, core::pathFromUtf8(home) / "recent.json") {}
Engine& Engine::get() { return *engine; }
void Engine::start(const std::string& home) {
    allowWindows();
    static std::once_flag once;
    std::call_once(once, [&] {
        engine = new Engine(home);
        std::thread([] { engine->run(); }).detach();
    });
}
void Engine::allowWindows() { SDL_SetHint(SDL_HINT_ANDROID_ALLOW_RECREATE_ACTIVITY, "1"); }
void Engine::attach(ui::Platform* w) {
    std::lock_guard<std::recursive_mutex> guard(lock);
    window = w;
    if (!away) platform.to = w;
}
void Engine::lend(ui::Platform* screen) {
    std::lock_guard<std::recursive_mutex> guard(lock);
#ifdef CHIPPLAYER_GAMES
    if (screen) app.closeGame(false);            // a car has nothing to play it with
#endif
    if (away != (screen != nullptr)) app.stopTyping(); // whoever was typing no longer is
    away = screen != nullptr;
    platform.to = away ? screen : window;
}
void Engine::wake() {
    { std::lock_guard<std::mutex> guard(sleep); asked = true; }
    more.notify_one();
}

bool Engine::tick() {
    std::lock_guard<std::recursive_mutex> guard(lock);
    const double t = lastTick = seconds();
    const bool news = app.tick(t);
    remote.remember();
    const auto n = app.now();
    if (n.playing != sounding) {
        sounding = n.playing;
        tell("sound", "(Z)V", sounding);
        if (!sounding) app.save();
    }
    // The position goes on by itself for the others, so they hear of it only when it jumps.
    const double from = n.position - (n.playing ? t : 0);
    const auto text = n.title + "\n" + n.author + "\n" + n.trouble + "\n" + std::to_string(n.song) + "/" + std::to_string(n.songs) + "/" + std::to_string(int(n.length)) +
                      (n.playing ? "P" : "p") + (n.loading ? "L" : "l") + (n.next ? "N" : "n") + (n.previous ? "B" : "b") + std::to_string(int(n.repeat)) + (n.any ? "A" : "a");
    if (text != told || std::abs(from - anchor) > 1.5) {
        told = text;
        anchor = from;
        tell("changed", "(Z)V");
    }
    return news;
}

void Engine::run() {
    for (;;) {
        bool busy = false;
        {
            std::lock_guard<std::recursive_mutex> guard(lock);
            if (seconds() - lastTick > .2) tick(); // the window does it otherwise
            busy = sounding || app.animated();
        }
        std::unique_lock<std::mutex> wait(sleep);
        more.wait_for(wait, std::chrono::milliseconds(busy ? 100 : 1000), [&] { return asked; });
        asked = false;
    }
}

std::string Engine::state() {
    std::lock_guard<std::recursive_mutex> guard(lock);
    const auto n = app.now();
    auto j = core::Json::object();
    j.set("title", n.title).set("author", n.author).set("released", n.released).set("format", n.format).set("trouble", n.trouble).set("length", n.length).set("position", n.position);
    j.set("song", n.song).set("songs", n.songs).set("any", n.any).set("playing", n.playing).set("loading", n.loading).set("next", n.next).set("previous", n.previous).set("repeat", int(n.repeat));
    return j.dump();
}

// --- called from Bridge.java. Text goes as UTF-8, because Java's own is a little different. ----------------

extern "C" {
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* machine, void*) {
    vm = machine;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    if (jclass c = env->FindClass("io/github/porcupin26/chipplayer/Bridge")) bridge = static_cast<jclass>(env->NewGlobalRef(c)); // threads of ours could not find it
    return JNI_VERSION_1_6;
}
JNIEXPORT void JNICALL Java_io_github_porcupin26_chipplayer_Bridge_start(JNIEnv* env, jclass, jbyteArray home) { Engine::start(textOf(env, home)); }
JNIEXPORT void JNICALL Java_io_github_porcupin26_chipplayer_Bridge_render(JNIEnv* env, jclass, jfloatArray to, jint frames) {
    thread_local std::vector<float> buffer;
    buffer.resize(size_t(frames) * 2);
    engine->player.render(buffer.data(), frames);
    env->SetFloatArrayRegion(to, 0, frames * 2, buffer.data());
}
JNIEXPORT jbyteArray JNICALL Java_io_github_porcupin26_chipplayer_Bridge_state(JNIEnv* env, jclass) { return bytesOf(env, engine->state()); }
JNIEXPORT jintArray JNICALL Java_io_github_porcupin26_chipplayer_Bridge_cover(JNIEnv* env, jclass, jint size) {
    std::vector<jint> pixels;
    {
        std::lock_guard<std::recursive_mutex> guard(engine->lock);
        const auto c = engine->app.cover(size);
        for (size_t i = 0; i < size_t(size) * size_t(size); ++i) pixels.push_back(jint(0xff000000u | c.pixels()[i]));
    }
    auto a = env->NewIntArray(jsize(pixels.size()));
    if (a) env->SetIntArrayRegion(a, 0, jsize(pixels.size()), pixels.data());
    return a;
}
// May take as long as a server does.
JNIEXPORT jbyteArray JNICALL Java_io_github_porcupin26_chipplayer_Bridge_children(JNIEnv* env, jclass, jbyteArray id) {
    std::vector<ui::Remote::Node> nodes;
    std::string error;
    engine->remote.children(textOf(env, id), nodes, error);
    auto all = core::Json::array();
    for (const auto& n : nodes) all.items.push_back(core::Json::object().set("id", n.id).set("title", n.title).set("detail", n.detail).set("folder", n.folder));
    return bytesOf(env, all.dump());
}
// The error, or nothing. The first three may take as long as a server does.
JNIEXPORT jbyteArray JNICALL Java_io_github_porcupin26_chipplayer_Bridge_command(JNIEnv* env, jclass, jbyteArray what, jbyteArray text, jdouble number) {
    const auto name = textOf(env, what), more = textOf(env, text);
    std::string error;
    if (name == "id") engine->remote.play(more, error);
    else if (name == "words") engine->remote.playWords(more, error);
    else if (name == "play") engine->remote.resume(error);
    else {
        std::lock_guard<std::recursive_mutex> guard(engine->lock);
        auto& app = engine->app;
        if (name == "pause") app.play(false);
        else if (name == "skip") app.skip(int(number));
        else if (name == "seek") app.seek(number);
        else if (name == "song") app.otherSong(int(number));
        else if (name == "repeat") app.setRepeat(number == 1 ? ui::App::Repeat::Tune : number == 2 ? ui::App::Repeat::Song : ui::App::Repeat::Off);
    }
    engine->wake();
    return bytesOf(env, error);
}
}
