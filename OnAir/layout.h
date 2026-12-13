#pragma once
#include "app.h"
void App::draw(Graphics &canvas) {
    hits.clear();
    layout();
    canvas.Clear(Color(bg));
    canvas.ScaleTransform(scale, scale);
    Draw d(canvas, hits, hot);
    bool fm = job.fm, run = s.running && !scanning;
    bool file = run && !job.path.empty();
    auto now = GetTickCount64();
    float x = W - 340, y = 100, rw = 312, bottom = H - 116;
    well = full ? Box{0, 0, W, H} : Box{28, y, x - 48, bottom - y - 83};
    float cx = well.cx(), cy = well.cy(), ww = well.w;
    if (!full) {
        d.mark(29, 22);
        d.txt({76, 16, 147, 45}, L"OnAir", 27, white, true, 0, L"Segoe UI");
        d.box({W / 2 - 136, 17, 272, 46}, 0xff22252c, 14);
        for (int k = 0; k < 2; k++) {
            Box b{W / 2 - 132 + 132 * k, 21, 132, 38};
            bool on = fm == bool(k), hover = d.hit(b, k ? Radio : TV);
            if (on || hover)
                d.box(b, on ? 0xff40444d : rail, 11);
            d.icon(b.x + 24, 40, k ? L"\uec4a" : L"\ue7f4", 17, on ? accent : muted);
            d.mid({b.x + 30, b.y, 94, 38}, k ? L"FM 라디오" : L"DMB TV", 15, on ? white : muted, true);
        }
        d.key({W - 248, 20, 40, 40}, Open, L"\ue8b7", 19, muted);
        d.txt({W - 205, 19, 124, 42}, job.cfg.tcp ? L"RTL-TCP" : fmt(L"USB  ·  RTL-SDR  %d", job.cfg.index),
              14, muted, false, 2, L"Segoe UI");
        d.key({W - 68, 20, 40, 40}, Config, L"\ue713", 20);
        d.line(0, 79, W, 79, rail);
    }
    if (!fm && s.image && run)
        d.picture(well, s.image, widescreen);
    else {
        d.box(well, black, full ? 0 : 17, full ? 0 : 0xff262a31);
        auto save = canvas.Save();
        canvas.SetClip(RectF(well.x + 4, well.y + 5, ww - 8, well.h - 10));
        if (fm && !scanning) {
            float top = cy - 110;
            bool stereo = run && s.stereo;
            d.mid({well.x, top - 13, ww, 27},
                  run ? (stereo ? L"FM    /    STEREO" : L"FM    /    MONO") : L"FM    /    RADIO", 15,
                  accent, true);
            d.txt({well.x, top + 4, ww, 102}, file ? wstring(L"WAV") : fmt(L"%.1f", job.dial / 10.), 82,
                  white, true, 1, L"Segoe UI");
            if (!file)
                d.txt({cx + 120, top + 55, 70, 43}, L"MHz", 18, muted, false, 0, L"Segoe UI");
            for (int i = 0; i < 96; i++) {
                float px = cx + (i - 47.5f) * (ww - 104) / 96;
                float h = run ? 1 + s.trace[i] * 18 : 1.3f;
                d.line(px, top + 121 - h, px, top + 121 + h, run ? 0xffb86946 : 0xff4e4140, 2.2f);
            }
            tuner = {well.x + 30, top + 142, ww - 60, 72};
            if (!file)
                d.hit(tuner, Tune);
            for (int i = -60; i <= 60; i++) {
                if (file)
                    break;
                int dial = job.dial + i;
                float px = cx + 16 * i;
                if (dial < 875 || dial > 1080 || abs(px - cx) > ww / 2 - 35)
                    continue;
                int l = dial % 10 == 0 ? 26 : dial % 5 == 0 ? 18 : 9;
                d.line(px, top + 151, px, top + 151 + l, dial % 5 ? 0xff4b4f59 : muted, 1.5f);
                if (dial % 10 == 0)
                    d.mid({px - 26, top + 180, 52, 25}, to_wstring(dial / 10), 13, muted, true);
            }
            if (file)
                d.mid({well.x, top + 155, ww, 30}, L"녹음 파일 재생 중", 15, muted);
            else {
                d.line(cx, top + 144, cx, top + 179, accent, 3.5f);
                d.circle(cx, top + 143, 4, accent);
                d.key({cx - 220, top + 43, 42, 42}, Down, L"\ue76b");
                d.key({cx + 178, top + 43, 42, 42}, Up, L"\ue76c");
            }
        } else {
            float gy = cy - 47;
            for (int i = 0; i < 7; i++)
                d.circle(cx, gy, 42 + 24 * i, 0xff211c1c - (i * 0x020101), true);
            d.circle(cx, gy, 43, 0xff34231f);
            d.circle(cx, gy, 43, 0xff593829, true);
            if (scanning || run) {
                Pen pen(accent, 3);
                canvas.DrawArc(&pen, cx - 43, gy - 43, 86.f, 86.f, float((now / 4) % 360), 95.f);
                if (scanning)
                    d.mid({cx - 39, gy - 20, 78, 40}, to_wstring(s.progress) + L"%", 19, accent, true);
                else
                    d.bars(cx - 9, gy - 8, s.quality);
            } else {
                d.box({cx - 20, gy - 15, 40, 26}, 0xff34231f, 5, accent);
                d.line(cx - 9, gy + 17, cx + 9, gy + 17, accent, 2.5f);
                for (int i = -2; i <= 2; i++) {
                    float h = 4 + ((i + 2) * 7 % 5) * 2;
                    d.line(cx + 6 * i, gy - 2 - h / 2, cx + 6 * i, gy - 2 + h / 2, accent, 2.5f);
                }
            }
            wstring title = scanning     ? L"방송 채널 검색 중"
                            : run        ? s.message
                            : tv.empty() ? L"시청할 채널을 찾아보세요"
                                         : tv[sel].name;
            d.mid({well.x + 20, cy + 5, ww - 40, 42}, title, 23, white, true);
            if (scanning || run) {
                d.mid({well.x + 12, cy + 52, ww - 24, 28},
                      scanning ? s.message
                               : (s.audio ? L"오디오 재생 중" : L"안테나의 위치와 방향을 확인하세요"),
                      15, muted);
            } else {
                d.button({cx - 88, cy + 61, 176, 45}, tv.empty() ? Scan : Play,
                         tv.empty() ? L"채널 자동 검색" : L"시청 시작", true);
            }
        }
        canvas.Restore(save);
    }
    if (!full) {
        float row = bottom - 73;
        wstring title = fm           ? fmt(L"FM  %.1f MHz", job.dial / 10.)
                        : tv.empty() ? L"지상파 DMB"
                                     : tv[sel].name;
        wstring detail =
            fm           ? L"87.5 – 108.0 MHz   /   0.1 MHz 단위"
            : tv.empty() ? L"안테나를 연결하고 자동 검색을 시작하세요"
                         : blockName(tv[sel].block) + fmt(L"   /   %.3f MHz", freq(tv[sel].block) / 1e6);
        if (file) {
            title = filesystem::path(job.path).filename().wstring();
            detail = fm ? L"FM 녹음" : L"DMB 녹화";
        }
        if (run && s.rate)
            detail += fmt(L"   /   %g kHz", s.rate / 1000.);
        d.txt({32, row + 6, ww - 135, 32}, title, 21, white, true);
        d.txt({32, row + 39, ww - 114, 26}, detail, 14, muted);
        if (fm && !file)
            d.star({x - 171, row + 16, 40, 40}, Save, stars.count(job.dial));
        if (!file) {
            bool rec = engine.record;
            Box rb{x - 119, row + 16, 99, 40};
            bool h = d.hit(rb, Rec);
            d.box(rb, h ? 0xff39383d : panel, 11);
            d.circle(rb.x + 21, rb.cy(), 5, run ? 0xfffe6964 : faint);
            d.mid({rb.x + 30, rb.y, 62, 40},
                  rec  ? L"종료"
                  : fm ? L"녹음"
                       : L"녹화",
                  14,
                  rec   ? 0xffff8b82
                  : run ? white
                        : muted,
                  true);
        }
        d.box({x, y, rw, bottom - y}, panel, 17, 0xff282c34);
        d.txt({x + 20, y + 14, 130, 34}, fm ? L"라디오 채널" : L"방송 채널", 18, white, true);
        d.txt({x + 160, y + 14, 130, 34}, fmt(L"%d개", int(rows.size())), 14, muted, false, 2);
        for (int i = 0; i < 2; i++) {
            Box b{x + 17 + 141 * i, y + 58, 137, 34};
            bool on = favOnly == bool(i);
            if (d.hit(b, i ? Favorites : All) || on)
                d.box(b, on ? 0xff32363f : rail, 9);
            d.mid(b, i ? L"즐겨찾기" : L"전체", 14, on ? white : muted, on);
        }
        listarea = {x + 10, y + 103, rw - 20, bottom - y - 183};
        float step = min(58.f, listarea.h / visible);
        if (rows.empty()) {
            float c = listarea.cy();
            d.icon(x + rw / 2, c - 28, favOnly ? L"\ue734" : L"\ue8fd", 28, faint);
            d.mid({x, c - 6, rw, 28},
                  favOnly    ? L"즐겨찾기가 없습니다"
                  : scanning ? L"주파수를 확인하고 있습니다"
                             : L"저장된 채널이 없습니다",
                  15, muted, true);
            if (!scanning)
                d.mid({x, c + 21, rw, 24},
                      favOnly ? L"채널 옆 별을 눌러 추가하세요" : L"검색한 채널이 여기에 표시됩니다", 13,
                      faint);
        } else {
            for (int j = 0; j < visible && j + scroll < rows.size(); j++) {
                int i = rows[j + scroll];
                bool on = selected(i) && !file;
                Box b{x + 12, listarea.y + j * step, rw - 24, step - 4};
                bool hover = d.hit(b, Channel + i);
                if (on || hover)
                    d.box(b, on ? 0xff3c2b27 : rail, 10);
                if (on)
                    d.box({b.x, b.y + 12, 3, 30}, accent, 1.5f);
                if (on && run)
                    d.bars(b.x + 16, b.cy() - 7, s.quality);
                else
                    d.mid({b.x + 6, b.y, 40, b.h},
                          fm ? fmt(L"%02d", j + scroll + 1) : blockName(tv[i].block), 13,
                          on ? accent : faint, true);
                d.txt({b.x + 52, b.y, b.w - 104, b.h}, fm ? fmt(L"%.1f MHz", radio[i] / 10.) : tv[i].name,
                      16, on ? amber : white, true);
                d.star({b.x + b.w - 45, b.cy() - 20, 40, 40}, Star + i, stars.count(key(i)));
            }
            if (rows.size() > visible) {
                d.hit({x + rw - 14, listarea.y, 14, listarea.h}, Area);
                float h = listarea.h * visible / rows.size();
                d.box({x + rw - 7, listarea.y + scroll * listarea.h / rows.size(), 4, h},
                      hot == Area ? muted : 0xff666b75, 1.5f);
            }
        }
        if (scanning)
            d.box({x + 18, bottom - 73, (rw - 36) * s.progress / 100, 3}, accent, 1.5f);
        d.button({x + 17, bottom - 60, rw - 34, 43}, Scan, scanning ? L"검색 중지" : L"채널 자동 검색");
    }
    if (full && now > hideAt && run && now >= until)
        return;
    float base = H - 88, mid = base + 44;
    d.box({0, base, W, 88}, full ? 0xdf14161a : 0xff171a1f);
    d.line(0, base, W, base, rail);
    d.bars(30, mid - 8, run ? s.quality : 0);
    d.txt({60, mid - 28, W / 2 - 184, 28}, s.message, 14, white, true);
    wstring status = run ? (fm ? (s.stereo ? L"스테레오" : L"모노") : fmt(L"FIC %d%%", s.quality))
                         : (job.cfg.tcp ? L"RTL-TCP" : L"USB");
    if (file)
        status = L"로컬 파일";
    else if (engine.record)
        status += L"   /   REC";
    else if (!scanning)
        status += fm ? L"   /   FM" : L"   /   DMB";
    if (hot == Open)
        status = L"녹화 · 녹음 열기  (O)";
    if (hot == Config)
        status = L"수신 설정";
    d.txt({60, mid, W / 2 - 184, 24}, status, 13, muted);
    d.key({W / 2 - 98, mid - 21, 42, 42}, Prev, L"\ue892");
    d.key({W / 2 + 56, mid - 21, 42, 42}, Next, L"\ue893");
    bool hover = d.hit({W / 2 - 29, mid - 29, 58, 58}, Play);
    d.circle(W / 2, mid, 28, hover ? amber : accent);
    if (s.running || scanning)
        d.box({W / 2 - 8, mid - 8, 16, 16}, ink, 3);
    else {
        PointF pts[] = {{W / 2 - 6, mid - 10}, {W / 2 + 10, mid}, {W / 2 - 6, mid + 10}};
        SolidBrush brush(ink);
        canvas.FillPolygon(&brush, pts, 3);
    }
    d.key({W - 267, mid - 20, 40, 40}, Mute, mutedSound || !vol ? L"\ue74f" : L"\ue767");
    volumeBox = {W - 219, mid - 16, 105, 32};
    d.hit(volumeBox, Volume);
    int value = mutedSound ? 0 : vol;
    d.box({volumeBox.x, mid - 2, 105, 4}, 0xff454953, 2);
    float len = value * 1.05f;
    d.box({volumeBox.x, mid - 2, len, 4}, accent, 2);
    d.circle(volumeBox.x + len, mid, hot == Volume ? 7 : 5.5f, white);
    d.mid({W - 109, mid - 15, 40, 30}, to_wstring(value), 13, muted);
    d.key({W - 65, mid - 20, 40, 40}, Full, full ? L"\ue73f" : L"\ue740");
    if (now < until) {
        Box b{W / 2 - 201, H - 157, 402, 44};
        d.box(b, 0xff373b44, 12);
        d.mid(b, toast, 14, white, true);
    }
}
