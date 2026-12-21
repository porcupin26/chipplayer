#include "common/stdafx.h"
#include "soundlib/Sndfile.h"
#include "soundlib/mod_specifications.h"
#include "common/FileReader.h"
#include "mpt/io_read/filecursor_stdstream.hpp"
#include "mpt/io_read/filecursor_memory.hpp"
#include "mpt/io_read/filecursor_callbackstream.hpp"
#include "tap.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

OPENMPT_NAMESPACE_BEGIN
// Where the player's own checks end up. open() and tick() take it as a module that cannot be played.
MPT_ATTR_NOINLINE void AssertHandler(const mpt::source_location&, const char* expression, const char*) { throw std::logic_error(expression); }
OPENMPT_NAMESPACE_END

namespace mpttap {
using namespace OpenMPT;

namespace {
constexpr uint32 mixRate = 48000;
struct Song { SEQUENCEINDEX sequence; ORDERINDEX order; ROWINDEX row; };
std::string utf8(const CSoundFile& s, const std::string& text) {
    auto t = OpenMPT::mpt::ToCharset(OpenMPT::mpt::Charset::UTF8, s.GetCharsetInternal(), text);
    while (!t.empty() && static_cast<unsigned char>(t.back()) <= ' ') t.pop_back();
    for (auto& c : t) if (static_cast<unsigned char>(c) < ' ') c = ' ';
    t.erase(0, std::min(t.find_first_not_of(' '), t.size()));
    return t;
}
}

struct Quiet final : ILog { // a plug-in must not print
    void AddToLog(LogLevel, const OpenMPT::mpt::ustring&) const override {}
};

struct Module::Inside {
    Quiet quiet;
    CSoundFile file;
    std::vector<Song> songs;
    std::vector<double> ends = std::vector<double>(MAX_CHANNELS, -1); // where the last tick left each voice
    std::vector<const void*> before = std::vector<const void*>(MAX_CHANNELS, nullptr);
    bool done = false;
};

Module::Module() : in(new Inside) {}
Module::~Module() { in->file.Destroy(); }

bool Module::knows(const void* data, size_t size, std::string& type) {
    const auto m = open(data, size);
    if (m) type = m->type;
    return m != nullptr;
}

std::unique_ptr<Module> Module::open(const void* data, size_t size) {
    std::unique_ptr<Module> m(new Module);
    auto& s = m->in->file;
    s.SetCustomLog(&m->in->quiet);
    try {
        FileReader reader = ::mpt::IO::make_FileCursor<OpenMPT::mpt::PathString>(OpenMPT::mpt::as_span(static_cast<const std::byte*>(data), size));
        if (!s.Create(reader, CSoundFile::loadCompleteModule) || s.GetNumChannels() == 0) return nullptr;
        if (s.GetType() == MOD_TYPE_MID) return nullptr; // notes without samples
        MixerSettings mix = s.m_MixerSettings;
        mix.gdwMixingFreq = mixRate;
        mix.gnChannels = 2;
        s.SetMixerSettings(mix);
        s.InitPlayer(true);
        s.SetRepeatCount(0);
        m->title = utf8(s, s.GetTitle());
        m->type = OpenMPT::mpt::ToCharset(OpenMPT::mpt::Charset::UTF8, s.m_modFormat.formatName);
        m->channels = s.GetNumChannels();
        m->amiga = s.m_SongFlags[SONG_ISAMIGA] && s.GetNumChannels() <= 4;
        for (SEQUENCEINDEX seq = 0; seq < s.Order.GetNumSequences(); ++seq)
            for (const auto& l : s.GetLength(eNoAdjust, GetLengthTarget(true).StartPos(seq, 0, 0))) m->in->songs.push_back({seq, l.startOrder, l.startRow});
        if (m->in->songs.empty()) return nullptr;
        m->songs = int(m->in->songs.size());

        for (SAMPLEINDEX i = 1; i <= s.GetNumSamples(); ++i) {
            const auto& x = s.GetSample(i);
            Sample out;
            out.name = utf8(s, s.m_szNames[i]);
            out.rate = x.GetSampleRate(s.GetType());
            out.volume = std::clamp(int(x.nVolume * x.nGlobalVol / 256), 0, 64);
            if (x.uFlags[CHN_ADLIB]) m->fm = true;
            else if (x.HasSampleData()) {
                const int channels = x.GetNumChannels();
                out.data.resize(x.nLength);
                for (SmpLength k = 0; k < x.nLength; ++k) {
                    int sum = 0;
                    for (int c = 0; c < channels; ++c) sum += x.uFlags[CHN_16BIT] ? x.sample16()[k * channels + c] : x.sample8()[k * channels + c] * 256;
                    out.data[k] = int16_t(sum / channels);
                }
                const bool held = x.uFlags[CHN_SUSTAINLOOP]; // the loop that counts while a key is down
                out.loops = held || x.uFlags[CHN_LOOP];
                out.bothWays = held ? x.uFlags[CHN_PINGPONGSUSTAIN] : x.uFlags[CHN_PINGPONGLOOP];
                out.loopStart = int(held ? x.nSustainStart : x.nLoopStart);
                out.loopEnd = int(held ? x.nSustainEnd : x.nLoopEnd);
            }
            m->samples.push_back(std::move(out));
        }
        for (INSTRUMENTINDEX i = 1; i <= s.GetNumInstruments(); ++i) {
            Instrument out;
            std::fill(std::begin(out.sample), std::end(out.sample), -1);
            for (int n = 0; n < 128; ++n) out.note[n] = n;
            if (const auto* x = s.Instruments[i]) {
                out.name = utf8(s, x->GetName());
                m->synth = m->synth || x->synth.HasScripts();
                out.volume = std::clamp<int>(x->nGlobalVol, 0, 64);
                for (int n = 0; n < 128; ++n) {
                    out.sample[n] = x->Keyboard[n] >= 1 && x->Keyboard[n] <= s.GetNumSamples() ? x->Keyboard[n] - 1 : -1;
                    out.note[n] = std::clamp(int(x->NoteMap[n]) - NOTE_MIN, 0, 127);
                }
                const auto& e = x->VolEnv;
                if (e.dwFlags[ENV_ENABLED] && !e.empty()) {
                    for (const auto& p : e) out.envelope.push_back({int(p.tick), int(p.value)});
                    const int last = int(e.size()) - 1;
                    if (e.dwFlags[ENV_SUSTAIN]) { out.sustainStart = std::min<int>(e.nSustainStart, last); out.sustainEnd = std::min<int>(e.nSustainEnd, last); }
                    if (e.dwFlags[ENV_LOOP]) { out.loopStart = std::min<int>(e.nLoopStart, last); out.loopEnd = std::min<int>(e.nLoopEnd, last); }
                }
                out.fade = x->nFadeOut ? 65536. / (x->nFadeOut * 2) : 0;
            }
            m->instruments.push_back(std::move(out));
        }
        return m;
    } catch (const std::exception&) {
        return nullptr;
    }
}

void Module::start(int song) {
    auto& s = in->file;
    const auto& x = in->songs[size_t(std::clamp(song, 0, songs - 1))];
    s.Order.SetSequence(x.sequence);
    s.m_PlayState.m_nCurrentOrder = x.order;
    s.SetCurrentOrder(x.order);
    s.m_PlayState.m_nNextRow = x.row;
    s.m_PlayState.m_nTickCount = CSoundFile::TICKS_ROW_FINISHED;
    s.GetLength(eAdjust, GetLengthTarget(x.order, x.row));
    s.m_PlayState.m_nBufferCount = 0;
    in->done = false;
}

bool Module::tick(std::vector<Voice>& voices, std::vector<Arpeggio>& arpeggios, double& seconds) {
    auto& s = in->file;
    auto& state = s.m_PlayState;
    voices.clear();
    arpeggios.clear();
    if (in->done) return false;
    // Run through the tick before this one without mixing, then see which voices are not where that has left them.
    const auto most = s.m_MixerSettings.m_nMaxMixChannels;
    s.m_MixerSettings.m_nMaxMixChannels = 0;
    s.ResetMixStat();
    while (state.m_nBufferCount) {
        const auto frames = std::min(state.m_nBufferCount, samplecount_t(MIXBUFFERSIZE));
        s.CreateStereoMix(frames);
        state.m_nBufferCount -= frames;
        state.m_lTotalSampleCount += frames;
    }
    s.m_MixerSettings.m_nMaxMixChannels = most;
    for (CHANNELINDEX c = 0; c < MAX_CHANNELS; ++c) {
        const auto& chn = state.Chn[c];
        in->ends[c] = chn.position.ToDouble();
        in->before[c] = chn.nLength && chn.pCurrentSample ? chn.pCurrentSample : nullptr;
    }
    bool more = false;
    try { more = s.ReadNote(); } catch (const std::exception&) {}
    if (!more || state.m_flags[SONG_ENDREACHED]) { in->done = true; return false; }
    seconds = double(state.m_nBufferCount) / mixRate;
    const double global = s.m_PlayConfig.getGlobalVolumeAppliesToMaster() ? double(state.m_nGlobalVolume) / MAX_GLOBAL_VOLUME : 1;
    for (CHANNELINDEX c = 0; c < MAX_CHANNELS; ++c) {
        const auto& chn = state.Chn[c];
        Voice v;
        if (chn.pCurrentSample && chn.nLength && chn.pModSample && !chn.increment.IsZero() && !chn.isPaused && !chn.dwFlags[CHN_ADLIB]) {
            const auto index = chn.pModSample - &s.GetSample(0);
            if (index >= 1 && index <= s.GetNumSamples()) {
                v.background = c >= s.GetNumChannels();
                v.channel = v.background ? int(chn.nMasterChn) - 1 : int(c);
                v.sample = int(index) - 1;
                v.position = chn.position.ToDouble();
                v.restarted = in->before[c] != chn.pCurrentSample || std::abs(v.position - in->ends[c]) > .01;
                for (INSTRUMENTINDEX i = 1; i <= s.GetNumInstruments() && chn.pModInstrument; ++i) if (s.Instruments[i] == chn.pModInstrument) v.instrument = i - 1;
                if (!s.GetNumInstruments()) v.instrument = v.sample;
                v.note = ModCommand::IsNote(chn.nNote) ? chn.nNote - NOTE_MIN : 60;
                v.volume = chn.dwFlags[CHN_MUTE] ? 0 : chn.nRealVolume / 256. * global;
                v.pan = chn.dwFlags[CHN_SURROUND] ? 128 : chn.nRealPan;
                v.rate = std::abs(chn.increment.ToDouble()) * mixRate;
                if (v.background && v.volume <= 0) v.channel = -1; // a note that was cut, kept for a moment to avoid a click
            }
        }
        voices.push_back(v);
        if (c < s.GetNumChannels() && chn.rowCommand.command == CMD_ARPEGGIO && chn.rowCommand.param && state.m_nTickCount == 0)
            arpeggios.push_back({int(c), chn.rowCommand.param >> 4, chn.rowCommand.param & 15});
    }
    return true;
}
}
