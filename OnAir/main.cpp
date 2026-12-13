#include "layout.h"
LRESULT CALLBACK windowProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    auto a = (App *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        a = (App *)((CREATESTRUCTW *)l)->lpCreateParams;
        a->hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)a);
    }
    if (!a)
        return DefWindowProcW(h, msg, w, l);
    auto paint = [&] { InvalidateRect(h, nullptr, FALSE); };
    auto pos = [&] {
        a->mx = GET_X_LPARAM(l) / a->scale;
        a->my = GET_Y_LPARAM(l) / a->scale;
    };
    switch (msg) {
    case WM_CREATE:
        SetTimer(h, 1, 32, nullptr);
        return 0;
    case WM_GETMINMAXINFO: {
        auto p = (MINMAXINFO *)l;
        float k = GetDpiForWindow(h) / 96.f;
        p->ptMinTrackSize = {LONG(945 * k), LONG(607 * k)};
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = (RECT *)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
        return 0;
    }
    case WM_TIMER: {
        bool active = a->s.running || a->scanning;
        auto old = a->s.message;
        auto pic = a->s.image;
        a->update();
        if (!IsIconic(h) && (active || a->s.running || old != a->s.message || pic != a->s.image ||
                             a->full || GetTickCount64() < a->until + 100))
            paint();
        return 0;
    }
    case WM_SIZE:
        paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        int width = rc.right, height = rc.bottom;
        if (width && height) {
            auto buf = CreateCompatibleDC(dc);
            auto bm = CreateCompatibleBitmap(dc, width, height);
            auto old = SelectObject(buf, bm);
            a->scale = min({GetDpiForWindow(h) / 96.f, width / 908.f, height / 555.f});
            a->W = width / a->scale;
            a->H = height / a->scale;
            {
                Graphics g(buf);
                a->draw(g);
            }
            BitBlt(dc, 0, 0, width, height, buf, 0, 0, SRCCOPY);
            SelectObject(buf, old);
            DeleteObject(bm);
            DeleteDC(buf);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        pos();
        a->hideAt = GetTickCount64() + 2300;
        auto k = a->locate();
        if (a->drag) {
            a->act(a->drag);
            paint();
        }
        if (k != a->hot || a->full) {
            a->hot = k;
            paint();
        }
        TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, h, 0};
        TrackMouseEvent(&tm);
        SetCursor(LoadCursorW(nullptr, k ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        a->hot = 0;
        paint();
        return 0;
    case WM_LBUTTONDOWN: {
        pos();
        int id = a->locate();
        if (id == Volume || id == Area) {
            a->drag = id;
            SetCapture(h);
        }
        a->act(id);
        paint();
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (a->drag) {
            a->drag = 0;
            ReleaseCapture();
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        pos();
        if (a->well.has(a->mx, a->my) && !a->locate())
            a->fullscreen();
        return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 1 : -1;
        if (!a->full && a->listarea.has(a->mx, a->my))
            a->scroll -= d;
        else if (a->job.fm && a->well.has(a->mx, a->my))
            a->tune(a->job.dial + d);
        else
            a->volume(a->vol + 5 * d);
        paint();
        return 0;
    }
    case WM_KEYDOWN: {
        if (l & (1LL << 30) && w != VK_UP && w != VK_DOWN && w != VK_LEFT && w != VK_RIGHT)
            return 0;
        switch (w) {
        case VK_SPACE:
        case VK_RETURN:
            a->act(Play);
            break;
        case VK_LEFT:
        case VK_RIGHT:
            if (a->job.fm)
                a->act(w == VK_RIGHT ? Up : Down);
            else
                a->act(w == VK_RIGHT ? Next : Prev);
            break;
        case VK_UP:
        case VK_DOWN:
            a->volume(a->vol + (w == VK_UP ? 5 : -5));
            break;
        case 'O':
            a->act(Open);
            break;
        case 'M':
            a->act(Mute);
            break;
        case VK_F11:
        case 'F':
            a->fullscreen();
            break;
        case VK_ESCAPE:
            if (a->full)
                a->fullscreen();
            break;
        case '1':
            a->act(TV);
            break;
        case '2':
            a->act(Radio);
            break;
        case 'S':
            a->act(Scan);
            break;
        case 'R':
            a->act(Rec);
            break;
        }
        paint();
        return 0;
    }
    case WM_DESTROY:
        a->stop();
        a->save();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
int launch(HINSTANCE instance, int show) {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, size(path));
    App a(wstring(path).substr(0, wstring(path).find_last_of(L"\\") + 1));
    WNDCLASSW c{};
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = windowProc;
    c.hInstance = instance;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    c.lpszClassName = L"OnAirReceiver";
    RegisterClassW(&c);
    RECT r{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    float k = GetDpiForSystem() / 96.f;
    int width = min(int(1140 * k), int(r.right - r.left)),
        height = min(int(750 * k), int(r.bottom - r.top));
    HWND h = CreateWindowExW(0, c.lpszClassName, L"OnAir   ·   DMB TV  /  FM 라디오", WS_OVERLAPPEDWINDOW,
                             (r.right + r.left - width) / 2, (r.top + r.bottom - height) / 2, width, height,
                             nullptr, nullptr, instance, &a);
    if (!h)
        return 1;
    using DwmSet = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto lib = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (lib) {
        auto dwm = (DwmSet)GetProcAddress(lib, "DwmSetWindowAttribute");
        BOOL dark = TRUE;
        if (dwm)
            dwm(h, 20, &dark, 4);
        FreeLibrary(lib);
    }
    ShowWindow(h, show);
    UpdateWindow(h);
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    GdiplusStartupInput in;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &in, nullptr) != Ok)
        return 1;
    WSADATA ws{};
    WSAStartup(0x202, &ws);
    int ret = launch(instance, show);
    WSACleanup();
    GdiplusShutdown(token);
    return ret;
}
