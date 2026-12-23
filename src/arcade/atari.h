// Tunes of the Atari ST: .ym files, which are lists of what was written to the sound chip, and .sndh files, which are programs.
// And those of its forebears with 8 bits: .sap files, which are programs too, and the files of several trackers.
#pragma once
#include "arcade/vgm.h"
#include "core/progress.h"
#include <functional>

namespace ar {
struct AtariOptions {
    int song = 0;                               // from 1; 0 is the tune's own choice
    double seconds = 0;                         // run only this much; 0 runs all of it
    std::function<double(int)> run;             // how long to play a song that does not say
    std::function<double(int)> known;           // how long somebody says it is; 0 when nobody does
};
bool isAtari(const std::vector<uint8_t>&);      // packed or not
std::string readAtari(const std::vector<uint8_t>&, const AtariOptions&, Recording&, core::Progress* = nullptr);

bool isSap(const std::vector<uint8_t>&, const std::string& name);
std::string readSap(const std::vector<uint8_t>&, const std::string& name, const AtariOptions&, Recording&, core::Progress* = nullptr);

// Both return nothing when the data is damaged.
std::vector<uint8_t> unpackIce(const std::vector<uint8_t>&);
std::vector<uint8_t> unpackLha(const std::vector<uint8_t>&); // the first file in the archive
}
