#include "game/machine.h"
#include "../../third_party/libretro/libretro.h"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#ifdef __EMSCRIPTEN__                            // one emulator is linked in
#elif defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace game {
namespace {
Machine* self = nullptr;
std::map<std::string, std::string> options;     // what the emulator offers, each with its usual value
struct Core {
    void (*init)(); void (*deinit)(); void (*run)(); void (*unload)();
    void (*info)(retro_system_info*); void (*av)(retro_system_av_info*);
    bool (*load)(const retro_game_info*);
    void (*port)(unsigned, unsigned);
    void (*environment)(retro_environment_t); void (*video)(retro_video_refresh_t); void (*sample)(retro_audio_sample_t);
    void (*batch)(retro_audio_sample_batch_t); void (*poll)(retro_input_poll_t); void (*state)(retro_input_state_t);
} api;
retro_keyboard_event_t typed = nullptr;
retro_disk_control_ext_callback drive{};         // empty when the emulator has none
std::map<std::string, std::string> wished;

#ifdef __EMSCRIPTEN__
template <class F> bool find(void*, const char* name, F& f) {
    const std::pair<const char*, void*> all[] = {
#define HAS(x) {#x, reinterpret_cast<void*>(x)}
        HAS(retro_init), HAS(retro_deinit), HAS(retro_run), HAS(retro_unload_game), HAS(retro_get_system_info), HAS(retro_get_system_av_info), HAS(retro_load_game),
        HAS(retro_set_controller_port_device), HAS(retro_set_environment), HAS(retro_set_video_refresh), HAS(retro_set_audio_sample), HAS(retro_set_audio_sample_batch),
        HAS(retro_set_input_poll), HAS(retro_set_input_state)};
#undef HAS
    for (const auto& a : all) if (!std::strcmp(a.first, name)) { f = reinterpret_cast<F>(a.second); return true; }
    return false;
}
void* openLibrary(const std::filesystem::path&) { return &api; }
void closeLibrary(void*) {}
#else
void* openLibrary(const std::filesystem::path& p) {
#ifdef _WIN32
    return reinterpret_cast<void*>(LoadLibraryW(p.c_str()));
#else
    return dlopen(p.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}
void closeLibrary(void* l) {
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(l));
#else
    dlclose(l);
#endif
}
template <class F> bool find(void* l, const char* name, F& f) {
#ifdef _WIN32
    f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(l), name)));
#else
    f = reinterpret_cast<F>(dlsym(l, name));
#endif
    return f != nullptr;
}
#endif
}

