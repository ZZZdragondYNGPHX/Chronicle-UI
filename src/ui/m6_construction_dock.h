#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "modern_ui/contracts.h"
#include "theme.h"

#include "imgui.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace modern_ui {

enum class M6Tab : uint8_t {
    Designation = 0, // 挖掘与地形
    Blueprint = 1,   // 蓝图建造
    Mechanisms = 2,  // 机关与轨道
};

enum class M6MechSubTab : uint8_t {
    Mechanisms = 0,  // 机关连线工作台
    Hauling = 1,     // 矿车货运路线
};

// M6 现代底部建造/挖掘工具坞、蓝图目录、选材弹窗与机关连线工作台
class M6ConstructionDock {
public:
    M6ConstructionDock() = default;

    bool isDrawerOpen() const noexcept { return drawer_open_; }
    M6Tab activeTab() const noexcept { return active_tab_; }
    bool isMaterialPickerOpen() const noexcept { return material_picker_open_; }

    void openTab(M6Tab tab) noexcept;
    void toggleTab(M6Tab tab) noexcept;
    void closeDrawer() noexcept;
    void closeMaterialPicker() noexcept;
    void closeAll() noexcept;
    void resetSessionState() noexcept;

    bool hasActiveDesignationTool() const noexcept {
        return active_designation_ != DesignationTool::None;
    }
    bool hasActiveBlueprintTool() const noexcept {
        return active_blueprint_.kind != BlueprintKind::None;
    }
    bool hasActiveTool() const noexcept {
        return hasActiveDesignationTool() || hasActiveBlueprintTool();
    }
    void clearActiveTool() noexcept;

    DesignationTool activeDesignation() const noexcept { return active_designation_; }
    const BlueprintSpec& activeBlueprint() const noexcept { return active_blueprint_; }
    int32_t designationPriority() const noexcept { return designation_priority_; }
    bool autoMineVeins() const noexcept { return auto_mine_veins_; }
    bool autoClosestMaterial() const noexcept { return auto_closest_material_; }

    void setDesignationPriority(int32_t priority) noexcept;
    bool rotateActiveBlueprint() noexcept;

    bool isActiveBlueprintResizable() const noexcept;
    static bool blueprintRequiresMaterial(BlueprintKind kind) noexcept;

    void setDragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept;
    void clearDragState() noexcept;
    bool isDragActive() const noexcept { return drag_active_; }

    // 供 UiFrontend 在左键松开地图时提交挖掘框选或蓝图放置（若需手动选材则锁定锚点并弹出选材卡片）
    void commitMapAction(const WorldCoord& a,
                         const WorldCoord& b,
                         const std::shared_ptr<const Phase7ConstructionSnapshot>& construction,
                         std::vector<UiCommand>& out_commands);

    // 按需采集门控：无面板/无工具时返回 kDemandNone，保证常规帧零额外开销
    FrontendDemandState buildDemandState(const WorldCoord& hovered_tile) const noexcept;

    // 像素级对齐的地图框选与蓝图占地合法性预览画布（非交互窗口，严禁加入 interactive_rects_）
    void renderPreviewCanvas(const ImVec2& display_size,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const WorldCoord& hovered_tile,
                             const ThemePalette& palette,
                             bool english_ui = false) const;

    // 底部建造抽屉渲染（返回 true 表示绘制了可见窗口并输出其屏幕矩形）
    bool renderDrawer(const ImVec2& display_size,
                      float top_bar_h,
                      float bottom_reserve,
                      float scale,
                      const FortressSnapshot& snapshot,
                      const WorldCoord& hovered_tile,
                      const ModConfig& config,
                      const I18nManager& i18n,
                      const FontManager& fonts,
                      const ThemePalette& palette,
                      const IconAtlas& icons,
                      std::vector<UiCommand>& out_commands,
                      ImVec2* out_pos,
                      ImVec2* out_size);

    // 选材弹窗渲染（返回 true 表示绘制了可见窗口并输出其屏幕矩形）
    bool renderMaterialPicker(const ImVec2& display_size,
                              float top_bar_h,
                              float bottom_reserve,
                              float scale,
                              const FortressSnapshot& snapshot,
                              const ModConfig& config,
                              const I18nManager& i18n,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              std::vector<UiCommand>& out_commands,
                              ImVec2* out_pos,
                              ImVec2* out_size,
                              const IconAtlas* icons = nullptr);

private:
    struct RecentBlueprintRef {
        BlueprintKind kind = BlueprintKind::None;
        int32_t subtype = 0;
        int32_t custom_type = -1;
        int32_t width = 1;
        int32_t height = 1;
        int32_t direction = 0;
        std::string label;
    };

    static constexpr size_t kMaxRecentBlueprints = 6;

    enum class DesigCategory : uint8_t {
        DigStairs = 0,
        GatherModify = 1,
        Traffic = 2,
        Items = 3,
        Erase = 4,
    };

