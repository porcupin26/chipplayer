// VGM files: what a game wrote to its sound chips, and when. Arcade machines above all.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ar {

constexpr double tickRate = 44100;      // VGM's own unit of time
constexpr int opmVoices = 8, maxOpms = 2;

enum class Kind : uint8_t { Ym2151, SegaPcm, Upd7759, Okim6258, Okim6295, K054539, C140, C219, K053260, Ga20 };

struct Write {
    enum What : uint8_t { Register, Memory, Stream };
    uint32_t time;
    What what;
    uint16_t reg;                       // or for the others, which of the part's `memory` or `streams`
    uint8_t value;
};
struct Memory { uint32_t size, start; std::vector<uint8_t> data; };
// A row of bytes that goes to one register at a steady rate, as samples do that a processor feeds to a chip
struct Stream { uint8_t id; uint32_t from, count, step; bool backward, loop, stop; double rate; uint16_t reg; uint8_t bank; };

struct Part { // one chip
    Kind kind;
    double clock = 0;
    double volume = 1;                  // among the others of its machine
    std::array<uint8_t, 4> how{};       // what the header says about it
    std::vector<Write> writes;          // in the order of time, with the loop played twice and once more for the fade
    std::vector<Memory> memory;
    std::vector<Stream> streams;
};

struct Recording {
    std::string title, game, system, author, date, by; // UTF-8; empty when the file does not say
    std::vector<Part> parts;            // the YM2151s first
    std::array<std::vector<uint8_t>, 64> banks; // for the streams
    uint32_t length = 0;                // ticks, to the end of the second time round
    uint32_t end = 0;                   // ticks that can be played
    bool loops = false;
    double gain = 1;                    // games differ a lot in how loud they are
    std::vector<std::string> silent;    // chips in the file that are not emulated
    int opms() const { int n = 0; for (const auto& p : parts) n += p.kind == Kind::Ym2151; return n; }
};

const char* nameOf(Kind);
bool isVgm(const std::vector<uint8_t>&);
// Takes an unpacked file. Returns a message when it cannot be played.
std::string readVgm(const std::vector<uint8_t>&, Recording&);
}
