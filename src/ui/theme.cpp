#include "theme.h"

#include <algorithm>
#include <cmath>

namespace modern_ui {

namespace {

constexpr ImVec4 rgbaHex(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return ImVec4(static_cast<float>(r) / 255.0f,
                  static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f,
                  a);
}

void finalizeU32Colors(ThemePalette& p) {
    p.col_bg_obsidian = ImGui::ColorConvertFloat4ToU32(p.bg_obsidian);
    p.col_bg_panel = ImGui::ColorConvertFloat4ToU32(p.bg_panel);
    p.col_border_gold = ImGui::ColorConvertFloat4ToU32(p.border_gold);
    p.col_border_shadow = ImGui::ColorConvertFloat4ToU32(p.border_shadow);
    p.col_bevel_highlight = ImGui::ColorConvertFloat4ToU32(p.bevel_highlight);
    p.col_text_primary = ImGui::ColorConvertFloat4ToU32(p.text_primary);
    p.col_text_secondary = ImGui::ColorConvertFloat4ToU32(p.text_secondary);
    p.col_crisis = ImGui::ColorConvertFloat4ToU32(p.crisis);
    p.col_warning = ImGui::ColorConvertFloat4ToU32(p.warning);
    p.col_healthy = ImGui::ColorConvertFloat4ToU32(p.healthy);
    p.col_info = ImGui::ColorConvertFloat4ToU32(p.info);
}

ThemePalette makeCarvedStoneWarmPalette() {
    ThemePalette p{};
    p.bg_obsidian     = rgbaHex(0x1C, 0x18, 0x15, 0.94f); // #1C1815 深黑曜石玄武岩
    p.bg_panel        = rgbaHex(0x26, 0x20, 0x1B, 0.96f); // #26201B 次级浮雕石板
    p.bg_hover        = rgbaHex(0x35, 0x2C, 0x24, 1.00f); // #352C24 悬停暖褐岩
    p.bg_active       = rgbaHex(0x46, 0x38, 0x29, 1.00f); // #463829 激活暗铜

    p.border_gold     = rgbaHex(0xB8, 0x89, 0x42, 0.72f); // #B88942 锻打古铜金
    p.border_shadow   = rgbaHex(0x6E, 0x50, 0x25, 0.85f); // #6E5025 内嵌阴影细线
    p.bevel_highlight = rgbaHex(0xE0, 0xB8, 0x72, 0.22f); // 顶部微光斜角

    p.text_primary    = rgbaHex(0xF0, 0xE6, 0xD2, 1.00f); // #F0E6D2 暖羊皮纸
    p.text_secondary  = rgbaHex(0xAE, 0x9F, 0x8C, 1.00f); // #AE9F8C 砂岩灰

    p.crisis          = rgbaHex(0xC9, 0x41, 0x3B, 1.00f); // #C9413B 危机绯红
    p.warning         = rgbaHex(0xD4, 0x8B, 0x28, 1.00f); // #D48B28 警告琥珀
    p.healthy         = rgbaHex(0x4E, 0x9A, 0x57, 1.00f); // #4E9A57 正常翠绿
    p.info            = rgbaHex(0x4A, 0x82, 0xB0, 1.00f); // #4A82B0 通知石青

    finalizeU32Colors(p);
    return p;
}

ThemePalette makeDarkSlatePalette() {
    ThemePalette p{};
    p.bg_obsidian     = rgbaHex(0x13, 0x17, 0x1E, 0.95f);
    p.bg_panel        = rgbaHex(0x1B, 0x22, 0x2C, 0.97f);
    p.bg_hover        = rgbaHex(0x27, 0x31, 0x40, 1.00f);
    p.bg_active       = rgbaHex(0x33, 0x42, 0x57, 1.00f);

    p.border_gold     = rgbaHex(0x6C, 0x85, 0xA6, 0.72f);
    p.border_shadow   = rgbaHex(0x38, 0x47, 0x5C, 0.85f);
    p.bevel_highlight = rgbaHex(0xA6, 0xC4, 0xE8, 0.18f);

    p.text_primary    = rgbaHex(0xEA, 0xF0, 0xF7, 1.00f);
    p.text_secondary  = rgbaHex(0x98, 0xA7, 0xBC, 1.00f);

    p.crisis          = rgbaHex(0xD9, 0x4B, 0x48, 1.00f);
    p.warning         = rgbaHex(0xE0, 0x9A, 0x32, 1.00f);
    p.healthy         = rgbaHex(0x47, 0xA8, 0x62, 1.00f);
    p.info            = rgbaHex(0x4C, 0x91, 0xCC, 1.00f);

    finalizeU32Colors(p);
    return p;
}

} // namespace

ThemePalette applyTheme(ThemeId theme_id, float ui_scale) {
    const float scale = std::clamp(ui_scale, 0.8f, 2.0f);
    const ThemePalette p = (theme_id == ThemeId::DarkSlate)
        ? makeDarkSlatePalette()
        : makeCarvedStoneWarmPalette();

    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle(); // 重置默认值避免缩放叠加

    style.Alpha = 1.0f;
    style.DisabledAlpha = 0.55f;
    style.WindowPadding = ImVec2(10.0f * scale, 8.0f * scale);
    style.WindowRounding = 4.0f * scale;
    style.WindowBorderSize = 1.0f;
    style.WindowMinSize = ImVec2(24.0f * scale, 24.0f * scale);
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    style.ChildRounding = 3.0f * scale;
    style.ChildBorderSize = 1.0f;
    style.PopupRounding = 4.0f * scale;
    style.PopupBorderSize = 1.0f;
    style.FramePadding = ImVec2(7.0f * scale, 4.0f * scale);
    style.FrameRounding = 3.0f * scale;
    style.FrameBorderSize = 1.0f;
    style.ItemSpacing = ImVec2(7.0f * scale, 5.0f * scale);
    style.ItemInnerSpacing = ImVec2(5.0f * scale, 4.0f * scale);
    style.IndentSpacing = 14.0f * scale;
    style.ScrollbarSize = 11.0f * scale;
    style.ScrollbarRounding = 3.0f * scale;
    style.GrabMinSize = 10.0f * scale;
    style.GrabRounding = 2.0f * scale;
    style.TabRounding = 3.0f * scale;
    style.SeparatorTextBorderSize = 1.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                 = p.text_primary;
    c[ImGuiCol_TextDisabled]         = p.text_secondary;
    c[ImGuiCol_WindowBg]             = p.bg_obsidian;
    c[ImGuiCol_ChildBg]              = p.bg_panel;
    c[ImGuiCol_PopupBg]              = ImVec4(p.bg_obsidian.x, p.bg_obsidian.y, p.bg_obsidian.z, 0.97f);
    c[ImGuiCol_Border]               = p.border_gold;
    c[ImGuiCol_BorderShadow]         = p.border_shadow;
    c[ImGuiCol_FrameBg]              = p.bg_panel;
    c[ImGuiCol_FrameBgHovered]       = p.bg_hover;
    c[ImGuiCol_FrameBgActive]        = p.bg_active;
    c[ImGuiCol_TitleBg]              = p.bg_obsidian;
    c[ImGuiCol_TitleBgActive]        = p.bg_panel;
    c[ImGuiCol_TitleBgCollapsed]     = p.bg_obsidian;
    c[ImGuiCol_MenuBarBg]            = p.bg_obsidian;
    c[ImGuiCol_ScrollbarBg]          = ImVec4(p.bg_obsidian.x, p.bg_obsidian.y, p.bg_obsidian.z, 0.65f);
    c[ImGuiCol_ScrollbarGrab]        = p.border_shadow;
    c[ImGuiCol_ScrollbarGrabHovered] = p.border_gold;
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.95f);
    c[ImGuiCol_CheckMark]            = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 1.0f);
    c[ImGuiCol_SliderGrab]           = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.88f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 1.00f);
    c[ImGuiCol_Button]               = p.bg_panel;
    c[ImGuiCol_ButtonHovered]        = p.bg_hover;
    c[ImGuiCol_ButtonActive]         = p.bg_active;
    c[ImGuiCol_Header]               = p.bg_panel;
    c[ImGuiCol_HeaderHovered]        = p.bg_hover;
    c[ImGuiCol_HeaderActive]         = p.bg_active;
    c[ImGuiCol_Separator]            = ImVec4(p.border_shadow.x, p.border_shadow.y, p.border_shadow.z, 0.80f);
    c[ImGuiCol_SeparatorHovered]     = p.border_gold;
    c[ImGuiCol_SeparatorActive]      = p.border_gold;
    c[ImGuiCol_ResizeGrip]           = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.30f);
    c[ImGuiCol_ResizeGripHovered]    = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.65f);
    c[ImGuiCol_ResizeGripActive]     = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.90f);
    c[ImGuiCol_Tab]                  = p.bg_panel;
    c[ImGuiCol_TabHovered]           = p.bg_hover;
    c[ImGuiCol_TabSelected]          = p.bg_active;
    c[ImGuiCol_TabDimmed]            = p.bg_obsidian;
    c[ImGuiCol_TabDimmedSelected]    = p.bg_panel;
    c[ImGuiCol_PlotLines]            = p.border_gold;
    c[ImGuiCol_PlotLinesHovered]     = p.warning;
    c[ImGuiCol_PlotHistogram]        = p.healthy;
    c[ImGuiCol_PlotHistogramHovered] = p.warning;
    c[ImGuiCol_TableHeaderBg]        = p.bg_panel;
    c[ImGuiCol_TableBorderStrong]    = p.border_gold;
    c[ImGuiCol_TableBorderLight]     = p.border_shadow;
    c[ImGuiCol_TableRowBg]           = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(p.bg_panel.x, p.bg_panel.y, p.bg_panel.z, 0.35f);
    c[ImGuiCol_TextSelectedBg]       = ImVec4(p.border_gold.x, p.border_gold.y, p.border_gold.z, 0.35f);
    c[ImGuiCol_DragDropTarget]       = p.warning;
    c[ImGuiCol_NavCursor]            = p.border_gold;
    c[ImGuiCol_NavWindowingHighlight]= p.border_gold;
    c[ImGuiCol_NavWindowingDimBg]    = ImVec4(0.0f, 0.0f, 0.0f, 0.45f);
    c[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);

    return p;
}

