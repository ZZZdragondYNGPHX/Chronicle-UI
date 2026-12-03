#include "modern_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace modern_ui {

namespace {

constexpr ImVec4 rgbaHex(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return ImVec4(static_cast<float>(r) / 255.0f,
                  static_cast<float>(g) / 255.0f,
                  static_cast<float>(b) / 255.0f,
                  a);
}

ImVec4 lerpColor(const ImVec4& a, const ImVec4& b, float t) noexcept {
    const float k = std::clamp(t, 0.0f, 1.0f);
    return ImVec4(a.x + (b.x - a.x) * k,
                  a.y + (b.y - a.y) * k,
                  a.z + (b.z - a.z) * k,
                  a.w + (b.w - a.w) * k);
}

ImU32 withAlpha(const ImVec4& c, float a) noexcept {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(c.x, c.y, c.z, std::clamp(a, 0.0f, 1.0f)));
}

float stepStorageAnim(ImGuiID key, float target, float speed = 14.0f) {
    ImGuiStorage* storage = ImGui::GetStateStorage();
    if (storage == nullptr) {
        return target;
    }
    const float prev = storage->GetFloat(key, -1.0f);
    if (prev < -0.5f) {
        storage->SetFloat(key, target);
        return target;
    }
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    const float alpha = std::clamp(dt * speed, 0.0f, 1.0f);
    const float next = (std::fabs(target - prev) < 0.002f) ? target : (prev + (target - prev) * alpha);
    storage->SetFloat(key, next);
    return next;
}

ImFont* resolveFont(ImFont* preferred) noexcept {
    return (preferred != nullptr) ? preferred : ImGui::GetFont();
}

void drawIslandCornerRivets(ImDrawList* dl,
                            ImVec2 p0,
                            ImVec2 p1,
                            const ThemePalette& pal,
                            float scale) {
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    if (w < 32.0f * scale || h < 26.0f * scale) {
        return;
    }
    const float stud = std::max(3.0f, 4.0f * scale);
    const float off = 4.0f * scale;
    const ImVec2 corners[4] = {
        ImVec2(p0.x + off,        p0.y + off),
        ImVec2(p1.x - off - stud, p0.y + off),
        ImVec2(p0.x + off,        p1.y - off - stud),
        ImVec2(p1.x - off - stud, p1.y - off - stud),
    };
    const ImU32 hi_col = withAlpha(pal.bevel_highlight, 0.72f);
    for (const ImVec2& c : corners) {
        const ImVec2 c1(c.x + stud, c.y + stud);
        dl->AddRectFilled(c, c1, pal.col_brass_rim, 0.5f * scale);
        dl->AddRect(c, c1, pal.col_outline_strong, 0.5f * scale, 0, 1.0f);
        dl->AddLine(ImVec2(c.x + 1.0f, c.y + 1.0f),
                    ImVec2(c1.x - 1.0f, c.y + 1.0f),
                    hi_col,
                    1.0f);
    }
}

} // namespace

void drawFloatingIsland(ImDrawList* dl,
                        ImVec2 p0,
                        ImVec2 p1,
                        const ThemePalette& pal,
                        float scale,
                        float rounding_override) {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y) {
        return;
    }

    const float half_min = 0.5f * std::min(p1.x - p0.x, p1.y - p0.y);
    const float base_r = (rounding_override >= 0.0f) ? rounding_override : pal.radius_island;
    const float rounding = std::min(base_r, half_min);

    // 接地暖黑阴影（紧实沉稳，绝不虚浮）
    constexpr float kSpread[3] = {1.5f, 4.0f, 7.5f};
    constexpr float kYOffset[3] = {2.0f, 4.0f, 6.5f};
    constexpr float kAlphaFactor[3] = {0.42f, 0.22f, 0.10f};
    for (int i = 2; i >= 0; --i) {
        const float sp = kSpread[i] * scale;
        const float yo = kYOffset[i] * scale;
        const ImU32 sh_col = withAlpha(pal.shadow_color, pal.shadow_color.w * kAlphaFactor[i]);
        dl->AddRectFilled(ImVec2(p0.x - sp * 0.7f, p0.y - sp * 0.25f + yo),
                          ImVec2(p1.x + sp * 0.85f, p1.y + sp * 0.75f + yo),
                          sh_col,
                          rounding + sp * 0.35f);
    }

    // 做旧暖黄卷轴基底 (#DECBA4) + 无缝平铺羊皮纸纤维肌理
    dl->AddRectFilled(p0, p1, pal.col_surface_low, rounding);
    drawParchmentGrainOverlay(dl, p0, p1, pal, IM_COL32(255, 255, 255, 52));

    // 2px 深胡桃木/熟铁外框
    dl->AddRect(p0, p1, pal.col_outline_strong, rounding, 0, 2.0f);

    // 1px 内缩古铜细线 (#9E7B44)
    const float inner_off = 2.5f * scale;
    if (p1.x - p0.x > inner_off * 2.0f + 4.0f && p1.y - p0.y > inner_off * 2.0f + 4.0f) {
        dl->AddRect(ImVec2(p0.x + inner_off, p0.y + inner_off),
                    ImVec2(p1.x - inner_off, p1.y - inner_off),
                    withAlpha(pal.brass_rim, 0.82f),
                    std::max(0.0f, rounding - 1.0f),
                    0,
                    1.0f);
    }

    // 顶部 1px 纸缘柔光
    const float inset = std::max(rounding + 2.0f, 4.0f * scale);
    if (p1.x - p0.x > inset * 2.0f + 2.0f) {
        dl->AddLine(ImVec2(p0.x + inset, p0.y + 2.0f),
                    ImVec2(p1.x - inset, p0.y + 2.0f),
                    pal.col_bevel_highlight,
                    1.0f);
    }

    // 四角 4px 小铜钉
    drawIslandCornerRivets(dl, p0, p1, pal, scale);
}

void drawCardSection(ImDrawList* dl,
                     ImVec2 p0,
                     ImVec2 p1,
                     const ThemePalette& pal,
                     float scale,
                     bool elevated) {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y) {
        return;
    }

    const float half_min = 0.5f * std::min(p1.x - p0.x, p1.y - p0.y);
    const float rounding = std::min(pal.radius_card, half_min);
    const ImU32 fill_col = elevated ? pal.col_surface_low : pal.col_surface;

    dl->AddRectFilled(p0, p1, fill_col, rounding);
    dl->AddRect(p0, p1, pal.col_outline_subtle, rounding, 0, 1.0f);

    if (elevated) {
        const float inset = std::max(rounding + 1.0f, 3.0f * scale);
        if (p1.x - p0.x > inset * 2.0f + 2.0f) {
            dl->AddLine(ImVec2(p0.x + inset, p0.y + 1.0f),
                        ImVec2(p1.x - inset, p0.y + 1.0f),
                        pal.col_bevel_highlight,
                        1.0f);
        }
    }
}

