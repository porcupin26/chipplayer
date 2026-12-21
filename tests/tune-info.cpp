// Runs files through the engine: tune-info [--song N] [--wav out.wav] file...
#include "core/files.h"
#include "player/player.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>

int main(int argc, char** argv) {
    int song = 0, bad = 0;
    const char* wav = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--song") && i + 1 < argc) { song = std::atoi(argv[++i]); continue; }
        if (!std::strcmp(argv[i], "--wav") && i + 1 < argc) { wav = argv[++i]; continue; }
        const auto path = std::filesystem::absolute(core::pathFromUtf8(argv[i]));
        auto s = std::make_shared<player::Source>();
        s->name = core::toUtf8(path.filename());
        s->folder = path.parent_path();
        s->data = core::readFile(path, 32 << 20);
        player::Player p;
        p.prepare(48000);
        const auto clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        const double t0 = clock();
        double first = 0;
        p.open(s, song);
        std::string error;
        while (error.empty()) {
            if (p.poll()) { error = p.takeError(); if (!first) first = clock() - t0; }
            if (p.current() && p.current()->complete) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const double whole = clock() - t0;
        if (!error.empty()) { std::printf("%-34s FAILED: %s\n", s->name.c_str(), error.c_str()); ++bad; continue; }
        const auto& c = *p.current();
        std::vector<float> out(2 * 48000 * 20);
        const double t1 = clock();
        for (int at = 0; at < 48000 * 20; at += 480) p.render(&out[size_t(2 * at)], 480);
        const double t2 = clock();
        double sum = 0;
        for (float v : out) sum += v * v;
        size_t notes = 0;
        for (const auto& ch : c.channels) notes += ch.notes.size();
        p.seek(c.length / 2);
        const double t3 = clock();
        std::printf("%-34s %-28.28s %-22.22s song %d/%d %5.1f Hz %6.1f s%s %2zu ch %6zu notes  rms %.3f  first %.2f s, all %.2f s, cpu %.1f%%, seek %.0f ms\n", s->name.c_str(), c.title.c_str(), c.format.c_str(),
                    c.song, c.songs, c.rate, c.length, c.ended ? " end" : "    ", c.channels.size(), notes, std::sqrt(sum / double(out.size())), first, whole, (t2 - t1) / .2, (t3 - t2) * 1000);
        if (sum == 0) ++bad;
        if (wav) {
            std::ofstream f(wav, std::ios::binary);
            const auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
            const uint32_t bytes = uint32_t(out.size() * 4);
            f << "RIFF"; u32(36 + bytes); f << "WAVEfmt "; u32(16); u32(3 | 2 << 16); u32(48000); u32(48000 * 8); u32(8 | 32 << 16); f << "data"; u32(bytes);
            f.write(reinterpret_cast<const char*>(out.data()), bytes);
        }
    }
    return bad != 0;
}
