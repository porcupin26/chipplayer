// VGM files: what a game wrote to its sound chips, and when. Arcade machines above all.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ar {

constexpr double tickRate = 44100;      // VGM's own unit of time
constexpr int opmVoices = 8, maxOpms = 2;

struct Write { uint32_t time; uint8_t chip, reg, value; };

struct Recording {
    std::string title, game, system, author, date, by; // UTF-8; empty when the file does not say
    double clock = 0;                   // of the YM2151
    int opms = 0;                       // how many of them
    std::vector<Write> writes;          // in the order of time, with the loop played twice and once more for the fade
    uint32_t length = 0;                // ticks, to the end of the second time round
    uint32_t end = 0;                   // ticks that can be played
    bool loops = false;
    double gain = 1;                    // games differ a lot in how loud they are
    std::vector<std::string> silent;    // chips in the file that are not emulated
};

bool isVgm(const std::vector<uint8_t>&);
// Takes an unpacked file. Returns a message when it cannot be played.
std::string readVgm(const std::vector<uint8_t>&, Recording&);
}