bool iconDockTile(const char* widget_id,
                  IconId icon,
                  const char* short_label,
                  std::string_view hotkey,
                  bool active,
                  bool has_alert,
                  ImU32 alert_col,
                  bool compact_pure_icon,
                  const IconAtlas& icons,
                  const FontManager& fonts,
                  const ThemePalette& pal,
                  float scale) {
    const ImVec2 tile_size = compact_pure_icon
        ? ImVec2(40.0f * scale, 40.0f * scale)
        : ImVec2(50.0f * scale, 50.0f * scale);

    const bool clicked = ImGui::InvisibleButton(widget_id, tile_size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImGuiID item_id = ImGui::GetItemID();

    const float hover_t = stepStorageAnim(item_id ^ 0x51A7u, (hovered || held) ? 1.0f : 0.0f, 16.0f);
    const float active_t = stepStorageAnim(item_id ^ 0xA3C9u, active ? 1.0f : 0.0f, 14.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = pal.radius_control;

    // 纸质微凸方块 #D5BF94 -> hover #C9AF7E -> active 压印凹槽 #BFA06C
    const ImVec4 tile_idle  = rgbaHex(0xD5, 0xBF, 0x94, 1.00f);
    const ImVec4 tile_hover = rgbaHex(0xC9, 0xAF, 0x7E, 1.00f);
    ImVec4 bg_col = lerpColor(tile_idle, tile_hover, hover_t * (held ? 1.0f : 0.90f));
    bg_col = lerpColor(bg_col, pal.accent_container, active_t);
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg_col), rounding);

    // 微凸态顶部纸光 vs 激活压印凹槽顶部内阴影
    if (p1.x - p0.x > 6.0f) {
        if (active_t < 0.5f) {
            dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.0f),
                        ImVec2(p1.x - 2.0f, p0.y + 1.0f),
                        withAlpha(pal.bevel_highlight, pal.bevel_highlight.w * (1.0f - active_t)),
                        1.0f);
        } else {
            dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.5f),
                        ImVec2(p1.x - 2.0f, p0.y + 1.5f),
                        withAlpha(pal.shadow_color, 0.24f * active_t),
                        1.0f);
        }
    }

    // 边框：常态古籍细线 -> 悬停深胡桃 -> 激活加粗 #382416
    const ImVec4 hover_rim = rgbaHex(0x59, 0x3E, 0x24, 0.92f);
    ImVec4 rim = lerpColor(pal.outline_subtle, hover_rim, hover_t);
    rim = lerpColor(rim, pal.outline_strong, active_t);
    const float rim_thick = (active_t > 0.35f) ? 1.5f : 1.0f;
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(rim), rounding, 0, rim_thick);

    // 激活态底部 2.5px 朱砂红印线 (#9C2B22)
    if (active_t > 0.02f) {
        const float bar_h = 2.5f * scale;
        const float margin_x = 2.0f * scale;
        const float full_w = std::max(4.0f, (p1.x - p0.x) - margin_x * 2.0f);
        const float bar_w = std::max(4.0f, full_w * active_t);
        const float cx = (p0.x + p1.x) * 0.5f;
        const float by1 = p1.y - 1.5f;
        const float by0 = by1 - bar_h;
        dl->AddRectFilled(ImVec2(cx - bar_w * 0.5f, by0),
                          ImVec2(cx + bar_w * 0.5f, by1),
                          withAlpha(pal.accent_primary, active_t),
                          0.5f);
    }

    // 单色木刻图标与短标签：纯铁胆墨 #24170E，悬停/激活均清晰锐利不发灰
    const ImU32 ink_u32 = pal.col_text_primary;
    const bool show_label = !compact_pure_icon && short_label != nullptr && short_label[0] != '\0';
    const float icon_sz = compact_pure_icon ? (22.0f * scale) : (20.0f * scale);
    const float icon_x0 = (p0.x + p1.x - icon_sz) * 0.5f;
    const float icon_y0 = show_label
        ? (p0.y + 7.0f * scale)
        : ((p0.y + p1.y - icon_sz) * 0.5f);
    icons.drawIcon(dl, icon, ImVec2(icon_x0, icon_y0), ImVec2(icon_x0 + icon_sz, icon_y0 + icon_sz), ink_u32);

    ImFont* cap_font = resolveFont(fonts.captionFont());
    if (show_label && cap_font != nullptr) {
        const float font_sz = cap_font->FontSize;
        const ImVec2 text_sz = cap_font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, short_label);
        const float tx = (p0.x + p1.x - text_sz.x) * 0.5f;
        const float ty = p1.y - text_sz.y - 6.0f * scale;
        dl->AddText(cap_font, font_sz, ImVec2(tx, ty), ink_u32, short_label);
    }

    // 左上角热键小标 (#66492A)
    if (!hotkey.empty() && cap_font != nullptr) {
        const float hk_sz = cap_font->FontSize * 0.82f;
        const ImVec4 hk_base = rgbaHex(0x66, 0x49, 0x2A, 0.96f);
        const ImVec4 hk_col = lerpColor(hk_base, pal.text_primary, std::max(hover_t * 0.45f, active_t * 0.65f));
        dl->AddText(cap_font,
                    hk_sz,
                    ImVec2(p0.x + 4.0f * scale, p0.y + 2.0f * scale),
                    ImGui::ColorConvertFloat4ToU32(hk_col),
                    hotkey.data(),
                    hotkey.data() + hotkey.size());
    }

    // 右上角语义告警圆点
    if (has_alert) {
        const ImVec2 dot_c(p1.x - 6.5f * scale, p0.y + 6.5f * scale);
        const float dot_r = 3.5f * scale;
        const ImU32 dot_u32 = (alert_col != 0) ? alert_col : pal.col_crisis;
        dl->AddCircleFilled(dot_c, dot_r + 1.2f * scale, pal.col_surface_low, 12);
        dl->AddCircleFilled(dot_c, dot_r, dot_u32, 12);
    }

    return clicked;
}

bool iconActionButton(const char* widget_id,
                      IconId icon,
                      const char* label,
                      bool active,
                      ImU32 accent_col,
                      const IconAtlas& icons,
                      const FontManager& fonts,
                      const ThemePalette& pal,
                      float scale,
                      ImVec2 size) {
    ImFont* font = resolveFont(fonts.bodyFont());
    const float font_sz = (font != nullptr) ? font->FontSize : (15.0f * scale);
    const bool has_icon = (icon != IconId::Count);
    const bool has_label = (label != nullptr && label[0] != '\0');
    const ImVec2 text_sz = (has_label && font != nullptr)
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label)
        : ImVec2(0.0f, 0.0f);

    const float pad_x = 10.0f * scale;
    const float pad_y = 6.0f * scale;
    const float icon_sz = 16.0f * scale;
    const float gap = (has_icon && has_label) ? (6.0f * scale) : 0.0f;

    const float auto_w = pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + text_sz.x;
    const float auto_h = std::max(28.0f * scale, std::max(icon_sz, text_sz.y) + pad_y * 2.0f);
    const ImVec2 btn_size(size.x > 0.0f ? size.x : auto_w, size.y > 0.0f ? size.y : auto_h);

    const bool clicked = ImGui::InvisibleButton(widget_id, btn_size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImGuiID item_id = ImGui::GetItemID();

    const float hover_t = stepStorageAnim(item_id ^ 0x31F3u, (hovered || held) ? 1.0f : 0.0f, 16.0f);
    const float active_t = stepStorageAnim(item_id ^ 0x74D1u, active ? 1.0f : 0.0f, 14.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = std::min(pal.radius_control, (p1.y - p0.y) * 0.4f);

    const bool is_wax_seal = (active && accent_col != 0);
    const ImVec4 paper_idle = rgbaHex(0xD2, 0xBC, 0x90, 1.00f);
    const ImVec4 paper_rim  = rgbaHex(0x59, 0x3E, 0x24, 0.94f);
    const ImVec4 seal_rim   = rgbaHex(0x38, 0x15, 0x10, 0.98f);

    ImVec4 bg = lerpColor(paper_idle, pal.surface_container_high, hover_t * (held ? 1.0f : 0.90f));
    ImVec4 rim = lerpColor(paper_rim, pal.outline_strong, hover_t);
    ImU32 fg_u32 = pal.col_text_primary;
    ImU32 icon_tint = pal.col_text_primary;

    if (is_wax_seal) {
        // 火漆印章实底按钮：实底 accent_col + 深色边 #381510 + 浅米羊皮高对比图文 (#F6EBD4)
        const ImVec4 seal_fill = ImGui::ColorConvertU32ToFloat4(accent_col);
        const ImVec4 seal_hover(std::max(0.0f, seal_fill.x * 0.88f),
                                std::max(0.0f, seal_fill.y * 0.88f),
                                std::max(0.0f, seal_fill.z * 0.88f),
                                1.0f);
        bg = lerpColor(seal_fill, seal_hover, hover_t * 0.65f);
        rim = seal_rim;
        fg_u32 = pal.col_on_seal;
        icon_tint = pal.col_on_seal;
    } else if (active_t > 0.01f) {
        bg = lerpColor(bg, pal.accent_container, active_t);
        rim = lerpColor(rim, pal.outline_strong, active_t);
        fg_u32 = pal.col_on_accent_container;
        icon_tint = pal.col_on_accent_container;
    } else if (!has_label && accent_col != 0) {
        icon_tint = accent_col;
    }

    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), rounding);

    // 顶部 1px 柔光（火漆实底态使用克制微光）
    if (p1.x - p0.x > 6.0f) {
        const ImU32 top_light = is_wax_seal
            ? withAlpha(pal.on_seal, 0.24f)
            : pal.col_bevel_highlight;
        dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.0f),
                    ImVec2(p1.x - 2.0f, p0.y + 1.0f),
                    top_light,
                    1.0f);
    }

    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(rim), rounding, 0, is_wax_seal ? 1.25f : 1.0f);

    const float content_w = (has_icon ? icon_sz : 0.0f) + gap + text_sz.x;
    float cx = (p0.x + p1.x - content_w) * 0.5f;
    const float cy = (p0.y + p1.y) * 0.5f;

    if (has_icon) {
        icons.drawIcon(dl,
                       icon,
                       ImVec2(cx, cy - icon_sz * 0.5f),
                       ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                       icon_tint);
        cx += icon_sz + gap;
    }
    if (has_label && font != nullptr) {
        dl->AddText(font, font_sz, ImVec2(cx, cy - text_sz.y * 0.5f), fg_u32, label);
    }

    return clicked;
}

