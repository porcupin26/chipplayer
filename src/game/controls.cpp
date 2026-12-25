#include "game/controls.h"
#include "game/machine.h"
#include <cctype>
#include <cstdlib>

namespace game {
namespace {
enum : int { K = Controls::Key, P2 = Controls::Other };
const std::map<std::string, int> sticks = {{"b11", Up}, {"b12", Down}, {"b13", Left}, {"b14", Right}, {"a1-", Up}, {"a1+", Down}, {"a0-", Left}, {"a0+", Right}, {"b0", B}};
}

const std::vector<Controls::Group>& Controls::groups(bool computer) {
    const auto joystick = [](int n) { return std::vector<std::pair<int, const char*>>{{Up + n, "Up"}, {Down + n, "Down"}, {Left + n, "Left"}, {Right + n, "Right"}, {B + n, "Fire"}}; };
    const auto pad = [](int n) {
        return std::vector<std::pair<int, const char*>>{{Up + n, "Up"}, {Down + n, "Down"}, {Left + n, "Left"}, {Right + n, "Right"}, {A + n, "A"}, {B + n, "B"}, {X + n, "X"}, {Y + n, "Y"},
                                                        {L + n, "L"}, {R + n, "R"}, {Select + n, "Select"}, {Start + n, "Start"}};
    };
    static const std::vector<Group> computers = {
        {"JOYSTICK 2", joystick(0)}, {"JOYSTICK 1", joystick(P2)},
        {"F KEYS", {{K + 282, "F1"}, {K + 283, "F2"}, {K + 284, "F3"}, {K + 285, "F4"}, {K + 286, "F5"}, {K + 287, "F6"}, {K + 288, "F7"}, {K + 289, "F8"}}},
        {"KEYS", {{K + 27, "RUN/STOP"}, {K + 280, "RESTORE"}, {K + 32, "SPACE"}, {K + 13, "RETURN"}, {K + 304, "SHIFT"}, {K + 306, "C="}, {K + 9, "CTRL"}, {K + 8, "INST/DEL"},
                  {K + 278, "CLR/HOME"}, {K + 96, "Left arrow"}, {K + 273, "Cursor up"}, {K + 274, "Cursor down"}, {K + 276, "Cursor left"}, {K + 275, "Cursor right"}}}};
    static const std::vector<Group> consoles = {{"PLAYER 1", pad(0)}, {"PLAYER 2", pad(P2)}};
    return computer ? computers : consoles;
}

void Controls::usual(bool computer) {
    auto& c = chosen[computer];
    c.clear();
    for (const auto& [what, pad] : sticks) { c[what] = pad; c["2." + what] = pad + P2; }
    c["k273"] = Up; c["k274"] = Down; c["k276"] = Left; c["k275"] = Right;
    if (computer) {
        c["b1"] = B; c["2.b1"] = B + P2;
        c["k306"] = c["k305"] = B;                                                                  // Ctrl
        c["k264"] = Up + P2; c["k258"] = Down + P2; c["k260"] = Left + P2; c["k262"] = Right + P2; c["k256"] = B + P2; // the number pad
        for (const int code : {27, 280, 32, 13, 304, 9, 8, 278, 96, 282, 283, 284, 285, 286, 287, 288, 289}) c[key(unsigned(code))] = K + code;
        c["k303"] = K + 304; c["k308"] = K + 306;                                                   // the other Shift, and Alt for C=
    } else {
        for (const auto& [what, pad] : std::map<std::string, int>{{"b1", A}, {"b2", Y}, {"b3", X}, {"b4", Select}, {"b6", Start}, {"b9", L}, {"b10", R}}) { c[what] = pad; c["2." + what] = pad + P2; }
        for (const auto& [letter, pad] : std::map<char, int>{{'z', B}, {'x', A}, {'c', Y}, {'v', X}, {'q', L}, {'e', R}, {'w', Up + P2}, {'s', Down + P2}, {'a', Left + P2}, {'d', Right + P2},
                                                             {'f', B + P2}, {'g', A + P2}, {'r', Select + P2}, {'t', Start + P2}}) c[key(unsigned(letter))] = pad;
        c["k13"] = Start; c["k304"] = c["k303"] = Select; c["k306"] = c["k305"] = B;
    }
}

std::string Controls::called(const std::string& what) {
    if (what.rfind("2.", 0) == 0) return "2nd: " + called(what.substr(2));
    if (what.empty()) return {};
    const int n = std::atoi(what.c_str() + 1);
    if (what[0] == 'a') return std::string(n == 0 || n == 1 ? "Stick" : n == 2 || n == 3 ? "Right stick" : "Trigger") +
        (n > 3 ? n == 4 ? " left" : " right" : n % 2 ? what.back() == '-' ? " up" : " down" : what.back() == '-' ? " left" : " right");
    if (what[0] == 'b') {
        static const char* const buttons[] = {"Button A", "Button B", "Button X", "Button Y", "Back", "Guide", "Start", "Left stick", "Right stick", "L1", "R1", "Pad up", "Pad down", "Pad left", "Pad right"};
        return n < 15 ? buttons[n] : "Button " + std::to_string(n + 1);
    }
    static const std::map<int, const char*> keys = {{8, "Backspace"}, {9, "Tab"}, {13, "Enter"}, {27, "Esc"}, {32, "Space"}, {127, "Delete"}, {271, "Keypad Enter"}, {273, "Up"}, {274, "Down"}, {275, "Right"},
        {276, "Left"}, {277, "Insert"}, {278, "Home"}, {279, "End"}, {280, "Page Up"}, {281, "Page Down"}, {303, "Right Shift"}, {304, "Shift"}, {305, "Right Ctrl"}, {306, "Ctrl"}, {307, "Right Alt"}, {308, "Alt"}};
    if (const auto k = keys.find(n); k != keys.end()) return k->second;
    if (n >= 256 && n < 266) return "Keypad " + std::to_string(n - 256);
    if (n >= 282 && n < 294) return "F" + std::to_string(n - 281);
    return n > 32 && n < 127 ? std::string(1, char(std::toupper(n))) : "Key " + std::to_string(n);
}

std::string Controls::names(bool computer, int pad, bool keyboard) const {
    std::string all;
    for (const auto& [what, holds] : chosen[computer]) if (holds == pad && (what[0] == 'k') == keyboard) all += (all.empty() ? "" : ", ") + called(what);
    return all;
}
void Controls::choose(bool computer, int pad, const std::string& what) {
    auto& c = chosen[computer];
    for (auto i = c.begin(); i != c.end();) i = i->second == pad && (i->first[0] == 'k') == (what[0] == 'k') ? c.erase(i) : std::next(i);
    c[what] = pad;
}
int Controls::find(bool computer, const std::string& what) const {
    const auto i = chosen[computer].find(what);
    return i == chosen[computer].end() ? -1 : i->second;
}

void Controls::hold(Machine& m, bool computer, const std::string& what, bool down) {
    if (down) { if (const int pad = find(computer, what); pad >= 0) hold(m, pad, what, true); return; }
    std::vector<int> pads; // what it stands for may have changed meanwhile
    for (const auto& [pad, all] : holding) if (all.count(what)) pads.push_back(pad);
    for (const int pad : pads) hold(m, pad, what, false);
}
void Controls::hold(Machine& m, int pad, const std::string& what, bool down) {
    auto& all = holding[pad];
    if (down) all.insert(what); else all.erase(what);
    if (pad >= Key) m.key(unsigned(pad - Key), !all.empty());
    else m.hold(Pad(pad % Other), !all.empty(), (pad >= Other) != swapped ? 1 : 0);
}
void Controls::release(Machine& m) {
    holding.clear();
    m.releaseAll();
}

core::Json Controls::save() const {
    auto j = core::Json::object();
    for (const bool computer : {false, true}) {
        auto all = core::Json::array();                                                            // pairs, as a reader of objects does not tell their keys
        for (const auto& [what, pad] : chosen[computer]) all.items.push_back(core::Json::object().set("by", what).set("holds", pad));
        j.set(computer ? "computers" : "consoles", all);
    }
    return j;
}
void Controls::load(const core::Json& j) {
    for (const bool computer : {false, true}) {
        const auto& all = j[computer ? "computers" : "consoles"];
        if (!all.is(core::Json::Array)) continue;
        std::map<std::string, int> read;
        for (const auto& i : all.items) {
            const auto by = i["by"].text();
            const int pad = int(i["holds"].num(-1));
            bool known = false;
            for (const auto& g : groups(computer)) for (const auto& r : g.rows) known = known || r.first == pad;
            if (known && by.size() > 1 && by.size() < 12) read[by] = pad;
        }
        chosen[computer] = read;
    }
}
}
