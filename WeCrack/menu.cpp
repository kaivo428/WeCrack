#include "menu.h"
#include "icons.h"
#include "core/crack_service.h" // wc::kAppVersion (single source for the displayed version)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace ui {
namespace {
constexpr ImU32 rgb(unsigned color, int alpha = 255) {
    return IM_COL32(color >> 16, (color >> 8) & 255, color & 255, alpha);
}
// Displayed version strings, all derived once from wc::kAppVersion so the splash, header badge and
// footer can never drift from the real build version (which the build-time guard ties to patches.json).
const char* verBadge() { static const std::string s = "v" + std::string(wc::kAppVersion); return s.c_str(); }
const char* verFull() { static const std::string s = "WeCrack v" + std::string(wc::kAppVersion); return s.c_str(); }
const char* verDot() { static const std::string s = "WeCrack  \xc2\xb7  v" + std::string(wc::kAppVersion); return s.c_str(); }
constexpr auto background = rgb(0x0c0f13), panel = rgb(0x14181e), line = rgb(0x282e36), white = rgb(0xf4f7fa),
               text = rgb(0xd8dee7), muted = rgb(0xa2adbc), dim = rgb(0x8996a7), mint = rgb(0x49efbd),
               ink = rgb(0x07231d), blue = rgb(0x73afff), amber = rgb(0xffbf69), red = rgb(0xff7c86);
constexpr const char* filters[] = {"All events", "Info", "Success", "Warnings"};
float unit(float t) {
    return std::clamp(t, 0.f, 1.f);
}
float smooth(float t) {
    t = unit(t);
    return t * t * (3 - 2 * t);
}
ImU32 alpha(ImU32 color, float opacity) {
    return (color & 0x00ffffff) | (ImU32((color >> 24) * unit(opacity)) << 24);
}
ImU32 mix(ImU32 a, ImU32 b, float t) {
    auto x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(
        {x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t});
}

struct Hit {
    bool clicked;
    float hover, press;
};

struct View {
    const Assets& f;
    Session& state;
    ImDrawList* dl;
    float k;
    ImVec2 p(float x, float y) const { return {x * k, y * k}; }
    float measure(ImFont* font, const char* str) const {
        return font->CalcTextSizeA(font->FontSize, 10000, 0, str).x / k;
    }
    void label(ImFont* font, float x, float y, ImU32 color, const char* str, float alignment = 0) {
        if (alignment)
            x -= measure(font, str) * alignment;
        dl->AddText(font, font->FontSize, {std::round(x * k), std::round(y * k - font->FontSize / 2)}, color,
                    str);
    }
    void icon(Icon shape, float x, float y, float size, ImU32 color, float weight = 1.8f, float angle = 0) {
        glyph(dl, shape, p(x, y), size * k, color, weight, angle);
    }
    void fill(float x, float y, float w, float h, float r, ImU32 color) {
        dl->AddRectFilled(p(x, y), p(x + w, y + h), color, r * k);
    }
    void edge(float x, float y, float w, float h, float r, ImU32 color) {
        dl->AddRect(p(x, y), p(x + w, y + h), color, r * k, 0, k);
    }
    void dot(float x, float y, float r, ImU32 color) { dl->AddCircleFilled(p(x, y), r * k, color, 24); }
    void rule(float x, float y, float w) { fill(x, y, w, 1, 0, line); }
    void placeholder(float x, float y, float w) {
        const float pulse = state.reducedMotion ? .5f : .5f + .5f * std::sin(state.now * 5 - y * .025f);
        fill(x, y - 5, w, 10, 5, alpha(muted, .09f + pulse * .07f));
    }
    float approach(float a, float b, float speed = 16) const {
        return state.reducedMotion ? b : b + (a - b) * std::exp(-speed * ImGui::GetIO().DeltaTime);
    }
    // Apply a short entrance to just the vertices emitted by a section.
    void reveal(int start, float age, float offset = 7.f, float opacity = 1.f, int end = -1) {
        float t = state.reducedMotion ? 1.f : 1 - std::pow(1 - unit(age / .26f), 3.f);
        if (t == 1 && opacity == 1)
            return;
        if (end < 0)
            end = dl->VtxBuffer.Size;
        for (int i = start; i < end; i++) {
            auto& v = dl->VtxBuffer[i];
            v.col = alpha(v.col, t * opacity);
            v.pos.y += std::round(k * offset * (1 - t));
        }
    }
    float anim(const char* key, bool on, float initial = 0) {
        float* v = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID(key), initial);
        *v = approach(*v, on ? 1.f : 0.f);
        return *v;
    }
    Hit hit(const char* id, float x, float y, float w, float h, const char* hint = nullptr) {
        ImGui::SetCursorScreenPos(p(x, y));
        const bool clicked = ImGui::InvisibleButton(id, p(w, h), ImGuiButtonFlags_EnableNav);
        const bool over = ImGui::IsItemHovered();
        if (over) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (hint && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_NoSharedDelay))
                ImGui::SetTooltip("%s", hint);
        }
        ImGui::PushID(id);
        Hit result{clicked, anim("hover", over), anim("press", ImGui::IsItemActive())};
        ImGui::PopID();
        return result;
    }
    bool tool(const char* id, Icon shape, float x, float y, const char* tip, float size = 18,
              ImU32 hot = white, float angle = 0) {
        auto b = hit(id, x - 16, y - 16, 32, 32, tip);
        fill(x - 16, y - 16, 32, 32, 7, alpha(hot, b.hover * .085f));
        icon(shape, x, y, size - 2 * b.press, mix(muted, hot, b.hover), 1.85f, angle);
        return b.clicked;
    }
    bool button(const char* id, Icon shape, const char* title, float x, float y, float w,
                bool primary = false, bool danger = false) {
        auto b = hit(id, x, y, w, 42);
        y += b.press * 1.5f - b.hover;
        auto accent = danger ? red : mint;
        auto base = primary ? mix(accent, white, .16f * b.hover)
                            : mix(rgb(0x20262d), danger ? rgb(0x40252d) : rgb(0x303841), b.hover);
        auto fg = primary ? ink : mix(white, danger ? red : white, b.hover);
        if (primary)
            for (int i = 1; i <= 6; ++i)
                fill(x - i, y - i + 2, w + 2 * i, 42 + 2.f * i, 9.f + i,
                     alpha(accent, .010f + .017f * b.hover));
        fill(x, y, w, 42, 9, mix(base, background, .14f * b.press));
        edge(x, y, w, 42, 9,
             primary ? alpha(white, .23f) : mix(rgb(0x353d46), danger ? red : dim, b.hover * .75f));
        const float cx = x + (w - measure(f.label, title) - 27) / 2;
        icon(shape, cx + 9, y + 21, 18, fg, 2.1f);
        label(f.label, cx + 27, y + 21, fg, title);
        return b.clicked;
    }
    void toggle(const char* id, float x, float y, bool& on, float hitWidth, const char* hint = nullptr) {
        if (hit(id, x + 34 - hitWidth, y - 15, hitWidth, 30, hint).clicked)
            on = !on;
        ImGui::PushID(id);
        float t = anim("on", on, on ? 1.f : 0.f);
        ImGui::PopID();
        fill(x, y - 9, 34, 18, 9, mix(rgb(0x414956), mint, t));
        dot(x + 9 + 16 * t, y, 6.1f, mix(white, ink, t));
    }
    void panelBox(float x, float y, float w, float h, Icon symbol, const char* title) {
        fill(x, y + 3, w, h, 14, rgb(0x000000, 32));
        fill(x, y, w, h, 14, panel);
        edge(x, y, w, h, 14, line);
        icon(symbol, x + 30, y + 27, 20, mint, 2);
        label(f.heading, x + 51, y + 27, white, title);
    }
    void copy(const char* value, const char* message) {
        ImGui::SetClipboardText(value);
        state.notify(message);
    }
    Action windowControls();
    void header();
    void splash();
    void waves(float t);
    void banner();
    void particles();
    void panels();
    void activity();
    void footer();
    void dialogs();
};

