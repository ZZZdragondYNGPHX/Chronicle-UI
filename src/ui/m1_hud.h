#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "m10_lifecycle.h"
#include "m2_labor_matrix.h"
#include "m3_work_orders.h"
#include "m4_military.h"
#include "m5_spatial_overlay.h"
#include "m6_construction_dock.h"
#include "m7_zones_burrows.h"
#include "m8_inspector_stocks.h"
#include "m9_civic_trade_ledgers.h"
#include "modern_ui/contracts.h"
#include "theme.h"
#include "ui_locale.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace modern_ui {

struct HudRect {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;

    bool contains(float x, float y) const noexcept {
        return x >= min_x && x <= max_x && y >= min_y && y <= max_y;
    }
};

struct HudUpdateResult {
    bool config_changed = false;
    bool theme_dirty = false;
    bool font_rebuild_needed = false;
};

// M1 现代矢量 HUD 视图层（主菜单徽章 / 要塞石刻顶栏 / 右侧警报栈 / 左下速查卡 / 设置抽屉）
class M1Hud {
public:
    M1Hud() = default;

    void syncScaleDraft(float ui_scale) noexcept { scale_draft_ = ui_scale; }
    bool isSettingsOpen() const noexcept { return settings_open_; }
    void setSettingsOpen(bool open) noexcept;
    bool isSystemMenuOpen() const noexcept { return system_menu_open_; }
    void setSystemMenuOpen(bool open) noexcept;
    void setHoveredMapTile(const WorldCoord& coord) noexcept { hovered_map_tile_ = coord; }
    WorldCoord hoveredMapTile() const noexcept { return hovered_map_tile_; }
    bool isCapturingHotkey() const noexcept { return capturing_hotkey_; }
    void cancelHotkeyCapture() noexcept;
    void notifyRejectedHotkeyCapture(std::string reason);
    bool applyCapturedHotkeyChord(std::string_view raw_chord, ModConfig& config, bool en = false);
    bool isLaborMatrixOpen() const noexcept { return m2_labor_matrix_.isOpen(); }
    void setLaborMatrixOpen(bool open);
    bool isWorkOrdersOpen() const noexcept { return m3_work_orders_.isOpen(); }
    void setWorkOrdersOpen(bool open);
    void openWorkOrdersWithFocus(int32_t focus_order_id = -1, bool highlight_latest = true);
    bool isMilitaryOpen() const noexcept { return m4_military_.isOpen(); }
    void setMilitaryOpen(bool open);
    bool isOverlayOpen() const noexcept { return m5_spatial_overlay_.isOpen(); }
    void setOverlayOpen(bool open) noexcept;
    bool isStocksOpen() const noexcept { return m8_inspector_stocks_.isStocksOpen(); }
    void setStocksOpen(bool open);
    bool isM9Open() const noexcept { return m9_civic_trade_.isOpen(); }
    M9Tab m9ActiveTab() const noexcept { return m9_civic_trade_.activeTab(); }
    void openM9Tab(M9Tab tab);
    void toggleM9Tab(M9Tab tab);
    void closeM9();
    void resetLifecycleState() noexcept { m10_lifecycle_.resetSessionState(); }
    bool hasActiveMainPanel() const noexcept {
        return m2_labor_matrix_.isOpen() ||
               m3_work_orders_.isOpen() ||
               m4_military_.isOpen() ||
               m8_inspector_stocks_.isStocksOpen() ||
               m9_civic_trade_.isOpen();
    }
    void closeAllMainPanels();
    void closePreview() noexcept { active_preview_ = PreviewModule::None; }

    // Phase 8 — M7 储藏区/活动区域/防区抽屉与涂刷门控接口
    bool isM7DrawerOpen() const noexcept { return m7_zones_burrows_.isDrawerOpen(); }
    M7Tab m7ActiveTab() const noexcept { return m7_zones_burrows_.activeTab(); }
    bool hasActiveM7Tool() const noexcept { return m7_zones_burrows_.hasActiveTool(); }
    void openM7Tab(M7Tab tab);
    void toggleM7Tab(M7Tab tab);
    void openM7ZoneById(int32_t building_id);
    void closeM7Drawer() noexcept;
    void clearActiveM7Tool() noexcept;
    void closeM7All() noexcept;
    void setM7DragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept {
        m7_zones_burrows_.setDragState(active, start, end);
    }
    void clearM7DragState() noexcept { m7_zones_burrows_.clearDragState(); }
    void commitM7MapAction(const WorldCoord& a,
                           const WorldCoord& b,
                           const std::shared_ptr<const Phase8ZonesBurrowsSnapshot>& zb,
                           std::vector<UiCommand>& out_commands) {
        m7_zones_burrows_.commitMapAction(a, b, zb, out_commands);
    }

