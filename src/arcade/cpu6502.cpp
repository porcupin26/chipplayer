#include "arcade/cpu6502.h"

namespace ar {
namespace {
enum { Implied, Immediate, Zero, ZeroX, ZeroY, Absolute, AbsoluteX, AbsoluteY, IndirectX, IndirectY, Indirect };
// By the lower five bits of the instruction, as the 6502 is built
constexpr uint8_t modes[32] = {Immediate, IndirectX, Immediate, IndirectX, Zero, Zero, Zero, Zero, Implied, Immediate, Implied, Immediate, Absolute, Absolute, Absolute, Absolute,
    Implied, IndirectY, Implied, IndirectY, ZeroX, ZeroX, ZeroX, ZeroX, Implied, AbsoluteY, Implied, AbsoluteY, AbsoluteX, AbsoluteX, AbsoluteX, AbsoluteX};
constexpr uint8_t slow[] = {2, 2, 3, 4, 4, 4, 4, 4, 6, 5, 5};   // cycles to read with each of them
constexpr uint8_t hucs[] = {2, 2, 4, 4, 4, 5, 5, 5, 7, 7, 7};
}

void Cpu6502::interrupt(uint16_t vector) {
    push(uint8_t(pc >> 8));
    push(uint8_t(pc));
    push(uint8_t(p & ~B));
    p = uint8_t((p | I) & ~(huc ? D | T : 0));
    pc = word(vector);
    time += huc ? 8 : 7;
}

void Cpu6502::add(uint8_t v) {
    const int carry = p & C, sum = a + v + carry;
    if (huc && p & D) {
        int low = (a & 15) + (v & 15) + carry, high = (a >> 4) + (v >> 4);
        if (low > 9) { low += 6; ++high; }
        if (high > 9) high += 6;
        flag(C, high > 15);
        a = uint8_t(high << 4 | (low & 15));
        look(a);
        ++time;
        return;
    }
    flag(V, ~(a ^ v) & (a ^ sum) & 0x80);
    flag(C, sum > 255);
    look(a = uint8_t(sum));
}
void Cpu6502::subtract(uint8_t v) {
    if (!(huc && p & D)) { add(uint8_t(~v)); return; }
    int low = (a & 15) - (v & 15) - !(p & C), high = (a >> 4) - (v >> 4);
    if (low < 0) { low -= 6; --high; }
    flag(C, high >= 0);
    if (high < 0) high -= 6;
    a = uint8_t(high << 4 | (low & 15));
    look(a);
    ++time;
}
uint8_t Cpu6502::shift(int what, uint8_t v) {
    const int carry = p & C;
    const bool left = what < 2;
    flag(C, left ? v & 0x80 : v & 1);
    v = uint8_t(what == 0 ? v << 1 : what == 1 ? v << 1 | carry : what == 2 ? v >> 1 : v >> 1 | carry << 7);
    look(v);
    return v;
}
void Cpu6502::branch(bool yes) {
    const auto by = int8_t(next());
    time += 2;
    if (!yes) return;
    const auto to = uint16_t(pc + by);
    time += huc ? 2 : 1 + ((to ^ pc) >> 8 != 0);
    pc = to;
}

uint16_t Cpu6502::place(int how, bool writes) {
    time += huc ? hucs[how] : slow[how];
    const auto moved = [&](uint16_t from, int by) { // over the edge of a page the 6502 needs longer
        const auto to = uint16_t(from + by);
        if (!huc && (writes || (from ^ to) >> 8)) ++time;
        return to;
    };
    switch (how) {
    case Immediate: return pc++;
    case Zero: return uint16_t(zero() | next());
    case ZeroX: return uint16_t(zero() | uint8_t(next() + x));
    case ZeroY: return uint16_t(zero() | uint8_t(next() + y));
    case Absolute: return nextWord();
    case AbsoluteX: return moved(nextWord(), x);
    case AbsoluteY: return moved(nextWord(), y);
    case IndirectX: return wordInZero(uint8_t(next() + x));
    case IndirectY: return moved(wordInZero(next()), y);
    case Indirect: return wordInZero(next());
    default: return pc;
    }
}

void Cpu6502::alu(int what, uint8_t v) {
    if (huc && p & T && (what < 3 || what == 3)) { // after SET the memory at X takes the place of A
        const uint8_t kept = a;
        const auto at = uint16_t(zero() | x);
        a = read(at);
        p &= uint8_t(~T);
        alu(what, v);
        write(at, a);
        a = kept;
        time += 3;
        return;
    }
    switch (what) {
    case 0: look(a |= v); break;
    case 1: look(a &= v); break;
    case 2: look(a ^= v); break;
    case 3: add(v); break;
    case 5: look(a = v); break;
    case 6: compare(a, v); break;
    default: subtract(v); break;
    }
}

void Cpu6502::step() {
    const int op = next();
    if (huc) { if (extra(op)) { if (op != 0xf4) p &= uint8_t(~T); return; } }
    const int row = op >> 5, low = op & 3, how = modes[op & 31];
    const bool wasT = p & T;
    switch (op) { // those outside of the pattern
    case 0x00: ++pc; push(uint8_t(pc >> 8)); push(uint8_t(pc)); push(uint8_t(p | B | (huc ? 0 : 0x20))); p |= I; if (huc) p &= uint8_t(~(D | T)); pc = word(huc ? 0xfff6 : 0xfffe); time += huc ? 8 : 7; return;
    case 0x20: { const auto to = nextWord(); push(uint8_t((pc - 1) >> 8)); push(uint8_t(pc - 1)); pc = to; time += huc ? 7 : 6; return; }
    case 0x40: p = uint8_t(pull() & (huc ? 0xff : ~B)); { const int l = pull(); pc = uint16_t(l | pull() << 8); } time += huc ? 7 : 6; return;
    case 0x60: { const int l = pull(); pc = uint16_t((l | pull() << 8) + 1); time += huc ? 7 : 6; return; }
    case 0x4c: pc = nextWord(); time += huc ? 4 : 3; return;
    case 0x6c: { const auto at = nextWord(); const int l = read(at); pc = uint16_t(l | read(huc ? uint16_t(at + 1) : uint16_t((at & 0xff00) | uint8_t(at + 1))) << 8); time += huc ? 7 : 5; return; }
    case 0x08: push(uint8_t(p | B | (huc ? 0 : 0x20))); time += 3; return;
    case 0x28: p = uint8_t(pull() & (huc ? 0xff : ~B)); time += 4; return;
    case 0x48: push(a); time += 3; return;
    case 0x68: look(a = pull()); time += 4; if (huc) p &= uint8_t(~T); return;
    case 0x88: look(--y); break;
    case 0xa8: look(y = a); break;
    case 0xc8: look(++y); break;
    case 0xe8: look(++x); break;
    case 0xca: look(--x); break;
    case 0x8a: look(a = x); break;
    case 0xaa: look(x = a); break;
    case 0x9a: s = x; break;
    case 0xba: look(x = s); break;
    case 0x98: look(a = y); break;
    case 0x18: case 0x38: flag(C, op & 0x20); break;
    case 0x58: case 0x78: flag(I, op & 0x20); break;
    case 0xd8: case 0xf8: flag(D, op & 0x20); break;
    case 0xb8: flag(V, false); break;
    case 0xea: break;
    case 0x0a: case 0x2a: a = shift(op >> 5, a); break;
    case 0x4a: case 0x6a: a = shift(op >> 5, a); break;
    default:
        if ((op & 0x1f) == 0x10) { static constexpr uint8_t of[4] = {N, V, C, Z}; branch(bool(p & of[op >> 6]) == bool(op & 0x20)); if (huc) p &= uint8_t(~T); return; }
        if (low == 1) {
            if (op == 0x89 && !huc) { ++pc; time += 2; return; }
            if (row == 4) { write(place(how, true), a); break; }
            alu(row, read(place(how, false)));
            if (wasT) p &= uint8_t(~T);
            return;
        }
        if (low == 0) {
            if (op == 0x24 || op == 0x2c) { const uint8_t v = read(place(how, false)); p = uint8_t((p & ~(N | V | Z)) | (v & (N | V)) | (a & v ? 0 : Z)); break; }
            if (op == 0x84 || op == 0x94 || op == 0x8c) { write(place(how, true), y); break; }
            if (op == 0xa0 || op == 0xa4 || op == 0xb4 || op == 0xac || op == 0xbc) { look(y = read(place(how, false))); break; }
            if (op == 0xc0 || op == 0xc4 || op == 0xcc) { compare(y, read(place(how, false))); break; }
            if (op == 0xe0 || op == 0xe4 || op == 0xec) { compare(x, read(place(how, false))); break; }
            if (huc) { time += 2; return; }
            if (how == Implied) { time += 2; return; }
            if (op == 0x9c) { write(place(AbsoluteX, true), y & uint8_t((pc >> 8) + 1)); return; }
            read(place(how, false)); // does nothing
            return;
        }
        if (low == 2) {
            const int m = (row == 4 || row == 5) && how == ZeroX ? ZeroY : (row == 5 && how == AbsoluteX) ? AbsoluteY : how;
            if (op == 0xa2 || (row == 5 && m != Implied && m != Immediate)) { look(x = read(place(m, false))); break; }
            if (op == 0x86 || op == 0x96 || op == 0x8e) { write(place(m, true), x); break; }
            if (how == Immediate) { ++pc; time += 2; return; }
            if (how == Implied || row == 4) { time += 2; return; }
            const auto at = place(m, true);
            const uint8_t v = read(at);
            uint8_t o = 0;
            if (row < 4) o = shift(row, v); else look(o = uint8_t(row == 6 ? v - 1 : v + 1));
            write(at, o);
            time += 2;
            break;
        }
        if (huc) { time += 2; return; }
        // Two instructions in one, which nobody meant to be there
        switch (op) {
        case 0x0b: case 0x2b: look(a &= next()); flag(C, a & 0x80); time += 2; return;
        case 0x4b: a &= next(); a = shift(2, a); time += 2; return;
        case 0x6b: a &= next(); a = uint8_t(a >> 1 | (p & C) << 7); look(a); flag(C, a & 0x40); flag(V, (a >> 6 ^ a >> 5) & 1); time += 2; return;
        case 0x8b: a = uint8_t(x & next()); look(a); time += 2; return;
        case 0xab: look(a = x = next()); time += 2; return;
        case 0xcb: { const int d = (a & x) - next(); flag(C, d >= 0); look(x = uint8_t(d)); time += 2; return; }
        case 0xeb: add(uint8_t(~next())); time += 2; return;
        case 0x9b: case 0x9f: case 0x93: case 0xbb: place(how == AbsoluteX ? AbsoluteY : how, true); return;
        default: break;
        }
        const int m = (row == 4 || row == 5) ? how == ZeroX ? ZeroY : how == AbsoluteX ? AbsoluteY : how : how;
        if (row == 4) { write(place(m, true), a & x); return; }
        if (row == 5) { look(a = x = read(place(m, false))); return; }
        const auto at = place(m, true);
        uint8_t v = read(at);
        time += 2;
        if (row < 4) { v = shift(row, v); write(at, v); if (row == 0) look(a |= v); else if (row == 1) look(a &= v); else if (row == 2) look(a ^= v); else add(v); }
        else { v = uint8_t(row == 6 ? v - 1 : v + 1); write(at, v); if (row == 6) compare(a, v); else add(uint8_t(~v)); }
        return;
    }
    if (how == Implied || (op & 0x1f) == 0x0a) time += 2;
    if (huc) p &= uint8_t(~T);
}

bool Cpu6502::extra(int op) {
    const auto test = [&](uint8_t with, uint8_t v) { p = uint8_t((p & ~(N | V | Z)) | (v & (N | V)) | (with & v ? 0 : Z)); };
    if ((op & 7) == 7) {
        const auto bit = uint8_t(1 << (op >> 4 & 7));
        const auto at = uint16_t(zero() | next());
        const uint8_t v = read(at);
        if (op & 8) { time += 4; branch(bool(v & bit) == bool(op & 0x80)); } // BBR, BBS
        else { write(at, uint8_t(op & 0x80 ? v | bit : v & ~bit)); time += 7; } // RMB, SMB
        return true;
    }
    if ((op & 0x1f) == 0x12) { // through the zero page, without an index
        const int row = op >> 5;
        if (row == 4) write(place(Indirect, true), a); else alu(row, read(place(Indirect, false)));
        return true;
    }
    switch (op) {
    case 0x02: { const auto k = x; x = y; y = k; time += 3; return true; }         // SXY
    case 0x22: { const auto k = a; a = x; x = k; time += 3; return true; }         // SAX
    case 0x42: { const auto k = a; a = y; y = k; time += 3; return true; }         // SAY
    case 0x62: a = 0; time += 2; return true;
    case 0x82: x = 0; time += 2; return true;
    case 0xc2: y = 0; time += 2; return true;
    case 0x03: case 0x13: case 0x23: video(op >> 4, next()); time += 5; return true; // ST0 to ST2
    case 0x43: { const uint8_t which = next(); for (int i = 0; i < 8; ++i) if (which >> i & 1) a = bank[i]; time += 4; return true; } // TMA
    case 0x53: { const uint8_t which = next(); for (int i = 0; i < 8; ++i) if (which >> i & 1) bank[i] = a; time += 5; return true; } // TAM
    case 0x44: { const auto by = int8_t(next()); push(uint8_t((pc - 1) >> 8)); push(uint8_t(pc - 1)); pc = uint16_t(pc + by); time += 8; return true; } // BSR
    case 0x80: branch(true); return true;
    case 0x54: case 0xd4: time += 3; return true;                                   // the speed: tunes always run at the higher one
    case 0xf4: p |= T; time += 2; return true;                                      // SET
    case 0x1a: look(++a); time += 2; return true;
    case 0x3a: look(--a); time += 2; return true;
    case 0x5a: push(y); time += 3; return true;
    case 0x7a: look(y = pull()); time += 4; return true;
    case 0xda: push(x); time += 3; return true;
    case 0xfa: look(x = pull()); time += 4; return true;
    case 0x64: write(place(Zero, true), 0); return true;
    case 0x74: write(place(ZeroX, true), 0); return true;
    case 0x9c: write(place(Absolute, true), 0); return true;
    case 0x9e: write(place(AbsoluteX, true), 0); return true;
    case 0x34: test(a, read(place(ZeroX, false))); return true;
    case 0x3c: test(a, read(place(AbsoluteX, false))); return true;
    case 0x89: test(a, read(place(Immediate, false))); return true;
    case 0x04: case 0x0c: case 0x14: case 0x1c: { // TSB, TRB
        const auto at = place(op & 8 ? Absolute : Zero, true);
        const uint8_t v = read(at);
        test(a, v);
        write(at, uint8_t(op & 16 ? v & ~a : v | a));
        time += 2;
        return true;
    }
    case 0x83: case 0x93: case 0xa3: case 0xb3: { // TST
        const uint8_t with = next();
        const auto at = place(op == 0x83 ? Zero : op == 0x93 ? Absolute : op == 0xa3 ? ZeroX : AbsoluteX, false);
        test(with, read(at));
        time += 3;
        return true;
    }
    case 0x7c: pc = word(uint16_t(nextWord() + x)); time += 7; return true;
    case 0x73: case 0xc3: case 0xd3: case 0xe3: case 0xf3: move(op); return true;
    default: return false;
    }
}

void Cpu6502::move(int op) { // a whole block in one instruction
    uint16_t from = nextWord(), to = nextWord();
    const auto n = nextWord();
    int left = n ? n : 65536;
    time += 17 + 6 * uint64_t(left);
    for (int k = 0; left; --left, ++k) {
        write(to, read(from));
        switch (op) {
        case 0x73: ++from; ++to; break;                       // TII
        case 0xc3: --from; --to; break;                       // TDD
        case 0xd3: ++from; break;                             // TIN
        case 0xe3: ++from; to = uint16_t(k & 1 ? to - 1 : to + 1); break;   // TIA
        default: from = uint16_t(k & 1 ? from - 1 : from + 1); ++to; break; // TAI
        }
    }
}
}
