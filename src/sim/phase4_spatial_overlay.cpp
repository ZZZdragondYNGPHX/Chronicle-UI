#include "phase4_spatial_overlay.h"
#include "MiscUtils.h"
#include "modules/Buildings.h"
#include "modules/Items.h"
#include "modules/Maps.h"
#include "modules/Translation.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/abstract_building_counting_housest.h"
#include "df/abstract_building_dungeonst.h"
#include "df/abstract_building_guildhallst.h"
#include "df/abstract_building_inn_tavernst.h"
#include "df/abstract_building_keepst.h"
#include "df/abstract_building_libraryst.h"
#include "df/abstract_building_mead_hallst.h"
#include "df/abstract_building_templest.h"
#include "df/abstract_building_tombst.h"
#include "df/abstract_building_hospitalst.h"
#include "df/building_bridgest.h"
#include "df/building_hatchst.h"
#include "df/building_grate_floorst.h"
#include "df/building_bars_floorst.h"
#include "df/tile_occupancy.h"
#include "df/building_bedst.h"
#include "df/building_tablest.h"
#include "df/building_traction_benchst.h"
#include "df/building_boxst.h"
#include "df/building_civzonest.h"
#include "df/building_furnacest.h"
#include "df/building_stockpilest.h"
#include "df/building_trapst.h"
#include "df/building_workshopst.h"
#include "df/global_objects.h"
#include "df/hauling_route.h"
#include "df/hauling_stop.h"
#include "df/item.h"
#include "df/item_toolst.h"
#include "df/itemdef_toolst.h"
#include "df/plotinfost.h"
#include "df/route_stockpile_link.h"
#include "df/tiletype.h"
#include "df/unit.h"
#include "df/world.h"
#include "df/world_site.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace modern_ui {
namespace {
using namespace DFHack;
using TileKey = std::tuple<int32_t, int32_t, int32_t>;
struct TileHash {
    size_t operator()(const TileKey& tile) const noexcept {
        size_t hash = std::hash<int32_t>{}(std::get<0>(tile));
        for(const auto value : {std::get<1>(tile), std::get<2>(tile)})
            hash ^= std::hash<int32_t>{}(value) + 0x9e3779b9U + (hash << 6) + (hash >> 2);
        return hash;
    }
};
bool complete(df::building* b) { return b && !b->flags.bits.almost_deleted && b->getBuildStage() >= b->getMaxBuildStage(); }
WorldCoord center(df::building* b) { return {b->centerx, b->centery, b->z}; }
std::string buildingName(df::building* b) { return DF2UTF(Buildings::getName(b)); }

template<class T> std::vector<T*> buildings(const std::vector<T*>& indexed) {
    if(!indexed.empty()) return indexed;
    std::vector<T*> result;
    for(auto b : df::global::world->buildings.all)
        if(auto typed = virtual_cast<T>(b)) result.push_back(typed);
    return result;
}
bool tileInBuilding(const df::building* b, int32_t x, int32_t y) {
    const auto& room = b->room;
    if(room.extents && room.width > 0 && room.height > 0)
        return x >= room.x && int64_t{x} < int64_t{room.x} + room.width &&
            y >= room.y && int64_t{y} < int64_t{room.y} + room.height &&
            room.extents[(x - room.x) + (y - room.y) * room.width] != df::building_extents_type::None;
    return x >= b->x1 && x <= b->x2 && y >= b->y1 && y <= b->y2;
}
std::string locationType(df::abstract_building* loc) {
    if(virtual_cast<df::abstract_building_inn_tavernst>(loc)) return "INN_TAVERN";
    if(virtual_cast<df::abstract_building_templest>(loc)) return "TEMPLE";
    if(virtual_cast<df::abstract_building_libraryst>(loc)) return "LIBRARY";
    if(virtual_cast<df::abstract_building_guildhallst>(loc)) return "GUILDHALL";
    if(virtual_cast<df::abstract_building_tombst>(loc)) return "TOMB";
    if(virtual_cast<df::abstract_building_dungeonst>(loc)) return "DUNGEON";
    if(virtual_cast<df::abstract_building_mead_hallst>(loc)) return "MEAD_HALL";
    if(virtual_cast<df::abstract_building_keepst>(loc)) return "KEEP";
    if(virtual_cast<df::abstract_building_counting_housest>(loc)) return "COUNTING_HOUSE";
    return ENUM_KEY_STR(abstract_building_type, loc->getType());
}
template<class T> void region(T& item, df::building* b) {
    item.building_id = b->id;
    item.z = b->z;
    item.x1 = b->x1; item.y1 = b->y1; item.x2 = b->x2; item.y2 = b->y2;
    if(b->room.extents && b->room.width > 0 && b->room.height > 0) {
        item.x1 = std::min(b->x1, b->room.x); item.y1 = std::min(b->y1, b->room.y);
        item.x2 = std::max(b->x2, b->room.x + b->room.width - 1);
        item.y2 = std::max(b->y2, b->room.y + b->room.height - 1);
    }
    for(int32_t y = item.y1; y <= item.y2; ++y) {
        int32_t run = -1;
        for(int32_t x = item.x1; x <= item.x2; ++x) {
            if(tileInBuilding(b, x, y)) {
                if(run < 0) run = x;
                ++item.total_tiles;
            } else if(run >= 0) {
                item.spans.push_back({y, run, x - 1});
                run = -1;
            }
        }
        if(run >= 0) item.spans.push_back({y, run, item.x2});
    }
    if(tileInBuilding(b, b->centerx, b->centery)) item.center = center(b);
    else if(!item.spans.empty()) {
        const auto& span = item.spans[item.spans.size() / 2];
        item.center = {(span.x1 + span.x2) / 2, span.y, b->z};
    }
}
std::string category(df::building_stockpilest* sp) {
    const auto& f = sp->settings.flags.bits;
    const std::pair<bool, const char*> categories[] = {
        {f.animals, "animals"}, {f.food, "food"}, {f.furniture, "furniture"},
        {f.corpses, "corpses"}, {f.refuse, "refuse"}, {f.stone, "stone"},
        {f.ammo, "ammo"}, {f.coins, "coins"}, {f.bars_blocks, "bars_blocks"},
        {f.gems, "gems"}, {f.finished_goods, "finished_goods"}, {f.leather, "leather"},
        {f.cloth, "cloth"}, {f.wood, "wood"}, {f.weapons, "weapons"},
        {f.armor, "armor"}, {f.sheet, "sheet"}};
    std::string result = "empty";
    for(const auto& [enabled, key] : categories) if(enabled) {
        if(result != "empty") return "mixed";
        result = key;
    }
    return result;
}
void containers(StockpileOverlayItem& item, df::building_stockpilest* sp) {
    const auto& storage = sp->storage;
    item.max_barrels = storage.max_barrels;
    item.max_bins = storage.max_bins;
    item.max_wheelbarrows = storage.max_wheelbarrows;
    const auto size = std::min(storage.container_type.size(), storage.container_item_id.size());
    for(size_t i = 0; i < size; ++i) {
        const auto object = df::item::find(storage.container_item_id[i]);
        if(object && (object->flags.bits.garbage_collect || object->flags.bits.removed)) continue;
        switch(storage.container_type[i]) {
        case df::item_type::BIN: ++item.bin_count; break;
        case df::item_type::BARREL: ++item.barrel_count; break;
        case df::item_type::TOOL: {
            bool wheelbarrow = item.max_wheelbarrows > 0 && item.max_barrels == 0;
            if(object) {
                wheelbarrow = false;
                auto tool = virtual_cast<df::item_toolst>(object);
                if(auto def = tool ? tool->subtype : virtual_cast<df::itemdef_toolst>(Items::getSubtypeDef(df::item_type::TOOL, object->getSubtype())))
                    wheelbarrow = std::find(def->tool_use.begin(), def->tool_use.end(), df::tool_uses::HEAVY_OBJECT_HAULING) != def->tool_use.end();
            }
            if(wheelbarrow) ++item.wheelbarrow_count;
            else ++item.barrel_count;
            break;
        }
        default: break;
        }
    }
}
HospitalSummary hospitalSummary(df::abstract_building_hospitalst* hosp) {
    HospitalSummary result;
    result.location_id = hosp->id;
    result.display_name = DF2UTF(Translation::translateName(&hosp->name));
    const auto& c = hosp->contents;
    result.splints = {c.count_splints, c.desired_splints, 1};
    result.thread = {c.count_thread, c.desired_thread, 15000};
    result.cloth = {c.count_cloth, c.desired_cloth, 10000};
    result.crutches = {c.count_crutches, c.desired_crutches, 1};
    result.powder = {c.count_powder, c.desired_powder, 150};
    result.buckets = {c.count_buckets, c.desired_buckets, 1};
    result.soap = {c.count_soap, c.desired_soap, 150};
    return result;
}
}
std::shared_ptr<const OverlaySnapshot> collectSpatialOverlay(uint64_t generation) {
    using namespace DFHack;
    using namespace df::global;
    const auto start = std::chrono::steady_clock::now();
    auto result = std::make_shared<OverlaySnapshot>();
    result->overlay_generation = generation;
    if(world) {
        std::unordered_set<TileKey, TileHash> occupied;
        const auto& items = !world->items.other.IN_PLAY.empty() ? world->items.other.IN_PLAY : world->items.all;
        for(auto item : items) if(item && item->flags.bits.on_ground && !item->flags.bits.garbage_collect &&
            !item->flags.bits.removed && !item->flags.bits.in_building && !item->flags.bits.construction)
            occupied.emplace(item->pos.x, item->pos.y, item->pos.z);

        auto piles = buildings(world->buildings.other.STOCKPILE);
        std::erase_if(piles, [](auto sp) { return !complete(sp); });
        std::unordered_map<int32_t, df::building_stockpilest*> pile_by_id;
        std::unordered_map<int32_t, WorldCoord> pile_centers;
        std::unordered_map<int32_t, std::string> pile_names;
        for(auto sp : piles) {
            StockpileOverlayItem item;
            region(item, sp);
            item.stockpile_number = sp->stockpile_number;
            item.display_name = !sp->name.empty() ? DF2UTF(sp->name) : "Stockpile #" + std::to_string(sp->stockpile_number);
            if(item.total_tiles <= 0) continue;
            pile_by_id.emplace(sp->id, sp);
            pile_centers.emplace(sp->id, item.center);
            pile_names.emplace(sp->id, item.display_name);
            item.primary_category_key = category(sp);
            item.use_links_only = sp->stockpile_flag.bits.use_links_only;
            for(const auto& span : item.spans)
                for(int32_t x = span.x1; x <= span.x2; ++x)
                    item.occupied_tiles += occupied.contains({x, span.y, sp->z});
            containers(item, sp);
            result->stockpiles.push_back(std::move(item));
        }
        using EdgeKey = std::tuple<SupplyLinkKind, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t>;
        std::map<EdgeKey, SupplyLinkEdge> edges;
        std::unordered_set<int32_t> has_valid_input_source;
        const auto add = [&](SupplyLinkKind kind, int32_t from, int32_t to, WorldCoord a, WorldCoord b,
                             const std::string& from_name, const std::string& to_name) {
            edges.try_emplace({kind, from, to, a.x, a.y, a.z, b.x, b.y, b.z},
                              SupplyLinkEdge{from, to, a, b, from_name, to_name, kind, b.z - a.z});
            if(kind != SupplyLinkKind::PileToWorkshop && kind != SupplyLinkKind::HaulingTake)
                has_valid_input_source.insert(to);
        };
        const auto pile_link = [&](df::building_stockpilest* from, df::building_stockpilest* to) {
            if(!complete(from) || !complete(to) || from == to || !pile_by_id.contains(from->id) || !pile_by_id.contains(to->id)) return;
            add(SupplyLinkKind::PileToPile, from->id, to->id, pile_centers.at(from->id), pile_centers.at(to->id),
                pile_names.at(from->id), pile_names.at(to->id));
        };
        const auto workshop_link = [&](df::building_stockpilest* sp, df::building* ws, bool input) {
            if(!complete(sp) || !complete(ws) || !pile_by_id.contains(sp->id)) return;
            const auto pos = pile_centers.at(sp->id);
            const auto& name = pile_names.at(sp->id);
            if(input) add(SupplyLinkKind::WorkshopToPile, ws->id, sp->id, center(ws), pos, buildingName(ws), name);
            else add(SupplyLinkKind::PileToWorkshop, sp->id, ws->id, pos, center(ws), name, buildingName(ws));
        };
        std::vector<df::hauling_stop*> stops;
        std::unordered_set<df::hauling_stop*> seen_stops;
        const auto add_stop = [&](df::hauling_stop* stop) {
            if(stop && seen_stops.insert(stop).second) stops.push_back(stop);
        };
        if(plotinfo) for(auto route : plotinfo->hauling.routes) if(route)
            for(auto stop : route->stops) add_stop(stop);
        for(auto sp : piles) {
            for(auto to : sp->links.give_to_pile) pile_link(sp, to);
            for(auto from : sp->links.take_from_pile) pile_link(from, sp);
            for(auto ws : sp->links.give_to_workshop) workshop_link(sp, ws, false);
            for(auto ws : sp->links.take_from_workshop) workshop_link(sp, ws, true);
            for(auto stop : sp->linked_stops) add_stop(stop);
        }
        const auto scan_workshops = [&](const auto& workshops) {
            for(auto ws : workshops) if(complete(ws)) {
                auto links = ws->getStockpileLinks();
                if(!links) links = &ws->profile.links;
                for(auto sp : links->give_to_pile) workshop_link(sp, ws, true);
                for(auto sp : links->take_from_pile) workshop_link(sp, ws, false);
            }
        };
        scan_workshops(buildings(world->buildings.other.WORKSHOP_ANY));
        scan_workshops(buildings(world->buildings.other.FURNACE_ANY));
        for(auto stop : stops) for(auto link : stop->stockpiles) {
            if(!link || !pile_by_id.contains(link->building_id)) continue;
            const auto id = link->building_id;
            const auto pos = pile_centers.at(id);
            const auto stop_pos = stop->pos.isValid() ? WorldCoord{stop->pos.x, stop->pos.y, stop->pos.z} : pos;
            const auto name = stop->name.empty() ? "Hauling stop #" + std::to_string(stop->id) : DF2UTF(stop->name);
            if(link->mode.bits.give) add(SupplyLinkKind::HaulingGive, stop->id, id, stop_pos, pos, name, pile_names.at(id));
            if(link->mode.bits.take) add(SupplyLinkKind::HaulingTake, id, stop->id, pos, stop_pos, pile_names.at(id), name);
        }
        std::unordered_set<TileKey, TileHash> catching_floors, open_floors;
        for(auto b : world->buildings.all) if(complete(b)) {
            bool catches = false, opens = false;
            if(auto bridge = virtual_cast<df::building_bridgest>(b)) catches = !bridge->gate_flags.bits.raised;
            else if(auto hatch = virtual_cast<df::building_hatchst>(b)) {
                catches = hatch->door_flags.bits.closed; opens = !catches;
            } else if(auto grate = virtual_cast<df::building_grate_floorst>(b)) {
                catches = grate->gate_flags.bits.closed; opens = !catches;
            } else if(auto bars = virtual_cast<df::building_bars_floorst>(b)) {
                catches = bars->gate_flags.bits.closed; opens = !catches;
            }
            if(catches || opens) for(int32_t y = b->y1; y <= b->y2; ++y)
                for(int32_t x = b->x1; x <= b->x2; ++x) if(tileInBuilding(b, x, y))
                    (catches ? catching_floors : open_floors).emplace(x, y, b->z);
        }
        for(auto trap : buildings(world->buildings.other.TRAP)) {
            if(!complete(trap) || trap->trap_type != df::trap_type::TrackStop || !trap->track_stop_info.track_flags.bits.use_dump) continue;
            const int32_t x = trap->centerx + trap->track_stop_info.dump_x_shift;
            const int32_t y = trap->centery + trap->track_stop_info.dump_y_shift;
            int32_t z = trap->z;
            if(Maps::isValidTilePos(x, y, z)) while(z > 0) {
                if(catching_floors.contains({x, y, z})) break;
                const auto occ = Maps::getTileOccupancy(x, y, z);
                if(occ && (occ->bits.building == df::tile_building_occ::Floored ||
                    occ->bits.building == df::tile_building_occ::Impassable ||
                    occ->bits.building == df::tile_building_occ::Obstacle ||
                    (occ->bits.building == df::tile_building_occ::Dynamic && !open_floors.contains({x, y, z})))) break;
                const auto tt = Maps::getTileType(x, y, z);
                if(!tt) break;
                const auto shape = ENUM_ATTR(tiletype, shape, *tt);
                if(shape != df::tiletype_shape::EMPTY && shape != df::tiletype_shape::RAMP_TOP) break;
                --z;
            }
            for(auto sp : piles) if(pile_by_id.contains(sp->id) && sp->z == z && tileInBuilding(sp, x, y))
                add(SupplyLinkKind::TrackStopDump, trap->id, sp->id, center(trap), {x, y, z}, buildingName(trap), pile_names.at(sp->id));
        }
        for(auto& [key, edge] : edges) result->links.push_back(std::move(edge));
        for(auto& item : result->stockpiles) {
            item.isolated_links_only_warning = item.use_links_only && !has_valid_input_source.contains(item.building_id);
            result->isolated_stockpile_count += item.isolated_links_only_warning;
        }

        std::unordered_map<int32_t, df::abstract_building*> locations;
        std::unordered_map<int32_t, df::abstract_building_hospitalst*> hospital_by_building;
        // C++ equivalent of dfhack.world.getCurrentSite() in library/lua/dfhack.lua.
        auto site = df::world_site::find(World::GetCurrentSiteId());
        if(!site && plotinfo) site = df::world_site::find(plotinfo->site_id);
        if(site) for(auto loc : site->buildings) if(loc) {
            locations.emplace(loc->id, loc);
            if(auto hosp = virtual_cast<df::abstract_building_hospitalst>(loc))
                for(auto id : hosp->contents.building_ids) hospital_by_building[id] = hosp;
        }
        const auto zones = buildings(world->buildings.other.ANY_ZONE);
        const auto location = [&](df::building_civzonest* zone) -> df::abstract_building* {
            if(const auto it = hospital_by_building.find(zone->id); it != hospital_by_building.end()) return it->second;
            if(const auto it = locations.find(zone->location_id); it != locations.end()) return it->second;
            return nullptr;
        };
        std::unordered_map<df::abstract_building_hospitalst*, HospitalSummary> hospitals;
        std::unordered_map<df::abstract_building_hospitalst*, std::unordered_set<int32_t>> hospital_furniture;
        for(auto zone : zones) if(zone) if(auto hosp = virtual_cast<df::abstract_building_hospitalst>(location(zone))) {
            auto [it, inserted] = hospitals.try_emplace(hosp);
            if(inserted) it->second = hospitalSummary(hosp);
            auto& summary = it->second;
            for(auto b : zone->contained_buildings) if(complete(b) && hospital_furniture[hosp].insert(b->id).second) {
                if(virtual_cast<df::building_bedst>(b)) ++summary.beds;
                else if(virtual_cast<df::building_tablest>(b)) ++summary.tables;
                else if(virtual_cast<df::building_traction_benchst>(b)) ++summary.traction_benches;
                else if(virtual_cast<df::building_boxst>(b)) ++summary.containers;
                else switch(b->getType()) {
                case df::building_type::Bed: ++summary.beds; break;
                case df::building_type::Table: ++summary.tables; break;
                case df::building_type::TractionBench: ++summary.traction_benches; break;
                case df::building_type::Box: ++summary.containers; break;
                default: break;
                }
            }
        }
        for(auto zone : zones) {
            if(!zone) continue;
            CivzoneOverlayItem item;
            region(item, zone);
            if(item.total_tiles <= 0) continue;
            item.zone_num = zone->zone_num;
            item.display_name = buildingName(zone);
            item.zone_type_key = ENUM_KEY_STR(civzone_type, zone->type);
            item.active = zone->spec_sub_flag.bits.active;
            item.assigned_unit_count = static_cast<int32_t>(zone->assigned_units.size());
            if(zone->assigned_unit_id >= 0) if(auto owner = df::unit::find(zone->assigned_unit_id))
                item.owner_name = DF2UTF(Translation::translateName(Units::getVisibleName(owner)));
            for(auto b : zone->contained_buildings) if(complete(b)) ++item.room_furniture_count;
            if(auto loc = location(zone)) {
                item.location_id = loc->id;
                if(auto hosp = virtual_cast<df::abstract_building_hospitalst>(loc)) {
                    item.location_type_key = "HOSPITAL";
                    item.is_hospital = true;
                    ++result->hospital_zone_count;
                    item.hospital = hospitals.at(hosp);
                } else item.location_type_key = locationType(loc);
            }
            result->zones.push_back(std::move(item));
        }
    }
    result->last_overlay_collect_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return result;
}
}
