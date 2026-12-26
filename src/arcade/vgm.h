// VGM files: what a game wrote to its sound chips, and when. Arcade machines above all.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ar {

constexpr int fineness = 16;
constexpr double tickRate = 44100 * fineness; // sixteen parts of VGM's own unit of time

// Msm6258 is the one of the X68000, with samples that have been unpacked; Okim6258 the same chip as games feed it.
enum class Kind : uint8_t { Ym2151, SegaPcm, Upd7759, Okim6258, Okim6295, K054539, C140, C219, K053260, Ga20,
    Ym2612, Sn76489, Nes, HuC6280, GameBoy, Ym2610, Ym2203, Ym2608, Ay8910, Ym3812, Ym3526, Y8950, Ymf262, Ym2413, K051649,
    QSound, C352, Rf5c68, Rf5c164, Ymz280b, Ymf271, MultiPcm, X1010, Vsu, Saa1099, Es5503, Pokey, Pwm, AtariSt, Dac, Beeper, SnesDsp, Vrc6, Namco163, DiskSystem, Mmc5, WonderSwan, Msm6258 };
constexpr bool isRow(Kind k) { return k == Kind::Dac || k == Kind::Beeper || k == Kind::Msm6258; } // of numbers, 16 bits each, that a stream brings

struct Write {
    enum What : uint8_t { Register, Memory, Stream };
    uint32_t time;
    What what;
    uint16_t reg;                       // the second bank of a Yamaha chip from 0x100 on; or for the others, which of the part's `memory` or `streams`
    uint16_t value;
    uint8_t fine = 0;                   // 256 parts of a tick more, for chips on which every cycle counts
};
constexpr uint16_t pokeyStart = 16;     // a register that no Pokey has: the cycle of the write that follows, before a tune begins
constexpr uint16_t intoMemory = 0x8000; // a register from here on is a place in the chip's memory
struct Memory { uint8_t bank; uint32_t size, start; std::vector<uint8_t> data; };
// A row of bytes that goes to one register at a steady rate, as samples do that a processor feeds to a chip
struct Stream { uint8_t id; uint32_t from, count, step; bool backward, loop, stop; double rate; uint16_t reg; uint8_t bank; };

struct Moments;                         // states of a whole machine: see snes.h

struct Part { // one chip
    Kind kind;
    double clock = 0;
    double volume = 1;                  // among the others of its machine
    int side = 0;                       // -1 on the left, 1 on the right, when a machine has two of a kind
    std::array<uint8_t, 4> how{};       // what the header says about it
    std::vector<Write> writes;          // in the order of time, with the loop played twice and once more for the fade
    std::vector<Memory> memory;
    std::vector<Stream> streams;
    std::shared_ptr<const Moments> moments; // for a chip that cannot be told apart from its machine, which then runs along
};

struct Recording {
    std::string title, game, system, author, date, by; // UTF-8; empty when the file does not say
    std::vector<Part> parts;
    std::array<std::vector<uint8_t>, 64> banks; // for the streams
    uint32_t length = 0;                // ticks, to the end of the second time round
    uint32_t end = 0;                   // ticks that can be played
    bool loops = false;
    double gain = 1;                    // games differ a lot in how loud they are
    std::vector<std::string> silent;    // chips in the file that are not emulated
    int songs = 1, song = 1;
    double rate = 0;                    // calls of the play routine per second, when they are known
    bool complete = true;               // false: only the beginning has been run
};

const char* nameOf(Kind);
bool isVgm(const std::vector<uint8_t>&);
double volumeOf(Kind);                  // beside other chips
// The end of the writes at `time` has been reached. Plays them once more from `loopTime`, where each part was at its `loopWrite`, and on into the fade.
void finish(Recording&, const std::vector<size_t>& loopWrite, uint32_t time, uint32_t loopTime, bool looped);
// Takes an unpacked file. Returns a message when it cannot be played.
std::string readVgm(const std::vector<uint8_t>&, Recording&);
}
