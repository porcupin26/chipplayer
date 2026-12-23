// Two small tunes made here, so that the tests need nobody else's music.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace tunes {
// A ProTracker module: four patterns' worth of an arpeggio on a square wave, with a longer sample beside it
inline std::vector<uint8_t> module() {
    std::vector<uint8_t> m(1084, 0);
    std::memcpy(m.data(), "test module", 11);
    const auto sample = [&](int i, const char* name, int bytes, int loop) {
        uint8_t* s = &m[size_t(20 + 30 * i)];
        std::memcpy(s, name, std::strlen(name));
        s[22] = uint8_t(bytes / 2 >> 8); s[23] = uint8_t(bytes / 2);
        s[25] = 64;
        s[28] = uint8_t(loop / 2 >> 8); s[29] = uint8_t(loop / 2);
    };
    sample(0, "square", 32, 32);
    sample(1, "slide", 4000, 2);
    m[950] = 2;                                   // positions
    m[951] = 127;
    m[952] = 0; m[953] = 1;
    std::memcpy(&m[1080], "M.K.", 4);
    const int periods[] = {428, 339, 285, 214};
    for (int pattern = 0; pattern < 2; ++pattern)
        for (int row = 0; row < 64; ++row)
            for (int c = 0; c < 4; ++c) {
                int period = 0, number = 0;
                if (c == 0 && row % 4 == 0) { period = periods[row / 4 % 4]; number = 1; }
                if (c == 1 && row % 16 == 8) { period = 428; number = 2; }
                m.push_back(uint8_t((number & 0xf0) | period >> 8));
                m.push_back(uint8_t(period));
                m.push_back(uint8_t(number << 4));
                m.push_back(0);
            }
    for (int i = 0; i < 32; ++i) m.push_back(uint8_t(i < 16 ? 100 : -100));
    for (int i = 0; i < 4000; ++i) m.push_back(uint8_t((i * i / 700 & 127) - 64));
    return m;
}

// A PSID whose play routine starts a new note of a pulse wave every 16 frames, on voice 1
inline std::vector<uint8_t> sid() {
    std::vector<uint8_t> s(0x7c, 0);
    std::memcpy(s.data(), "PSID", 4);
    s[5] = 2; s[7] = 0x7c;
    s[10] = 0x10; s[11] = 0x00;                   // init at $1000
    s[12] = 0x10; s[13] = 0x20;                   // play at $1020
    s[15] = 2; s[17] = 1;                         // two songs, starting with the first
    std::memcpy(&s[0x16], "Test tune", 9);
    std::memcpy(&s[0x36], "ChipPlayer", 10);
    std::memcpy(&s[0x56], "2026", 4);
    s[0x77] = 0x14;                               // PAL, 6581
    s.push_back(0x00); s.push_back(0x10);         // load address
    std::vector<uint8_t> code(0x80, 0xea);
    const auto put = [&](size_t at, std::initializer_list<int> bytes) { for (int b : bytes) code[at++] = uint8_t(b); };
    put(0x00, {0xa9, 0x0f, 0x8d, 0x18, 0xd4,      // LDA #$0F, STA $D418
               0xa9, 0x09, 0x8d, 0x05, 0xd4,      // attack 0, decay 9
               0xa9, 0x08, 0x8d, 0x03, 0xd4,      // pulse width $800
               0xa9, 0x00, 0x85, 0xfb, 0x60});    // the counter; RTS
    put(0x20, {0xa5, 0xfb, 0xe6, 0xfb,            // LDA $FB, INC $FB
               0x29, 0x0f, 0xd0, 0x10,            // AND #15, BNE to the second part
               0xa5, 0xfb, 0x29, 0x30, 0x4a,      // a high byte of the pitch from the counter
               0x18, 0x69, 0x10, 0x8d, 0x01, 0xd4,
               0xa9, 0x41, 0x8d, 0x04, 0xd4,      // pulse, gate on
               0xc9, 0x08, 0xd0, 0x05,            // CMP #8, BNE to the end
               0xa9, 0x40, 0x8d, 0x04, 0xd4,      // gate off
               0x60});
    s.insert(s.end(), code.begin(), code.end());
    return s;
}