void View::header() {
    dl->AddImage(f.smallLogo, p(21, 14), p(59, 52));
    const int start = dl->VtxBuffer.Size;
    label(f.brand, 66, 33, white, "WeCrack");
    float x = 76 + measure(f.brand, "WeCrack");
    fill(x, 23, 43, 21, 6, rgb(0x1b2027));
    edge(x, 23, 43, 21, 6, line);
    label(f.small, x + 21.5f, 33, muted, verBadge(), .5f);
    fill(985, 23, 1, 20, 0, line);
    reveal(start, state.now - state.dashboardOpened);
}

Action View::windowControls() {
    // "Made by Kaivo" tucked just left of the window controls. The name carries an animated
    // colour-shifting glow; everything else stays muted so it reads as a quiet signature.
    {
        const char* made = "Made by ";
        const char* who = "Kaivo";
        const float wm = measure(f.small, made), ww = measure(f.small, who);
        const float startX = 969.f - (wm + ww); // right edge sits just before the divider at 985
        label(f.small, startX, 33, muted, made);

        const float nameX = startX + wm;
        const float hue = state.reducedMotion ? .47f : std::fmod(state.now * .13f, 1.f);
        float cr, cg, cb;
        ImGui::ColorConvertHSVtoRGB(hue, .68f, 1.f, cr, cg, cb);
        const ImU32 glow = ImGui::ColorConvertFloat4ToU32({cr, cg, cb, 1.f});
        const float pulse = state.reducedMotion ? .6f : .5f + .5f * std::sin(state.now * 2.3f);
        // Soft halo: the name redrawn around a small ring at low alpha.
        for (int i = 0; i < 8; ++i) {
            const float a = 6.28318f * i / 8.f;
            const float rad = 1.3f + pulse * 1.2f;
            label(f.small, nameX + std::cos(a) * rad, 33 + std::sin(a) * rad,
                  alpha(glow, .10f + .07f * pulse), who);
        }
        label(f.small, nameX, 33, mix(glow, white, .22f), who); // crisp name on top
    }
    if (tool("minimize", Icon::Minus, 1019, 33, "Minimize", 20))
        return Action::Minimize;
    if (tool("close", Icon::Close, 1063, 33, "Close", 20, red))
        return Action::Close;
    return Action::None;
}

