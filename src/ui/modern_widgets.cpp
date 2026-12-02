#include "modern_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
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

} // namespace modern_ui
