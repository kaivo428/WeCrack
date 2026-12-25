#pragma once
#include "session.h"
#include "imgui.h"

namespace ui {
constexpr int width = 1100, height = 744;
enum class Action { None, Minimize, Close };
struct Assets {
    float scale;
    ImTextureID banner, folds, smallLogo;
    ImFont *body, *small, *label, *heading, *brand, *title, *mono, *code;
};
Action draw(const Assets& assets, Session& session);
} // namespace ui
