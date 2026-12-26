// The app inside a web page. packaging/tizen/app.js is the page for Samsung's TVs, packaging/web/player.js the one for
// browsers: they show the pictures, play the sound, and pass on what is pressed.
#include "net/http.h"
#include "ui/app.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <emscripten.h>
#include <thread>
#include <vector>

EM_JS(void, page_typing, (int on, const char* text, int secret, double x, double y, double w, double h), { Module.page.typing(on, UTF8ToString(text), secret, x, y, w, h); });
EM_JS(void, page_keep, (const char* settings), { Module.page.keep(UTF8ToString(settings)); });
EM_JS(void, page_place, (const char* place), { if (Module.page.place) Module.page.place(UTF8ToString(place)); });
EM_JS(char*, page_placed, (), { var s = Module.page.placed ? Module.page.placed() : "", n = lengthBytesUTF8(s) + 1, p = _malloc(n); stringToUTF8(s, p, n); return p; });
EM_JS(void, page_keep_mine, (const char* list), { if (Module.page.keepMine) Module.page.keepMine(UTF8ToString(list)); });
EM_JS(char*, page_kept_mine, (), { var s = Module.page.keptMine ? Module.page.keptMine() : "", n = lengthBytesUTF8(s) + 1, p = _malloc(n); stringToUTF8(s, p, n); return p; });
EM_JS(void, page_playing, (int on, const char* title, const char* file), { if (Module.page.playing) Module.page.playing(on, UTF8ToString(title), UTF8ToString(file)); });
EM_JS(void, page_accept, (), { if (Module.page.accept) Module.page.accept(); });
EM_JS(void, page_open_files, (), { if (Module.page.openFiles) Module.page.openFiles(); });
EM_JS(void, page_about, (), { if (Module.page.about) Module.page.about(); });
EM_JS(void, page_discussions, (), { if (Module.page.discussions) Module.page.discussions(); });
EM_JS(void, page_report, (), { if (Module.page.report) Module.page.report(); });
EM_JS(char*, page_kept, (), { var s = Module.page.kept(), n = lengthBytesUTF8(s) + 1, p = _malloc(n); stringToUTF8(s, p, n); return p; });

namespace {
constexpr int ringSize = 1 << 14;    // frames; a power of two
// The sound card's side reads this from JavaScript: written, read, and then the samples, left and right in turn.
struct Ring { std::atomic<uint32_t> written{0}, read{0}; float samples[2 * ringSize]; } ring;
const std::filesystem::path settingsFile = "/settings.json", mineFile = "/settings-mine.json", library = "/tunes";
enum Kind { Television, Desk, Touch };

player::Player* tunes = nullptr;

struct Page final : ui::Platform {
    ui::App* app = nullptr;
    int kind = Television;
    std::vector<std::filesystem::path> added;
    bool television() const override { return kind == Television; }
    bool hasAbout() const override { return kind != Television; }
    void about() override { page_about(); }
    void reportAbuse() override { page_report(); }
    bool hasDiscussions() const override { return kind != Television; }
    void discussions() override { page_discussions(); }
    void openFiles() override { page_open_files(); }
    void typing(bool on, ui::Rect r, Text text) override { page_typing(on, app && on ? app->text().c_str() : "", text == Text::Secret, r.x, r.y, r.w, r.h); }
    std::string clipboard() override { return {}; }
    void playing(bool on, const std::string& title) override { page_playing(on, title.c_str(), tunes && tunes->source() ? tunes->source()->name.c_str() : ""); }
};
Page page;
std::string saved, savedMine;           // what the page keeps already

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
EMSCRIPTEN_KEEPALIVE void* app_start(int width, int height, double scale, double rate, int ahead, int kind) {
    page.kind = kind;
    net::runsOn(kind == Television ? "Samsung TV" : "Web");
    char* kept = page_kept();
    saved = kept;
    std::free(kept);
    if (!saved.empty()) core::writeFile(settingsFile, saved.data(), saved.size());
    kept = page_kept_mine();
    savedMine = kept;
    std::free(kept);
    if (!savedMine.empty()) core::writeFile(mineFile, savedMine.data(), savedMine.size());
    tunes = new player::Player;
    tunes->prepare(rate);
    page.app = new ui::App(page, *tunes, settingsFile, kind == Television ? std::filesystem::path() : library, kind == Touch);
    if (kind != Television) page.app->show(ui::App::Tab::Server);
    char* placed = page_placed();
    page.app->returnTo(placed);
    std::free(placed);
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
// See game.js: a button beside those of the player, and the room for a game in pixels of the canvas.
EMSCRIPTEN_KEEPALIVE void app_offer(const char* label) { if (*label) page.app->offer(label, page_accept); else page.app->offer(""); }
EMSCRIPTEN_KEEPALIVE double app_stage(int what) { const auto r = page.app->stage(); return (what == 0 ? r.x : what == 1 ? r.y : what == 2 ? r.w : r.h) * page.app->scale(); }
EMSCRIPTEN_KEEPALIVE void app_seek(double by) { tunes->seek(tunes->position() + by); }
EMSCRIPTEN_KEEPALIVE void app_text(const char* text, int done) {
    page.app->fill(text);
    if (done) page.app->key(ui::Key::Enter);
    else page.app->key(ui::Key::Escape);
}

// For browsers
EMSCRIPTEN_KEEPALIVE void app_resize(int width, int height, double scale) { page.app->resize(width, height, scale); }
EMSCRIPTEN_KEEPALIVE void app_tick(double now) { page.app->tick(now); } // when nobody looks, so that the next tune follows
EMSCRIPTEN_KEEPALIVE void app_pointer(int what, double x, double y) {
    if (what == 0) page.app->mouseDown(x, y);
    else if (what == 1) page.app->mouseMove(x, y);
    else page.app->mouseUp();
}
EMSCRIPTEN_KEEPALIVE void app_wheel(double x, double y, double notches) { page.app->wheel(x, y, notches); }
EMSCRIPTEN_KEEPALIVE void app_press(int key) { page.app->key(ui::Key(key)); }
EMSCRIPTEN_KEEPALIVE int app_wants_text() { return page.app->wantsText(); }
EMSCRIPTEN_KEEPALIVE void app_type(const char* text) { page.app->type(text); }
EMSCRIPTEN_KEEPALIVE void app_add(const char* name, const void* data, int size) {
    const auto path = library / core::pathFromUtf8(core::safeFileName(name));
    if (size > 0 && size <= 32 << 20 && core::writeFile(path, data, size_t(size))) page.added.push_back(path);
}
EMSCRIPTEN_KEEPALIVE void app_open_added() {
    if (page.added.empty()) page.app->say("The files could not be read");
    else page.app->open(page.added);
    page.added.clear();
}

EMSCRIPTEN_KEEPALIVE void app_save() {
    page.app->save();
    page_place(page.app->place().c_str());
    const auto data = core::readFile(settingsFile, 1 << 20);
    const std::string now(data.begin(), data.end());
    if (now != saved) page_keep((saved = now).c_str());
    const auto mine = core::readFile(mineFile, 4 << 20);
    if (const std::string list(mine.begin(), mine.end()); list != savedMine) page_keep_mine((savedMine = list).c_str());
}
}

int main() { return 0; }