struct Machine::Hooks {
    static void RETRO_CALLCONV log(retro_log_level, const char*, ...) {}
    static bool RETRO_CALLCONV environment(unsigned what, void* data) {
        switch (what) {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: self->format = *static_cast<const retro_pixel_format*>(data); return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE: *static_cast<bool*>(data) = true; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char**>(data) = self->systemFolder.c_str(); return true;
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback*>(data)->log = log; return true;
        case RETRO_ENVIRONMENT_SET_VARIABLES:   // "What it is; usual|other|..."
            for (auto* v = static_cast<const retro_variable*>(data); v && v->key; ++v) {
                const std::string s = v->value ? v->value : "";
                const auto from = s.find("; ");
                if (from != std::string::npos) options[v->key] = s.substr(from + 2, s.find('|', from) - from - 2);
            }
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto* v = static_cast<retro_variable*>(data);
            const auto it = options.find(v->key ? v->key : "");
            if (const auto w = wished.find(v->key ? v->key : ""); w != wished.end()) { v->value = w->second.c_str(); return true; }
            v->value = it == options.end() ? nullptr : it->second.c_str();
            return v->value != nullptr;
        }
        case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION: *static_cast<unsigned*>(data) = 1; return true;
        case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE: drive = {}; if (data) std::memcpy(static_cast<void*>(&drive), data, sizeof(retro_disk_control_callback)); return true; // the longer one begins like it
        case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE: drive = data ? *static_cast<const retro_disk_control_ext_callback*>(data) : retro_disk_control_ext_callback{}; return true;
        case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK: typed = static_cast<const retro_keyboard_callback*>(data)->callback; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(data) = false; return true;
        case RETRO_ENVIRONMENT_SET_GEOMETRY: self->shape(static_cast<const retro_game_geometry*>(data)); return true;
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
            const auto* a = static_cast<const retro_system_av_info*>(data);
            self->shape(&a->geometry);
            std::lock_guard<std::mutex> guard(self->lock);
            if (a->timing.fps > 1) self->rate = a->timing.fps;
            if (a->timing.sample_rate > 1) self->soundIn = a->timing.sample_rate;
            return true;
        }
        default: return false;
        }
    }
    static void RETRO_CALLCONV video(const void* data, unsigned w, unsigned h, size_t pitch) {
        if (!data || data == RETRO_HW_FRAME_BUFFER_VALID || !w || !h) return;
        std::lock_guard<std::mutex> guard(self->lock);
        auto& p = self->latest;
        p.w = int(w); p.h = int(h); ++p.count;
        p.pixels.resize(size_t(w) * h);
        for (unsigned y = 0; y < h; ++y) {
            const auto* row = static_cast<const uint8_t*>(data) + y * pitch;
            uint32_t* to = p.pixels.data() + size_t(y) * w;
            if (self->format == RETRO_PIXEL_FORMAT_XRGB8888) { std::memcpy(to, row, size_t(w) * 4); for (unsigned x = 0; x < w; ++x) to[x] &= 0xffffff; continue; }
            const auto* in = reinterpret_cast<const uint16_t*>(row);
            if (self->format == RETRO_PIXEL_FORMAT_RGB565) for (unsigned x = 0; x < w; ++x) { const uint32_t c = in[x], r = c >> 11, g = c >> 5 & 63, b = c & 31; to[x] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
            else for (unsigned x = 0; x < w; ++x) { const uint32_t c = in[x], r = c >> 10 & 31, g = c >> 5 & 31, b = c & 31; to[x] = (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }
        }
    }
    static void RETRO_CALLCONV sample(int16_t l, int16_t r) { const int16_t s[2]{l, r}; self->sound(s, 1); }
    static size_t RETRO_CALLCONV batch(const int16_t* s, size_t n) { self->sound(s, n); return n; }
    static void RETRO_CALLCONV poll() {
        std::vector<Press> now;
        {
            std::lock_guard<std::mutex> guard(self->lock);
            now.swap(self->presses);
            const auto part = [](double& all) { const int n = int(std::clamp(all, -60., 60.)); all -= n; return n; }; // more would be taken for the other way
            self->movedX = part(self->mouseX);
            self->movedY = part(self->mouseY);
            if (self->tapped > 0) --self->tapped;
        }
        if (typed) for (const auto& p : now) typed(p.down, p.code, p.character, 0);
    }
    static int16_t RETRO_CALLCONV state(unsigned port, unsigned device, unsigned, unsigned id) {
        if (device == RETRO_DEVICE_MOUSE && port == 0) {
            switch (id) {
            case RETRO_DEVICE_ID_MOUSE_X: return int16_t(self->movedX);
            case RETRO_DEVICE_ID_MOUSE_Y: return int16_t(self->movedY);
            case RETRO_DEVICE_ID_MOUSE_LEFT: return (self->buttons & 1) || self->tapped > 0;
            case RETRO_DEVICE_ID_MOUSE_RIGHT: return (self->buttons & 2) != 0;
            default: return 0;
            }
        }
        if (device == RETRO_DEVICE_KEYBOARD) return id < self->keys.size() && self->keys[id];
        return port < 2 && device == RETRO_DEVICE_JOYPAD && id < 16 ? int16_t(self->pads[port] >> id & 1) : int16_t(0);
    }
};

void Machine::shape(const retro_game_geometry* g) {
    std::lock_guard<std::mutex> guard(lock);
    latest.aspect = g->aspect_ratio > .1f ? g->aspect_ratio : g->base_height ? double(g->base_width) / g->base_height : 4 / 3.;
}

bool Machine::load(const std::filesystem::path& where, const std::filesystem::path& file, const std::filesystem::path& system, double sampleRate, const std::map<std::string, std::string>& wishes) {
    stop();
    if (self) { trouble = "Another game is running"; return false; }
    trouble.clear();
    options.clear();
    wished = wishes;
    drive = {};
    diskCount = inside = changing = 0;
    wanted = -1;
    api = {};
    typed = nullptr;
    presses.clear();
    latest = {};
    library = openLibrary(where);
    if (!library) { trouble = "The emulator could not be loaded"; return false; }
    if (!find(library, "retro_init", api.init) || !find(library, "retro_deinit", api.deinit) || !find(library, "retro_run", api.run) || !find(library, "retro_unload_game", api.unload) ||
        !find(library, "retro_get_system_info", api.info) || !find(library, "retro_get_system_av_info", api.av) || !find(library, "retro_load_game", api.load) ||
        !find(library, "retro_set_controller_port_device", api.port) || !find(library, "retro_set_environment", api.environment) || !find(library, "retro_set_video_refresh", api.video) ||
        !find(library, "retro_set_audio_sample", api.sample) || !find(library, "retro_set_audio_sample_batch", api.batch) || !find(library, "retro_set_input_poll", api.poll) ||
        !find(library, "retro_set_input_state", api.state)) { trouble = "That is no emulator"; closeLibrary(library); library = nullptr; return false; }
    self = this;
    systemFolder = system.string();
    soundOut = sampleRate;
    format = RETRO_PIXEL_FORMAT_0RGB1555;
    retro_system_info about{};
    api.info(&about);
    name = std::string(about.library_name ? about.library_name : "") + " " + (about.library_version ? about.library_version : "");
    api.environment(Hooks::environment);
    api.video(Hooks::video); api.sample(Hooks::sample); api.batch(Hooks::batch); api.poll(Hooks::poll); api.state(Hooks::state);
    api.init();
    const std::string path = std::filesystem::absolute(file).string(); // a list of disks is not read otherwise
    retro_game_info g{path.c_str(), nullptr, 0, nullptr};
    if (!about.need_fullpath) {
        std::ifstream f(file, std::ios::binary);
        rom.assign(std::istreambuf_iterator<char>(f), {});
        g.data = rom.data();
        g.size = rom.size();
    }
    if (!api.load(&g)) {
        trouble = "The emulator does not take this game";
        api.deinit(); closeLibrary(library); library = nullptr; self = nullptr;
        return false;
    }
    retro_system_av_info av{};
    api.av(&av);
    if (av.timing.fps > 1) rate = av.timing.fps;
    if (av.timing.sample_rate > 1) soundIn = av.timing.sample_rate;
    shape(&av.geometry);
    api.port(0, RETRO_DEVICE_JOYPAD);
    api.port(1, RETRO_DEVICE_JOYPAD);
    ring.assign(size_t(soundOut) * 2, 0);        // a second
    readAt = stored = 0;
    phase = 0;
    missed = 0;
    if (drive.get_num_images && drive.set_image_index && drive.set_eject_state && drive.get_image_index) { diskCount = int(drive.get_num_images()); inside = int(drive.get_image_index()); }
    paused = fast = false;
    loaded = true;
    return true;
}

void Machine::key(unsigned code, bool down, uint32_t character) {
    if (code >= keys.size() || keys[code] == down) return;
    keys[code] = down;
    std::lock_guard<std::mutex> guard(lock);
    presses.push_back({code, down, character});
}
void Machine::releaseAll() {
    for (auto& p : pads) p = 0;
    buttons = tapped = 0;
    for (unsigned i = 0; i < keys.size(); ++i) key(i, false);
}

// One picture further, and what has to happen between two of them
void Machine::turn() {
    if (changing > 0 && --changing == 0) {
        if (const int n = wanted.exchange(-1); n >= 0 && drive.set_image_index(unsigned(n))) inside = n;
        drive.set_eject_state(false);
    } else if (!changing && wanted >= 0) {
        if (wanted == inside) wanted = -1;
        else { drive.set_eject_state(true); changing = 50; }
    }
    api.run();
}
void Machine::frame() { turn(); }

void Machine::start() {
    quit = false;
    worker = std::thread([this] {
        const size_t enough = size_t(soundOut * .05); // 50 ms ahead: less crackles, more is felt
        while (!quit) {
            bool wait = paused;
            if (!wait && !fast) { std::lock_guard<std::mutex> guard(lock); wait = stored >= enough; }
            if (wait) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            else turn();
        }
    });
}

void Machine::stop() {
    quit = true;
    if (worker.joinable()) worker.join();
    if (!loaded) return;
    loaded = false;
    api.unload();
    api.deinit();
    closeLibrary(library);
    library = nullptr;
    self = nullptr;
    releaseAll();
}

void Machine::sound(const int16_t* s, size_t frames) {
    if (fast) return;
    std::lock_guard<std::mutex> guard(lock);
    const size_t room = ring.size() / 2;
    const double step = soundIn / soundOut;
    for (size_t i = 0; i < frames; ++i) {        // straight lines between the samples are enough for research
        const float now[2]{s[2 * i] / 32768.f, s[2 * i + 1] / 32768.f};
        for (; phase < 1; phase += step) {
            if (stored >= room) { phase += step; break; }
            const size_t at = (readAt + stored++) % room;
            for (size_t c = 0; c < 2; ++c) ring[2 * at + c] = before[c] + (now[c] - before[c]) * float(phase);
        }
        phase = std::max(0., phase - 1);
        before[0] = now[0]; before[1] = now[1];
    }
}

void Machine::render(float* out, int frames) {
    std::lock_guard<std::mutex> guard(lock);
    const size_t room = ring.size() / 2, n = paused || !room ? 0 : std::min(size_t(frames), stored);
    for (size_t i = 0; i < n; ++i) { const size_t at = (readAt + i) % room; out[2 * i] = ring[2 * at]; out[2 * i + 1] = ring[2 * at + 1]; }
    if (room) readAt = (readAt + n) % room;
    stored -= n;
    std::fill(out + 2 * n, out + 2 * size_t(frames), 0.f);
    if (n < size_t(frames) && !paused && !fast && latest.count > 30) ++missed;
}

bool Machine::picture(Picture& p) const {
    std::lock_guard<std::mutex> guard(lock);
    if (p.count == latest.count) return false;
    p = latest;
    return true;
}
}
