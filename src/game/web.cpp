// Experimental: one emulator as a file of its own for web pages, see packaging/web/game.js. The page asks for a picture at a time.
#include "game/machine.h"
#include <emscripten.h>
#include <vector>
namespace {
game::Machine machine;
game::Machine::Picture picture;
std::vector<uint32_t> shown;
std::vector<float> samples;
}
extern "C" {
__attribute__((weak)) void retro_sleep(unsigned) {}  // VICE would like to, but a page must not
EMSCRIPTEN_KEEPALIVE int game_load(const char* path, double rate) { return machine.load("", path, "/", rate); }
EMSCRIPTEN_KEEPALIVE const char* game_error() { return machine.error().c_str(); }
EMSCRIPTEN_KEEPALIVE double game_fps() { return machine.fps(); }
EMSCRIPTEN_KEEPALIVE void game_run() { machine.frame(); }
EMSCRIPTEN_KEEPALIVE const void* game_picture() {   // as a page's canvas wants it: red, green, blue, 255
    if (!machine.picture(picture)) return nullptr;
    shown.resize(picture.pixels.size());
    for (size_t i = 0; i < shown.size(); ++i) { const uint32_t c = picture.pixels[i]; shown[i] = 0xff000000u | (c & 0xff) << 16 | (c & 0xff00) | c >> 16; }
    return shown.data();
}
EMSCRIPTEN_KEEPALIVE int game_width() { return picture.w; }
EMSCRIPTEN_KEEPALIVE int game_height() { return picture.h; }
EMSCRIPTEN_KEEPALIVE double game_aspect() { return picture.aspect; }
EMSCRIPTEN_KEEPALIVE const float* game_sound(int frames) { samples.resize(2 * size_t(frames)); machine.render(samples.data(), frames); return samples.data(); }
EMSCRIPTEN_KEEPALIVE void game_pad(int button, int down, int player) { machine.hold(game::Pad(button), down, player); }
EMSCRIPTEN_KEEPALIVE void game_key(int code, int down, int character) { machine.key(unsigned(code), down, uint32_t(character)); }
EMSCRIPTEN_KEEPALIVE void game_stop() { machine.stop(); }
}
