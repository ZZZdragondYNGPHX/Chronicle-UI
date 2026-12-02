#pragma once
#include "modern_ui/contracts.h"
#include "phase7_construction.h"
#include "phase8_zones_inspector_stocks.h"
#include "phase9_civic_trade_ledgers.h"
#include "phase10_lifecycle.h"
#include <memory>
#include <unordered_map>
namespace DFHack { class color_ostream; }
namespace df { struct unit; }
namespace modern_ui {
struct MapSelectionState;
// SDL-owned values copied by the render hook; never contains DF pointers.
struct RenderViewportMetrics {
    FrontendDemandState demand;
    int32_t viewport_zoom_factor = 128;
    int32_t origin_x = 0, origin_y = 0;
    int32_t logical_w = 1024, logical_h = 768;
    bool fps_write_in_flight = false;
    int32_t in_flight_sim_fps = 100;
};
// Call only with simulation ownership (plugin_onupdate or protected CLI).
class SnapshotCollector {
public:
    std::shared_ptr<const FortressSnapshot> collect(const RenderViewportMetrics& render_vp, const FrontendDemandState& demand, bool legacy_passthrough,
                                                   bool local_save_pending, MapSelectionState& selection,
                                                   DFHack::color_ostream& out);
    void markDirty() noexcept { aggregate_age_ = 15; minimap_age_ = 15; dirty_ = true; phase7_dirty_ = true; phase8_dirty_ = true; phase9_dirty_ = true; clearPhase10Cache(phase10_); }
private:
    struct UnitTextCache {
        int32_t hist_figure_id = -1;
        int32_t profession = -1;
        std::string custom_profession;
        std::string first_name;
        std::string nickname;
        std::array<int32_t, 7> words{};
        std::string display_name;
        std::string display_nickname;
        std::string raw_profession;
        // Scalar inputs and reaction name consumed by DFHack::Job::getName.
        std::array<int64_t, 11> job_signature{};
        std::string job_reaction;
        std::string current_job = "Idle";
        bool job_present = false;
        uint64_t last_seen_generation = 0;
    };
    const UnitTextCache& unitText(df::unit* unit);
    void collectLabor();
    Phase10Cache phase10_;
    Phase9Cache phase9_;
    bool phase9_dirty_ = true;
    Phase8Cache phase8_;
    bool phase8_dirty_ = true;
    Phase7ConstructionCache construction_;
    bool phase7_dirty_ = true;
    uint64_t sequence_ = 0;
    unsigned aggregate_age_ = 15;
    bool dirty_ = true;
    const void* previous_world_ = nullptr;
    int32_t previous_site_ = -1;
    std::string fortress_name_;
    std::string fortress_translated_name_;
    unsigned minimap_age_ = 15;
    uint64_t minimap_generation_ = 0;
    std::shared_ptr<const MinimapSnapshot> minimap_;
    SurvivalMetrics survival_;
    StressSummary stress_;
    std::vector<AlertItem> alerts_;
    uint64_t labor_generation_ = 0;
    uint64_t orders_generation_ = 0;
    uint64_t military_generation_ = 0;
    uint64_t overlay_generation_ = 0;
    std::shared_ptr<const OverlaySnapshot> overlay_;
    std::shared_ptr<const WorkOrdersSnapshot> orders_;
    std::shared_ptr<const MilitarySnapshot> military_;
    std::vector<LaborDefInfo> valid_labors_;
    std::array<int16_t, kUnitLaborCount> labor_to_skill_{};
    std::unordered_map<int32_t, UnitTextCache> unit_text_cache_;
    std::shared_ptr<const LaborMatrixSnapshot> labor_;
};
}
