#include "theme.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace modern_ui {

namespace {

constexpr ImVec4 rgbaHex(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return ImVec4(static_cast<float>(r) / 255.0f,
                  static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f,
                  a);
}

ImU32 withAlpha(const ImVec4& color, float alpha) noexcept {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(color.x, color.y, color.z, std::clamp(alpha, 0.0f, 1.0f)));
}

void drawBrassCornerRivets(ImDrawList* dl,
                           ImVec2 min_p,
                           ImVec2 max_p,
                           const ThemePalette& palette,
                           float scale) {
    const float w = max_p.x - min_p.x;
    const float h = max_p.y - min_p.y;
    if (w < 28.0f * scale || h < 24.0f * scale) {
        return;
    }
    const float stud = std::max(3.0f, 4.0f * scale);
    const float off = 4.0f * scale;
    const ImVec2 corners[4] = {
        ImVec2(min_p.x + off,        min_p.y + off),
        ImVec2(max_p.x - off - stud, min_p.y + off),
        ImVec2(min_p.x + off,        max_p.y - off - stud),
        ImVec2(max_p.x - off - stud, max_p.y - off - stud),
    };
    const ImU32 hi_col = withAlpha(palette.bevel_highlight, 0.70f);
    for (const ImVec2& c : corners) {
        const ImVec2 c1(c.x + stud, c.y + stud);
        dl->AddRectFilled(c, c1, palette.col_brass_rim, 0.5f * scale);
        dl->AddRect(c, c1, palette.col_outline_strong, 0.5f * scale, 0, 1.0f);
        dl->AddLine(ImVec2(c.x + 1.0f, c.y + 1.0f),
                    ImVec2(c1.x - 1.0f, c.y + 1.0f),
                    hi_col,
                    1.0f);
    }
}

void finalizePalette(ThemePalette& p, float scale) {
    // 兼容旧字段映射
    p.bg_obsidian     = p.surface_container_low;
    p.bg_panel        = p.surface_container;
    p.bg_hover        = p.surface_container_high;
    p.bg_active       = p.accent_container;
    p.border_gold     = p.accent_primary;
    p.border_shadow   = p.outline_strong;

    // 既有 ImU32 缓存
    p.col_bg_obsidian     = ImGui::ColorConvertFloat4ToU32(p.bg_obsidian);
    p.col_bg_panel        = ImGui::ColorConvertFloat4ToU32(p.bg_panel);
    p.col_border_gold     = ImGui::ColorConvertFloat4ToU32(p.border_gold);
    p.col_border_shadow   = ImGui::ColorConvertFloat4ToU32(p.border_shadow);
    p.col_bevel_highlight = ImGui::ColorConvertFloat4ToU32(p.bevel_highlight);
    p.col_text_primary    = ImGui::ColorConvertFloat4ToU32(p.text_primary);
    p.col_text_secondary  = ImGui::ColorConvertFloat4ToU32(p.text_secondary);
    p.col_crisis          = ImGui::ColorConvertFloat4ToU32(p.crisis);
    p.col_warning         = ImGui::ColorConvertFloat4ToU32(p.warning);
    p.col_healthy         = ImGui::ColorConvertFloat4ToU32(p.healthy);
    p.col_info            = ImGui::ColorConvertFloat4ToU32(p.info);

    // 卷轴语义 ImU32 缓存
    p.col_surface_dim         = ImGui::ColorConvertFloat4ToU32(p.surface_dim);
    p.col_surface_low         = ImGui::ColorConvertFloat4ToU32(p.surface_container_low);
    p.col_surface             = ImGui::ColorConvertFloat4ToU32(p.surface_container);
    p.col_surface_high        = ImGui::ColorConvertFloat4ToU32(p.surface_container_high);
    p.col_surface_highest     = ImGui::ColorConvertFloat4ToU32(p.surface_container_highest);
    p.col_outline_subtle      = ImGui::ColorConvertFloat4ToU32(p.outline_subtle);
    p.col_outline_strong      = ImGui::ColorConvertFloat4ToU32(p.outline_strong);
    p.col_accent_primary      = ImGui::ColorConvertFloat4ToU32(p.accent_primary);
    p.col_accent_container    = ImGui::ColorConvertFloat4ToU32(p.accent_container);
    p.col_on_accent_container = ImGui::ColorConvertFloat4ToU32(p.on_accent_container);
    p.col_seal_bg             = ImGui::ColorConvertFloat4ToU32(p.seal_bg);
    p.col_on_seal             = ImGui::ColorConvertFloat4ToU32(p.on_seal);
    p.col_brass_rim           = ImGui::ColorConvertFloat4ToU32(p.brass_rim);
    p.col_text_tertiary       = ImGui::ColorConvertFloat4ToU32(p.text_tertiary);
    p.col_shadow              = ImGui::ColorConvertFloat4ToU32(p.shadow_color);

    p.parchment_tex = 0;

    // 去手机大圆角，采用硬朗古籍纸面微切角
    p.radius_island  = 3.0f * scale;
    p.radius_card    = 2.0f * scale;
    p.radius_control = 2.0f * scale;
    p.radius_chip    = 2.0f * scale;
}

