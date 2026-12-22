// The app inside a web page, as Samsung's TVs run it. packaging/tizen/app.js shows the pictures, plays the sound and
// hears the remote control.
#include "ui/app.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <emscripten.h>
#include <thread>

EM_JS(void, page_typing, (int on, const char* text, int secret, double x, double y, double w, double h), { Module.page.typing(on, UTF8ToString(text), secret, x, y, w, h); });
EM_JS(void, page_keep, (const char* settings), { Module.page.keep(UTF8ToString(settings)); });
EM_JS(char*, page_kept, (), { var s = Module.page.kept(), n = lengthBytesUTF8(s) + 1, p = _malloc(n); stringToUTF8(s, p, n); return p; });

namespace {
constexpr int ringSize = 1 << 14;    // frames; a power of two
// The sound card's side reads this from JavaScript: written, read, and then the samples, left and right in turn.
struct Ring { std::atomic<uint32_t> written{0}, read{0}; float samples[2 * ringSize]; } ring;
const std::filesystem::path settingsFile = "/settings.json";

struct Page final : ui::Platform {
    ui::App* app = nullptr;
    bool television() const override { return true; }
    void openFiles() override {}
    void typing(bool on, ui::Rect r, Text kind) override { page_typing(on, app && on ? app->text().c_str() : "", kind == Text::Secret, r.x, r.y, r.w, r.h); }
    std::string clipboard() override { return {}; }
    void playing(bool, const std::string&) override {}
};
Page page;
player::Player* tunes = nullptr;
std::string saved;

void sound(int ahead) {
    constexpr int block = 256;
    float buffer[2 * block];
    for (;;) {
        const uint32_t at = ring.written.load(std::memory_order_relaxed);
        if (int(at - ring.read.load(std::memory_order_acquire)) > ahead) { std::this_thread::sleep_for(std::chrono::milliseconds(4)); continue; }
        tunes->render(buffer, block);
        for (int i = 0; i < 2 * block; ++i) ring.samples[(2 * at + uint32_t(i)) % (2 * ringSize)] = buffer[i];
        ring.written.store(at + block, std::memory_order_release);
    }
}
}

extern "C" {
EMSCRIPTEN_KEEPALIVE void* app_start(int width, int height, double scale, double rate, int ahead) {
    char* kept = page_kept();
    saved = kept;
    std::free(kept);
    if (!saved.empty()) core::writeFile(settingsFile, saved.data(), saved.size());
    tunes = new player::Player;
    tunes->prepare(rate);
    page.app = new ui::App(page, *tunes, settingsFile);
    page.app->resize(width, height, scale);
    std::thread(sound, ahead).detach();
    return &ring;
}
// The picture, or null when nothing has changed
EMSCRIPTEN_KEEPALIVE const void* app_frame(double now) {
    if (!page.app->tick(now)) return nullptr;
    return page.app->paint().pixels();
}
// See ui::Key. The answer to a press of Return is whether there was anything to return from.
EMSCRIPTEN_KEEPALIVE int app_key(int key) {
    if (key < 0) return page.app->back();
    page.app->remote(ui::Key(key));
    return 1;
}
EMSCRIPTEN_KEEPALIVE void app_play(int on) { if (tunes->playing() != bool(on)) page.app->remote(ui::Key::Space); }
EMSCRIPTEN_KEEPALIVE void app_seek(double by) { tunes->seek(tunes->position() + by); }
EMSCRIPTEN_KEEPALIVE void app_text(const char* text, int done) {
    page.app->fill(text);
    if (done) page.app->key(ui::Key::Enter);
    else page.app->key(ui::Key::Escape);
}
EMSCRIPTEN_KEEPALIVE void app_save() {
    page.app->save();
    const auto data = core::readFile(settingsFile, 1 << 20);
    const std::string now(data.begin(), data.end());
    if (now != saved) page_keep((saved = now).c_str());
}
}

int main() { return 0; }
