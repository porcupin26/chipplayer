// The processor of the Game Boy
#pragma once
#include <cstdint>

namespace ar {
class CpuGb {
public:
    virtual ~CpuGb() = default;
    virtual uint8_t read(uint16_t) = 0;
    virtual void write(uint16_t, uint8_t) = 0;
    void step();
    void call(uint16_t at) { push(pc); pc = at; }
    uint8_t r[8] = {};                  // B, C, D, E, H, L, the flags, A
    uint16_t sp = 0xfffe, pc = 0;
    uint64_t time = 0;                  // cycles of 4.19 MHz
    bool halted = false, enabled = false;
private:
    enum : uint8_t { C = 16, H = 32, N = 64, Z = 128 };
    static constexpr int F = 6, A = 7;
    uint16_t pair(int n) const { return uint16_t(r[2 * n] << 8 | r[2 * n + 1]); }
    void setPair(int n, int v) { r[2 * n] = uint8_t(v >> 8); r[2 * n + 1] = uint8_t(v); }
    uint8_t get(int n) { if (n != 6) return r[n]; time += 4; return read(pair(2)); }
    void set(int n, uint8_t v) { if (n != 6) { r[n] = v; return; } time += 4; write(pair(2), v); }
    uint8_t next() { time += 4; return read(pc++); }
    uint16_t nextWord() { const int low = next(); return uint16_t(low | next() << 8); }
    void push(uint16_t v) { write(--sp, uint8_t(v >> 8)); write(--sp, uint8_t(v)); }
    uint16_t pop() { const int low = read(sp++); return uint16_t(low | read(sp++) << 8); }
    void arithmetic(int what, uint8_t v);
    uint8_t rotate(int what, uint8_t v);
};
}