ThemePalette makeAgedParchmentPalette(float scale) {
    ThemePalette p{};
    // 唯一「做旧暖黄卷轴」中明度牛皮纸 5 档阶梯（绝不发白刺眼，铁胆墨对比度 >= 9:1）
    p.surface_dim               = rgbaHex(0xD8, 0xC3, 0x9A, 0.97f); // #D8C39A
    p.surface_container_low     = rgbaHex(0xDE, 0xCB, 0xA4, 0.98f); // #DECBA4
    p.surface_container         = rgbaHex(0xD3, 0xBC, 0x91, 0.98f); // #D3BC91
    p.surface_container_high    = rgbaHex(0xC7, 0xAE, 0x80, 1.00f); // #C7AE80
    p.surface_container_highest = rgbaHex(0xB8, 0x9B, 0x69, 1.00f); // #B89B69

    // 深胡桃木/熟铁外框 + 古籍内细线 + 顶部柔光
    p.outline_strong            = rgbaHex(0x38, 0x24, 0x16, 1.00f); // #382416
    p.outline_subtle            = rgbaHex(0x8C, 0x6A, 0x3B, 0.60f); // #8C6A3B
    p.bevel_highlight           = rgbaHex(0xFF, 0xF6, 0xE0, 0.45f); // #FFF6E0

    // 朱砂印章红 / 压印赭黄 / 火漆印章与古铜边线
    p.accent_primary            = rgbaHex(0x9C, 0x2B, 0x22, 1.00f); // #9C2B22
    p.accent_container          = rgbaHex(0xBF, 0xA0, 0x6C, 1.00f); // #BFA06C
    p.on_accent_container       = rgbaHex(0x24, 0x17, 0x0E, 1.00f); // #24170E
    p.seal_bg                   = rgbaHex(0x8F, 0x2D, 0x22, 1.00f); // #8F2D22
    p.on_seal                   = rgbaHex(0xF6, 0xEB, 0xD4, 1.00f); // #F6EBD4
    p.brass_rim                 = rgbaHex(0x9E, 0x7B, 0x44, 1.00f); // #9E7B44

    // 铁胆墨排版阶梯 + 接地暖黑影
    p.text_primary              = rgbaHex(0x24, 0x17, 0x0E, 1.00f); // #24170E
    p.text_secondary            = rgbaHex(0x57, 0x3F, 0x28, 1.00f); // #573F28
    p.text_tertiary             = rgbaHex(0x7A, 0x5E, 0x42, 1.00f); // #7A5E42
    p.shadow_color              = rgbaHex(0x14, 0x0C, 0x06, 0.48f); // #140C06

    // 浅纸适配矿物颜料语义色
    p.crisis                    = rgbaHex(0x9C, 0x2B, 0x22, 1.00f); // #9C2B22 朱砂红
    p.warning                   = rgbaHex(0x9E, 0x53, 0x10, 1.00f); // #9E5310 赭石棕橙
    p.healthy                   = rgbaHex(0x24, 0x5C, 0x34, 1.00f); // #245C34 松烟石绿
    p.info                      = rgbaHex(0x26, 0x4E, 0x73, 1.00f); // #264E73 普鲁士靛蓝

    p.crisis_container          = rgbaHex(0xD6, 0xA9, 0x9C, 0.96f); // #D6A99C
    p.warning_container         = rgbaHex(0xDF, 0xC0, 0x92, 0.96f); // #DFC092
    p.healthy_container         = rgbaHex(0xB8, 0xC9, 0xA6, 0.96f); // #B8C9A6
    p.info_container            = rgbaHex(0xB5, 0xC2, 0xC4, 0.96f); // #B5C2C4

    finalizePalette(p, scale);
    return p;
}

} // namespace

