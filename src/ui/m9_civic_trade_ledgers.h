#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "modern_ui/contracts.h"
#include "theme.h"

#include "imgui.h"

#include <array>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace modern_ui {

enum class M9Tab : uint8_t {
    Nobles = 0,
    Trade = 1,
    Diplomacy = 2,
    Missions = 3,
    Justice = 4,
    Artifacts = 5,
    Logs = 6,
};

// M9 贵族内政、贸易商队、外交请愿、世界远征、司法地牢、传世神器与战报日志统一工作台
class M9CivicTradeLedgers {
public:
    M9CivicTradeLedgers() = default;

    bool isOpen() const noexcept { return open_; }
    void setOpen(bool open) noexcept {
        if (!open) {
            clearBarterSelection();
        }
        open_ = open;
    }
    M9Tab activeTab() const noexcept { return active_tab_; }

    void openTab(M9Tab tab) noexcept {
        if (active_tab_ == M9Tab::Trade && tab != M9Tab::Trade) {
            clearBarterSelection();
        }
        active_tab_ = tab;
        open_ = true;
    }

    void toggleTab(M9Tab tab) noexcept {
        if (open_ && active_tab_ == tab) {
            clearBarterSelection();
            open_ = false;
        } else {
            if (active_tab_ == M9Tab::Trade && tab != M9Tab::Trade) {
                clearBarterSelection();
            }
            active_tab_ = tab;
            open_ = true;
        }
    }

    void resetSessionState() noexcept;
    void appendDemandState(FrontendDemandState& state) const noexcept;

    bool render(const ImVec2& display_size,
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
                int32_t* out_inspect_unit_id = nullptr,
                const IconAtlas* icons = nullptr);

private:
    enum class TradeSubView : uint8_t {
        DepotHaul = 0,
        CaravanBarter = 1,
    };

    enum class PetitionFilter : uint8_t {
        Pending = 0,
        ActiveAgreements = 1,
        All = 2,
    };

    enum class MissionMode : uint8_t {
        WorldSites = 0,
        RecoverArtifacts = 1,
    };

    enum class ArtifactLocationFilter : uint8_t {
        All = 0,
        Local = 1,
        Remote = 2,
    };

    void renderNoblesTab(float scale,
                         const FortressSnapshot& snapshot,
                         const ModConfig& config,
                         const I18nManager& i18n,
                         const FontManager& fonts,
                         const ThemePalette& palette,
                         const IconAtlas& atlas,
                         std::vector<UiCommand>& out_commands,
                         int32_t* out_inspect_unit_id);

    void renderTradeTab(float scale,
                        const Phase9TradeSnapshot& trade,
                        const ModConfig& config,
                        const I18nManager& i18n,
                        const FontManager& fonts,
                        const ThemePalette& palette,
                        const IconAtlas& atlas,
                        std::vector<UiCommand>& out_commands);

    void renderTradeHaulView(float scale,
                             const Phase9TradeSnapshot& trade,
                             const TradeDepotEntry& depot,
                             const ModConfig& config,
                             const I18nManager& i18n,
                             const ThemePalette& palette,
                             const IconAtlas& atlas,
                             std::vector<UiCommand>& out_commands);

    void renderTradeBarterView(float scale,
                               const Phase9TradeSnapshot& trade,
                               const TradeDepotEntry& depot,
                               const ModConfig& config,
                               const I18nManager& i18n,
                               const FontManager& fonts,
                               const ThemePalette& palette,
                               const IconAtlas& atlas,
                               std::vector<UiCommand>& out_commands);

    void renderDiplomacyTab(float scale,
                            const Phase9DiplomacySnapshot& dip,
                            const ModConfig& config,
                            const I18nManager& i18n,
                            const FontManager& fonts,
                            const ThemePalette& palette,
                            const IconAtlas& atlas,
                            std::vector<UiCommand>& out_commands);

    void renderMissionsTab(float scale,
                           const Phase9MissionsSnapshot& mis,
                           const ModConfig& config,
                           const I18nManager& i18n,
                           const FontManager& fonts,
                           const ThemePalette& palette,
                           const IconAtlas& atlas,
                           std::vector<UiCommand>& out_commands);

