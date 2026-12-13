#include "window.h"
static int run(HINSTANCE instance, int show) {
    auto a = std::make_unique<App>();
    WNDCLASSW cls{};
    cls.lpfnWndProc = windowProc;
    cls.hInstance = instance;
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCE(1));
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = L"MidiSynth64Studio";
    if (!RegisterClassW(&cls))
        return 1;
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    UINT dpi = GetDpiForSystem();
    double scale = std::min(
        {dpi / 96., (area.right - area.left - 28.) / Width, (area.bottom - area.top - 70.) / Height});
    RECT rc{0, 0, int(Width * scale), int(Height * scale)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_ACCEPTFILES, dpi);
    int width = rc.right - rc.left, height = rc.bottom - rc.top;
    HWND w =
        CreateWindowExW(WS_EX_ACCEPTFILES, cls.lpszClassName, L"MidiSynth64 Studio  ·  SoundFont 2", style,
                        (area.right + area.left - width) / 2, (area.bottom + area.top - height) / 2, width,
                        height, nullptr, nullptr, instance, a.get());
    if (!w)
        return 2;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(w, 20, &dark, sizeof(dark));
    int count = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<Path> paths;
    for (int i = 1; i < count; i++)
        paths.emplace_back(argv[i]);
    if (argv)
        LocalFree(argv);
    a->view.online = a->s.audio.Start();
    a->s.midi.Start(true);
    SetTimer(w, 1, 33, nullptr);
    ShowWindow(w, show);
    UpdateWindow(w);
    a->OpenFiles(paths);
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return int(m.wParam);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;
    ULONG_PTR token{};
    if (GdiplusStartup(&token, &input, nullptr) != Ok)
        return 3;
    int result = 4;
    try {
        result = run(instance, show);
    } catch (...) {
        error(nullptr, L"Studio를 시작할 수 없습니다.");
    }
    GdiplusShutdown(token);
    return result;
}
