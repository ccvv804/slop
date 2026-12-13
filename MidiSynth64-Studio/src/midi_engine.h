#pragma once
#include "mpb_bank.h"
#include "sf2_bank.h"
#include "gs.h"
#include "gs_insert.h"
#include "xg.h"
#include <mutex>
#include <atomic>
#include <chrono>
#include <deque>
#include <cstring>
#include <string>

namespace Aica {
struct ProOptions {
    int device = 16, mode = 0, patchChannel = -1;
    bool gm = true, gs = true, system = true, lockEq = false, lockMute = true, sysex = true;
    int Route(int port) const {
        if (port == 2 || port == 3)
            return port;
        if (unsigned(port) > 1)
            return -1;
        return mode == 1 ? 1 - port : mode == 2 ? 0 : mode == 3 ? 1 : mode == 4 && port ? -1 : port;
    }
};
enum class Store { Instrument, Kit, Effect, Patch, Factory };
using Packet = std::vector<uint8_t>;
struct ProMemory {
    // Sparse parameter rows. 0xff denotes an unedited value.
    uint8_t cells[8][128][128];
    ProMemory() { std::memset(cells, 255, sizeof cells); }
};
struct Channel : GsPart {
    XgPart xp;
    int userTone[8]{};
    bool legato = false;
    int Assignment() const { return assign >= 0 ? assign : (ToneMap() == 1 && drum ? 0 : 1); }
    int selectedBank = 0, defaultMap = 3, shape = 0;
    int ToneMap() const { return map ? map : defaultMap; }
    int program = 0, msb = 0, lsb = 0, preset = -1, bank = -1;
    int volume = 100, expression = 127, pan = 64, reverb = 40;
    int bend = 0, range = 2, cents = 0, rpnHi = 127, rpnLo = 127, modulation = 0;
    bool pedal = false;
    double Pitch() const { return (range + cents / 100.0) * bend / 8192; }
};

enum MidiSource { VirtualPort, Pipe, File, Keyboard, WinInput, VirtualB, PipeB, WinB, SourceCount };
struct Monitor {
    bool xg = false;
    XgStats xs;
    int variation = 0, ins[4]{}, dest[4]{}, lsb[Parts]{};
    bool system = false;
    GsStats stats;
    uint64_t partMuteMask = 0;
    std::array<char, 17> patch{};
    int effect = 0, effectLevel = 0, effectSend[3]{}, partType[Parts]{};
    uint64_t assigned = 0;
    std::array<std::array<char, 13>, 4> names{};
    int ports[Parts]{}, active[4]{}, delay = 0, eqLow = 0, eqHigh = 0, assign[Parts]{}, bank[Parts]{},
                                     cutoff[Parts]{}, rate[Parts]{};
    bool gs = false, gm = false, dual = false;
    int toneMap[Parts]{}, mapZero[Parts]{}, shapes[Parts]{};
    int drums[Parts]{}, rx[Parts]{}, levels[Parts]{}, pan[Parts]{}, master = 127, rev = 64, chorus = 64;
    int voiceLimit = DEFAULT_VOICES;
    int count = 0, preset[Parts]{}, program[Parts]{}, lr[2]{};
    float level[Parts]{};
    bool keys[128]{};
};
class MidiEngine {
    mutable std::mutex mutex;
    // Allocate outside the audio callback. The two MIDI ports share this pool.
    std::vector<AicaVoice> voices = std::vector<AicaVoice>(DEFAULT_VOICES);
    AicaVoice *Victim(const int *counts);
    AicaVoice *playing[MAX_VOICES]{};
    Channel channels[Parts];
    MpbBankManager banks;
    std::shared_ptr<const Sf2Bank> font = std::make_shared<Sf2Bank>();
    uint64_t muted = 0, clearable = 0;
    int lrPeak[2]{};
    float boost = 1;
    bool limiter = true, linear = false, reverb = true;
    std::array<int, Parts> pins{};
    GsState gs;
    XgMode xmode = XgMode::Auto;
    bool xg = false;
    XgState yam;
    int DrumMap(int ch) const { return (xg ? 0 : ch / 16 * 2) + channels[ch].drum - 1; }
    void StartXg();
    void XgTone(int ch);
    int XgSample(int pc, int key);
    uint64_t XgReceive(const uint8_t *p, size_t n);
    bool XgWrite(int h, int m, int a, const uint8_t *d, int len, bool apply, uint64_t &clear);
    bool XgPartWrite(int ch, int a, int v, bool apply, uint64_t &clear);
    void XgDrum(int map, int key, int field, int v);
    void XgMix(XgBus *bus, uint64_t active, float &l, float &r);
    bool XgNrpn(int ch, int hi, int lo, int val);
    void XgMod(int ch);

