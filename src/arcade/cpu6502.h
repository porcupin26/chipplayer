// The processors of the NES (a 6502 without decimals) and of the PC Engine (HuC6280, with its unusual instructions)
#pragma once
#include <cstdint>

namespace ar {
class Cpu6502 {
public:
    explicit Cpu6502(bool pcEngine) : huc(pcEngine) {}
    virtual ~Cpu6502() = default;
    virtual uint8_t read(uint16_t) = 0;
    virtual void write(uint16_t, uint8_t) = 0;
    virtual void video(int /*which*/, uint8_t) {} // ST0 to ST2 of the PC Engine
    void step();                        // one instruction
    void interrupt(uint16_t vector);    // does not look whether it is allowed
    enum : uint8_t { C = 1, Z = 2, I = 4, D = 8, B = 16, T = 32, V = 64, N = 128 };
    uint8_t a = 0, x = 0, y = 0, s = 0xff, p = I;
    uint16_t pc = 0;
    uint64_t time = 0;                  // cycles
    uint8_t bank[8] = {};               // of the PC Engine: what lies in each 8 KB
private:
    const bool huc;
    uint16_t zero() const { return huc ? 0x2000 : 0; }
    uint8_t next() { return read(pc++); }
    uint16_t nextWord() { const int low = next(); return uint16_t(low | next() << 8); }
    uint16_t word(uint16_t at) { const int low = read(at); return uint16_t(low | read(uint16_t(at + 1)) << 8); }
    uint16_t wordInZero(uint8_t at) { const int low = read(uint16_t(zero() | at)); return uint16_t(low | read(uint16_t(zero() | uint8_t(at + 1))) << 8); }
    void push(uint8_t v) { write(uint16_t(zero() + 0x100 + s--), v); }
    uint8_t pull() { return read(uint16_t(zero() + 0x100 + ++s)); }
    void look(uint8_t v) { p = uint8_t((p & ~(N | Z)) | (v & N) | (v ? 0 : Z)); }
    void flag(uint8_t f, bool on) { p = uint8_t(on ? p | f : p & ~f); }
    void add(uint8_t v);
    void subtract(uint8_t v);
    void compare(uint8_t r, uint8_t v) { flag(C, r >= v); look(uint8_t(r - v)); }
    uint8_t shift(int what, uint8_t v); // ASL, ROL, LSR, ROR
    void branch(bool yes);
    uint16_t place(int how, bool writes); // where the operand lies
    void alu(int what, uint8_t v);
    bool extra(int op);                 // the instructions that only the HuC6280 has
    void move(int op);
};
}
