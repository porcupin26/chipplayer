// Two small tunes made here, so that the tests need nobody else's music.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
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

// Two seconds of A4 on the first voice of a YM2149, as a .ym file
inline std::vector<uint8_t> ym() {
    std::vector<uint8_t> v{'Y', 'M', '6', '!', 'L', 'e', 'O', 'n', 'A', 'r', 'D', '!'};
    const auto put = [&](uint32_t n, int bytes) { while (bytes-- > 0) v.push_back(uint8_t(n >> 8 * bytes)); };
    put(100, 4); put(1, 4); put(0, 2); put(2000000, 4); put(50, 2); put(0, 4); put(0, 2);
    for (const char* n : {"Test tone", "Somebody", "A comment"}) { while (*n) v.push_back(uint8_t(*n++)); v.push_back(0); }
    for (int reg : {0x1c, 1, 0, 0, 0, 0, 0, 0x3e, 15, 0, 0, 0, 0, 255, 0, 0}) v.insert(v.end(), 100, uint8_t(reg)); // all of a register, then the next one
    return v;
}
// Packed the way LHA does it, with a code of 8 bits for each letter
inline std::vector<uint8_t> lha(const std::vector<uint8_t>& plain) {
    std::vector<uint8_t> v{22 + 2, 0, '-', 'l', 'h', '5', '-'};
    const auto little = [&](size_t n, int bytes) { for (; bytes-- > 0; n >>= 8) v.push_back(uint8_t(n)); };
    uint32_t bits = 0;
    int have = 0;
    std::vector<uint8_t> out;
    const auto put = [&](uint32_t n, int count) { while (count-- > 0) { bits = bits << 1 | (n >> count & 1); if (++have == 8) { out.push_back(uint8_t(bits)); have = 0; } } };
    put(uint32_t(plain.size()), 16); put(0, 5); put(10, 5); put(256, 9); put(0, 4); put(0, 4);
    for (uint8_t c : plain) put(c, 8);
    put(0, 7);
    little(out.size(), 4); little(plain.size(), 4); little(0, 4); little(0x20, 1); little(0, 1); little(2, 1); // no letter of the name but two
    v.insert(v.end(), {'a', 'b', 0, 0});
    v[0] = uint8_t(v.size() - 2);
    v.insert(v.end(), out.begin(), out.end());
    v.push_back(0);
    return v;
}

// A program for the Atari ST. Song 1 plays A4. Song 2 starts the envelope anew 400 times a second, from a timer.
inline std::vector<uint8_t> sndh() {
    constexpr int place = 0x10002;
    std::vector<uint8_t> v(12, 0);
    const auto text = [&](const char* t) { for (; *t; ++t) v.push_back(uint8_t(*t)); };
    text("SNDH"); text("TITLTest tone"); v.push_back(0); text("COMMSomebody"); v.push_back(0); text("##02"); text("TC50"); v.push_back(0);
    if (v.size() & 1) v.push_back(0);
    text("TIME"); v.insert(v.end(), {0, 2, 0, 3}); text("HDNS");
    const auto code = [&](std::initializer_list<int> words) { for (int w : words) { v.push_back(uint8_t(w >> 8)); v.push_back(uint8_t(w)); } };
    const auto poke = [&](int at, int value) { code({0x13fc, value, 0xff, at}); };
    const auto sound = [&](int reg, int value) { poke(0x8800, reg); poke(0x8802, value); };
    const auto entry = [&](size_t at, size_t to) { v[at] = 0x60; v[at + 1] = 0; v[at + 2] = uint8_t((to - at - 2) >> 8); v[at + 3] = uint8_t(to - at - 2); };
    const size_t nothing = v.size();
    code({0x4e75});
    const size_t timer = v.size();
    sound(13, 8);
    code({0x4e73});
    const size_t start = v.size();
    entry(0, start); entry(4, nothing); entry(8, nothing);
    code({0x0c00, 2, 0x6700, 0}); // CMPI.B #2,D0; BEQ to the second
    const size_t branch = v.size() - 2;
    sound(0, 0x1c); sound(1, 1); sound(7, 0x3e); sound(8, 15);
    code({0x4e75});
    const size_t far = v.size() - branch;
    v[branch] = uint8_t(far >> 8); v[branch + 1] = uint8_t(far);
    sound(7, 0x3f); sound(8, 16); sound(11, 40); sound(12, 0);
    code({0x21fc, int(place + timer) >> 16, int(place + timer) & 0xffff, 0x134}); // the vector of timer A
    poke(0xfa1f, 96); poke(0xfa19, 5); poke(0xfa07, 0x20); poke(0xfa13, 0x20);
    code({0x4e75});
    return v;
}
// The same, packed with Pack-Ice as one piece
inline std::vector<uint8_t> ice(std::vector<uint8_t> plain) {
    if (plain.size() < 300) plain.resize(300);
    std::vector<uint8_t> v{'I', 'C', 'E', '!'};
    const auto big = [&](size_t n, int bytes) { while (bytes-- > 0) v.push_back(uint8_t(n >> 8 * bytes)); };
    big(12 + plain.size() + 5, 4); big(plain.size(), 4);
    v.insert(v.end(), plain.begin(), plain.end());
    const uint32_t bits = 0x1ffffu << 15 | uint32_t(plain.size() - 270); // read from the end, the highest first
    for (int i = 0; i < 4; ++i) v.push_back(uint8_t(bits >> 8 * i));
    v.push_back(0x80);
    return v;
}

