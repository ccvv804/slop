#pragma once
#include <array>
#include <vector>
#include <cstdint>
namespace Aica {
enum class XgMode { Auto, Force, Off };
struct XgStats {
    unsigned accepted = 0, ignored = 0, native = 0, other = 0, invalid = 0, reset = 0, fx = 0, part = 0,
             drums = 0, bulk = 0;
    unsigned fallback = 0, keyFallback = 0, empty = 0, last = 0, nrpn = 0;
};
struct XgEq {
    // Peaking and shelving EQ, transposed direct form II
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2]{}, z2[2]{};
    bool active = false;
    void Set(int gain, int freq, int q, int shelf = 0);
    inline float Step(float x, int side) {
        if (!active)
            return x;
        auto y = b0 * x + z1[side];
        z1[side] = b1 * x - a1 * y + z2[side];
        z2[side] = b2 * x - a2 * y;
        return float(y);
    }
};
struct XgPart {
    int bankL = 0, dry = 127, lo = 1, hi = 127, hpf = 0, kitMode = 0;
    int peg[4]{}, eq[4]{64, 64, 12, 54};
    XgEq tone[2];
    void Equalize();
};
struct XgBus {
    float l = 0, r = 0, rev = 0, cho = 0, var = 0;
};
struct XgUnit {
    int type = 0, sub = 0, part = 127, level = 64, pan = 64, sendR = 0, sendC = 0;
    int param[16]{}, depth[5]{};
    std::vector<float> line = std::vector<float>(2 * 131072);
    unsigned head = 0, tail = 0, filled = 0;
    float lp[2]{}, ap[2]{}, hold[2]{}, env[2]{}, mod = 0, low = 0, rate = 0, depthSamples = 0, feedback = 0,
                                                 wet = 0;
    double phase = 0;
    void Clear();
    void Select(int h, int l);
    void Tune();
    void Step(float &l, float &r, bool system);
};
struct XgState {
    XgStats stats;
    int atten = 0;
    bool system = false;
    XgUnit reverb, chorus, variation, insert[4];
    XgEq eq[5];
    int eqData[21]{};
    void Reset();
    void EQ(int a, int n);
};
} // namespace Aica