bool toggleSwitch(const char* widget_id,
                  bool* value,
                  const ThemePalette& pal,
                  float scale) {
    if (value == nullptr) {
        return false;
    }

    const ImVec2 sz(40.0f * scale, 22.0f * scale);
    const bool clicked = ImGui::InvisibleButton(widget_id, sz);
    if (clicked) {
        *value = !(*value);
    }
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiID item_id = ImGui::GetItemID();

    const float on_t = stepStorageAnim(item_id ^ 0x19B5u, *value ? 1.0f : 0.0f, 16.0f);
    const float hover_t = stepStorageAnim(item_id ^ 0x68E2u, hovered ? 1.0f : 0.0f, 16.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float h = p1.y - p0.y;
    const float radius = std::min(pal.radius_control, h * 0.25f);

    // 硬朗矩形黄铜拨片/铁框开关：未开深胡桃 #8C7250 -> 开启松烟绿 #245C34
    const ImVec4 off_track = rgbaHex(0x8C, 0x72, 0x50, 1.00f);
    const ImVec4 on_track  = pal.healthy;
    ImVec4 track = lerpColor(off_track, on_track, on_t);
    if (hover_t > 0.01f) {
        track = lerpColor(track, pal.outline_strong, 0.10f * hover_t);
    }
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(track), radius);
    // 顶部凹槽内阴影
    dl->AddLine(ImVec2(p0.x + 1.5f, p0.y + 1.5f),
                ImVec2(p1.x - 1.5f, p0.y + 1.5f),
                withAlpha(pal.shadow_color, 0.35f),
                1.0f);
    dl->AddRect(p0, p1, pal.col_outline_strong, radius, 0, 1.5f);

    // 方形古铜拨块配 #382416 描边与竖刻纹
    const float pad = 2.5f * scale;
    const float knob_h = std::max(6.0f, h - pad * 2.0f);
    const float knob_w = knob_h;
    const float min_kx = p0.x + pad;
    const float max_kx = p1.x - pad - knob_w;
    const float kx = min_kx + (max_kx - min_kx) * on_t;
    const ImVec2 k0(kx, p0.y + pad);
    const ImVec2 k1(kx + knob_w, p0.y + pad + knob_h);
    const float kr = std::max(1.0f, 1.5f * scale);

    dl->AddRectFilled(ImVec2(k0.x, k0.y + 1.0f * scale),
                      ImVec2(k1.x, k1.y + 1.0f * scale),
                      withAlpha(pal.shadow_color, 0.55f),
                      kr);
    const ImVec4 brass_knob = lerpColor(rgbaHex(0xDF, 0xC4, 0x8E, 1.00f),
                                        rgbaHex(0xEC, 0xD3, 0x9E, 1.00f),
                                        on_t * 0.6f + hover_t * 0.4f);
    dl->AddRectFilled(k0, k1, ImGui::ColorConvertFloat4ToU32(brass_knob), kr);
    dl->AddLine(ImVec2(k0.x + 1.5f, k0.y + 1.0f),
                ImVec2(k1.x - 1.5f, k0.y + 1.0f),
                withAlpha(pal.bevel_highlight, 0.78f),
                1.0f);
    dl->AddRect(k0, k1, pal.col_outline_strong, kr, 0, 1.2f);

    // 中央拨片竖刻线
    const float grip_x = (k0.x + k1.x) * 0.5f;
    dl->AddLine(ImVec2(grip_x, k0.y + knob_h * 0.28f),
                ImVec2(grip_x, k1.y - knob_h * 0.28f),
                withAlpha(pal.outline_strong, 0.65f),
                1.0f);

    return clicked;
}

bool segmentedControl(const char* id_prefix,
                      const char* const* labels,
                      int count,
                      int* current_idx,
                      const ThemePalette& pal,
                      float scale) {
    if (id_prefix == nullptr || labels == nullptr || count <= 0 || current_idx == nullptr) {
        return false;
    }

    const int active_idx = std::clamp(*current_idx, 0, count - 1);
    const float pad_outer = 2.0f * scale;
    const float seg_pad_x = 12.0f * scale;
    const float seg_h = 26.0f * scale;
    const float total_h = seg_h + pad_outer * 2.0f;

    std::vector<float> seg_widths(static_cast<size_t>(count), 0.0f);
    float total_inner_w = 0.0f;
    for (int i = 0; i < count; ++i) {
        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const float w = std::max(48.0f * scale, ImGui::CalcTextSize(lbl).x + seg_pad_x * 2.0f);
        seg_widths[static_cast<size_t>(i)] = w;
        total_inner_w += w;
    }

    const float total_w = total_inner_w + pad_outer * 2.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 track_p0 = origin;
    const ImVec2 track_p1(origin.x + total_w, origin.y + total_h);
    const float outer_r = std::min(pal.radius_control, total_h * 0.25f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // 账簿标签条底槽（硬切角 + 深铁框）
    dl->AddRectFilled(track_p0, track_p1, pal.col_surface, outer_r);

    bool changed = false;
    ImGui::PushID(id_prefix);
    ImGui::BeginGroup();
    float cur_x = origin.x + pad_outer;
    for (int i = 0; i < count; ++i) {
        const float w = seg_widths[static_cast<size_t>(i)];
        const ImVec2 seg_p0(cur_x, origin.y + pad_outer);
        const ImVec2 seg_p1(cur_x + w, origin.y + pad_outer + seg_h);

        ImGui::SetCursorScreenPos(seg_p0);
        char seg_id[96];
        std::snprintf(seg_id, sizeof(seg_id), "%s##seg_%d", (labels[i] != nullptr) ? labels[i] : "", i);
        if (ImGui::InvisibleButton(seg_id, ImVec2(w, seg_h))) {
            if (*current_idx != i) {
                *current_idx = i;
                changed = true;
            }
        }
        const bool hovered = ImGui::IsItemHovered();
        const bool is_sel = (i == active_idx);

        if (is_sel) {
            // 当前选中段：压印凹槽 + 底部朱砂红印条
            dl->AddRectFilled(seg_p0, seg_p1, pal.col_accent_container, 1.0f);
            dl->AddLine(ImVec2(seg_p0.x, seg_p0.y + 0.5f),
                        ImVec2(seg_p1.x, seg_p0.y + 0.5f),
                        withAlpha(pal.shadow_color, 0.25f),
                        1.0f);
            const float stripe_h = 2.5f * scale;
            dl->AddRectFilled(ImVec2(seg_p0.x + 1.0f, seg_p1.y - stripe_h),
                              ImVec2(seg_p1.x - 1.0f, seg_p1.y),
                              pal.col_accent_primary,
                              0.0f);
        } else if (hovered) {
            dl->AddRectFilled(seg_p0, seg_p1, pal.col_surface_high, 1.0f);
        }

        if (i > 0) {
            dl->AddLine(ImVec2(cur_x, origin.y + pad_outer + 2.0f * scale),
                        ImVec2(cur_x, origin.y + pad_outer + seg_h - 2.0f * scale),
                        pal.col_outline_subtle,
                        1.0f);
        }

        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const ImVec2 text_sz = ImGui::CalcTextSize(lbl);
        const ImVec2 text_pos(cur_x + (w - text_sz.x) * 0.5f,
                              origin.y + pad_outer + (seg_h - text_sz.y) * 0.5f);
        const ImU32 text_col = is_sel
            ? pal.col_on_accent_container
            : (hovered ? pal.col_text_primary : pal.col_text_secondary);
        dl->AddText(text_pos, text_col, lbl);

        cur_x += w;
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + total_h));
    ImGui::Dummy(ImVec2(total_w, 0.0f));
    ImGui::EndGroup();
    ImGui::PopID();

    dl->AddRect(track_p0, track_p1, pal.col_outline_strong, outer_r, 0, 1.0f);

    return changed;
}

bool filterChip(const char* widget_id,
                const char* label,
                bool selected,
                const ThemePalette& pal,
                float scale,
                IconId icon,
                const IconAtlas* icons) {
    const char* text = (label != nullptr) ? label : "";
    const bool has_icon = (icon != IconId::Count && icons != nullptr);
    const float icon_sz = 13.0f * scale;
    const float gap = (has_icon && text[0] != '\0') ? (5.0f * scale) : 0.0f;
    const float pad_x = 10.0f * scale;
    const float chip_h = 24.0f * scale;
    const ImVec2 text_sz = ImGui::CalcTextSize(text);
    const float chip_w = pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + text_sz.x;

    const bool clicked = ImGui::InvisibleButton(widget_id, ImVec2(chip_w, chip_h));
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiID item_id = ImGui::GetItemID();

    const float hover_t = stepStorageAnim(item_id ^ 0x4C2Au, hovered ? 1.0f : 0.0f, 16.0f);
    const float sel_t = stepStorageAnim(item_id ^ 0x8F1Eu, selected ? 1.0f : 0.0f, 14.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = std::min(pal.radius_chip, chip_h * 0.25f);

    const ImVec4 chip_idle = rgbaHex(0xD2, 0xBC, 0x90, 1.00f);
    ImVec4 bg = lerpColor(chip_idle, pal.surface_container_high, hover_t);
    bg = lerpColor(bg, pal.accent_container, sel_t);
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), rounding);

    ImVec4 rim = lerpColor(pal.outline_subtle, rgbaHex(0x59, 0x3E, 0x24, 0.92f), hover_t);
    rim = lerpColor(rim, pal.outline_strong, sel_t);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(rim), rounding, 0, (sel_t > 0.35f) ? 1.25f : 1.0f);

    if (sel_t > 0.05f) {
        const float bar_h = 2.0f * scale;
        dl->AddRectFilled(ImVec2(p0.x + 1.5f, p1.y - bar_h - 0.5f),
                          ImVec2(p1.x - 1.5f, p1.y - 0.5f),
                          withAlpha(pal.accent_primary, sel_t),
                          0.0f);
    }

    ImVec4 fg = lerpColor(pal.text_secondary, pal.text_primary, hover_t);
    fg = lerpColor(fg, pal.on_accent_container, sel_t);
    const ImU32 fg_u32 = ImGui::ColorConvertFloat4ToU32(fg);

    float cx = p0.x + pad_x;
    const float cy = (p0.y + p1.y) * 0.5f;
    if (has_icon) {
        icons->drawIcon(dl,
                        icon,
                        ImVec2(cx, cy - icon_sz * 0.5f),
                        ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                        fg_u32);
        cx += icon_sz + gap;
    }
    if (text[0] != '\0') {
        dl->AddText(ImVec2(cx, cy - text_sz.y * 0.5f), fg_u32, text);
    }

    return clicked;
}