// A program for an Atari with 8 bits, which plays A4 on the first voice of its Pokey, and A5 on that of the second
inline std::vector<uint8_t> sap(bool two = false) {
    std::vector<uint8_t> v;
    const auto line = [&](const char* t) { for (; *t; ++t) v.push_back(uint8_t(*t)); v.insert(v.end(), {13, 10}); };
    line("SAP"); line("AUTHOR \"Somebody\""); line("NAME \"Test tone\""); line("DATE \"1987\""); line("TYPE B");
    if (two) line("STEREO");
    line("INIT 2000"); line("PLAYER 2030"); line("TIME 00:02.00");
    v.insert(v.end(), {0xff, 0xff, 0, 0x20, 0x3f, 0x20});
    const size_t from = v.size();
    v.resize(from + 0x40, 0x60);        // RTS
    size_t at = from;
    const auto poke = [&](int where, int value) { for (int b : {0xa9, value, 0x8d, where & 255, where >> 8}) v[at++] = uint8_t(b); };
    poke(0xd20f, 3); poke(0xd208, 0); poke(0xd200, 71); poke(0xd201, 0xaf);
    if (two) { poke(0xd21f, 3); poke(0xd210, 35); poke(0xd211, 0xaf); }
    return v;
}

// The Spectrum: a program that plays A4 on the sound chip in song 1, and with the beeper in song 2
inline std::vector<uint8_t> ay() {
    std::vector<uint8_t> v{'Z', 'X', 'A', 'Y', 'E', 'M', 'U', 'L', 0, 3, 0, 0};
    const auto word = [&](int n) { v.push_back(uint8_t(n >> 8)); v.push_back(uint8_t(n)); };
    const auto point = [&](size_t from, size_t to) { v[from] = uint8_t((to - from) >> 8); v[from + 1] = uint8_t(to - from); };
    const auto text = [&](const char* t) { for (; *t; ++t) v.push_back(uint8_t(*t)); v.push_back(0); };
    word(0); word(0); v.push_back(1); v.push_back(0); word(0);
    point(18, v.size());
    const size_t songs = v.size();
    for (int i = 0; i < 4; ++i) word(0);
    point(12, v.size()); text("Somebody");
    for (int song : {0, 1}) {
        point(songs + size_t(song) * 4, v.size()); text(song ? "Beeps" : "Test tone");
        const size_t at = v.size();
        point(songs + size_t(song) * 4 + 2, at);
        for (int n : {0, 0, 100, 0, 0}) word(n);         // channels, length, fade, registers
        word(0); word(0);                                   // where the points and the blocks are
        point(at + 10, v.size()); word(0xf000); word(0x8000); word(song ? 0 : 0x8001 + 100);
        point(at + 12, v.size()); word(0x8000); word(128); word(6); word(0);
        const size_t code = v.size();
        v[code - 4] = 0; v[code - 3] = 4;                   // counted from itself
        if (!song) {
            for (int c : {0, 0xfc, 1, 0, 7, 0x3e, 8, 15}) {  // LD BC,FFFD; LD A,n; OUT (C),A; or BFFD
                static bool value = false;
                for (int b : {0x01, 0xfd, value ? 0xbf : 0xff, 0x3e, c, 0xed, 0x79}) v.push_back(uint8_t(b));
                value = !value;
            }
        } else for (int b : {0xf3, 0x3e, 0x10, 0xd3, 0xfe, 0xee, 0x10, 0x01, 117, 0, 0x0b, 0x57, 0x78, 0xb1, 0x7a, 0x20, 0xf9, 0x18, 0xf0}) v.push_back(uint8_t(b));
        while (v.size() < code + 128) v.push_back(0xc9);
    }
    return v;
}
// What a PC-98 wrote to its YM2608: A4 on the PSG for a second, a bass drum and a snare after half of it, and round again from the start
inline std::vector<uint8_t> s98(bool two = false) {
    std::vector<uint8_t> v{'S', '9', '8', uint8_t(two ? '3' : '1'), 10, 0, 0, 0, uint8_t(two ? 0xe8 : 0), uint8_t(two ? 3 : 0), 0, 0, 0, 0, 0, 0};
    const auto word = [&](uint32_t n) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(n >> 8 * i)); };
    const uint32_t start = two ? 0x40 : 0x20, size = 37;
    word(start + size); word(start); word(start); word(two ? 2 : 0);
    if (two) { word(4); word(7987200); word(0); word(0); word(5); word(3579545); word(0); word(0); }
    for (int b : {0, 0, 28, 0, 1, 1, 0, 7, 0x3e, 0, 8, 15, 0, 0x11, 0x3f, 0, 0x18, 0xdf, 0, 0x19, 0x9f, 0xfe, 48, 0, 0x10, 3, 0xfe, 47, 0xff, 0xfd}) v.push_back(uint8_t(b)); // 50 steps; 49 and one
    v.resize(start + size);
    for (char c : std::string(two ? "[S98]\xef\xbb\xbftitle=Test tone\nartist=Somebody\ngame=unknown\n" : "Test tone")) v.push_back(uint8_t(c));
    v.push_back(0);
    return v;
}