    // Phase 8 — M8 单位与建筑深度检视器接口
    bool isUnitInspectorOpen() const noexcept { return m8_inspector_stocks_.isUnitInspectorOpen(); }
    bool isBuildingInspectorOpen() const noexcept { return m8_inspector_stocks_.isBuildingInspectorOpen(); }
    bool hasActiveM8Inspector() const noexcept { return m8_inspector_stocks_.hasActiveInspector(); }
    void openUnitInspector(int32_t unit_id);
    void openBuildingInspector(int32_t building_id);
    void closeUnitInspector() noexcept;
    void closeBuildingInspector() noexcept;
    void closeM8Inspectors() noexcept;
    void closeM8All() noexcept;

    // Phase 7 — M6 建造/挖掘抽屉与选材/预览门控接口
    bool isM6DrawerOpen() const noexcept { return m6_construction_dock_.isDrawerOpen(); }
    M6Tab m6ActiveTab() const noexcept { return m6_construction_dock_.activeTab(); }
    bool isM6MaterialPickerOpen() const noexcept { return m6_construction_dock_.isMaterialPickerOpen(); }
    bool isM6DesignationToolActive() const noexcept { return m6_construction_dock_.hasActiveDesignationTool(); }
    bool isM6BlueprintToolActive() const noexcept { return m6_construction_dock_.hasActiveBlueprintTool(); }
    bool hasActiveM6Tool() const noexcept { return m6_construction_dock_.hasActiveTool(); }
    void openM6Tab(M6Tab tab);
    void toggleM6Tab(M6Tab tab);
    void closeM6Drawer() noexcept;
    void closeM6MaterialPicker() noexcept;
    void clearActiveM6Tool() noexcept;
    void closeM6All() noexcept;
    void setM6DesignationPriority(int32_t priority) noexcept {
        m6_construction_dock_.setDesignationPriority(priority);
    }
    bool rotateM6Blueprint() noexcept { return m6_construction_dock_.rotateActiveBlueprint(); }
    void setM6DragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept {
        m6_construction_dock_.setDragState(active, start, end);
    }
    void clearM6DragState() noexcept { m6_construction_dock_.clearDragState(); }
    void commitM6MapAction(const WorldCoord& a,
                           const WorldCoord& b,
                           const std::shared_ptr<const Phase7ConstructionSnapshot>& construction,
                           std::vector<UiCommand>& out_commands) {
        m6_construction_dock_.commitMapAction(a, b, construction, out_commands);
    }
    FrontendDemandState demandState() const noexcept;

    const std::vector<HudRect>& interactiveRects() const noexcept { return interactive_rects_; }
    bool hitTest(float x, float y) const noexcept;
    void clearInteractiveRects() noexcept;
    void resetInteractiveRectsToWakeCapsule(const ImVec2& display_size,
                                            float scale,
                                            std::string_view toggle_hud_chord = "F10",
                                            bool en = false);

    static float topBarHeight(const ImVec2& display_size, float scale) noexcept;
    static float bottomDockHeight(float scale,
                                  bool ui_takeover_active,
                                  bool hud_visible,
                                  bool compact_icon_dock = false) noexcept;

    HudUpdateResult render(const ImVec2& display_size,
                           const FortressSnapshot& snapshot,
                           const TelemetryMetrics& telemetry,
                           double local_render_us,
                           ModConfig& config,
                           const I18nManager& i18n,
                           const FontManager& fonts,
                           const ThemePalette& palette,
                           const IconAtlas& icons,
                           const LocalizationStatus& loc_status,
                           std::vector<UiCommand>& out_commands);

private:
    enum class PreviewModule : uint8_t {
        None = 0,
        Labor,
        Orders,
        Military,
        Layers,
    };

    void recordCurrentWindowRect();
    void eraseRectAt(size_t& tracked_index) noexcept;
    void eraseActivePanelRect() noexcept;
    void eraseOverlayRects() noexcept;

    void renderMapCursorCanvas(const ImVec2& display_size,
                               float scale,
                               const FortressSnapshot& snapshot,
                               const ThemePalette& palette) const;

    void renderSavingBanner(const ImVec2& display_size,
                            float top_bar_h,
                            float scale,
                            const ThemePalette& palette,
                            bool en) const;

    void renderSelectedTileCapsule(const ImVec2& display_size,
                                   float bottom_reserve,
                                   float scale,
                                   const FortressSnapshot& snapshot,
                                   const I18nManager& i18n,
                                   const FontManager& fonts,
                                   const ThemePalette& palette,
                                   const IconAtlas& icons,
                                   const ModConfig& config,
                                   std::vector<UiCommand>& out_commands);

    void renderBottomDock(const ImVec2& display_size,
                          float scale,
                          const FortressSnapshot& snapshot,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& icons,
                          const ModConfig& config,
                          std::vector<UiCommand>& out_commands);

    void renderMinimapIsland(const ImVec2& display_size,
                             float top_bar_h,
                             float bottom_reserve,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             bool en,
                             ModConfig& config,
                             HudUpdateResult& res,
                             std::vector<UiCommand>& out_commands);

    void renderSystemMenu(const ImVec2& display_size,
                          float top_bar_h,
                          float bottom_reserve,
                          float scale,
                          const FortressSnapshot& snapshot,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& icons,
                          const ModConfig& config,
                          std::vector<UiCommand>& out_commands);

