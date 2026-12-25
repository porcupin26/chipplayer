// The games in a folder of the user's, and which of them a tune comes from.
#pragma once
#include <atomic>
#include <filesystem>
#include <map>
#include <cstdint>
#include <string>
#include <vector>

namespace game {

enum class System { None, C64, Amiga, Nes, GameBoy, Snes, MegaDrive, Spectrum, Atari8, PcEngine };

struct Found {
    System system = System::None;
    std::filesystem::path file, core;
    std::string name;
    std::vector<std::filesystem::path> disks; // all of them, when there are several; `file` is the first
    explicit operator bool() const { return system != System::None; }
};

class Shelf {
public:
    // `cores` are folders with emulators for libretro, the first ones before the others. Nothing is looked for anywhere else.
    void open(const std::filesystem::path& games, const std::vector<std::filesystem::path>& cores, const std::atomic<bool>* stop = nullptr);
    // `type` is the ending of the tune's file. A tune that names no game gives none.
    Found find(const std::string& title, const std::string& fileName, const std::string& type) const;
    size_t size() const { return count; }
    static bool isGame(const std::string& fileName);
    static bool isEmulator(const std::string& fileName);
    // The first game or emulator in a ZIP file. False when there is none.
    static bool unzip(const std::vector<uint8_t>& zip, std::string& name, std::vector<uint8_t>& data);
    // "Game (Disk 2 of 3) [a]" is number 20 of "Game  [a]", its side B number 21. 0: it says nothing about disks.
    static int diskOf(const std::string& name, std::string& rest);
    static std::string plain(const std::string& name); // without articles, versions and whatever stands in brackets
    static bool computer(System s) { return s == System::C64 || s == System::Amiga || s == System::Spectrum || s == System::Atari8; }

private:
    struct Game { std::filesystem::path file; std::string name; int rank; std::vector<std::filesystem::path> disks; };
    std::map<System, std::map<std::string, Game>> games;
    std::vector<std::filesystem::path> cores;
    size_t count = 0;
};
}