// Two moving ribbons of light. Each strand is sampled in window coordinates so
// its phase and amplitude stay the same at different display scales.
void View::waves(float t) {
    constexpr float cx = width / 2.f, cy = 266;
    for (int i = 42; i > 0; --i) {
        const float u = i / 42.f;
        dl->AddCircleFilled(p(cx, cy), k * (45 + u * 435), alpha(mint, .013f * (1 - u)), 96);
    }
    for (int layer = 0; layer < 2; ++layer) {
        for (int row = 0; row < 20; ++row) {
            const float strand = row / 19.f;
            const float phase = t * (layer ? -.85f : 1.1f) + strand * 1.72f + layer * 2.7f;
            const ImU32 color = layer ? rgb(0x24b6b5) : mint;
            const int start = dl->VtxBuffer.Size;
            for (int i = 0; i <= 138; ++i) {
                float x = i * 8.f;
                float u = (x - cx) / cx;
                float y = cy +
                          u * (102 * std::sin(u * 6.6f + phase) + 72 * std::sin(phase * .6f + u * 4.5f) +
                               (strand - .5f) * 140) +
                          22 * std::sin(u * 9 + phase);
                dl->PathLineTo(p(x, y));
                if (state.particles && (row % 2 == 0)) {
                    float bright = .5f + .5f * std::sin(phase + u * 21 - t * 2);
                    float r = .45f + bright * .6f;
                    fill(x - r, y - r, 2 * r, 2 * r, 0, alpha(color, .16f + .53f * bright));
                }
            }
            dl->PathStroke(alpha(color, .06f + .23f * std::pow(1 - strand, 5.f)), 0, k);
            for (int i = start; i < dl->VtxBuffer.Size; ++i) {
                auto& v = dl->VtxBuffer[i];
                const float d = std::abs(v.pos.x / k - cx);
                v.col = alpha(v.col, smooth((d - 55) / 260) * (.78f + .22f * std::cos(.016f * d - t * 2)));
            }
        }
    }
    if (state.particles) {
        for (int i = 0; i < 130; ++i) {
            float age = std::fmod(i * .618034f + t * (.046f + .008f * (i % 6)), 1.f);
            float x = (i * 347) % width + 24 * std::sin(age * 4 + i);
            float y = cy + 235 - 455 * age;
            float brightness = std::sin(age * 3.14159f) * smooth((std::abs(x - cx) - 55) / 180);
            float r = .6f + .24f * (i % 4);
            dot(x, y, r * 3.8f, alpha(mint, brightness * .06f));
            dot(x, y, r, alpha(mint, brightness * .64f));
        }
    }
}

void View::splash() {
    constexpr float cx = width / 2.f, cy = 266;
    const float age = state.now - state.jobChanged;
    const float t = state.reducedMotion ? 1.f : age;
    const float remaining = Session::startupDuration + Session::readyHold - age;
    const float fade = state.reducedMotion ? 1.f : smooth(remaining / .52f);
    const int scene = dl->VtxBuffer.Size;
    waves(t);

    // Keep the halo and orbit behind the folded mark.
    const int mark = dl->VtxBuffer.Size;
    const float pulse = .5f + .5f * std::sin(t * 3);
    for (int i = 1; i <= 16; ++i) {
        float spread = i * (2.5f + pulse * .5f);
        dl->AddCircleFilled(p(cx, cy), (32 + spread) * k, alpha(mint, .018f * (1 - i / 17.f)), 64);
    }
    dl->AddCircle(p(cx, cy), 73 * k, alpha(mint, .15f), 96, k);
    dl->AddCircle(p(cx, cy), 86 * k, alpha(mint, .055f), 112, k);
    for (int i = 0; i < 2; ++i) {
        float angle = t * 1.7f + i * 3.14159f;
        dl->PathArcTo(p(cx, cy), 73 * k, angle - .55f, angle, 24);
        dl->PathStroke(alpha(mint, .63f), 0, 1.4f * k);
        float x = cx + 73 * std::cos(angle), y = cy + 73 * std::sin(angle);
        dot(x, y, 5, alpha(mint, .17f));
        dot(x, y, 2, mint);
    }
    reveal(mark, age - .05f, 14);
    const int tile = dl->VtxBuffer.Size;
    // Two wings close around the center fold. Use the complete mark once seated
    // so the joins stay crisp as the logo moves into the title bar.
    const float dock = state.reducedMotion ? 0.f : smooth(1 - remaining / .52f);
    auto part = [&](int index, float x, float y, float radius, float opacity) {
        float u = (index % 2) * .5f, v = (index / 2) * .5f;
        dl->AddImage(f.folds, p(x - radius, y - radius), p(x + radius, y + radius), {u, v},
                     {u + .5f, v + .5f}, alpha(white, opacity));
    };
    if (t < .64f) {
        float wings = smooth((t - .05f) / .46f);
        float center = smooth((t - .22f) / .42f);
        float gap = 30 * (1 - wings);
        part(0, cx - gap, cy - gap * .4f, 56, wings);
        part(1, cx + gap, cy - gap * .4f, 56, wings);
        part(2, cx, cy + 24 * (1 - center), 56, center);
    } else {
        part(3, cx + (40 - cx) * dock, cy + (33 - cy) * dock - 140 * dock * (1 - dock), 56 - 37 * dock, 1);
    }
    const int title = dl->VtxBuffer.Size;
    label(f.title, cx, 393, white, "WeCrack", .5f);
    reveal(title, age - .17f, 9);

    constexpr float left = cx - 214, right = cx + 214;
    const int status = dl->VtxBuffer.Size;
    const int step = std::min(3, int(state.progress * 3));
    const char* messages[] = {"Checking for updates…", "Loading resources…", "Starting session…", "Ready"};
    const char* captions[] = {step > 0 ? "Up to date" : "Updates", "Resources", "Session"};
    const char* message = messages[step];
    if (step == 3)
        icon(Icon::CheckCircle, left + 9, 468, 19, mint, 2);
    else {
        dl->AddCircle(p(left + 9, 468), 7.5f * k, alpha(mint, .16f), 28, 2 * k);
        dl->PathArcTo(p(left + 9, 468), 7.5f * k, t * 5.2f, t * 5.2f + 2.6f, 18);
        dl->PathStroke(mint, 0, 2 * k);
    }
    const int stageLabel = dl->VtxBuffer.Size;
    label(f.label, left + 30, 468, text, message);
    reveal(stageLabel, age - step * Session::startupDuration / 3, 4);
    char percentage[8];
    std::snprintf(percentage, sizeof(percentage), "%d%%", int(state.progress * 100));
    label(f.mono, right, 468, mint, percentage, 1);
    for (int i = 0; i < 3; i++) {
        const float x = left + 146 * i;
        const float portion = unit(state.progress * 3 - i);
        const float w = 136 * portion;
        fill(x, 491, 136, 5, 2.5f, rgb(0x263336));
        if (w > 1) {
            fill(x, 491, w, 5, 2.5f, mint);
            if (step == i) {
                dot(x + w, 493.5f, 7, alpha(mint, .11f));
                dot(x + w, 493.5f, 2.5f, white);
            }
        }
        const bool done = i < step;
        const float center = x + 68;
        if (done)
            icon(Icon::Check, center - measure(f.small, captions[i]) / 2 - 5, 519, 14, mint, 2.4f);
        label(f.small, center + (done ? 9 : 0), 519, done ? mint : step == i ? text : dim, captions[i], .5f);
    }
    reveal(status, age - .26f, 8);

    icon(Icon::Shield, 34, 710, 17, dim);
    label(f.small, 52, 710, muted, verDot());
    reveal(scene, age, 0, fade, tile);
    reveal(title, age, 0, fade);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) // silent skip; no visible control on the splash
        state.finishStartup();
}

