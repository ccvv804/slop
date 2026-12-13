#pragma once
#include "player.h"
using namespace Gdiplus;
constexpr unsigned bg = 0xff101216, panel = 0xff1a1d23, rail = 0xff292d35, white = 0xfff5f6f8,
                   muted = 0xffa5abb7, faint = 0xff838b99, accent = 0xffff8753, amber = 0xffffa471,
                   green = 0xff5cddad, ink = 0xff17171a, black = 0xff08090c;
struct Box {
    float x, y, w, h;
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    bool has(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
enum Action {
    None,
    TV,
    Radio,
    Config,
    Play,
    Prev,
    Next,
    Mute,
    Volume,
    Full,
    Scan,
    Save,
    Rec,
    Favorites,
    Tune,
    Down,
    Up,
    Area,
    Earlier,
    Later,
    All,
    Open,
    Channel = 100,
    Star = 2000
};
struct Hit {
    Box b;
    int id;
};
struct Draw {
    Graphics &g;
    vector<Hit> &hits;
    int hot;
    Draw(Graphics &canvas, vector<Hit> &targets, int hover) : g(canvas), hits(targets), hot(hover) {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    }
    bool hit(Box b, int id) {
        hits.push_back({b, id});
        return hot == id;
    }
    void box(Box b, unsigned c, float r = 0, unsigned edge = 0) {
        if (b.w <= 0 || b.h <= 0)
            return;
        SolidBrush br(c);
        if (!r) {
            g.FillRectangle(&br, b.x, b.y, b.w, b.h);
            return;
        }
        float d = min(2 * r, min(b.w, b.h));
        GraphicsPath p;
        p.AddArc(b.x, b.y, d, d, 180.f, 90.f);
        p.AddArc(b.x + b.w - d, b.y, d, d, 270.f, 90.f);
        p.AddArc(b.x + b.w - d, b.y + b.h - d, d, d, 0.f, 90.f);
        p.AddArc(b.x, b.y + b.h - d, d, d, 90.f, 90.f);
        p.CloseFigure();
        g.FillPath(&br, &p);
        if (edge) {
            Pen pen(edge);
            g.DrawPath(&pen, &p);
        }
    }
    void circle(float x, float y, float r, unsigned c, bool outline = false, float width = 1) {
        if (outline) {
            Pen p(c, width);
            g.DrawEllipse(&p, x - r, y - r, r * 2, r * 2);
        } else {
            SolidBrush br(c);
            g.FillEllipse(&br, x - r, y - r, r * 2, r * 2);
        }
    }
    void line(float x, float y, float X, float Y, unsigned c, float w = 1) {
        Pen p(c, w);
        p.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        g.DrawLine(&p, x, y, X, Y);
    }
    void txt(Box b, const wstring &s, float n, unsigned c = white, bool bold = false, int align = 0,
             const wchar_t *face = L"Malgun Gothic") {
        if (s.empty() || b.w <= 0)
            return;
        Font font(face, n, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        SolidBrush br(c);
        StringFormat fmt;
        fmt.SetAlignment((StringAlignment)align);
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(), -1, &font, RectF(b.x, b.y, b.w, b.h), &fmt, &br);
    }
    void mid(Box b, const wstring &s, float n, unsigned c = white, bool bold = false) {
        txt(b, s, n, c, bold, 1);
    }
    void icon(float x, float y, const wchar_t *s, float n, unsigned c) {
        txt({x - 22, y - 22, 44, 44}, s, n, c, false, 1, L"Segoe MDL2 Assets");
    }
    void mark(float x, float y) {
        box({x, y, 36, 36}, accent, 11);
        int h[] = {8, 18, 12, 23, 9};
        for (int i = 0; i < 5; i++)
            line(x + 8 + i * 5, y + 18 - h[i] * .5f, x + 8 + i * 5, y + 18 + h[i] * .5f, ink, 2.7f);
    }
    void key(Box b, int id, const wchar_t *glyph, float n = 19, unsigned c = white) {
        if (hit(b, id))
            box(b, 0xff32363f, 10);
        icon(b.cx(), b.cy(), glyph, n, c);
    }
    void star(Box b, int id, bool on) {
        bool hover = hit(b, id);
        icon(b.cx(), b.cy(), on ? L"\ue735" : L"\ue734", 18, on || hover ? accent : faint);
    }
    void button(Box b, int id, const wstring &label, bool primary = false) {
        bool h = hit(b, id);
        box(b, primary ? (h ? amber : accent) : (h ? 0xff373b45 : rail), 11);
        mid(b, label, 15, primary ? ink : white, true);
    }
    void bars(float x, float y, int level) {
        for (int i = 0; i < 4; i++)
            box({x + i * 5, y + 10 - i * 3.5f, 3, 5 + i * 3.5f}, level > i * 25 ? green : 0xff515762, 1.4f);
    }
    static Box videoRect(Box b, int sourceWidth, int sourceHeight, bool widescreen) {
        const float aspect = widescreen ? 16.f / 9.f : float(sourceWidth) / sourceHeight;
        const float w = min(b.w, b.h * aspect), h = w / aspect;
        return {b.cx() - w / 2, b.cy() - h / 2, w, h};
    }
    void picture(Box b, Picture p, bool widescreen) {
        box(b, 0xff000000, 12);
        const auto area = videoRect(b, p->w, p->h, widescreen);
        Bitmap bitmap(p->w, p->h, 4 * p->w, PixelFormat32bppRGB, (BYTE *)p->pixels.data());
        g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
        g.DrawImage(&bitmap, RectF(area.x, area.y, area.w, area.h));
    }
};
