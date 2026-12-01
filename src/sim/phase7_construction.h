#pragma once
#include "modern_ui/contracts.h"
#include <limits>
namespace DFHack { class color_ostream; }
namespace modern_ui {
inline bool phase7Demanded(const FrontendDemandState& demand) noexcept {
    return (demand.flags & (kDemandPhase7Construction | kDemandPhase7Mechanisms | kDemandPhase7Hauling)) != 0 || demand.blueprint_query.active;
}
// Validate before narrowing dimensions/directions into DF's coordinates/enums.
inline bool validBlueprintSpecBounds(const BlueprintSpec& spec) noexcept {
    if(spec.kind <= BlueprintKind::None || spec.kind > BlueprintKind::Mechanical || spec.subtype < -1 || spec.custom_type < -1 ||
       spec.width < 1 || spec.height < 1 || spec.width > 32767 || spec.height > 32767 ||
       int64_t{spec.width} * spec.height > std::numeric_limits<int32_t>::max()) return false;
    if(spec.kind == BlueprintKind::Bridge) {
        if(spec.direction < -1 || spec.direction > 3) return false;
    } else if(spec.direction < 0 || spec.direction > 3) return false;
    switch(spec.track_stop_friction) {
    case 10: case 50: case 500: case 10000: case 50000: break;
    default: return false;
    }
    return spec.track_stop_dump <= TrackDumpDir::West;
}
// Simulation-owned cache; only IDs and immutable values survive between collects.
struct Phase7ConstructionCache {
    uint64_t generation = 0;
    uint64_t refreshed_sequence = 0;
    FrontendDemandState demand;
    WorldCoord anchor;
    std::vector<int32_t> available_item_ids;
    std::vector<CustomBuildingDefItem> custom_buildings;
    bool custom_buildings_loaded = false;
    std::shared_ptr<const Phase7ConstructionSnapshot> snapshot;
};
std::shared_ptr<const Phase7ConstructionSnapshot> collectPhase7Construction(
    Phase7ConstructionCache& cache, const FrontendDemandState& demand,
    const ViewportState& viewport, uint64_t sequence, bool dirty);
bool executePhase7Command(const UiCommand& command, DFHack::color_ostream& out);
}
