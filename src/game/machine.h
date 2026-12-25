// Runs a game in an emulator that speaks libretro. There can be one at a time, as libretro has no notion of more.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct retro_game_geometry;

namespace game {

enum Pad { B, Y, Select, Start, Up, Down, Left, Right, A, X, L, R };

class Machine {
public:
    ~Machine() { stop(); }
    // `system` is for the firmware some of them want. False: see error().
    bool load(const std::filesystem::path& core, const std::filesystem::path& file, const std::filesystem::path& system, double sampleRate,
              const std::map<std::string, std::string>& wishes = {}); // wishes: the emulator's own settings, where the usual ones will not do
    void start();                       // a thread of its own, which keeps pace with the sound that is taken
    void stop();
    void frame();                       // for the tests: one picture, on the caller's thread
    bool running() const { return loaded; }
    void hurry(bool on) { fast = on; }  // as fast as it goes, without sound: for loading
    bool hurries() const { return fast; }
    // The disks it was given as a list (.m3u). One that is put in takes a second, as the game has to see that the last one is out.
    int disks() const { return diskCount; }
    int disk() const { return wanted >= 0 ? int(wanted) : int(inside); }
    void insert(int n) { if (n >= 0 && n < diskCount) wanted = n; }
    void pause(bool on) { paused = on; }
    bool isPaused() const { return paused; }
    void hold(Pad p, bool down, int player = -1) {  // -1: both, as C64 games disagree about which joystick they want
        for (int i = 0; i < 2; ++i) if (player < 0 || player == i) { if (down) pads[size_t(i)] |= 1u << p; else pads[size_t(i)] &= ~(1u << p); }
    }
    void mouse(double dx, double dy) { std::lock_guard<std::mutex> guard(lock); mouseX += dx; mouseY += dy; } // in the game's own pixels
    void click(int button, bool down) { if (down) buttons |= 1 << button; else buttons &= ~(1 << button); } // 0 left, 1 right
    void tap() { tapped = 8; }          // a short click, on the left
    void key(unsigned code, bool down, uint32_t character = 0); // libretro's codes, which are ASCII where there is one
    void releaseAll();

    struct Picture { std::vector<uint32_t> pixels; int w = 0, h = 0; double aspect = 4 / 3.; unsigned count = 0; }; // 0x00RRGGBB
    bool picture(Picture&) const;       // false: the one given is still the latest
    void render(float* interleaved, int frames); // on the sound thread; silence where nothing is ready
    double fps() const { return rate; }
    unsigned gaps() const { return missed; }     // times the sound ran dry
    const std::string& error() const { return trouble; }
    const std::string& core() const { return name; }

    struct Hooks;                       // what the emulator calls
private:
    friend struct Hooks;
    void* library = nullptr;
    std::atomic<bool> loaded{false}, paused{false}, quit{false}, fast{false};
    std::array<std::atomic<uint32_t>, 2> pads{};
    std::array<std::atomic<bool>, 512> keys{};
    struct Press { unsigned code; bool down; uint32_t character; };
    std::vector<Press> presses;         // for emulators that want to be told
    double mouseX = 0, mouseY = 0;
    int movedX = 0, movedY = 0;         // in this picture
    std::atomic<int> buttons{0}, tapped{0};
    std::atomic<int> diskCount{0}, inside{0}, wanted{-1};
    int changing = 0;                   // pictures until the new disk goes in
    void turn();
    std::atomic<unsigned> missed{0};
    std::thread worker;
    std::string trouble, name, systemFolder;
    std::vector<uint8_t> rom;
    int format = 0;
    double rate = 60, soundIn = 48000, soundOut = 48000;
    mutable std::mutex lock;
    Picture latest;
    std::vector<float> ring;            // stereo, already at the rate of the sound card
    size_t readAt = 0, stored = 0;      // in frames
    double phase = 0;
    float before[2]{};
    void sound(const int16_t*, size_t frames);
    void shape(const retro_game_geometry*);
};
}
