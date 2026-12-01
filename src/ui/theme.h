#pragma once

#include "modern_ui/contracts.h"
#include "imgui.h"

namespace modern_ui {

struct ThemePalette {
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
};

// 应用指定主题到当前 ImGui 上下文并返回对应语义调色板
ThemePalette applyTheme(ThemeId theme_id, float ui_scale);

// 石刻双线边角装饰：锻打古铜外框 + 内嵌阴影细线 + 顶部微光斜角 + 可选四角铜钉
void drawCarvedPanelDecor(ImDrawList* dl,
                          ImVec2 min_p,
                          ImVec2 max_p,
                          const ThemePalette& palette,
                          float scale,
                          bool with_corner_rivets = true);

// 顶栏底边石刻铜金饰条
void drawTopBarRim(ImDrawList* dl,
                   ImVec2 min_p,
                   ImVec2 max_p,
                   const ThemePalette& palette,
                   float scale);

// 四段式市民情绪分布条（崩溃 / 高压 / 平稳 / 愉悦）
void drawSegmentedStressBar(ImDrawList* dl,
                            ImVec2 min_p,
                            ImVec2 max_p,
                            const StressSummary& stress,
                            const ThemePalette& palette,
                            float scale);

// 带光泽描边的状态胶囊徽章
void drawStatusPill(ImDrawList* dl,
                    ImVec2 pos,
                    const char* text,
                    ImU32 accent_col,
                    const ThemePalette& palette,
                    float scale,
                    ImVec2* out_size = nullptr);

// 石刻框进度条（季节进度 / 个体压力条）
void drawProgressGauge(ImDrawList* dl,
                       ImVec2 min_p,
                       ImVec2 max_p,
                       float fraction,
                       ImU32 fill_col,
                       const ThemePalette& palette,
                       float scale);

} // namespace modern_ui
