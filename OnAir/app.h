#pragma once
#include "paint.h"
#include <set>
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <windowsx.h>
constexpr int gains[] = {-1, 0, 58, 90, 140, 179, 197, 250, 300, 360, 420, 490};
struct App {
    HWND hwnd{};
    wstring root;
    Engine engine;
    Job job;
    Snapshot s;
    int vol = 35, sel = 0, scroll = 0, hot = 0, visible = 6, drag = 0;
    float W = 1120, H = 704, scale = 1, mx = 0, my = 0;
    bool favOnly = false, full = false, mutedSound = false, scanning = false, ready = false;
    bool widescreen = true;
    vector<Station> tv;
    vector<int> radio, rows;
    set<uint64_t> stars;
    vector<Hit> hits;
    Box volumeBox{}, well{}, tuner{}, listarea{};
    wstring toast;
    ULONGLONG until = 0, hideAt = 0;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    App(wstring path) : root(path), engine(root) {
        load();
        engine.volume = vol;
    }
    uint64_t key(int i) const {
        if (job.fm)
            return radio[i];
        return (uint64_t(tv[i].block + 1) << 32) | tv[i].id;
    }
    bool selected(int i) const { return job.fm ? radio[i] == job.dial : i == sel; }
    void note(wstring msg) {
        toast = msg;
        until = GetTickCount64() + 2600;
    }
    void save() {
        auto file = root + L"OnAir.ini";
        ofstream out(filesystem::path(file + L".tmp"), ios::binary | ios::trunc);
        auto &c = job.cfg;
        string ip(c.host.begin(), c.host.end());
        out << "OnAir1 " << vol << " " << job.fm << " " << job.dial << " " << sel << " "
            << engine.delay.load() << " " << engine.stereo.load() << "\n";
        out << c.tcp << " " << c.index << " " << ip << " " << c.port << " " << c.gain << "\n";
        for (auto &t : tv) {
            char str[256]{};
            WideCharToMultiByte(CP_UTF8, 0, t.name.c_str(), -1, str, sizeof str, nullptr, nullptr);
            out << "T " << t.block << " " << t.id << " " << str << "\n";
        }
        for (auto k : radio)
            out << "R " << k << "\n";
        for (auto k : stars)
            out << "S " << k << "\n";
        out << "A " << (widescreen ? 1 : 0) << "\n";
        out.close();
        if (!out || !MoveFileExW((file + L".tmp").c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING))
            note(L"설정 저장 실패 · 폴더 쓰기 권한을 확인하세요");
    }
    void load() {
        ifstream in(filesystem::path(root + L"OnAir.ini"), ios::binary);
        string version, ip;
        int delay = 0;
        bool stereo = true;
        Job j;
        auto &c = j.cfg;
        if (!(in >> version) || version != "OnAir1")
            return;
        int v = 35, index = 0;
        if (!(in >> v >> j.fm >> j.dial >> index >> delay >> stereo >> c.tcp >> c.index >> setw(24) >> ip >>
              c.port >> c.gain))
            return;
        if (c.index < 0 || c.index > 99 || c.port < 1 || c.port > 65535 || j.dial < 875 || j.dial > 1080)
            return;
        c.host = wstring(ip.begin(), ip.end());
        job = j;
        vol = clamp(v, 0, 100);
        engine.delay = clamp(delay, -1000, 1000);
        engine.stereo = stereo;
        char kind;
        for (int i = 0; i < 1500 && in >> kind; i++) {
            if (kind == 'T') {
                Station t;
                char name[128]{};
                if (!(in >> t.block >> t.id) || t.block < 0 || t.block > 20)
                    break;
                in.get();
                in.getline(name, 128);
                t.name = wide(name, strlen(name));
                tv.push_back(t);
            } else if (kind == 'R') {
                int k;
                if (!(in >> k) || k < 875 || k > 1080)
                    break;
                radio.push_back(k);
            } else if (kind == 'S') {
                uint64_t x;
                if (!(in >> x))
                    break;
                stars.insert(x);
            } else if (kind == 'A') {
                int mode;
                if (in >> mode)
                    widescreen = mode != 0;
            } else
                break;
        }
        sel = clamp(index, 0, max(0, int(tv.size()) - 1));
    }
    void layout() {
        rows.clear();
        for (int i = 0; i < (job.fm ? radio.size() : tv.size()); i++)
            if (!favOnly || stars.count(key(i)))
                rows.push_back(i);
        visible = max(1, int((H - 399) / 50));
        scroll = clamp(scroll, 0, max(0, int(rows.size()) - visible));
    }
    void reveal() {
        layout();
        for (int i = 0; i < rows.size(); i++)
            if (selected(rows[i])) {
                scroll = clamp(scroll, i - visible + 1, i);
                break;
            }
    }
    void update() {
        auto v = engine.snapshot();
        if (scanning) {
            if (!v.tv.empty() && !job.fm)
                tv = v.tv;
            if (!v.radio.empty() && job.fm) {
                radio = v.radio;
                for (uint64_t f : stars)
                    if (f >= 875 && f <= 1080 && ranges::find(radio, int(f)) == radio.end())
                        radio.push_back(int(f));
                sort(radio.begin(), radio.end());
            }
            if (!v.running && ready) {
                scanning = false;
                job.scan = false;
                sel = 0;
                scroll = 0;
                if (job.fm && !radio.empty() && ranges::find(radio, job.dial) == radio.end())
                    job.dial = radio[0];
                save();
            }
            if (v.scanning)
                ready = true;
        }
        s = std::move(v);
    }
    void stop() {
        engine.stop();
        scanning = job.scan = ready = false;
        s = engine.snapshot();
    }
    void play(bool scan = false) {
        job.path.clear();
        if (!job.fm && tv.empty())
            scan = true;
        if (!job.fm && !scan)
            job.station = tv[sel];
        if (scan) {
            favOnly = false;
            scroll = 0;
            sel = 0;
        }
        job.scan = scanning = scan;
        ready = scan;
        engine.start(job);
        s = {};
        s.running = true;
        s.scanning = scan;
        s.message = L"수신기 연결 중";
    }
    void tune(int k) {
        job.dial = clamp(k, 875, 1080);
        reveal();
        play();
    }
    void jump(int dir) {
        layout();
        if (rows.empty()) {
            if (job.fm)
                tune(job.dial + dir);
            else if (!favOnly)
                play(true);
            return;
        }
        int j = dir > 0 ? -1 : 0;
        for (int i = 0; i < rows.size(); i++)
            if (selected(rows[i]))
                j = i;
        j = rows[(j + dir + int(rows.size())) % int(rows.size())];
        if (job.fm)
            tune(radio[j]);
        else {
            sel = j;
            reveal();
            play();
        }
    }
    void volume(int n) {
        vol = clamp(n, 0, 100);
        mutedSound = false;
        engine.volume = vol;
    }
    void fullscreen() {
        full = !full;
        hideAt = GetTickCount64() + 2200;
        if (full) {
            GetWindowPlacement(hwnd, &placement);
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
            auto r = mi.rcMonitor;
            SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
            SetWindowPlacement(hwnd, &placement);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
        }
    }
    static INT_PTR CALLBACK settings(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto a = (App *)GetWindowLongPtrW(h, DWLP_USER);
        if (msg == WM_INITDIALOG) {
            a = (App *)l;
            SetWindowLongPtrW(h, DWLP_USER, l);
            auto &c = a->job.cfg;
            for (auto str : {L"USB  ·  RTL-SDR", L"네트워크  ·  RTL-TCP"})
                SendDlgItemMessageW(h, 1001, CB_ADDSTRING, 0, (LPARAM)str);
            SendDlgItemMessageW(h, 1001, CB_SETCURSEL, c.tcp, 0);
            SetDlgItemInt(h, 1002, c.index, FALSE);
            SetDlgItemTextW(h, 1003, c.host.c_str());
            SetDlgItemInt(h, 1004, c.port, FALSE);
            for (int i = 0; i < size(gains); i++) {
                auto name = gains[i] < 0 ? wstring(L"자동") : fmt(L"%.1f dB", gains[i] / 10.);
                SendDlgItemMessageW(h, 1005, CB_ADDSTRING, 0, (LPARAM)name.c_str());
                if (c.gain == gains[i])
                    SendDlgItemMessageW(h, 1005, CB_SETCURSEL, i, 0);
            }
            SetDlgItemInt(h, 1006, a->engine.delay, TRUE);
            for (auto label : {L"16:9 늘리기", L"원본 비율 유지"})
                SendDlgItemMessageW(h, 1008, CB_ADDSTRING, 0, (LPARAM)label);
            SendDlgItemMessageW(h, 1008, CB_SETCURSEL, a->widescreen ? 0 : 1, 0);
            CheckDlgButton(h, 1007, a->engine.stereo ? BST_CHECKED : BST_UNCHECKED);
            SendMessageW(h, WM_COMMAND, 1001, 0);
            return TRUE;
        }
        if (msg == WM_COMMAND && a) {
            bool tcp = SendDlgItemMessageW(h, 1001, CB_GETCURSEL, 0, 0) == 1;
            if (LOWORD(w) == 1001) {
                for (int i = 1002; i <= 1004; i++)
                    EnableWindow(GetDlgItem(h, i), (i == 1002) != tcp);
                return TRUE;
            }
            if (LOWORD(w) == IDCANCEL) {
                EndDialog(h, 0);
                return TRUE;
            }
            if (LOWORD(w) == IDOK) {
                BOOL ok = FALSE;
                int d = GetDlgItemInt(h, 1006, &ok, TRUE);
                int index = GetDlgItemInt(h, 1002, nullptr, FALSE),
                    port = GetDlgItemInt(h, 1004, nullptr, FALSE);
                wchar_t ip[128] = {};
                GetDlgItemTextW(h, 1003, ip, 128);
                in_addr addr{};
                int g = SendDlgItemMessageW(h, 1005, CB_GETCURSEL, 0, 0);
                if (!ok || d > 1000 || d < -1000 || index < 0 || index > 99 || port < 1 || port > 65535 ||
                    InetPtonW(AF_INET, ip, &addr) != 1 || g < 0) {
                    MessageBoxW(h, L"장치 번호 0~99, IPv4, 포트 1~65535, 영상 보정 ±1000ms를 확인하세요.",
                                L"입력 확인", MB_OK);
                    return TRUE;
                }
                const auto &old = a->job.cfg;
                if (tcp != old.tcp || gains[g] != old.gain ||
                    (tcp ? (old.host != ip || port != old.port) : index != old.index))
                    a->stop();
                a->job.cfg = {gains[g], index, port, tcp, ip};
                a->widescreen = SendDlgItemMessageW(h, 1008, CB_GETCURSEL, 0, 0) != 1;
                a->engine.delay = d;
                a->engine.stereo = IsDlgButtonChecked(h, 1007) == BST_CHECKED;
                a->save();
                EndDialog(h, 1);
                return TRUE;
            }
        }
        return FALSE;
    }
    void open() {
        wchar_t path[32768] = {};
        OPENFILENAMEW of{};
        of.lStructSize = sizeof of;
        of.hwndOwner = hwnd;
        of.lpstrTitle = L"직접 저장한 OnAir 녹화·녹음 파일을 선택하세요";
        of.lpstrFilter = L"OnAir 녹화 및 녹음\0*.ts;*.wav\0\0";
        of.lpstrFile = path;
        of.nMaxFile = size(path);
        of.lpstrInitialDir = root.c_str();
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
        if (!GetOpenFileNameW(&of))
            return;
        auto filename = filesystem::path(path).filename().wstring();
        if (!filename.starts_with(L"OnAir_") ||
            (!filename.ends_with(L".wav") && !filename.ends_with(L".ts"))) {
            note(L"OnAir에서 직접 저장한 파일을 선택하세요");
            return;
        }
        stop();
        job.fm = filename.ends_with(L".wav");
        job.path = path;
        scroll = 0;
        s = {};
        s.running = true;
        s.message = L"파일 여는 중";
        engine.start(job);
    }
    void act(int id) {
        hot = 0;
        if (id >= Star) {
            int i = id - Star;
            if (i >= (job.fm ? radio.size() : tv.size()))
                return;
            auto k = key(i);
            if (!stars.erase(k))
                stars.insert(k);
            save();
            return;
        }
        if (id >= Channel) {
            int i = id - Channel;
            if (i >= (job.fm ? radio.size() : tv.size()))
                return;
            if (job.fm)
                tune(radio[i]);
            else {
                sel = i;
                play();
            }
            return;
        }
        switch (id) {
        case Radio:
        case TV:
            if (job.fm != (id == Radio)) {
                stop();
                job.fm = id == Radio;
                favOnly = false;
                scroll = 0;
                reveal();
            }
            break;
        case Config:
            DialogBoxParamW(nullptr, MAKEINTRESOURCEW(102), hwnd, settings, (LPARAM)this);
            break;
        case Open:
            open();
            break;
        case Play:
            if (s.running || scanning) {
                stop();
                job.path.clear();
            } else
                play();
            break;
        case Scan:
            if (scanning)
                stop();
            else
                play(true);
            break;
        case Prev:
        case Next:
            jump(id == Prev ? -1 : 1);
            break;
        case Down:
        case Up:
            tune(job.dial + (id == Up ? 1 : -1));
            break;
        case Volume:
            volume(lround(100 * (mx - volumeBox.x) / volumeBox.w));
            break;
        case Mute:
            if (vol == 0)
                volume(30);
            else {
                mutedSound = !mutedSound;
                engine.volume = mutedSound ? 0 : vol;
            }
            break;
        case Favorites:
        case All:
            favOnly = id == Favorites;
            scroll = 0;
            break;
        case Full:
            fullscreen();
            break;
        case Area:
            scroll = lround((my - listarea.y) * rows.size() / listarea.h - visible / 2.0);
            break;
        case Earlier:
        case Later:
            scroll += id == Earlier ? -1 : 1;
            break;
        case Save: {
            int d = job.dial;
            if (ranges::find(radio, d) == radio.end()) {
                radio.push_back(d);
                sort(radio.begin(), radio.end());
            }
            if (!stars.erase(d))
                stars.insert(d);
            reveal();
            save();
            break;
        }
        case Rec:
            if (scanning)
                note(L"채널 검색 중입니다");
            else if (!job.path.empty() && s.running)
                note(L"파일 재생 중에는 저장할 수 없습니다");
            else if (!s.running || scanning)
                note(L"방송을 먼저 재생해 주세요");
            else {
                engine.record = !engine.record;
                note(engine.record ? L"방송 저장 시작 · 실행 폴더" : L"저장을 종료했습니다");
            }
            break;
        case Tune:
            tune(job.dial + lround((mx - tuner.cx()) / 16));
            break;
        }
    }
    void draw(Graphics &canvas);
    int locate() {
        for (auto i = hits.rbegin(); i != hits.rend(); i++)
            if (i->b.has(mx, my))
                return i->id;
        return 0;
    }
};
