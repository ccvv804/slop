#pragma once
#include "aica_dsp.h"
#include <array>
#include <cmath>
#include <algorithm>
#include <vector>
#include <cstddef>
namespace Aica {
constexpr int Parts = 64;
// Framing is independent for each SMF track and each live source.
// Payload excludes F0/F7. Ignore clock and active sensing inside packets.
struct SysExBuffer {
    uint8_t bytes[264]{};
    size_t used = 0;
    bool open = false;
    template <class Handler> void feed(uint8_t b, Handler done) {
        if (b >= 0xf8)
            return;
        if (b == 0xf0) {
            open = true;
            used = 0;
            return;
        }
        if (!open)
            return;
        if (b == 0xf7) {
            open = false;
            if (used)
                done(bytes, used);
        } else if (b >= 128 || used >= sizeof(bytes))
            open = false;
        else
            bytes[used++] = b;
    }
};
struct DrumKey {
    int delay = 0, kit = -1, sampleKey = -1, sampleMap = 3;
    bool delaySelected = false;
    int fine = 0, assign = -1, cutoff = 0, resonance = 0, attack = 0, decay = 0, release = 0, highpass = 0,
        velPitch = 0, velCut = 0;
    int eq[4]{64, 64, 12, 54};
    int playKey = -1, pitch = 0, level = 127, group = -1, pan = -1, rev = 127, chorus = 127, off = -1;
    bool on = true;
};
struct GsPart {
    int port = 0, delay = 0, eq = 1, efx = 0, partType = 0;
    int assign = -1, portTime = 0, previous = -1, portSource = -1, pitchHz10 = 0;
    bool soft = false, porta = false, sostenuto = false, kitSelected = false;
    int rx = 0, drum = 0, shift = 0, fine = 8192, low = 0, high = 127, depth = 64, offset = 64;
    int chorus = 0, reserve = 0, nrpnHi = 127, nrpnLo = 127, map = 0;
    bool nrpn = false, randomPan = false, mono = false;
    unsigned rxFlags = 0xffffffffu;
    int scale[12]{}, tone[8]{};
    // CC1, bend, channel pressure, per-note pressure and two assignable controllers.
    struct Route {
        int pitch = 0, cutoff = 0, level = 0;
        struct Depth {
            int rate = 0, pitch = 0, filter = 0, amp = 0;
        } lfo[2]{};
    };
    Route routes[6]{};
    int pressure = 0, keyPressure[128]{}, assignCC[2] = {16, 17}, ccValue[2]{};
    GsPart() { routes[0].lfo[0].pitch = 50; }
    bool Receive(int id) const { return (rxFlags & (1u << id)) != 0; }
};
struct PatchCommon {
    int volume = 127, pan = 64, shift = 0, tune = 0;
};
struct GsState : PatchCommon {
    PatchCommon second;
    bool dual = false;
    PatchCommon &Common(int port) { return dual && port ? second : static_cast<PatchCommon &>(*this); }
    const PatchCommon &Common(int port) const {
        return dual && port ? second : static_cast<const PatchCommon &>(*this);
    }
    bool gs = false, gm = false;
    std::array<std::array<char, 13>, 4> names{};
    std::array<std::array<DrumKey, 128>, 8> drums{};
};
struct GsStats {
    int peakVoices = 0;
    unsigned ties = 0, legato = 0, timeouts = 0, replies = 0, rejected = 0;
    unsigned steals = 0, releaseSteals = 0, trimmed = 0;
    unsigned effectWrites = 0, changes = 0, controls = 0;
    unsigned notes[4]{}, lastSkipped = 0;
    unsigned supplement = 0, shaped = 0, misses = 0, emptyNotes = 0, filled = 0;
    unsigned bulk = 0, nrpn = 0, fallback = 0, glides = 0;
    unsigned accepted = 0, bad = 0, skipped = 0, recovered = 0;
};
class GsFx {
    std::vector<float> pre, delay, chorus;
    std::vector<float> echo;
    int taps[3]{}, chorusToDelay = 0;
    float echoLow = 0, eqMem[2][2]{}, coeff[2]{}, shelf[2]{};
    void Time();
    size_t head = 0;
    int toChorus = 0;
    float revLow = 0, chorusLow = 0, phase = 0;
    int tail = 0;

  public:
    // Parameters are in GS address order 40 01 30..3F.
    std::array<int, 16> values{};
    std::array<int, 11> dly{};
    std::array<int, 4> eq{};
    int ChorusDelay() const { return chorusToDelay; }
    void Eq(int address, int value);
    int Equalize(int x, int side);
    GsFx();
    void ClearRoom(DspReverb &dsp);
    void Reset(DspReverb &dsp);
    void Set(DspReverb &dsp, int address, int value);
    void Step(DspReverb &dsp, int rev, int cho, int echoIn, int &left, int &right);
};
} // namespace Aica
