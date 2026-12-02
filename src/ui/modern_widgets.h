#pragma once

#include "font_manager.h"
#include "icon_atlas.h"
#include "theme.h"
#include "imgui.h"

#include <cstdint>
#include <string_view>

namespace modern_ui {

// 做旧暖黄卷轴浮岛容器：接地暖黑影 + 卷轴填充 + 平铺羊皮纸肌理 + 2px 深胡桃木/熟铁外框 + 1px 古铜内线 + 四角小铜钉
void drawFloatingIsland(ImDrawList* dl,
                        ImVec2 p0,
                        ImVec2 p1,
                        const ThemePalette& pal,
                        float scale,
                        float rounding_override = -1.0f);

// 古籍账簿分组卡片底板（内嵌浅暗羊皮纸 + 1px 账簿细线）
void drawCardSection(ImDrawList* dl,
                     ImVec2 p0,
                     ImVec2 p1,
                     const ThemePalette& pal,
                     float scale,
                     bool elevated = false);

// 底栏/侧栏图文或纯图标纸质微凸瓷砖（基于 ImGui::InvisibleButton 保证 ID 精确可定位）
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
                  float scale);

// 压印纸面/火漆印章操作按钮（基于 ImGui::InvisibleButton 保证 ID 精确可控）
bool iconActionButton(const char* widget_id,
                      IconId icon,
                      const char* label,
                      bool active,
                      ImU32 accent_col,
                      const IconAtlas& icons,
                      const FontManager& fonts,
                      const ThemePalette& pal,
                      float scale,
                      ImVec2 size = ImVec2(0.0f, 0.0f));

// 硬朗矩形黄铜拨片/铁框开关
bool toggleSwitch(const char* widget_id,
                  bool* value,
                  const ThemePalette& pal,
                  float scale);

// 古籍账簿分段标签条（硬切角 + 细分隔线 + 压印凹槽 + 底部朱砂印线）
bool segmentedControl(const char* id_prefix,
                      const char* const* labels,
                      int count,
                      int* current_idx,
                      const ThemePalette& pal,
                      float scale);

// 硬切角古籍筛选标签
bool filterChip(const char* widget_id,
                const char* label,
                bool selected,
                const ThemePalette& pal,
                float scale,
                IconId icon = IconId::Count,
                const IconAtlas* icons = nullptr);

// 两行铁胆墨指标列（上排小图标 + 次要标签，下排清晰大数字，告警态朱砂红印框脉冲）
void metricColumn(IconId icon,
                  const char* label,
                  int32_t value,
                  ImU32 value_col,
                  bool pulse_alert,
                  const IconAtlas& icons,
                  const FontManager& fonts,
                  const ThemePalette& pal,
                  float scale);

} // namespace modern_ui
