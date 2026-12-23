#include "arcade/cpugb.h"

namespace ar {
void CpuGb::arithmetic(int what, uint8_t v) {
    const int a = r[A];
    if (what > 3 && what < 7) {
        r[A] = uint8_t(what == 4 ? a & v : what == 5 ? a ^ v : a | v);
        r[F] = uint8_t((r[A] ? 0 : Z) | (what == 4 ? H : 0));
        return;
    }
    const bool minus = what > 1, carry = (what == 1 || what == 3) && r[F] & C;
    const int sum = minus ? a - v - carry : a + v + carry;
    r[F] = uint8_t((uint8_t(sum) ? 0 : Z) | (minus ? N : 0) | ((a ^ v ^ sum) & 16 ? H : 0) | (sum & 0x100 ? C : 0));
    if (what != 7) r[A] = uint8_t(sum);
}
uint8_t CpuGb::rotate(int what, uint8_t v) {
    const int carry = r[F] & C ? 1 : 0;
    int o = 0, c = 0;
    switch (what) {
    case 0: o = v << 1 | v >> 7; c = v >> 7; break;
    case 1: o = v >> 1 | v << 7; c = v & 1; break;
    case 2: o = v << 1 | carry; c = v >> 7; break;
    case 3: o = v >> 1 | carry << 7; c = v & 1; break;
    case 4: o = v << 1; c = v >> 7; break;
    case 5: o = v >> 1 | (v & 128); c = v & 1; break;
    case 6: o = v << 4 | v >> 4; break;
    default: o = v >> 1; c = v & 1; break;
    }
    r[F] = uint8_t((uint8_t(o) ? 0 : Z) | (c ? C : 0));
    return uint8_t(o);
}

void CpuGb::step() {
    if (halted) { time += 4; return; }
    const int op = next(), x = op >> 6, y = op >> 3 & 7, z = op & 7;
    const auto when = [&](int n) { return bool(r[F] & (n & 2 ? C : Z)) == bool(n & 1); };
    if (x == 1) { if (op == 0x76) halted = true; else set(y, get(z)); return; }
    if (x == 2) { arithmetic(y, get(z)); return; }
    if (x == 0) switch (z) {
    case 0:
        if (y == 0) return;
        if (y == 1) { const auto at = nextWord(); write(at, uint8_t(sp)); write(uint16_t(at + 1), uint8_t(sp >> 8)); time += 8; return; }
        if (y == 2) { ++pc; return; }
        { const auto by = int8_t(next()); if (y == 3 || when(y - 4)) { pc = uint16_t(pc + by); time += 4; } }
        return;
    case 1:
        if (!(y & 1)) { const auto v = nextWord(); if (y == 6) sp = v; else setPair(y >> 1, v); return; }
        { const int a = pair(2), b = y == 7 ? sp : pair(y >> 1), sum = a + b; r[F] = uint8_t((r[F] & Z) | ((a ^ b ^ sum) & 0x1000 ? H : 0) | (sum > 0xffff ? C : 0)); setPair(2, sum); time += 4; }
        return;
    case 2: {
        const int at = y < 4 ? pair(y >> 1) : pair(2);
        if (y & 1) r[A] = read(uint16_t(at)); else write(uint16_t(at), r[A]);
        if (y > 3) setPair(2, y < 6 ? at + 1 : at - 1);
        time += 4;
        return;
    }
    case 3: { const int by = y & 1 ? -1 : 1; if (y > 5) sp = uint16_t(sp + by); else setPair(y >> 1, pair(y >> 1) + by); time += 4; return; }
    case 4: { const auto v = uint8_t(get(y) + 1); r[F] = uint8_t((r[F] & C) | (v ? 0 : Z) | (v & 15 ? 0 : H)); set(y, v); return; }
    case 5: { const auto v = uint8_t(get(y) - 1); r[F] = uint8_t((r[F] & C) | (v ? 0 : Z) | N | ((v & 15) == 15 ? H : 0)); set(y, v); return; }
    case 6: { const auto v = next(); set(y, v); return; }
    default:
        switch (y) {
        case 0: case 1: case 2: case 3: r[A] = rotate(y, r[A]); r[F] &= C; return;
        case 4: {
            int by = 0;
            bool carry = r[F] & C;
            if (r[F] & H || (!(r[F] & N) && (r[A] & 15) > 9)) by = 6;
            if (carry || (!(r[F] & N) && r[A] > 0x99)) { by |= 0x60; carry = true; }
            r[A] = uint8_t(r[F] & N ? r[A] - by : r[A] + by);
            r[F] = uint8_t((r[F] & N) | (r[A] ? 0 : Z) | (carry ? C : 0));
            return;
        }
        case 5: r[A] = uint8_t(~r[A]); r[F] |= N | H; return;
        case 6: r[F] = uint8_t((r[F] & Z) | C); return;
        default: r[F] = uint8_t((r[F] & (Z | C)) ^ C); return;
        }
    }
    switch (z) {
    case 0:
        if (y < 4) { time += 4; if (when(y)) { pc = pop(); time += 12; } return; }
        if (y == 4) { const int at = next(); write(uint16_t(0xff00 | at), r[A]); time += 4; return; }
        if (y == 6) { const int at = next(); r[A] = read(uint16_t(0xff00 | at)); time += 4; return; }
        { const int by = int8_t(next()), sum = sp + by; r[F] = uint8_t(((sp ^ by ^ sum) & 16 ? H : 0) | ((sp ^ by ^ sum) & 256 ? C : 0)); if (y == 5) { sp = uint16_t(sum); time += 8; } else { setPair(2, sum); time += 4; } }
        return;
    case 1:
        if (!(y & 1)) { const auto v = pop(); if (y == 6) { r[A] = uint8_t(v >> 8); r[F] = uint8_t(v & 0xf0); } else setPair(y >> 1, v); time += 8; return; }
        if (y == 1 || y == 3) { pc = pop(); if (y == 3) enabled = true; time += 12; return; }
        if (y == 5) pc = pair(2); else { sp = pair(2); time += 4; }
        return;
    case 2:
        if (y < 4) { const auto to = nextWord(); if (when(y)) { pc = to; time += 4; } return; }
        { const auto at = y & 1 ? nextWord() : uint16_t(0xff00 | r[1]); if (y < 6) write(at, r[A]); else r[A] = read(at); time += 4; }
        return;
    case 3:
        if (y == 0) { pc = nextWord(); time += 4; }
        else if (y == 1) {
            const int code = next(), how = code >> 6, bit = code >> 3 & 7, n = code & 7;
            const uint8_t v = get(n);
            if (how == 0) set(n, rotate(bit, v));
            else if (how == 1) r[F] = uint8_t((r[F] & C) | H | (v >> bit & 1 ? 0 : Z));
            else set(n, uint8_t(how == 2 ? v & ~(1 << bit) : v | 1 << bit));
        } else if (y == 6) enabled = false;
        else if (y == 7) enabled = true;
        return;
    case 4: if (y < 4) { const auto to = nextWord(); if (when(y)) { push(pc); pc = to; time += 12; } } return;
    case 5:
        if (!(y & 1)) { push(y == 6 ? uint16_t(r[A] << 8 | r[F]) : pair(y >> 1)); time += 12; }
        else if (y == 1) { const auto to = nextWord(); push(pc); pc = to; time += 12; }
        return;
    case 6: arithmetic(y, next()); return;
    default: push(pc); pc = uint16_t(y * 8); time += 12; return;
    }
}
}