void metricColumn(IconId icon,
                  const char* label,
                  int32_t value,
                  ImU32 value_col,
                  bool pulse_alert,
                  const IconAtlas& icons,
                  const FontManager& fonts,
                  const ThemePalette& pal,
                  float scale) {
    ImFont* cap_font = resolveFont(fonts.captionFont());
    ImFont* num_font = resolveFont(fonts.titleFont());
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);
    const float num_sz = (num_font != nullptr) ? num_font->FontSize : (17.5f * scale);

    char val_buf[32];
    std::snprintf(val_buf, sizeof(val_buf), "%d", static_cast<int>(value));
    const char* lbl = (label != nullptr) ? label : "";

    const bool has_icon = (icon != IconId::Count);
    const float icon_sz = 12.0f * scale;
    const float icon_gap = (has_icon && lbl[0] != '\0') ? (4.0f * scale) : 0.0f;

    const ImVec2 lbl_sz = (cap_font != nullptr && lbl[0] != '\0')
        ? cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, lbl)
        : ImVec2(0.0f, cap_sz);
    const ImVec2 num_sz_px = (num_font != nullptr)
        ? num_font->CalcTextSizeA(num_sz, FLT_MAX, 0.0f, val_buf)
        : ImGui::CalcTextSize(val_buf);

    const float pad_x = 6.0f * scale;
    const float pad_y = 2.0f * scale;
    const float row_gap = 1.0f * scale;
    const float top_w = (has_icon ? icon_sz : 0.0f) + icon_gap + lbl_sz.x;
    const float top_h = std::max(icon_sz, lbl_sz.y);
    const float col_w = std::max(top_w, num_sz_px.x) + pad_x * 2.0f;
    const float col_h = top_h + row_gap + num_sz_px.y + pad_y * 2.0f;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + col_w, p0.y + col_h);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImU32 effective_val_col = pulse_alert
        ? ((value_col != 0) ? value_col : pal.col_crisis)
        : ((value_col != 0) ? value_col : pal.col_text_primary);

    // 告警态：朱砂红印底框与朱砂红图标/数字
    if (pulse_alert) {
        const float wave = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.5f);
        const ImVec4 bg_f = lerpColor(pal.crisis_container, pal.surface_container, 0.25f * (1.0f - wave));
        dl->AddRectFilled(p0, p1, withAlpha(bg_f, 0.88f + 0.10f * wave), pal.radius_control);
        dl->AddRect(p0, p1, withAlpha(pal.crisis, 0.65f + 0.30f * wave), pal.radius_control, 0, 1.0f);
    }

    // 上排：单色木刻小图标 + 账簿次要标签（居中）
    float top_x = p0.x + (col_w - top_w) * 0.5f;
    const float top_y = p0.y + pad_y;
    if (has_icon) {
        const ImU32 icon_tint = pulse_alert ? effective_val_col : pal.col_text_primary;
        const float iy = top_y + (top_h - icon_sz) * 0.5f;
        icons.drawIcon(dl, icon, ImVec2(top_x, iy), ImVec2(top_x + icon_sz, iy + icon_sz), icon_tint);
        top_x += icon_sz + icon_gap;
    }
    if (lbl[0] != '\0' && cap_font != nullptr) {
        const ImU32 lbl_col = pulse_alert ? pal.col_crisis : pal.col_text_secondary;
        dl->AddText(cap_font,
                    cap_sz,
                    ImVec2(top_x, top_y + (top_h - lbl_sz.y) * 0.5f),
                    lbl_col,
                    lbl);
    }

    // 下排：高对比铁胆墨/语义大数字（居中）
    const float num_x = p0.x + (col_w - num_sz_px.x) * 0.5f;
    const float num_y = top_y + top_h + row_gap;
    if (num_font != nullptr) {
        dl->AddText(num_font, num_sz, ImVec2(num_x, num_y), effective_val_col, val_buf);
    } else {
        dl->AddText(ImVec2(num_x, num_y), effective_val_col, val_buf);
    }

    ImGui::Dummy(ImVec2(col_w, col_h));
}

namespace {

size_t nextUtf8Boundary(std::string_view sv, size_t pos) noexcept {
    if (pos >= sv.size()) {
        return sv.size();
    }
    ++pos;
    while (pos < sv.size() && (static_cast<unsigned char>(sv[pos]) & 0xC0u) == 0x80u) {
        ++pos;
    }
    return pos;
}

std::string ellipsizeUtf8(ImFont* font, float font_sz, std::string_view text, float max_w) {
    if (text.empty() || max_w <= 2.0f) {
        return {};
    }
    if (font == nullptr) {
        return std::string(text);
    }
    if (font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x <= max_w) {
        return std::string(text);
    }
    constexpr std::string_view kEllipsis = "...";
    const float ell_w = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, kEllipsis.data(),
                                            kEllipsis.data() + kEllipsis.size()).x;
    if (ell_w >= max_w) {
        return {};
    }
    const float budget = max_w - ell_w;
    size_t best_end = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t next = nextUtf8Boundary(text, pos);
        const float w = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + next).x;
        if (w > budget) {
            break;
        }
        best_end = next;
        pos = next;
    }
    std::string out(text.substr(0, best_end));
    out.append(kEllipsis);
    return out;
}

void drawCenteredTwoLineLabel(ImDrawList* dl,
                              ImFont* font,
                              float font_sz,
                              std::string_view text,
                              float center_x,
                              float y0,
                              float max_w,
                              ImU32 col) {
    if (dl == nullptr || font == nullptr || text.empty() || max_w <= 4.0f) {
        return;
    }
    const ImVec2 full_sz = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
    if (full_sz.x <= max_w) {
        dl->AddText(font, font_sz, ImVec2(center_x - full_sz.x * 0.5f, y0), col,
                    text.data(), text.data() + text.size());
        return;
    }

    // 拆第一行（优先在空格边界折行，无空格则按 UTF-8 码点边界截断）
    size_t fit_end = 0;
    size_t last_space = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t next = nextUtf8Boundary(text, pos);
        const float w = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + next).x;
        if (w > max_w) {
            break;
        }
        fit_end = next;
        if (text[pos] == ' ') {
            last_space = pos;
        }
        pos = next;
    }
    if (fit_end == 0) {
        fit_end = nextUtf8Boundary(text, 0);
    }

    size_t line1_end = (last_space > 0) ? last_space : fit_end;
    size_t line2_start = (last_space > 0) ? (last_space + 1) : fit_end;
    while (line2_start < text.size() && text[line2_start] == ' ') {
        ++line2_start;
    }

    const std::string_view line1 = text.substr(0, line1_end);
    const std::string line2 = ellipsizeUtf8(font, font_sz, text.substr(line2_start), max_w);

    const ImVec2 sz1 = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, line1.data(), line1.data() + line1.size());
    dl->AddText(font, font_sz, ImVec2(center_x - sz1.x * 0.5f, y0), col,
                line1.data(), line1.data() + line1.size());
    if (!line2.empty()) {
        const ImVec2 sz2 = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, line2.c_str());
        const float line_h = font_sz * 1.08f;
        dl->AddText(font, font_sz, ImVec2(center_x - sz2.x * 0.5f, y0 + line_h), col, line2.c_str());
    }
}

ImU32 qualityFrameColor(int32_t quality, const ThemePalette& pal) noexcept {
    switch (std::clamp(quality, 0, 6)) {
        case 0: return pal.col_outline_subtle;           // 普通
        case 1: return IM_COL32(0x3B, 0x6E, 0x45, 0xFF); // 精良（苔绿）
        case 2: return IM_COL32(0x26, 0x4E, 0x73, 0xFF); // 优良（靛蓝）
        case 3: return IM_COL32(0x6C, 0x38, 0x7A, 0xFF); // 卓越（矿紫）
        case 4: return IM_COL32(0xB8, 0x67, 0x16, 0xFF); // 杰出（琥珀）
        case 5: return IM_COL32(0xC2, 0x8A, 0x14, 0xFF); // 大师（辉金）
        case 6: return pal.col_accent_primary;           // 传世神器（朱砂）
        default: return pal.col_outline_subtle;
    }
}

} // namespace

// ============================================================================
// 1) 实体顶部 Hero 名片卡片
// ============================================================================