// The Sharp X68000: A4 on the first FM voice, on the left, again and again; and a sample on the ninth voice, from the file below
inline std::vector<uint8_t> mdx() {
    std::vector<uint8_t> v;
    for (char c : {'T', 'e', 's', 't', ' ', 't', 'o', 'n', 'e', '\r', '\n', '\x1a', 'd', 'r', 'u', 'm', 's', '\0'}) v.push_back(uint8_t(c));
    const size_t base = v.size();
    v.resize(base + 20);
    const auto here = [&](size_t at) { v[base + at] = uint8_t((v.size() - base) >> 8); v[base + at + 1] = uint8_t(v.size() - base); };
    const auto add = [&](std::initializer_list<int> bytes) { for (int b : bytes) v.push_back(uint8_t(b)); };
    here(2);
    add({0xff, 200, 0xfd, 1, 0xfc, 1, 0xfb, 15, 0xf8, 8, 0xf6, 2, 0, 0xb6, 47, 0xf5, 0xff, 0xfb, 0xf1, 0xff, 0xf5}); // tempo, sound, side, volume, length; twice a note; all over again
    for (size_t k = 1; k < 8; ++k) { here(2 + 2 * k); add({0xf1, 0}); }
    here(18);
    add({0xfc, 3, 0xed, 4, 0x83, 23, 0x17, 0xf1, 0xff, 0xfa}); // on both sides, at 15.6 kHz, the fourth sample
    here(0);
    add({1, 7, 1, 1, 1, 1, 1, 0, 127, 127, 127, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, 0, 0, 15, 15, 15, 15});
    return v;
}
inline std::vector<uint8_t> pdx() {
    std::vector<uint8_t> v(96 * 8);
    v[3 * 8 + 2] = 3; v[3 * 8 + 6] = 8;           // from byte 768 on, 2048 bytes
    for (int i = 0; i < 2048; ++i) v.push_back(i / 4 % 2 ? 0x99 : 0x11);
    return v;
}
// Two calls of the player for each row: a tune of Sound Tracker with one long A4
inline std::vector<uint8_t> stc() {
    std::vector<uint8_t> v(0x1b, ' ');
    v[0] = 2;
    const auto point = [&](size_t at) { v[at] = uint8_t(v.size()); v[at + 1] = uint8_t(v.size() >> 8); };
    v.push_back(1);                                          // sample 1: loud, no noise
    for (int i = 0; i < 32; ++i) v.insert(v.end(), {15, 0x80, 0});
    v.insert(v.end(), {1, 31});
    point(1); v.insert(v.end(), {0, 1, 0});                  // one position, pattern 1
    point(3); v.insert(v.end(), 0x21, 0);
    point(5);
    const size_t patterns = v.size();
    v.insert(v.end(), {1, 0, 0, 0, 0, 0, 0, 255});
    point(patterns + 1); v.insert(v.end(), {0xe0, 0x61, 0x70, 47, 255});
    point(patterns + 3); v.insert(v.end(), {0xe0, 0x80, 255});
    point(patterns + 5); v.insert(v.end(), {0xe0, 0x80, 255});
    return v;
}
// Pro Sound Creator: up to version 1.02 the places of samples and ornaments count from the start of the file
inline std::vector<uint8_t> psc(bool old) {
    std::vector<uint8_t> v(0x4c, ' ');
    const char* const text = old ? "PSC V1.00 COMPILATION OF Test tone" : "PSC V1.07 COMPILATION OF Test tone";
    for (size_t i = 0; text[i]; ++i) v[i] = uint8_t(text[i]);
    const auto put = [&](size_t at, size_t value) { v[at] = uint8_t(value); v[at + 1] = uint8_t(value >> 8); };
    v[0x49] = 2;
    put(0x4a, 0x4e);
    v.resize(0x50);
    put(0x4c, 0x50 - (old ? 0 : 0x4c));                      // one sample: loud, no noise
    put(0x4e, 0x56 - (old ? 0 : 0x4e));                      // one ornament: nothing
    v.insert(v.end(), {0, 0, 0, 15, 0x18, 0, 0, 0});
    v.insert(v.end(), {0x80, 0xa0, 47, 0x66, 0xff, 0xff});   // at 0x58; the last is for the silent voices
    put(0x47, v.size());
    v.insert(v.end(), {0, 64, 0x58, 0, 0x5d, 0, 0x5d, 0, 0, 255, 0x5e, 0, 0, 0});
    return v;
}
inline std::vector<uint8_t> psg() {
    std::vector<uint8_t> v{'P', 'S', 'G', 0x1a};
    v.resize(16);
    v.insert(v.end(), {255, 0, 0xfc, 1, 0, 7, 0x3e, 8, 15, 0xfe, 25, 0xfd});
    return v;
}

