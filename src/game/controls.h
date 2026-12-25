// What holds a joystick's directions and buttons, or a key a computer has: keys of a keyboard, and parts of a gamepad.
#pragma once
#include "core/json.h"
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace game {

class Machine;

class Controls {
public:
    // What can be held: libretro's numbers for a pad's buttons, from 100 on those of the other player, and from 1000 on
    // libretro's codes for the keys of a computer.
    enum : int { Other = 100, Key = 1000 };
    struct Group { const char* title; std::vector<std::pair<int, const char*>> rows; };
    static const std::vector<Group>& groups(bool computer);

    // What holds it: "k32" is a key, by libretro's code; "b0" a gamepad's button, "a1-" an axis and its way, by SDL's numbers;
    // "2.b0" is on the second gamepad.
    static std::string key(unsigned code) { return "k" + std::to_string(code); }
    static std::string called(const std::string& what);
    std::string names(bool computer, int pad, bool keyboard) const;
    void choose(bool computer, int pad, const std::string& what); // and no longer what held it before
    void usual(bool computer);
    Controls() { usual(true); usual(false); }

    int find(bool computer, const std::string& what) const;       // -1: nothing
    // A control is held as long as anything that stands for it is.
    void hold(Machine&, bool computer, const std::string& what, bool down);
    void hold(Machine&, int pad, const std::string& what, bool down);
    void release(Machine&);
    bool held(int pad) const { const auto h = holding.find(pad); return h != holding.end() && !h->second.empty(); }
    bool swapped = false;                                         // the joysticks in the two ports

    core::Json save() const;
    void load(const core::Json&);

private:
    std::map<std::string, int> chosen[2];                         // consoles, computers
    std::map<int, std::set<std::string>> holding;
};
}