EntityHeroLayout drawEntityHeroHeader(const EntityHeroSpec& spec,
                                      const IconAtlas& icons,
                                      const FontManager& fonts,
                                      const ThemePalette& pal,
                                      float scale,
                                      float width) {
    EntityHeroLayout layout{};
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float card_w = (width > 0.0f) ? width : std::max(240.0f * scale, avail_w);

    ImFont* title_font = resolveFont(fonts.titleFont());
    ImFont* cap_font = resolveFont(fonts.captionFont());
    const float title_sz = (title_font != nullptr) ? title_font->FontSize : (18.0f * scale);
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (12.0f * scale);

    const float pad_x = 12.0f * scale;
    const float pad_y = 10.0f * scale;
    const float portrait_sz = 56.0f * scale;
    const float gap = 12.0f * scale;

    const bool has_subtitle = (spec.subtitle != nullptr && spec.subtitle[0] != '\0');
    const int badge_cnt = std::clamp(spec.badge_count, 0, 3);
    const float pill_h = cap_sz + 6.0f * scale;
    const float text_stack_h = title_sz +
                               (has_subtitle ? (3.0f * scale + cap_sz) : 0.0f) +
                               (badge_cnt > 0 ? (5.0f * scale + pill_h) : 0.0f);
    const float content_h = std::max(portrait_sz, text_stack_h);
    const float card_h = content_h + pad_y * 2.0f;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + card_w, p0.y + card_h);
    layout.card_min = p0;
    layout.card_max = p1;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawCardSection(dl, p0, p1, pal, scale, true);
    drawParchmentGrainOverlay(dl, p0, p1, pal, IM_COL32(255, 255, 255, 38));
    // 顶部古铜装饰细线
    if (card_w > 16.0f * scale) {
        dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 2.0f),
                    ImVec2(p1.x - 2.0f, p0.y + 2.0f),
                    withAlpha(pal.brass_rim, 0.72f),
                    1.0f);
    }

    // 左侧肖像/建筑图框 + 状态边框色环
    const float frame_x0 = p0.x + pad_x;
    const float frame_y0 = p0.y + (card_h - portrait_sz) * 0.5f;
    const ImVec2 fp0(frame_x0, frame_y0);
    const ImVec2 fp1(frame_x0 + portrait_sz, frame_y0 + portrait_sz);
    const ImU32 ring_col = (spec.status_ring_col != 0) ? spec.status_ring_col : pal.col_brass_rim;

    dl->AddRectFilled(fp0, fp1, pal.col_surface, pal.radius_control);
    const float art_pad = 3.0f * scale;
    const ImVec2 ap0(fp0.x + art_pad, fp0.y + art_pad);
    const ImVec2 ap1(fp1.x - art_pad, fp1.y - art_pad);
    if (spec.portrait != PortraitSpriteId::Count) {
        icons.drawPortrait(dl, spec.portrait, ap0, ap1, IM_COL32_WHITE);
    } else if (spec.building != BuildingSpriteId::Count) {
        icons.drawBuildingIcon(dl, spec.building, ap0, ap1, IM_COL32_WHITE);
    } else if (spec.fallback_icon != IconId::Count) {
        icons.drawIcon(dl, spec.fallback_icon, ap0, ap1, pal.col_text_primary);
    }
    dl->AddRect(fp0, fp1, ring_col, pal.radius_control, 0, 2.0f);
    dl->AddRect(ImVec2(fp0.x - 1.0f, fp0.y - 1.0f),
                ImVec2(fp1.x + 1.0f, fp1.y + 1.0f),
                withAlpha(pal.outline_strong, 0.68f),
                pal.radius_control + 0.5f,
                0,
                1.0f);

    // 右侧操作区可用矩形（保证窄卡下不会出现 action_max < action_min 的反向矩形）
    const float action_w = (spec.action_area_width > 0.0f)
        ? std::min(spec.action_area_width, std::max(0.0f, card_w - pad_x * 2.0f - portrait_sz - gap * 2.0f))
        : std::clamp(card_w * 0.28f, 92.0f * scale, 180.0f * scale);
    const float action_x_limit = std::max(p0.x, p1.x - pad_x);
    const float action_x0 = std::min(action_x_limit, std::max(fp1.x + gap, action_x_limit - action_w));
    const float action_y0 = p0.y + pad_y;
    const float action_y1 = std::max(action_y0, p1.y - pad_y);
    layout.action_min = ImVec2(action_x0, action_y0);
    layout.action_max = ImVec2(std::max(action_x0, action_x_limit), action_y1);

    // 中间信息列（主标题 + 副标题 + 最多 3 枚语义微标胶囊）
    const float mid_x0 = fp1.x + gap;
    const float mid_x1 = std::max(mid_x0, layout.action_min.x - gap);
    const float mid_w = mid_x1 - mid_x0;
    float cur_y = p0.y + (card_h - text_stack_h) * 0.5f;

    if (mid_w > 12.0f * scale) {
        if (spec.title != nullptr && spec.title[0] != '\0' && title_font != nullptr) {
            const std::string t = ellipsizeUtf8(title_font, title_sz, spec.title, mid_w);
            if (!t.empty()) {
                dl->AddText(title_font, title_sz, ImVec2(mid_x0, cur_y), pal.col_text_primary, t.c_str());
            }
        }
        cur_y += title_sz;

        if (has_subtitle && cap_font != nullptr) {
            cur_y += 3.0f * scale;
            const std::string sub = ellipsizeUtf8(cap_font, cap_sz, spec.subtitle, mid_w);
            if (!sub.empty()) {
                dl->AddText(cap_font, cap_sz, ImVec2(mid_x0, cur_y), pal.col_text_secondary, sub.c_str());
            }
            cur_y += cap_sz;
        }

        if (badge_cnt > 0) {
            cur_y += 5.0f * scale;
            float bx = mid_x0;
            if (cap_font != nullptr) {
                ImGui::PushFont(cap_font);
            }
            for (int i = 0; i < badge_cnt; ++i) {
                const HeroBadgeSpec& b = spec.badges[static_cast<size_t>(i)];
                if (b.text == nullptr || b.text[0] == '\0') {
                    continue;
                }
                const float expected_pill_w = std::ceil(ImGui::CalcTextSize(b.text).x + 12.0f * scale);
                if (std::floor(bx) + expected_pill_w > mid_x1) {
                    break;
                }
                const ImU32 b_col = (b.accent_col != 0) ? b.accent_col : pal.col_brass_rim;
                ImVec2 pill_sz(0.0f, 0.0f);
                drawStatusPill(dl, ImVec2(bx, cur_y), b.text, b_col, pal, scale, &pill_sz);
                bx += pill_sz.x + 5.0f * scale;
            }
            if (cap_font != nullptr) {
                ImGui::PopFont();
            }
        }
    }

    ImGui::Dummy(ImVec2(card_w, card_h));
    return layout;
}

// ============================================================================
// 2) 可点击图文方卡
// ============================================================================

