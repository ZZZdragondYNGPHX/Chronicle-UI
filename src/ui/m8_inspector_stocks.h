#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "modern_ui/contracts.h"
#include "modern_widgets.h"
#include "theme.h"

#include "imgui.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace modern_ui {

// 将建筑类型键或名称映射为古籍淡彩建筑图集精灵（未命中回退 WsCraftsdwarf）
BuildingSpriteId buildingSpriteForRawTypeName(std::string_view raw_type_name,
                                              std::string_view display_or_raw_name = {}) noexcept;

enum class M8UnitTab : uint8_t {
    EmotionsNeeds = 0,
    HealthWounds = 1,
    Inventory = 2,
    RelationsRooms = 3,
    SkillsAttrs = 4,
};

enum class M8StocksTab : uint8_t {
    Stocks = 0,
    Kitchen = 1,
    EconomicStones = 2,
};

// M8 深度实体检视（单位档案、建筑/车间/农田/房间管理）与全局库存/厨房/经济石材窗口
class M8InspectorStocks {
public:
    M8InspectorStocks() = default;

    // A) 单位深度档案
    bool isUnitInspectorOpen() const noexcept { return unit_open_; }
    int32_t inspectedUnitId() const noexcept { return unit_open_ ? inspected_unit_id_ : -1; }
    void openUnitInspector(int32_t unit_id) noexcept;
    void closeUnitInspector() noexcept;

    // B) 建筑/车间/农田/房间检视器
    bool isBuildingInspectorOpen() const noexcept { return bld_open_; }
    int32_t inspectedBuildingId() const noexcept { return bld_open_ ? inspected_building_id_ : -1; }
    void openBuildingInspector(int32_t building_id) noexcept;
    void closeBuildingInspector() noexcept;

    bool hasActiveInspector() const noexcept { return unit_open_ || bld_open_; }
    void closeInspectors() noexcept;

    // C) 全局库存/厨房/经济石材中心
    bool isStocksOpen() const noexcept { return stocks_open_; }
    void setStocksOpen(bool open) noexcept;

    void closeAll() noexcept;
    void resetSessionState() noexcept;

    void appendDemandState(FrontendDemandState& state) const noexcept;

    bool renderUnitInspector(const ImVec2& display_size,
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

    bool renderBuildingInspector(const ImVec2& display_size,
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
                                 int32_t* out_open_zone_drawer_id = nullptr,
                                 const IconAtlas* icons = nullptr);

    bool renderStocksKitchen(const ImVec2& display_size,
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
    void syncUnitDraft(const Phase8UnitInspectorSnapshot& u);
    void syncBuildingDraft(const Phase8BuildingInspectorSnapshot& b);

    void renderStocksSubTab(float scale,
                            const Phase8StocksKitchenSnapshot& sk,
                            const ModConfig& config,
                            const I18nManager& i18n,
                            const ThemePalette& palette,
                            std::vector<UiCommand>& out_commands);

    void renderKitchenSubTab(float scale,
                             const Phase8StocksKitchenSnapshot& sk,
                             const ModConfig& config,
                             const I18nManager& i18n,
                             const ThemePalette& palette,
                             std::vector<UiCommand>& out_commands);

    void renderEconomicStonesSubTab(float scale,
                                    const Phase8StocksKitchenSnapshot& sk,
                                    const ModConfig& config,
                                    const I18nManager& i18n,
                                    const ThemePalette& palette,
                                    std::vector<UiCommand>& out_commands);

    // 单位检视状态
    bool unit_open_ = false;
    bool unit_focus_requested_ = false;
    int32_t inspected_unit_id_ = -1;
    M8UnitTab unit_tab_ = M8UnitTab::EmotionsNeeds;
    bool unit_draft_synced_ = false;
    bool unit_draft_dirty_ = false;
    int32_t synced_unit_id_ = -1;
    uint64_t synced_unit_gen_ = 0;
    std::array<char, 64> unit_nick_buf_{};
    bool unit_rename_open_ = false;
    BodyRegion unit_selected_body_region_ = BodyRegion::Count;
    bool unit_show_all_skills_ = false;
    int unit_selected_doll_slot_ = -1;

    // 建筑检视状态
    bool bld_open_ = false;
    int32_t inspected_building_id_ = -1;
    bool bld_draft_synced_ = false;
    bool bld_draft_dirty_ = false;
    int32_t synced_bld_id_ = -1;
    uint64_t synced_bld_gen_ = 0;

    std::array<char, 96> recipe_search_{};
    std::array<char, 96> ws_worker_search_{};
    std::array<char, 96> room_owner_search_{};

    int32_t ws_draft_min_skill_ = 0;
    int32_t ws_draft_max_skill_ = 20;
    bool ws_draft_max_unlimited_ = true;
    int32_t ws_draft_max_orders_ = 5;
    bool ws_draft_block_orders_ = false;
    std::unordered_set<int32_t> ws_draft_workers_;

    std::array<int16_t, 4> farm_draft_plants_{-1, -1, -1, -1};
    bool farm_draft_fertilize_ = false;

    // 全局库存/厨房/石材状态
    bool stocks_open_ = false;
    M8StocksTab stocks_tab_ = M8StocksTab::Stocks;
    std::array<char, 96> stock_search_{};
    std::string stock_cat_filter_;
    std::array<char, 96> kitchen_search_{};
    std::array<char, 96> stone_search_{};

    // 帧内复用缓冲
    std::vector<const StockGroupEntry*> filtered_stocks_;
    std::vector<const KitchenItemEntry*> filtered_kitchen_;
    std::vector<const EconomicStoneEntry*> filtered_stones_;
};

} // namespace modern_ui
