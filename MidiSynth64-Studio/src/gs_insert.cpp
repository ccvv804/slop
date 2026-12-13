#include "gs_insert.h"
#include "aica_defs.h"
#include <cmath>
#include <algorithm>
#include <initializer_list>

namespace Aica {
namespace {
constexpr double Tau = 6.283185307179586;
struct Algorithm {
    int code;
    const wchar_t *label;
    int one, two;
};
constexpr Algorithm algorithms[] = {{0, L"Thru", 0, 0},
                                    {0x101, L"Spectrum", 21, 22},
                                    {0x123, L"Stereo Flanger", 6, 8},
                                    {0x124, L"Step Flanger", 6, 8},
                                    {0x125, L"Tremolo", 4, 5},
                                    {0x126, L"Auto Pan", 4, 5},
                                    {0x131, L"Limiter", 21, 22},
                                    {0x140, L"Hexa Chorus", 4, 18},
                                    {0x144, L"3D Chorus", 4, 18},
                                    {0x150, L"Stereo Delay", 5, 18},
                                    {0x151, L"Mod Delay", 7, 18},
                                    {0x153, L"4 Tap Delay", 11, 18},
                                    {0x154, L"Time Ctrl Delay", 3, 5},
                                    {0x155, L"Reverb", 5, 18},
                                    {0x156, L"Gate Reverb", 18, 22},
                                    {0x160, L"2 Pitch Shifter", 3, 7},
                                    {0x161, L"FB Pitch Shift", 3, 5},
                                    {0x170, L"3D Auto", 4, 6},
                                    {0x171, L"3D Manual", 3, 22},
                                    {0x200, L"OD > Chorus", 4, 12},
                                    {0x201, L"OD > Flanger", 4, 12},
                                    {0x202, L"OD > Delay", 4, 12},
                                    {0x203, L"DS > Chorus", 4, 12},
                                    {0x204, L"DS > Flanger", 4, 12},
                                    {0x205, L"DS > Delay", 4, 12},
                                    {0x206, L"EH > Chorus", 3, 12},
                                    {0x207, L"EH > Flanger", 3, 12},
                                    {0x209, L"Chorus > Delay", 7, 12},
                                    {0x20b, L"Chorus > Flanger", 7, 12},
                                    {0x405, L"Bass Multi", 8, 21},
                                    {0x1100, L"Chorus / Delay", 7, 12},
                                    {0x1101, L"Flanger / Delay", 7, 12},
                                    {0x1105, L"OD / Phaser", 4, 9},
                                    {0x1107, L"Phaser / Rotary", 4, 17},
                                    {0x100, L"Stereo EQ", 22, 0},
                                    {0x102, L"Enhancer", 3, 4},
                                    {0x103, L"Humanizer", 5, 22},
                                    {0x110, L"Overdrive", 3, 21},
                                    {0x111, L"Distortion", 3, 21},
                                    {0x120, L"Phaser", 3, 4},
                                    {0x121, L"Auto Wah", 5, 7},
                                    {0x122, L"Rotary", 13, 22},
                                    {0x130, L"Compressor", 21, 22},
                                    {0x141, L"Tremolo Chorus", 7, 18},
                                    {0x142, L"Stereo Chorus", 6, 18},
                                    {0x143, L"Space D", 4, 18},
                                    {0x152, L"3 Tap Delay", 6, 18},
                                    {0x157, L"3D Delay", 6, 18},
                                    {0x172, L"Lo-Fi 1", 18, 21},
                                    {0x173, L"Lo-Fi 2", 6, 18},
                                    {0x208, L"Enhancer > Delay", 3, 12},
                                    {0x20a, L"Flanger > Delay", 6, 12},
                                    {0x300, L"Rotary Multi", 3, 19},
                                    {0x400, L"GTR Multi 1", 8, 21},
                                    {0x401, L"GTR Multi 2", 8, 21},
                                    {0x402, L"GTR Multi 3", 4, 8},
                                    {0x403, L"Clean Gt Multi 1", 16, 20},
                                    {0x404, L"Clean Gt Multi 2", 4, 21},
                                    {0x406, L"Rhodes Multi", 19, 20},
                                    {0x500, L"Keyboard Multi", 3, 4},
                                    {0x1102, L"Chorus / Flanger", 7, 12},
                                    {0x1103, L"OD1 / OD2", 4, 9},
                                    {0x1104, L"OD / Rotary", 4, 17},
                                    {0x1106, L"OD / Auto Wah", 4, 10},
                                    {0x1108, L"Phaser / Wah", 4, 10}};
static_assert(sizeof(algorithms) / sizeof(*algorithms) == 65, "64 insert types plus Thru");
double unit(int x) { return x / 127.; }
double blend(double x, double wet, int mix) { return x + (wet - x) * unit(mix); }
double rate(int v) {
    return v < 100 ? .05 * (v + 1) : v <= 119 ? 5. + (v - 99) * .1 : std::min(10., 7. + (v - 119) * .5);
}
double fb(int v) { return std::clamp((v - 64) * .02, -.96, .96); }
double gain(int v) { return std::pow(10., std::clamp(v - 64, -12, 12) / 20.); }
double freq(int v, double base = 250) { return std::min(16500., base * std::exp2((v / 8) / 3.)); }
double pre(int x) {
    return x <= 50    ? .1 * x
           : x <= 60  ? 5 + .5 * (x - 50)
           : x <= 100 ? x - 50
                      : std::min(100, 50 + 2 * (x - 100));
}
double delay3(int n) {
    return n <= 50    ? n * .1
           : n <= 60  ? 5. + .5 * (n - 50)
           : n <= 90  ? n - 50.
           : n <= 116 ? 40. + 10. * (n - 90)
                      : std::min(500., 300. + 20. * (n - 116));
}
double time1(int x) { return std::min(1000., x <= 70 ? 200. + 5 * x : 550. + 10 * (x - 70)); }
double pan(int v, int side) { return std::min(1., (side ? v : 127 - v) / 63.); }
} // namespace
const wchar_t *GsInsert::Name(int id) {
    for (auto &a : algorithms)
        if (a.code == id)
            return a.label;
    return nullptr;
}
void GsInsert::Clear() {
    for (auto &l : lane)
        l = {};
    for (auto &pair : history)
        for (auto &h : pair)
            h.head = h.valid = 0;
    std::fill_n(phase, 8, 0.);
    std::fill_n(rotor, 2, 0.);
    std::fill_n(feed, 2, 0.);
    std::fill_n(tapTime, 2, 0.);
    for (auto &r : room)
        std::fill_n(r, 4, 0.);
    frame = tail = 0;
    seed = 1;
}
void GsInsert::Reset() {
    reg = {};
    reg[23] = 40;
    reg[28] = reg[30] = 64;
    reg[31] = 1;
    control[0] = control[1] = 0;
    Select(0);
}
void GsInsert::Select(int id) {
    type = id;
    Clear();
    for (auto &a : algorithms)
        if (a.code == id) {
            target[0] = a.one;
            target[1] = a.two;
            break;
        }
    reg[0] = id >> 8;
    reg[1] = id & 255;
    std::fill(reg.begin() + 3, reg.begin() + 23, 0);
    auto init = [&](int addr, std::initializer_list<int> values) {
        std::copy(values.begin(), values.end(), reg.begin() + addr);
    };
    init(18, {64, 64, 64, 64, 127});
    // Starting voicings for SoundFonts. DT1 parameter writes take priority.
    switch (id) {
    case 0x101:
        init(3, {60, 65, 67, 70, 66, 63, 60, 59, 1});
        break;
    case 0x123:
        init(3, {0, 120, 16, 11, 24, 104, 90});
        reg[22] = 104;
        break;
    case 0x124:
        init(3, {10, 5, 95, 79, 90, 54});
        reg[22] = 96;
        break;
    case 0x125:
    case 0x126:
        init(3, {2, 60, 96});
        break;
    case 0x131:
        init(3, {85, 2, 16, 1});
        break;
    case 0x140:
        init(3, {24, 8, 82, 5, 66, 16});
        reg[22] = 112;
        break;
    case 0x144:
        init(3, {10, 8, 72});
        reg[22] = 80;
        break;
    case 0x150:
        init(3, {101, 116, 88, 0, 0, 0, 0, 112});
        reg[18] = 74;
        break;
    case 0x151:
        init(3, {90, 108, 88, 0, 12, 21, 90, 112});
        reg[18] = 61;
        break;
    case 0x153:
        init(3, {60, 20, 40, 0, 127, 115, 105, 95, 80, 110});
        reg[18] = 74;
        break;
    case 0x154:
        init(3, {60, 80, 80, 110, 64});
        reg[18] = 74;
        break;
    case 0x155:
        init(3, {4, 112, 120, 104});
        break;
    case 0x156:
        init(3, {0, 5, 12});
        reg[18] = 65;
        reg[20] = 61;
        reg[22] = 112;
        break;
    case 0x160:
        init(3, {71, 60, 0, 16, 59, 68, 0, 112, 2, 64});
        reg[18] = 74;
        reg[22] = 95;
        break;
    case 0x161:
        init(3, {71, 64, 84, 95, 2, 64});
        reg[20] = 58;
        break;
    case 0x170:
    case 0x171:
        init(3, {64, 25, 1, 1});
        break;
    case 0x200:
    case 0x201:
    case 0x202:
    case 0x203:
    case 0x204:
    case 0x205:
        init(3, {48, 64, 2, 1});
        reg[22] = 80;
        if (id == 0x202 || id == 0x205)
            init(8, {111, 80, 110, 0, 74});
        else if (id == 0x201 || id == 0x204)
            init(8, {16, 11, 40, 104, 49});
        else
            init(8, {10, 8, 72, 64, 64});
        break;
    case 0x206:
    case 0x207:
        init(3, {64, 110});
        if (id == 0x206)
            init(8, {64, 8, 101, 64, 64});
        else
            init(8, {16, 11, 24, 104, 74});
        reg[22] = 88;
        break;
    case 0x209:
    case 0x20b:
    case 0x1100:
    case 0x1101:
        init(3, {10, 9, 120, 64, 64, 111, 80, 110, 0, 74});
        if (id == 0x20b)
            init(8, {16, 11, 24, 104, 64});
        if (id == 0x1101)
            init(3, {16, 11, 24, 104});
        if (id >= 0x1100)
            init(18, {22, 115, 106, 115, 96});
        break;
    case 0x405:
        init(3, {72, 100, 75, 1, 0, 48, 2, 1, 1, 66, 72, 1, 68, 64, 0, 5, 20, 102, 64, 76});
        break;
    case 0x1105:
    case 0x1107:
        init(3, {0, 48, 2, 1, 0, 36, 16, 64, 16, 110});
        if (id == 0x1107)
            init(3, {36, 16, 64, 16, 110, 6, 106, 3, 127, 17, 112, 11, 64, 96, 0});
        init(18, {16, 96, 112, 110, 112});
        break;
    case 0x100:
        init(3, {0, 69, 0, 64, 72, 1, 72, 56, 1, 56});
        break;
    case 0x102:
        init(3, {64, 100});
        reg[19] = 67;
        break;
    case 0x103:
        init(3, {48, 1, 0, 10});
        break;
    case 0x110:
    case 0x111:
        init(3, {48, 2, 1});
        reg[22] = 96;
        break;
    case 0x120:
        init(3, {36, 16, 64, 16, 100});
        reg[22] = 104;
        break;
    case 0x121:
        init(3, {1, 0, 68, 62, 40, 72, 1});
        reg[22] = 96;
        break;
    case 0x122:
        init(3, {6, 106, 3, 127, 17, 112, 11, 64, 96, 0, 0});
        break;
    case 0x130:
        init(3, {72, 100, 1});
        reg[22] = 104;
        break;
    case 0x141:
        init(3, {16, 8, 40, 80, 60, 96});
        reg[18] = 96;
        break;
    case 0x142:
        init(3, {0, 100, 10, 8, 111, 0, 90});
        reg[22] = 104;
        break;
    case 0x143:
        init(3, {32, 8, 95, 90});
        reg[22] = 96;
        break;
    case 0x157:
        init(3, {116, 106, 110, 80, 40, 64, 64, 110});
        reg[18] = 74;
        break;
    case 0x152:
        init(3, {20, 0, 7, 80, 127, 96, 96, 110});
        reg[18] = 74;
        break;
    case 0x172:
        init(3, {2, 6, 2});
        reg[18] = 127;
        break;
    case 0x173:
        init(3, {2, 1, 32, 0, 64, 0, 127, 0, 0, 127, 0, 0, 127, 0, 1, 127});
        break;
    case 0x208:
    case 0x20a:
        init(3, {64, 100, 24, 104, 64, 111, 80, 112, 0, 74});
        if (id == 0x20a)
            init(3, {16, 11});
        reg[22] = 88;
        break;
    case 0x300:
        init(3, {13, 1, 64, 72, 1, 64, 64, 6, 106, 3, 127, 17, 112, 11, 64, 96, 0, 0, 0, 96});
        break;
    case 0x400:
    case 0x402:
        init(3, {100, 80, 100, 1, 0, 80, 2, 1, 69, 74, 1, 0, 8, 30, 102, 40, 60, 81, 15, 110});
        if (id == 0x402) {
            init(3, {1, 60, 10, 1});
            init(11, {64, 64});
            init(16, {64, 89, 50, 32, 96, 30, 88});
        }
        break;
    case 0x401:
        init(3, {70, 110, 90, 1, 0, 80, 2, 1, 1, 64, 56, 1, 69, 54, 0, 8, 96, 102, 70, 80});
        break;
    case 0x403:
        init(3, {50, 100, 75, 1, 64, 56, 1, 69, 64, 0, 8, 40, 79, 100, 24, 84, 110, 30, 64, 95});
        break;
    case 0x404:
        init(3, {1, 55, 40, 29, 80, 1, 64, 72, 1, 64, 64, 0, 8, 20, 102, 100, 6, 72, 80, 76});
        break;
    case 0x406:
        init(3, {64, 64, 36, 16, 32, 16, 64, 0, 127, 10, 8, 64, 104, 65, 1, 2, 60, 64, 1, 110});
        break;
    case 0x500:
        init(3, {50, 30, 67, 64, 1, 69, 61, 71, 64, 2, 60, 36, 8, 90, 80, 75, 20, 96, 40, 96});
        break;
    case 0x1102:
        init(3, {16, 8, 120, 0, 64, 16, 11, 24, 104, 64});
        init(18, {22, 110, 106, 110, 88});
        break;
    case 0x1103:
    case 0x1104:
    case 0x1106:
    case 0x1108:
        init(3, {0, 48, 2, 1});
        init(8, {1, 0, 68, 62, 40, 72, 1});
        init(18, {16, 96, 112, 110, 110});
        if (id == 0x1103)
            init(8, {1, 76, 2, 1});
        if (id == 0x1104)
            init(8, {6, 106, 3, 127, 17, 112, 11, 64, 96, 0});
        if (id == 0x1108)
            init(3, {36, 16, 64, 16, 110});
        break;
    }
    Update();
}
void GsInsert::Update() {
    value = reg;
    for (int i = 0; i < 2; i++)
        if (reg[27 + 2 * i] && target[i]) {
            int span = (type == 0x103 && !i) ? 4 : 127;
            int &v = value[target[i]];
            v = std::clamp(v + int(std::lround(control[i] * (reg[28 + 2 * i] - 64) * span / (127. * 63))), 0,
                           span);
        }
}
void GsInsert::Control(int source, int amount) {
    for (int i = 0; i < 2; i++)
        if (source && source == reg[27 + 2 * i]) {
            control[i] = amount;
            Update();
        }
}
bool GsInsert::Write(int a, const uint8_t *bytes, int count, bool apply) {
    if (a == 0) {
        if (count != 2)
            return false;
        int id = bytes[0] * 256 + bytes[1];
        if (id == 0x20c)
            id = 0x300; // alternate appendix code for Rotary Multi
        if (!Name(id))
            return false;
        if (apply)
            Select(id);
        return true;
    }
    if (a < 3 || a + count > 32)
        return false;
    for (int i = 0; i < count; i++) {
        int k = i + a, n = bytes[i];
        if (k == 26 || (k == 31 && n > 1))
            return false;
        if (apply) {
            if (k == 27 || k == 29)
                control[(k - 27) / 2] = 0;
            reg[k] = n;
        }
    }
    if (apply)
        Update();
    return true;
}

double GsInsert::Lane::Low(double x, int state, double hz) {
    double k = std::clamp(hz * Tau / SAMPLE_RATE, .0001, 2.);
    return low[state] += k / (1. + k) * (x - low[state]);
}
double GsInsert::Lane::Color(double x, int lo, int hi, double lf, double hf) {
    return x + (gain(lo) - 1) * Low(x, 0, lf) + (gain(hi) - 1) * (x - Low(x, 1, hf));
}
// Trapezoidal state-variable filter for moving resonances.
double GsInsert::Filter::Run(double x, double hz, double q, bool band) {
    double g = std::tan(std::clamp(hz, 20., 18000.) * Tau * .5 / SAMPLE_RATE);
    double b = (integrator + g * (x - memory)) / (1. + g * (g + 1. / q)), l = memory + g * b;
    integrator = 2 * b - integrator;
    memory = 2 * l - memory;
    return band ? b / q : l;
}
double GsInsert::Lane::Peak(double x, int n, int f, int q, int level) {
    return x + (gain(level) - 1) *
                   filter[n].Run(x, freq(f, 200), std::min(9., std::exp2(std::min(q, 4) - 1.)), true);
}
double GsInsert::Lane::Drive(double x, int drive, bool hard, int amp, bool cabinet) {
    double u = (x - Low(x, 4, 85)) * (1 + unit(drive) * unit(drive) * (hard ? 135. : 55.));
    u = hard ? std::clamp(u, -1., 1.) : u / (1. + std::abs(u));
    if (cabinet)
        u = Low(u, 5, 2800. + std::min(3, amp) * 1150.);
    return u * (.45 + .22 * (1. - unit(drive)));
}
double GsInsert::Lane::Compress(double x, int attack, int sustain) {
    double mag = std::abs(x);
    envelope += (mag - envelope) * (mag > envelope ? 1. / (1 + attack * 3) : .00036);
    return x * (1. + unit(sustain) * 2.) / (1. + envelope * (1. + unit(sustain) * 6.));
}
double GsInsert::Lane::Phaser(double x, int manual, int depth, int res, int mix, double wave) {
    double hz = (100. + manual * 12.) * std::exp2(wave * unit(depth) * 2.6);
    double a = (1 - hz * Tau / SAMPLE_RATE) / (1 + hz * Tau / SAMPLE_RATE);
    double y = x + feedback * unit(res) * .88;
    for (auto &z : ph) {
        double t = z - a * y;
        z = y + a * t;
        y = t;
    }
    feedback = std::clamp(y, -2., 2.);
    return (x + y * unit(mix)) * .8;
}
double GsInsert::Lane::Wah(double x, int mode, int manual, int peak, int depth, double wave, int sense) {
    double follow = Low(std::abs(x), 6, 22.);
    double pos = std::clamp(unit(manual) + unit(depth) * wave * .45 + sense * follow / 70., 0., 1.);
    double q = 1.1 + unit(peak) * 8.;
    return filter[0].Run(x, 220 * std::exp2(4.1 * pos), q, mode != 0) * (mode ? 2.4 : .75);
}
void GsInsert::Memory::Push(double x) {
    samples[head] = float(std::clamp(x, -5., 5.));
    head = (head + 1) & 65535;
    if (valid < 65536)
        ++valid;
}
double GsInsert::Memory::Read(double ms) const {
    double d = std::clamp(ms * SAMPLE_RATE * .001, 1., 65534.);
    unsigned n = unsigned(d);
    if (n > valid)
        return 0;
    double a = samples[(head - n) & 65535], b = n == valid ? 0. : samples[(head - n - 1) & 65535];
    return a + (d - n) * (b - a);
}
double GsInsert::Osc(int id, double hz, double offset) {
    double y = phase[id];
    phase[id] += hz / SAMPLE_RATE;
    phase[id] -= std::floor(phase[id]);
    return std::sin(Tau * (y + offset));
}
double GsInsert::Noise() {
    seed = 1664525u * seed + 1013904223u;
    return (seed >> 8) / 8388608. - 1.;
}
void GsInsert::Step(int &left, int &right) {
    if (!type)
        return;
    if (left || right)
        tail = SAMPLE_RATE * 5;
    else if (!tail)
        return;
    else if (!--tail) {
        Clear();
        return;
    }
    auto &p = value;
    double input[] = {left / 32768., right / 32768.}, out[2]{};
    double nextFeed[2]{};
    bool parallel = type >= 0x1100;
    double mono = (input[0] + input[1]) * .5;
    for (int side = 0; side < 2; side++) {
        auto &s = lane[side];
        auto &shortLine = history[side][0], &longLine = history[side][1];
        double x = input[side], y = x;
        auto enhance = [&](double z, int sens, int mix) {
            double highs = z - s.Low(z, 3, 2000);
            return z + std::tanh(highs * (1 + sens * .16)) * .32 * unit(mix);
        };
        auto mod = [&](double z, bool fl, int r, int depth, int feedback, int mix, double delay = 1.5,
                       double offset = .25) {
            double wave = Osc(side, rate(r), offset * side);
            double d = delay + (fl ? .15 : 6.) + (1. + wave) * unit(depth) * (fl ? 3. : 5.);
            double wet = shortLine.Read(d);
            shortLine.Push(z + fb(feedback) * wet);
            return fl ? z + wet * unit(mix) * .65 : blend(z, wet, mix);
        };
        auto echo = [&](double z, double ms, int feedback, int mix, int damp = 127) {
            double wet = longLine.Read(ms);
            if (damp < 120)
                wet = s.Low(wet, 7, freq(damp, 315));
            longLine.Push(z + fb(feedback) * wet);
            return z + wet * unit(mix);
        };
        auto rotary = [&](double z, int k, int speed) {
            double low = s.Low(z, 2, 810.), sum = 0;
            for (int j = 0; j < 2; j++) {
                int base = k + 4 * j;
                if (!side || parallel) {
                    double goal = rate(p[base + (speed >= 64)]);
                    rotor[j] += (goal - rotor[j]) * (.00002 + .00003 * std::min(p[base + 2], 15));
                }
                double wave = Osc(side + 2 * j, rotor[j], side * .5);
                sum += (j ? z - low : low) * unit(p[base + 3]) * (1. + wave * unit(p[k + 8]) * .82);
            }
            shortLine.Push(sum);
            return .45 * sum +
                   .55 * shortLine.Read(2. + 1.3 * std::cos(phase[side + 2] * Tau + side * 3.14159));
        };
        auto wah = [&](double z, int k) {
            return s.Wah(z, p[k], p[k + 2], p[k + 3], p[k + 5], Osc(side + 4, rate(p[k + 4])),
                         p[k + 1] * (p[k + 6] ? 1 : -1));
        };
        auto phaser = [&](double z, int k) {
            return s.Phaser(z, p[k], p[k + 2], p[k + 3], p[k + 4], Osc(side + 4, rate(p[k + 1])));
        };
        auto cf = [&](double z, int k) { return mod(z, p[k] != 0, p[k + 1], p[k + 2], p[k + 3], p[k + 4]); };
        auto eq = [&](double z, int k) {
            return s.Peak(s.Color(z, p[k], p[k + 4]), 1, p[k + 1], p[k + 2], p[k + 3]);
        };
        bool color = type < 0x300 && type != 0x100 && type != 0x101 && type != 0x170 && type != 0x171;
        bool panned = false;
        switch (type) {
        case 0x101: {
            constexpr double bands[] = {250, 500, 1000, 1250, 2000, 3150, 4000, 8000};
            for (int j = 0; j < 8; ++j)
                y += s.filter[j].Run(x, bands[j], std::min(9., std::exp2(std::min(4, p[11]) - 1.)), true) *
                     (gain(p[j + 3]) - 1.);
            y *= pan(p[21], side);
            break;
        }
        case 0x123:
        case 0x124: {
            bool step = type == 0x124;
            int k = step ? 3 : 5;
            if (!step && p[3]) {
                double low = s.Low(x, 3, freq(p[4]));
                y = p[3] == 1 ? low : x - low;
            }
            double wave = Osc(side, rate(p[k + 1]), unit(p[k + 4]) * side * .5);
            if (step) {
                double old = phase[side + 2];
                Osc(side + 2, rate(p[8]));
                if (!frame || phase[side + 2] < old)
                    s.held = wave;
                wave = s.held;
            }
            double wet = shortLine.Read(.1 + pre(p[k]) + (1 + wave) * unit(p[k + 2]) * 4);
            shortLine.Push(y + wet * fb(p[k + 3]));
            y = blend(x, y + wet * .8, p[18]);
            break;
        }
        case 0x125:
        case 0x126: {
            double t = phase[side];
            double wave = Osc(side, rate(p[4]));
            if (!p[3])
                wave = 1 - 4 * std::abs(t - .5);
            if (p[3] == 1)
                wave = t < .5 ? 1 : -1;
            if (p[3] >= 3)
                wave = (2 * t - 1) * (p[3] == 3 ? 1 : -1);
            if (type == 0x126 && side)
                wave = -wave;
            y = x * (1. - unit(p[5]) * (1. + wave) * .5);
            break;
        }
        case 0x131: {
            constexpr double ratios[] = {1.5, 2., 4., 100.};
            double threshold = std::exp2((p[3] - 127) / 16.);
            s.envelope = std::max(std::abs(mono), s.envelope * (1. - 1. / (45. + p[5] * 140)));
            double reduction = threshold / std::max(s.envelope, threshold);
            y = mono * std::pow(reduction, 1. - 1. / ratios[std::min(p[4], 3)]) *
                std::exp2(std::min(p[6], 3));
            panned = true;
            break;
        }
        case 0x140: {
            double wet = 0;
            Osc(side, rate(p[4]));
            for (int j = 0; j < 6; ++j) {
                double offset = (j - 2.5) / 2.5;
                double depth = std::clamp((p[5] + offset * (p[7] - 64)) / 127., 0., 1.);
                double d = pre(p[3]) + 4 + offset * p[6] * .08 +
                           depth * (4 + 4 * std::sin(Tau * (phase[side] + j / 6.)));
                wet += shortLine.Read(d) * std::clamp(1. + (side ? 1 : -1) * offset * p[8] / 24., 0., 2.);
            }
            shortLine.Push(mono);
            y = blend(x, wet / 5., p[18]);
            break;
        }
        case 0x144: {
            double a = Osc(side, rate(p[4]), side * .5);
            double d = pre(p[3]) + 8 + unit(p[5]) * a * 7;
            double wet = shortLine.Read(d) - (p[17] ? .2 : .55) * shortLine.Read(d + 1.2);
            shortLine.Push(mono);
            y = blend(x, wet, p[18]);
            break;
        }
        case 0x150:
        case 0x151: {
            double d = delay3(p[3 + side]);
            if (type == 0x151)
                d += unit(p[8]) * 10 * Osc(side, rate(p[7]), unit(p[9]) * side * .5);
            double wet = longLine.Read(d);
            double from = feed[p[6] ? 1 - side : side];
            longLine.Push(x + fb(p[5]) * (p[10] >= 120 ? from : s.Low(from, 3, freq(p[10], 315))));
            nextFeed[side] = wet;
            if (type == 0x150 && p[7 + side])
                wet = -wet;
            y = blend(x, wet, p[18]);
            break;
        }
        case 0x153: {
            double wet = 0;
            for (int i = 0; i < 4; i++)
                wet += longLine.Read(time1(p[3 + i])) * unit(p[7 + i]) * (.15 + ((i & 1) == side ? .55 : 0.));
            double f = longLine.Read(time1(p[3]));
            longLine.Push(mono + fb(p[11]) * (p[12] >= 120 ? f : s.Low(f, 3, freq(p[12], 315))));
            y = blend(x, wet, p[18]);
            break;
        }
        case 0x154: {
            double goal = p[3] <= 80 ? 200. + p[3] * 5 : std::min(1000., 600. + (p[3] - 80) * 10.);
            auto &d = tapTime[side];
            if (!frame)
                d = goal;
            d += (goal - d) * (.00003 + .003 * unit(p[4]) * unit(p[4]));
            double wet = longLine.Read(d);
            longLine.Push(mono + fb(p[5]) * (p[6] >= 120 ? wet : s.Low(wet, 3, freq(p[6], 315))));
            y = blend(x, wet * pan(p[7], side), p[18]);
            break;
        }
        case 0x155: {
            // Four damped combs with a shared pre-delay and decorrelated read points.
            shortLine.Push(mono);
            double z = shortLine.Read(pre(p[4]));
            double sum = 0;
            constexpr double times[] = {19.7, 23.3, 29.7, 34.1};
            for (int j = 0; j < 4; j++) {
                double t = times[j] * (.6 + .16 * std::min(p[3], 5)) + side * (j + 1) * .51;
                auto &v = room[side][j];
                double sample = longLine.Read(t);
                v += (sample - v) * (p[6] >= 120 ? 1. : .1 + .85 * unit(p[6]));
                sum += v;
            }
            longLine.Push(z + sum * (.09 + .15 * unit(p[5])));
            y = blend(x, (sum - 1.5 * room[side][1]) * .57, p[18]);
            break;
        }
        case 0x156: {
            double gate = std::min(500., 5. + 5 * p[5]), wet = 0;
            for (int j = 0; j < 16; j++) {
                double t = (j + .5) / 16.;
                double weight = p[3] == 0   ? 1. - t * .6
                                : p[3] == 1 ? t
                                            : ((p[3] == 2) == bool(side) ? t : 1. - t);
                wet += longLine.Read(pre(p[4]) + gate * (t + side * .012)) * (j % 3 ? 1 : -1) * weight;
            }
            longLine.Push(mono);
            y = blend(x, wet * .29, p[18]);
            break;
        }
        case 0x160:
        case 0x161: {
            bool pair = type == 0x160;
            double span = 18. + std::min(4, p[pair ? 11 : 7]) * 7;
            double wet = 0;
            for (int i = 0; i < (pair ? 2 : 1); i++) {
                int a = 3 + i * 4;
                double ratio = std::exp2(std::clamp((p[a] - 64 + (p[a + 1] - 64) * .02) / 12., -2., 2.));
                auto &t = phase[side * 2 + i];
                t += (1. - ratio) * 1000 / (SAMPLE_RATE * span);
                t -= std::floor(t);
                double w = .5 - .5 * std::cos(Tau * t), d = 1 + pre(p[pair ? a + 2 : 6]);
                double pitch = w * shortLine.Read(d + span * t) +
                               (1 - w) * shortLine.Read(d + span * std::fmod(t + .5, 1.));
                if (pair)
                    wet += pitch * pan(p[a + 3], side) * (i ? unit(p[12]) : 1. - unit(p[12])) * 1.4;
                else
                    wet = pitch;
            }
            shortLine.Push(mono + (pair ? 0 : wet * fb(p[5])));
            y = blend(x, wet * (pair ? 1 : pan(p[8], side)), p[18]);
            break;
        }
        case 0x170:
        case 0x171: {
            if (type == 0x170 && p[6])
                Osc(side, rate(p[4]) * (p[5] ? 1 : -1));
            double az = Tau * (phase[side] + (p[3] - 64) / 128.);
            double lateral = (side ? 1 : -1) * std::sin(az);
            double w = shortLine.Read(.36 - .31 * lateral);
            shortLine.Push(mono);
            w = s.Low(w, 3, 8700 + 6900 * std::cos(az));
            y = w * (.83 + lateral * (p[17] ? .32 : .54));
            break;
        }
        case 0x200:
        case 0x201:
        case 0x202:
        case 0x203:
        case 0x204:
        case 0x205:
        case 0x206:
        case 0x207:
        case 0x209:
        case 0x20b: {
            if (type >= 0x209)
                y = mod(x, false, p[4], p[5], 64, p[7], pre(p[3]));
            else if (type >= 0x206)
                y = enhance(x, p[3], p[4]);
            else
                y = s.Drive(mono, p[3], type >= 0x203, p[5], p[6] != 0) * pan(p[4], side);
            if (type == 0x202 || type == 0x205 || type == 0x209) {
                double wet = longLine.Read(delay3(p[8]));
                longLine.Push(y + fb(p[9]) * (p[10] >= 120 ? wet : s.Low(wet, 3, freq(p[10], 315))));
                y = blend(y, wet, p[12]);
            } else {
                bool fl = type == 0x201 || type == 0x204 || type == 0x207 || type == 0x20b;
                double osc = Osc(side + 2, rate(p[9]), side * .25);
                double wet =
                    longLine.Read(pre(p[8]) + (fl ? .4 : 5.) + unit(p[10]) * (1 + osc) * (fl ? 3 : 6));
                longLine.Push(y + (fl ? wet * fb(p[11]) : 0.));
                y = blend(y, fl ? y + wet * .8 : wet, p[12]);
            }
            break;
        }
        case 0x405: {
            if (p[6])
                y = s.Compress(x, p[3], p[4]) * unit(p[5]);
            if (p[11]) {
                double bass = s.Low(y, 8, 180);
                y = .65 * bass + s.Drive(y, p[8], p[7] != 0, p[9], p[10] != 0);
            }
            y = cf(eq(y, 12), 17);
            break;
        }
        case 0x1100:
        case 0x1101:
            if (!side)
                y = mod(x, type == 0x1101, p[4], p[5], p[6], p[7], pre(p[3]));
            else {
                double wet = longLine.Read(delay3(p[8]));
                longLine.Push(x + fb(p[9]) * (p[10] >= 120 ? wet : s.Low(wet, 3, freq(p[10], 315))));
                y = blend(x, wet, p[12]);
            }
            break;
        case 0x1105:
            y = side ? phaser(x, 8) : s.Drive(x, p[4], p[3] != 0, p[5], p[6] != 0);
            break;
        case 0x1107:
            y = side ? rotary(x, 8, p[17]) : phaser(x, 3);
            break;
        case 0x100:
            y = s.Color(x, p[4], p[6], p[3] ? 400 : 200, p[5] ? 8000 : 4000);
            y = s.Peak(y, 0, p[7], p[8], p[9]);
            y = s.Peak(y, 1, p[10], p[11], p[12]);
            break;
        case 0x102:
            y = enhance(x, p[3], p[4]);
            break;
        case 0x103: {
            constexpr int vowels[5][2] = {{800, 1200}, {280, 2400}, {340, 850}, {480, 1950}, {500, 920}};
            int vowel = std::min(4, p[5]);
            double z = p[4] ? s.Drive(mono, p[3], false, 1, false) : mono;
            double a = 1. / (1. + std::min(15, p[6]) * 65);
            for (int i = 0; i < 2; i++)
                s.low[7 + i] += (vowels[vowel][i] - s.low[7 + i]) * a;
            y = 1.8 * s.filter[0].Run(z, s.low[7], 5, true) + 1.25 * s.filter[1].Run(z, s.low[8], 7, true);
            panned = true;
            break;
        }
        case 0x110:
        case 0x111:
            y = s.Drive(mono, p[3], type == 0x111, p[4], p[5] != 0);
            panned = true;
            break;
        case 0x120:
            y = phaser(x, 3);
            break;
        case 0x121:
            y = wah(mono, 3);
            panned = true;
            break;
        case 0x122:
            y = rotary(mono, 3, p[13]);
            break;
        case 0x130:
            y = s.Compress(mono, p[3], p[4]) * std::exp2(std::min(3, p[5]));
            panned = true;
            break;
        case 0x141:
            y = mod(x, false, p[4], p[5], 64, p[18], pre(p[3]), unit(p[6]) * .5);
            y *= .72 + .28 * Osc(side + 2, rate(p[7]), unit(p[8]) * side * .5);
            break;
        case 0x142: {
            double z = x;
            if (p[3]) {
                double low = s.Low(x, 3, freq(p[4]));
                z = p[3] == 1 ? low : x - low;
            }
            y = mod(z, false, p[6], p[7], 64, p[18], pre(p[5]), unit(p[9]) * .5);
            break;
        }
        case 0x143:
            y = mod(x, false, p[4], p[5], 64, p[18], pre(p[3]), unit(p[6]) * .5);
            break;
        case 0x152:
        case 0x157: {
            auto convert = type == 0x157 ? delay3 : time1;
            double center = longLine.Read(convert(p[3])), tap = longLine.Read(convert(p[4 + side]));
            double feedbackSample = p[10] >= 120 ? center : s.Low(center, 3, freq(p[10], 315));
            longLine.Push(mono + feedbackSample * fb(p[6]));
            double wet = center * unit(p[7]) + tap * unit(p[8 + side]);
            if (type == 0x157)
                wet -= (p[17] ? .25 : .55) * longLine.Read(delay3(p[5 - side]) + .4);
            y = blend(x, wet, p[18]);
            break;
        }
        case 0x172:
        case 0x173: {
            bool lo2 = type == 0x173;
            int quality = std::min(9, p[lo2 ? 3 : 4]);
            double z = lo2 && !p[17] ? mono : x;
            double noise = Noise();
            if (lo2) {
                double pink = s.Low(noise, 3, 700);
                double hiss = (p[8] ? pink : noise) * unit(p[10]) * .05;
                double pops =
                    std::abs(noise) > .9995 - .00015 * std::min(p[11], 3) ? noise * unit(p[13]) * .25 : 0;
                double hum = Osc(side + 4, p[14] ? 60. : 50.) * unit(p[16]) * .025;
                z += s.Low(hiss, 4, freq(p[9])) + s.Low(pops, 5, freq(p[12])) + s.Low(hum, 6, freq(p[15]));
                z += unit(p[6]) * (noise * unit(p[7]) * .09 + z * Osc(side, 18 + unit(p[6]) * 53));
            } else if (p[3])
                z = s.Low(z, 4, 16000. / (1 + p[3]));
            if (!(frame % (1 + quality * 2))) {
                double levels = std::exp2(12 - quality * .75);
                s.held = std::round(z * levels) / levels;
            }
            z = s.held;
            if (lo2 && p[4]) {
                double low = s.Low(z, 7, freq(p[5]));
                z = p[4] == 1 ? low : z - low;
            }
            if (!lo2 && p[5])
                z = s.Low(z, 5, 16000. / (1 + p[5]));
            y = blend(x, z, p[18]);
            panned = !lo2 || !p[17];
            break;
        }
        case 0x208:
        case 0x20a:
            y = type == 0x208 ? enhance(x, p[3], p[4]) : mod(x, true, p[4], p[5], p[6], p[7], pre(p[3]));
            y = echo(y, delay3(p[8]), p[9], p[12], p[10]);
            break;
        case 0x300:
            y = rotary(eq(p[4] ? s.Drive(mono, p[3], false, 1, false) : mono, 5), 10, p[19]);
            break;
        case 0x400:
        case 0x401:
        case 0x402: {
            bool wahMode = type == 0x402;
            if (p[6])
                y = wahMode ? s.Wah(x, p[3], p[4], p[5], 0, 0) : s.Compress(x, p[3], p[4]) * unit(p[5]);
            if (p[type == 0x401 ? 11 : 13])
                y = s.Drive(y, p[8], p[7] != 0, p[9], p[10] != 0);
            if (type == 0x401)
                y = cf(eq(y, 12), 17);
            else
                y = echo(cf(s.Color(y, p[11], p[12]), 14), 5. * p[19], p[20], p[21]);
            break;
        }
        case 0x403:
            if (p[6])
                y = s.Compress(x, p[3], p[4]) * unit(p[5]);
            y = echo(cf(eq(y, 7), 12), 5. * p[17], p[18], p[20], p[19]);
            break;
        case 0x404:
            if (p[8])
                y = s.Wah(x, p[3], p[4], p[5], p[7], Osc(side + 2, rate(p[6])));
            y = echo(cf(eq(y, 9), 14), 5. * p[19], p[20], p[21]);
            break;
        case 0x406: {
            y = phaser(enhance(x, p[3], p[4]), 5);
            if (p[11] < 120)
                y = s.Low(y, 4, freq(p[11]));
            y = mod(y, p[10] != 0, p[13], p[14], p[15], p[16], pre(p[12]));
            if (p[21]) {
                double wave = Osc(side + 2, rate(p[19]), side && p[17] ? .5 : 0.);
                double t = phase[2 + side] + (side && p[17] ? .5 : 0.);
                t -= std::floor(t);
                if (p[18] == 0)
                    wave = 1 - 4 * std::abs(t - .5);
                if (p[18] == 1)
                    wave = t < .5 ? -1 : 1;
                if (p[18] >= 3)
                    wave = (2 * t - 1) * (p[18] == 3 ? 1 : -1);
                y *= 1. - unit(p[20]) * (1. - wave) * .5;
            }
            break;
        }
        case 0x500: {
            y = eq(blend(x, x * Osc(side, 20. * std::exp2(p[3] / 15.)), p[4]), 5);
            shortLine.Push(y);
            double ratio = std::exp2(std::clamp((p[10] - 64 + (p[11] - 64) * .02) / 12., -2., 2.));
            double period = 24. + 4 * std::min(p[12], 4);
            double &t = phase[2 + side];
            t += (1. - ratio) * 1000 / (SAMPLE_RATE * period);
            t -= std::floor(t);
            double w = .5 - .5 * std::cos(Tau * t);
            double shifted = w * shortLine.Read(1 + t * period) +
                             (1 - w) * shortLine.Read(1 + std::fmod(t + .5, 1.) * period);
            y = echo(phaser(blend(y, shifted, p[13]), 14), 5. * p[19], p[20], p[21]);
            break;
        }
        case 0x1102:
            y = side ? mod(x, true, p[9], p[10], p[11], p[12], pre(p[8]))
                     : mod(x, false, p[4], p[5], 64, p[7], pre(p[3]));
            break;
        case 0x1103:
        case 0x1104:
        case 0x1106:
        case 0x1108:
            if (!side)
                y = type == 0x1108 ? phaser(x, 3) : s.Drive(x, p[4], p[3] != 0, p[5], p[6] != 0);
            else if (type == 0x1103)
                y = s.Drive(x, p[9], p[8] != 0, p[10], p[11] != 0);
            else if (type == 0x1104)
                y = rotary(x, 8, p[17]);
            else
                y = wah(x, 8);
            break;
        }
        if (color)
            y = s.Color(y, p[19], p[20]);
        if (panned)
            y *= pan(p[21], side);
        if (parallel)
            for (int i = 0; i < 2; i++)
                out[i] += y * unit(p[19 + 2 * side]) * pan(p[18 + 2 * side], i);
        else
            out[side] = y;
    }
    if (type == 0x150 || type == 0x151)
        std::copy_n(nextFeed, 2, feed);
    ++frame;
    auto pcm = [&](double z) { return int(std::clamp(z * unit(p[22]), -8., 8.) * 32768); };
    left = pcm(out[0]);
    right = pcm(out[1]);
}
} // namespace Aica