    enum class BlueprintCategory : uint8_t {
        Terrain = 0,
        Workshops = 1,
        Furnaces = 2,
        Furniture = 3,
        DoorsGrates = 4,
        FarmsRoadsBridges = 5,
        TrapsSiege = 6,
        Mechanical = 7,
    };

    enum class MaterialSortMode : uint8_t {
        Nearest = 0,
        StockDesc = 1,
    };

    enum class TargetTypeFilter : uint8_t {
        All = 0,
        Bridge = 1,
        DoorFloodgate = 2,
        GrateBars = 3,
        CageChainSupport = 4,
        MechanicalWeapon = 5,
    };

    void renderDesignationTab(float scale,
                              bool en,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              const IconAtlas& icons);
    void renderDesignationPreviewCard(ImVec2 p0,
                                      ImVec2 p1,
                                      float scale,
                                      bool en,
                                      const FontManager& fonts,
                                      const ThemePalette& palette,
                                      const IconAtlas& icons) const;
    void renderBlueprintTab(float scale,
                            const FortressSnapshot& snapshot,
                            const WorldCoord& hovered_tile,
                            const ModConfig& config,
                            const I18nManager& i18n,
                            const FontManager& fonts,
                            const ThemePalette& palette,
                            const IconAtlas& icons);
    void renderBlueprintParamControls(float scale,
                                      bool en,
                                      const FortressSnapshot& snapshot,
                                      const WorldCoord& hovered_tile,
                                      const ThemePalette& palette,
                                      float max_width,
                                      bool stacked_layout);
    void renderBlueprintPreviewCard(ImVec2 p0,
                                    ImVec2 p1,
                                    float scale,
                                    bool en,
                                    const FortressSnapshot& snapshot,
                                    const WorldCoord& hovered_tile,
                                    const I18nManager& i18n,
                                    GlossaryMode eff_mode,
                                    const FontManager& fonts,
                                    const ThemePalette& palette,
                                    const IconAtlas& icons);
    void recordRecentBlueprint(const BlueprintSpec& spec, const std::string& label);
    void renderMechanismsTab(float scale,
                             const FortressSnapshot& snapshot,
                             const WorldCoord& hovered_tile,
                             const ModConfig& config,
                             const I18nManager& i18n,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             std::vector<UiCommand>& out_commands);
    void renderHaulingSubTab(float scale,
                             bool en,
                             const FortressSnapshot& snapshot,
                             const WorldCoord& hovered_tile,
                             const ThemePalette& palette,
                             std::vector<UiCommand>& out_commands);

    static void emitPlaceBlueprint(const BlueprintSpec& spec,
                                   const WorldCoord& origin,
                                   const MaterialChoice& choice,
                                   std::vector<UiCommand>& out_commands);

    std::string activeBlueprintDisplayName(const std::shared_ptr<const Phase7ConstructionSnapshot>& construction,
                                           bool en) const;

    bool drawer_open_ = false;
    M6Tab active_tab_ = M6Tab::Designation;
    M6MechSubTab mech_subtab_ = M6MechSubTab::Mechanisms;
    const IconAtlas* last_icons_ = nullptr;

    // 分页 1：挖掘与地形状态
    DesigCategory desig_category_ = DesigCategory::DigStairs;
    DesignationTool active_designation_ = DesignationTool::None;
    int32_t designation_priority_ = 4;
    bool auto_mine_veins_ = false;

    // 分页 2：蓝图目录与选材状态
    BlueprintCategory bp_category_ = BlueprintCategory::Terrain;
    std::array<char, 96> bp_search_{};
    BlueprintSpec active_blueprint_{};
    std::string active_blueprint_label_;
    std::vector<RecentBlueprintRef> recent_blueprints_;
    bool auto_closest_material_ = true;

    bool material_picker_open_ = false;
    BlueprintSpec pending_blueprint_{};
    WorldCoord locked_anchor_{};
    std::array<char, 96> material_search_{};
    MaterialSortMode material_sort_ = MaterialSortMode::Nearest;

    // 地图拖拽实时预览状态
    bool drag_active_ = false;
    WorldCoord drag_start_{};
    WorldCoord drag_end_{};
    std::string status_banner_msg_;

    // 分页 3：机关连线与矿车货运状态
    int32_t selected_trigger_building_id_ = -1;
    std::array<char, 96> target_search_{};
    TargetTypeFilter target_filter_ = TargetTypeFilter::All;
    int32_t synced_track_stop_building_id_ = -1;
    int32_t synced_track_stop_snap_friction_ = -1;
    TrackDumpDir synced_track_stop_snap_dump_ = TrackDumpDir::None;
    int32_t track_stop_edit_friction_ = 50000;
    TrackDumpDir track_stop_edit_dump_ = TrackDumpDir::None;

    std::array<char, 64> new_route_name_{};
    std::array<char, 64> new_stop_name_{};
    bool new_route_assign_minecart_ = true;
};

} // namespace modern_ui