bool visualCardTile(const char* widget_id,
                    const VisualCardSpec& spec,
                    const IconAtlas& icons,
                    const FontManager& fonts,
                    const ThemePalette& pal,
                    float scale) {
    const ImVec2 card_sz(
        spec.size.x > 0.0f ? spec.size.x : (86.0f * scale),
        spec.size.y > 0.0f ? spec.size.y : (82.0f * scale));

    const bool clicked = ImGui::InvisibleButton(widget_id, card_sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImGuiID item_id = ImGui::GetItemID();

    const float hover_t = stepStorageAnim(item_id ^ 0x2D91u, (hovered || held) ? 1.0f : 0.0f, 16.0f);
    const float active_t = stepStorageAnim(item_id ^ 0x6F3Du, spec.active ? 1.0f : 0.0f, 14.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = pal.radius_card;

    // 常态微凸纸面 -> 悬停暖金 -> 激活压印凹槽 + 2px 朱砂边框
    const ImVec4 bg_idle  = rgbaHex(0xD5, 0xBF, 0x94, 1.00f);
    const ImVec4 bg_hover = rgbaHex(0xD4, 0xB4, 0x75, 1.00f);
    ImVec4 bg = lerpColor(bg_idle, bg_hover, hover_t * (held ? 1.0f : 0.90f));
    bg = lerpColor(bg, pal.accent_container, active_t);
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), rounding);

    // 微凸柔光 vs 压印内影
    if (card_sz.x > 8.0f) {
        if (active_t < 0.5f) {
            dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.0f),
                        ImVec2(p1.x - 2.0f, p0.y + 1.0f),
                        withAlpha(pal.bevel_highlight, pal.bevel_highlight.w * (1.0f - active_t)),
                        1.0f);
        } else {
            dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.5f),
                        ImVec2(p1.x - 2.0f, p0.y + 1.5f),
                        withAlpha(pal.shadow_color, 0.26f * active_t),
                        1.0f);
        }
    }

    // 边框：常态古铜细线 -> 悬停深胡桃 -> 激活 2px 朱砂红 (#9C2B22)
    if (spec.active) {
        dl->AddRect(p0, p1, pal.col_accent_primary, rounding, 0, 2.0f);
    } else {
        const ImVec4 rim = lerpColor(pal.outline_subtle, rgbaHex(0x59, 0x3E, 0x24, 0.96f), hover_t);
        dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(rim), rounding, 0, hover_t > 0.35f ? 1.25f : 1.0f);
    }

    // 上方居中图案（三选一）
    ImFont* cap_font = resolveFont(fonts.captionFont());
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);
    const bool has_label = (spec.label != nullptr && spec.label[0] != '\0');
    const float label_band_h = has_label ? (cap_sz * 2.15f + 6.0f * scale) : 0.0f;
    const float art_avail_h = std::max(16.0f * scale, card_sz.y - label_band_h - 10.0f * scale);
    const float art_sz = std::min(38.0f * scale, std::min(card_sz.x - 16.0f * scale, art_avail_h));
    const float art_x0 = (p0.x + p1.x - art_sz) * 0.5f;
    const float art_y0 = has_label
        ? (p0.y + 7.0f * scale + (art_avail_h - art_sz) * 0.5f)
        : ((p0.y + p1.y - art_sz) * 0.5f);
    const ImVec2 a0(art_x0, art_y0);
    const ImVec2 a1(art_x0 + art_sz, art_y0 + art_sz);

    if (spec.building_sprite != BuildingSpriteId::Count) {
        icons.drawBuildingIcon(dl, spec.building_sprite, a0, a1, IM_COL32_WHITE);
    } else if (spec.item_zone_sprite != ItemZoneSpriteId::Count) {
        icons.drawItemZoneIcon(dl, spec.item_zone_sprite, a0, a1, IM_COL32_WHITE);
    } else if (spec.icon != IconId::Count) {
        icons.drawIcon(dl, spec.icon, a0, a1, pal.col_text_primary);
    }

    // 下方 1~2 行省略居中标题
    if (has_label && cap_font != nullptr) {
        const float text_y0 = p1.y - label_band_h + 2.0f * scale;
        const float max_text_w = std::max(12.0f, card_sz.x - 8.0f * scale);
        drawCenteredTwoLineLabel(dl,
                                 cap_font,
                                 cap_sz,
                                 spec.label,
                                 (p0.x + p1.x) * 0.5f,
                                 text_y0,
                                 max_text_w,
                                 pal.col_text_primary);
    }

    // 右上微角标（如 "3×3"）
    if (spec.corner_badge != nullptr && spec.corner_badge[0] != '\0' && cap_font != nullptr) {
        const float b_sz = cap_sz * 0.82f;
        const ImVec2 tsz = cap_font->CalcTextSizeA(b_sz, FLT_MAX, 0.0f, spec.corner_badge);
        const float bpx = 3.5f * scale;
        const float bpy = 1.5f * scale;
        const ImVec2 bp1(p1.x - 3.0f * scale, p0.y + 3.0f * scale + tsz.y + bpy * 2.0f);
        const ImVec2 bp0(bp1.x - tsz.x - bpx * 2.0f, p0.y + 3.0f * scale);
        dl->AddRectFilled(bp0, bp1, withAlpha(pal.surface_container_low, 0.94f), 1.5f * scale);
        dl->AddRect(bp0, bp1, withAlpha(pal.brass_rim, 0.85f), 1.5f * scale, 0, 1.0f);
        dl->AddText(cap_font, b_sz, ImVec2(bp0.x + bpx, bp0.y + bpy), pal.col_text_secondary, spec.corner_badge);
    }

    // 左下语义状态圆点
    if (spec.has_status_dot) {
        const ImVec2 dot_c(p0.x + 7.5f * scale, p1.y - 7.5f * scale);
        const float dot_r = 3.5f * scale;
        const ImU32 dot_col = (spec.status_dot_col != 0) ? spec.status_dot_col : pal.col_healthy;
        dl->AddCircleFilled(dot_c, dot_r + 1.1f * scale, pal.col_surface_low, 12);
        dl->AddCircleFilled(dot_c, dot_r, dot_col, 12);
    }

    return clicked;
}

// ============================================================================
// 3) RPG 装备纸娃娃单格（40x40 * scale）
// ============================================================================

bool paperDollSlot(const char* widget_id,
                   const PaperDollSlotSpec& spec,
                   const IconAtlas& icons,
                   const FontManager& fonts,
                   const ThemePalette& pal,
                   float scale) {
    const ImVec2 slot_sz(40.0f * scale, 40.0f * scale);
    const bool clicked = ImGui::InvisibleButton(widget_id, slot_sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImGuiID item_id = ImGui::GetItemID();

    const float hover_t = stepStorageAnim(item_id ^ 0x4A7Bu, (hovered || held) ? 1.0f : 0.0f, 16.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = pal.radius_control;

    // 凹槽底板：空槽偏暗压印，已装备偏暖亮
    const ImVec4 empty_bg = rgbaHex(0xC5, 0xAE, 0x84, 0.96f);
    const ImVec4 equip_bg = rgbaHex(0xD8, 0xC4, 0x9C, 1.00f);
    ImVec4 bg = spec.equipped ? equip_bg : empty_bg;
    if (hover_t > 0.01f) {
        bg = lerpColor(bg, rgbaHex(0xE8, 0xD2, 0xA0, 1.00f), hover_t * 0.55f);
    }
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), rounding);

    // 凹槽顶部内阴影
    dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 1.5f),
                ImVec2(p1.x - 2.0f, p0.y + 1.5f),
                withAlpha(pal.shadow_color, 0.28f),
                1.0f);
    dl->AddLine(ImVec2(p0.x + 1.5f, p0.y + 2.0f),
                ImVec2(p0.x + 1.5f, p1.y - 2.0f),
                withAlpha(pal.shadow_color, 0.20f),
                1.0f);

    // 图标区域（为底部 3px 磨损进度条留出空间）
    const float bar_h = 3.0f * scale;
    const float icon_pad = 5.0f * scale;
    const float icon_bottom_reserve = spec.equipped ? (bar_h + 4.0f * scale) : icon_pad;
    const float icon_box_h = std::max(12.0f, slot_sz.y - icon_pad - icon_bottom_reserve);
    const float icon_sz = std::min(slot_sz.x - icon_pad * 2.0f, icon_box_h);
    const float ix0 = (p0.x + p1.x - icon_sz) * 0.5f;
    const float iy0 = p0.y + icon_pad + (icon_box_h - icon_sz) * 0.5f;
    const ImVec2 ip0(ix0, iy0);
    const ImVec2 ip1(ix0 + icon_sz, iy0 + icon_sz);

    if (spec.equipped) {
        const ItemZoneSpriteId spr = (spec.item_icon != ItemZoneSpriteId::Count)
            ? spec.item_icon
            : spec.slot_silhouette;
        if (spr != ItemZoneSpriteId::Count) {
            icons.drawItemZoneIcon(dl, spr, ip0, ip1, IM_COL32_WHITE);
        }
    } else if (spec.slot_silhouette != ItemZoneSpriteId::Count) {
        // 空槽淡墨剪影
        const ImU32 sil_tint = withAlpha(pal.text_tertiary, 0.44f + 0.16f * hover_t);
        icons.drawItemZoneIcon(dl, spec.slot_silhouette, ip0, ip1, sil_tint);
    }

    // 底部 3px 磨损进度条（仅已装备时绘制）
    if (spec.equipped) {
        float rem = spec.wear_ratio;
        if (rem < 0.0f) {
            switch (std::clamp(spec.wear, 0, 3)) {
                case 0: rem = 1.00f; break;
                case 1: rem = 0.68f; break;
                case 2: rem = 0.36f; break;
                default: rem = 0.12f; break;
            }
        }
        rem = std::clamp(rem, 0.0f, 1.0f);
        const float inset_x = 3.0f * scale;
        const ImVec2 bp0(p0.x + inset_x, p1.y - inset_x - bar_h);
        const ImVec2 bp1(p1.x - inset_x, p1.y - inset_x);
        dl->AddRectFilled(bp0, bp1, withAlpha(pal.outline_strong, 0.25f), 0.5f);
        const ImU32 wear_col = (rem >= 0.65f) ? pal.col_healthy
                             : (rem >= 0.30f) ? pal.col_warning
                                              : pal.col_crisis;
        const float fill_w = (bp1.x - bp0.x) * rem;
        if (fill_w > 0.5f) {
            dl->AddRectFilled(bp0, ImVec2(bp0.x + fill_w, bp1.y), wear_col, 0.5f);
        }
    }

    // 可选角标文字
    if (spec.badge_text != nullptr && spec.badge_text[0] != '\0') {
        ImFont* cap_font = resolveFont(fonts.captionFont());
        if (cap_font != nullptr) {
            const float b_sz = cap_font->FontSize * 0.78f;
            const ImVec2 tsz = cap_font->CalcTextSizeA(b_sz, FLT_MAX, 0.0f, spec.badge_text);
            dl->AddText(cap_font,
                        b_sz,
                        ImVec2(p1.x - tsz.x - 3.0f * scale, p0.y + 2.0f * scale),
                        pal.col_text_primary,
                        spec.badge_text);
        }
    }

    // 悬停暖光高光
    if (hover_t > 0.02f) {
        dl->AddRectFilled(p0, p1, withAlpha(pal.bevel_highlight, 0.24f * hover_t), rounding);
    }

    // 7 档品质色框（大师/神器加粗；神器追加内古铜亮线）
    const int32_t q = std::clamp(spec.quality, 0, 6);
    const ImU32 rim_col = spec.equipped
        ? qualityFrameColor(q, pal)
        : (hover_t > 0.35f ? pal.col_outline_strong : pal.col_outline_subtle);
    const float rim_thick = (spec.equipped && q >= 5) ? 2.0f : (spec.equipped && q >= 2 ? 1.5f : 1.0f);
    dl->AddRect(p0, p1, rim_col, rounding, 0, rim_thick);
    if (spec.equipped && q == 6) {
        dl->AddRect(ImVec2(p0.x + 2.0f, p0.y + 2.0f),
                    ImVec2(p1.x - 2.0f, p1.y - 2.0f),
                    pal.col_brass_rim,
                    std::max(0.0f, rounding - 1.0f),
                    0,
                    1.0f);
    }

    // 选中态外朱砂框
    if (spec.selected) {
        dl->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f),
                    ImVec2(p1.x + 1.0f, p1.y + 1.0f),
                    pal.col_accent_primary,
                    rounding + 0.5f,
                    0,
                    2.0f);
    }

    return clicked;
}