ThemePalette applyTheme(ThemeId theme_id, float ui_scale) {
    (void)theme_id;
    const float scale = std::clamp(ui_scale, 0.8f, 2.0f);
    const ThemePalette p = makeAgedParchmentPalette(scale);

    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle(); // 重置默认值避免缩放叠加

    style.Alpha = 1.0f;
    style.DisabledAlpha = 0.52f;
    style.WindowPadding = ImVec2(10.0f * scale, 8.0f * scale);
    style.WindowRounding = 3.0f * scale;
    style.WindowBorderSize = 1.5f;
    style.WindowMinSize = ImVec2(24.0f * scale, 24.0f * scale);
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    style.ChildRounding = 2.0f * scale;
    style.ChildBorderSize = 1.0f;
    style.PopupRounding = 3.0f * scale;
    style.PopupBorderSize = 1.5f;
    style.FramePadding = ImVec2(7.0f * scale, 4.0f * scale);
    style.FrameRounding = 2.0f * scale;
    style.FrameBorderSize = 1.0f;
    style.ItemSpacing = ImVec2(7.0f * scale, 5.0f * scale);
    style.ItemInnerSpacing = ImVec2(5.0f * scale, 4.0f * scale);
    style.IndentSpacing = 14.0f * scale;
    style.ScrollbarSize = 10.0f * scale;
    style.ScrollbarRounding = 2.0f * scale;
    style.GrabMinSize = 10.0f * scale;
    style.GrabRounding = 2.0f * scale;
    style.TabRounding = 2.0f * scale;
    style.SeparatorTextBorderSize = 1.0f;

    const ImVec4 frame_border = rgbaHex(0x59, 0x3E, 0x24, 0.85f);
    const ImVec4 frame_paper  = rgbaHex(0xD2, 0xBC, 0x90, 1.00f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                  = p.text_primary;
    c[ImGuiCol_TextDisabled]          = p.text_tertiary;
    c[ImGuiCol_WindowBg]              = p.surface_container_low;
    c[ImGuiCol_ChildBg]               = p.surface_container;
    c[ImGuiCol_PopupBg]               = ImVec4(p.surface_container_low.x, p.surface_container_low.y, p.surface_container_low.z, 0.99f);
    c[ImGuiCol_Border]                = frame_border;
    c[ImGuiCol_BorderShadow]          = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_FrameBg]               = frame_paper;
    c[ImGuiCol_FrameBgHovered]        = p.surface_container_high;
    c[ImGuiCol_FrameBgActive]         = p.accent_container;
    c[ImGuiCol_TitleBg]               = p.surface_dim;
    c[ImGuiCol_TitleBgActive]         = p.surface_container_low;
    c[ImGuiCol_TitleBgCollapsed]      = p.surface_dim;
    c[ImGuiCol_MenuBarBg]             = p.surface_dim;
    c[ImGuiCol_ScrollbarBg]           = rgbaHex(0xC7, 0xAE, 0x80, 0.36f);
    c[ImGuiCol_ScrollbarGrab]         = rgbaHex(0x8C, 0x6A, 0x3B, 0.72f);
    c[ImGuiCol_ScrollbarGrabHovered]  = rgbaHex(0x6E, 0x4E, 0x2A, 0.88f);
    c[ImGuiCol_ScrollbarGrabActive]   = p.outline_strong;
    c[ImGuiCol_CheckMark]             = p.accent_primary;
    c[ImGuiCol_SliderGrab]            = p.accent_primary;
    c[ImGuiCol_SliderGrabActive]      = p.seal_bg;
    c[ImGuiCol_Button]                = frame_paper;
    c[ImGuiCol_ButtonHovered]         = p.surface_container_high;
    c[ImGuiCol_ButtonActive]          = p.accent_container;
    c[ImGuiCol_Header]                = rgbaHex(0xC7, 0xAE, 0x80, 0.72f);
    c[ImGuiCol_HeaderHovered]         = rgbaHex(0xBF, 0xA0, 0x6C, 0.88f);
    c[ImGuiCol_HeaderActive]          = p.accent_container;
    c[ImGuiCol_Separator]             = p.outline_subtle;
    c[ImGuiCol_SeparatorHovered]      = p.accent_primary;
    c[ImGuiCol_SeparatorActive]       = p.accent_primary;
    c[ImGuiCol_ResizeGrip]            = rgbaHex(0x59, 0x3E, 0x24, 0.40f);
    c[ImGuiCol_ResizeGripHovered]     = ImVec4(p.accent_primary.x, p.accent_primary.y, p.accent_primary.z, 0.72f);
    c[ImGuiCol_ResizeGripActive]      = p.accent_primary;
    c[ImGuiCol_Tab]                   = p.surface_container;
    c[ImGuiCol_TabHovered]            = p.surface_container_high;
    c[ImGuiCol_TabSelected]           = p.accent_container;
    c[ImGuiCol_TabDimmed]             = p.surface_dim;
    c[ImGuiCol_TabDimmedSelected]     = p.surface_container_high;
    c[ImGuiCol_PlotLines]             = p.accent_primary;
    c[ImGuiCol_PlotLinesHovered]      = p.warning;
    c[ImGuiCol_PlotHistogram]         = rgbaHex(0x88, 0xAD, 0x78, 1.00f); // #88AD78 古籍矿物草绿（保证条内铁胆墨高对比可读）
    c[ImGuiCol_PlotHistogramHovered]  = rgbaHex(0xC4, 0x8A, 0x3A, 1.00f); // #C48A3A 悬停暖赭金
    c[ImGuiCol_TableHeaderBg]         = p.surface_container_high;
    c[ImGuiCol_TableBorderStrong]     = rgbaHex(0x59, 0x3E, 0x24, 0.82f);
    c[ImGuiCol_TableBorderLight]      = p.outline_subtle;
    c[ImGuiCol_TableRowBg]            = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt]         = rgbaHex(0x8C, 0x6A, 0x3B, 0.12f);
    c[ImGuiCol_TextSelectedBg]        = ImVec4(p.accent_primary.x, p.accent_primary.y, p.accent_primary.z, 0.24f);
    c[ImGuiCol_DragDropTarget]        = p.accent_primary;
    c[ImGuiCol_NavCursor]             = p.accent_primary;
    c[ImGuiCol_NavWindowingHighlight] = p.accent_primary;
    c[ImGuiCol_NavWindowingDimBg]     = rgbaHex(0x14, 0x0C, 0x06, 0.42f);
    c[ImGuiCol_ModalWindowDimBg]      = rgbaHex(0x14, 0x0C, 0x06, 0.56f);

    return p;
}

