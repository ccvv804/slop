#pragma once
#include <stdint.h>
#include <cmath>
#include <algorithm>

namespace Aica {
constexpr int SAMPLE_RATE = 44100;
constexpr int VOICE_LIMITS[] = {64,128,256,512,1024};
constexpr int DEFAULT_VOICES = 256;
constexpr int MAX_VOICES = 1024;
// SoundFont regions per Note On, independent of the shared playback budget.
constexpr int MAX_LAYERS = 64;
constexpr int MIDI_CHANNELS = 16;
constexpr int DRUM_CHANNEL = 9; // 0-indexed (Channel 10)

// AICA ADPCM decoding constants (YMZ280B compatible)
inline const int32_t ADPCM_QS[8] = {0x0e6, 0x0e6, 0x0e6, 0x0e6, 0x133, 0x199, 0x200, 0x266};

inline const int32_t ADPCM_SCALE[16] = {1, 3, 5, 7, 9, 11, 13, 15, -1, -3, -5, -7, -9, -11, -13, -15};

inline int32_t DecodeADPCM(uint32_t sample, int32_t prev, int32_t &quant) {
    int32_t sign = 1 - 2 * (int32_t)(sample / 8);
    uint32_t data = sample & 7;
    int32_t rv = (quant * ADPCM_SCALE[data]) >> 3;
    if (rv > 0x7FFF)
        rv = 0x7FFF;
    rv = sign * rv + prev;
    quant = (quant * ADPCM_QS[data]) >> 8;
    quant = std::clamp(quant, 127, 24576);
    return std::clamp(rv, -32768, 32767);
}

// AICA Logarithmic Total Level (TL) attenuation lookup table
// 0 = full volume (32768), every 16 steps is 6dB cut
struct Tables {
    int32_t tl_lut[1024];

    uint32_t aeg_att_sps[64];
    uint32_t aeg_dsr_sps[64];

    Tables() {
        for (int i = 0; i < 256; i++) {
            tl_lut[i] = (int32_t)((1 << 15) / std::pow(2.0, i / 16.0));
        }
        for (int i = 256; i < 1024; i++) {
            tl_lut[i] = 0;
        }

        const double att_time[64] = {
            -1,     -1,     8100.0, 6900.0, 6000.0, 4800.0, 4000.0, 3400.0, 3000.0, 2400.0, 2000.0,
            1700.0, 1500.0, 1200.0, 1000.0, 860.0,  760.0,  600.0,  500.0,  430.0,  380.0,  300.0,
            250.0,  220.0,  190.0,  150.0,  130.0,  110.0,  95.0,   76.0,   63.0,   55.0,   47.0,
            38.0,   31.0,   27.0,   24.0,   19.0,   15.0,   13.0,   12.0,   9.4,    7.9,    6.8,
            6.0,    4.7,    3.8,    3.4,    3.0,    2.4,    2.0,    1.8,    1.6,    1.3,    1.1,
            0.93,   0.85,   0.65,   0.53,   0.44,   0.40,   0.35,   0.0,    0.0};
        const double dsr_time[64] = {-1,      -1,      118200.0, 101300.0, 88600.0, 70900.0, 59100.0, 50700.0,
                                     44300.0, 35500.0, 29600.0,  25300.0,  22200.0, 17700.0, 14800.0, 12700.0,
                                     11100.0, 8900.0,  7400.0,   6300.0,   5500.0,  4400.0,  3700.0,  3200.0,
                                     2800.0,  2200.0,  1800.0,   1600.0,   1400.0,  1100.0,  920.0,   790.0,
                                     690.0,   550.0,   460.0,    390.0,    340.0,   270.0,   230.0,   200.0,
                                     170.0,   140.0,   110.0,    98.0,     85.0,    68.0,    57.0,    49.0,
                                     43.0,    34.0,    28.0,     25.0,     22.0,    18.0,    14.0,    12.0,
                                     11.0,    8.5,     7.1,      6.1,      5.4,     4.3,     3.6,     3.1};

        const double eg_allsteps = 1024.0 * 65536.0 - 1.0;
        for (int i = 0; i < 64; i++) {
            if (att_time[i] < 0)
                aeg_att_sps[i] = 0;
            else if (att_time[i] == 0)
                aeg_att_sps[i] = 65536;
            else {
                double scnt = 44.1 * att_time[i];
                double factor = (1.0 / (1.0 - 1.0 / std::pow(0x280, 1.0 / scnt))) * 65536.0;
                aeg_att_sps[i] = (uint32_t)std::llround(factor);
            }

            if (dsr_time[i] < 0)
                aeg_dsr_sps[i] = 0;
            else if (dsr_time[i] == 0)
                aeg_dsr_sps[i] = (uint32_t)eg_allsteps;
            else {
                double scnt = 44.1 * dsr_time[i];
                aeg_dsr_sps[i] = (uint32_t)std::lround(eg_allsteps / scnt);
            }
        }
    }

    static const Tables &Get() {
        static Tables instance;
        return instance;
    }
};

enum EGState {
    EG_Idle = 0,
    EG_Attack = 1,
    EG_Decay1 = 2,
    EG_Decay2 = 3, // Sustain stage
    EG_Release = 4
};

enum SampleFormat { FMT_PCM16 = 0, FMT_PCM8 = 1, FMT_ADPCM = 2 };
} // namespace Aica
