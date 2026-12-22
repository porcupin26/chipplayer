// Every bundled tune has to load and to have notes in its first seconds.
#include "check.h"
#include "player/bundle.h"
#include <atomic>
#include <cmath>
#include <thread>

int main() {
    const auto& tunes = player::bundledTunes();
    std::printf("%zu tunes\n", tunes.size());
    std::atomic<size_t> next{0};
    std::atomic<int> bad{0};
    std::vector<std::thread> workers;
    for (unsigned i = 0; i < std::min(8u, std::max(1u, std::thread::hardware_concurrency())); ++i)
        workers.emplace_back([&] {
            for (size_t k; (k = next++) < tunes.size();) {
                const auto source = player::openBundled(k);
                player::LoadOptions o;
                o.song = source->song;
                o.seconds = 15;
                player::Song s;
                const auto error = player::loadSong(*source, o, s);
                size_t notes = 0;
                for (const auto& c : s.channels) notes += c.notes.size();
                const bool named = !tunes[k].title.empty() && !tunes[k].author.empty(), sized = tunes[k].folder != "c64" || int(tunes[k].lengths.size()) == s.songs;
                if (error.empty() && notes > 1 && named && sized) continue;
                std::printf("%s: %s, %zu notes, %d songs, %zu lengths\n", tunes[k].file.c_str(), error.c_str(), notes, s.songs, tunes[k].lengths.size());
                ++bad;
            }
        });
    for (auto& w : workers) w.join();
    CHECK(bad == 0);

    // Its end comes after more than ten minutes, and has to be found all the same.
    bool found = false;
    for (size_t k = 0; k < tunes.size(); ++k) {
        if (tunes[k].file.find("klisje") == std::string::npos) continue;
        found = true;
        player::Song s;
        CHECK(player::loadSong(*player::openBundled(k), {}, s).empty());
        CHECK(s.ended && s.complete && std::abs(s.length - 637.6) < 1);
    }
    CHECK(found);
    return failures != 0;
}