// ============================================================================
// 4) 矮人身体 6 分区交互式矢量轮廓图
// ============================================================================

bool drawBodySilhouetteDiagram(const char* widget_id,
                               const std::array<BodyRegionSeverity, static_cast<size_t>(BodyRegion::Count)>& severities,
                               BodyRegion* selected_region,
                               const ThemePalette& pal,
                               float scale,
                               ImVec2 size,
                               BodyRegion* out_hovered) {
    if (out_hovered != nullptr) {
        *out_hovered = BodyRegion::Count;
    }

    const ImVec2 box_sz(
        size.x > 0.0f ? size.x : (112.0f * scale),
        size.y > 0.0f ? size.y : (136.0f * scale));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 box_p1(origin.x + box_sz.x, origin.y + box_sz.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 账簿内嵌底板
    drawCardSection(dl, origin, box_p1, pal, scale, false);

    // 归一化 6 分区矮人敦实轮廓坐标（相对于 [origin, box_p1]）
    struct RegionRectNorm {
        BodyRegion region;
        const char* id;
        float x0, y0, x1, y1;
        float rounding_frac;
    };
    constexpr std::array<RegionRectNorm, static_cast<size_t>(BodyRegion::Count)> kRegions = {{
        {BodyRegion::Head,     "##BodyHead",     0.35f, 0.07f, 0.65f, 0.30f, 0.38f},
        {BodyRegion::Torso,    "##BodyTorso",    0.29f, 0.32f, 0.71f, 0.67f, 0.14f},
        {BodyRegion::LeftArm,  "##BodyLeftArm",  0.11f, 0.33f, 0.27f, 0.65f, 0.28f},
        {BodyRegion::RightArm, "##BodyRightArm", 0.73f, 0.33f, 0.89f, 0.65f, 0.28f},
        {BodyRegion::LeftLeg,  "##BodyLeftLeg",  0.29f, 0.69f, 0.48f, 0.93f, 0.22f},
        {BodyRegion::RightLeg, "##BodyRightLeg", 0.52f, 0.69f, 0.71f, 0.93f, 0.22f},
    }};

    auto severityColors = [&](BodyRegionSeverity sev, ImVec4& out_fill, ImU32& out_stroke) {
        switch (sev) {
            case BodyRegionSeverity::Healthy:
                out_fill = pal.healthy_container;
                out_stroke = pal.col_healthy;
                break;
            case BodyRegionSeverity::Treated:
                out_fill = pal.info_container;
                out_stroke = pal.col_info;
                break;
            case BodyRegionSeverity::Wounded:
                out_fill = pal.warning_container;
                out_stroke = pal.col_warning;
                break;
            case BodyRegionSeverity::Critical:
                out_fill = pal.crisis_container;
                out_stroke = pal.col_crisis;
                break;
        }
    };

    bool selection_changed = false;
    ImGui::PushID(widget_id != nullptr ? widget_id : "BodySilhouette");
    ImGui::BeginGroup();

    for (const auto& reg : kRegions) {
        const ImVec2 rp0(origin.x + box_sz.x * reg.x0, origin.y + box_sz.y * reg.y0);
        const ImVec2 rp1(origin.x + box_sz.x * reg.x1, origin.y + box_sz.y * reg.y1);
        const ImVec2 rsz(std::max(4.0f, rp1.x - rp0.x), std::max(4.0f, rp1.y - rp0.y));

        ImGui::SetCursorScreenPos(rp0);
        const bool clicked = ImGui::InvisibleButton(reg.id, rsz);
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && out_hovered != nullptr) {
            *out_hovered = reg.region;
        }
        if (clicked && selected_region != nullptr) {
            *selected_region = (*selected_region == reg.region) ? BodyRegion::Count : reg.region;
            selection_changed = true;
        }

        const bool is_selected = (selected_region != nullptr && *selected_region == reg.region);
        const BodyRegionSeverity sev = severities[static_cast<size_t>(reg.region)];
        ImVec4 fill_f{};
        ImU32 stroke_col = pal.col_outline_strong;
        severityColors(sev, fill_f, stroke_col);
        if (hovered) {
            fill_f = lerpColor(fill_f, pal.bevel_highlight, 0.34f);
        }

        const float rad = std::min(rsz.x, rsz.y) * reg.rounding_frac;
        dl->AddRectFilled(rp0, rp1, ImGui::ColorConvertFloat4ToU32(fill_f), rad);

        // 矮人特征细节：头部须髯三角 / 躯干腰带 / 伤处绷带十字
        const ImVec2 rc((rp0.x + rp1.x) * 0.5f, (rp0.y + rp1.y) * 0.5f);
        if (reg.region == BodyRegion::Head) {
            dl->AddTriangleFilled(ImVec2(rc.x - rsz.x * 0.28f, rp1.y - rsz.y * 0.26f),
                                  ImVec2(rc.x + rsz.x * 0.28f, rp1.y - rsz.y * 0.26f),
                                  ImVec2(rc.x, rp1.y + rsz.y * 0.14f),
                                  withAlpha(pal.outline_strong, 0.32f));
        } else if (reg.region == BodyRegion::Torso) {
            const float belt_y = rp1.y - rsz.y * 0.22f;
            dl->AddLine(ImVec2(rp0.x + 2.0f, belt_y), ImVec2(rp1.x - 2.0f, belt_y),
                        withAlpha(pal.outline_strong, 0.35f), std::max(1.2f, 1.8f * scale));
        }
        if (sev == BodyRegionSeverity::Treated) {
            const float cr = std::min(rsz.x, rsz.y) * 0.22f;
            dl->AddLine(ImVec2(rc.x - cr, rc.y), ImVec2(rc.x + cr, rc.y), pal.col_info, std::max(1.2f, 1.4f * scale));
            dl->AddLine(ImVec2(rc.x, rc.y - cr), ImVec2(rc.x, rc.y + cr), pal.col_info, std::max(1.2f, 1.4f * scale));
        }

        const float rim_thick = is_selected ? 2.2f : (sev == BodyRegionSeverity::Critical || hovered ? 1.8f : 1.2f);
        const ImU32 final_rim = is_selected ? pal.col_accent_primary : stroke_col;
        dl->AddRect(rp0, rp1, final_rim, rad, 0, rim_thick);
    }

    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + box_sz.y));
    ImGui::Dummy(ImVec2(box_sz.x, 0.0f));
    ImGui::EndGroup();
    ImGui::PopID();

    return selection_changed;
}

// ============================================================================
// 5) 语义诊断提示条
// ============================================================================