void View::particles() {
    if (!state.particles || state.reducedMotion)
        return;
    const float t = state.now;
    for (int i = 0; i < 64; i++) {
        const float phase = std::fmod(i * .618034f + t * (.048f + .012f * (i % 4)), 1.f);
        const float x = 537 + (i * 157) % 485 + 28 * phase + 8 * std::sin(t * .72f + i);
        const float y = 277 - 202 * phase;
        const float light = std::sin(phase * 3.14159f) * (.52f + .38f * std::sin(t * 1.4f + i));
        const float radius = .6f + .22f * (i % 5);
        dot(x, y, 3.8f * radius, alpha(mint, light * .06f));
        dot(x, y, radius, alpha(mint, light * .8f));
    }
    // Brief glints anchored to the glass edges.
    for (ImVec2 v : {ImVec2(722, 118), ImVec2(971, 100), ImVec2(832, 218), ImVec2(756, 241)}) {
        const float shine = std::pow(std::max(0.f, std::sin(1.7f * t + v.x)), 24.f);
        if (shine < .01f)
            continue;
        for (int i = 1; i <= 8; i++)
            dot(v.x, v.y, 2.f * i, alpha(mint, shine * .045f));
        for (int i = 1; i <= 8; i++) {
            fill(v.x - 2 * i, v.y - .5f, 4.f * i, 1, 0, alpha(white, shine * .19f));
            fill(v.x - .5f, v.y - i, 1, 2.f * i, 0, alpha(white, shine * .13f));
        }
    }
}

