#include "arcade/western.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <utility>

namespace ar {
std::string western(const std::string& d, bool utf8) {
    std::string s;
    int lost = 0;
    if (utf8) {
        for (size_t i = 0; i < d.size();) {
            const auto c = uint8_t(d[i]);
            const size_t n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
            uint32_t code = c < 0x80 ? c : c & (0x7f >> n);
            for (size_t k = 1; k < n; ++k) code = code << 6 | (i + k < d.size() ? uint8_t(d[i + k]) & 0x3f : 0);
            if (code >= 0xff01 && code < 0xff5f) code -= 0xfee0; // the wide forms
            if (code == 0x3000 || code < 0x20) code = ' ';
            if (code < 0x7f) s += char(code);
            else if (code >= 0xa0 && code < 0x180) s += d.substr(i, n);
            else ++lost;
            i += n;
        }
    } else for (size_t i = 0; i < d.size(); ++i) {
        const int c = uint8_t(d[i]);
        if (c < 0x7f) { s += c < 0x20 ? ' ' : char(c); continue; }
        if (c >= 0xa0 && c < 0xe0) { ++lost; continue; } // narrow kana
        const int next = i + 1 < d.size() ? uint8_t(d[++i]) : 0;
        if (c == 0x82 && next >= 0x4f && next <= 0x58) s += char('0' + next - 0x4f);
        else if (c == 0x82 && next >= 0x60 && next <= 0x79) s += char('A' + next - 0x60);
        else if (c == 0x82 && next >= 0x81 && next <= 0x9a) s += char('a' + next - 0x81);
        else if (c == 0x81) {
            static constexpr std::pair<int, char> signs[] = {{0x40, ' '}, {0x43, ','}, {0x44, '.'}, {0x46, ':'}, {0x47, ';'}, {0x48, '?'}, {0x49, '!'}, {0x5e, '/'}, {0x60, '~'}, {0x65, '\''}, {0x66, '\''}, {0x67, '"'}, {0x68, '"'},
                {0x69, '('}, {0x6a, ')'}, {0x6d, '['}, {0x6e, ']'}, {0x75, '"'}, {0x76, '"'}, {0x77, '"'}, {0x78, '"'}, {0x7b, '+'}, {0x7c, '-'}, {0x5b, '-'}, {0x5c, '-'}, {0x5d, '-'}, {0x81, '='}, {0x93, '%'}, {0x94, '#'}, {0x95, '&'}, {0x96, '*'}};
            for (const auto& [code, sign] : signs) if (code == next) s += sign;
        } else ++lost;
    }
    std::string tidy;
    for (char c : s) if (c != ' ' || (!tidy.empty() && tidy.back() != ' ')) tidy += c;
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    const auto letters = std::count_if(tidy.begin(), tidy.end(), [](unsigned char c) { return std::isalnum(c) != 0; });
    return letters >= 2 && letters > 2 * lost ? tidy : "";
}
}
