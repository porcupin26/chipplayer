// Experimental: try-game <core> <game> <system folder> <seconds> <out.ppm> [press start at second n] - runs it as fast as it goes and says how fast that was.
#include "game/machine.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    if (argc < 6) return 2;
    game::Machine m;
    const auto t0 = std::chrono::steady_clock::now();
    if (!m.load(argv[1], argv[2], argv[3], 48000)) { std::printf("FAILED %s\n", m.error().c_str()); return 1; }
    const double loading = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const int frames = int(std::atof(argv[4]) * m.fps()), press = argc > 6 ? int(std::atof(argv[6]) * m.fps()) : -1;
    std::vector<double> took;
    std::vector<float> s(2 * 48000);
    double energy = 0; size_t heard = 0;
    for (int i = 0; i < frames; ++i) {
        for (const auto p : {game::Start, game::B, game::A}) m.hold(p, press >= 0 && i >= press && (i - press) % 60 < 6);
        const auto a = std::chrono::steady_clock::now();
        m.frame();
        took.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
        const int n = int(48000 / m.fps());
        m.render(s.data(), n);
        for (int k = 0; k < 2 * n; ++k) energy += s[size_t(k)] * s[size_t(k)];
        heard += size_t(n) * 2;
    }
    double sum = 0; for (double t : took) sum += t;
    std::sort(took.begin(), took.end());
    game::Machine::Picture p;
    if (m.picture(p)) {
        FILE* f = std::fopen(argv[5], "wb");
        std::fprintf(f, "P6\n%d %d\n255\n", p.w, p.h);
        for (auto c : p.pixels) { const unsigned char rgb[]{(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; std::fwrite(rgb, 1, 3, f); }
        std::fclose(f);
    }
    std::printf("%-26s load %.2fs  %dx%d aspect %.2f  %.2f Hz  frame %.2f ms (99%%: %.2f)  %.0fx real time  sound %.3f\n", m.core().c_str(), loading, p.w, p.h, p.aspect, m.fps(), sum / frames, took[size_t(frames * .99)], 1000 / m.fps() / (sum / frames), std::sqrt(energy / double(heard)));
}