// The Super Nintendo: a square wave with A4 on the left and A5 on the right, for two seconds. The program does nothing.
inline std::vector<uint8_t> spc() {
    std::vector<uint8_t> v(0x10200, 0);
    const auto text = [&](size_t at, const char* t) { while (*t) v[at++] = uint8_t(*t++); };
    text(0, "SNES-SPC700 Sound File Data v0.30\x1a\x1a\x1a");
    text(0x2e, "Test tone"); text(0x4e, "A game"); text(0xa9, "2"); text(0xac, "0"); text(0xb1, "Somebody");
    v[0x26] = 2;                                              // at 0200
    v[0x2b] = 0xef;
    uint8_t *ram = &v[0x100], *dsp = &v[0x10100];
    ram[0x200] = 0x2f; ram[0x201] = 0xfe;                     // BRA to itself
    ram[0x301] = ram[0x303] = 4;                              // the list of samples at 0300: one, at 0400
    ram[0x400] = 0xb3;
    for (int i = 1; i < 5; ++i) { ram[0x400 + i] = 0x66; ram[0x404 + i] = 0xaa; }
    for (int voice : {0, 1}) {
        uint8_t* r = dsp + 16 * voice;
        const int pitch = voice ? 1802 : 901;                 // 16 samples to a wave
        r[voice] = 100; r[2] = uint8_t(pitch); r[3] = uint8_t(pitch >> 8); r[5] = 0; r[7] = 0x7f;
    }
    dsp[0x0c] = dsp[0x1c] = 100; dsp[0x4c] = 3; dsp[0x5d] = 3; dsp[0x6c] = 0x20;
    return v;
}

