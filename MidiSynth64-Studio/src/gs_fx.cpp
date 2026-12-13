#include "gs.h"
#include "aica_defs.h"
namespace Aica {
// Software approximations, retaining the Studio reverb at its default settings.
GsFx::GsFx() : pre(8192), delay(32768), chorus(8192), echo(65536) {}
void GsFx::Time() {
    // SC-88 Delay Time Center uses nine piecewise-linear ranges.
    constexpr int code[] = {0, 20, 35, 45, 55, 70, 80, 90, 105, 115};
    constexpr double ms[] = {0, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    int j = 1;
    while (j < 9 && dly[2] > code[j])
        ++j;
    double center = ms[j - 1] + (ms[j] - ms[j - 1]) * (dly[2] - code[j - 1]) / (code[j] - code[j - 1]);
    for (int i = 0; i < 3; i++) {
        double ratio = i ? dly[2 + i] / 24. : 1.;
        taps[i] = std::clamp(int(std::lround(SAMPLE_RATE * .001 * center * ratio)), 1, int(SAMPLE_RATE));
    }
}
void GsFx::Eq(int address, int value) {
    eq[address] = value;
    for (int i = 0; i < 2; i++) {
        int freq = (i ? 3000 : 200) * (1 + eq[2 * i]);
        coeff[i] = float(1. - std::exp(-6.283185307 * freq / SAMPLE_RATE));
        shelf[i] = float(std::pow(10., (eq[2 * i + 1] - 64) / 20.) - 1.);
    }
}
int GsFx::Equalize(int x, int side) {
    auto &z = eqMem[side];
    for (int i = 0; i < 2; i++)
        z[i] += coeff[i] * (x - z[i]);
    return int(x + shelf[0] * z[0] + shelf[1] * (x - z[1]));
}
void GsFx::ClearRoom(DspReverb &dsp) {
    toChorus = 0;
    revLow = 0;
    std::fill(pre.begin(), pre.end(), 0.f);
    std::fill(delay.begin(), delay.end(), 0.f);
    dsp.Reset();
}
void GsFx::Reset(DspReverb &dsp) {
    head = 0;
    echoLow = 0;
    chorusToDelay = 0;
    std::fill(echo.begin(), echo.end(), 0.f);
    for (auto &z : eqMem)
        z[0] = z[1] = 0;
    eq = {0, 64, 0, 64};
    Eq(0, 0);
    Set(dsp, 0x50, 0);
    phase = revLow = chorusLow = 0;
    tail = 0;
    ClearRoom(dsp);
    std::fill(chorus.begin(), chorus.end(), 0.f);
    values = {4, 4, 0, 64, 64, 0, 0, 0, 2, 0, 64, 8, 80, 3, 19, 0};
    dsp.Configure(.84f, .2f);
}
void GsFx::Set(DspReverb &dsp, int addr, int n) {
    if (addr == 0x40) {
        chorusToDelay = n;
        return;
    }
    if (addr >= 0x50) {
        if (addr == 0x50) {
            // Approximate macro voicings. Explicit parameter writes override the preset.
            constexpr int presets[10][10] = {
                {0, 97, 1, 1, 127, 0, 0, 64, 80, 0},      {0, 106, 1, 1, 127, 0, 0, 64, 84, 0},
                {0, 111, 1, 1, 127, 0, 0, 64, 88, 0},     {0, 84, 1, 1, 127, 0, 0, 64, 80, 0},
                {0, 97, 12, 24, 0, 127, 127, 64, 86, 0},  {0, 105, 12, 24, 0, 127, 127, 64, 86, 0},
                {0, 111, 12, 24, 0, 127, 127, 64, 86, 0}, {0, 87, 12, 24, 0, 127, 127, 64, 86, 0},
                {0, 95, 1, 1, 127, 0, 0, 0, 83, 127},     {0, 99, 8, 16, 100, 127, 127, 64, 96, 0}};
            std::copy_n(presets[n], 10, dly.begin() + 1);
        }
        dly[addr - 0x50] = n;
        Time();
        return;
    }
    auto &p = values;
    p[addr - 0x30] = n;
    if (addr == 0x30) {
        constexpr int times[] = {30, 40, 50, 55, 64, 74, 66, 74};
        p[1] = n;
        p[2] = 0;
        p[3] = 64;
        p[4] = times[n];
        p[5] = n >= 6 ? 48 : 0;
        p[6] = p[7] = 0;
    }
    if (addr == 0x38) {
        chorusToDelay = 0;
        constexpr int presets[8][7] = {{0, 64, 0, 64, 3, 8, 0},   {0, 64, 5, 72, 4, 13, 0},
                                       {0, 64, 8, 80, 3, 19, 0},  {0, 64, 14, 90, 7, 27, 0},
                                       {1, 64, 67, 78, 4, 21, 0}, {0, 64, 90, 9, 5, 30, 0},
                                       {0, 64, 0, 110, 0, 0, 0},  {0, 64, 74, 127, 0, 0, 0}};
        std::copy_n(presets[n], 7, p.begin() + 9);
    }
    constexpr float character[] = {-.11f, -.08f, -.05f, -.02f, 0, .012f, 0, 0};
    dsp.Configure(std::clamp(.84f + character[p[1]] + .00225f * (p[4] - 64), .32f, .974f),
                  std::clamp(.2f + p[2] * .07f + (p[1] == 5 ? -.12f : 0.f), 0.f, .85f));
}
void GsFx::Step(DspReverb &dsp, int rev, int cho, int echoIn, int &left, int &right) {
    const auto &p = values;
    left = right = 0;
    if (p[6])
        cho += toChorus;
    toChorus = 0;
    if (cho)
        tail = SAMPLE_RATE * 5;
    if (tail) {
        if (!--tail) {
            std::fill(chorus.begin(), chorus.end(), 0.f);
            chorusLow = 0;
        }
        float a = 1.f / (1 + p[9] * .7f);
        chorusLow += a * (cho - chorusLow);
        auto read = [&](float wave) {
            float d = std::max(1.f, 12.f + p[12] * (p[8] >= 6 ? 32.f : 9.f) + wave * p[14] * 2);
            size_t i = (head - size_t(d)) & 8191;
            return chorus[i] + (chorus[(i - 1) & 8191] - chorus[i]) * (d - int(d));
        };
        float wave = 1.f - 4.f * std::abs(phase - .5f);
        phase += (.1f + p[13] * .06f) / SAMPLE_RATE;
        if (phase >= 1)
            phase -= 1;
        float l = read(wave), r = read(-wave);
        chorus[head & 8191] = std::clamp(chorusLow + (l + r) * (.00355f * p[11]), -2000000.f, 2000000.f);
        left = int(l * p[10] / 160.f);
        right = int(r * p[10] / 160.f);
        rev += int((left + right) * (p[15] / 254.f));
    }
    echoIn += int((left + right) * (chorusToDelay / 254.f));
    echoLow += (echoIn - echoLow) / (1.f + dly[1] * .75f);
    auto tap = [&](int i) { return echo[(head - taps[i]) & 65535]; };
    float center = tap(0);
    echo[head & 65535] = std::clamp(echoLow + center * ((dly[9] - 64) / 65.f), -2000000.f, 2000000.f);
    float dl = (center * dly[5] + tap(1) * dly[6]) / (127.f * 127.f);
    float dr = (center * dly[5] + tap(2) * dly[7]) / (127.f * 127.f);
    left += int(dl * dly[8]);
    right += int(dr * dly[8]);
    rev += int((dl + dr) * .5f * dly[10]);
    if (dsp.IsEnabled()) {
        if (p[2])
            revLow += (rev - revLow) / (1.f + p[2] * .8f);
        else
            revLow = float(rev);
        pre[head & 8191] = revLow;
        int input = p[7] || p[2] ? int(pre[(head - size_t(p[7] * 44.1)) & 8191]) : rev;
        int l = 0, r = 0;
        if (p[1] >= 6) {
            size_t t = 441 + p[4] * 116;
            float repeat = delay[(head - t) & 32767];
            delay[head & 32767] = std::clamp(input + repeat * (p[5] / 143.f), -2000000.f, 2000000.f);
            l = int(repeat * .44f);
            r = p[1] == 6 ? l : int(delay[(head - 2 * t) & 32767] * .44f);
        } else
            dsp.Process(input, input, l, r);
        // One sample of latency breaks the two-way effects loop.
        if (p[6])
            toChorus = std::clamp(int((double(l) + r) * p[3] * p[6] / (64. * 254.)), -1000000, 1000000);
        left += int(l * (p[3] / 64.f));
        right += int(r * (p[3] / 64.f));
    }
    ++head;
}
} // namespace Aica
