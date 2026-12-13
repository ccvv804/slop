#include "midi_engine.h"
#include "gs_maps.h"
#include "pro_catalog.h"

namespace Aica {
namespace {
// Block 0 is part 10. Blocks 1..9 are parts 1..9; A..F are parts 11..16.
int part(int x) {
    return x == 0 ? 9 : x <= 9 ? x - 1 : x;
}

} // namespace
void MidiEngine::GsOptions(bool enabled, bool loose) {
    std::lock_guard lock(mutex);
    gsEnabled = enabled;
    lenientFile = loose;
    ResetLocked();
}
uint64_t MidiEngine::FileExclusive(const std::vector<uint8_t> &data, int port) {
    std::lock_guard lock(mutex);
    return Exclusive(data.data(), data.size(), true, options.Route(port));
}
uint64_t MidiEngine::Exclusive(const uint8_t *p, size_t n, bool file, int port) {
    if (unsigned(port) > 3 || n < 3)
        return 0;
    if (p[0] == 0x43)
        return xmode == XgMode::Off || !options.sysex ? 0 : XgReceive(p, n);
    if (xg && p[0] == 0x41) {
        if (xmode == XgMode::Force || !gsEnabled || !options.sysex || n != 9 ||
            (p[1] != options.device && p[1] != 127) || p[2] != 66 || p[3] != 18 ||
            (p[4] != 64 && p[4] != 0) || p[5] || p[6] != 127 || p[7] > 1 ||
            ((p[4] + p[5] + p[6] + p[7] + p[8]) & 127))
            return 0;
    }
    if (xg && p[0] == 0x7e && xmode == XgMode::Force && n == 4 && p[2] == 9 && p[3] == 1) {
        ResetLocked(false);
        StartXg();
        return UINT64_MAX;
    }
    if ((!gsEnabled && !xg) || unsigned(port) > 1 || n < 4)
        return 0;
    if (!options.sysex || (p[1] != options.device && p[1] != 127) ||
        std::any_of(p, p + n, [](uint8_t b) { return b >= 128; }))
        return 0;
    if (!file && outputEnabled && Request(p, n, port))
        return 0;
    if (p[0] == 0x7e && n == 4 && p[2] == 9 && p[3] == 1) {
        if (!options.gm)
            return 0;
        ProtocolReset(gs.dual ? port : -1);
        gs.gm = true;
        for (int i = 0; i < Parts; i++)
            if (!gs.dual || i / 16 == port)
                channels[i].rxFlags &= ~((1u << 10) | (1u << 23));
        return gs.dual ? 0xffffull << (port * 16) : UINT64_MAX;
    }
    if (p[0] == 0x7f && n == 6 && p[2] == 4) {
        if (p[3] == 1)
            gs.Common(port).volume = p[5];
        if (p[3] == 2)
            gs.Common(port).pan = std::max(1, int(p[5]));
        return 0;
    }
    if (p[0] != 0x41 || p[2] != 0x42 || p[3] != 0x12)
        return 0;
    if (n < 9) {
        ++stats.skipped;
        return 0;
    }
    unsigned sum = 0;
    for (size_t i = 4; i < n; i++)
        sum += p[i];
    bool bad = (sum & 127) != 0;
    if (bad) {
        ++stats.bad;
        if (!file || !lenientFile)
            return 0;
    }
    if (p[5] == 0 && p[6] == 127 && ((p[4] == 0 && !options.system) || (p[4] == 64 && !options.gs)))
        return 0;
    uint64_t changed = 0;
    int count = int(n) - 8;
    // Validate the entire write, including all composite parameters, before changing state.
    if (!WriteGs(p[4], p[5], p[6], p + 7, count, false, changed, port)) {
        stats.lastSkipped = (p[4] << 16) | (p[5] << 8) | p[6];
        ++stats.skipped;
        return 0;
    }
    gs.gs = true;
    gs.gm = false;
    WriteGs(p[4], p[5], p[6], p + 7, count, true, changed, port);
    ++stats.accepted;
    if (bad)
        ++stats.recovered;
    return changed;
}

bool MidiEngine::WriteGs(int hi, int mid, int lo, const uint8_t *data, int len, bool apply, uint64_t &changed,
                         int port) {
    if ((hi == 64 || hi == 80) && (mid >> 4) == 1 && lo > 64 && lo <= 75)
        return false;
    if (len < 1 || lo + len > 128)
        return false;
    if ((hi == 0x40 || hi == 0) && mid == 0 && lo == 0x7f && len == 1) {
        if (hi == 0 ? data[0] > 1 : (data[0] != 0 && data[0] != 127))
            return false;
        if (apply) {
            int group = hi == 0 || !gs.dual ? -1 : port;
            ProtocolReset(group);
            if (hi == 0)
                gs.dual = data[0] == 1;
            gs.gs = data[0] != 127;
            changed = group < 0 ? UINT64_MAX : 0xffffull << (port * 16);
        }
        return true;
    }
    if (hi == 40 && lo == 0 && len == 128) {
        if (!UserWrite(32, mid, lo, data, len, apply))
            return false;
        if (apply)
            ++stats.bulk;
        return true;
    }
    if (hi >= 32 && hi <= 39)
        return UserWrite(hi, mid, lo, data, len, apply);
    if (hi == 0 && mid == 1) {
        if (lo + len > 32)
            return false;
        for (int i = 0; i < len; ++i) {
            if (data[i] > 1)
                return false;
            int block = lo + i, ch = (block & 16) + part(block & 15);
            if (apply && channels[ch].port != data[i]) {
                Control(ch, 120, 0);
                channels[ch].port = data[i];
                changed |= 1ull << ch;
            }
        }
        return true;
    }
    // 40/41 select the local group and 50/51 the opposite group.
    if (hi == 0x50 || hi == 0x51) {
        port ^= 1;
        hi -= 16;
    }
    // SC-55 drum dump. Two 4-bit digits per value, 64 keys per packet.
    if (hi == 0x59) {
        hi = 0x49;
        port ^= 1;
    }
    if (hi == 0x49) {
        int map = mid >> 4, block = mid & 15;
        if (map > 1 || block > 14 || (lo & 1) || (len & 1) || (block == 14 && lo + len > 24))
            return false;
        map += 2 * port;
        for (int i = 0; i < len; i += 2) {
            if (data[i] > 7 || data[i + 1] > 15)
                return false;
            int value = 16 * data[i] + data[i + 1], key = (block & 1) * 64 + (lo + i) / 2;
            if (block == 14) {
                if (value < 32)
                    return false;
                if (apply)
                    gs.names[map][key] = char(value);
            } else if (block >= 12) {
                if (value & ~0x11)
                    return false;
                if (apply) {
                    DrumEdit(map, 7, key, value & 1);
                    DrumEdit(map, 8, key, value >> 4);
                }
            } else if (apply)
                DrumEdit(map, 1 + block / 2, key, value);
        }
        if (apply)
            ++stats.bulk;
        return true;
    }
    if (hi == 0x41) {
        int map = mid >> 4, field = mid & 15;
        if (map > 1)
            return false;
        map += port * 2;
        if (!field && lo + len <= 12) {
            for (int i = 0; i < len; ++i) {
                if (data[i] < 32)
                    return false;
                if (apply)
                    gs.names[map][lo + i] = char(data[i]);
            }
            return true;
        }
        if (field < 1 || field > 9)
            return false;
        for (int i = 0; i < len; ++i) {
            if ((field == 7 || field == 8) && data[i] > 1)
                return false;
            if (apply)
                DrumEdit(map, field, lo + i, data[i]);
        }
        return true;
    }
    if (hi != 0x40)
        return false;
    if (mid == 3) {
        if (gs.dual && port)
            return false;
        if (lo == 0 && len == 2 && data[0] == 64 && data[1] < 64) {
            if (!Effect(data[1], apply))
                return false;
            if (apply) {
                ++stats.effectWrites;
                ++stats.changes;
            }
            return true;
        }
        if (!insert.Write(lo, data, len, apply))
            return false;
        if (apply) {
            ++stats.effectWrites;
            if (lo == 0)
                ++stats.changes;
        }
        return true;
    }
    auto &fx = gs.dual && port ? fxB : effects;
    auto &room = gs.dual && port ? dspB : dsp;
    if (mid == 1 && lo == 0 && len == 16) {
        for (int j = 0; j < 16; j++)
            if (data[j] < 32)
                return false;
        if (apply)
            std::copy_n(data, 16, patchName[gs.dual ? port : 0].begin());
        return true;
    }
    int ch = port * 16 + part(mid & 15);
    auto &c = channels[ch];
    for (int i = 0; i < len;) {
        int a = lo + i, n = data[i], size = 1;
        auto val = [&](int &field, int low = 0, int high = 127, int zero = 0) {
            if (n < low || n > high)
                return false;
            if (apply)
                field = n - zero;
            return true;
        };
        if (mid == 0) {
            if (a == 0) {
                size = 4;
                if (len - i < 4)
                    return false;
                int raw = 0;
                for (int k = 0; k < 4; k++) {
                    if (data[i + k] > 15)
                        return false;
                    raw = 16 * raw + data[i + k];
                }
                if (raw < 24 || raw > 2024)
                    return false;
                if (apply)
                    gs.Common(port).tune = raw - 1024;
            } else if (a == 4) {
                if (!val(gs.Common(port).volume))
                    return false;
            } else if (a == 5) {
                if (!val(gs.Common(port).shift, 40, 88, 64))
                    return false;
            } else if (a == 6) {
                if (!val(gs.Common(port).pan, 1))
                    return false;
            } else
                return false;
        } else if (mid == 1) {
            if (a >= 0x10 && a <= 0x1f) {
                if (!val(channels[port * 16 + part(a - 16)].reserve, 0, 64))
                    return false;
            } else if (a >= 0x30 && a <= 0x3f) {
                if (gs.dual && a == 0x37)
                    return false;
                if ((a == 0x30 || a == 0x31 || a == 0x32 || a == 0x38 || a == 0x39) && n > 7)
                    return false;
                if (apply)
                    fx.Set(room, a, n);
            } else if (a == 0x40 || (a >= 0x50 && a <= 0x5a)) {
                if (gs.dual)
                    return false;
                if ((a == 0x50 && n > 9) || (a == 0x51 && n > 7) || (a == 0x52 && (n < 1 || n > 115)) ||
                    ((a == 0x53 || a == 0x54) && (n < 1 || n > 120)))
                    return false;
                if (apply)
                    fx.Set(room, a, n);
            } else
                return false;
        } else if (mid == 2 && a < 4) {
            if ((a & 1) ? (n < 52 || n > 76) : (n > 1))
                return false;
            if (apply && !gs.dual)
                fx.Eq(a, n);
        } else if ((mid >> 4) == 1) {
            if (a == 0) {
                if (i + 1 >= len)
                    return false;
                size = 2;
                if (apply) {
                    c.msb = n;
                    c.lsb = c.map;
                    Program(ch, data[i + 1]);
                }
            } else if (a == 2 || a == 0x15) {
                if (n > (a == 2 ? 16 : 2))
                    return false;
                if (apply) {
                    for (auto &v : voices)
                        if (v.channel == ch)
                            v.ForceStop();
                    changed |= 1ull << ch;
                    if (a == 2)
                        c.rx = n;
                    else {
                        c.drum = n;
                        c.kitSelected = false;
                        SelectTone(ch);
                    }
                }
            } else if ((a >= 3 && a <= 15) || (a >= 0x10 && a <= 0x12) || a == 0x23 || a == 0x24) {
                if (n > 1)
                    return false;
                if (apply) {
                    int id = a >= 0x23 ? a - 12 : a;
                    if (n)
                        c.rxFlags |= 1ull << id;
                    else
                        c.rxFlags &= ~(1ull << id);
                    if (!n && a == 0x24)
                        c.lsb = 0;
                    if (!n && a == 8) {
                        Control(ch, 120, 0);
                        changed |= 1ull << ch;
                    }
                    if (!n && a >= 15 && a <= 18)
                        Control(ch, 64 + a - 15, 0);
                }
            } else if (a == 0x13) {
                if (n > 1)
                    return false;
                if (apply)
                    c.mono = !n;
            } else if (a == 0x14) {
                if (!val(c.assign, 0, 2))
                    return false;
            } else if (a == 0x17) {
                if (len - i < 2 || n > 15 || data[i + 1] > 15)
                    return false;
                size = 2;
                int raw = 16 * n + data[i + 1];
                if (raw < 8 || raw > 248)
                    return false;
                if (apply)
                    c.pitchHz10 = raw - 128;
            } else if (a == 0x16) {
                if (!val(c.shift, 40, 88, 64))
                    return false;
            } else if (a == 0x19)
                val(c.volume);
            else if (a == 0x1a)
                val(c.depth);
            else if (a == 0x1b)
                val(c.offset);
            else if (a == 0x1c) {
                if (apply) {
                    c.randomPan = n == 0;
                    c.pan = n ? n : 64;
                }
            } else if (a == 0x1d)
                val(c.low);
            else if (a == 0x1e)
                val(c.high);
            else if (a == 0x1f || a == 0x20) {
                if (!val(c.assignCC[a - 0x1f], 0, 95))
                    return false;
                if (apply)
                    c.ccValue[a - 0x1f] = 0;
            } else if (a == 0x21)
                val(c.chorus);
            else if (a == 0x22)
                val(c.reverb);
            else if (a == 0x2c)
                val(c.delay);
            else if (a == 0x2a) {
                if (len - i < 2)
                    return false;
                size = 2;
                if (apply)
                    c.fine = n * 128 + data[i + 1];
            } else if (a >= 0x30 && a <= 0x37)
                val(c.tone[a - 0x30], 0, 127, 64);
            else if (a >= 0x40 && a <= 0x4b)
                val(c.scale[a - 0x40], 0, 127, 64);
            else
                return false;
        } else if ((mid >> 4) == 2) {
            if (a == 0x10) {
                if (!val(c.range, 64, 88, 64))
                    return false;
                if (apply)
                    c.cents = 0;
            } else if (a < 0x60 && (a & 15) <= 10) {
                int field = a & 15;
                auto &route = c.routes[a >> 4];
                if (!field) {
                    if (!val(route.pitch, 40, 88, 64))
                        return false;
                } else if (field == 1)
                    val(route.cutoff, 0, 127, 64);
                else if (field == 2)
                    val(route.level, 0, 127, 64);
                else {
                    auto &w = route.lfo[(field - 3) / 4];
                    switch ((field - 3) % 4) {
                    case 0:
                        val(w.rate, 0, 127, 64);
                        break;
                    case 1:
                        if (apply)
                            w.pitch = n * 600 / 127;
                        break;
                    case 2:
                        if (apply)
                            w.filter = n * 2400 / 127;
                        break;
                    case 3:
                        val(w.amp);
                        break;
                    }
                }
            } else
                return false;
        } else if ((mid >> 4) == 4 && a == 0x22) {
            if (!val(c.efx, 0, 1))
                return false;
            if (apply)
                ++stats.effectWrites;
        } else if ((mid >> 4) == 4 && a == 0x23) {
            // Part EFX Type appears in the Y4002 successor's demo set.
            // Keep it independent of shared 40 03 00 and its automated parameters.
            if (len - i < 2)
                return false;
            size = 2;
            int type = n * 256 + data[i + 1];
            if (!GsInsert::Name(type))
                return false;
            if (apply) {
                c.partType = type;
                ++stats.effectWrites;
            }
        } else if ((mid >> 4) == 4 && a == 0x20) {
            if (!val(c.eq, 0, 1))
                return false;
        } else if ((mid >> 4) == 4 && a == 0) {
            if (!val(c.map, 0, 3))
                return false;
            if (apply) {
                c.lsb = n;
                SelectTone(ch);
            }
        } else if ((mid >> 4) == 4 && a == 1) {
            if (!val(c.defaultMap, 1, 3))
                return false;
            if (apply && !c.map)
                SelectTone(ch);
        } else
            return false;
        i += size;
    }
    if (apply && mid == 0)
        for (int j = 0; j < Parts; ++j)
            Refresh(j);
    if (apply && mid >= 0x10)
        Refresh(ch);
    return true;
}

void MidiEngine::DrumEdit(int map, int field, int note, int value) {
    auto &k = gs.drums[map][note];
    switch (field) {
    case 1:
        k.playKey = value;
        break;
    case 2:
        k.level = value;
        break;
    case 3:
        k.group = value;
        break;
    case 4:
        k.pan = value;
        break;
    case 5:
        k.rev = value;
        break;
    case 6:
        k.chorus = value;
        k.delay = 0;
        k.delaySelected = false;
        break;
    case 7:
        k.off = value;
        break;
    case 9:
        k.delay = value;
        k.chorus = 0;
        k.delaySelected = true;
        break;
    case 8:
        k.on = value != 0;
        break;
    }
    for (int ch = 0; ch < Parts; ch++)
        if (ch / 16 == map / 2 && channels[ch].drum == map % 2 + 1)
            Refresh(ch);
}

void MidiEngine::Program(int ch, int pc) {
    if (xg) {
        auto &c = channels[ch];
        c.selectedBank = c.msb;
        c.xp.bankL = c.lsb;
        c.program = pc;
        if (c.msb >= 126) {
            if (!c.drum) {
                c.drum = 5;
                c.xp.kitMode = 1;
            }
        } else {
            c.drum = 0;
            c.xp.kitMode = 0;
        }
        XgTone(ch);
        return;
    }
    auto &c = channels[ch];
    // Some SC-55mkII songs send a complete map before selecting its initial kit.
    if (c.drum) {
        if (c.kitSelected && pc != c.program) {
            gs.drums[DrumMap(ch)] = {};
            if (ch < 32)
                gs.names[DrumMap(ch)] = {};
        }
        c.kitSelected = true;
    }
    c.selectedBank = c.msb;
    if (gs.gs && c.lsb <= 3)
        c.map = c.lsb;
    if (ch < 32 && c.drum && (pc == 64 || pc == 65) && c.ToneMap() != 1)
        LoadKit(ch, pc - 64);
    c.program = pc;
    SelectTone(ch);
}
void MidiEngine::SelectTone(int ch) {
    if (xg) {
        XgTone(ch);
        return;
    }
    auto &c = channels[ch];
    if (!font->Count())
        return;
    c.shape = 0;
    c.legato = false;
    std::fill_n(c.userTone, 8, 0);
    if (!gs.gs) {
        c.preset = font->Resolve(c.msb, c.lsb, c.program, c.drum != 0);
        return;
    }
    int b = c.selectedBank, p = c.program, map = c.ToneMap();
    std::fill_n(c.userTone, 8, 0);
    if (!c.drum && (b == 64 || b == 65) && map != 1) {
        auto &rows = memory->cells[0];
        int start = (b - 64) * 16;
        auto read = [&](int row, int def) {
            int x = rows[start + row][p];
            return x == 255 ? def : x;
        };
        map = read(0, 3);
        b = read(1, 0);
        for (int i = 0; i < 8; i++)
            c.userTone[i] = read(i + 3, 64) - 64;
        p = read(2, p);
    }
    c.legato = map == 3 && !c.drum && legatoTone(p, b);
    // The GS LSB selects a model, not a SoundFont bank.
    bool supported = c.drum || !ListedTone(p, b, 3) || ListedTone(p, b, map);
    c.preset = supported ? font->Find(c.drum ? 128 : b, p) : -1;
    if (c.preset < 0) {
        ++stats.fallback;
        auto tryTone = [&](int bank, int pc) {
            if (c.preset < 0)
                c.preset = font->Find(bank, pc);
        };
        if (c.drum) {
            if (p >= 56 && p <= 59)
                tryTone(128, 56);
            if (p == 52 || p == 53)
                tryTone(128, 49);
            if (p >= 24 && p <= 31)
                tryTone(128, 24);
            if (p < 56)
                tryTone(128, p & ~7);
            tryTone(128, 0);
        } else {
            if (supported) {
                // Specific orchestration and timbre substitutions, before family fallback.
                if (p == 52 && b == 16) {
                    tryTone(8, 52);
                    c.shape = 1;
                }
                if (p == 91 && b == 2) {
                    tryTone(0, 89);
                    c.shape = 2;
                }
                if (p == 32 && b == 8)
                    c.shape = 3;
                if ((p == 49 && b == 10) || (p == 44 && b == 8))
                    c.shape = 4;
                if (p == 98 && b == 16) {
                    tryTone(10, 98);
                    c.shape = 5;
                }
                if (p == 53 && b == 8)
                    c.shape = 1;
                if (p == 104 && b == 16) {
                    tryTone(0, 104);
                    c.shape = 6;
                }
                if (p == 25 && b == 16) {
                    tryTone(0, 105);
                    c.shape = 7;
                }
                if (p == 28 && b == 2)
                    tryTone(1, 28);
                if (p == 29 && b >= 1 && b <= 3)
                    c.shape = 3;
                if (p == 27 && b == 16) {
                    tryTone(4, 27);
                    c.shape = 3;
                }
                if (p == 56 && b == 24)
                    c.shape = 3;
                if (p == 81 && b >= 32)
                    tryTone(1, 81);
            }
            if (b >= 8 && b < 64 && p < 120 && ListedTone(p, b & ~7, map))
                tryTone(b & ~7, p);
            tryTone(0, p);
        }
        if (c.preset < 0) {
            ++stats.misses;
            c.shape = 0;
            c.legato = false;
            std::fill_n(c.userTone, 8, 0);
        }
        if (c.shape)
            ++stats.shaped;
    }
    if (c.preset >= font->PrimaryCount())
        ++stats.supplement;
}
void MidiEngine::Refresh(int ch) {
    for (auto &v : voices)
        if (v.IsActive() && v.channel == ch)
            Update(ch, v);
}
double MidiEngine::Pitch(int ch, int note) const {
    const auto &c = channels[ch];
    int port = ch / 16;
    double base = c.Pitch() + gs.Common(port).tune / 1000. + (c.fine - 8192) / 8192.;
    if (c.pitchHz10) {
        double hz = 440. * std::exp2((note - 69) / 12.);
        base += 12. * std::log2(std::max(.01, 1. + c.pitchHz10 / (10. * hz)));
    }
    if (c.drum) {
        const auto &d = gs.drums[DrumMap(ch)][note];
        // Most SC percussion is centered at 60. Orchestra timpani are chromatic.
        int center = (c.program == 48 && note >= 41 && note <= 53) ? note : 60;
        return base + d.pitch + d.fine / 100. + (d.playKey < 0 ? 0 : d.playKey - center);
    }
    return base + gs.Common(port).shift + c.shift + c.scale[note % 12] / 100.;
}
int MidiEngine::RandomPan() {
    rng = 1664525u * rng + 1013904223u;
    return 1 + int((rng >> 16) % 127);
}
void MidiEngine::Modify(int ch, int key, VoiceParams &v, int pan) {
    auto &c = channels[ch];
    if (v.sf2 && pins[ch] < 0 && c.shape) {
        // Shape only new SF2 voices. Keep system controls and manual pins independent.
        auto soften = [&](int hz, int ms) {
            v.cutoff = std::min(v.cutoff, int(6900 + 1200 * std::log2(hz / 440.)));
            v.filter = true;
            v.attack = std::max(v.attack, ms * SAMPLE_RATE / 1000);
        };
        switch (c.shape) {
        case 1:
            soften(4400, 38);
            v.release = std::max(v.release, SAMPLE_RATE / 4);
            break;
        case 2:
            soften(5100, 100);
            v.release = std::max(v.release, SAMPLE_RATE);
            break;
        case 3:
            v.attack = std::min(v.attack, SAMPLE_RATE / 250);
            v.cutoff = std::min(13500, v.cutoff + 700);
            v.sfGain *= 1.08f;
            break;
        case 4:
            soften(6200, 135);
            break;
        case 5:
            soften(6250, 8);
            v.release = std::max(v.release, SAMPLE_RATE / 2);
            break;
        case 6:
            soften(3500, 9);
            v.release = std::max(v.release, SAMPLE_RATE);
            break;
        case 7:
            soften(7000, 2);
            v.release = std::min(v.release, SAMPLE_RATE / 5);
            break;
        }
    }
    if (c.drum) {
        auto &d = gs.drums[DrumMap(ch)][key];
        if (d.group >= 0)
            v.group = d.group;
        if (d.pan >= 0)
            v.pan = (d.pan ? d.pan : pan) - 64;
    }
}
void MidiEngine::ApplyData(int ch, int cc, int value) {
    auto &c = channels[ch];
    if (c.nrpn) {
        if ((!gsEnabled && !xg) || !c.Receive(10) || cc != 6)
            return;
        int hi = c.nrpnHi, lo = c.nrpnLo;
        if (xg && XgNrpn(ch, hi, lo, value)) {
            ++yam.stats.nrpn;
            return;
        }
        if (hi == 1) {
            constexpr int codes[] = {8, 9, 32, 33, 99, 100, 102, 10};
            for (int i = 0; i < 8; i++)
                if (codes[i] == lo) {
                    c.tone[i] = value - 64;
                    if (xg)
                        ++yam.stats.nrpn;
                    else
                        ++stats.nrpn;
                }
        } else if (c.drum) {
            if (hi == 24) {
                gs.drums[DrumMap(ch)][lo].pitch = value - 64;
                ++stats.nrpn;
            } else if (hi == 26 || hi == 28 || hi == 29 || hi == 30 || hi == 31) {
                DrumEdit(DrumMap(ch), hi == 31 ? 9 : hi - 24, lo, value);
                ++stats.nrpn;
            }
        }
    } else if (c.Receive(9) && c.rpnHi == 0) {
        if (c.rpnLo == 0) {
            if (cc == 6) {
                c.range = std::min(value, 24);
                if (gs.gs)
                    c.cents = 0;
            } else if (!gs.gs)
                c.cents = std::min(value, 99);
        } else if (c.rpnLo == 1)
            c.fine = cc == 6 ? (value << 7) | (c.fine & 127) : (c.fine & 16256) | value;
        else if (c.rpnLo == 2 && cc == 6)
            c.shift = std::clamp(value - 64, -24, 24);
    }
}
uint64_t MidiEngine::Targets(int status, int a, int port) const {
    uint64_t mask = 0;
    for (int i = 0; i < Parts; ++i) {
        auto &c = channels[i];
        if (c.port != port || c.rx != (status & 15))
            continue;
        int id = 0;
        switch (status & 240) {
        case 0x80:
        case 0x90:
            id = 8;
            break;
        case 0xa0:
            id = 7;
            break;
        case 0xc0:
            id = 5;
            break;
        case 0xd0:
            id = 4;
            break;
        case 0xe0:
            id = 3;
            break;
        case 0xb0:
            if (a >= 120)
                break;
            if (!c.Receive(6))
                continue;
            switch (a) {
            case 0:
                id = 23;
                break;
            case 32:
                if (!c.Receive(23))
                    continue;
                id = 24;
                break;
            case 1:
                id = 11;
                break;
            case 7:
                id = 12;
                break;
            case 10:
                id = 13;
                break;
            case 11:
                id = 14;
                break;
            case 64:
                id = 15;
                break;
            case 5:
            case 65:
            case 84:
                id = 16;
                break;
            case 66:
                id = 17;
                break;
            case 67:
                id = 18;
                break;
            case 98:
            case 99:
                id = 10;
                break;
            case 100:
            case 101:
                id = 9;
                break;
            }
            break;
        }
        if (!id || c.Receive(id))
            mask |= 1ull << i;
    }
    return mask;
}
uint64_t MidiEngine::FileTargets(int status, int a, int port) {
    std::lock_guard lock(mutex);
    port = options.Route(port);
    if (port < 0)
        return 0;
    if (!xg && gsEnabled && (status & 240) == 0xc0 && options.patchChannel == port * 16 + (status & 15)) {
        Use(Store::Factory, a, 0, false);
        return 0;
    }
    return Targets(status, a, port);
}
void MidiEngine::FilePartEvent(int ch, int status, int a, int b) {
    std::lock_guard lock(mutex);
    PartMessage(ch, status, a, b, File);
}
} // namespace Aica
