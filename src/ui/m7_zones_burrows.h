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
#include <unordered_map>
#include <vector>

namespace modern_ui {

enum class M7Tab : uint8_t {
    Stockpiles = 0, // 储藏区 [P]
    Zones = 1,      // 活动区域与场所 [Z]
    Burrows = 2,    // 防区与战时紧急避难 [U]
};

enum class M7BrushTool : uint8_t {
    None = 0,
    StockpileNew = 1,
    StockpileExtend = 2,
    StockpileErase = 3,
    CivzoneNew = 4,
    CivzoneExtend = 5,
    CivzoneErase = 6,
    BurrowPaint = 7,
    BurrowErase = 8,
};

// M7 储藏区、活动区域/场所与防区涂刷抽屉及地图画布预览
class M7ZonesBurrows {
public:
    M7ZonesBurrows() = default;

    bool isDrawerOpen() const noexcept { return drawer_open_; }
    M7Tab activeTab() const noexcept { return active_tab_; }

    void openTab(M7Tab tab) noexcept;
    void toggleTab(M7Tab tab) noexcept;
    void openZoneById(int32_t building_id) noexcept;
    void closeDrawer() noexcept;
    void closeAll() noexcept;
    void resetSessionState() noexcept;

    bool hasActiveTool() const noexcept { return active_tool_ != M7BrushTool::None; }
    M7BrushTool activeTool() const noexcept { return active_tool_; }
    void clearActiveTool() noexcept;

    void setDragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept;
    void clearDragState() noexcept;
    bool isDragActive() const noexcept { return drag_active_; }

    void commitMapAction(const WorldCoord& a,
                         const WorldCoord& b,
                         const std::shared_ptr<const Phase8ZonesBurrowsSnapshot>& zb,
                         std::vector<UiCommand>& out_commands);

    uint32_t demandFlags() const noexcept {
        return (drawer_open_ || hasActiveTool()) ? kDemandPhase8ZonesBurrows : kDemandNone;
    }

    // 非交互地图涂刷预览与当前 Z 层防区高亮画布（严禁加入 interactive_rects_）
    void renderPreviewCanvas(const ImVec2& display_size,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const WorldCoord& hovered_tile,
                             const ThemePalette& palette,
                             bool english_ui = false) const;

    // 底部储藏/区域/防区抽屉渲染（返回 true 表示绘制了可见窗口并输出其屏幕矩形）
    bool renderDrawer(const ImVec2& display_size,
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
                      int32_t* out_inspect_building_id = nullptr,
                      const IconAtlas* icons = nullptr);

private:
    struct BarracksSquadDraft {
        bool sleep = false;
        bool train = false;
        bool indiv_eq = false;
        bool squad_eq = false;
    };

    void invalidateDrafts() noexcept;
    void syncStockpileDraft(const StockpileDetailEntry& sp, uint64_t generation);
    void syncZoneDraft(const CivzoneDetailEntry& z,
                       const std::shared_ptr<const MilitarySnapshot>& military,
                       uint64_t generation);
    void syncBurrowDraft(const BurrowDetailEntry& b, uint64_t generation);

    void emitConfigureCivzone(const CivzoneDetailEntry& z, std::vector<UiCommand>& out_commands) const;

    void renderStockpilesTab(float scale,
                             const FortressSnapshot& snapshot,
                             const ModConfig& config,
                             const I18nManager& i18n,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             std::vector<UiCommand>& out_commands);

    void renderZonesTab(float scale,
                        const FortressSnapshot& snapshot,
                        const ModConfig& config,
                        const I18nManager& i18n,
                        const FontManager& fonts,
                        const ThemePalette& palette,
                        const IconAtlas& icons,
                        std::vector<UiCommand>& out_commands,
                        int32_t* out_inspect_building_id);

    void renderBurrowsTab(float scale,
                          const FortressSnapshot& snapshot,
                          const ModConfig& config,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& icons,
                          std::vector<UiCommand>& out_commands);

    bool drawer_open_ = false;
    M7Tab active_tab_ = M7Tab::Stockpiles;
    M7BrushTool active_tool_ = M7BrushTool::None;

    // 地图拖拽实时预览状态
    bool drag_active_ = false;
    WorldCoord drag_start_{};
    WorldCoord drag_end_{};

    // 1) 储藏区状态与草稿
    uint32_t new_sp_preset_mask_ = kStockpileCatAllMask;
    int32_t selected_stockpile_id_ = -1;
    std::array<char, 96> sp_search_{};

    bool sp_draft_synced_ = false;
    bool sp_draft_dirty_ = false;
    int32_t synced_sp_id_ = -1;
    uint64_t synced_sp_gen_ = 0;
    uint32_t sp_draft_cat_mask_ = kStockpileCatAllMask;
    bool sp_draft_organic_ = true;
    bool sp_draft_inorganic_ = true;
    uint8_t sp_draft_core_qual_ = kQualityAllMask;
    uint8_t sp_draft_total_qual_ = kQualityAllMask;
    int32_t sp_draft_barrels_ = 0;
    int32_t sp_draft_bins_ = 0;
    int32_t sp_draft_wheelbarrows_ = 0;
    bool sp_draft_links_only_ = false;
    std::array<char, 96> sp_draft_name_{};

    StockpileLinkMode link_create_mode_ = StockpileLinkMode::GiveToPile;
    std::array<char, 96> link_target_search_{};

    // 2) 活动区域与场所状态与草稿
    uint8_t civ_group_ = 0;
    CivzoneKind new_civzone_kind_ = CivzoneKind::MeetingHall;
    int32_t selected_zone_id_ = -1;
    std::array<char, 96> zone_search_{};
    std::array<char, 96> zone_owner_search_{};
    std::array<char, 96> zone_animal_search_{};

    bool zone_draft_synced_ = false;
    bool zone_draft_dirty_ = false;
    int32_t synced_zone_id_ = -1;
    uint64_t synced_zone_gen_ = 0;
    bool zone_draft_active_ = true;
    std::array<char, 96> zone_draft_name_{};
    bool zone_draft_tomb_citizens_ = true;
    bool zone_draft_tomb_pets_ = false;
    bool zone_draft_pond_filled_ = false;
    bool zone_draft_gather_trees_ = true;
    bool zone_draft_gather_shrubs_ = true;
    bool zone_draft_gather_fallen_ = true;
    int32_t zone_draft_splints_ = 5;
    int32_t zone_draft_thread_ = 5;
    int32_t zone_draft_cloth_ = 5;
    int32_t zone_draft_crutches_ = 5;
    int32_t zone_draft_powder_ = 5;
    int32_t zone_draft_buckets_ = 2;
    int32_t zone_draft_soap_ = 5;
    std::unordered_map<int32_t, BarracksSquadDraft> zone_draft_squads_;

    LocationKind attach_loc_kind_ = LocationKind::Hospital;
    int32_t attach_existing_loc_id_ = -1;
    int32_t attach_deity_idx_ = -1; // -1 表示泛神殿
    int32_t attach_guild_prof_id_ = -1;

    // 3) 防区状态与草稿
    int32_t selected_burrow_id_ = -1;
    std::array<char, 64> new_burrow_name_{};
    std::array<char, 96> burrow_citizen_search_{};

    bool burrow_draft_synced_ = false;
    bool burrow_draft_dirty_ = false;
    int32_t synced_burrow_id_ = -1;
    uint64_t synced_burrow_gen_ = 0;
    std::array<char, 64> burrow_draft_name_{};
    bool burrow_draft_limit_ws_ = false;
};

} // namespace modern_ui