void drawCarvedPanelDecor(ImDrawList* dl,
                          ImVec2 min_p,
                          ImVec2 max_p,
                          const ThemePalette& palette,
                          float scale,
                          bool with_corner_rivets) {
    if (dl == nullptr || max_p.x <= min_p.x + 6.0f || max_p.y <= min_p.y + 6.0f) {
        return;
    }

    const float rounding = 4.0f * scale;
    // 外层锻打古铜金主描边
    dl->AddRect(min_p, max_p, palette.col_border_gold, rounding, 0, 1.25f);
    // 内嵌深铜阴影细线（双线石刻层次）
    dl->AddRect(ImVec2(min_p.x + 2.0f, min_p.y + 2.0f),
                ImVec2(max_p.x - 2.0f, max_p.y - 2.0f),
                palette.col_border_shadow,
                std::max(0.0f, rounding - 1.5f),
                0,
                1.0f);
    // 顶部微光斜角线
    dl->AddLine(ImVec2(min_p.x + 5.0f * scale, min_p.y + 1.5f),
                ImVec2(max_p.x - 5.0f * scale, min_p.y + 1.5f),
                palette.col_bevel_highlight,
                1.0f);

    if (with_corner_rivets) {
        const float notch = 5.0f * scale;
        const ImU32 accent = ImGui::ColorConvertFloat4ToU32(
            ImVec4(palette.border_gold.x, palette.border_gold.y, palette.border_gold.z, 0.92f));
        // 四角石刻 L 形短饰线
        // 左上
        dl->AddLine(ImVec2(min_p.x + 1.0f, min_p.y + notch), ImVec2(min_p.x + 1.0f, min_p.y + 1.0f), accent, 1.8f);
        dl->AddLine(ImVec2(min_p.x + 1.0f, min_p.y + 1.0f), ImVec2(min_p.x + notch, min_p.y + 1.0f), accent, 1.8f);
        // 右上
        dl->AddLine(ImVec2(max_p.x - notch, min_p.y + 1.0f), ImVec2(max_p.x - 1.0f, min_p.y + 1.0f), accent, 1.8f);
        dl->AddLine(ImVec2(max_p.x - 1.0f, min_p.y + 1.0f), ImVec2(max_p.x - 1.0f, min_p.y + notch), accent, 1.8f);
        // 左下
        dl->AddLine(ImVec2(min_p.x + 1.0f, max_p.y - notch), ImVec2(min_p.x + 1.0f, max_p.y - 1.0f), accent, 1.8f);
        dl->AddLine(ImVec2(min_p.x + 1.0f, max_p.y - 1.0f), ImVec2(min_p.x + notch, max_p.y - 1.0f), accent, 1.8f);
        // 右下
        dl->AddLine(ImVec2(max_p.x - notch, max_p.y - 1.0f), ImVec2(max_p.x - 1.0f, max_p.y - 1.0f), accent, 1.8f);
        dl->AddLine(ImVec2(max_p.x - 1.0f, max_p.y - notch), ImVec2(max_p.x - 1.0f, max_p.y - 1.0f), accent, 1.8f);
    }
}

