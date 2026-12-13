#pragma once
#include "aica_defs.h"
#include "xg.h"

namespace Aica {
struct SfModulation {
    int delay = 0, attack = 0, hold = 0, decay = 0, release = 0;
    int lfoDelay = 0, vibDelay = 0;
    double sustain = 0, lfoHz = 0, vibHz = 0;
    int envPitch = 0, envFilter = 0, lfoPitch = 0, lfoFilter = 0, lfoVolume = 0, vibPitch = 0;
    bool active = false;
};
struct VoiceParams {
    SfModulation mod;
    const int16_t *samples = nullptr;
    int length = 0, loopStart = 0, root = 60, delay = 0;
    bool loop = false, filter = false;
    double tune = 0;
    bool linear = false, sf2 = false, loopUntilRelease = false;
    int preset = -1, loopEnd = 0, hold = 0, fixedVelocity = -1;
    float sfGain = 1, sendOffset = 0;
    int attack = 31, decay = 0, sustain = 0, breakpoint = 0, release = 15;
    int pan = 0, level = 0, cutoff = 8191, resonance = 0, group = 0;
};

class AicaVoice {
    VoiceParams p, original;
    int lastTone[8]{};
    double vibPhase = 0, glideStart = 0;
    uint64_t glideFrames = 0, glideAt = 0;
    EGState state = EG_Idle;
    double position = 0, step = 1, attenuation = 0, attackFactor = 0;
    double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float velocityGain = 0, gain = 0, left = 0, right = 0, send = 0;
    uint64_t frames = 0;
    int stageFrames = 0;
    double amplitude = 0, decayMul = 0, releaseMul = 0, sustainAmp = 0;
    bool FontEnvelope();
    double bendPitch = 0, modPitch = 0, modLevel = 1, modEnvelope = 0, releaseStart = 0;
    double sfG = 0, sfK = 0, filterBend = 0, baseCutoff = 0;
    uint64_t modReleaseFrame = 0;
    void Modulate(uint64_t frame);
    void SetCutoff(double cents);
    double LowPass(double sample);

  public:
    XgEq drumEq[2];
    float hp = 0, history[2]{};
    int velocityX = 0;
    double EnvelopePitch(const int *peg) const {
        if (!peg[0] && !peg[2])
            return 0;
        auto ramp = [](uint64_t n, int t) { return std::min(1., n / (4410. * std::exp2(t / 12.))); };
        return .1875 * (state == EG_Release ? peg[2] * ramp(frames - modReleaseFrame, peg[3])
                                            : peg[0] * (1 - ramp(frames, peg[1])));
    }
    int randomPan = 64;
    bool latched = false;
    struct Modulation {
        double pitch = 0, filter = 0, gain = 1;
        struct Osc {
            double pitch = 0, filter = 0, amp = 0, rate = 0, offset = 0;
        } lfo[2]{};
        bool active = false;
    } motion;
    void Glide(int distance, int time);
    bool Sliding() const { return glideFrames && frames - glideAt < glideFrames + 64; }
    void Tone(const int *tone);
    int channel = -1, note = -1, source = -1;
    uint64_t age = 0;
    bool held = false;
    bool IsActive() const { return state != EG_Idle; }
    bool Releasing() const { return state == EG_Release; }
    bool LoopedFont() const { return p.sf2 && p.loop; }
    int Preset() const { return p.preset; }
    int Group() const { return p.group; }
    void KeyOn(int ch, int key, int velocity, const VoiceParams &params, uint64_t id);
    void KeyOff() {
        held = false;
        if (IsActive() && !Releasing()) {
            stageFrames = 0;
            modReleaseFrame = frames;
            releaseStart = modEnvelope;
            state = EG_Release;
        }
    }
    void ForceStop() {
        held = false;
        state = EG_Idle;
        channel = -1;
    }
    void UpdatePitch(double bend);
    void FilterBend(double cents);
    void UpdateMix(int volume, int expression, int pan, int reverb);
    void Step(int32_t &l, int32_t &r, int32_t &rev);
};
} // namespace Aica
