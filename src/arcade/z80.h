// The processor of the ZX Spectrum and the Amstrad CPC, with its unofficial instructions
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace ar {
class Z80 {
public:
    std::vector<uint8_t> memory = std::vector<uint8_t>(65536);
    uint64_t time = 0;                  // clock ticks
    uint8_t r[8] = {};                  // B, C, D, E, H, L, the flags, A
    uint8_t other[8] = {};              // the second set
    uint16_t ix = 0, iy = 0, sp = 0, pc = 0;
    uint8_t i = 0, refresh = 0, mode = 0;
    bool enabled = false, halted = false;
    virtual ~Z80() = default;
    virtual uint8_t in(uint16_t) { return 0xff; }
    virtual void out(uint16_t, uint8_t, uint64_t /*time*/) {}

    virtual void store(uint16_t at, uint8_t v) { memory[at] = v; }

    void step();                        // one instruction
    void interrupt();                   // when they are allowed

    uint16_t pair(int n) const { return uint16_t(r[2 * n] << 8 | r[2 * n + 1]); } // BC, DE, HL
    void setPair(int n, int v) { r[2 * n] = uint8_t(v >> 8); r[2 * n + 1] = uint8_t(v); }

private:
    enum : uint8_t { C = 1, N = 2, P = 4, X = 8, H = 16, Y = 32, Z = 64, S = 128 };
    static constexpr int F = 6, A = 7;
    bool justEnabled = false;
    uint16_t* index = nullptr;          // IX or IY, when they take the place of HL
    uint16_t spot = 0;                  // of the operand in the memory

    uint8_t next() { return memory[pc++]; }
    uint16_t nextWord() { const int low = next(); return uint16_t(low | next() << 8); }
    uint16_t word(uint16_t at) const { return uint16_t(memory[at] | memory[uint16_t(at + 1)] << 8); }
    void setWord(uint16_t at, uint16_t v) { store(at, uint8_t(v)); store(uint16_t(at + 1), uint8_t(v >> 8)); }
    void push(uint16_t v) { sp = uint16_t(sp - 2); setWord(sp, v); }
    uint16_t pop() { const auto v = word(sp); sp = uint16_t(sp + 2); return v; }

    static uint8_t look(uint8_t v) { return uint8_t((v & (S | X | Y)) | (v ? 0 : Z)); }
    static uint8_t even(uint8_t v) { v ^= v >> 4; return 0x6996 >> (v & 15) & 1 ? 0 : P; }

    uint16_t hl() const { return index ? *index : pair(2); }
    void setHl(int v) { if (index) *index = uint16_t(v); else setPair(2, v); }
    uint8_t get(int n) const {
        if (n == 6) return memory[spot];
        if (index && (n == 4 || n == 5)) return uint8_t(n == 4 ? *index >> 8 : *index);
        return r[n];
    }
    void set(int n, uint8_t v) {
        if (n == 6) store(spot, v);
        else if (index && n == 4) *index = uint16_t((*index & 0xff) | v << 8);
        else if (index && n == 5) *index = uint16_t((*index & 0xff00) | v);
        else r[n] = v;
    }
    uint16_t wide(int n) const { return n == 3 ? sp : n == 2 ? hl() : pair(n); }
    void setWide(int n, int v) { if (n == 3) sp = uint16_t(v); else if (n == 2) setHl(v); else setPair(n, v); }
    bool when(int n) const { static constexpr uint8_t of[4] = {Z, C, P, S}; return bool(r[F] & of[n >> 1]) == bool(n & 1); }

    void arithmetic(int what, uint8_t v);
    uint8_t rotate(int what, uint8_t v);
    void main(int op);
    void bits();
    void extended();
    void block(int op);
};
}