    void renderWakeCapsule(const ImVec2& display_size,
                           float scale,
                           const ThemePalette& palette,
                           bool en,
                           ModConfig& config,
                           HudUpdateResult& res,
                           std::vector<UiCommand>& out_commands);

    void renderMainMenuBadge(const ImVec2& display_size,
                             float scale,
                             const ThemePalette& palette,
                             bool en,
                             const LocalizationStatus& loc_status,
                             ModConfig& config,
                             HudUpdateResult& res,
                             std::vector<UiCommand>& out_commands);

    void renderFortressTopBar(const ImVec2& display_size,
                              float scale,
                              const FortressSnapshot& snapshot,
                              const I18nManager& i18n,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              const IconAtlas& icons,
                              ModConfig& config,
                              HudUpdateResult& res,
                              std::vector<UiCommand>& out_commands);

    void renderSubmenuAvoidanceCapsule(const ImVec2& display_size,
                                       float scale,
                                       const FortressSnapshot& snapshot,
                                       const ThemePalette& palette,
                                       bool en,
                                       std::vector<UiCommand>& out_commands);

    void renderDockPreviewPopover(const ImVec2& display_size,
                                  float scale,
                                  const FontManager& fonts,
                                  const ThemePalette& palette,
                                  bool en);

    void renderAlertStack(const ImVec2& display_size,
                          float bottom_reserve,
                          float selected_card_min_y,
                          float scale,
                          const FortressSnapshot& snapshot,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& icons,
                          GlossaryMode mode,
                          std::vector<UiCommand>& out_commands);

    float renderSelectedEntityCard(const ImVec2& display_size,
                                   float bottom_reserve,
                                   float scale,
                                   const FortressSnapshot& snapshot,
                                   const I18nManager& i18n,
                                   const FontManager& fonts,
                                   const ThemePalette& palette,
                                   const IconAtlas& icons,
                                   GlossaryMode mode,
                                   std::vector<UiCommand>& out_commands);

    void renderSettingsDrawer(const ImVec2& display_size,
                              float scale,
                              bool in_fortress_hud,
                              bool ui_takeover_active,
                              float bottom_reserve,
                              const TelemetryMetrics& telemetry,
                              double local_render_us,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              const IconAtlas& icons,
                              bool en,
                              const LocalizationStatus& loc_status,
                              ModConfig& config,
                              HudUpdateResult& res,
                              std::vector<UiCommand>& out_commands);

    static void emitSaveConfig(const ModConfig& config, std::vector<UiCommand>& out_commands);
    static void emitFocusCoord(const WorldCoord& coord, std::vector<UiCommand>& out_commands);
    static void emitTogglePause(std::vector<UiCommand>& out_commands);
    static void emitStepZLevel(int32_t dz, std::vector<UiCommand>& out_commands);
    static void emitZoomViewport(int32_t delta, std::vector<UiCommand>& out_commands);
    static void emitSetSimSpeed(int32_t fps_target, std::vector<UiCommand>& out_commands);
    static void emitTriggerSystemSave(SystemSaveAction action, std::vector<UiCommand>& out_commands);

    bool settings_open_ = false;
    bool system_menu_open_ = false;
    WorldCoord hovered_map_tile_{};
    WorldCoord last_minimap_drag_coord_{};
    bool capturing_hotkey_ = false;
    HotkeyAction capturing_action_ = HotkeyAction::ToggleHud;
    std::string hotkey_feedback_msg_;
    bool alerts_collapsed_ = false;
    float scale_draft_ = 1.0f;
    PreviewModule active_preview_ = PreviewModule::None;
    M2LaborMatrix m2_labor_matrix_;
    M3WorkOrders m3_work_orders_;
    M4Military m4_military_;
    M5SpatialOverlay m5_spatial_overlay_;
    M6ConstructionDock m6_construction_dock_;
    M7ZonesBurrows m7_zones_burrows_;
    M8InspectorStocks m8_inspector_stocks_;
    M9CivicTradeLedgers m9_civic_trade_;
    M10Lifecycle m10_lifecycle_;
    bool was_in_lifecycle_ = false;
    std::unordered_set<int32_t> dismissed_report_ids_;
    static constexpr size_t kNoRectIndex = static_cast<size_t>(-1);
    size_t active_panel_rect_index_ = kNoRectIndex;
    size_t settings_rect_index_ = kNoRectIndex;
    size_t system_menu_rect_index_ = kNoRectIndex;
    size_t overlay_rects_start_index_ = kNoRectIndex;
    size_t m6_drawer_rect_index_ = kNoRectIndex;
    size_t m6_picker_rect_index_ = kNoRectIndex;
    size_t m7_drawer_rect_index_ = kNoRectIndex;
    size_t m8_unit_rect_index_ = kNoRectIndex;
    size_t m8_bld_rect_index_ = kNoRectIndex;
    std::vector<HudRect> interactive_rects_;
};

} // namespace modern_ui
