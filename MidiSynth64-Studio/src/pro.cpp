#include "studio_version.h"
#include "midi_engine.h"
#include "pro_catalog.h"
#include "gs_maps.h"
#include <numeric>
#include <string>
namespace Aica {
namespace {
using Byte = uint8_t;
using Rows = std::vector<Packet>;
int channel(int x) {
    return x == 0 ? 9 : x < 10 ? x - 1 : x;
}
int val(int x, int def) {
    return x == 255 ? def : x;
}
bool validEffect(int h, int l) {
    return (h == 2 && l == 12) || GsInsert::Name(h * 256 + l) != nullptr;
}
void row(Rows &out, int h, int m, int a, std::initializer_list<int> data) {
    Packet p{Byte(h), Byte(m), Byte(a)};
    for (int x : data)
        p.push_back(Byte(x));
    out.push_back(std::move(p));
}
template <class T> void nameRow(Rows &rows, int h, int m, const T &s) {
    row(rows, h, m, 0, {});
    for (size_t i = 0; i + 1 < s.size(); i++)
        rows.back().push_back(Byte(s[i] >= 32 ? s[i] : ' '));
}
struct Address {
    int m, a, len;
};
// Translate a stored patch parameter into a working-area address.
// Holes and the second bytes of composite parameters cannot start writes.
Address live(int h, int a) {
    if (h == 35) {
        if (a == 0)
            return {0, 0, 4};
        if (a >= 4 && a <= 6)
            return {0, a, 1};
        if (a == 8)
            return {1, 0, 16};
        if (a >= 24 && a <= 40 && a != 30)
            return {1, a + 24, 1};
        if (a >= 41 && a <= 51)
            return {1, a + 39, 1};
        if (a >= 52 && a <= 55)
            return {2, a - 52, 1};
        if (a == 64)
            return {3, 0, 2};
        if (a >= 67 && a <= 95 && a != 90)
            return {3, a - 64, 1};
    } else {
        int x = h >= 38 ? 2 : 1;
        if (!(h & 1)) {
            if (a == 0 || a == 23 || a == 42)
                return {16 + x, a, 2};
            if ((a >= 2 && a <= 22) || (a >= 25 && a <= 36) || a == 44 || (a >= 48 && a <= 55))
                return {16 + x, a, 1};
            if (a == 64)
                return {16 + x, a, 12};
            if (a >= 80 && (a & 15) <= 10)
                return {32 + x, a - 80, 1};
        } else {
            if (a < 48 && (a & 15) <= 10)
                return {32 + x, a + 48, 1};
            if (a == 48 || a == 49)
                return {64 + x, a - 48, 1};
            if (a == 51 || a == 53)
                return {64 + x, a - 19, 1};
        }
    }
    return {-1, 0, 0};
}
int kitValue(const DrumKey &d, int f, int k) {
    switch (f) {
    case 1:
        return d.playKey < 0 ? 60 : d.playKey;
    case 2:
        return d.level;
    case 3:
        return std::max(0, d.group);
    case 4:
        return d.pan < 0 ? 64 : d.pan;
    case 5:
        return d.rev;
    case 6:
        return d.chorus;
    case 7:
        return std::max(0, d.off);
    case 8:
        return d.on;
    case 9:
        return d.delay;
    case 10:
        return d.sampleMap;
    case 11:
        return std::max(0, d.kit);
    default:
        return d.sampleKey < 0 ? k : d.sampleKey;
    }
}
void applyKey(DrumKey &d, int field, int value) {
    switch (field) {
    case 1:
        d.playKey = value;
        break;
    case 2:
        d.level = value;
        break;
    case 3:
        d.group = value;
        break;
    case 4:
        d.pan = value;
        break;
    case 5:
        d.rev = value;
        break;
    case 6:
        d.chorus = value;
        d.delay = 0;
        d.delaySelected = false;
        break;
    case 7:
        d.off = value;
        break;
    case 8:
        d.on = value != 0;
        break;
    case 9:
        d.delay = value;
        d.chorus = 0;
        d.delaySelected = true;
        break;
    case 10:
        d.sampleMap = value;
        break;
    case 11:
        d.kit = value;
        break;
    case 12:
        d.sampleKey = value;
        break;
    }
}
} // namespace
void MidiEngine::ProtocolReset(int group) {
    auto a = effects.eq, b = fxB.eq;
    if (!options.lockMute) {
        uint64_t clear = clearable & (group < 0 ? UINT64_MAX : 0xffffull << (group * 16));
        muted &= ~clear;
        clearable &= ~clear;
    }
    ResetLocked(false, group);
    if (options.lockEq)
        for (int i = 0; i < 4; i++) {
            effects.Eq(i, a[i]);
            fxB.Eq(i, b[i]);
        }
}
bool MidiEngine::Configure(ProOptions next) {
    if (unsigned(next.device) > 31 || unsigned(next.mode) > 4 || next.patchChannel < -1 ||
        next.patchChannel >= 32)
        return false;
    std::lock_guard lock(mutex);
    if (next.mode != options.mode) {
        for (int i = 0; i < SourceCount; i++)
            if (i != Keyboard)
                PanicSource(i);
        for (auto &in : inputs)
            in = {};
    }
    if (next.device != options.device || !next.sysex)
        replies.clear();
    options = next;
    return true;
}
void MidiEngine::PanicSource(int source) {
    bool reset[Parts]{}, shared[Parts]{};
    for (auto &v : voices)
        if (v.IsActive()) {
            if (v.source == source) {
                reset[v.channel] = true;
                v.ForceStop();
            } else
                shared[v.channel] = true;
        }
    for (int i = 0; i < Parts; i++)
        if ((reset[i] || inputs[source].touched & (1ull << i)) && !shared[i])
            Control(i, 121, 0);
    inputs[source] = {};
}
void MidiEngine::Expire() {
    auto now = std::chrono::steady_clock::now();
    for (int i = 0; i < SourceCount; i++)
        if (inputs[i].sensing && now - inputs[i].last > std::chrono::milliseconds(420)) {
            PanicSource(i);
            ++stats.timeouts;
        }
}
bool MidiEngine::UserWrite(int h, int m, int a, const Byte *p, int n, bool apply) {
    auto &r = memory->cells[h - 32];
    if (h == 32) {
        if (m > 26 || (m & 15) > 10)
            return false;
        if (!(m & 15))
            for (int i = 0; i < n; i++)
                if (p[i] < 1 || p[i] > 3)
                    return false;
    } else if (h == 33) {
        int f = m & 15;
        if (m >= 32 || f > 12 || (!f && a + n > 12))
            return false;
        for (int i = 0; i < n; i++)
            if ((!f && p[i] < 32) || ((f == 7 || f == 8) && p[i] > 1) || (f == 10 && (p[i] < 1 || p[i] > 3)))
                return false;
        if (apply && (f == 6 || f == 9))
            std::fill_n(r[(m & 16) + (15 - f)] + a, n, Byte(255));
    } else if (h == 34) {
        if (!m) {
            if (n != 2 || a >= 64 || !validEffect(p[0], p[1]))
                return false;
            if (apply) {
                r[0][a] = p[0];
                r[1][a] = p[1];
            }
            return true;
        }
        if (m < 3 || m > 22 || a + n > 64)
            return false;
    } else {
        if (m >= 16)
            return false;
        for (int i = 0; i < n;) {
            auto q = live(h, a + i);
            if (!q.len || i + q.len > n)
                return false;
            uint64_t mask = 0;
            // Mode-2 may store unused system parameters. Validate them in single mode.
            bool dual = gs.dual;
            gs.dual = false;
            bool ok = WriteGs(64, q.m, q.a, p + i, q.len, false, mask, 0);
            gs.dual = dual;
            if (!ok)
                return false;
            i += q.len;
        }
    }
    if (apply)
        std::copy_n(p, n, r[m] + a);
    return true;
}
bool MidiEngine::Effect(int slot, bool apply) {
    auto &r = memory->cells[2];
    Byte type[] = {r[0][slot], r[1][slot]};
    if (!validEffect(type[0], type[1]) || !insert.Write(0, type, 2, apply))
        return false;
    if (apply)
        for (int i = 3; i <= 22; i++)
            if (r[i][slot] != 255)
                insert.Write(i, &r[i][slot], 1, true);
    return true;
}
void MidiEngine::LoadKit(int ch, int slot) {
    auto &r = memory->cells[1];
    int base = slot * 16, map = (ch / 16) * 2 + channels[ch].drum - 1;
    gs.names[map] = {};
    gs.drums[map] = {};
    for (int k = 0; k < 12; k++)
        gs.names[map][k] = char(val(r[base][k], 32));
    for (int k = 0; k < 128; k++)
        for (int f = 1; f <= 12; f++)
            if (r[base + f][k] != 255)
                applyKey(gs.drums[map][k], f, r[base + f][k]);
}
// Current parameter rows in restore order. Port selection precedes tones,
// and per-key edits follow kit selection so a PC cannot erase the edits.
Rows MidiEngine::Current(int port, bool drums, bool single) const {
    Rows out;
    row(out, 0, 0, 127, {int(gs.dual)});
    row(out, 0, 1, 0, {});
    for (int x = 0; x < (single ? 16 : 32); x++)
        out.back().push_back(Byte(channels[(x / 16) * 16 + channel(x % 16)].port));
    for (int g = 0; g < (single ? 1 : 2); g++) {
        int side = g ^ port, h = 64 + 16 * g;
        if (gs.dual || !g) {
            auto &common = gs.Common(side);
            auto &fx = gs.dual && side ? fxB : effects;
            int n = common.tune + 1024;
            row(out, h, 0, 0,
                {n >> 12, (n >> 8) & 15, (n >> 4) & 15, n & 15, common.volume, common.shift + 64,
                 common.pan});
            nameRow(out, h, 1, patchName[gs.dual ? side : 0]);
            row(out, h, 1, 48, {});
            for (int i = 0; i < 16; i++) {
                if (i == 6) {
                    if (fx.values[6])
                        out.back().push_back(Byte(fx.values[6]));
                    row(out, h, 1, gs.dual ? 56 : 55, {});
                    continue;
                }
                if (gs.dual && i == 7)
                    continue;
                out.back().push_back(Byte(fx.values[i]));
            }
            if (!gs.dual) {
                out.back().push_back(Byte(fx.ChorusDelay()));
                row(out, h, 1, 80, {});
                for (int z : fx.dly)
                    out.back().push_back(Byte(z));
                row(out, h, 2, 0, {});
                for (int z : fx.eq)
                    out.back().push_back(Byte(z));
            }
            if (!gs.dual || side == 0) {
                row(out, h, 3, 0, {insert.type >> 8, insert.type & 127});
                row(out, h, 3, 3, {});
                for (int i = 3; i < 32; i++) {
                    if (i == 26) {
                        row(out, h, 3, 27, {});
                        continue;
                    }
                    out.back().push_back(Byte(insert.reg[i]));
                }
            }
        }
        for (int x = 0; x < 16; x++) {
            auto &c = channels[side * 16 + channel(x)];
            row(out, h, 64 + x, 0, {c.map, c.defaultMap});
            row(out, h, 64 + x, 32, {c.eq});
            row(out, h, 64 + x, 34, {c.efx});
            row(out, h, 16 + x, 21, {c.drum});
            row(out, h, 16 + x, 0, {c.selectedBank, c.program, c.rx});
            for (int j = 3; j <= 18; j++)
                out.back().push_back(Byte(c.Receive(j)));
            int hz = c.pitchHz10 + 128;
            for (int i : {int(!c.mono), c.Assignment(), c.drum, c.shift + 64, hz >> 4, hz & 15, c.volume,
                          c.depth, c.offset, c.randomPan ? 0 : c.pan, c.low, c.high, c.assignCC[0],
                          c.assignCC[1], c.chorus, c.reverb, int(c.Receive(23)), int(c.Receive(24))})
                out.back().push_back(Byte(i));
            row(out, h, 16 + x, 42, {c.fine >> 7, c.fine & 127, c.delay});
            row(out, h, 16 + x, 48, {});
            for (int i : c.tone)
                out.back().push_back(Byte(i + 64));
            row(out, h, 16 + x, 64, {});
            for (int i : c.scale)
                out.back().push_back(Byte(i + 64));
            for (int i = 0; i < 6; i++) {
                auto &r = c.routes[i];
                row(out, h, 32 + x, i * 16, {64 + (i == 1 ? c.range : r.pitch), r.cutoff + 64, r.level + 64});
                for (auto &depth : r.lfo)
                    for (int v : {depth.rate + 64, (depth.pitch * 127 + 599) / 600,
                                  (depth.filter * 127 + 2399) / 2400, depth.amp})
                        out.back().push_back(Byte(v));
            }
        }
        if (drums)
            for (int d = 0; d < 2; d++) {
                int map = side * 2 + d;
                nameRow(out, h + 1, 16 * d, gs.names[map]);
                for (int f = 1; f <= 9; f++) {
                    bool gap = true;
                    for (int k = 0; k < 128; k++) {
                        auto &v = gs.drums[map][k];
                        if ((f == 1 && v.playKey < 0) || (f == 3 && v.group < 0) || (f == 4 && v.pan < 0) ||
                            (f == 7 && v.off < 0) || (f == 6 && v.delaySelected) ||
                            (f == 9 && !v.delaySelected)) {
                            gap = true;
                            continue;
                        }
                        if (gap)
                            row(out, h + 1, d * 16 + f, k, {});
                        out.back().push_back(Byte(kitValue(v, f, k)));
                        gap = false;
                    }
                }
            }
    }
    return out;
}

MidiEngine::Rows MidiEngine::UserRows(int category, int slot) const {
    Rows out;
    for (int h = 32; h < 40; h++) {
        if (category && std::min(4, h - 31) != category)
            continue;
        int limit = h < 34 ? 32 : h == 34 ? 23 : 16;
        for (int m = 0; m < limit; m++) {
            if (h < 34 && slot >= 0 && m / 16 != slot)
                continue;
            if (h == 34 && m == 1)
                continue;
            auto &r = memory->cells[h - 32][m];
            for (int a = 0; a < 128;) {
                if (r[a] == 255) {
                    a++;
                    continue;
                }
                if (h == 34 && !m) {
                    row(out, h, m, a, {r[a], memory->cells[2][1][a]});
                    a++;
                    continue;
                }
                row(out, h, m, a, {});
                do {
                    out.back().push_back(r[a++]);
                } while (a < 128 && r[a] != 255);
            }
        }
    }
    return out;
}
void MidiEngine::RestorePart(int h, int slot) {
    auto &r = memory->cells[h - 32][slot];
    auto set = [&](int a) {
        auto q = live(h, a);
        uint64_t mask = 0;
        if (!q.len || r[a] == 255)
            return;
        if (WriteGs(64, q.m, q.a, r + a, q.len, false, mask, 0))
            WriteGs(64, q.m, q.a, r + a, q.len, true, mask, 0);
    };
    if (h == 36 || h == 38)
        set(21);
    for (int a = 0; a < 128; a++)
        if (!((h == 36 || h == 38) && a == 21))
            set(a);
}
bool MidiEngine::Use(Store kind, int index, int ch, bool save) {
    if (unsigned(ch) >= 32 || index < 0 || xg)
        return false;
    auto &c = channels[ch];
    auto &cells = memory->cells;
    if (kind == Store::Instrument) {
        if (index >= 256 || c.drum)
            return false;
        int m = index / 128 * 16, a = index % 128;
        if (save) {
            int b = c.selectedBank, pc = c.program, map = c.ToneMap();
            MS64_Preset selected{};
            bool fixed = font->Info(pins[ch], selected);
            if (fixed) {
                if (selected.bank >= 128 || selected.bank == 64 || selected.bank == 65)
                    return false;
                b = selected.bank;
                pc = selected.program;
                map = 3;
            }
            if ((b == 64 || b == 65) && map != 1) {
                int k = (b - 64) * 16;
                map = val(cells[0][k][pc], 3);
                b = val(cells[0][k + 1][pc], 0);
                pc = val(cells[0][k + 2][pc], pc);
            }
            cells[0][m][a] = Byte(map);
            cells[0][m + 1][a] = Byte(b);
            cells[0][m + 2][a] = Byte(pc);
            for (int i = 0; i < 8; i++)
                cells[0][m + 3 + i][a] = Byte(64 + std::clamp(c.tone[i] + c.userTone[i], -64, 63));
        } else {
            gs.gs = true;
            gs.gm = false;
            c.msb = 64 + index / 128;
            c.lsb = 3;
            std::fill_n(c.tone, 8, 0);
            Program(ch, a);
        }
        return true;
    }
    if (kind == Store::Kit) {
        if (index >= 2 || !c.drum)
            return false;
        if (save) {
            int map = DrumMap(ch);
            auto &r = cells[1];
            int m = index * 16;
            for (int k = 0; k < 12; k++)
                r[m][k] = Byte(std::max(32, int(gs.names[map][k])));
            for (int k = 0; k < 128; k++) {
                auto &d = gs.drums[map][k];
                for (int i = 1; i <= 12; i++) {
                    int v = kitValue(d, i, k);
                    if ((i == 1 && d.playKey < 0) || (i == 3 && d.group < 0) || (i == 4 && d.pan < 0) ||
                        (i == 7 && d.off < 0) || (i == 6 && d.delaySelected) || (i == 9 && !d.delaySelected))
                        v = 255;
                    if (i == 11 && d.kit < 0) {
                        v = c.program < 64 ? c.program : 0;
                        MS64_Preset selected{};
                        if (font->Info(pins[ch], selected) && selected.bank == 128)
                            v = selected.program;
                    }
                    if (i == 10 && d.kit < 0)
                        v = c.ToneMap();
                    r[m + i][k] = Byte(v);
                }
            }
        } else {
            gs.gs = true;
            gs.gm = false;
            c.msb = 0;
            c.lsb = 3;
            Program(ch, 64 + index);
        }
        return true;
    }
    if (kind == Store::Effect) {
        if (index >= 64)
            return false;
        if (!save) {
            if ((gs.dual && c.port) || !Effect(index, true))
                return false;
            c.efx = 1;
            return true;
        }
        for (int i = 0; i <= 22; i++)
            if (i != 2)
                cells[2][i][index] = Byte(insert.reg[i]);
        return true;
    }
    if (kind == Store::Patch) {
        if (index >= 16)
            return false;
        if (save) {
            auto active = Current(0, false, true);
            for (int h = 35; h < 40; h++) {
                auto &r = cells[h - 32][index];
                std::fill_n(r, 128, Byte(255));
                for (int a = 0; a < 128; a++) {
                    auto q = live(h, a);
                    if (!q.len)
                        continue;
                    for (auto &p : active)
                        if (p[0] == 64 && p[1] == q.m && q.a >= p[2] &&
                            size_t(q.a - p[2] + 3 + q.len) <= p.size()) {
                            std::copy_n(p.begin() + 3 + q.a - p[2], q.len, r + a);
                            break;
                        }
                }
            }
            return true;
        }
        bool exists = false;
        for (int h = 3; h < 8; h++)
            for (auto x : cells[h][index])
                exists |= x != 255;
        if (!exists)
            return false;
    } else if (kind != Store::Factory || index >= 128 || save)
        return false;
    ProtocolReset(gs.dual ? 0 : -1);
    gs.gs = true;
    gs.gm = false;
    if (kind == Store::Patch) {
        for (int h : {35, 37, 36, 39, 38})
            RestorePart(h, index);
    } else {
        auto &p = factory[index];
        std::copy_n(p.name, std::min<size_t>(16, std::strlen(p.name)), patchName[0].begin());
        int fx = 0;
        for (int i = 0; i < 2; i++) {
            auto &l = p.layer[i];
            if (!l.map)
                continue;
            auto &v = channels[i];
            v.rx = options.patchChannel >= 0 ? options.patchChannel % 16 : 0;
            if (options.patchChannel >= 0)
                v.port = options.patchChannel / 16;
            v.drum = l.drum;
            v.msb = l.bank;
            v.lsb = l.map;
            Program(i, l.pc);
            v.efx = l.fx != 0;
            if (l.fx)
                fx = l.fx;
        }
        Byte bytes[] = {Byte(fx >> 8), Byte(fx)};
        insert.Write(0, bytes, 2, true);
    }
    return true;
}
bool MidiEngine::Slot(Store kind, int slot, int ch, bool save) {
    std::lock_guard lock(mutex);
    return Use(kind, slot, ch, save);
}
std::string MidiEngine::Label(Store kind, int i) const {
    std::lock_guard lock(mutex);
    std::string s;
    auto &r = memory->cells;
    if (i < 0)
        return {};
    if (kind == Store::Factory && i < 128)
        return factory[i].name;
    if (kind == Store::Patch && i < 16) {
        for (int j = 8; j < 24; j++)
            s.push_back(char(val(r[3][i][j], 32)));
        if (s.find_first_not_of(' ') == std::string::npos && r[3][i][4] != 255)
            return "User patch";
    }
    if (kind == Store::Kit && i < 2) {
        for (int j = 0; j < 12; j++)
            s.push_back(char(val(r[1][16 * i][j], 32)));
        if (s.find_first_not_of(' ') == std::string::npos && r[1][16 * i + 11][0] != 255)
            return "User kit";
    }
    if (kind == Store::Instrument && i < 256) {
        int b = i / 128 * 16, k = i % 128;
        if (r[0][b][k] != 255)
            return "Bank " + std::to_string(val(r[0][b + 1][k], 0)) + " / PC " +
                   std::to_string(1 + val(r[0][b + 2][k], k));
    }
    if (kind == Store::Effect && i < 64 && r[2][0][i] != 255) {
        int t = 256 * r[2][0][i] + r[2][1][i];
        auto name = GsInsert::Name(t == 524 ? 768 : t);
        if (name)
            while (*name)
                s.push_back(char(*name++));
    }
    return s;
}
Packet MidiEngine::Frame(int id, const Packet &r) {
    Packet p{240, 65, Byte(id), 66, 18};
    p.insert(p.end(), r.begin(), r.end());
    p.push_back(Byte((-std::accumulate(r.begin(), r.end(), 0)) & 127));
    p.push_back(247);
    return p;
}
Packet MidiEngine::Dump(bool usersOnly) const {
    std::lock_guard lock(mutex);
    Packet out;
    auto append = [&](const Rows &rows) {
        for (auto &r : rows) {
            auto p = Frame(options.device, r);
            out.insert(out.end(), p.begin(), p.end());
        }
    };
    append(UserRows());
    if (!usersOnly)
        append(Current(0, true));
    return out;
}
bool MidiEngine::Import(const Packet &bytes) {
    if (bytes.empty() || bytes.size() > 4 * 1024 * 1024)
        return false;
    auto trial = std::make_unique<MidiEngine>();
    std::lock_guard lock(mutex);
    if(xg)return false;
    *trial->memory = *memory;
    trial->gs.dual = gs.dual;
    auto replay = [&](MidiEngine &dest) {
        uint64_t mask = 0;
        for (size_t i = 0; i < bytes.size();) {
            if (bytes.size() - i < 11 || bytes[i] != 240 || bytes[i + 1] != 65 ||
                (bytes[i + 2] != options.device && bytes[i + 2] != 127) || bytes[i + 3] != 66 ||
                bytes[i + 4] != 18)
                return false;
            size_t end = i + 5;
            int sum = 0;
            while (end < bytes.size() && bytes[end] < 128)
                sum += bytes[end++];
            if (end >= bytes.size() || bytes[end] != 247 || end < i + 10 || end > i + 137 || (sum & 127))
                return false;
            auto p = bytes.data() + i + 5;
            int len = int(end - i - 9);
            if (!dest.WriteGs(p[0], p[1], p[2], p + 3, len, false, mask, 0))
                return false;
            dest.WriteGs(p[0], p[1], p[2], p + 3, len, true, mask, 0);
            dest.gs.gs = true;
            dest.gs.gm = false;
            i = end + 1;
        }
        return true;
    };
    return replay(*trial) && replay(*this);
}
Packet MidiEngine::NextReply() {
    std::lock_guard lock(mutex);
    if (replies.empty())
        return {};
    auto frame = std::move(replies.front());
    replies.pop_front();
    return frame;
}
bool MidiEngine::Request(const Byte *p, size_t n, int port) {
    bool identity = p[0] == 126 && n == 4 && p[2] == 6 && p[3] == 1;
    if (!identity && !(p[0] == 65 && p[2] == 66 && p[3] == 17))
        return false;
    if (replies.size() > 1024) {
        ++stats.rejected;
        return true;
    }
    size_t pending = replies.size();
    if (identity) {
        // GS family, Studio software revision. Do not claim a hardware serial/revision.
        replies.push_back({240, 126, Byte(options.device), 6, 2, 65, 66, 0, 0, 0, STUDIO_VERSION_BYTES, 247});
        ++stats.replies;
        return true;
    }
    if (n != 11 || (std::accumulate(p + 4, p + n, 0) & 127)) {
        ++stats.bad;
        return true;
    }
    int h = p[4], m = p[5], a = p[6], size = p[7] * 16384 + p[8] * 128 + p[9];
    auto queue = [&](const Packet &r) {
        replies.push_back(Frame(options.device, r));
        ++stats.replies;
    };
    if (h == 12 && m == 0 && a >= 1 && a <= 5) {
        // Pack whole records into <=128 byte messages (manual p.206).
        int width = a >= 4 ? 20 : 16;
        Packet chunk{12, 0, Byte(a)};
        auto flush = [&] {
            if (chunk.size() > 3)
                queue(chunk);
            chunk.resize(3);
        };
        auto item = [&](int bank, int map, int pc, int key, const char *name) {
            if (chunk.size() + width > 131)
                flush();
            for (int v : {bank, map, pc, key})
                chunk.push_back(Byte(v));
            for (int i = 0; i < width - 4; i++) {
                unsigned c = 32;
                if (name && *name)
                    c = Byte(*name++);
                chunk.push_back(Byte(c >= 32 && c < 127 ? c : 32));
            }
        };
        if (a == 5 && size == 0)
            for (int i = 0; i < 128; i++)
                item(0, 0, i, 0, factory[i].name);
        if (a == 4 && size == 0)
            for (auto id : effectCodes) {
                std::string title;
                for (auto name = GsInsert::Name(id); name && *name; ++name)
                    title.push_back(char(*name));
                item(id >> 8, id & 127, 0, 0, title.c_str());
            }
        if (a == 3 && size >= 128 && size < 512) {
            int pc = size % 128, idx = font->Find(128, pc);
            if (idx >= 0)
                for (int k = 0; k < 128; k++) {
                    auto name = font->KeyName(idx, k);
                    if (name)
                        item(0, size / 128, pc, k, name);
                }
        }
        if ((a == 1 && (size <= 3 || (size >= 128 && size < 512))) || (a == 2 && size <= 3)) {
            int bank = size >= 128 ? size % 128 : -1, mm = size >= 128 ? size / 128 : size;
            for (int map = 1; map <= 3; map++)
                if (!mm || mm == map) {
                    for (int i = 0; i < font->Count(); i++) {
                        MS64_Preset info{};
                        if (!font->Info(i, info) || font->Find(info.bank, info.program) != i)
                            continue;
                        if (a == 2 && info.bank == 128 && info.program != 64 && info.program != 65)
                            item(0, map, info.program, 0, info.name);
                        if (a == 1 && info.bank < 128 && (bank < 0 || info.bank == bank) &&
                            ListedTone(info.program, info.bank, map))
                            item(info.bank, map, info.program, 0, info.name);
                    }
                }
        }
        flush();
    } else if (h == 12 && !m && !a) {
        // Use documented DT1 parameters for portable playback, not guessed opaque dump bytes.
        if (!size || size == 1 || size == 2 || size == 16 || size == 17) {
            if (!size)
                for (auto &r : UserRows())
                    queue(r);
            for (auto &r : Current(port, size == 0 || size == 1 || size == 16, size >= 16))
                queue(r);
        } else if (size == 128 || size == 192 || size == 193 || size == 256 || size == 320 || size == 321 ||
                   size == 384 || size == 512) {
            if (size / 128 == 1) {
                for (int b = 0; b < 2; b++)
                    if (size == 128 || size == 192 + b)
                        for (int j = 0; j <= 10; j++) {
                            Packet r{40, Byte(16 * b + j), 0};
                            for (int k = 0; k < 128; k++)
                                r.push_back(Byte(val(memory->cells[0][16 * b + j][k], j == 0   ? 3
                                                                                      : j == 1 ? 0
                                                                                      : j == 2 ? k
                                                                                               : 64)));
                            queue(r);
                        }
            } else
                for (auto &r : UserRows(size / 128, size % 128 ? size % 128 - 64 : -1))
                    queue(r);
        }
    } else if (size >= 1 && a + size <= 128) {
        Rows rows = (h >= 32 && h < 40) ? UserRows() : Current(port, true);
        Packet data{Byte(h), Byte(m), Byte(a)};
        data.resize(3 + size, 255);
        if (h == 32 && (m & 15) <= 10 && m < 32) {
            int f = m & 15;
            for (int i = 0; i < size; i++)
                data[3 + i] = Byte(val(memory->cells[0][m][a + i], f == 0   ? 3
                                                                   : f == 1 ? 0
                                                                   : f == 2 ? a + i
                                                                            : 64));
        } else if ((h == 65 || h == 81) && m < 32 && (m & 15) >= 1 && (m & 15) <= 9) {
            int map = (port ^ (h == 81)) * 2 + m / 16;
            for (int i = 0; i < size; i++)
                data[3 + i] = Byte(kitValue(gs.drums[map][a + i], m & 15, a + i));
        } else if (h == 34 && m == 0 && size == 2 && a < 64) {
            data[3] = memory->cells[2][0][a];
            data[4] = memory->cells[2][1][a];
        } else
            for (auto &r : rows)
                if (r[0] == h && r[1] == m)
                    for (size_t i = 3; i < r.size(); i++) {
                        int j = r[2] + int(i) - 3 - a;
                        if (j >= 0 && j < size)
                            data[3 + j] = r[i];
                    }
        if (std::find(data.begin(), data.end(), 255) == data.end())
            queue(data);
    }
    if (replies.size() == pending)
        ++stats.rejected;
    return true;
}
} // namespace Aica
