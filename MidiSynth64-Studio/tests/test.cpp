#include "window.h"
#include "fixture.h"
#include <shlobj.h>
#include <cstdio>
#include <fstream>
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            printf("Failed %d %s\n", __LINE__, #x);                                                          \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)
using namespace UI;
void paint(View &v, const wchar_t *name) {
    Bitmap bmp(Width, Height, PixelFormat32bppRGB);
    {
        Graphics g(&bmp);
        render(g, v, Width, Height);
    }
    CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
    bmp.Save(name, &png);
}
int windowChecks() {
    auto app = std::make_unique<App>();
    auto &a = *app;
    WNDCLASSW cls{};
    cls.lpfnWndProc = windowProc;
    cls.hInstance = GetModuleHandle(nullptr);
    cls.lpszClassName = L"StudioTestWindow";
    CHECK(RegisterClassW(&cls));
    HWND w = CreateWindowExW(0, cls.lpszClassName, L"", WS_POPUP, 0, 0, Width, Height, nullptr, nullptr,
                             cls.hInstance, app.get());
    CHECK(w);
    a.view.online = true;
    auto draw = [&] {
        HDC dc = GetDC(w);
        a.Paint(dc);
        ReleaseDC(w, dc);
    };
    draw();
    auto click = [&](int x, int y) {
        SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(w, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    auto key = [&](int k) {
        SendMessageW(w, WM_KEYDOWN, k, 0);
        SendMessageW(w, WM_KEYUP, k, 0);
    };
    a.OpenFiles({});
    CHECK(!a.s.HasFont() && !a.s.HasSong() && !a.task.valid());
    CHECK(a.view.Hit(180, 408) == FontFile && a.view.Hit(669, 409) == Song);
    CHECK(a.view.Hit(620, 584) == None && !a.view.hit.count(Save));
    a.SaveFile();
    CHECK(!a.output);
    a.view.notice.clear();
    paint(a.view, L"welcome.png");
    Path song = L"fixtures/Afterglow.mid", font = L"fixtures/MiniKeys.sf2";
    auto waitLoad = [](App &x) {
        for (int i = 0; i < 3000 && x.task.valid(); i++) {
            Sleep(1);
            x.Tick();
        }
        return !x.task.valid() && x.s.HasFont() && !x.view.busy;
    };
    {
        auto other = std::make_unique<App>();
        other->view.online = true;
        other->OpenFiles({song});
        CHECK(other->s.HasSong() && !other->s.player.IsPlaying() && !other->s.HasFont());
        other->OpenFiles({font});
        CHECK(waitLoad(*other) && other->s.player.IsPlaying());
        other->s.player.Stop();
        other->LoadBank(font, {}, Path(L"fixtures/secondary.sf2"));
        CHECK(waitLoad(*other) && other->s.engine.HasSupplement());
        other->TogglePair();
        CHECK(waitLoad(*other) && !other->s.engine.HasSupplement());
        auto combined = std::make_unique<App>();
        combined->view.online = true;
        combined->OpenFiles({song, font});
        CHECK(waitLoad(*combined) && combined->s.player.IsPlaying());
    }
    a.OpenFiles({font});
    CHECK(waitLoad(a) && !a.s.HasSong() && !a.s.player.IsPlaying());
    a.SaveFile();
    CHECK(!a.output);
    a.OpenFiles({song});
    CHECK(a.s.player.IsPlaying() && !a.s.engine.HasSupplement());
    a.ActionFor(Stop);
    draw();
    click(50, 198);
    CHECK(a.s.player.IsPlaying());
    key(VK_SPACE);
    CHECK(a.s.player.IsPaused());
    click(590, 202);
    CHECK(a.s.player.Position() == 411084);
    click(150, 198);
    CHECK(a.s.player.repeat);
    click(100, 198);
    CHECK(!a.s.player.IsPlaying());
    click(876, 145);
    CHECK(a.s.engine.GetMasterVolume() == 50);
    click(130, 310);
    CHECK(a.s.channel == 1);
    click(100, 411);
    CHECK(a.s.muted == 2);
    click(133, 411);
    CHECK(a.s.solo == 1);
    click(910, 254);
    CHECK(!a.s.muted && a.s.solo == -1);
    click(118, 252);
    CHECK(a.s.Silence() == 65535u);
    click(221, 252);
    CHECK(a.s.Silence() == 0xffffffffu);
    click(910, 254);
    CHECK(!a.s.Silence());
    click(172, 251);
    CHECK(a.s.channel == 17);
    click(987, 313);
    CHECK(a.s.channel == 31);
    click(939, 412);
    CHECK(a.s.muted == 0x80000000u);
    click(965, 412);
    CHECK(a.s.solo == 31 && a.s.Silence() == (UINT64_MAX ^ (1ull << 31)));
    CHECK(a.view.Hit(600, 120) == Polyphony && a.s.meter.voiceLimit == 256);
    key(VK_F5);
    CHECK(a.s.meter.voiceLimit == 512);
    key(VK_F5);
    key(VK_F5);
    CHECK(a.s.meter.voiceLimit == 1024);
    a.SetVoices(DEFAULT_VOICES);
    key(VK_F3);
    CHECK(!a.s.efx);
    draw();
    click(323, 252);
    CHECK(a.s.efx);
    key(VK_F1);
    CHECK(a.s.channel == 15);
    key(VK_F2);
    CHECK(a.s.channel == 31);
    click(82, 251);
    click(910, 254);
    click(130, 310);
    CHECK(a.s.channel == 1 && a.s.solo == -1);
    click(511, 499);
    CHECK(a.picker.kind == Patch);
    for (auto c : Text(L"bass"))
        SendMessageW(w, WM_CHAR, c, 0);
    CHECK(a.picker.found.size() == 1);
    draw();
    key(VK_RETURN);
    CHECK(a.s.pins[1] == 2 && !a.picker.kind);
    SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(620, 584));
    a.Tick();
    CHECK(a.s.meter.count > 0 && a.s.meter.keys[60]);
    SendMessageW(w, WM_LBUTTONUP, 0, 0);
    a.Tick();
    CHECK(!a.s.meter.keys[60]);
    click(790, 490);
    CHECK(!a.s.reverb);
    a.Slots(804);
    CHECK(a.picker.items.size() == 128);
    draw();
    CLSID proPng = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
    a.frame->Save(L"patch-list.png", &proPng);
    for (auto c : Text(L"mild od"))
        SendMessageW(w, WM_CHAR, c, 0);
    CHECK(a.picker.found.size() == 1);
    key(VK_RETURN);
    a.s.Tick();
    CHECK(a.s.meter.program[0] == 27 && a.s.meter.bank[0] == 16);
    a.Slots(800);
    CHECK(a.picker.items.size() == 256);
    key(VK_ESCAPE);
    a.Slots(821);
    CHECK(a.picker.items.size() == 33);
    key(VK_ESCAPE);
    a.s.player.Stop();
    a.s.player.repeat = false;
    a.s.efx = a.s.reverb = true;
    a.s.Apply();
    a.s.xgMode = XgMode::Force;
    a.s.engine.SetXg(a.s.xgMode);
    a.view.Tick();
    draw();
    key(VK_F7);
    a.ActionFor(Channels + 15);
    a.ActionFor(Solos + 15);
    CHECK(a.s.solo == 63 && a.s.Silence() == (UINT64_MAX >> 1));
    a.ActionFor(MuteD);
    CHECK(a.s.solo < 0 && a.s.groupMute == (0xffffull << 48));
    a.ActionFor(Unmute);
    key(VK_F6);
    CHECK(a.s.channel == 47);
    a.ActionFor(GroupA);
    a.ActionFor(Channels);
    CHECK(a.s.meter.xg && a.view.hit.count(GroupD));
    a.view.notice.clear();
    a.view.hover = 0;
    a.view.focus = 0;
    draw();
    a.frame->Save(L"xg.png", &proPng);
    a.CloseFiles();
    draw();
    CHECK(!a.s.HasFont() && !a.s.HasSong() && a.s.Silence() == 0 && !a.s.player.IsPlaying());
    CHECK(a.view.Hit(180, 408) == FontFile && !a.view.hit.count(Patch));
    CHECK(DestroyWindow(w));
    puts("Window control checks OK");
    return 0;
}
int checks(int argc, wchar_t **argv) {
    CHECK(windowChecks() == 0);
    TestSession s;
    CHECK(s.engine.FontCount() == 6 && s.player.Duration() == 822168);
    if (argc > 1) {
        auto bank = readFont(argv[1]);
        s.SetBank(std::move(bank), argv[1]);
    }
    View v(s);
    v.online = true;
    paint(v, L"ready.png");
    CHECK(v.Hit(45, 198) == Play && v.Hit(40, 415) == Mutes && v.Hit(24, 580) == Keys + 24);
    s.Toggle();
    int16_t buf[2048]{};
    for (int i = 0; i < 102; i++) {
        s.player.Render(buf, 1024);
        v.Tick();
    }
    CHECK(s.player.IsPlaying() && v.s.meter.count > 0 && v.s.meter.count <= v.s.meter.voiceLimit);
    paint(v, L"playing.png");
    s.Toggle();
    auto old = s.player.Position();
    s.player.Render(buf, 1024);
    CHECK(s.player.IsPaused() && s.player.Position() == old &&
          std::all_of(buf, buf + 2048, [](int16_t a) { return !a; }));
    s.player.Seek(400000);
    CHECK(s.player.Position() == 400000 && s.player.IsPaused());
    s.Toggle();
    s.player.Render(buf, 1024);
    CHECK(s.player.Position() == 401024);
    s.player.repeat = true;
    s.player.Seek(822000);
    s.player.Render(buf, 1024);
    CHECK(s.player.Position() == 856);
    s.player.Stop();
    int piano = 0;
    for (int i = 0; i < s.engine.FontCount(); i++) {
        MS64_Preset preset{};
        if (s.engine.FontInfo(i, preset) && !preset.bank && !preset.program) {
            piano = i;
            break;
        }
    }
    s.Pin(piano);
    s.engine.Preview(0, 60, 110);
    s.player.Render(buf, 1024);
    v.Tick();
    CHECK(s.meter.keys[60] && s.meter.lr[0]);
    s.muted = 1;
    s.reverb = false;
    s.Apply();
    s.player.Render(buf, 1024);
    CHECK(std::all_of(buf, buf + 2048, [](int16_t a) { return !a; }));
    s.solo = 0;
    s.Apply();
    s.player.Render(buf, 1024);
    CHECK(std::any_of(buf, buf + 2048, [](int16_t a) { return a != 0; }));
    s.player.Stop();
    s.solo = -1;
    s.muted = 0;
    s.reverb = true;
    s.Apply();
    s.Pin(-1);
    auto name = L"test-studio-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(GetTickCount64()) + L".wav";
    CHECK(!fs::exists(name));
    Exporter out;
    out.Start(s, name);
    out.worker.join();
    CHECK(out.state == 1 && fs::file_size(name) == 44 + 822168 * 4);
    CHECK(!out.player.Export(name));
    if (argc <= 2)
        fs::remove(name);
    if (argc > 2) {
        s.engine.SetMasterVolume(0);
        CHECK(s.audio.Start());
        s.Toggle();
        Sleep(500);
        auto played = s.audio.GetPlayedFrames();
        printf("Audio frames %llu underruns %llu error %u\n", played, s.audio.GetUnderruns(),
               s.audio.GetLastError());
        CHECK(played > 0 && s.player.Position() > 0 && !s.audio.GetLastError());
        s.audio.Stop();
        s.player.Stop();
        CHECK(s.engine.SetPolyphony(1024));
        CHECK(s.PolyDemo());
        CHECK(s.audio.Start());
        s.Toggle();
        Sleep(5350);
        s.Tick();
        printf("Poly audio peak %d, frames %llu, underruns %llu, error %u\n", s.meter.stats.peakVoices,
               s.audio.GetPlayedFrames(), s.audio.GetUnderruns(), s.audio.GetLastError());
        CHECK(s.meter.stats.peakVoices >= 128 && !s.meter.stats.steals && !s.audio.GetLastError());
        s.audio.Stop();
        s.player.Stop();
        CHECK(s.engine.SetPolyphony(DEFAULT_VOICES));
        CHECK(s.midi.Start(false));
        for (int n = 0; n < 80 && (!s.midi.PipeReady() || !s.midi.PipeReady(1)); n++)
            Sleep(10);
        CHECK(s.midi.PipeReady() && s.midi.PipeReady(1));
        HANDLE second = CreateFileW(L"\\\\.\\pipe\\MIDISYNTH64_STUDIO_MIDI_B", GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        CHECK(second != INVALID_HANDLE_VALUE);
        HANDLE pipe = CreateFileW(L"\\\\.\\pipe\\MIDISYNTH64_STUDIO_MIDI", GENERIC_WRITE, 0, nullptr,
                                  OPEN_EXISTING, 0, nullptr);
        CHECK(pipe != INVALID_HANDLE_VALUE);
        uint8_t bytes[] = {0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x1a, 0x15, 2, 15, 0xf7, 0x9a, 36, 110};
        DWORD written = 0;
        CHECK(WriteFile(pipe, bytes, 6, &written, nullptr));
        Sleep(20);
        CHECK(WriteFile(pipe, bytes + 6, sizeof(bytes) - 6, &written, nullptr));
        Sleep(100);
        s.Tick();
        CHECK(s.meter.drums[10] == 2 && s.meter.stats.accepted == 1 && s.engine.GetActiveVoiceCount() > 0);
        uint8_t bnotes[] = {0xbf, 7, 55, 0x9f, 60, 100};
        CHECK(WriteFile(second, bnotes, sizeof(bnotes), &written, nullptr));
        Sleep(60);
        s.Tick();
        CHECK(s.meter.levels[31] == 55 && s.meter.levels[15] == 100 && s.meter.active[1]);
        CloseHandle(pipe);
        Sleep(70);
        s.Tick();
        CHECK(!s.meter.active[0] && s.meter.active[1]);
        CloseHandle(second);
        Sleep(100);
        CHECK(!s.engine.GetActiveVoiceCount());
        s.midi.Stop();
    }
    s.engine.SetMasterVolume(100);
    s.player.repeat = false;
    CHECK(s.GsDemo());
    s.Toggle();
    s.channel = 10;
    for (int n = 0; n < 72; n++) {
        s.player.Render(buf, 1024);
        v.Tick();
    }
    CHECK(v.s.meter.drums[10] == 2 && v.s.meter.gs && v.s.meter.stats.accepted == 13);
    paint(v, L"gs.png");
    if (argc > 3) {
        CHECK(s.player.LoadFile(argv[3]));
        s.Apply();
        s.Toggle();
        s.player.Seek(18 * SAMPLE_RATE);
        for (int i = 0; i < 36; ++i) {
            s.player.Render(buf, 1024);
            v.Tick();
        }
        CHECK(s.meter.gs && s.meter.stats.accepted > 0 && !s.meter.stats.skipped);
        s.channel = 0;
        v.Tick();
        for (int j = 0; j < Parts; j++)
            if (s.meter.preset[j] >= s.engine.PrimaryCount()) {
                s.channel = j;
                break;
            }
        v.Tick();
        paint(v, L"poly.png");
        s.player.Stop();
        s.channel = 0;
        CHECK(s.PolyDemo());
        CHECK(s.engine.SetPolyphony(1024));
        s.Toggle();
        for (int j = 0; j < 206; ++j) {
            s.player.Render(buf, 1024);
            v.Tick();
        }
        CHECK(s.meter.count > 64);
        paint(v, L"pedal.png");
        s.channel = 16;
        v.Tick();
        paint(v, L"sc88-b.png");
    }
    puts("Studio checks OK");
    return 0;
}
int wmain(int argc, wchar_t **argv) {
    GdiplusStartupInput input;
    ULONG_PTR token;
    GdiplusStartup(&token, &input, nullptr);
    int rc = checks(argc, argv);
    GdiplusShutdown(token);
    return rc;
}
