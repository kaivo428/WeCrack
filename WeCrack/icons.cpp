#include "icons.h"
#include <cmath>
#include <initializer_list>

namespace ui {
// Single 24-unit stroke grid for toolbar, file and status symbols.
void glyph(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color, float weight, float angle) {
    const float k = size / 24, stroke = k * weight;
    const float c = std::cos(angle), s = std::sin(angle);
    auto point = [&](float x, float y) {
        return ImVec2(center.x + k * ((x - 12) * c - (y - 12) * s),
                      center.y + k * ((y - 12) * c + (x - 12) * s));
    };
    auto path = [&](std::initializer_list<ImVec2> vertices, bool closed = false) {
        for (auto v : vertices)
            dl->PathLineTo(point(v.x, v.y));
        dl->PathStroke(color, closed ? ImDrawFlags_Closed : 0, stroke);
        if (!closed) {
            for (auto v : {*vertices.begin(), *(vertices.end() - 1)})
                dl->AddCircleFilled(point(v.x, v.y), stroke / 2, color, 8);
        }
    };
    auto ring = [&](float r) { dl->AddCircle(center, r * k, color, 32, stroke); };
    auto cross = [&](float d) {
        path({{12 - d, 12 - d}, {12 + d, 12 + d}});
        path({{12 - d, 12 + d}, {12 + d, 12 - d}});
    };
    auto tick = [&]() { path({{7.8f, 12}, {10.7f, 15}, {16.5f, 9}}); };
    switch (icon) {
    case Icon::Prompt:
        path({{4, 5}, {11, 12}, {4, 19}});
        path({{12.5f, 19}, {20, 19}});
        break;
    case Icon::Settings:
        for (int i = 0; i < 8; ++i) {
            for (int n = -2; n <= 2; ++n) {
                float a = (i * 45.f + n * 8.f) * 0.017453293f;
                float r = std::abs(n) > 1 ? 8.2f : 10.4f;
                dl->PathLineTo(point(12 + std::cos(a) * r, 12 + std::sin(a) * r));
            }
        }
        dl->PathStroke(color, ImDrawFlags_Closed, stroke);
        ring(3.35f);
        break;
    case Icon::Minus:
        path({{5, 12}, {19, 12}});
        break;
    case Icon::Close:
        cross(6.5f);
        break;
    case Icon::XCircle:
        ring(9.8f);
        cross(3.5f);
        break;
    case Icon::Folder:
        path({{2, 6},
              {3.5f, 4.5f},
              {9, 4.5f},
              {11.5f, 7},
              {20.5f, 7},
              {22, 8.5f},
              {22, 18},
              {20.5f, 19.5f},
              {3.5f, 19.5f},
              {2, 18}},
             true);
        break;
    case Icon::Copy:
        dl->AddRect(point(8, 8), point(21, 21), color, 2 * k, 0, stroke);
        path({{5, 16}, {4, 16}, {3, 15}, {3, 4}, {4, 3}, {15, 3}, {16, 4}, {16, 5}});
        break;
    case Icon::Install:
        path({{12, 3}, {12, 15}});
        path({{7, 10}, {12, 15}, {17, 10}});
        path({{3, 15}, {3, 19.5f}, {4.5f, 21}, {19.5f, 21}, {21, 19.5f}, {21, 15}});
        break;
    case Icon::Shield:
        path({{12, 2},
              {16, 4},
              {20.5f, 5.5f},
              {20.5f, 11},
              {19.7f, 15},
              {17.6f, 18.3f},
              {12, 22},
              {6.4f, 18.3f},
              {4.3f, 15},
              {3.5f, 11},
              {3.5f, 5.5f},
              {8, 4}},
             true);
        tick();
        break;
    case Icon::Trash:
        path({{3, 6}, {21, 6}});
        path({{9, 6}, {9, 3}, {15, 3}, {15, 6}});
        path({{5, 6}, {6, 20}, {7, 21}, {17, 21}, {18, 20}, {19, 6}});
        path({{10, 10}, {10, 17}});
        path({{14, 10}, {14, 17}});
        break;
    case Icon::Files:
        path({{2, 7}, {12, 2}, {22, 7}, {12, 12}}, true);
        path({{2, 12}, {12, 17}, {22, 12}});
        path({{2, 17}, {12, 22}, {22, 17}});
        break;
    case Icon::App:
        dl->AddRect(point(2, 3.5f), point(22, 20.5f), color, 2.4f * k, 0, stroke);
        path({{2, 9}, {22, 9}});
        path({{7, 4}, {7, 9}});
        break;
    case Icon::Package:
        path({{2.8f, 6.8f}, {12, 2}, {21.2f, 6.8f}, {21.2f, 17.2f}, {12, 22}, {2.8f, 17.2f}}, true);
        path({{3, 7}, {12, 12}, {21, 7}});
        path({{12, 12}, {12, 22}});
        path({{7.5f, 4.5f}, {16.5f, 9.5f}});
        break;
    case Icon::Backup:
        dl->PathArcTo(center, k * 9.5f, angle + 3.46f, angle + 8.76f, 30);
        dl->PathStroke(color, 0, stroke);
        path({{2, 4.5f}, {2, 10}, {7.5f, 10}});
        path({{12, 7}, {12, 12}, {15, 14}});
        break;
    case Icon::CheckCircle:
        ring(9.8f);
        tick();
        break;
    case Icon::Check:
        path({{4, 12.5f}, {9.5f, 18}, {20, 6.5f}});
        break;
    case Icon::Info:
        ring(9.8f);
        dl->AddCircleFilled(point(12, 7.8f), 1.25f * k, color, 10);
        path({{12, 11.5f}, {12, 16.5f}});
        break;
    case Icon::Warning:
        path({{11, 3.5f}, {13, 3.5f}, {22, 19}, {21, 20.5f}, {3, 20.5f}, {2, 19}}, true);
        path({{12, 9}, {12, 13}});
        dl->AddCircleFilled(point(12, 16.5f), 1.25f * k, color, 10);
        break;
    case Icon::Down:
        path({{6, 9}, {12, 15}, {18, 9}});
        break;
    case Icon::Right:
        path({{9, 6}, {15, 12}, {9, 18}});
        break;
    case Icon::Clock:
        ring(9.8f);
        path({{12, 6}, {12, 12}, {16, 14}});
        break;
    case Icon::Refresh:
        dl->PathArcTo(center, k * 9, angle + 3.42f, angle + 5.88f, 16);
        dl->PathStroke(color, 0, stroke);
        dl->PathArcTo(center, k * 9, angle + .28f, angle + 2.74f, 16);
        dl->PathStroke(color, 0, stroke);
        path({{21, 3.5f}, {21, 9}, {15.5f, 9}});
        path({{3, 20.5f}, {3, 15}, {8.5f, 15}});
        break;
    case Icon::Flask:
        path({{8, 2}, {16, 2}});
        path({{9, 2}, {9, 10}, {3, 19.5f}, {4, 21}, {20, 21}, {21, 19.5f}, {15, 10}, {15, 2}});
        path({{6, 15}, {18, 15}});
        break;
    case Icon::Arrow:
        path({{5, 19}, {18, 6}});
        path({{7, 6}, {18, 6}, {18, 17}});
        break;
    }
}
} // namespace ui