bool calloutBanner(const char* widget_id,
                   AlertSeverity severity,
                   IconId icon,
                   const char* message,
                   const IconAtlas& icons,
                   const FontManager& fonts,
                   const ThemePalette& pal,
                   float scale,
                   const char* action_label,
                   bool primary_action_seal,
                   float width) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float banner_w = (width > 0.0f) ? width : std::max(180.0f * scale, avail_w);

    ImVec4 bg_f = pal.info_container;
    ImVec4 accent_f = pal.info;
    IconId effective_icon = icon;
    switch (severity) {
        case AlertSeverity::Crisis:
            bg_f = pal.crisis_container;
            accent_f = pal.crisis;
            if (effective_icon == IconId::Count) effective_icon = IconId::AlertCrisis;
            break;
        case AlertSeverity::Warning:
            bg_f = pal.warning_container;
            accent_f = pal.warning;
            if (effective_icon == IconId::Count) effective_icon = IconId::AlertWarning;
            break;
        case AlertSeverity::Info:
        default:
            bg_f = pal.info_container;
            accent_f = pal.info;
            if (effective_icon == IconId::Count) effective_icon = IconId::AlertInfo;
            break;
    }
    const ImU32 accent_u32 = ImGui::ColorConvertFloat4ToU32(accent_f);

    ImFont* body_font = resolveFont(fonts.bodyFont());
    const float body_sz = (body_font != nullptr) ? body_font->FontSize : (14.0f * scale);
    const char* msg = (message != nullptr) ? message : "";

    const float bar_w = 4.0f * scale;
    const float pad_x = 10.0f * scale;
    const float pad_y = 8.0f * scale;
    const float icon_sz = 18.0f * scale;
    const float gap = 8.0f * scale;

    const bool has_action = (action_label != nullptr && action_label[0] != '\0');
    ImVec2 btn_sz(0.0f, 0.0f);
    if (has_action) {
        const ImVec2 lbl_sz = (body_font != nullptr)
            ? body_font->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, action_label)
            : ImGui::CalcTextSize(action_label);
        btn_sz.x = std::min(banner_w * 0.42f, lbl_sz.x + 20.0f * scale);
        btn_sz.y = std::max(26.0f * scale, lbl_sz.y + 10.0f * scale);
    }

    const float text_x_off = bar_w + pad_x + icon_sz + gap;
    const float right_reserve = has_action ? (gap + btn_sz.x + pad_x) : pad_x;
    const float text_w = std::max(40.0f * scale, banner_w - text_x_off - right_reserve);
    const ImVec2 text_sz = (body_font != nullptr && msg[0] != '\0')
        ? body_font->CalcTextSizeA(body_sz, FLT_MAX, text_w, msg)
        : ImVec2(0.0f, body_sz);

    const float inner_h = std::max(std::max(icon_sz, text_sz.y), btn_sz.y);
    const float banner_h = std::max(34.0f * scale, inner_h + pad_y * 2.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + banner_w, p0.y + banner_h);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg_f), pal.radius_card);
    dl->AddRectFilled(p0, ImVec2(p0.x + bar_w, p1.y), accent_u32, pal.radius_card, ImDrawFlags_RoundCornersLeft);
    dl->AddRect(p0, p1, withAlpha(accent_f, 0.58f), pal.radius_card, 0, 1.0f);

    // 左侧图标
    const float icon_x = p0.x + bar_w + pad_x;
    const float icon_y = p0.y + (banner_h - icon_sz) * 0.5f;
    icons.drawIcon(dl, effective_icon, ImVec2(icon_x, icon_y), ImVec2(icon_x + icon_sz, icon_y + icon_sz), accent_u32);

    // 中部诊断短句（自动换行）
    if (msg[0] != '\0' && body_font != nullptr) {
        const float ty = p0.y + (banner_h - text_sz.y) * 0.5f;
        dl->AddText(body_font, body_sz, ImVec2(p0.x + text_x_off, ty), pal.col_text_primary,
                    msg, nullptr, text_w);
    }

    bool action_clicked = false;
    ImGui::PushID(widget_id != nullptr ? widget_id : "CalloutBanner");
    ImGui::BeginGroup();
    if (has_action) {
        const float bx = p1.x - pad_x - btn_sz.x;
        const float by = p0.y + (banner_h - btn_sz.y) * 0.5f;
        const float max_label_w = std::max(0.0f, btn_sz.x - 20.0f * scale);
        const std::string fitted_action = ellipsizeUtf8(body_font, body_sz, action_label, max_label_w);
        ImGui::SetCursorScreenPos(ImVec2(bx, by));
        dl->PushClipRect(ImVec2(bx, by), ImVec2(bx + btn_sz.x, by + btn_sz.y), true);
        action_clicked = iconActionButton("##CalloutAct",
                                          IconId::Count,
                                          fitted_action.c_str(),
                                          primary_action_seal,
                                          primary_action_seal ? accent_u32 : 0,
                                          icons,
                                          fonts,
                                          pal,
                                          scale,
                                          btn_sz);
        dl->PopClipRect();
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::Dummy(ImVec2(banner_w, 0.0f));
    ImGui::EndGroup();
    ImGui::PopID();

    return action_clicked;
}

// ============================================================================
// 6) 中轴对称双向属性条
// ============================================================================

void drawBipolarAttributeBar(const char* label,
                             int32_t value,
                             int32_t median,
                             int32_t min_value,
                             int32_t max_value,
                             const FontManager& fonts,
                             const ThemePalette& pal,
                             float scale,
                             float width,
                             const char* value_text_override) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float total_w = (width > 0.0f) ? width : std::max(180.0f * scale, avail_w);

    ImFont* body_font = resolveFont(fonts.bodyFont());
    ImFont* cap_font = resolveFont(fonts.captionFont());
    const float body_sz = (body_font != nullptr) ? body_font->FontSize : (13.5f * scale);
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (12.0f * scale);
    const float row_h = std::max(22.0f * scale, std::max(body_sz, cap_sz) + 6.0f * scale);

    char val_buf[32];
    const char* val_str = value_text_override;
    if (val_str == nullptr) {
        std::snprintf(val_buf, sizeof(val_buf), "%d", static_cast<int>(value));
        val_str = val_buf;
    }

    const float gap = std::min(8.0f * scale, std::max(2.0f * scale, total_w * 0.04f));
    float label_col_w = std::clamp(total_w * 0.34f, 64.0f * scale, 130.0f * scale);
    float val_col_w = std::clamp(total_w * 0.20f, 44.0f * scale, 72.0f * scale);
    const float min_track_w = std::min(36.0f * scale, std::max(0.0f, total_w - gap * 2.0f));
    const float side_budget = std::max(0.0f, total_w - gap * 2.0f - min_track_w);
    if (label_col_w + val_col_w > side_budget) {
        const float sum = label_col_w + val_col_w;
        if (sum > 0.0f) {
            const float ratio = side_budget / sum;
            label_col_w *= ratio;
            val_col_w *= ratio;
        } else {
            label_col_w = 0.0f;
            val_col_w = 0.0f;
        }
    }
    const float track_w = std::max(0.0f, total_w - label_col_w - val_col_w - gap * 2.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float cy = p0.y + row_h * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 左端标签
    if (label != nullptr && label[0] != '\0' && body_font != nullptr && label_col_w > 2.0f) {
        const std::string lbl = ellipsizeUtf8(body_font, body_sz, label, label_col_w);
        if (!lbl.empty()) {
            const ImVec2 lsz = body_font->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, lbl.c_str());
            dl->AddText(body_font, body_sz, ImVec2(p0.x, cy - lsz.y * 0.5f), pal.col_text_primary, lbl.c_str());
        }
    }

    // 中部双向轨道（严格限制在 [p0.x, p0.x + total_w] 预算内）
    const float track_h = 10.0f * scale;
    const ImVec2 t0(p0.x + label_col_w + gap, cy - track_h * 0.5f);
    const ImVec2 t1(std::min(p0.x + total_w, t0.x + track_w), cy + track_h * 0.5f);
    const float actual_track_w = std::max(0.0f, t1.x - t0.x);
    if (actual_track_w > 2.0f) {
        const float mid_x = (t0.x + t1.x) * 0.5f;
        const float half_w = std::max(0.0f, actual_track_w * 0.5f - 1.0f);

        dl->AddRectFilled(t0, t1, pal.col_surface, 1.5f * scale);
        dl->AddRect(t0, t1, pal.col_outline_subtle, 1.5f * scale, 0, 1.0f);

        // 四分位参考弱刻线
        const float q1_x = t0.x + actual_track_w * 0.25f;
        const float q3_x = t0.x + actual_track_w * 0.75f;
        const ImU32 sub_tick = withAlpha(pal.outline_subtle, 0.45f);
        dl->AddLine(ImVec2(q1_x, t0.y + 1.0f), ImVec2(q1_x, t1.y - 1.0f), sub_tick, 1.0f);
        dl->AddLine(ImVec2(q3_x, t0.y + 1.0f), ImVec2(q3_x, t1.y - 1.0f), sub_tick, 1.0f);

        // 双向填充：高于中位数向右松绿，低于中位数向左赭红
        if (value > median) {
            const float denom = static_cast<float>(std::max<int32_t>(1, max_value - median));
            const float frac = std::clamp(static_cast<float>(value - median) / denom, 0.0f, 1.0f);
            const float fill_w = half_w * frac;
            if (fill_w > 0.5f) {
                dl->AddRectFilled(ImVec2(mid_x, t0.y + 1.0f),
                                  ImVec2(mid_x + fill_w, t1.y - 1.0f),
                                  pal.col_healthy,
                                  1.0f);
            }
        } else if (value < median) {
            const float denom = static_cast<float>(std::max<int32_t>(1, median - min_value));
            const float frac = std::clamp(static_cast<float>(median - value) / denom, 0.0f, 1.0f);
            const float fill_w = half_w * frac;
            if (fill_w > 0.5f) {
                dl->AddRectFilled(ImVec2(mid_x - fill_w, t0.y + 1.0f),
                                  ImVec2(mid_x, t1.y - 1.0f),
                                  pal.col_crisis,
                                  1.0f);
            }
        }

        // 中心基准刻线
        dl->AddLine(ImVec2(mid_x, t0.y - 2.0f * scale),
                    ImVec2(mid_x, t1.y + 2.0f * scale),
                    pal.col_outline_strong,
                    1.5f);
    }

    // 右端数值（右对齐，按正/负偏差着语义色，严格限制在 val_col_w 内）
    if (cap_font != nullptr && val_str[0] != '\0' && val_col_w > 2.0f) {
        const std::string fitted_val = ellipsizeUtf8(cap_font, cap_sz, val_str, val_col_w);
        if (!fitted_val.empty()) {
            const ImVec2 vsz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, fitted_val.c_str());
            const ImU32 val_col = (value > median) ? pal.col_healthy
                                : (value < median) ? pal.col_crisis
                                                   : pal.col_text_secondary;
            const float vx = std::max(t1.x + gap, p0.x + total_w - vsz.x);
            dl->AddText(cap_font, cap_sz, ImVec2(vx, cy - vsz.y * 0.5f), val_col, fitted_val.c_str());
        }
    }

    ImGui::Dummy(ImVec2(total_w, row_h));
}

} // namespace modern_ui
