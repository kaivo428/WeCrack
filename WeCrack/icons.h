#pragma once
#include "imgui.h"

namespace ui {
enum class Icon {
    Prompt,
    Settings,
    Minus,
    Close,
    Folder,
    Copy,
    Install,
    Shield,
    Trash,
    Files,
    App,
    Package,
    Backup,
    CheckCircle,
    Check,
    Info,
    Warning,
    Down,
    Right,
    Clock,
    Refresh,
    Flask,
    XCircle,
    Arrow
};
void glyph(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color, float weight = 1.8f,
           float angle = 0);
} // namespace ui