void drawParchmentGrainOverlay(ImDrawList* dl,
                               ImVec2 min_p,
                               ImVec2 max_p,
                               const ThemePalette& palette,
                               ImU32 tint) {
    if (dl == nullptr || palette.parchment_tex == 0) {
        return;
    }
    const ImVec2 in0(min_p.x + 1.5f, min_p.y + 1.5f);
    const ImVec2 in1(max_p.x - 1.5f, max_p.y - 1.5f);
    if (in1.x <= in0.x + 1.0f || in1.y <= in0.y + 1.0f) {
        return;
    }

    constexpr float kTile = 256.0f;
    const float start_x = std::floor(in0.x / kTile) * kTile;
    const float start_y = std::floor(in0.y / kTile) * kTile;

    for (float ty = start_y; ty < in1.y; ty += kTile) {
        const float qy0 = std::max(ty, in0.y);
        const float qy1 = std::min(ty + kTile, in1.y);
        if (qy1 <= qy0) {
            continue;
        }
        const float v0 = (qy0 - ty) / kTile;
        const float v1 = (qy1 - ty) / kTile;
        for (float tx = start_x; tx < in1.x; tx += kTile) {
            const float qx0 = std::max(tx, in0.x);
            const float qx1 = std::min(tx + kTile, in1.x);
            if (qx1 <= qx0) {
                continue;
            }
            const float u0 = (qx0 - tx) / kTile;
            const float u1 = (qx1 - tx) / kTile;
            dl->AddImage(palette.parchment_tex,
                         ImVec2(qx0, qy0),
                         ImVec2(qx1, qy1),
                         ImVec2(u0, v0),
                         ImVec2(u1, v1),
                         tint);
        }
    }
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

    const float half_min_dim = 0.5f * std::min(max_p.x - min_p.x, max_p.y - min_p.y);
    const float rounding = std::min(palette.radius_island, half_min_dim);

    // 接地暖黑外阴影环（在全屏裁剪区绘制外扩描边，不遮盖窗口内容）
    dl->PushClipRectFullScreen();
    constexpr float kSpread[3] = {1.5f, 3.5f, 6.5f};
    constexpr float kYOffset[3] = {1.5f, 3.0f, 5.0f};
    constexpr float kAlphaFactor[3] = {0.42f, 0.24f, 0.11f};
    constexpr float kThickness[3] = {2.0f, 2.5f, 3.0f};
    for (int i = 2; i >= 0; --i) {
        const float sp = kSpread[i] * scale;
        const float yo = kYOffset[i] * scale;
        const ImU32 sh_col = withAlpha(palette.shadow_color, palette.shadow_color.w * kAlphaFactor[i]);
        dl->AddRect(ImVec2(min_p.x - sp, min_p.y - sp * 0.3f + yo),
                    ImVec2(max_p.x + sp, max_p.y + sp + yo),
                    sh_col,
                    rounding + sp * 0.4f,
                    0,
                    kThickness[i] * scale);
    }
    dl->PopClipRect();

    // 微妙无缝羊皮纸纤维叠加（极低不透明度，即便在内容后绘制亦不遮挡深铁胆墨文字）
    drawParchmentGrainOverlay(dl, min_p, max_p, palette, IM_COL32(255, 255, 255, 28));

    // 2px 深胡桃木/熟铁外框
    dl->AddRect(min_p, max_p, palette.col_outline_strong, rounding, 0, 2.0f);

    // 1px 内缩古铜细线
    const float inner_off = 2.5f * scale;
    if (max_p.x - min_p.x > inner_off * 2.0f + 4.0f && max_p.y - min_p.y > inner_off * 2.0f + 4.0f) {
        dl->AddRect(ImVec2(min_p.x + inner_off, min_p.y + inner_off),
                    ImVec2(max_p.x - inner_off, max_p.y - inner_off),
                    withAlpha(palette.brass_rim, 0.78f),
                    std::max(0.0f, rounding - 1.0f),
                    0,
                    1.0f);
    }

    // 顶部纸缘柔光
    const float inset = std::max(rounding + 2.0f, 4.0f * scale);
    if (max_p.x - min_p.x > inset * 2.0f + 2.0f) {
        dl->AddLine(ImVec2(min_p.x + inset, min_p.y + 2.0f),
                    ImVec2(max_p.x - inset, min_p.y + 2.0f),
                    palette.col_bevel_highlight,
                    1.0f);
    }

    if (with_corner_rivets) {
        drawBrassCornerRivets(dl, min_p, max_p, palette, scale);
    }
}

