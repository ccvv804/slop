#include "midi_engine.h"
#include <intrin.h>
namespace Aica {
namespace {
constexpr double tau = 6.283185307179586;
float pct(int v) {
    return std::clamp(v, 0, 127) / 127.f;
}
float safe(float x) {
    return std::clamp(x, -4000000.f, 4000000.f);
}
} // namespace
void XgEq::Set(int g, int freq, int q, int shelf) {
    *this = {};
    if (g == 64)
        return;
    active = true;
    double f = std::min(18000., 20. * std::exp2(freq / 6.)), w = tau * f / SAMPLE_RATE;
    double a = std::pow(10., std::clamp(g - 64, -12, 12) / 40.), c = cos(w), s = sin(w), d;
    if (shelf) {
        double t = s * sqrt(2 * a), p = a + 1, n = a - 1, b = shelf < 0 ? -c : c;
        b0 = a * (p + n * b + t);
        b1 = -2 * a * shelf * (n + p * b);
        b2 = a * (p + n * b - t);
        d = p - n * b + t;
        a1 = 2 * shelf * (n - p * b);
        a2 = p - n * b - t;
    } else {
        double k = s / (2 * std::clamp(q * .1, .1, 12.));
        b0 = 1 + k * a;
        b1 = a1 = -2 * c;
        b2 = 1 - k * a;
        d = 1 + k / a;
        a2 = 1 - k / a;
    }
    b0 /= d;
    b1 /= d;
    b2 /= d;
    a1 /= d;
    a2 /= d;
}
void XgPart::Equalize() {
    tone[0].Set(eq[0], eq[2], 7, -1);
    tone[1].Set(eq[1], eq[3], 7, 1);
}
void XgState::EQ(int a, int n) {
    if (!a) {
        constexpr int curves[5][5] = {
            {0, 0, 0, 0, 0}, {3, 1, -2, 2, 3}, {-1, 2, 3, 1, 2}, {5, 2, -3, 2, 5}, {2, 0, 0, 2, 1}};
        constexpr int hz[] = {12, 22, 34, 46, 54};
        for (int i = 0; i < 5; i++) {
            auto p = eqData + 1 + i * 4;
            p[0] = 64 + curves[n][i];
            p[1] = hz[i];
            p[2] = 7;
            p[3] = 0;
        }
    }
    eqData[a] = n;
    for (int i = 0; i < 5; i++) {
        auto p = eqData + 1 + i * 4;
        eq[i].Set(p[0], p[1], p[2], p[3] ? 0 : i == 0 ? -1 : i == 4 ? 1 : 0);
    }
}
void XgState::Reset() {
    system = false;
    atten = 0;
    EQ(0, 0);
    auto init = [](XgUnit &fx, int type) {
        fx.part = 127;
        fx.level = fx.pan = 64;
        fx.sendR = fx.sendC = 0;
        fx.mod = 0;
        std::fill_n(fx.depth, 5, 0);
        fx.Select(type, 0);
    };
    init(reverb, 1);
    init(chorus, 65);
    init(variation, 5);
    for (auto &fx : insert)
        init(fx, 73);
}
// Each unit owns a preallocated stereo delay. filled invalidates history on
// program change without clearing megabytes on the render thread.
void XgUnit::Clear() {
    phase = 0;
    filled = head = tail = 0;
    for (int i = 0; i < 2; i++)
        lp[i] = ap[i] = hold[i] = env[i] = 0;
}
void XgUnit::Select(int h, int l) {
    type = h;
    sub = l;
    Clear();
    std::fill_n(param, 16, 64);
    param[0] = h < 5 ? 32 : 18;
    param[1] = 36;
    param[2] = 70;
    param[3] = 80;
    if (h >= 5 && h <= 8) {
        param[4] = 91;
        param[0] = 2400;
        param[1] = 3170;
        param[2] = h == 5 ? 1800 : 84;
        param[3] = h == 5 ? 3200 : 95;
    }
    if (h >= 73)
        param[0] = 48;
    if (h == 73 || h == 74 || h == 75 || h == 83)
        param[9] = 127;
    Tune();
}
void XgUnit::Tune() {
    rate = (.09f + 5.f * pct(param[0]) * pct(param[0]) + .06f * sub) / SAMPLE_RATE;
    depthSamples = 2 + 220 * pct(param[1]);
    feedback = std::clamp((param[2] - 64) / 64.f, -.92f, .92f);
    wet = pct(param[9]);
    low = .02f + .8f * pct(param[1]);
    if (type >= 5 && type <= 8)
        feedback = std::clamp((param[type == 5 ? 4 : type == 6 ? 3 : 2] - 64) / 64.f, -.88f, .88f);
}
void XgUnit::Step(float &l, float &r, bool system) {
    if (!type || type == 64) {
        if (system && !type)
            l = r = 0;
        return;
    }
    if (l || r)
        tail = 4 * SAMPLE_RATE;
    else if (!tail) {
        if (filled)
            Clear();
        return;
    } else
        --tail;
    const bool room = type < 65 && (type < 5 || type > 8), echo = type >= 5 && type <= 8;
    const float amt = std::clamp(pct(param[0]) + mod, 0.f, 1.f);
    phase += rate * (1 + .9 * mod);
    if (phase >= 1)
        phase -= 1;
    float wave = float(1. - 4. * fabs(phase - .5)), input[] = {l, r}, out[2]{}, writes[2]{};
    auto read = [&](int side, int delay) {
        return unsigned(delay) > filled ? 0.f : line[2 * ((head - delay) & 131071) + side];
    };
    for (int i = 0; i < 2; i++) {
        float x = input[i], w = i ? -wave : wave, y = x;
        if (room) {
            int t = (type == 2 ? 631 : type == 3 ? 1153 : 1567) + i * 230 + sub * 13;
            float mix = .56f * read(i, t) + .29f * read(1 - i, t + 492) + .15f * read(i, t + 863);
            lp[i] += low * (mix - lp[i]);
            y = lp[i];
            writes[i] = x + (.34f + .62f * amt) * y;
        } else if (echo || (type >= 95 && type <= 98)) {
            int samples = std::clamp(int((echo ? param[i] : 2800) * 4.41f), 2, 131070);
            y = read(type == 8 ? 1 - i : i, samples);
            if (type == 5)
                y = .7f * y + .3f * read(i, std::clamp(int(param[2] * 4.41f), 1, 131070));
            writes[i] = x + feedback * y;
        } else if (type <= 68 || type == 87) {
            float delay =
                (type == 67 ? 24.f : 340.f + sub * 18) + (1 + w) * depthSamples * (type == 67 ? .18f : 1.f);
            int t = int(delay);
            float frac = delay - t;
            y = read(i, t) * (1 - frac) + read(i, t + 1) * frac;
            writes[i] = x + feedback * y;
        } else if (type == 69 || type == 70 || type == 71 || type == 86 || type == 99) {
            y = (type == 71 ? (l + r) * .5f : x) * (1 + (type == 70 ? wave : w) * pct(param[1]));
        } else if (type == 72) {
            float k = .45f + .47f * w;
            y = ap[i] - k * x;
            ap[i] = x + k * y;
        } else if (type == 73 || type == 74 || type == 75) {
            float v = x * (1 + amt * (type == 73 ? 35 : 16)) / 7200.f;
            y = 7200.f * v / (1 + fabs(v));
            lp[i] += low * (y - lp[i]);
            y = lp[i];
        } else if (type == 83 || type == 84) {
            env[i] += (fabs(x) - env[i]) * (fabs(x) > env[i] ? .045f : .0006f);
            float limit = 120 + amt * 5200;
            y = x * (type == 84 ? std::min(1.f, env[i] / limit) : std::min(1.f, limit / (1 + env[i])));
        } else if (type == 85)
            y = x - input[1 - i];
        else if (type == 94) {
            if (!(head % (1 + int(amt * 22))))
                hold[i] = roundf(x / 64) * 64;
            y = hold[i];
        } else {
            float k = type == 78 || type == 82 || type == 93 ? .04f + .36f * (1 + w) : low;
            lp[i] += k * (x - lp[i]);
            y = x + (x - lp[i]) * (2 * amt - .6f);
        }
        out[i] = safe(system ? y : x + (y - x) * wet);
    }
    for (int i = 0; i < 2; i++)
        line[2 * head + i] = safe(writes[i]);
    head = (head + 1) & 131071;
    filled = std::min(131071u, filled + 1);
    l = out[0];
    r = out[1];
}
void MidiEngine::XgMod(int ch) {
    auto &c = channels[ch];
    auto change = [&](XgUnit &u) {
        if (u.part == ch)
            u.mod =
                std::clamp((c.modulation * u.depth[0] + c.bend / 64.f * u.depth[1] + c.pressure * u.depth[2] +
                            c.ccValue[0] * u.depth[3] + c.ccValue[1] * u.depth[4]) /
                               8192.f,
                           -1.f, 1.f);
    };
    change(yam.variation);
    for (auto &u : yam.insert)
        change(u);
}
void MidiEngine::XgMix(XgBus *bus, uint64_t active, float &l, float &r) {
    float rev = 0, cho = 0, var = 0;
    auto apply = [&](XgUnit &u) {
        if (u.part >= Parts || (muted & (1ull << u.part)))
            return;
        auto &b = bus[u.part];
        u.Step(b.l, b.r, false);
        if (b.l || b.r)
            active |= 1ull << u.part;
    };
    if (useInsert) {
        for (auto &u : yam.insert)
            apply(u);
        if (!yam.system)
            apply(yam.variation);
    }
    while (active) {
        unsigned long ch;
        _BitScanForward64(&ch, active);
        active &= active - 1;
        auto &b = bus[ch];
        auto &c = channels[ch];
        for (auto &eq : c.xp.tone) {
            b.l = eq.Step(b.l, 0);
            b.r = eq.Step(b.r, 1);
        }
        l += b.l * pct(c.xp.dry);
        r += b.r * pct(c.xp.dry);
        float mid = .5f * (b.l + b.r);
        rev += (c.drum ? b.rev : mid) * pct(c.reverb);
        cho += (c.drum ? b.cho : mid) * pct(c.chorus);
        var += (c.drum ? b.var : mid) * pct(c.delay);
    }
    auto send = [&](XgUnit &u, float x) {
        float a = x, b = x;
        u.Step(a, b, true);
        a *= u.level / 64.f * std::min(1.f, (127 - u.pan) / 63.f);
        b *= u.level / 64.f * std::min(1.f, (u.pan - 1) / 63.f);
        l += a;
        r += b;
        rev += .5f * (a + b) * pct(u.sendR);
        cho += .5f * (a + b) * pct(u.sendC);
    };
    if (reverb) {
        if (yam.system)
            send(yam.variation, var);
        send(yam.chorus, cho);
        send(yam.reverb, rev);
    }
    for (auto &eq : yam.eq) {
        l = eq.Step(l, 0);
        r = eq.Step(r, 1);
    }
    l = safe(l) * pct(127 - yam.atten);
    r = safe(r) * pct(127 - yam.atten);
}
} // namespace Aica
