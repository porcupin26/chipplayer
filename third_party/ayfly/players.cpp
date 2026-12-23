// ChipPlayer: ayfly's players for the trackers of the ZX Spectrum in one piece
#include "ayfly.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>

namespace ayfly {
namespace {
enum { AY_CHNL_A_FINE = 0, AY_CHNL_A_COARSE, AY_CHNL_B_FINE, AY_CHNL_B_COARSE, AY_CHNL_C_FINE, AY_CHNL_C_COARSE, AY_NOISE_PERIOD, AY_MIXER,
    AY_CHNL_A_VOL, AY_CHNL_B_VOL, AY_CHNL_C_VOL, AY_ENV_FINE, AY_ENV_COARSE, AY_ENV_SHAPE };

struct Table { // of notes
    unsigned short v[96];
    unsigned short operator[](long i) const { return v[i < 0 ? 0 : i > 95 ? 95 : i]; }
};
int nonzero(int v) { return v ? v : 1; }
unsigned short ay_sys_getword(const unsigned char* p) { return p[0] | p[1] << 8; }
void ay_sys_writeword(unsigned char* p, unsigned short v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
void ay_sys_writeword(const Bytes& p, unsigned short v) { ay_sys_writeword(&p[0], v); }
unsigned short ay_sys_getword(const Bytes& p) { return ay_sys_getword(&p[0]); }
std::string ay_sys_getstr(const unsigned char* p, size_t n) { return std::string(reinterpret_cast<const char*>(p), n); }
std::string ay_sys_getstr(const Bytes& p, size_t n) { std::string s; for (size_t i = 0; i < n; ++i) s += char(p[i]); return s; }
void ay_writeay(AYSongInfo* info, int reg, unsigned char value, unsigned long chip = 0) { info->regs[chip & 1][reg & 15] = value; if (info->wrote) info->wrote(info->user, int(chip), reg, value); }
unsigned char ay_readay(AYSongInfo* info, int reg, unsigned long chip = 0) { return info->regs[chip & 1][reg & 15]; }
void ay_resetay(AYSongInfo* info, unsigned long chip) { for (int r = 0; r < 13; ++r) ay_writeay(info, r, r == 7 ? 0x3f : 0, chip); }

#include "players/ASCPlay.h"
#include "players/PSCPlay.h"
#include "players/PT1Play.h"
#include "players/PT2Play.h"
#include "players/PT3Play.h"
#include "players/SQTPlay.h"
#include "players/STCPlay.h"
#include "players/STPPlay.h"
}

struct Player {
    const char* end;
    void (*init)(AYSongInfo&);
    void (*play)(AYSongInfo&);
    void (*cleanup)(AYSongInfo&);
    void (*about)(AYSongInfo&);
    bool (*detect)(Bytes, unsigned long);
};
namespace {
const Player players[] = {
    {".asc", ASC_Init, ASC_Play, ASC_Cleanup, ASC_GetInfo, ASC_Detect}, {".pt2", PT2_Init, PT2_Play, PT2_Cleanup, PT2_GetInfo, PT2_Detect},
    {".pt3", PT3_Init, PT3_Play, PT3_Cleanup, PT3_GetInfo, PT3_Detect}, {".stc", STC_Init, STC_Play, STC_Cleanup, STC_GetInfo, STC_Detect},
    {".stp", STP_Init, STP_Play, STP_Cleanup, STP_GetInfo, STP_Detect}, {".psc", PSC_Init, PSC_Play, PSC_Cleanup, PSC_GetInfo, PSC_Detect},
    {".sqt", SQT_Init, SQT_Play, SQT_Cleanup, SQT_GetInfo, SQT_Detect}, {".pt1", PT1_Init, PT1_Play, PT1_Cleanup, PT1_GetInfo, PT1_Detect},
};
constexpr long around = 0x20000;        // offsets have 16 bits, and some are added up

void fill(AYSongInfo& i, const std::vector<uint8_t>& file) {
    i.room.all.assign(size_t(2 * around), 0);
    std::copy(file.begin(), file.end(), i.room.all.begin() + around / 2);
    i.module = i.file_data = {&i.room, i.room.all.data() + around / 2};
    i.module_len = i.file_len = file.size();
}
}

std::unique_ptr<Tune> Tune::open(const std::vector<uint8_t>& file, const std::string& name) {
    if (file.size() < 32 || file.size() > 65536) return nullptr;
    std::string lower = name;
    for (char& c : lower) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (lower.size() > 1 && lower.compare(lower.size() - std::min<size_t>(lower.size(), 5), 5, ".stp2") == 0) lower.pop_back();
    for (const auto& p : players) {
        if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, p.end)) continue;
        std::unique_ptr<Tune> t(new Tune);
        t->player = &p;
        fill(t->info, file);
        t->info.room.left = 20'000'000;
        try {
            p.about(t->info);
        } catch (const Endless&) {
            return nullptr;
        }
        if (!t->info.Length) return nullptr;
        fill(t->info, file);            // some change it on the way
        return t;
    }
    return nullptr;
}
Tune::~Tune() { if (player) player->cleanup(info); }
void Tune::start() { info.room.left = 1'000'000; player->init(info); }
void Tune::play() { info.room.left = 200'000; player->play(info); }
}