void drawTopBarRim(ImDrawList* dl,
                   ImVec2 min_p,
                   ImVec2 max_p,
                   const ThemePalette& palette,
                   float scale) {
    (void)scale;
    if (dl == nullptr || max_p.x <= min_p.x) {
        return;
    }
    dl->AddLine(ImVec2(min_p.x, max_p.y - 2.5f),
                ImVec2(max_p.x, max_p.y - 2.5f),
                withAlpha(palette.brass_rim, 0.75f),
                1.0f);
    dl->AddLine(ImVec2(min_p.x, max_p.y - 1.0f),
                ImVec2(max_p.x, max_p.y - 1.0f),
                palette.col_outline_strong,
                2.0f);
}

void drawSegmentedStressBar(ImDrawList* dl,
                            ImVec2 min_p,
                            ImVec2 max_p,
                            const StressSummary& stress,
                            const ThemePalette& palette,
                            float scale) {
    if (dl == nullptr || max_p.x <= min_p.x || max_p.y <= min_p.y) {
        return;
    }

    const float height = max_p.y - min_p.y;
    const float rounding = std::min(height * 0.4f, palette.radius_chip);
    dl->AddRectFilled(min_p, max_p, palette.col_surface_high, rounding);

    const int32_t crisis  = std::max(0, stress.crisis_count);
    const int32_t high    = std::max(0, stress.high_count);
    const int32_t neutral = std::max(0, stress.neutral_count);
    const int32_t happy   = std::max(0, stress.happy_count);
    const int32_t total   = crisis + high + neutral + happy;

    const float pad = std::min(1.0f * scale, height * 0.2f);
    const ImVec2 inner_min(min_p.x + pad, min_p.y + pad);
    const ImVec2 inner_max(max_p.x - pad, max_p.y - pad);
    const float inner_w = std::max(0.0f, inner_max.x - inner_min.x);
    const float inner_r = std::max(0.0f, rounding - pad);

    if (total > 0 && inner_w > 1.0f) {
        const ImU32 neutral_col = withAlpha(palette.text_secondary, 0.78f);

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

        int active_count = 0;
        for (int i = 0; i < 4; ++i) {
            if (segs[i].count > 0) {
                ++active_count;
            }
        }

        float cursor_x = inner_min.x;
        int drawn_segments = 0;
        for (int i = 0; i < 4; ++i) {
            if (segs[i].count <= 0) {
                continue;
            }
            const bool is_first = (drawn_segments == 0);
            const bool is_last = (drawn_segments == active_count - 1);
            const float ratio = static_cast<float>(segs[i].count) / static_cast<float>(total);
            const float next_x = is_last
                ? inner_max.x
                : std::min(inner_max.x, cursor_x + inner_w * ratio);

            if (next_x > cursor_x) {
                ImDrawFlags round_flags = ImDrawFlags_RoundCornersNone;
                if (is_first && is_last) {
                    round_flags = ImDrawFlags_RoundCornersAll;
                } else if (is_first) {
                    round_flags = ImDrawFlags_RoundCornersLeft;
                } else if (is_last) {
                    round_flags = ImDrawFlags_RoundCornersRight;
                }

                const float seg_r = (round_flags != ImDrawFlags_RoundCornersNone)
                    ? std::min(inner_r, (next_x - cursor_x) * 0.5f)
                    : 0.0f;

                dl->AddRectFilled(ImVec2(cursor_x, inner_min.y),
                                  ImVec2(next_x, inner_max.y),
                                  segs[i].color,
                                  seg_r,
                                  round_flags);
                if (!is_first) {
                    dl->AddLine(ImVec2(cursor_x, inner_min.y),
                                ImVec2(cursor_x, inner_max.y),
                                palette.col_surface_low,
                                1.0f);
                }
                cursor_x = next_x;
                ++drawn_segments;
            }
        }
    }

    dl->AddRect(min_p, max_p, palette.col_outline_strong, rounding, 0, 1.0f);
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

    const ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    const ImVec2 pad(6.0f * scale, 2.0f * scale);
    const ImVec2 text_sz = ImGui::CalcTextSize(text);
    const ImVec2 box_sz(std::ceil(text_sz.x + pad.x * 2.0f), std::ceil(text_sz.y + pad.y * 2.0f));
    const ImVec2 max_p(p0.x + box_sz.x, p0.y + box_sz.y);
    const float rounding = std::min(palette.radius_chip, box_sz.y * 0.35f);

    const ImVec4 accent_f = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 fill_col = ImGui::ColorConvertFloat4ToU32(
        ImVec4(accent_f.x * 0.16f + palette.surface_container.x * 0.84f,
               accent_f.y * 0.16f + palette.surface_container.y * 0.84f,
               accent_f.z * 0.16f + palette.surface_container.z * 0.84f,
               0.98f));
    const ImU32 rim_col = ImGui::ColorConvertFloat4ToU32(
        ImVec4(accent_f.x, accent_f.y, accent_f.z, 0.78f));

    dl->AddRectFilled(p0, max_p, fill_col, rounding);
    dl->AddRect(p0, max_p, rim_col, rounding, 0, std::max(1.25f, 1.0f * scale));
    dl->AddText(ImVec2(p0.x + pad.x, p0.y + pad.y), palette.col_text_primary, text);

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
    (void)scale;
    if (dl == nullptr || max_p.x <= min_p.x || max_p.y <= min_p.y) {
        return;
    }

    const float frac = std::clamp(fraction, 0.0f, 1.0f);
    const float height = max_p.y - min_p.y;
    const float rounding = std::min(palette.radius_control, height * 0.4f);
    dl->AddRectFilled(min_p, max_p, palette.col_surface_high, rounding);

    const float inner_w = std::max(0.0f, (max_p.x - min_p.x) - 2.0f);
    if (frac > 0.001f && inner_w > 0.5f) {
        const float fill_w = std::max(std::min(height - 2.0f, inner_w), inner_w * frac);
        const float fill_x1 = std::min(max_p.x - 1.0f, min_p.x + 1.0f + fill_w);
        dl->AddRectFilled(ImVec2(min_p.x + 1.0f, min_p.y + 1.0f),
                          ImVec2(fill_x1, max_p.y - 1.0f),
                          fill_col,
                          std::max(0.0f, rounding - 0.5f));
    }
    dl->AddRect(min_p, max_p, palette.col_outline_strong, rounding, 0, 1.0f);
}

} // namespace modern_ui
