#include "midi_engine.h"
#include <numeric>
namespace Aica {
namespace {
using Byte = uint8_t;
void setup(std::array<DrumKey, 128> &keys) {
    for (auto &d : keys) {
        d = {};
        d.delay = 127;
    }
}
// MU50 sound list pp.27,31. Translate the SFX program families to GS
// variations already present in the selected SoundFont.
std::pair<int, int> soundEffect(int pc) {
    if (pc < 16)
        return {pc == 0 ? 1 : pc == 1 ? 6 : 2, 120};
    if (pc < 32)
        return {1, 121};
    if (pc < 48)
        return {std::min(5, pc - 31), 122};
    if (pc < 64)
        return {std::min(4, pc - 47), 123};
    if (pc < 80) {
        constexpr int map[] = {0, 2, 3, 4, 4, 5, 1, 11};
        return {map[std::min(pc - 64, 7)], 124};
    }
    if (pc < 96)
        return {std::min(8, pc - 79), 125};
    if (pc < 112)
        return {std::min(6, pc - 95), 126};
    return {std::min(5, pc - 111), 127};
}
} // namespace
void MidiEngine::SetXg(XgMode mode) {
    std::lock_guard lock(mutex);
    xmode = mode;
    ResetLocked();
}
void MidiEngine::StartXg() {
    xg = true;
    gs.gs = gs.gm = gs.dual = false;
    yam.Reset();
    for (auto &map : gs.drums)
        setup(map);
    for (int i = 0; i < Parts; i++) {
        auto &c = channels[i];
        c.port = i >> 4;
        c.rx = i & 15;
        c.assign = 2;
        c.eq = 0;
        c.map = 0;
        c.xp = {};
        c.kitSelected = false;
        c.msb = c.selectedBank = c.drum ? 127 : 0;
        if (c.drum) {
            c.drum = i == 9 ? 1 : i == 25 ? 3 : 5;
            c.xp.kitMode = c.drum == 5 ? 1 : c.drum + 1;
        }
        XgTone(i);
    }
}
int MidiEngine::XgSample(int pc, int key) {
    if (key < 36 || key >= 100 || pc > 1)
        return -1;
    int family = (key - 36) / 16, slot = (key - 36) % 16;
    auto [b, p] = soundEffect(pc * 64 + family * 16 + slot);
    int preset = font->Find(b, p);
    return preset < 0 ? font->Find(0, p) : preset;
}
void MidiEngine::XgTone(int ch) {
    auto &c = channels[ch];
    int pc = c.program, msb = c.selectedBank, l = c.xp.bankL;
    c.legato = false;
    c.shape = 0;
    c.preset = -1;
    std::fill_n(c.userTone, 8, 0);
    if (!font->Count())
        return;
    auto pick = [&](int bank, int program) {
        if (c.preset < 0)
            c.preset = font->Find(bank, program);
    };
    bool substituted = false;
    if (c.drum) {
        if (msb == 126) {
            pick(126, pc);
            if (c.preset < 0) {
                substituted = true;
                pick(128, pc < 2 ? 56 : pc >= 32 ? 24 : 48);
            }
        } else {
            pick(127, pc);
            if (c.preset < 0)
                pick(128, pc);
            if (c.preset < 0) {
                substituted = true;
                pick(128, pc < 56 ? pc & ~7 : pc == 56 ? 56 : pc >= 64 ? 24 : 0);
            }
        }
        pick(128, 0);
    } else if (msb == 64) {
        pick(64, pc);
        if (c.preset < 0) {
            auto [b, p] = soundEffect(pc);
            pick(b, p);
            pick(0, p);
            substituted = true;
        }
    } else {
        // CC32 denotes an XG variation, never a GS instrument-map switch.
        if (msb == 0) {
            int bank = l;
            if (l == 126 || l == 127)
                bank = 0;
            if (l >= 64 && l < 126) {
                // Common XG variations. Prefer the corresponding GS instrument over
                // a bank-number coincidence (especially GS user banks 64/65).
                bank = 8 * (l - 63);
                if (pc == 0)
                    bank = l == 64 ? 8 : 16;
                if (pc == 4 || pc == 5)
                    bank = l == 64 ? 8 : 16;
                if (pc == 24)
                    bank = l == 64 ? 8 : 16;
                if (pc == 48 || pc == 49)
                    bank = 8;
                if (pc == 80 || pc == 81)
                    bank = l - 63;
                if (bank > 63)
                    bank = 8;
            }
            pick(bank, pc);
            substituted = bank != l;
            if (c.preset < 0 && l >= 16 && l < 64) {
                pick(l & ~7, pc);
                substituted = true;
            }
        } else
            substituted = true;
        if (c.preset < 0) {
            substituted = true;
            pick(0, pc);
        }
    }
    // Sparse banks with few instruments still have a useful family voice.
    if (c.preset < 0 && !c.drum) {
        substituted = true;
        pick(0, pc >= 32 && pc < 40 ? 33 : pc >= 40 && pc < 104 ? 48 : pc >= 8 && pc < 16 ? 11 : 0);
        pick(0, 0);
    }
    if (substituted)
        ++yam.stats.fallback;
    if (c.preset >= font->PrimaryCount())
        ++stats.supplement;
    if (c.preset < 0)
        ++stats.misses;
}
uint64_t MidiEngine::XgReceive(const uint8_t *p, size_t n) {
    auto &s = yam.stats;
    if (n < 3 || (p[1] >> 4 != 1 && p[1] >> 4 != 0))
        return 0;
    if (p[2] != 76) {
        ++s.native;
        return 0;
    }
    bool bulk = (p[1] >> 4) == 0;
    if (n < (bulk ? 10u : 7u) || std::any_of(p, p + n, [](int x) { return x > 127; })) {
        ++s.invalid;
        return 0;
    }
    if (bulk && (size_t(p[3] * 128 + p[4]) != n - 9 || (std::accumulate(p + 3, p + n, 0) & 127))) {
        ++s.invalid;
        return 0;
    }
    auto a = p + (bulk ? 5 : 3);
    int h = a[0], m = a[1], lo = a[2], len = int(n) - (bulk ? 9 : 6);
    auto d = a + 3;
    if (h == 6 || h == 7) {
        ++s.ignored;
        return 0;
    }
    if (!h && !m && (lo == 126 || lo == 127)) {
        if (len != 1 || d[0] || bulk) {
            ++s.invalid;
            return 0;
        }
        ResetLocked(false);
        StartXg();
        ++s.reset;
        ++s.accepted;
        return UINT64_MAX;
    }
    if (!xg || lo + len > 128) {
        ++s.other;
        s.last = h * 65536 + m * 256 + lo;
        return 0;
    }
    uint64_t clear = 0;
    if (!XgWrite(h, m, lo, d, len, false, clear)) {
        ++s.other;
        s.last = h * 65536 + m * 256 + lo;
        return 0;
    }
    XgWrite(h, m, lo, d, len, true, clear);
    ++s.accepted;
    if (bulk)
        ++s.bulk;
    if (h == 2 || h == 3)
        ++s.fx;
    else if (h == 8 || h == 10)
        ++s.part;
    else if (h >= 48 && h <= 51)
        ++s.drums;
    return clear;
}
bool MidiEngine::XgWrite(int h, int m, int start, const Byte *d, int len, bool put, uint64_t &clear) {
    for (int i = 0; i < len;) {
        int a = start + i, v = d[i], width = 1;
        if (!h && !m) {
            if (!a) {
                if (len - i < 4)
                    return false;
                int tune = 0;
                for (int j = 0; j < 4; j++) {
                    if (d[i + j] > 15)
                        return false;
                    tune = tune * 16 + d[i + j];
                }
                if (tune > 2047)
                    return false;
                width = 4;
                if (put)
                    gs.tune = tune - 1024;
            } else if (a == 4) {
                if (put)
                    gs.volume = v;
            } else if (a == 5) {
                if (put)
                    yam.atten = v;
            } else if (a == 6 && v >= 40 && v <= 88) {
                if (put)
                    gs.shift = v - 64;
            } else if (a == 125 && v < 4) {
                if (put)
                    setup(gs.drums[v]);
            } else
                return false;
        } else if (h == 8 && m < 64) {
            if (a == 9) {
                if (len - i < 2 || v > 15 || d[i + 1] > 15)
                    return false;
                width = 2;
                if (put)
                    channels[m].pitchHz10 = v * 16 + d[i + 1] - 128;
            } else if (!XgPartWrite(m, a, v, put, clear))
                return false;
        } else if (h == 10 && m < 64 && a == 32) {
            if (put)
                channels[m].xp.hpf = v - 64;
        } else if (h >= 48 && h <= 51 &&
                   (a <= 15 || a == 32 || a == 33 || a == 36 || a == 37 || a == 80 || a == 96 || a == 97)) {
            if ((a == 8 || a == 9 || a == 10) && v > 1)
                return false;
            if (put)
                XgDrum(h - 48, m, a, v);
        } else if (h == 2 && m == 64 && a <= 20) {
            if ((!a && v > 4) || a == 8 || a == 12 || a == 16)
                return false;
            if (put)
                yam.EQ(a, v);
        } else if ((h == 2 && m == 1) || (h == 3 && m < 4)) {
            bool ins = h == 3, variation = !ins && a >= 64;
            auto &fx = ins ? yam.insert[m] : variation ? yam.variation : a < 32 ? yam.reverb : yam.chorus;
            int k = ins ? a : variation ? a - 64 : a & 31;
            if (!k) {
                if (len - i < 2)
                    return false;
                if (put)
                    fx.Select(v, d[i + 1]);
                width = 2;
            } else {
                int param = -1;
                if (variation && k >= 2 && k <= 20 && !(k & 1)) {
                    width = 2;
                    param = (k - 2) / 2;
                } else if (variation && k >= 48 && k <= 53)
                    param = k - 38;
                else if (ins && k >= 48 && k <= 66 && !(k & 1)) {
                    width = 2;
                    param = (k - 48) / 2;
                } else if (!variation && k >= 2 && k <= 11)
                    param = k - 2;
                else if (!ins && !variation && k >= 16 && k <= 21)
                    param = k - 6;
                else if (ins && k >= 32 && k <= 37)
                    param = k - 22;
                if (param >= 0) {
                    if (len - i < width)
                        return false;
                    if (put) {
                        fx.param[param] = width == 2 ? v * 128 + d[i + 1] : v;
                        fx.Tune();
                    }
                } else if ((ins && k == 12) || (variation && k == 27)) {
                    if (put) {
                        fx.part = v;
                        fx.Clear();
                    }
                } else if ((ins && k >= 13 && k <= 17) || (variation && k >= 28 && k <= 32)) {
                    if (put)
                        fx.depth[k - (ins ? 13 : 28)] = v - 64;
                } else if (!ins && k == (variation ? 22 : 12)) {
                    if (put)
                        fx.level = v;
                } else if (!ins && k == (variation ? 23 : 13)) {
                    if (put)
                        fx.pan = std::max(1, v);
                } else if (variation && k == 26 && v <= 1) {
                    if (put) {
                        yam.system = v != 0;
                        fx.Clear();
                    }
                } else if (variation && k == 25) {
                    if (put)
                        fx.sendC = v;
                } else if ((variation && k == 24) || (!ins && a == 46)) {
                    if (put)
                        fx.sendR = v;
                } else
                    return false;
            }
        } else
            return false;
        i += width;
    }
    if (put && (h == 8 || h == 10)) {
        Refresh(m);
        XgMod(m);
    }
    if (put && (h == 2 || h == 3))
        for (int c = 0; c < Parts; c++)
            XgMod(c);
    if (put && !h)
        for (int c = 0; c < Parts; c++)
            Refresh(c);
    return true;
}
bool MidiEngine::XgPartWrite(int ch, int a, int v, bool put, uint64_t &clear) {
    auto &c = channels[ch];
    auto &z = c.xp;
    if (a < 1 || a == 10 || a > 119 || (a > 40 && a < 48) || a == 111 || a == 112 || a == 113 || a == 116 ||
        a == 117)
        return false;
    if ((a == 4 && v > 63 && v != 127) || (a == 5 && v > 1) || (a == 6 && v > 2) || (a == 7 && v > 5) ||
        (a == 8 && (v < 40 || v > 88)) || (a >= 48 && a <= 64 && v > 1))
        return false;
    if (!put)
        return true;
    if (a <= 3) {
        if (a == 1) {
            c.msb = c.selectedBank = v;
            if (v >= 126 && !c.drum) {
                c.drum = 5;
                z.kitMode = 1;
            } else if (v < 126) {
                c.drum = z.kitMode = 0;
            }
        }
        if (a == 2)
            c.lsb = z.bankL = v;
        if (a == 3)
            c.program = v;
        XgTone(ch);
    } else if (a == 4 || a == 7) {
        Control(ch, 120, 0);
        clear |= 1ull << ch;
        if (a == 4) {
            c.rx = v == 127 ? 16 : v & 15;
            if (v < 64)
                c.port = v >> 4;
        } else {
            z.kitMode = v;
            c.drum = !v ? 0 : v == 1 ? 5 : v - 1;
            c.msb = c.selectedBank = v ? 127 : 0;
            c.assign = v ? 0 : 2;
            XgTone(ch);
        }
    } else if (a == 5)
        c.mono = !v;
    else if (a == 6)
        c.assign = v == 2 ? (c.drum ? 0 : 2) : v ? 2 : 0;
    else if (a == 8)
        c.shift = v - 64;
    else if (a == 11)
        c.volume = v;
    else if (a == 12)
        c.depth = v;
    else if (a == 13)
        c.offset = v;
    else if (a == 14) {
        c.pan = v ? v : 64;
        c.randomPan = !v;
    } else if (a == 15)
        c.low = v;
    else if (a == 16)
        c.high = v;
    else if (a == 17)
        z.dry = v;
    else if (a == 18)
        c.chorus = v;
    else if (a == 19)
        c.reverb = v;
    else if (a == 20)
        c.delay = v;
    else if (a <= 28) {
        constexpr int idx[] = {0, 1, 7, 2, 3, 4, 5, 6};
        c.tone[idx[a - 21]] = v - 64;
    } else if (a >= 48 && a <= 64) {
        int bit = a == 64 ? 23 : a - 45;
        if (v)
            c.rxFlags |= 1u << bit;
        else
            c.rxFlags &= ~(1u << bit);
        if (!v && a == 53) {
            Control(ch, 120, 0);
            clear |= 1ull << ch;
        }
        if (!v && a >= 60 && a <= 63)
            Control(ch, 64 + a - 60, 0);
    } else if (a >= 65 && a <= 76)
        c.scale[a - 65] = v - 64;
    else if (a == 89 || a == 96)
        c.assignCC[a == 96] = v;
    else if (a == 103)
        Control(ch, 65, v ? 127 : 0);
    else if (a == 104)
        c.portTime = v;
    else if (a >= 105 && a <= 108)
        z.peg[a - 105] = v - 64;
    else if (a == 109)
        z.lo = v;
    else if (a == 110)
        z.hi = v;
    else if (a >= 114) {
        z.eq[a < 116 ? a - 114 : a - 116] = v;
        z.Equalize();
    } else {
        int r = a < 35 ? 0 : a < 41 ? 1 : a < 83 ? 2 : a < 89 ? 3 : a < 96 ? 4 : 5;
        constexpr int base[] = {29, 35, 77, 83, 90, 97};
        auto &route = c.routes[r];
        switch (a - base[r]) {
        case 0:
            if (r == 1)
                c.range = std::clamp(v - 64, 0, 24);
            else
                route.pitch = std::clamp(v - 64, -24, 24);
            break;
        case 1:
            route.cutoff = v - 64;
            break;
        case 2:
            route.level = v - 64;
            break;
        case 3:
            route.lfo[0].pitch = v * 600 / 127;
            break;
        case 4:
            route.lfo[0].filter = v * 2400 / 127;
            break;
        case 5:
            route.lfo[0].amp = v;
            break;
        }
    }
    return true;
}
void MidiEngine::XgDrum(int map, int key, int a, int v) {
    auto &d = gs.drums[map][key];
    switch (a) {
    case 0:
        d.pitch = v - 64;
        break;
    case 1:
        d.fine = v - 64;
        break;
    case 2:
        d.level = v;
        break;
    case 3:
        d.group = v;
        break;
    case 4:
        d.pan = v;
        break;
    case 5:
        d.rev = v;
        break;
    case 6:
        d.chorus = v;
        break;
    case 7:
        d.delay = v;
        break;
    case 8:
        d.assign = v;
        break;
    case 9:
        d.off = v;
        break;
    case 10:
        d.on = v != 0;
        break;
    case 11:
        d.cutoff = v - 64;
        break;
    case 12:
        d.resonance = v - 64;
        break;
    case 13:
        d.attack = v - 64;
        break;
    case 14:
        d.decay = v - 64;
        break;
    case 15:
        d.release = v - 64;
        break;
    case 32:
    case 33:
    case 36:
    case 37:
        d.eq[a < 34 ? a - 32 : a - 34] = v;
        break;
    case 80:
        d.highpass = v - 64;
        break;
    case 96:
        d.velPitch = v - 64;
        break;
    case 97:
        d.velCut = v - 64;
        break;
    }
    for (int ch = 0; ch < Parts; ch++)
        if (channels[ch].drum == map + 1)
            Refresh(ch);
}
bool MidiEngine::XgNrpn(int ch, int hi, int lo, int value) {
    auto &c = channels[ch];
    if (hi == 1) {
        if (lo == 36)
            c.xp.hpf = value - 64;
        else if (lo == 48 || lo == 49 || lo == 52 || lo == 53) {
            c.xp.eq[lo < 50 ? lo - 48 : lo - 50] = value;
            c.xp.Equalize();
        } else
            return false;
    } else if (c.drum) {
        int a = -1;
        if (hi >= 20 && hi <= 23)
            a = hi - 9;
        if (hi >= 24 && hi <= 26)
            a = hi - 24;
        if (hi >= 28 && hi <= 31)
            a = hi - 24;
        if (hi == 48 || hi == 49 || hi == 52 || hi == 53)
            a = hi - 16;
        if (a < 0)
            return false;
        XgDrum(DrumMap(ch), lo, a, value);
    } else
        return false;
    return true;
}
} // namespace Aica