// The NES: song 1 plays A4 on the first pulse, song 2 on the disk system's wave. The play routine only counts.
inline std::vector<uint8_t> nsf() {
    std::vector<uint8_t> v(0x80, 0);
    const auto text = [&](size_t at, const char* t) { while (*t) v[at++] = uint8_t(*t++); };
    text(0, "NESM\x1a"); v[5] = 1; v[6] = 2; v[7] = 1; v[9] = v[0x0b] = 0x80; v[0x0c] = 0xf0; v[0x0d] = 0x80; v[0x6e] = 0x1a; v[0x6f] = 0x41; v[0x7b] = 4;
    text(0x0e, "Test game"); text(0x2e, "Somebody");
    const auto poke = [&](int at, int value) { v.insert(v.end(), {0xa9, uint8_t(value), 0x8d, uint8_t(at), uint8_t(at >> 8)}); };
    v.insert(v.end(), {0xc9, 1, 0xf0, 21});                   // CMP #1; BEQ to the second song
    poke(0x4015, 1); poke(0x4000, 0xbf); poke(0x4002, 253); poke(0x4003, 0);
    v.push_back(0x60);
    poke(0x4089, 0x80);
    v.insert(v.end(), {0xa2, 63, 0xa9, 63, 0xe0, 32, 0xb0, 2, 0xa9, 0, 0x9d, 0x40, 0x40, 0xca, 0x10, 0xf3}); // half of the wave is high
    poke(0x4089, 0); poke(0x4080, 0xa0); poke(0x4082, 0x08); poke(0x4083, 0x04); poke(0x4083, 0x04);
    v.push_back(0x60);
    v.resize(0x80 + 0xf0, 0);
    v.insert(v.end(), {0xe6, 0x10, 0x60});
    return v;
}
// The Game Boy: A4 on the first pulse, on the right only
inline std::vector<uint8_t> gbs() {
    std::vector<uint8_t> v(0x70, 0);
    const auto text = [&](size_t at, const char* t) { while (*t) v[at++] = uint8_t(*t++); };
    text(0, "GBS"); v[3] = 1; v[4] = 1; v[5] = 1; v[7] = v[9] = 0x04; v[0x0a] = 0x40; v[0x0b] = 0x04; v[0x0c] = 0xfe; v[0x0d] = 0xdf; text(0x10, "Test game"); text(0x30, "Somebody");
    for (const auto& [reg, value] : {std::pair{0x25, 0x01}, {0x11, 0x80}, {0x12, 0xf0}, {0x13, 2048 - 298 - 1536}, {0x14, 0x86}}) v.insert(v.end(), {0x3e, uint8_t(value), 0xe0, uint8_t(reg)});
    v.push_back(0xc9);
    v.resize(0x70 + 0x41, 0xc9);
    return v;
}
// The PC Engine: song 1 is silent, song 2 plays A4. Its tune has a loop of its own.
inline std::vector<uint8_t> hes() {
    std::vector<uint8_t> v(0x20, 0);
    const auto text = [&](size_t at, const char* t) { while (*t) v[at++] = uint8_t(*t++); };
    text(0, "HESM"); text(0x10, "DATA"); v[7] = 0x40; v[8] = 0xff; v[9] = 0xf8; v[0x15] = 1;
    v.insert(v.end(), {0xc9, 1, 0xf0, 2, 0x80, 0xfe});        // CMP #1; BEQ on; BRA to itself
    const auto poke = [&](int reg, int value) { v.insert(v.end(), {0xa9, uint8_t(value), 0x8d, uint8_t(reg), 0x08}); };
    poke(0, 0); poke(1, 0xff); poke(4, 0x40); poke(4, 0);
    for (int i = 0; i < 32; ++i) poke(6, i < 16 ? 31 : 0);
    poke(2, 254); poke(3, 0); poke(5, 0xff); poke(4, 0x9f);
    v.insert(v.end(), {0x80, 0xfe});
    v.resize(0x120, 0);
    return v;
}
// The MSX: A4 on the SCC, in the first song that there is
inline std::vector<uint8_t> kss() {
    std::vector<uint8_t> v{'K', 'S', 'C', 'C', 0, 0x40, 0, 1, 0, 0x40, 0xf0, 0x40, 0, 0, 0, 0};
    const auto poke = [&](int at, int value) { v.insert(v.end(), {0x3e, uint8_t(value), 0x32, uint8_t(at), uint8_t(at >> 8)}); };
    v.insert(v.end(), {0x21, 0, 0x98, 0x06, 16, 0x36, 0x7f, 0x23, 0x10, 0xfb, 0x06, 16, 0x36, 0x80, 0x23, 0x10, 0xfb});
    poke(0x9880, 253); poke(0x9881, 0); poke(0x988a, 15); poke(0x988f, 1);
    v.push_back(0xc9);
    v.resize(16 + 0x100, 0xc9);
    return v;
}
// The Master System: A4 on the first voice
inline std::vector<uint8_t> sgc() {
    std::vector<uint8_t> v(0xa0, 0);
    const auto text = [&](size_t at, const char* t) { while (*t) v[at++] = uint8_t(*t++); };
    text(0, "SGC\x1a"); v[4] = 1; v[9] = v[0x0b] = 4; v[0x0c] = 0x40; v[0x0d] = 4; v[0x0e] = 0xf0; v[0x0f] = 0xdf; v[0x22] = 1; v[0x23] = 2; v[0x25] = 1; text(0x40, "Test game"); text(0x60, "Somebody");
    for (int c : {0x80 | (254 & 15), 254 >> 4, 0x90}) v.insert(v.end(), {0x3e, uint8_t(c), 0xd3, 0x7f});
    v.push_back(0xc9);
    v.resize(0xa0 + 0x41, 0xc9);
    return v;
}
}