void View::banner() {
    constexpr ImU32 base = rgb(0x121d20);
    fill(24, 66, 1052, 218, 16, base);
    dl->AddImageRounded(f.banner, p(426, 66), p(1076, 284), {0, 0}, {1, 1}, white, 16 * k,
                        ImDrawFlags_RoundCornersRight);
    dl->AddRectFilledMultiColor(p(426, 66), p(708, 284), base, alpha(base, 0), alpha(base, 0), base);
    particles();
    edge(24, 66, 1052, 218, 16, rgb(0x26433f));

    const Job job = state.job;
    const bool running = job != Job::Idle && job != Job::Discover;
    const float scan = state.discoveryTime();
    const char* status = scan < Discovery::found        ? "LOCATING WAND"
                         : scan < Discovery::filesReady ? "CHECKING FILES"
                         : job == Job::Discover         ? "CHECKING INTEGRITY"
                         : job == Job::Install          ? "INSTALLING"
                         : job == Job::Uninstall        ? "UNINSTALLING"
                         : job == Job::Verify           ? "VERIFYING"
                         : !state.info.found            ? "NO INSTALL FOUND"
                         : state.installed              ? "INSTALLED"
                                                        : "READY TO INSTALL";
    const auto accent = job == Job::Idle ? mint : blue;
    const float pulse = state.reducedMotion ? .5f : .5f + .5f * std::sin(state.now * 3);
    dot(59, 100, 6 + pulse * 2, alpha(accent, .19f - .10f * pulse));
    dot(59, 100, 3.5f, accent);
    float tx = 73;
    for (const char* ch = status; *ch; ch++) {
        char letter[] = {*ch, 0};
        label(f.small, tx, 100, accent, letter);
        tx += measure(f.small, letter) + 1.4f;
    }
    label(f.title, 52, 141, white, "WeMod / Wand");
    float tag = 68 + measure(f.title, "WeMod / Wand");
    icon(Icon::Folder, 61, 181, 17, muted);
    if (!state.info.found) {
        label(f.mono, 79, 181, muted, scan < Discovery::found ? "Searching for installation…"
                                                              : "No WeMod / Wand install found");
    } else {
        int info = dl->VtxBuffer.Size;
        std::string ver = "v" + state.info.version;
        std::string shortRoot = wc::short_path(state.info.root);
        const char* root = shortRoot.c_str();
        fill(tag, 131, 82, 24, 6, rgb(0x263336));
        edge(tag, 131, 82, 24, 6, rgb(0x374649));
        label(f.code, tag + 41, 143, text, ver.c_str(), .5f);
        label(f.mono, 79, 181, muted, root);
        if (tool("path", Icon::Copy, 99 + measure(f.mono, root), 181, "Copy install path", 16, mint))
            copy(state.info.root.c_str(), "Path copied");
        reveal(info, scan - Discovery::found, 4);
    }

    const int controls = dl->VtxBuffer.Size;
    const float age = state.now - state.jobChanged;
    const float disabled = anim("discovering", job == Job::Discover, job == Job::Discover ? 1.f : 0.f);
    if (!running) {
        ImGui::BeginDisabled(job != Job::Idle);
        if (button("install", Icon::Install, state.installed ? "Reinstall" : "Install patch", 52, 205, 162,
                   true))
            state.start(Job::Install);
        if (button("verify", Icon::Shield, "Verify", 226, 205, 120))
            state.start(Job::Verify);
        if (button("uninstall", Icon::Trash, "Uninstall", 358, 205, 136, false, true)) {
            if (state.installed)
                ImGui::OpenPopup("Restore");
            else
                state.start(Job::Uninstall);
        }
        ImGui::EndDisabled();
        // Freeze-updates toggle: tucked under the action buttons in the solid (left) half of the
        // banner. Opt-in; the choice is persisted and applied to WeMod on the next Install.
        if (state.info.found) {
            const char* flbl = "Freeze WeMod version";
            const char* fexp = "(experimental)";
            label(f.small, 54, 266, state.freezeUpdates ? text : muted, flbl);
            const float ex = 54 + measure(f.small, flbl) + 7;
            label(f.small, ex, 266, amber, fexp);
            const float sx = ex + measure(f.small, fexp) + 14;
            const bool before = state.freezeUpdates;
            toggle("freeze", sx, 266, state.freezeUpdates, sx + 34 - 54,
                   "Experimental and untested. Neutralizes WeMod's self-updater so a future release "
                   "can't replace the patched app. Implemented but not yet verified against a live "
                   "WeMod update, so it may not work.");
            if (state.freezeUpdates != before) {
                if (job == Job::Idle)
                    state.setFreezeUpdates(state.freezeUpdates);
                else
                    state.freezeUpdates = before; // ignore clicks until discovery settles
            }
        }
        reveal(controls, job == Job::Discover ? 1.f : age, 5, 1.f - .38f * disabled);
    } else {
        char value[8];
        std::snprintf(value, sizeof(value), "%d%%", int(state.progress * 100));
        label(f.label, 53, 214, white, state.stage.c_str());
        label(f.mono, 374, 214, mint, value, 1);
        fill(53, 235, 321, 6, 3, rgb(0x314244));
        float w = 321 * state.progress;
        if (w > 1)
            fill(53, 235, w, 6, 3, mint);
        if (w > 8 && !state.reducedMotion) {
            float x = 53 + (w - 8) * std::fmod(state.now * .85f, 1.f);
            fill(x, 235, 8, 6, 3, alpha(white, .45f));
        }
        if (button("stop", Icon::Close, "Cancel", 396, 205, 112))
            state.cancel();
        reveal(controls, age, 5);
    }
}

// One file row for the panel / details dialog, built from the live install snapshot.
struct FileRow {
    std::string name, size, bytes, digest;
    Icon icon;
    ImU32 color;
    bool exists;
};
FileRow fileRow(const Session& s, int row) {
    static const Icon icons[] = {Icon::App, Icon::Package, Icon::Backup, Icon::Backup};
    static const ImU32 cols[] = {blue, rgb(0xb39afc), muted, muted};
    const wc::FileStat& f = s.info.files[row];
    FileRow r;
    r.name = f.name;
    r.icon = icons[row];
    r.color = cols[row];
    r.exists = f.exists;
    if (f.exists) {
        r.size = wc::human_size(f.size);
        r.bytes = wc::grouped(f.size);
        r.digest = f.shaShort.empty() ? "-" : f.shaShort;
    } else {
        r.size = r.bytes = r.digest = "-";
    }
    return r;
}

void View::panels() {
    const float scan = state.discoveryTime();
    panelBox(24, 302, 396, 218, Icon::Files, "Application files");
    ImGui::BeginDisabled(state.job == Job::Discover);
    auto b = hit("details", 321, 313, 84, 32, "View file sizes and checksums");
    ImGui::EndDisabled();
    auto tint = state.job == Job::Discover ? alpha(dim, .55f) : mix(muted, mint, b.hover);
    label(f.small, 378, 329, tint, "Details", 1);
    icon(Icon::Arrow, 393, 329, 15, tint, 2);
    if (b.clicked)
        ImGui::OpenPopup("Details");
    rule(44, 355, 356);
    for (int i = 0; i < 4; i++) {
        const float y = 381 + i * 38.f;
        float age = scan - Discovery::fileAt(i);
        if (age < 0 || !state.info.found) {
            placeholder(45, y, 18);
            placeholder(76, y, i < 2 ? 80.f : 113.f);
            placeholder(294, y, 62);
            dl->AddCircle(p(390, y), 7 * k, line, 24, 1.5f * k);
            continue;
        }
        FileRow file = fileRow(state, i);
        int row = dl->VtxBuffer.Size;
        icon(file.icon, 54, y, 18, file.exists ? file.color : dim);
        label(f.body, 76, y, file.exists ? text : dim, file.name.c_str());
        label(f.code, 356, y, muted, file.size.c_str(), 1);
        if (!file.exists) {
            // No such file (e.g. no backups yet). Show an em-dash marker instead of a check.
            label(f.body, 390, y, dim, "—", .5f);
            reveal(row, age, 4);
            continue;
        }
        float phase =
            state.job == Job::Verify ? smooth((state.progress * 6 - i - 1) * 1.25f) : smooth(age / .19f);
        if (phase < 1)
            icon(Icon::Refresh, 390, y, 16, alpha(blue, 1 - phase), 2,
                 state.reducedMotion ? 0 : state.now * 4);
        icon(Icon::CheckCircle, 390, y, 18, alpha(mint, phase), 2);
        reveal(row, age, 4);
    }
    panelBox(24, 536, 396, 162, Icon::Shield, "Electron integrity");
    rule(44, 588, 356);
    const char* names[] = {"Integrity fuse", "Archive hash", "Auxiliary service"};
    std::string values[] = {state.info.fuseState, state.info.hashMatches ? "Match" : "Mismatch",
                            state.info.auxState};
    bool good[] = {state.info.fuseState == "ENABLED", state.info.hashMatches,
                   state.info.auxState == "PATCHED" || state.info.auxState == "ORIGINAL"};
    for (int i = 0; i < 3; i++) {
        float y = 610 + i * 32.f;
        label(f.body, 45, y, muted, names[i]);
        if (!state.info.found || scan < (i == 0 ? Discovery::filesReady : Discovery::checks[i - 1])) {
            placeholder(339, y, 60);
            continue;
        }
        const bool checking = scan < Discovery::checks[i];
        const char* value = checking ? "Checking…" : values[i].c_str();
        ImU32 color = checking ? blue : (good[i] ? mint : amber);
        label(f.body, 399, y, color, value, 1);
        dot(388 - measure(f.body, value), y, 2.7f, color);
    }
}

