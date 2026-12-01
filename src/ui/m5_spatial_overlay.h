#pragma once

#include "i18n.h"
#include "modern_ui/contracts.h"
#include "theme.h"

#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace modern_ui {

struct OverlayHitRect {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;

    bool contains(float x, float y) const noexcept {
        return x >= min_x && x <= max_x && y >= min_y && y <= max_y;
    }
};

// M5 空间区域叠层、医院完备度气泡与物流供应链矢量连线视图层
class M5SpatialOverlay {
public:
    M5SpatialOverlay() = default;

    bool isOpen() const noexcept { return open_; }
    void setOpen(bool open) noexcept { open_ = open; }

    bool showStockpiles() const noexcept { return show_stockpiles_; }
    void setShowStockpiles(bool show) noexcept { show_stockpiles_ = show; }

    bool showZones() const noexcept { return show_zones_; }
    void setShowZones(bool show) noexcept { show_zones_ = show; }

    bool showSupplyLinks() const noexcept { return show_supply_links_; }
    void setShowSupplyLinks(bool show) noexcept { show_supply_links_ = show; }

    void resetSessionState() noexcept;

    // 1) 纯背景画布绘制（不产生任何交互命中区域，绘制在顶栏/警报栈/速查卡之后或之下）
    void renderBackground(const ImVec2& display_size,
                          float top_bar_h,
                          float scale,
                          bool suspended_by_modal,
                          const FortressSnapshot& snapshot,
                          const ModConfig& config,
                          const I18nManager& i18n,
                          const ThemePalette& palette,
                          float bottom_reserve = -1.0f) const;

    // 2) 紧凑交互控制条 + 跨 Z 层跳转徽章（精确注册命中矩形）+ 无阻挡鼠标悬停速览浮层
    void renderControlsAndHover(const ImVec2& display_size,
                                float top_bar_h,
                                float scale,
                                bool suspended_by_modal,
                                const FortressSnapshot& snapshot,
                                const ModConfig& config,
                                const I18nManager& i18n,
                                const ThemePalette& palette,
                                const std::vector<OverlayHitRect>& blocked_hud_rects,
                                std::vector<OverlayHitRect>& out_interactive_rects,
                                std::vector<UiCommand>& out_commands,
                                float bottom_reserve = -1.0f);

private:
    bool canRender(bool suspended_by_modal,
                   const FortressSnapshot& snapshot,
                   const ModConfig& config) const noexcept;

    void renderFloatingToolbar(const ImVec2& display_size,
                               float top_bar_h,
                               float bottom_reserve,
                               float scale,
                               const FortressSnapshot& snapshot,
                               const ThemePalette& palette,
                               std::vector<OverlayHitRect>& out_interactive_rects,
                               std::vector<UiCommand>& out_commands);

    void renderCrossZBadges(const ImVec2& canvas_min,
                            const ImVec2& canvas_max,
                            float scale,
                            const FortressSnapshot& snapshot,
                            const ThemePalette& palette,
                            const std::vector<OverlayHitRect>& blocked_hud_rects,
                            std::vector<OverlayHitRect>& out_interactive_rects,
                            std::vector<UiCommand>& out_commands) const;

    void renderHoverCard(const ImVec2& display_size,
                         const ImVec2& canvas_min,
                         const ImVec2& canvas_max,
                         float scale,
                         const FortressSnapshot& snapshot,
                         const ModConfig& config,
                         const I18nManager& i18n,
                         const ThemePalette& palette,
                         const std::vector<OverlayHitRect>& blocked_hud_rects,
                         const std::vector<OverlayHitRect>& own_interactive_rects) const;

    bool open_ = false;
    bool show_stockpiles_ = true;
    bool show_zones_ = true;
    bool show_supply_links_ = true;
    size_t isolated_cycle_idx_ = 0;
    size_t hospital_cycle_idx_ = 0;
};

} // namespace modern_ui
