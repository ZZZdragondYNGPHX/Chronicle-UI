#pragma once

#include "modern_ui/contracts.h"
#include "imgui.h"

namespace modern_ui {

struct ThemePalette {
    // 既有兼容字段（映射至做旧暖黄卷轴色阶，保持全部现有面板无缝兼容）
    ImVec4 bg_obsidian;
    ImVec4 bg_panel;
    ImVec4 bg_hover;
    ImVec4 bg_active;

    ImVec4 border_gold;
    ImVec4 border_shadow;
    ImVec4 bevel_highlight;

    ImVec4 text_primary;
    ImVec4 text_secondary;

    ImVec4 crisis;
    ImVec4 warning;
    ImVec4 healthy;
    ImVec4 info;

    ImU32 col_bg_obsidian = 0;
    ImU32 col_bg_panel = 0;
    ImU32 col_border_gold = 0;
    ImU32 col_border_shadow = 0;
    ImU32 col_bevel_highlight = 0;
    ImU32 col_text_primary = 0;
    ImU32 col_text_secondary = 0;
    ImU32 col_crisis = 0;
    ImU32 col_warning = 0;
    ImU32 col_healthy = 0;
    ImU32 col_info = 0;

    // 做旧暖黄卷轴 5 档纸面阶梯 + 古籍印章语义字段
    ImVec4 surface_dim;
    ImVec4 surface_container_low;
    ImVec4 surface_container;
    ImVec4 surface_container_high;
    ImVec4 surface_container_highest;

    ImVec4 outline_subtle;
    ImVec4 outline_strong;

    ImVec4 accent_primary;
    ImVec4 accent_container;
    ImVec4 on_accent_container;

    ImVec4 seal_bg;
    ImVec4 on_seal;
    ImVec4 brass_rim;

    ImVec4 crisis_container;
    ImVec4 warning_container;
    ImVec4 healthy_container;
    ImVec4 info_container;

    ImVec4 text_tertiary;
    ImVec4 shadow_color;

    // 常用 ImU32 缓存
    ImU32 col_surface_dim = 0;
    ImU32 col_surface_low = 0;
    ImU32 col_surface = 0;
    ImU32 col_surface_high = 0;
    ImU32 col_surface_highest = 0;
    ImU32 col_outline_subtle = 0;
    ImU32 col_outline_strong = 0;
    ImU32 col_accent_primary = 0;
    ImU32 col_accent_container = 0;
    ImU32 col_on_accent_container = 0;
    ImU32 col_seal_bg = 0;
    ImU32 col_on_seal = 0;
    ImU32 col_brass_rim = 0;
    ImU32 col_text_tertiary = 0;
    ImU32 col_shadow = 0;

    // 256x256 无缝羊皮纸肌理纹理（每帧渲染前由 UiFrontend 同步写入）
    ImTextureID parchment_tex = 0;

    // 按当前 ui_scale 缩放后的古籍硬朗切角常量
    float radius_island = 3.0f;
    float radius_card = 2.0f;
    float radius_control = 2.0f;
    float radius_chip = 2.0f;
};

// 应用唯一「做旧暖黄卷轴」主题到当前 ImGui 上下文并返回对应语义调色板
ThemePalette applyTheme(ThemeId theme_id, float ui_scale);

// 按屏幕像素坐标无缝平铺 256x256 羊皮纸肌理（绝不拉伸变形，UV 严格位于 [0, 1]）
void drawParchmentGrainOverlay(ImDrawList* dl,
                               ImVec2 min_p,
                               ImVec2 max_p,
                               const ThemePalette& palette,
                               ImU32 tint = IM_COL32(255, 255, 255, 52));

// 做旧卷轴古籍面板装饰：暖黑外影 + 羊皮纸肌理 + 2px 深胡桃木/熟铁外框 + 1px 古铜内线 + 四角小铜钉
void drawCarvedPanelDecor(ImDrawList* dl,
                          ImVec2 min_p,
                          ImVec2 max_p,
                          const ThemePalette& palette,
                          float scale,
                          bool with_corner_rivets = true);

// 顶栏底边深胡桃木熟铁与古铜分割线
void drawTopBarRim(ImDrawList* dl,
                   ImVec2 min_p,
                   ImVec2 max_p,
                   const ThemePalette& palette,
                   float scale);

// 四段式市民情绪分布账簿条（崩溃 / 高压 / 平稳 / 愉悦）
void drawSegmentedStressBar(ImDrawList* dl,
                            ImVec2 min_p,
                            ImVec2 max_p,
                            const StressSummary& stress,
                            const ThemePalette& palette,
                            float scale);

// 古籍硬切角状态徽章
void drawStatusPill(ImDrawList* dl,
                    ImVec2 pos,
                    const char* text,
                    ImU32 accent_col,
                    const ThemePalette& palette,
                    float scale,
                    ImVec2* out_size = nullptr);

// 古籍账簿进度条（季节进度 / 个体压力条）
void drawProgressGauge(ImDrawList* dl,
                       ImVec2 min_p,
                       ImVec2 max_p,
                       float fraction,
                       ImU32 fill_col,
                       const ThemePalette& palette,
                       float scale);

} // namespace modern_ui
