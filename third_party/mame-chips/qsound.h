// Capcom's QSound (DL-1425), after MAME's qsoundhle.cpp by superctr and Valley Bell (BSD-3-Clause, see LICENSE).
// ChipPlayer change: the tables in the chip's own memory are not here. They hold the filters that move a sound around the
// listener's head, and the places it can take. Ours are places between left and right, without the filters.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

class QSound {
public:
    void reset();
    void write(uint8_t reg, uint16_t value);
    void sample(int32_t& left, int32_t& right); // at clock / 2 / 1248
    std::vector<uint8_t> rom;
    uint32_t silent = 0;                 // voices that are switched off: 16, and 3 for ADPCM

private:
    struct Voice { uint16_t bank = 0x8000; int16_t addr = 0; uint16_t phase = 0, rate = 0; int16_t loop = 0, end = 0, volume = 0, echo = 0; };
    struct Adpcm { uint16_t start = 0, end = 0, bank = 0x8000; int16_t volume = 0; uint16_t flag = 0; int16_t now = 0, step = 0; uint16_t addr = 0; };
    std::array<Voice, 16> voices{};
    std::array<Adpcm, 3> adpcm{};
    std::array<uint16_t, 19> place{};
    std::array<int16_t, 19> out{};
    std::array<int16_t, 1024> line{};    // of the echo
    int at = 0, length = 6, turn = 0;
    int16_t feedback = 0, last = 0;
    int read(uint16_t bank, uint16_t addr) const { const uint32_t a = uint32_t(bank & 0x7fff) << 16 | addr; return a < rom.size() ? int8_t(rom[a]) : 0; }
};
