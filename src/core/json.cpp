#include "core/json.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <locale>
#include <sstream>

namespace core {
struct JsonReader {
    const char *p, *end;
    int depth = 0;

    void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
    bool word(const char* w) {
        const size_t n = std::strlen(w);
        if (size_t(end - p) < n || std::memcmp(p, w, n)) return false;
        p += n;
        return true;
    }
    static void put(std::string& s, uint32_t c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xe0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xf0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    bool hex(uint32_t& c) {
        if (end - p < 4) return false;
        c = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = *p++;
            c = c << 4 | uint32_t(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 99);
            if (c > 0xffff) return false;
        }
        return true;
    }
    bool string(std::string& s) {
        if (p >= end || *p != '"') return false;
        for (++p; p < end && *p != '"';) {
            if (*p != '\\') { s += *p++; continue; }
            if (++p >= end) return false;
            const char c = *p++;
            uint32_t code = 0, low = 0;
            switch (c) {
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
            case 'r': s += '\r'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case '"': case '\\': case '/': s += c; break;
            case 'u':
                if (!hex(code)) return false;
                if (code >= 0xd800 && code < 0xdc00) {
                    if (end - p < 6 || p[0] != '\\' || p[1] != 'u') { put(s, 0xfffd); break; }
                    p += 2;
                    if (!hex(low)) return false;
                    code = low >= 0xdc00 && low < 0xe000 ? 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00) : 0xfffd;
                } else if (code >= 0xdc00 && code < 0xe000) code = 0xfffd;
                put(s, code);
                break;
            default: return false;
            }
        }
        if (p >= end) return false;
        ++p;
        return true;
    }
    bool value(Json& out) {
        if (++depth > 64) return false;
        const bool good = inner(out);
        --depth;
        space();
        return good;
    }
    bool inner(Json& out) {
        space();
        if (p >= end) return false;
        if (*p == '{') {
            out.type = Json::Object;
            ++p; space();
            if (p < end && *p == '}') { ++p; return true; }
            for (;;) {
                std::string key;
                space();
                if (!string(key)) return false;
                space();
                if (p >= end || *p++ != ':' || !value(out.members[key]) || p >= end) return false;
                if (*p == ',') { ++p; continue; }
                return *p++ == '}';
            }
        }
        if (*p == '[') {
            out.type = Json::Array;
            ++p; space();
            if (p < end && *p == ']') { ++p; return true; }
            for (;;) {
                out.items.emplace_back();
                if (!value(out.items.back()) || p >= end) return false;
                if (*p == ',') { ++p; continue; }
                return *p++ == ']';
            }
        }
        if (*p == '"') { out.type = Json::String; return string(out.string); }
        if (word("true")) { out = Json(true); return true; }
        if (word("false")) { out = Json(false); return true; }
        if (word("null")) { out = Json(); return true; }
        std::string digits;
        while (p < end && (std::strchr("+-.eE", *p) || (*p >= '0' && *p <= '9')) && *p) digits += *p++;
        std::istringstream in(digits);
        in.imbue(std::locale::classic()); // a comma is never the decimal point here
        double n = 0;
        if (digits.empty() || !(in >> n) || !in.eof() || !std::isfinite(n)) return false;
        out = Json(n);
        return true;
    }
};

bool Json::parse(const std::string& text, Json& out) {
    JsonReader r{text.data(), text.data() + text.size()};
    if (text.size() >= 3 && !text.compare(0, 3, "\xef\xbb\xbf")) r.p += 3;
    Json next;
    if (!r.value(next) || r.p != r.end) return false;
    out = std::move(next);
    return true;
}

const Json& Json::operator[](const std::string& key) const {
    static const Json nothing;
    const auto it = members.find(key);
    return it == members.end() ? nothing : it->second;
}

static std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 32) { char code[8]; std::snprintf(code, sizeof code, "\\u%04x", c); out += code; }
        else out += c;
    }
    return out + "\"";
}

std::string Json::dump() const {
    switch (type) {
    case Null: return "null";
    case Bool: return number != 0 ? "true" : "false";
    case Number: {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(10);
        out << number;
        return out.str();
    }
    case String: return quoted(string);
    case Array: {
        std::string s = "[";
        for (const auto& i : items) s += (s.size() > 1 ? ", " : "") + i.dump();
        return s + "]";
    }
    case Object: {
        std::string s = "{";
        for (const auto& [k, v] : members) s += (s.size() > 1 ? ",\n  " : "\n  ") + quoted(k) + ": " + v.dump();
        return s + "\n}\n";
    }
    }
    return "null";
}
}