void View::activity() {
    constexpr float x = 438, right = 1076;
    panelBox(x, 302, right - x, 396, Icon::Prompt, "Activity log");
    auto filter = hit("filter", 862, 313, 115, 32);
    fill(862, 313, 115, 32, 7, mix(rgb(0x1c2129), line, filter.hover));
    edge(862, 313, 115, 32, 7, mix(rgb(0x30363f), dim, filter.hover));
    label(f.small, 875, 329, text, filters[int(state.filter)]);
    if (filter.clicked)
        ImGui::OpenPopup("Filter");
    icon(Icon::Down, 960, 329, 16, muted, 2, 3.14159f * anim("openFilter", ImGui::IsPopupOpen("Filter")));
    if (tool("copyLog", Icon::Copy, 1004, 329, "Copy visible events", 17, mint)) {
        auto output = state.logText();
        if (output.empty())
            state.notify("No events to copy");
        else
            copy(output.c_str(), "Events copied");
    }
    if (tool("clearLog", Icon::Trash, 1045, 329, "Clear log", 18, red))
        state.clear();
    rule(x + 1, 355, right - x - 2);
    fill(x + 1, 356, right - x - 2, 291, 0, rgb(0x101419));

    constexpr float top = 364, row = 32, viewHeight = 276;
    const int count = state.eventCount();
    float maxScroll = float(std::max(0, count - 8));
    if (maxScroll > 0) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel && !ImGui::GetIO().KeyShift && ImGui::IsWindowHovered() &&
            ImGui::IsMouseHoveringRect(p(x, 356), p(right, 647))) {
            state.target = std::clamp(state.target - 2.4f * wheel, 0.f, maxScroll);
            state.follow = state.target >= maxScroll;
        }
        float thumb = std::max(30.f, viewHeight * viewHeight / (viewHeight + maxScroll * row));
        ImGui::SetCursorScreenPos(p(right - 18, top));
        ImGui::InvisibleButton("scroll", p(17, viewHeight));
        bool drag = ImGui::IsItemActive();
        float t = anim("thumb", drag || ImGui::IsItemHovered());
        if (drag) {
            float* grab = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("grab"));
            const float mouse = ImGui::GetIO().MousePos.y / k - top;
            if (ImGui::IsItemActivated()) {
                const float offset = mouse - (viewHeight - thumb) * state.scroll / maxScroll;
                *grab = offset >= 0 && offset <= thumb ? offset : thumb / 2;
            }
            state.target = unit((mouse - *grab) / (viewHeight - thumb)) * maxScroll;
            state.follow = state.target == maxScroll;
            state.scroll = state.target;
        }
        if (state.follow)
            state.target = maxScroll;
        state.scroll = ImGui::GetFrameCount() == 1 ? state.target : approach(state.scroll, state.target, 14);
        fill(right - 11, top + (viewHeight - thumb) * state.scroll / maxScroll, 4, thumb, 2,
             mix(rgb(0x333d48), dim, t));
    } else
        state.scroll = state.target = 0;

    // Horizontal scroll: log lines can run wider than the panel, so mirror the vertical scrollbar
    // along the bottom. Shift+wheel or a horizontal wheel pans; the thumb drags.
    constexpr float viewRight = right - 18, viewW = viewRight - (x + 1);
    float maxRight = x + 1;
    for (const auto& e : state.events) {
        if (state.filter != Level::All && state.filter != e.level)
            continue;
        float lineLeft = 459 + (state.timestamps ? 92.f : 0.f);
        maxRight = std::max(maxRight, lineLeft + 30 + measure(f.mono, e.message.c_str()));
    }
    const float hOverflow = std::max(0.f, maxRight - viewRight);
    auto* hstore = ImGui::GetStateStorage();
    float* hscroll = hstore->GetFloatRef(ImGui::GetID("hscroll"));
    float* htarget = hstore->GetFloatRef(ImGui::GetID("htarget"));
    if (hOverflow > 0) {
        const float wheelH = ImGui::GetIO().MouseWheelH +
                             (ImGui::GetIO().KeyShift ? ImGui::GetIO().MouseWheel : 0.f);
        if (wheelH && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p(x, 356), p(right, 647)))
            *htarget = std::clamp(*htarget - 48.f * wheelH, 0.f, hOverflow);
        *htarget = std::clamp(*htarget, 0.f, hOverflow);
        float hthumb = std::max(40.f, viewW * viewW / (viewW + hOverflow));
        ImGui::SetCursorScreenPos(p(x + 1, 634));
        ImGui::InvisibleButton("hscroll", p(viewW, 10));
        bool hdrag = ImGui::IsItemActive();
        float ht = anim("hthumb", hdrag || ImGui::IsItemHovered());
        if (hdrag) {
            float* grab = hstore->GetFloatRef(ImGui::GetID("hgrab"));
            const float mouse = ImGui::GetIO().MousePos.x / k - (x + 1);
            if (ImGui::IsItemActivated()) {
                const float offset = mouse - (viewW - hthumb) * *hscroll / hOverflow;
                *grab = offset >= 0 && offset <= hthumb ? offset : hthumb / 2;
            }
            *htarget = unit((mouse - *grab) / (viewW - hthumb)) * hOverflow;
            *hscroll = *htarget;
        }
        *hscroll = ImGui::GetFrameCount() == 1 ? *htarget : approach(*hscroll, *htarget, 14);
        fill((x + 1) + (viewW - hthumb) * *hscroll / hOverflow, 639, hthumb, 4, 2,
             mix(rgb(0x333d48), dim, ht));
    } else
        *hscroll = *htarget = 0;
    const float hoff = *hscroll;

    dl->PushClipRect(p(x + 1, 360), p(right - 18, 644), true);
    int rows = dl->VtxBuffer.Size;
    float y = top + row * .5f - state.scroll * row;
    if (count == 0 && state.job == Job::Discover && state.filter == Level::All) {
        icon(Icon::Right, 465, y, 16, mint, 2.5f);
        fill(478, y - 6, 7, 13, 1, mint);
    } else if (count == 0) {
        icon(Icon::Prompt, 757, 478, 30, dim);
        label(f.body, 757, 519, muted, state.events.empty() ? "Waiting for events…" : "No matching events",
              .5f);
    } else {
        for (const auto& e : state.events) {
            if (state.filter != Level::All && state.filter != e.level)
                continue;
            if (y >= 349 && y <= 655) {
                const bool ok = e.level == Level::Success, info = e.level == Level::Info;
                auto color = ok ? mint : info ? blue : amber;
                float age = state.reducedMotion ? 2.f : state.now - e.born;
                float enter = 1 - std::pow(1 - unit(age / .34f), 3.f);
                float left = 459 + 12 * (1 - enter) - hoff;
                if (ImGui::IsWindowHovered() &&
                    ImGui::IsMouseHoveringRect(p(x + 1, y - row / 2), p(right - 18, y + row / 2)))
                    fill(x + 1, y - row / 2, right - x - 2, row, 0, alpha(white, .025f));
                fill(x + 1, y - row / 2, right - x - 2, row, 0,
                     alpha(color, .065f * enter * (1 - smooth(age / .8f))));
                if (state.timestamps) {
                    label(f.code, left, y, alpha(dim, enter), e.time.c_str());
                    left += 92;
                }
                icon(ok     ? Icon::CheckCircle
                     : info ? Icon::Info
                            : Icon::Warning,
                     left + 8, y, 16.5f, alpha(color, enter), 2);
                label(f.mono, left + 30, y, alpha(text, enter), e.message.c_str());
            }
            y += row;
        }
        y -= 4;
        icon(Icon::Right, 465 - hoff, y, 16, mint, 2.5f);
        float blink = state.reducedMotion ? 1 : .6f + .4f * std::sin(state.now * 5);
        fill(478 - hoff, y - 6, 7, 13, 1, alpha(mint, blink));
    }
    reveal(rows, state.now - state.logChanged, 4);
    dl->PopClipRect();
    rule(x + 1, 647, right - x - 2);
    std::string n = std::to_string(count) + (count == 1 ? " event" : " events");
    label(f.small, x + 21, 673, muted, n.c_str());
    label(f.small, 1010, 673, text, "Auto-scroll", 1);
    toggle("follow", 1021, 673, state.follow, 128);

    const float slide =
        state.reducedMotion ? 0 : std::round(5 * (1 - anim("filterSlide", ImGui::IsPopupOpen("Filter"))));
    ImGui::SetNextWindowPos(p(851, 351 - slide));
    ImGui::SetNextWindowSize(p(136, 144));
    if (ImGui::BeginPopup("Filter", ImGuiWindowFlags_NoScrollbar)) {
        auto* parent = dl;
        dl = ImGui::GetWindowDrawList();
        for (int i = 0; i < 4; i++) {
            float cy = 375 + i * 32.f - slide;
            const auto option = hit(filters[i], 858, cy - 16, 122, 32);
            fill(858, cy - 16, 122, 32, 6, alpha(white, .065f * option.hover));
            label(f.body, 867, cy, text, filters[i]);
            if (i == int(state.filter))
                icon(Icon::Check, 964, cy, 16, mint, 2);
            if (option.clicked) {
                state.setFilter(Level(i));
                ImGui::CloseCurrentPopup();
            }
        }
        dl = parent;
        ImGui::EndPopup();
    }
}

