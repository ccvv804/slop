#pragma once
#include "panel.h"
#include <cwctype>
namespace UI {
inline Text lower(Text t) {
    for (auto &c : t)
        c = std::towlower(c);
    return t;
}
struct Picker {
    int kind = 0, top = 0, index = 0;
    Text query, caption;
    std::vector<Text> items;
    std::vector<int> found;
    static constexpr int Rows = 11;
    void Filter() {
        found.clear();
        top = index = 0;
        auto search = lower(query);
        for (int i = 0; i < int(items.size()); i++)
            if (lower(items[i]).find(search) != Text::npos)
                found.push_back(i);
    }
    void Select(int row) {
        index = std::clamp(row, 0, std::max(0, int(found.size()) - 1));
        top = std::clamp(top, index - Rows + 1, index);
    }
    void Show(int action, int chosen) {
        kind = action;
        query.clear();
        Filter();
        Select(chosen);
    }
    void Draw(Graphics &g, View &view) {
        Canvas c(g, view);
        SolidBrush shade(Color(175, 3, 7, 12));
        g.FillRectangle(&shade, 0, 0, Width, Height);
        c.rect({209, 53, 606, 536}, panel, 12, dim);
        c.label({235, 68, 464, 30},
                kind >= 800 ? caption : L"PART " + partName(view.s.channel) + L"   /   악기 선택", 18, ink, 0,
                StrongFace);
        c.label({742, 66, 53, 34}, L"Esc", 14, soft, 1, Canvas::Digits);
        c.rect({232, 109, 559, 38}, field, 6, mint);
        c.label({243, 109, 28, 38}, L"\uE721", 16, mint, 1, Canvas::Symbol);
        c.label({275, 109, 505, 38}, query.empty() ? L"이름 또는 번호 입력" : query + L"│", 14,
                query.empty() ? dim : ink);
        for (int n = 0; n < Rows && top + n < int(found.size()); n++) {
            int row = top + n, y = 158 + 35 * n;
            if (row == index)
                c.rect({232, y, 555, 34}, active, 4);
            c.label({243, y, 533, 34}, items[found[row]], 14, row == index ? mint : ink, 0,
                    row == index ? Canvas::Strong : Canvas::Normal);
        }
        if (found.empty())
            c.label({235, 156, 544, 70}, L"일치하는 항목이 없습니다", 14, soft, 1);
        if (found.size() > Rows) {
            int h = Rows * 385 / int(found.size());
            c.rect({791, 158 + (385 - std::max(12, h)) * top / int(found.size() - Rows), 4, std::max(12, h)},
                   dim, 2);
        }
        c.label({232, 544, 540, 33},
                std::to_wstring(found.size()) + L"개      ↑ ↓ 이동      Enter 선택      Esc 닫기", 12, soft);
    }
    static constexpr auto StrongFace = Canvas::Strong;
};
} // namespace UI