void drawTopBarRim(ImDrawList* dl,
                   ImVec2 min_p,
                   ImVec2 max_p,
                   const ThemePalette& palette,
                   float scale) {
    if (dl == nullptr) {
        return;
    }
    // 顶部极细斜光
    dl->AddLine(ImVec2(min_p.x, min_p.y + 0.5f),
                ImVec2(max_p.x, min_p.y + 0.5f),
                palette.col_bevel_highlight,
                1.0f);
    // 底部双线石刻铜金边：内阴影 + 主古铜边
    dl->AddLine(ImVec2(min_p.x, max_p.y - 2.5f * scale),
                ImVec2(max_p.x, max_p.y - 2.5f * scale),
                palette.col_border_shadow,
                1.0f);
    dl->AddLine(ImVec2(min_p.x, max_p.y - 1.0f),
                ImVec2(max_p.x, max_p.y - 1.0f),
                palette.col_border_gold,
                1.5f);
}

void drawSegmentedStressBar(ImDrawList* dl,
                            ImVec2 min_p,
                            ImVec2 max_p,
                            const StressSummary& stress,
                            const ThemePalette& palette,
                            float scale) {
    if (dl == nullptr) {
        return;
    }

    const float rounding = 3.0f * scale;
    dl->AddRectFilled(min_p, max_p, palette.col_bg_panel, rounding);

    const int32_t crisis  = std::max(0, stress.crisis_count);
    const int32_t high    = std::max(0, stress.high_count);
    const int32_t neutral = std::max(0, stress.neutral_count);
    const int32_t happy   = std::max(0, stress.happy_count);
    const int32_t total   = crisis + high + neutral + happy;

    const ImVec2 inner_min(min_p.x + 1.5f, min_p.y + 1.5f);
    const ImVec2 inner_max(max_p.x - 1.5f, max_p.y - 1.5f);
    const float inner_w = std::max(0.0f, inner_max.x - inner_min.x);

    if (total > 0 && inner_w > 1.0f) {
        const ImU32 neutral_col = ImGui::ColorConvertFloat4ToU32(
            ImVec4(palette.text_secondary.x, palette.text_secondary.y, palette.text_secondary.z, 0.78f));

        struct Segment {
            int32_t count;
            ImU32 color;
        };
        const Segment segs[4] = {
            {crisis,  palette.col_crisis},
            {high,    palette.col_warning},
            {neutral, neutral_col},
            {happy,   palette.col_healthy},
        };

        float cursor_x = inner_min.x;
        int drawn_segments = 0;
        for (int i = 0; i < 4; ++i) {
            if (segs[i].count <= 0) {
                continue;
            }
            const float ratio = static_cast<float>(segs[i].count) / static_cast<float>(total);
            float seg_w = inner_w * ratio;
            float next_x = (i == 3) ? inner_max.x : std::min(inner_max.x, cursor_x + seg_w);
            // 保证最后一段填满
            bool is_last = true;
            for (int j = i + 1; j < 4; ++j) {
                if (segs[j].count > 0) {
                    is_last = false;
                    break;
                }
            }
            if (is_last) {
                next_x = inner_max.x;
            }
            if (next_x > cursor_x) {
                if (drawn_segments > 0) {
                    dl->AddLine(ImVec2(cursor_x, inner_min.y),
                                ImVec2(cursor_x, inner_max.y),
                                palette.col_bg_obsidian,
                                1.0f);
                }
                dl->AddRectFilled(ImVec2(cursor_x, inner_min.y),
                                  ImVec2(next_x, inner_max.y),
                                  segs[i].color,
                                  0.0f);
                cursor_x = next_x;
                ++drawn_segments;
            }
        }
        // 上沿光泽高光
        dl->AddLine(ImVec2(inner_min.x, inner_min.y + 0.5f),
                    ImVec2(inner_max.x, inner_min.y + 0.5f),
                    palette.col_bevel_highlight,
                    1.0f);
    }

    dl->AddRect(min_p, max_p, palette.col_border_gold, rounding, 0, 1.0f);
}

