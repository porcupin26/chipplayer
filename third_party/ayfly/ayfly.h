// ChipPlayer: stands in for ayfly's own header. It has what the players need, tells somebody what they write, and keeps them
// inside their memory, however damaged a file is.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace ayfly {

struct Endless {};                      // thrown when a player does not come to an end

struct Room {
    std::vector<unsigned char> all;     // the file, with nothing before and behind it
    unsigned char waste[8] = {};
    long left = 0;                      // looks into the memory until Endless
};
// A pointer into a room
struct Bytes {
    Room* room = nullptr;
    unsigned char* at = nullptr;
    template <class I> unsigned char& operator[](I i) const {
        if (--room->left < 0) throw Endless{};
        unsigned char* const p = at + long(i);
        return p >= room->all.data() && p + 8 < room->all.data() + room->all.size() ? *p : (std::memset(room->waste, 0, sizeof room->waste), room->waste[0]);
    }
    unsigned char& operator*() const { return (*this)[0]; }
    template <class I> Bytes operator+(I i) const { return {room, at + long(i)}; }
    Bytes& operator++() { ++at; return *this; }
    Bytes operator++(int) { auto was = *this; ++at; return was; }
    explicit operator bool() const { return at; }
    template <class T> explicit operator T*() const { return reinterpret_cast<T*>(at); }
};

struct AYSongInfo {
    Room room;
    Bytes module, file_data, module1;
    unsigned long module_len = 0, file_len = 0;
    void *data = nullptr, *data1 = nullptr;
    bool is_ts = false;                 // two chips
    unsigned long Length = 0, Loop = 0; // calls of the player
    std::string Name, Author;
    unsigned char regs[2][16] = {};
    void (*wrote)(void* user, int chip, int reg, int value) = nullptr;
    void* user = nullptr;
};

// One of the trackers' files
class Tune {
public:
    // By the end of its name, or else by what is inside. Null when it is none of them, or damaged.
    static std::unique_ptr<Tune> open(const std::vector<uint8_t>& file, const std::string& name);
    ~Tune();
    AYSongInfo info;
    void start();
    void play();                        // the next call
private:
    const struct Player* player = nullptr;
};
}
