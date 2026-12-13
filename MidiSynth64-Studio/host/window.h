#pragma once
#include "app.h"
using namespace UI;
static LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        app->w = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(app));
    }
    if (!app)
        return DefWindowProcW(w, msg, wp, lp);
    auto &a = *app;
    try {
        switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                a.width = LOWORD(lp);
                a.height = HIWORD(lp);
            }
            return 0;
        case WM_DPICHANGED: {
            auto r = reinterpret_cast<RECT *>(lp);
            SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_TIMER:
            if (!IsIconic(w) || a.task.valid() || a.output)
                a.Tick();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(w, &ps);
            a.Paint(dc);
            EndPaint(w, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_MOUSEMOVE: {
            auto x = GET_X_LPARAM(lp) * Width / std::max(1, a.width),
                 y = GET_Y_LPARAM(lp) * Height / std::max(1, a.height);
            a.Mouse(x, y, msg == WM_LBUTTONDOWN);
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            a.view.hover = 0;
            a.redraw();
            return 0;
        case WM_LBUTTONUP:
            a.EndDrag(true);
            return 0;
        case WM_CAPTURECHANGED:
            a.EndDrag(false);
            return 0;
        case WM_KILLFOCUS:
            a.BlankKeys();
            a.EndDrag(false);
            return 0;
        case WM_MOUSEWHEEL:
            a.redraw();
            if (a.picker.kind)
                a.picker.Select(a.picker.index + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -3 : 3));
            else if (a.view.hover == Volume)
                a.s.engine.SetMasterVolume(a.s.engine.GetMasterVolume() +
                                           (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 4 : -4));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && a.view.hover && !a.picker.kind) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_KEYDOWN:
        case WM_KEYUP:
            a.Key(int(wp), msg == WM_KEYUP, (lp & (1 << 30)) != 0);
            return 0;
        case WM_CHAR:
            if (a.picker.kind && wp >= 32 && a.picker.query.size() < 128) {
                a.picker.query += wchar_t(wp);
                a.picker.Filter();
                a.redraw();
            }
            return 0;
        case WM_DROPFILES: {
            auto drop = reinterpret_cast<HDROP>(wp);
            UINT n = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
            std::vector<Path> paths;
            for (UINT i = 0; i < n; ++i) {
                std::vector<wchar_t> name(DragQueryFileW(drop, i, nullptr, 0) + 1);
                if (DragQueryFileW(drop, i, name.data(), UINT(name.size())))
                    paths.emplace_back(name.data());
            }
            DragFinish(drop);
            a.picker.kind = 0;
            a.OpenFiles(paths);
            return 0;
        }
        case WM_CLOSE:
            if (a.output && MessageBoxW(w, L"WAV 저장을 취소하고 종료할까요?", L"MidiSynth64 Studio",
                                        MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 0;
            DestroyWindow(w);
            return 0;
        case WM_DESTROY:
            KillTimer(w, 1);
            a.s.midi.Stop();
            a.s.audio.Stop();
            a.w = nullptr;
            PostQuitMessage(0);
            return 0;
        }
    } catch (...) {
        error(w, L"작업을 완료할 수 없습니다. 파일과 사용 가능한 메모리를 확인하세요.");
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