void View::footer() {
    icon(Icon::Shield, 33, 721, 16, dim);
    label(f.small, 50, 721, muted, verFull());
    float x = 63 + measure(f.small, verFull());
    dot(x, 721, 1.5f, dim);
    std::string up = state.updateVersion();
    std::string src = state.patchSource();
    std::string note = !up.empty()  ? "update available: v" + up
                       : src.empty() ? "checking patches…"
                                     : "patches: " + src;
    label(f.small, x + 12, 721, up.empty() ? dim : amber, note.c_str());
    std::string time =
        state.job == Job::Discover ? "Checking installation…" : "Last check  " + state.lastCheck;
    label(f.small, 1033, 721, muted, time.c_str(), 1);
    icon(Icon::Clock, 1016 - measure(f.small, time.c_str()), 721, 15, dim);
    ImGui::BeginDisabled(state.job != Job::Idle);
    float rotation = state.job == Job::Discover && !state.reducedMotion ? state.progress * 6.28318f : 0;
    if (tool("refresh", Icon::Refresh, 1065, 721, "Run checks again", 16, mint, rotation))
        state.start(Job::Discover);
    ImGui::EndDisabled();
    float age = state.now - state.noticeTime;
    if (age < 2.6f) {
        float a = state.reducedMotion ? 1 : smooth(age / .18f) * smooth((2.6f - age) / .25f);
        float w = measure(f.small, state.notice.c_str()) + 34;
        float y = 721 + 6 * (1 - a);
        fill((width - w) / 2, y - 15, w, 30, 14, alpha(rgb(0x1b332f), a));
        label(f.small, width / 2, y, alpha(mint, a), state.notice.c_str(), .5f);
    }
}

