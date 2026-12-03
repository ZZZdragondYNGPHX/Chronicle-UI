#pragma once

#include "font_manager.h"
#include "icon_atlas.h"
#include "theme.h"
#include "imgui.h"

#include <array>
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

// ============================================================================
// Phase V1-B — 6 大高阶现代视觉积木（做旧暖黄卷轴 + 铁胆墨 + 古铜细线 + 朱砂火漆）
// ============================================================================

// 1) 实体顶部 Hero 名片卡片
struct HeroBadgeSpec {
    const char* text = nullptr;
    ImU32 accent_col = 0; // 0 时默认使用 pal.col_brass_rim
};

struct EntityHeroSpec {
    const char* title = nullptr;
    const char* subtitle = nullptr;
    // 左侧图框按优先级取 portrait -> building -> fallback_icon
    PortraitSpriteId portrait = PortraitSpriteId::Count;
    BuildingSpriteId building = BuildingSpriteId::Count;
    IconId fallback_icon = IconId::Count;
    ImU32 status_ring_col = 0; // 0 时默认使用 pal.col_brass_rim
    std::array<HeroBadgeSpec, 3> badges{};
    int badge_count = 0;       // 自动钳位至 [0, 3]
    float action_area_width = 0.0f; // <= 0 时按卡片宽度自适应预留右侧操作区
};

struct EntityHeroLayout {
    ImVec2 card_min{0.0f, 0.0f};
    ImVec2 card_max{0.0f, 0.0f};
    ImVec2 action_min{0.0f, 0.0f}; // 右侧操作区可用矩形左上角（供调用方放 Primary/Secondary 按钮）
    ImVec2 action_max{0.0f, 0.0f}; // 右侧操作区可用矩形右下角
};

EntityHeroLayout drawEntityHeroHeader(const EntityHeroSpec& spec,
                                      const IconAtlas& icons,
                                      const FontManager& fonts,
                                      const ThemePalette& pal,
                                      float scale,
                                      float width = 0.0f);

// 2) 可点击图文方卡（基于 ImGui::InvisibleButton）
struct VisualCardSpec {
    const char* label = nullptr;       // 下方 1~2 行居中省略标题
    const char* corner_badge = nullptr;// 右上微角标（如 "3×3"）
    // 图案三选一：building_sprite -> item_zone_sprite -> icon
    BuildingSpriteId building_sprite = BuildingSpriteId::Count;
    ItemZoneSpriteId item_zone_sprite = ItemZoneSpriteId::Count;
    IconId icon = IconId::Count;
    bool active = false;
    bool has_status_dot = false;
    ImU32 status_dot_col = 0;          // 0 时默认使用 pal.col_healthy
    ImVec2 size{0.0f, 0.0f};           // <= 0 时默认 86x82 * scale
};

bool visualCardTile(const char* widget_id,
                    const VisualCardSpec& spec,
                    const IconAtlas& icons,
                    const FontManager& fonts,
                    const ThemePalette& pal,
                    float scale);

// 3) RPG 装备纸娃娃单格（基于 ImGui::InvisibleButton，40x40*scale）
struct PaperDollSlotSpec {
    ItemZoneSpriteId slot_silhouette = ItemZoneSpriteId::Count; // 空槽淡墨剪影
    ItemZoneSpriteId item_icon = ItemZoneSpriteId::Count;       // 已装备物品图标
    bool equipped = false;
    bool selected = false;
    int32_t quality = 0;      // 0..6 对应 DF 7 档品质（Ordinary..Artifact）
    int32_t wear = 0;         // 0..3 对应 DF 磨损档（0=完好..3=残破）
    float wear_ratio = -1.0f; // 可选 [0.0, 1.0] 剩余耐久度；< 0 时由 wear 换算
    const char* badge_text = nullptr;
};

bool paperDollSlot(const char* widget_id,
                   const PaperDollSlotSpec& spec,
                   const IconAtlas& icons,
                   const FontManager& fonts,
                   const ThemePalette& pal,
                   float scale);

// 4) 矮人身体 6 分区交互式矢量轮廓图
enum class BodyRegion : uint8_t {
    Head = 0,
    Torso = 1,
    LeftArm = 2,
    RightArm = 3,
    LeftLeg = 4,
    RightLeg = 5,
    Count = 6,
};

enum class BodyRegionSeverity : uint8_t {
    Healthy = 0,
    Treated = 1,
    Wounded = 2,
    Critical = 3,
};

// 返回是否变更了选中部位（点击新部位切换选中，再次点击当前部位取消选中为 BodyRegion::Count）
bool drawBodySilhouetteDiagram(const char* widget_id,
                               const std::array<BodyRegionSeverity, static_cast<size_t>(BodyRegion::Count)>& severities,
                               BodyRegion* selected_region,
                               const ThemePalette& pal,
                               float scale,
                               ImVec2 size = ImVec2(0.0f, 0.0f),
                               BodyRegion* out_hovered = nullptr);

// 5) 语义诊断提示条（带左色条/浅底色、左侧图标、诊断短句、可选右侧火漆/纸面快捷修复按钮）
bool calloutBanner(const char* widget_id,
                   AlertSeverity severity,
                   IconId icon,
                   const char* message,
                   const IconAtlas& icons,
                   const FontManager& fonts,
                   const ThemePalette& pal,
                   float scale,
                   const char* action_label = nullptr,
                   bool primary_action_seal = false,
                   float width = 0.0f);

// 6) 中轴对称双向属性条（中心基准刻线、高于中位数向右松绿填充、低于中位数向左赭红填充）
void drawBipolarAttributeBar(const char* label,
                             int32_t value,
                             int32_t median,
                             int32_t min_value,
                             int32_t max_value,
                             const FontManager& fonts,
                             const ThemePalette& pal,
                             float scale,
                             float width = 0.0f,
                             const char* value_text_override = nullptr);

} // namespace modern_ui
