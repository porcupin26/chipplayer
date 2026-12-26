// Plays songs. The sound card asks for samples on its own thread; everything else is called by the interface.
#pragma once
#include "amiga/chip.h"
#include "player/song.h"
#include "sid/chip.h"
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace player {

enum class SidModel { Auto, Mos6581, Mos8580 };

enum class Side { Left, Both, Right };

// As in SidReaper: a second SID plays the same tune on the other side, and the two differ a little.
struct DualSid {
    bool on = false;
    double detune = 8;                  // cents between the two
    double pulse = 0;                   // steps of the pulse width, of 4096
    double cutoff = 0;                  // steps of the filter's cutoff, of 2048
    double width = 1;                   // 0: both in the middle
    std::array<Side, sr::voices> side{Side::Both, Side::Both, Side::Both};
};

struct Settings {
    double volume = .8;                 // 0..1
    double width = .6;                  // of the Amiga's hard left and right
    SidModel sid = SidModel::Auto;
    pr::Model amiga = pr::Model::A500;
    DualSid dual;
    static constexpr double ownPan = 2; // where the tune wants it
    std::array<double, pr::voices> pan{ownPan, ownPan, ownPan, ownPan}; // -1..1, for modules with the Amiga's four voices
    double endless = 180;               // seconds for tunes that never end
};

// What the chips are doing at this moment.
struct View {
    static constexpr int scopeSize = 512;
    std::array<std::array<uint8_t, sr::registerCount>, 3> regs{};
    std::array<std::array<uint8_t, sr::voices>, 3> envelope{};
    struct Port { bool active = false; int volume = 0, slot = -1; float period = 0, position = 0, pan = 0; };
    std::array<Port, pr::maxChannels> ports{};
    bool led = false, is8580 = false;
    std::array<ar::Voice, 64> voices{}; // of an arcade machine or a console
    bool stereo = false;                // the two traces differ
    float peak[2]{};
    float scope[2][scopeSize]{};
    double position = 0;                // seconds
};

class Player {
public:
    Player();
    ~Player();
    void prepare(double sampleRate);

    void open(std::shared_ptr<const Source>, int song = 0); // starts reading; the present song stops
    bool poll();                                            // true when a song or an error has arrived
    bool loading() const;                                   // until poll() has brought the song, or the reason why not
    float progress() const { return state.done; }
    std::string takeError() { return std::exchange(error, {}); }
    std::shared_ptr<const Song> current() const { return song; }
    const std::shared_ptr<const Source>& source() const { return file; }

    void play(bool);
    bool playing() const { return running; }
    bool finished() const { return over; }                  // it has come to its end
    void seek(double seconds);
    double position() const { return place; }
    // As on a mixer: while any channel plays solo, only those that do are heard, and otherwise all that are not muted.
    void mute(int channel, bool);
    void solo(int channel, bool);
    bool mutes(int channel) const { return muteOn[size_t(channel)]; }
    bool soloed(int channel) const { return soloOn[size_t(channel)]; }
    bool muted(int channel) const { return silent[size_t(channel)]; } // cannot be heard, for one reason or the other
    void apply(const Settings&);
    const Settings& settings() const { return set; }
    void view(View&) const;

    void render(float* interleaved, int frames);            // on the sound thread

private:
    double rate = 48000;
    std::shared_ptr<const Source> file;
    std::shared_ptr<const Song> song;                       // the interface's copy

    std::thread worker;
    core::Progress state;
    mutable std::mutex handover;
    std::shared_ptr<Song> arrived;
    std::string failed;
    std::atomic<bool> busy{false};
    std::string error;
    void stopWorker();

    // The rest belongs to whoever holds the lock.
    mutable std::mutex lock;
    std::shared_ptr<const Song> now;
    std::vector<std::shared_ptr<const Song>> kept;          // the chips may still read their samples
    Settings set;
    std::atomic<bool> running{false}, over{false};
    std::atomic<double> place{0};
    std::array<std::atomic<bool>, 64> silent{};
    std::array<bool, 64> muteOn{}, soloOn{};
    void settle();
    float gain = 0;

    std::array<std::unique_ptr<sr::Chip>, 3> sids;
    std::array<std::array<uint8_t, sr::registerCount>, 3> regs{};
    size_t next = 0;
    uint32_t cycle = 0;
    void sidWrite(int chip, int reg, uint8_t value);
    void sidChannel(int chip, int voice);
    bool paired = false;                                    // sids[1] is the partner of sids[0]
    void sidPair();
    void sidWriteSide(int reg, int side);
    double panOf(int channel) const;
    void sidSeek(uint32_t target);
    int sidRender(float* left, float* right, int samples);  // null pointers: only the time passes
    sr::ChipConfig sidConfig() const;

    ar::Board board;
    std::vector<pr::Paula> paulas;
    pr::Output output;
    double clocks = 0;
    std::array<uint32_t, pr::maxChannels> pans{};
    struct Started { int slot = -1; const pr::Sample* sample = nullptr; };
    std::array<Started, pr::maxChannels> started{};
    void paulaPlace(int channel);
    void paulaEvent(size_t index);
    void paulaSeek(double target);
    void paulaRender(float* left, float* right, int samples);

    void restart(double seconds);
    std::vector<float> mix[2];
    std::vector<int16_t> scratch;
    std::array<std::vector<float>, 2> scope;
    size_t head = 0;
    float peak[2]{};
};
}