void View::dialogs() {
    bool details = ImGui::IsPopupOpen("Details");
    const char* id = details ? "Details" : "Restore";
    const float slide =
        state.reducedMotion ? 0 : std::round(10 * (1 - anim("modalSlide", ImGui::IsPopupOpen(id))));
    if (!ImGui::IsPopupOpen(id))
        return;
    float w = details ? 600.f : 430.f, h = details ? 356.f : 205.f;
    float x = (width - w) / 2, y = (height - h) / 2 + slide;
    ImGui::SetNextWindowPos(p(x, y));
    ImGui::SetNextWindowSize(p(w, h));
    if (ImGui::BeginPopupModal(id, nullptr,
                               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings)) {
        auto* parent = dl;
        dl = ImGui::GetWindowDrawList();
        label(f.heading, x + 24, y + 31, white, details ? "File details" : "Uninstall patch?", 0);
        if (tool("dismiss", Icon::Close, x + w - 31, y + 31, "Close") || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        rule(x + 24, y + 60, w - 48);
        if (details) {
            label(f.small, x + 24, y + 88, muted, "File");
            label(f.small, x + 314, y + 88, muted, "Size in bytes", 1);
            label(f.small, x + 356, y + 88, muted, "SHA-256 · first 16 digits");
            for (int i = 0; i < 4; i++) {
                FileRow file = fileRow(state, i);
                float cy = y + 125 + i * 38;
                icon(file.icon, x + 33, cy, 17, file.exists ? file.color : dim);
                label(f.body, x + 54, cy, file.exists ? text : dim, file.name.c_str());
                label(f.mono, x + 314, cy, file.exists ? text : dim, file.bytes.c_str(), 1);
                label(f.mono, x + 356, cy, muted, file.digest.c_str());
            }
            rule(x + 24, y + 270, w - 48);
            label(f.small, x + 24, y + 295, muted, "EmbeddedAsarIntegrityValidation");
            label(f.body, x + w - 24, y + 295, state.info.fuseState == "ENABLED" ? mint : amber,
                  state.info.fuseState.c_str(), 1);
            char loc[96];
            std::snprintf(loc, sizeof(loc), "Fuse 0x%llX   ·   Hash 0x%llX",
                          (unsigned long long)state.info.fuseOffset,
                          (unsigned long long)state.info.hashSlotOffset);
            label(f.small, x + 24, y + 327, muted, "Offsets in Wand.exe");
            label(f.code, x + w - 24, y + 327, text, loc, 1);
        } else {
            label(f.body, x + 24, y + 88, text, "Restore WeMod to its original state?");
            label(f.body, x + 24, y + 112, muted, "Reverts Wand.exe, app.asar and the service from backups.");
            if (button("keep", Icon::Close, "Cancel", x + 132, y + 141, 120))
                ImGui::CloseCurrentPopup();
            if (button("confirm", Icon::Trash, "Uninstall", x + 264, y + 141, 142, true, true)) {
                state.start(Job::Uninstall);
                ImGui::CloseCurrentPopup();
            }
        }
        dl = parent;
        ImGui::EndPopup();
    }
}
} // namespace

Action draw(const Assets& f, Session& state) {
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14 * f.scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, panel);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, rgb(0x030507, 180));
    ImGui::Begin("WeCrack", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground);
    View view{f, state, ImGui::GetWindowDrawList(), f.scale};
    view.fill(0, 0, width, height, 0, background);
    view.edge(0, 0, width, height, 0, line);
    Action action = Action::None;
    if (state.job == Job::Startup) {
        view.splash(); // no window controls / credit / skip during the splash
    } else {
        const float age = state.now - state.dashboardOpened;
        view.header();
        int start = view.dl->VtxBuffer.Size;
        view.banner();
        view.reveal(start, age);
        start = view.dl->VtxBuffer.Size;
        view.panels();
        view.reveal(start, age - .06f);
        start = view.dl->VtxBuffer.Size;
        view.activity();
        view.footer();
        view.reveal(start, age - .11f);
        view.dialogs();
        action = view.windowControls();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    return action;
}
} // namespace ui
