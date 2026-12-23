#include "arcade/z80.h"
#include <utility>

namespace ar {
namespace {
constexpr uint8_t ticks[256] = {
    4, 10, 7, 6, 4, 4, 7, 4, 4, 11, 7, 6, 4, 4, 7, 4,       8, 10, 7, 6, 4, 4, 7, 4, 12, 11, 7, 6, 4, 4, 7, 4,
    7, 10, 16, 6, 4, 4, 7, 4, 7, 11, 16, 6, 4, 4, 7, 4,     7, 10, 13, 6, 11, 11, 10, 4, 7, 11, 13, 6, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,         4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,         7, 7, 7, 7, 7, 7, 4, 7, 4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,         4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,         4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
    5, 10, 10, 10, 10, 11, 7, 11, 5, 10, 10, 0, 10, 17, 7, 11, 5, 10, 10, 11, 10, 11, 7, 11, 5, 4, 10, 11, 10, 0, 7, 11,
    5, 10, 10, 19, 10, 11, 7, 11, 5, 4, 10, 4, 10, 0, 7, 11,   5, 10, 10, 4, 10, 11, 7, 11, 5, 6, 10, 4, 10, 0, 7, 11};
}

void Z80::interrupt() {
    if (!enabled || justEnabled) return;
    if (halted) { halted = false; ++pc; }
    enabled = false;
    refresh = uint8_t((refresh & 128) | ((refresh + 1) & 127));
    push(pc);
    if (mode == 2) { pc = word(uint16_t(i << 8 | 0xff)); time += 19; } else { pc = 0x38; time += 13; }
}

void Z80::step() {
    justEnabled = false;
    index = nullptr;
    int op = next();
    refresh = uint8_t((refresh & 128) | ((refresh + 1) & 127));
    while (op == 0xdd || op == 0xfd) {
        index = op == 0xdd ? &ix : &iy;
        time += 4;
        op = next();
        refresh = uint8_t((refresh & 128) | ((refresh + 1) & 127));
    }
    if (op == 0xcb) bits();
    else if (op == 0xed) { index = nullptr; extended(); }
    else main(op);
}

void Z80::arithmetic(int what, uint8_t v) {
    const int a = r[A];
    if (what < 4 || what == 7) { // ADD, ADC, SUB, SBC, CP
        const bool minus = what > 1, carry = (what == 1 || what == 3) && r[F] & C;
        const int sum = minus ? a - v - carry : a + v + carry;
        const auto o = uint8_t(sum);
        uint8_t f = uint8_t((look(o) & ~(X | Y)) | ((what == 7 ? v : o) & (X | Y)) | ((a ^ v ^ sum) & H) | (sum >> 8 & C));
        if (minus) f |= N;
        if ((minus ? (a ^ v) & (a ^ sum) : ~(a ^ v) & (a ^ sum)) & 0x80) f |= P;
        r[F] = f;
        if (what != 7) r[A] = o;
        return;
    }
    r[A] = uint8_t(what == 4 ? a & v : what == 5 ? a ^ v : a | v);
    r[F] = uint8_t(look(r[A]) | even(r[A]) | (what == 4 ? H : 0));
}

uint8_t Z80::rotate(int what, uint8_t v) {
    const int carry = r[F] & C;
    int o = 0, c = 0;
    switch (what) {
    case 0: o = v << 1 | v >> 7; c = v >> 7; break;      // RLC
    case 1: o = v >> 1 | v << 7; c = v & 1; break;       // RRC
    case 2: o = v << 1 | carry; c = v >> 7; break;       // RL
    case 3: o = v >> 1 | carry << 7; c = v & 1; break;   // RR
    case 4: o = v << 1; c = v >> 7; break;               // SLA
    case 5: o = v >> 1 | (v & 128); c = v & 1; break;    // SRA
    case 6: o = v << 1 | 1; c = v >> 7; break;           // SLL
    default: o = v >> 1; c = v & 1; break;               // SRL
    }
    const auto b = uint8_t(o);
    r[F] = uint8_t(look(b) | even(b) | c);
    return b;
}

void Z80::main(int op) {
    time += ticks[op];
    const int x = op >> 6, y = op >> 3 & 7, z = op & 7;
    const auto find = [&](int extra) { // the place in the memory that HL, or IX with an offset, points to
        spot = index ? uint16_t(*index + int8_t(next())) : pair(2);
        if (index) time += uint64_t(extra);
    };
    if (x == 1) {
        if (op == 0x76) { halted = true; --pc; return; }
        if (y == 6 || z == 6) find(8);
        if (z == 6) r[y == 6 ? 0 : y] = memory[spot];    // with the memory, H and L are themselves
        else if (y == 6) store(spot, r[z]);
        else set(y, get(z));
        return;
    }
    if (x == 2) { if (z == 6) find(8); arithmetic(y, get(z)); return; }
    if (x == 0) switch (z) {
    case 0: {
        if (!y) return;
        if (y == 1) { std::swap(r[A], other[A]); std::swap(r[F], other[F]); return; }
        const auto by = int8_t(next());
        if (y == 2) { if (!--r[0]) return; } else if (y > 3 && !when(y - 4)) return;
        pc = uint16_t(pc + by);
        if (y != 3) time += 5;
        return;
    }
    case 1: {
        if (!(y & 1)) { setWide(y >> 1, nextWord()); return; }
        const int a = hl(), b = wide(y >> 1), sum = a + b;
        r[F] = uint8_t((r[F] & (S | Z | P)) | (sum >> 8 & (X | Y)) | ((a ^ b ^ sum) >> 8 & H) | (sum >> 16 & C));
        setHl(sum);
        return;
    }
    case 2:
        switch (y) {
        case 0: store(pair(0), r[A]); break;
        case 1: r[A] = memory[pair(0)]; break;
        case 2: store(pair(1), r[A]); break;
        case 3: r[A] = memory[pair(1)]; break;
        case 4: setWord(nextWord(), hl()); break;
        case 5: setHl(word(nextWord())); break;
        case 6: store(nextWord(), r[A]); break;
        default: r[A] = memory[nextWord()]; break;
        }
        return;
    case 3: setWide(y >> 1, wide(y >> 1) + (y & 1 ? -1 : 1)); return;
    case 4: case 5: {
        if (y == 6) find(8);
        const uint8_t was = get(y), now = uint8_t(z == 4 ? was + 1 : was - 1);
        r[F] = uint8_t((r[F] & C) | look(now) | (z == 5 ? N : 0) | ((was ^ now) & H) | (was == (z == 4 ? 0x7f : 0x80) ? P : 0));
        set(y, now);
        return;
    }
    case 6: if (y == 6) find(5); set(y, next()); return;
    default: {
        const uint8_t a = r[A], f = r[F];
        const uint8_t keep = f & (S | Z | P);
        switch (y) {
        case 0: case 1: case 2: case 3: r[A] = rotate(y, a); r[F] = uint8_t(keep | (r[A] & (X | Y)) | (r[F] & C)); break;
        case 4: { // DAA
            int by = 0;
            bool carry = f & C;
            if (f & H || (a & 15) > 9) by = 6;
            if (carry || a > 0x99) { by |= 0x60; carry = true; }
            const auto o = uint8_t(f & N ? a - by : a + by);
            r[A] = o;
            r[F] = uint8_t(look(o) | even(o) | (f & N) | ((a ^ o) & H) | carry);
            break;
        }
        case 5: r[A] = uint8_t(~a); r[F] = uint8_t((f & (S | Z | P | C)) | H | N | (r[A] & (X | Y))); break;
        case 6: r[F] = uint8_t(keep | C | (a & (X | Y))); break;
        default: r[F] = uint8_t(keep | (f & C ? H : C) | (a & (X | Y))); break;
        }
        return;
    }
    }
    switch (z) {
    case 0: if (when(y)) { pc = pop(); time += 6; } return;
    case 1:
        if (!(y & 1)) { const int v = pop(); if (y == 6) { r[A] = uint8_t(v >> 8); r[F] = uint8_t(v); } else setWide(y >> 1, v); }
        else if (y == 1) pc = pop();
        else if (y == 3) { for (int k = 0; k < 6; ++k) std::swap(r[k], other[k]); }
        else if (y == 5) pc = hl();
        else sp = hl();
        return;
    case 2: { const auto to = nextWord(); if (when(y)) pc = to; return; }
    case 3:
        switch (y) {
        case 0: pc = nextWord(); break;
        case 2: { const int port = r[A] << 8 | next(); out(uint16_t(port), r[A], time - 4); break; }
        case 3: { const int port = r[A] << 8 | next(); r[A] = in(uint16_t(port)); break; }
        case 4: { const auto v = word(sp); setWord(sp, hl()); setHl(v); break; }
        case 5: { const auto v = pair(1); setPair(1, pair(2)); setPair(2, v); break; } // HL even with a prefix
        case 6: enabled = false; break;
        case 7: enabled = justEnabled = true; break;
        default: break;
        }
        return;
    case 4: { const auto to = nextWord(); if (when(y)) { push(pc); pc = to; time += 7; } return; }
    case 5:
        if (!(y & 1)) push(y == 6 ? uint16_t(r[A] << 8 | r[F]) : wide(y >> 1));
        else { const auto to = nextWord(); push(pc); pc = to; } // the prefixes are gone by now
        return;
    case 6: arithmetic(y, next()); return;
    default: push(pc); pc = uint16_t(y * 8); return;
    }
}

void Z80::bits() {
    const bool prefixed = index;
    if (prefixed) spot = uint16_t(*index + int8_t(next()));
    const int op = next(), x = op >> 6, y = op >> 3 & 7, z = op & 7;
    index = nullptr;
    if (!prefixed) { refresh = uint8_t((refresh & 128) | ((refresh + 1) & 127)); spot = pair(2); }
    const int from = prefixed ? 6 : z;
    uint8_t v = get(from);
    time += prefixed ? x == 1 ? 16 : 19 : z != 6 ? 8 : x == 1 ? 12 : 15;
    if (x == 1) {
        const auto o = uint8_t(v & 1 << y);
        r[F] = uint8_t((r[F] & C) | H | (o & S) | (o ? 0 : Z | P) | ((from == 6 ? prefixed ? spot >> 8 : 0 : v) & (X | Y)));
        return;
    }
    v = x == 0 ? rotate(y, v) : uint8_t(x == 2 ? v & ~(1 << y) : v | 1 << y);
    set(from, v);
    if (prefixed && z != 6) r[z] = v;
}

void Z80::extended() {
    const int op = next(), x = op >> 6, y = op >> 3 & 7, z = op & 7;
    refresh = uint8_t((refresh & 128) | ((refresh + 1) & 127));
    if (x == 2 && y >= 4 && z < 4) { block(op); return; }
    time += 8;
    if (x != 1) return;
    switch (z) {
    case 0: { time += 4; const auto v = in(pair(0)); if (y != 6) r[y] = v; r[F] = uint8_t((r[F] & C) | look(v) | even(v)); return; }
    case 1: time += 4; out(pair(0), y == 6 ? 0 : r[y], time - 4); return;
    case 2: {
        time += 7;
        const int a = pair(2), b = wide(y >> 1), carry = r[F] & C, sum = y & 1 ? a + b + carry : a - b - carry;
        const int over = y & 1 ? ~(a ^ b) & (a ^ sum) : (a ^ b) & (a ^ sum);
        r[F] = uint8_t((sum >> 8 & (S | X | Y)) | (sum & 0xffff ? 0 : Z) | ((a ^ b ^ sum) >> 8 & H) | (over & 0x8000 ? P : 0) | (y & 1 ? 0 : N) | (sum >> 16 & C));
        setPair(2, sum);
        return;
    }
    case 3: time += 12; if (y & 1) setWide(y >> 1, word(nextWord())); else setWord(nextWord(), wide(y >> 1)); return;
    case 4: { const auto v = r[A]; r[A] = 0; arithmetic(2, v); return; }
    case 5: time += 6; pc = pop(); return;
    case 6: { static constexpr uint8_t modes[8] = {0, 0, 1, 2, 0, 0, 1, 2}; mode = modes[y]; return; }
    default: {
        const uint8_t a = r[A];
        switch (y) {
        case 0: ++time; i = a; return;
        case 1: ++time; refresh = a; return;
        case 2: case 3: ++time; r[A] = y == 2 ? i : refresh; r[F] = uint8_t((r[F] & C) | look(r[A]) | (enabled ? P : 0)); return;
        case 4: case 5: {
            time += 10;
            const uint8_t was = memory[pair(2)];
            uint8_t m = 0;
            if (y == 4) { m = uint8_t(was >> 4 | a << 4); r[A] = uint8_t((a & 0xf0) | (was & 15)); }
            else { m = uint8_t(was << 4 | (a & 15)); r[A] = uint8_t((a & 0xf0) | was >> 4); }
            store(pair(2), m);
            r[F] = uint8_t((r[F] & C) | look(r[A]) | even(r[A]));
            return;
        }
        default: return;
        }
    }
    }
}

void Z80::block(int op) { // LDI and its kind
    const int by = op & 8 ? -1 : 1;
    const bool again = op & 16;
    time += 16;
    const uint16_t at = pair(2);
    bool more = false;
    switch (op & 3) {
    case 0: {
        const uint8_t v = memory[at];
        store(pair(1), v);
        setPair(1, pair(1) + by);
        setPair(0, pair(0) - 1);
        const auto n = uint8_t(v + r[A]);
        r[F] = uint8_t((r[F] & (S | Z | C)) | (pair(0) ? P : 0) | (n & X) | (n << 4 & Y));
        more = pair(0);
        break;
    }
    case 1: {
        const uint8_t v = memory[at], o = uint8_t(r[A] - v);
        const uint8_t half = (r[A] ^ v ^ o) & H;
        setPair(0, pair(0) - 1);
        const auto n = uint8_t(o - (half ? 1 : 0));
        r[F] = uint8_t((r[F] & C) | N | half | (o & S) | (o ? 0 : Z) | (pair(0) ? P : 0) | (n & X) | (n << 4 & Y));
        more = pair(0) && o;
        break;
    }
    case 2: {
        const uint8_t v = in(pair(0));
        store(at, v);
        --r[0];
        const int k = v + uint8_t(r[1] + by);
        r[F] = uint8_t(look(r[0]) | (v & 128 ? N : 0) | (k > 255 ? H | C : 0) | even(uint8_t((k & 7) ^ r[0])));
        more = r[0];
        break;
    }
    default: {
        const uint8_t v = memory[at];
        --r[0];
        out(pair(0), v, time - 4);
        const int k = v + uint8_t(r[5] + by);
        r[F] = uint8_t(look(r[0]) | (v & 128 ? N : 0) | (k > 255 ? H | C : 0) | even(uint8_t((k & 7) ^ r[0])));
        more = r[0];
        break;
    }
    }
    setPair(2, at + by);
    if (again && more) { pc = uint16_t(pc - 2); time += 5; }
}
}
