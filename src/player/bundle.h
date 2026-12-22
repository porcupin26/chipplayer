// The tunes that come with the player, built in by cmake/embed-files.cmake. tunes/index.tsv describes them.
#pragma once
#include "player/song.h"

namespace player {
struct BundledTune {
    std::string file, folder, title, author, companion;
    int song = 0;
    std::vector<double> lengths;
};
const std::vector<BundledTune>& bundledTunes();
std::shared_ptr<const Source> openBundled(size_t index);
}
