#pragma once
#include "modern_ui/contracts.h"
#include <algorithm>
namespace DFHack { class color_ostream; }
namespace modern_ui {
struct MapSelectionState;
inline constexpr uint32_t kPhase8DemandMask = kDemandPhase8ZonesBurrows | kDemandPhase8UnitInspector |
    kDemandPhase8BldInspector | kDemandPhase8StocksKitchen;
inline bool phase8Demanded(const FrontendDemandState& demand) noexcept { return (demand.flags & kPhase8DemandMask) != 0; }
// Clip before loops or narrowing to DF's int16 coordinates, including hostile CLI inputs.
struct Phase8Box {
    int x1, y1, z1, x2, y2, z2;
    bool valid() const noexcept { return x1 <= x2 && y1 <= y2 && z1 <= z2; }
};
inline Phase8Box phase8ClipBox(const Phase8CommandPayload& p, int sx, int sy, int sz, bool volume) noexcept {
    if(sx<=0 || sy<=0 || sz<=0) return {0,0,0,-1,-1,-1};
    return {std::max(0,std::min(p.corner_ax,p.corner_bx)), std::max(0,std::min(p.corner_ay,p.corner_by)),
        std::max(0,volume?std::min(p.corner_az,p.corner_bz):p.corner_az),
        std::min(sx-1,std::max(p.corner_ax,p.corner_bx)), std::min(sy-1,std::max(p.corner_ay,p.corner_by)),
        std::min(sz-1,volume?std::max(p.corner_az,p.corner_bz):p.corner_az)};
}
inline int phase8ContainerLimit(int requested, int tiles) noexcept { return std::clamp(requested,0,std::clamp(tiles,0,32767)); }
struct Phase8Cache {
    uint64_t generation = 0;
    uint64_t revision = 1;
    uint64_t zones_revision = 0, unit_revision = 0, building_revision = 0, stocks_revision = 0;
    uint64_t zones_sequence = 0, unit_sequence = 0, building_sequence = 0, stocks_sequence = 0;
    uint32_t previous_flags = 0;
    int32_t unit_id = -1, building_id = -1;
    std::shared_ptr<const Phase8ZonesBurrowsSnapshot> zones;
    std::shared_ptr<const Phase8UnitInspectorSnapshot> unit;
    std::shared_ptr<const Phase8BuildingInspectorSnapshot> building;
    std::shared_ptr<const Phase8StocksKitchenSnapshot> stocks;
};
void collectPhase8(Phase8Cache& cache, FortressSnapshot& snapshot, const FrontendDemandState& demand, uint64_t sequence, bool dirty);
bool executePhase8Command(const UiCommand& command, MapSelectionState& selection, DFHack::color_ostream& out);
}
