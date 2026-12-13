#pragma once
#include "session.h"
#include "studio_version.h"
#include <objidl.h>
#include <gdiplus.h>
#include <bitset>
#include <map>

namespace UI {
using namespace Gdiplus;
constexpr int Width = 1024, Height = 642;
constexpr int base = 0x10161e, panel = 0x19222d, field = 0x0b131a, line = 0x2d3a48, ink = 0xeaf1f8,
              soft = 0xa2b5c7, dim = 0x788fa5, mint = 0x54e8ca, orange = 0xffba68, active = 0x193c3e,
              red = 0xff8e88, button = 0x253240;
inline Color rgb(int c) {
    return Color(0xff000000u | c);
}
inline Text two(int n) {
    return (n < 10 ? L"0" : L"") + std::to_wstring(n);
}
inline Text partName(int i) {
    return Text(1, wchar_t(L'A' + i / 16)) + two((i & 15) + 1);
}
inline Text timeStr(uint64_t frames) {
    int t = int(frames / SAMPLE_RATE);
    return (t >= 3600 ? std::to_wstring(t / 3600) + L":" : L"") + two(t / 60 % 60) + L":" + two(t % 60);
}
inline Text presetName(const MS64_Preset &p) {
    wchar_t b[32]{};
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p.name, -1, b, 32))
        MultiByteToWideChar(CP_ACP, 0, p.name, -1, b, 32);
    Text name(b);
    while (!name.empty() && name.back() <= 32)
        name.pop_back();
    return name.empty() ? L"Preset " + std::to_wstring(p.program) : name;
}
struct Box {
    int x, y, w, h;
    bool has(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
enum Action {
    None,
    Song,
    FontFile,
    Save,
    Options,
    Play,
    Stop,
    Loop,
    Seek,
    Volume,
    Bank,
    Patch,
    Rev,
    Reset,
    Input,
    Unmute,
    GsInfo,
    Polyphony,
    Help,
    ToggleEfx,
    GroupA,
    GroupB,
    GroupC,
    GroupD,
    MuteA,
    MuteB,
    MuteC,
    MuteD,
    Channels = 100,
    Mutes = 120,
    Solos = 140,
    Keys = 200
};
constexpr Box seek{194, 184, 792, 36}, vol{773, 130, 206, 30};
constexpr int white[7] = {0, 2, 4, 5, 7, 9, 11};
inline int keyAt(int x, int y) {
    if (!Box{22, 525, 980, 72}.has(x, y))
        return -1;
    int n = (x - 22) / 28;
    if (y < 569) {
        int b = (x - 22 + 14) / 28;
        if (b > 0 && b < 35 && b % 7 && b % 7 != 3 && std::abs(x - 22 - b * 28) < 9)
            return 24 + (b / 7) * 12 + white[b % 7] - 1;
    }
    return 24 + n / 7 * 12 + white[n % 7];
}
inline const wchar_t *mapLabel(int map) {
    return map == 1 ? L"SC-55" : map == 2 ? L"SC-88" : L"SC-88Pro";
}
struct View {
    Session &s;
    std::map<int, Box> hit;
    int hover = 0, focus = 0;
    int64_t seeking = -1;
    Text notice;
    bool online = false, busy = false, exporting = false;
    std::array<float, Parts> bars{};
    float lr[2]{};
    std::vector<Text> labels;
    std::vector<MS64_Preset> presets;
    explicit View(Session &session) : s(session) { Refresh(); }
    void Refresh() {
        labels.clear();
        presets.clear();
        MS64_Preset p{};
        for (int i = 0; s.engine.FontInfo(i, p); ++i) {
            labels.push_back(presetName(p));
            presets.push_back(p);
        }
        bars.fill(0);
        lr[0] = lr[1] = 0;
        Tick();
    }
    void Tick() {
        s.Tick();
        auto meter = [](float x) {
            return std::clamp(1.f + std::log10(std::max(1e-6f, x)) / 2.7f, 0.f, 1.f);
        };
        for (int ch = 0; ch < Parts; ++ch)
            bars[ch] = std::max(meter(s.meter.level[ch]), bars[ch] - .065f);
        for (int i = 0; i < 2; i++)
            lr[i] = std::max(meter(s.meter.lr[i] / 32768.f), lr[i] - .065f);
    }
    int Hit(int x, int y) const {
        int k = s.HasFont() ? keyAt(x, y) : -1;
        if (k >= 0)
            return Keys + k;
        for (auto &a : hit)
            if (a.second.has(x, y))
                return a.first;
        return None;
    }
    Text Name(int i) const { return i >= 0 && i < int(labels.size()) ? labels[i] : L"—"; }
};
struct Canvas {
    Graphics &g;
    View &v;
    Session &s;
    using Fonts = std::map<int, std::unique_ptr<Font>>;
    Fonts fonts;
    Canvas(Graphics &gr, View &state) : g(gr), v(state), s(v.s) {}
    void rect(Box b, int color, int r = 0, int edge = -1) {
        SolidBrush brush(rgb(color));
        if (!r) {
            g.FillRectangle(&brush, b.x, b.y, b.w, b.h);
            return;
        }
        GraphicsPath path;
        int d = r * 2;
        path.AddArc(b.x, b.y, d, d, 180, 90);
        path.AddArc(b.x + b.w - d, b.y, d, d, 270, 90);
        path.AddArc(b.x + b.w - d, b.y + b.h - d, d, d, 0, 90);
        path.AddArc(b.x, b.y + b.h - d, d, d, 90, 90);
        path.CloseFigure();
        g.FillPath(&brush, &path);
        if (edge >= 0) {
            Pen pen(rgb(edge));
            g.DrawPath(&pen, &path);
        }
    }
    void dot(int x, int y, int size, int color) {
        SolidBrush brush(rgb(color));
        g.FillEllipse(&brush, x, y, size, size);
    }
    enum Face { Normal, Strong, Digits, Symbol, Title };
    void label(Box b, const Text &str, int size, int color, int align = 0, Face face = Normal) {
        int id = face * 100 + size;
        auto &font = fonts[id];
        if (!font)
            font.reset(new Font(
                face == Digits   ? L"Consolas"
                : face == Symbol ? L"Segoe MDL2 Assets"
                : face == Title  ? L"Segoe UI"
                                 : L"Malgun Gothic",
                float(size), face == Strong || face == Title ? FontStyleBold : FontStyleRegular, UnitPixel));
        SolidBrush brush(rgb(color));
        StringFormat fmt;
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetAlignment(StringAlignment(align));
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(str.c_str(), -1, font.get(), RectF(float(b.x), float(b.y), float(b.w), float(b.h)), &fmt,
                     &brush);
    }
    void btn(int id, Box b, Text str, Text icon = L"", bool on = false, bool primary = false) {
        v.hit[id] = b;
        bool hi = v.hover == id;
        int c = primary ? base : on ? mint : ink;
        rect(b,
             primary ? (hi ? 0x91f9df : mint)
             : on    ? active
             : hi    ? 0x34475c
                     : button,
             7,
             v.focus == id ? ink
             : primary     ? -1
             : on          ? 0x327265
             : hi          ? dim
                           : line);
        if (!icon.empty()) {
            label({b.x + (str.empty() ? 0 : 9), b.y, str.empty() ? b.w : 22, b.h}, icon,
                  str.empty() ? 17 : 15, c, 1, Symbol);
            if (str.empty())
                return;
            b.x += 26;
            b.w -= 29;
        }
        label(b, str, 13, c, 1, Strong);
    }
    void drop(int id, Box b, const Text &str, int c) {
        v.hit[id] = b;
        rect(b, v.hover == id ? button : panel, 6, v.focus == id ? ink : v.hover == id ? dim : line);
        label({b.x + 11, b.y, b.w - 40, b.h}, str, 14, c, 0, Strong);
        label({b.x + b.w - 32, b.y, 26, b.h}, L"\uE70D", 12, soft, 1, Symbol);
    }
    void welcome() {
        bool queued = s.HasSong();
        btn(Help, {785, 13, 157, 36}, L"사용법과 단축키", L"\uE897");
        btn(Options, {956, 13, 46, 36}, L"", L"\uE713");
        label({70, 92, 870, 50}, queued ? L"이제 악기 소리를 선택하세요" : L"어떤 음악을 연주해 볼까요?", 30,
              ink, 0, Strong);
        label({71, 146, 878, 30},
              queued ? L"사운드폰트를 열면 선택한 MIDI 파일이 재생됩니다."
                     : L"사운드폰트는 악기 소리를 담고, MIDI 파일은 그 악기로 연주할 악보를 담습니다.",
              16, soft);

        for (int i = 0; i < 2; i++) {
            int x = 70 + 452 * i, accent = i ? 0x96bfff : mint;
            rect({x, 202, 432, 254}, panel, 14, line);
            rect({x + 26, 226, 62, 26}, i ? 0x21334d : active, 6);
            label({x + 26, 226, 62, 26}, i ? L"MIDI" : L"SF2", 14, accent, 1, Digits);
            if (!i) {
                constexpr int heights[] = {6, 14, 10, 25, 32, 19, 11, 22, 9, 15, 6, 4};
                for (int k = 0; k < 12; k++)
                    rect({x + 328 + k * 6, 239 - heights[k] / 2, 4, heights[k]}, accent, 2);
            } else {
                for (int k = 0; k < 5; k++)
                    rect({x + 328 + k * 14, 249 - ((k * 3) % 5) * 6, 12, 4}, accent, 2);
            }
            label({x + 26, 267, 380, 40}, i ? L"MIDI 파일" : L"사운드폰트", 23, ink, 0, Strong);
            if (i && queued) {
                label({x + 26, 313, 380, 26}, s.player.GetCurrentTitle(), 15, accent, 0, Strong);
                label({x + 26, 340, 380, 22}, L"재생 대기 중", 13, soft);
            } else {
                label({x + 26, 313, 385, 26},
                      i ? L"연주하고 싶은 곡을 선택하세요." : L"가지고 있는 .sf2 파일을 선택하세요.", 15,
                      soft);
                label({x + 26, 340, 385, 22},
                      i ? L".mid, .midi, .kar 파일을 지원합니다."
                        : L"이 파일만 열어도 건반을 연주할 수 있습니다.",
                      13, soft);
            }
            btn(i ? Song : FontFile, {x + 26, 388, 196, 42},
                i ? (queued ? L"다른 곡 선택" : L"MIDI 열기") : (v.busy ? L"불러오는 중…" : L"SF2 열기"),
                i ? L"\uE8E5" : L"\uE8B7", false, !i);
            label({x + 242, 388, 160, 42}, i ? L"Ctrl + O" : L"Ctrl + F", 14, soft, 2, Digits);
        }
        rect({70, 481, 884, 67}, field, 11, line);
        label({88, 481, 848, 67},
              v.busy ? L"사운드폰트를 읽는 중입니다…"
                     : L"SF2와 MIDI 파일을 이 창에 함께 끌어 놓으면 바로 재생됩니다.",
              15, v.busy ? mint : soft, 1, Strong);
        rect({0, 587, Width, 1}, line);
        v.hit[Input] = {20, 596, 194, 36};
        dot(24, 611, 7, v.online ? mint : orange);
        label({39, 596, 194, 36}, v.online ? L"44.1 kHz   /   MIDI 입력  ▾" : L"오디오 출력 재연결  ▾", 12,
              v.hover == Input || v.focus == Input ? ink : soft);
        label({224, 596, 566, 36}, v.notice, 13, v.busy ? mint : soft, 1);
        label({797, 596, 205, 36}, L"GM   /   GS   /   XG", 13, soft, 2, Digits);
    }
    void draw() {
        v.hit.clear();
        g.Clear(rgb(base));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        rect({0, 0, Width, 62}, panel);
        rect({0, 61, Width, 1}, line);
        int heights[] = {11, 22, 32, 18, 25, 12};
        for (int i = 0; i < 6; ++i)
            rect({23 + 6 * i, 31 - heights[i] / 2, 4, heights[i]}, i == 4 ? orange : mint, 2);
        label({70, 0, 236, 60}, L"MidiSynth64 Studio", 22, ink, 0, Title);
        label({292, 2, 135, 60}, L"v" STUDIO_VERSION_W, 13, dim, 0, Digits);
        if (!s.HasFont()) {
            welcome();
            return;
        }
        v.hit[GsInfo] = {433, 14, 116, 34};
        Text mode = s.meter.xg                ? L"XG  " + std::to_wstring(s.meter.xs.accepted)
                    : !s.gsEnabled            ? L"GS OFF"
                    : s.meter.gs              ? L"GS  " + std::to_wstring(s.meter.stats.accepted)
                    : s.meter.gm              ? L"GM"
                    : s.xgMode == XgMode::Off ? L"GS AUTO"
                                              : L"GS / XG";
        int shade = s.meter.stats.bad ? orange : (s.meter.gs || s.meter.xg) ? mint : soft;
        rect(v.hit[GsInfo], (s.meter.gs || s.meter.xg) ? active : field, 7,
             v.focus == GsInfo || v.hover == GsInfo ? ink : line);
        dot(446, 28, 7, shade);
        label({454, 14, 90, 34}, mode + (s.meter.stats.bad ? L" !" : L""), 14, shade, 1, Digits);
        btn(Song, {566, 13, 122, 36}, L"MIDI 열기", L"\uE8E5");
        btn(FontFile, {698, 13, 116, 36}, L"SF2 열기", L"\uE8B7");
        btn(Save, {824, 13, 126, 36}, v.exporting ? L"저장 취소" : L"WAV 저장", L"\uE74E", v.exporting);
        btn(Options, {960, 13, 42, 36}, L"", L"\uE713");

        rect({22, 78, 980, 91}, field, 9, line);
        rect({491, 91, 1, 65}, line);
        rect({748, 91, 1, 65}, line);
        auto &p = s.player;
        bool run = p.IsPlaying() && !p.IsPaused();
        uint64_t at = v.seeking < 0 ? p.Position() : uint64_t(v.seeking);
        int status = p.IsPaused() ? orange : mint;
        dot(40, 98, 8, status);
        label({55, 89, 83, 24},
              p.IsPaused() ? L"일시 정지"
              : run        ? L"재생 중"
                           : L"준비",
              12, status, 0, Strong);
        label({40, 115, 430, 40}, s.HasSong() ? p.GetCurrentTitle() : L"MIDI 파일을 열거나 건반을 연주하세요",
              s.HasSong() ? 20 : 17, ink, 0, Strong);
        label({167, 89, 304, 25}, timeStr(at) + L" / " + timeStr(p.Duration()), 18, mint, 2, Digits);
        const int cap = s.meter.voiceLimit;
        const auto &voiceStats = s.meter.stats;
        bool hot = v.hover == Polyphony || v.focus == Polyphony;
        v.hit[Polyphony] = {504, 84, 234, 78};
        if (hot)
            rect(v.hit[Polyphony], active, 7, mint);
        label({511, 86, 76, 25}, L"VOICES", 13, hot ? mint : soft, 0, Digits);
        label({574, 86, 20, 25}, L"\uE70D", 10, hot ? mint : soft, 1, Symbol);
        label({595, 86, 133, 25}, two(s.meter.count) + L" / " + std::to_wstring(cap), 15,
              s.meter.count == cap ? orange : mint, 2, Digits);
        for (int j = 0; j < 32; ++j) {
            int w = std::clamp((s.meter.count * 32 - j * cap) * 5 + cap - 1, 0, 6 * cap - 1) / cap;
            rect({511 + j * 7, 116, 5, 12}, 0x25383e, 1);
            if (w)
                rect({511 + j * 7, 116, w, 12}, j < 26 ? mint : orange, 1);
        }
        label({511, 132, 105, 25}, L"최고  " + std::to_wstring(voiceStats.peakVoices), 12, soft);
        label({603, 132, 127, 25}, L"교체  " + std::to_wstring(voiceStats.steals), 12,
              voiceStats.steals ? orange : soft, 2);
        label({769, 86, 122, 25}, L"MASTER", 13, soft, 0, Digits);
        label({897, 86, 84, 25}, std::to_wstring(s.engine.GetMasterVolume()) + L"%", 15, ink, 2, Digits);
        for (int j = 0; j < 2; j++) {
            for (int n = 0; n < 35; ++n)
                rect({772 + n * 6, 114 + j * 8, 5, 5},
                     n < 35 * v.lr[j] ? (n >= 30 ? orange : mint) : 0x233541);
        }
        v.hit[Volume] = vol;
        int vw = vol.w * s.engine.GetMasterVolume() / 100;
        rect({vol.x, 143, vol.w, 4}, line, 2);
        if (vw)
            rect({vol.x, 143, vw, 4}, mint);
        dot(vol.x + vw - 6, 139, 12, v.hover == Volume ? ink : mint);
        btn(Play, {22, 183, 57, 38}, L"", run ? L"\uE769" : L"\uE768", false, true);
        btn(Stop, {87, 183, 39, 38}, L"", L"\uE71A");
        btn(Loop, {134, 183, 39, 38}, L"", L"\uE8EE", p.repeat);
        v.hit[Seek] = seek;
        int fill = int(double(at) * seek.w / std::max<uint64_t>(1, p.Duration()));
        rect({seek.x, 199, seek.w, 6}, 0x30404f, 3);
        if (fill)
            rect({seek.x, 199, fill, 6}, mint);
        dot(seek.x + fill - 7, 195, 14, v.hover == Seek ? ink : mint);

        rect({22, 236, 980, 207}, panel, 9, line);
        int bankStart = s.channel & 48;
        bool four = s.meter.xg || s.player.Notes(2) || s.player.Notes(3) || s.channel >= 32;
        for (int group = 0; group < (four ? 4 : 2); group++) {
            int x = 32 + group * 104;
            bool on = (bankStart == 16 * group);
            int id = GroupA + group;
            v.hit[id] = {x, 239, 74, 28};
            int mute = MuteA + group;
            v.hit[mute] = {x + 76, 239, 23, 28};
            bool silent = (s.groupMute & (1ull << (16 * group))) != 0;
            rect(v.hit[mute], silent ? red : button, 5, v.hover == mute || v.focus == mute ? ink : line);
            label(v.hit[mute], L"M", 13, silent ? base : soft, 1, Digits);
            rect(v.hit[id], on ? active : button, 6, v.hover == id || v.focus == id ? ink : on ? mint : line);
            int groupCount = s.meter.active[group];
            label({x + 4, 239, 42, 28}, Text(1, wchar_t(L'A' + group)) + L" " + two(groupCount),
                  groupCount >= 1000  ? 11
                  : groupCount >= 100 ? 13
                                      : 15,
                  on ? mint : ink, 0, Digits);
            for (int k = 0; k < 8; k++) {
                float bar = std::max(v.bars[16 * group + 2 * k], v.bars[16 * group + 2 * k + 1]);
                int h = std::clamp(int(bar * 17), 3, 17);
                rect({x + 44 + 3 * k, 261 - h, 2, h}, bar > .01f ? mint : dim);
            }
        }
        Text effect = s.meter.xg ? L"XG" : GsInsert::Name(s.meter.effect);
        int effectX = four ? 450 : 245;
        btn(ToggleEfx, {effectX, 239, 158, 28}, s.efx ? L"인서트 효과   켬" : L"인서트 효과   끔", L"",
            s.efx);
        label({effectX + 174, 239, 850 - effectX - 174, 28}, L"M  음소거       S  단독 재생", 12, soft);
        v.hit[Unmute] = {862, 239, 127, 28};
        label(v.hit[Unmute], L"음소거 · 솔로 해제", 12, v.hover == Unmute ? ink : soft, 2);
        for (int i = bankStart; i < bankStart + 16; ++i) {
            int x = 32 + (i & 15) * 60;
            bool sel = s.channel == i, silent = (s.Silence() >> i) & 1;
            int color = s.meter.drums[i] ? orange : mint;
            if (sel)
                rect({x, 271, 60, 164}, 0x1b353b, 6, 0x356662);
            else if (v.hover == Channels + (i & 15))
                rect({x, 271, 60, 164}, button, 5);
            else if ((i & 15) && i - 1 != s.channel)
                rect({x, 277, 1, 151}, line);
            v.hit[Channels + (i & 15)] = {x, 271, 60, 131};
            label({x, 274, 60, 21}, partName(i) + (s.pins[i] >= 0 ? L"*" : L""), 15,
                  sel || s.meter.drums[i] ? color : ink, 1, Digits);
            if (s.meter.assigned & (1ull << i))
                rect({x + 49, 282, 6, 6}, s.efx && (s.meter.xg || s.meter.effect) ? mint : dim, 3);
            for (int n = 0; n < 14; ++n)
                rect({x + 12, 375 - 6 * n, 36, 4}, n < 14 * v.bars[i] && !silent ? (n >= 12 ? orange : color)
                                                   : sel                         ? 0x29474c
                                                                                 : 0x293744);
            auto inst = v.Name(s.meter.preset[i]);
            if (inst == L"Yamaha Grand Piano")
                inst = L"Piano";
            if (inst == L"Fingered Bass")
                inst = L"Finger Bs";
            if (inst == L"Vibraphone")
                inst = L"Vibes";
            label({x + 1, 381, 58, 21}, inst, 11, silent ? dim : sel || s.meter.drums[i] ? color : soft, 1);
            for (int j = 0; j < 2; j++) {
                int id = (j ? Solos : Mutes) + (i & 15);
                Box b{x + 5 + 27 * j, 405, 23, 23};
                v.hit[id] = b;
                bool on = j ? s.solo == i : bool((s.muted >> i) & 1);
                rect(b, on ? (j ? orange : red) : v.hover == id ? 0x43586e : 0x293947, 4);
                label(b, j ? L"S" : L"M", 13, on ? base : ink, 1, Digits);
            }
        }
        label({22, 451, 346, 24},
              L"사운드폰트   ·   " + std::to_wstring(v.presets.size()) + L" 프리셋" +
                  (s.engine.HasSupplement() ? L"   ·   보완 음원 사용 중" : L""),
              12, soft, 0, Strong);
        drop(Bank, {22, 478, 346, 36}, s.fontPath.filename().wstring(), ink);
        label({384, 451, 360, 24},
              L"PART " + partName(s.channel) + L"   /   " +
                  (s.meter.xg ? L"XG  " + std::to_wstring(s.meter.bank[s.channel]) + L" / " +
                                    std::to_wstring(s.meter.lsb[s.channel]) + L" / " +
                                    std::to_wstring(s.meter.program[s.channel])
                   : s.meter.gs ? mapLabel(s.meter.toneMap[s.channel])
                                : L"악기") +
                  (s.meter.drums[s.channel] ? L"   ·   드럼 MAP " + std::to_wstring(s.meter.drums[s.channel])
                                            : L""),
              12, soft, 0, Strong);
        int id = s.meter.preset[s.channel];
        Text chosen = s.pins[s.channel] < 0 ? L"자동   ·   " : L"고정   ·   ";
        if (s.engine.HasSupplement() && id >= 0)
            chosen += id >= s.engine.PrimaryCount() ? L"보완   " : L"기본   ";
        if (s.meter.shapes[s.channel])
            chosen += L"보정   ";
        if (id >= 0 && id < int(v.presets.size()))
            chosen += std::to_wstring(v.presets[id].bank) + L" / " + std::to_wstring(v.presets[id].program) +
                      L"   " + v.Name(id);
        else
            chosen += L"일치하는 악기 없음";
        drop(Patch, {383, 478, 355, 36}, chosen, s.pins[s.channel] < 0 ? ink : mint);
        btn(Rev, {752, 478, 114, 36}, L"리버브", L"\uE9D9", s.reverb);
        btn(Reset, {876, 478, 126, 36}, L"패닉 / 리셋");
        for (int k = 0; k < 35; k++) {
            int n = 24 + 12 * (k / 7) + white[k % 7], x = 22 + 28 * k;
            rect({x, 525, 27, 72}, s.meter.keys[n] ? mint : v.hover == Keys + n ? 0xbae6e3 : 0xd9e2e9, 3);
            if (k % 7 == 0)
                label({x, 571, 27, 24}, L"C" + std::to_wstring(n / 12 - 1), 11, 0x425360, 1, Digits);
        }
        for (int k = 1; k < 35; k++)
            if (k % 7 && k % 7 != 3) {
                int n = 23 + 12 * (k / 7) + white[k % 7];
                rect({13 + 28 * k, 525, 18, 44},
                     s.meter.keys[n]       ? 0x21ac96
                     : v.hover == Keys + n ? 0x506878
                                           : 0x121d27,
                     3);
            }
        v.hit[Input] = {21, 603, 214, 34};
        bool okay = v.online && !s.audio.GetLastError();
        dot(24, 616, 7, okay ? mint : red);
        label({37, 603, 200, 33}, okay ? L"44.1 kHz   /   MIDI 입력  ▾" : L"출력 재연결  ▾", 12,
              v.hover == Input ? ink : soft);
        Text msg = v.notice;
        if (msg.empty()) {
            if (v.hover >= Channels && v.hover < Channels + 16) {
                int i = bankStart + v.hover - Channels;
                msg = L"PART " + partName(i) + L"    " + v.Name(s.meter.preset[i]);
            } else if (v.hover >= GroupA && v.hover <= GroupD) {
                int group = v.hover - GroupA;
                msg = Text(L"그룹 ") + wchar_t(L'A' + group) + L"    ·    파일 Note On  " +
                      std::to_wstring(p.Notes(group)) + L"    ·    사용 중인 보이스  " +
                      std::to_wstring(s.meter.active[group]);
            } else if (v.hover >= MuteA && v.hover <= MuteD)
                msg = Text(L"그룹 ") + wchar_t(L'A' + v.hover - MuteA) + L" 전체 음소거";
            else if (v.hover == Bank || v.hover == FontFile)
                msg = s.engine.HasSupplement()
                          ? L"보완 음원   ·   " + s.supplementPath.filename().wstring() + L"   ·   F4 해제"
                          : L"다른 SF2 열기   ·   Ctrl+F";
            else if (v.hover == Save)
                msg = L"현재 곡을 WAV 파일로 저장   ·   Ctrl+S";
            else if (v.hover == Song)
                msg = L"MIDI 파일 열기   ·   Ctrl+O";
            else if (v.hover == ToggleEfx)
                msg = L"인서트 효과 켜기 / 우회   ·   F3     " + effect + L"    ·    지정 파트는 점으로 표시";
            else if (v.hover == GsInfo)
                msg = s.meter.xg ? L"XG 수신 정보   ·   효과와 음색 대체 내역 보기"
                                 : L"GS 수신 정보   ·   적용 " + std::to_wstring(s.meter.stats.accepted) +
                                       L"   /   체크섬 오류 " + std::to_wstring(s.meter.stats.bad);
            else if (v.hover == Reset)
                msg = L"재생을 멈추고 모든 채널의 소리를 끕니다  ·  Esc";
            else if (v.hover == Loop)
                msg = L"한 곡 반복  ·  R";
            else if (v.hover == Polyphony)
                msg = L"최대 동시발음 수 선택   ·   F5 늘리기    Shift+F5 줄이기";
            else if (v.hover == Volume)
                msg = L"마스터 음량  ·  위 / 아래 방향키";
            else if (v.hover == Play)
                msg = L"재생 / 일시 정지  ·  Space";
            else if (v.hover >= Mutes && v.hover < Keys)
                msg = v.hover >= Solos ? L"선택한 채널만 듣기" : L"이 채널 음소거";
            else
                msg = s.solo >= 0  ? L"SOLO   " + partName(s.solo)
                      : s.meter.xg ? L"XG   ·   F1 / F2 / F6 / F7   그룹 A–D     ·     F3   인서트 효과"
                      : s.meter.gs ? L"REV " + std::to_wstring(s.meter.rev) + L"     CHO " +
                                         std::to_wstring(s.meter.chorus) + L"     DLY " +
                                         std::to_wstring(s.meter.delay) + L"     NRPN " +
                                         std::to_wstring(s.meter.stats.nrpn) + L"      ·      F3  인서트 효과"
                                   : L"F1  그룹 A     /     F2  그룹 B     ·     Space  재생 / 일시 정지";
        }
        if (v.focus == Input || v.focus == Unmute)
            rect({v.hit[v.focus].x, v.hit[v.focus].y + v.hit[v.focus].h - 3, v.hit[v.focus].w, 2}, mint);
        label({240, 603, 572, 33}, msg, 12, v.busy ? orange : soft, 1);
        Text gain = (s.gain > 0 ? L"+" : L"") + std::to_wstring(s.gain) + L" dB";
        label({815, 603, 187, 33}, gain + (s.limiter ? L"   /   LIMIT ON" : L"   /   LIMIT OFF"), 13, soft, 2,
              Digits);
    }
};
inline void render(Graphics &g, View &view, int w, int h) {
    auto state = g.Save();
    g.ScaleTransform(float(w) / Width, float(h) / Height);
    Canvas canvas(g, view);
    canvas.draw();
    g.Restore(state);
}
} // namespace UI
