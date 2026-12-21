// A small JSON reader and writer, for the settings and for what a tune server answers.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace core {
class Json {
public:
    enum Type { Null, Bool, Number, String, Array, Object };
    Json() = default;
    Json(bool b) : type(Bool), number(b) {}
    Json(double n) : type(Number), number(n) {}
    Json(int n) : type(Number), number(n) {}
    Json(std::string s) : type(String), string(std::move(s)) {}
    Json(const char* s) : type(String), string(s) {}
    static Json object() { Json j; j.type = Object; return j; }
    static Json array() { Json j; j.type = Array; return j; }

    // False when the text is not JSON.
    static bool parse(const std::string& text, Json& out);
    std::string dump() const;

    bool is(Type t) const { return type == t; }
    const Json& operator[](const std::string& key) const; // null when there is none
    Json& set(const std::string& key, Json value) { type = Object; members[key] = std::move(value); return *this; }
    std::string text(const std::string& otherwise = "") const { return type == String ? string : otherwise; }
    double num(double otherwise = 0) const { return type == Number ? number : otherwise; }
    bool truth(bool otherwise = false) const { return type == Bool ? number != 0 : otherwise; }
    std::vector<Json> items;             // of an array

private:
    Type type = Null;
    double number = 0;
    std::string string;
    std::map<std::string, Json> members;
    friend struct JsonReader;
};
}