    void renderJusticeTab(float scale,
                          const Phase9JusticeSnapshot& jus,
                          const ModConfig& config,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& atlas,
                          std::vector<UiCommand>& out_commands);

    void renderArtifactsTab(float scale,
                            const Phase9LogsArtifactsSnapshot& la,
                            const ModConfig& config,
                            const I18nManager& i18n,
                            const ThemePalette& palette,
                            const IconAtlas& atlas,
                            std::vector<UiCommand>& out_commands);

    void renderLogsTab(float scale,
                       const Phase9LogsArtifactsSnapshot& la,
                       const ModConfig& config,
                       const I18nManager& i18n,
                       const FontManager& fonts,
                       const ThemePalette& palette,
                       const IconAtlas& atlas,
                       std::vector<UiCommand>& out_commands);

    void clearBarterSelection() noexcept {
        selected_merchant_items_.clear();
        selected_fortress_items_.clear();
    }

    bool open_ = false;
    M9Tab active_tab_ = M9Tab::Nobles;

    // 贵族任命弹窗搜索
    std::array<char, 64> noble_cand_search_{};

    // 贸易页签状态
    int32_t selected_depot_id_ = -1;
    TradeSubView trade_sub_view_ = TradeSubView::DepotHaul;
    std::array<char, 96> haul_search_{};
    int32_t haul_cat_idx_ = 0;
    bool haul_only_marked_ = false;
    int32_t selected_caravan_index_ = -1;
    int32_t selected_caravan_entity_id_ = -1;
    uint64_t selected_caravan_token_ = 0;
    std::array<char, 96> barter_merchant_search_{};
    int32_t barter_merchant_cat_idx_ = 0;
    std::array<char, 96> barter_fortress_search_{};
    int32_t barter_fortress_cat_idx_ = 0;
    std::unordered_set<int32_t> selected_merchant_items_;
    std::unordered_set<int32_t> selected_fortress_items_;

    // 外交页签状态
    PetitionFilter petition_filter_ = PetitionFilter::Pending;

    // 世界远征页签状态
    int32_t selected_mission_squad_id_ = -1;
    MissionMode mission_mode_ = MissionMode::WorldSites;
    SquadMissionKind selected_site_mission_kind_ = SquadMissionKind::Raid;
    std::array<char, 96> mission_site_search_{};
    bool site_filter_war_only_ = false;
    bool site_filter_non_own_ = false;
    bool site_filter_has_artifacts_ = false;
    std::array<char, 96> mission_art_search_{};

    // 司法地牢页签状态
    bool justice_open_only_ = true;
    int32_t selected_crime_id_ = -1;
    int32_t selected_suspect_unit_id_ = -1;
    int32_t selected_suspect_hf_id_ = -1;
    std::array<char, 96> justice_suspect_search_{};

    // 传世神器页签状态
    std::array<char, 96> artifact_search_{};
    ArtifactLocationFilter artifact_loc_filter_ = ArtifactLocationFilter::All;

    // 战报日志页签状态
    int32_t log_cat_idx_ = 0;
    std::array<char, 96> log_search_{};
    bool log_only_locatable_ = false;

    // 帧内复用过滤缓冲（避免每帧重复堆分配）
    std::vector<const NobleCandidateEntry*> filtered_noble_cands_;
    std::vector<const DepotMarkableItemEntry*> filtered_haul_items_;
    std::vector<const BarterGoodEntry*> filtered_merchant_goods_;
    std::vector<const BarterGoodEntry*> filtered_fortress_goods_;
    std::vector<const WorldSiteTargetEntry*> filtered_sites_;
    std::vector<const RecoverableArtifactTarget*> filtered_remote_arts_;
    std::vector<const ArtifactLedgerEntry*> filtered_artifacts_;
    std::vector<const LogReportEntry*> filtered_reports_;
    std::vector<const CrimeSuspectOption*> filtered_suspects_;
};

} // namespace modern_ui