void drawStatusPill(ImDrawList* dl,
                    ImVec2 pos,
                    const char* text,
                    ImU32 accent_col,
                    const ThemePalette& palette,
                    float scale,
                    ImVec2* out_size) {
    if (dl == nullptr || text == nullptr) {
        return;
    }

    const ImVec2 pad(6.0f * scale, 2.0f * scale);
    const ImVec2 text_sz = ImGui::CalcTextSize(text);
    const ImVec2 box_sz(text_sz.x + pad.x * 2.0f, text_sz.y + pad.y * 2.0f);
    const ImVec2 max_p(pos.x + box_sz.x, pos.y + box_sz.y);
    const float rounding = box_sz.y * 0.45f;

    ImVec4 accent_f = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 fill_col = ImGui::ColorConvertFloat4ToU32(
        ImVec4(accent_f.x * 0.28f + palette.bg_obsidian.x * 0.72f,
               accent_f.y * 0.28f + palette.bg_obsidian.y * 0.72f,
               accent_f.z * 0.28f + palette.bg_obsidian.z * 0.72f,
               0.94f));
    const ImU32 rim_col = ImGui::ColorConvertFloat4ToU32(
        ImVec4(accent_f.x, accent_f.y, accent_f.z, 0.85f));

    dl->AddRectFilled(pos, max_p, fill_col, rounding);
    dl->AddRect(pos, max_p, rim_col, rounding, 0, 1.0f);
    dl->AddLine(ImVec2(pos.x + rounding * 0.7f, pos.y + 1.0f),
                ImVec2(max_p.x - rounding * 0.7f, pos.y + 1.0f),
                palette.col_bevel_highlight,
                1.0f);
    dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), palette.col_text_primary, text);

    if (out_size != nullptr) {
        *out_size = box_sz;
    }
}

void drawProgressGauge(ImDrawList* dl,
                       ImVec2 min_p,
                       ImVec2 max_p,
                       float fraction,
                       ImU32 fill_col,
                       const ThemePalette& palette,
                       float scale) {
    if (dl == nullptr) {
        return;
    }

    const float frac = std::clamp(fraction, 0.0f, 1.0f);
    const float rounding = 2.5f * scale;
    dl->AddRectFilled(min_p, max_p, palette.col_bg_panel, rounding);

    const float inner_w = std::max(0.0f, (max_p.x - min_p.x) - 2.0f);
    if (frac > 0.001f && inner_w > 0.5f) {
        dl->AddRectFilled(ImVec2(min_p.x + 1.0f, min_p.y + 1.0f),
                          ImVec2(min_p.x + 1.0f + inner_w * frac, max_p.y - 1.0f),
                          fill_col,
                          std::max(0.0f, rounding - 1.0f));
    }
    dl->AddRect(min_p, max_p, palette.col_border_shadow, rounding, 0, 1.0f);
}

} // namespace modern_ui