    ProOptions options;
    std::shared_ptr<ProMemory> memory = std::make_shared<ProMemory>();
    std::array<char, 17> patchName[2]{};
    std::deque<Packet> replies;
    bool outputEnabled = false;
    bool UserWrite(int h, int m, int a, const uint8_t *p, int n, bool apply);
    bool Request(const uint8_t *data, size_t len, int port);
    void LoadKit(int ch, int slot);
    bool Use(Store kind, int index, int ch, bool save);
    bool Effect(int slot, bool apply);
    void Expire();
    void PanicSource(int source);
    void ProtocolReset(int group);
    using Rows = std::vector<Packet>;
    Rows Current(int port, bool drums, bool single = false) const;
    Rows UserRows(int category = 0, int slot = -1) const;
    static Packet Frame(int id, const Packet &row);
    void RestorePart(int hi, int slot);

    GsFx effects, fxB;
    GsInsert insert;
    bool useInsert = true;
    DspReverb dspB;
    GsStats stats;
    bool gsEnabled = true, lenientFile = false;
    uint32_t rng = 1;
    void ResetLocked(bool transport = true, int group = -1);
    uint64_t Exclusive(const uint8_t *data, size_t len, bool file, int port);
    bool WriteGs(int hi, int mid, int lo, const uint8_t *data, int len, bool apply, uint64_t &changed,
                 int port);
    void Program(int ch, int pc);
    void SelectTone(int ch);
    void Refresh(int ch);
    void DrumEdit(int map, int field, int key, int value);
    void ApplyData(int ch, int cc, int val);
    double Pitch(int ch, int note) const;
    uint64_t Targets(int status, int a, int port) const;
    void PartMessage(int ch, int status, int a, int b, int source);
    void Modify(int ch, int key, VoiceParams &v, int randomPan);
    int RandomPan();
    struct PcmSlot {
        std::vector<int16_t> samples;
        int root = 60, loop = -1;
    };
    PcmSlot patches[2][128];
    DspReverb dsp;
    uint64_t age = 0, clock = 0;
    std::atomic<int> volume{100};
    float peaks[Parts] = {};
    struct Parser {
        uint8_t status = 0, a = 0;
        uint64_t touched = 0;
        bool sensing = false;
        std::chrono::steady_clock::time_point last{};
        bool pending = false;
        SysExBuffer sysex;
    } inputs[SourceCount];
    void Message(int status, int a, int b, int source, int port);
    void NoteOn(int ch, int key, int vel, int source);
    void Control(int ch, int cc, int val);
    void Update(int ch, AicaVoice &v);

  public:
    void SetXg(XgMode mode);
    bool SetPolyphony(int limit);
    ProOptions Options() const {
        std::lock_guard lock(mutex);
        return options;
    }
    bool Configure(ProOptions next);
    void Output(bool enable) {
        std::lock_guard lock(mutex);
        outputEnabled = enable;
        replies.clear();
    }
    Packet NextReply();
    Packet Dump(bool usersOnly = false) const;
    bool Import(const Packet &bytes);
    bool Slot(Store kind, int index, int ch, bool save);
    std::string Label(Store kind, int index) const;

    void InsertEnabled(bool enabled) {
        std::lock_guard lock(mutex);
        if (useInsert != enabled) {
            insert.Clear();
            if (!yam.system)
                yam.variation.Clear();
            for (auto &unit : yam.insert)
                unit.Clear();
        }
        useInsert = enabled;
    }
    void GsOptions(bool enabled, bool loose);
    uint64_t FileExclusive(const std::vector<uint8_t> &data, int port = 0);
    uint64_t FileTargets(int status, int a, int port = 0);
    void FilePartEvent(int ch, int status, int a, int b);
    void Settings(uint64_t silence, int gainDb, bool limit, bool velocity, bool rev, uint64_t partMute = 0);
    void Snapshot(Monitor &m, int selected);
    void Preview(int channel, int key, int velocity);
    void CloneTo(MidiEngine &e);
    void SetFont(Sf2Bank &&sf);
    bool HasSupplement() const { return font->HasSupplement(); }
    int PrimaryCount() const { return font->PrimaryCount(); }
    int FontCount() const { return font->Count(); }
    bool FontInfo(int i, MS64_Preset &out) const { return font->Info(i, out); }
    bool Pin(int channel, int bank, int program);
    bool Init(const void *data, size_t size);
    void SetPcm(bool drum, int index, const int16_t *pcm, int length, int root, int loop);
    void Reset();
    void ProcessMidiPacket(const uint8_t *data, size_t size, int source = 0);
    void ResetStream(int source);
    void FileEvent(int status, int a, int b, int port = 0);
    void ReleaseSource(int source, bool immediate = false);
    void Render(int16_t *output, size_t frames);
    void SetMasterVolume(int val) { volume = std::clamp(val, 0, 100); }
    int GetMasterVolume() const { return volume; }
    void SetReverbEnabled(bool en);
    int GetActiveVoiceCount() const;
    void GetChannelActivity(float *out);
};
} // namespace Aica
