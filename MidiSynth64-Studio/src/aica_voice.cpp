#include "aica_voice.h"

namespace Aica {
void AicaVoice::KeyOn(int ch, int key, int velocity, const VoiceParams &params, uint64_t id) {
    original = p = params;
    vibPhase = 0;
    glideFrames = glideAt = 0;
    latched = false;
    motion = {};
    std::fill_n(lastTone, 8, 0);
    channel = ch;
    note = key;
    age = id;
    held = true;
    position = 0;
    modPitch = modEnvelope = 0;
    modLevel = 1;
    frames = 0;
    z1 = z2 = 0;
    attenuation = 640;
    state = EG_Attack;
    if (p.sf2) {
        stageFrames = 0;
        amplitude = 0;
        sustainAmp = std::pow(10., -p.sustain / 200.);
        decayMul = p.decay ? std::pow(1e-5, 1. / p.decay) : 0;
        releaseMul = p.release ? std::pow(1e-5, 1. / p.release) : 0;
        if (p.fixedVelocity >= 0 && p.fixedVelocity <= 127)
            velocity = p.fixedVelocity;
        float v = velocity / 127.f;
        velocityGain = (p.linear ? v : v * v) * p.sfGain * 0.52f;
    } else {
        const auto &table = Tables::Get();
        auto divisor = table.aeg_att_sps[p.attack * 2];
        attackFactor = divisor ? 1.0 - 65536.0 / divisor : 0;
        velocityGain = std::pow(velocity / 127.0f, 1.5f) * std::exp2(-p.level / 16.f) *
                       (ch == DRUM_CHANNEL ? 0.46f : 1.f);
    }
    filterBend = 0;
    baseCutoff = p.cutoff;
    if (p.sf2 && p.filter) {
        sfK = std::clamp(std::pow(10., (30 - p.resonance) / 200.), 0.18, 1.414);
        SetCutoff(p.cutoff);
    } else if (p.filter) {
        double w = 6.28318530718 * (100 + 18000 * p.cutoff / 8191.0) / SAMPLE_RATE;
        double alpha = std::sin(w) / (2 * (0.707 + p.resonance * 4.0 / 31));
        b0 = b2 = (1 - std::cos(w)) / (2 * (1 + alpha));
        b1 = 2 * b0;
        a1 = -2 * std::cos(w) / (1 + alpha);
        a2 = (1 - alpha) / (1 + alpha);
    }
}
void AicaVoice::Glide(int distance, int time) {
    glideStart =
        distance +
        (frames - glideAt < glideFrames ? glideStart * (1. - double(frames - glideAt) / glideFrames) : 0.);
    glideAt = frames;
    glideFrames = distance && time ? uint64_t(SAMPLE_RATE * .006 * std::exp2(time / 14.)) : 0;
}
void AicaVoice::UpdatePitch(double bend) {
    bendPitch = bend;
    if (frames - glideAt < glideFrames)
        bend += glideStart * (1. - double(frames - glideAt) / glideFrames);
    step = std::clamp(std::exp2((note - p.root + p.tune + bend + modPitch) / 12.0), 1.0 / 4096, 256.0);
}
void AicaVoice::UpdateMix(int volume, int expression, int pan, int reverb) {
    gain = velocityGain * (volume * expression / (127.f * 127.f));
    float angle = std::clamp(pan + p.pan, 0, 127) * (1.57079633f / 127);
    left = std::cos(angle);
    right = std::sin(angle);
    send = std::min(1.f, reverb / 127.f + p.sendOffset);
}
// Trapezoidal state variable filter for a moving cutoff. Keep legacy MPB
// biquad coefficients and its signal path separate.
void AicaVoice::Tone(const int *t) {
    if (!p.sf2 || std::equal(t, t + 8, lastTone))
        return;
    if (!lastTone[0] && t[0] && frames > uint64_t(p.mod.vibDelay))
        vibPhase = std::fmod((frames - p.mod.vibDelay) * p.mod.vibHz / SAMPLE_RATE, 1.);
    std::copy_n(t, 8, lastTone);
    VoiceParams v = original;

    if (t[0] || t[1]) {
        auto &m = v.mod;
        if (!m.vibHz)
            m.vibHz = 5;
        m.vibHz = std::clamp(m.vibHz * std::exp2(t[0] / 40.), .1, 20.);
        m.vibPitch = std::max(0, m.vibPitch + t[1] * 2);
        m.active |= m.vibPitch != 0;
    }
    if (t[2] || t[3]) {
        v.cutoff = std::clamp(v.cutoff + t[2] * 75, 1500, 13500);
        v.resonance = std::clamp(v.resonance + t[3] * 3, 0, 960);
        v.filter = true;
    }
    auto time = [](int value, int delta) {
        return delta ? int(std::min(5000000., std::max(1, value) * std::exp2(delta / 12.))) : value;
    };
    v.attack = time(v.attack, t[4]);
    v.decay = time(v.decay, t[5]);
    v.release = time(v.release, t[6]);
    v.mod.vibDelay = time(v.mod.vibDelay, t[7]);
    if (p.cutoff != v.cutoff || p.resonance != v.resonance || p.filter != v.filter) {
        sfK = std::clamp(std::pow(10., (30 - v.resonance) / 200.), .18, 1.414);
        SetCutoff(baseCutoff + v.cutoff - p.cutoff);
        if (!v.filter && !filterBend)
            z1 = z2 = 0;
    }
    if (p.attack != v.attack && state == EG_Attack)
        stageFrames = int(amplitude * v.attack);
    if (p.decay != v.decay)
        decayMul = v.decay ? std::pow(1e-5, 1. / v.decay) : 0;
    if (p.release != v.release)
        releaseMul = v.release ? std::pow(1e-5, 1. / v.release) : 0;
    if (!v.mod.vibPitch && p.mod.vibPitch)
        modPitch = 0;
    p = v;
}
void AicaVoice::FilterBend(double cents) {
    if (!p.sf2 || filterBend == cents)
        return;
    if (!p.filter && !filterBend)
        sfK = 1.414;
    filterBend = cents;
    if (!p.filter && !cents)
        z1 = z2 = 0;
    SetCutoff(baseCutoff);
}
void AicaVoice::SetCutoff(double cents) {
    baseCutoff = cents;
    cents += filterBend;
    double hz = 8.176 * std::exp2(std::clamp(cents, 1500., 13500.) / 1200.);
    sfG = std::tan(3.14159265359 * hz / SAMPLE_RATE);
}
double AicaVoice::LowPass(double x) {
    double band = (z1 + sfG * (x - z2)) / (1 + sfG * (sfG + sfK));
    double low = z2 + sfG * band;
    z1 = 2 * band - z1;
    z2 = 2 * low - z2;
    return low;
}
void AicaVoice::Modulate(uint64_t frame) {
    const auto &m = p.mod;
    auto triangle = [frame](int delay, double hz) {
        if (frame <= uint64_t(delay))
            return 0.;
        double phase = (frame - delay) * hz / SAMPLE_RATE;
        return 1. - 4. * std::abs(std::fmod(phase + .25, 1.) - .5);
    };
    double lfo = triangle(m.lfoDelay, m.lfoHz);
    double vib = 0;
    if (frame > uint64_t(m.vibDelay)) {
        if (!lastTone[0] && !vibPhase)
            vib = triangle(m.vibDelay, m.vibHz);
        else {
            vibPhase = std::fmod(vibPhase + m.vibHz * 16. / SAMPLE_RATE, 1.);
            vib = 1. - 4. * std::abs(std::fmod(vibPhase + .25, 1.) - .5);
        }
    }
    if (Releasing()) {
        modEnvelope =
            m.release ? std::max(0., releaseStart - double(frame - modReleaseFrame) / m.release) : 0.;
    } else {
        double t = double(frame) - m.delay;
        if (t < 0)
            modEnvelope = 0;
        else if (t < m.attack)
            modEnvelope = t / m.attack;
        else if (t < m.attack + m.hold)
            modEnvelope = 1;
        else
            modEnvelope = m.decay ? std::max(m.sustain, 1. - (t - m.attack - m.hold) / m.decay) : m.sustain;
    }
    if (m.vibPitch || m.envPitch || m.lfoPitch) {
        modPitch = (m.vibPitch * vib + m.envPitch * modEnvelope + m.lfoPitch * lfo) / 100.;
        UpdatePitch(bendPitch);
    }
    if (m.lfoFilter || m.envFilter)
        SetCutoff(p.cutoff + m.lfoFilter * lfo + m.envFilter * modEnvelope);
    if (m.lfoVolume)
        modLevel = std::min(std::pow(10., lfo * m.lfoVolume / 200.), 1. / p.sfGain);
}
// SF2 uses a linear amplitude attack and logarithmic decay/release.
// Hold and decay were scaled for the played key when selecting the zone.
bool AicaVoice::FontEnvelope() {
    if (state == EG_Release) {
        amplitude *= releaseMul;
        return amplitude > 1e-5;
    }
    if (state == EG_Attack) {
        if (stageFrames < p.attack) {
            amplitude = double(++stageFrames) / p.attack;
            return true;
        }
        amplitude = 1;
        state = EG_Decay1;
        stageFrames = 0;
    }
    if (state == EG_Decay1 && stageFrames++ >= p.hold) {
        amplitude *= decayMul;
        if (amplitude <= sustainAmp) {
            amplitude = sustainAmp;
            state = EG_Decay2;
        }
    }
    return amplitude > 1e-5;
}
void AicaVoice::Step(int32_t &l, int32_t &r, int32_t &rev) {
    if (frames++ < uint64_t(p.delay)) {
        if (Releasing())
            ForceStop();
        return;
    }
    if (p.sf2) {
        if (p.mod.active && ((frames - 1 - uint64_t(p.delay)) & 15) == 0)
            Modulate(frames - 1);
        if (!FontEnvelope()) {
            ForceStop();
            return;
        }
    } else {
        if (channel == DRUM_CHANNEL && frames > 6 * SAMPLE_RATE)
            KeyOff();
        auto &table = Tables::Get();
        if (state == EG_Attack) {
            attenuation *= attackFactor;
            if (attenuation <= 1) {
                attenuation = 0;
                state = EG_Decay1;
            }
        } else {
            if (state == EG_Decay1 && attenuation >= p.breakpoint)
                state = EG_Decay2;
            int rate = state == EG_Release ? p.release : state == EG_Decay1 ? p.decay : p.sustain;
            attenuation += table.aeg_dsr_sps[2 * rate] / 65536.0;
            if (attenuation >= 1023) {
                ForceStop();
                return;
            }
        }
    }
    bool loop = p.loop && !(p.loopUntilRelease && Releasing());
    int end = loop && p.loopEnd ? p.loopEnd : p.length;
    int i = int(position);
    int next = i + 1;
    if (next == end)
        next = loop ? p.loopStart : i;
    double x = p.samples[i] + (position - i) * (p.samples[next] - p.samples[i]);
    if (p.sf2 && (p.filter || filterBend)) {
        x = LowPass(x);
    } else if (p.filter) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        x = y;
    }
    float env = p.sf2 ? float(amplitude * modLevel) : Tables::Get().tl_lut[int(attenuation / 4)] / 32768.f;
    float level = float(x) * gain * env;
    l += int32_t(level * left);
    r += int32_t(level * right);
    rev += int32_t(level * send);
    position += step;
    if (position >= end) {
        if (loop) {
            position = p.loopStart + std::fmod(position - end, end - p.loopStart);
            if (position >= end)
                position = p.loopStart;
        } else
            ForceStop();
    }
}
} // namespace Aica