// A VGM file for the YM2151: voice 1 plays A4 on the left, voice 2 A5 on the right; one second, half of which is a loop.
inline std::vector<uint8_t> vgm() {
    std::vector<uint8_t> v(0x40, 0);
    const auto put = [&](size_t at, uint32_t n) { for (int i = 0; i < 4; ++i) v[at + size_t(i)] = uint8_t(n >> 8 * i); };
    std::memcpy(v.data(), "Vgm ", 4);
    put(0x08, 0x151); put(0x30, 3579545); put(0x34, 0x40 - 0x34);
    const auto write = [&](int reg, int value) { v.insert(v.end(), {0x54, uint8_t(reg), uint8_t(value)}); };
    const auto wait = [&](int n) { v.insert(v.end(), {0x61, uint8_t(n), uint8_t(n >> 8)}); };
    for (int voice : {0, 1}) {
        write(0x20 + voice, voice ? 0x87 : 0x47);              // each operator alone; right, left
        write(0x28 + voice, voice ? 0x5a : 0x4a);              // A
        for (int op = 0; op < 4; ++op) {
            const int at = 8 * op + voice;
            write(0x40 + at, 1); write(0x60 + at, op ? 127 : 8); write(0x80 + at, 31); write(0xe0 + at, 0x0f);
        }
    }
    write(8, 0x78); wait(22050);
    const size_t loop = v.size();
    write(8, 0); write(8, 0x79); wait(20000); write(8, 1); write(8, 0x78); wait(2050);
    v.push_back(0x66);
    put(0x18, 44100); put(0x1c, uint32_t(loop) - 0x1c); put(0x20, 22050);
    put(0x14, uint32_t(v.size()) - 0x14);
    const char* const names[] = {"Test tone", "", "A game", "", "A system", "", "Somebody", "", "1987", "", ""};
    std::vector<uint8_t> text;
    for (const char* n : names) { for (; *n; ++n) text.insert(text.end(), {uint8_t(*n), 0}); text.insert(text.end(), {0, 0}); }
    v.insert(v.end(), {'G', 'd', '3', ' ', 0, 1, 0, 0, uint8_t(text.size()), uint8_t(text.size() >> 8), 0, 0});
    v.insert(v.end(), text.begin(), text.end());
    return v;
}

// The same machine with a Sega PCM beside it, which plays a square wave of 488 Hz for half a second, left only.
inline std::vector<uint8_t> vgmWithSamples() {
    auto v = vgm();
    const auto put = [&](size_t at, uint32_t n) { for (int i = 0; i < 4; ++i) v[at + size_t(i)] = uint8_t(n >> 8 * i); };
    put(0x38, 4000000); v[0x3c] = 12; v[0x3e] = 0x70;
    std::vector<uint8_t> more{0x67, 0x66, 0x80};
    const auto word = [&](uint32_t n) { for (int i = 0; i < 4; ++i) more.push_back(uint8_t(n >> 8 * i)); };
    word(8 + 0x4000); word(0x4000); word(0);
    for (int i = 0; i < 0x4000; ++i) more.push_back(i & 32 ? 0xc0 : 0x40);
    const auto write = [&](int reg, int value) { more.insert(more.end(), {0xc0, uint8_t(reg), 0, uint8_t(value)}); };
    for (int voice = 0; voice < 16; ++voice) write(0x86 + 8 * voice, 1);
    write(0x86, 2); write(2, 0x7f); write(3, 0); write(7, 0xff); write(0x84, 0); write(0x85, 0); write(6, 0x3c);
    v.insert(v.begin() + 0x40, more.begin(), more.end());
    const auto grown = uint32_t(more.size());
    const auto get = [&](size_t at) { return uint32_t(v[at]) | uint32_t(v[at + 1]) << 8 | uint32_t(v[at + 2]) << 16; };
    put(0x1c, get(0x1c) + grown); put(0x14, get(0x14) + grown);
    return v;
}

// A header and commands for one chip: its clock stands at `at`. One second.
inline std::vector<uint8_t> vgmFor(size_t at, uint32_t clock, std::initializer_list<int> commands) {
    std::vector<uint8_t> v(0x100, 0);
    const auto put = [&](size_t p, uint32_t n) { for (int i = 0; i < 4; ++i) v[p + size_t(i)] = uint8_t(n >> 8 * i); };
    std::memcpy(v.data(), "Vgm ", 4);
    put(0x08, 0x171); put(0x34, 0x100 - 0x34); put(at, clock);
    for (int c : commands) v.push_back(uint8_t(c));
    v.insert(v.end(), {0x61, 0x44, 0xac, 0x66});
    return v;
}
}
