#include "phase7_construction.h"
#include "ColorText.h"
#include "TileTypes.h"
#include "modules/Buildings.h"
#include "modules/Constructions.h"
#include "modules/Designations.h"
#include "modules/Items.h"
#include "modules/Job.h"
#include "modules/Maps.h"
#include "modules/Materials.h"
#include "modules/Translation.h"
#include "modules/World.h"
#include "df/block_square_event_designation_priorityst.h"
#include "df/block_square_event_material_spatterst.h"
#include "df/builtin_mats.h"
#include "df/material.h"
#include "df/material_flags.h"
#include "df/building_constructionst.h"
#include "df/building_actual.h"
#include "df/buildingitemst.h"
#include "df/building_item_role_type.h"
#include "df/building_def.h"
#include "df/building_def_item.h"
#include "df/building_siegeenginest.h"
#include "df/building_stockpilest.h"
#include "df/building_trapst.h"
#include "df/construction.h"
#include "df/enabler.h"
#include "df/general_ref_building_holderst.h"
#include "df/general_ref_building_triggertargetst.h"
#include "df/global_objects.h"
#include "df/graphic.h"
#include "df/hauling_route.h"
#include "df/hauling_stop.h"
#include "df/item.h"
#include "df/itemdef_toolst.h"
#include "df/job.h"
#include "df/job_item.h"
#include "df/map_block.h"
#include "df/plotinfost.h"
#include "df/plant.h"
#include "df/plant_root_tile.h"
#include "df/plant_tree_info.h"
#include "df/plant_tree_tile.h"
#include "df/route_stockpile_link.h"
#include "df/stop_depart_condition.h"
#include "df/vehicle.h"
#include "df/world.h"
#include "df/workshop_type.h"
#include "df/furnace_type.h"
#include "df/game_mode.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

namespace modern_ui {
namespace {
using namespace DFHack;
using df::global::world;
using df::global::plotinfo;
using IT = df::item_type;
using BT = df::building_type;
using DT = DesignationTool;
using Shape = df::tiletype_shape;
bool error(color_ostream& out, const std::string& message) {
    out.printerr("chronicle-ui: {}\n", message); return false;
}
void redraw() {
    if(df::global::gps) df::global::gps->force_full_display_count = std::max<int16_t>(2, df::global::gps->force_full_display_count);
    if(df::global::enabler) df::global::enabler->flag.whole |= 1;
}
bool validPos(int x, int y, int z) {
    return x >= 0 && y >= 0 && z >= 0 && x < world->map.x_count && y < world->map.y_count && z < world->map.z_count;
}
bool toolUse(df::item* item, df::tool_uses use) {
    if(item->getType() != IT::TOOL) return false;
    auto def = df::itemdef_toolst::find(item->getSubtype());
    return def && std::find(def->tool_use.begin(), def->tool_use.end(), use) != def->tool_use.end();
}
bool available(df::item* item) {
    if(!item || item->flags.bits.artifact || item->isAssignedToStockpile()) return false;
    auto cur=item;
    for(int depth=0; ; ++depth) {
        if(depth>8) return false;
        const auto& f=cur->flags.bits;
        if(f.in_job || f.in_building || f.construction || f.forbid || f.dump || f.melt || f.rotten || f.owned ||
           f.trader || f.hostile || f.removed || f.garbage_collect || f.encased || f.on_fire || f.spider_web) return false;
        if(Items::getHolderUnit(cur) || (cur!=item && toolUse(cur,df::tool_uses::HEAVY_OBJECT_HAULING))) return false;
        auto parent=Items::getContainer(cur);
        if(!parent) {
            if(f.in_inventory) return false;
            if(!f.on_ground) {
                auto* holder=virtual_cast<df::building_actual>(Items::getHolderBuilding(cur));
                if(!holder || std::none_of(holder->contained_items.begin(),holder->contained_items.end(),
                    [cur](const auto* entry) {
                        return entry && entry->item==cur && entry->use_mode==df::building_item_role_type::TEMP;
                    })) return false;
            }
            break;
        }
        cur=parent;
    }
    auto p=Items::getPosition(item);
    return validPos(p.x,p.y,p.z) && Maps::getTileBlock(p) && !Maps::getTileDesignation(p)->bits.hidden;
}
int distance(df::coord a, df::coord b) { return std::abs(a.x-b.x) + std::abs(a.y-b.y) + std::abs(a.z-b.z); }
bool allowsAdjacentWork(BT type) {
    return type==BT::Construction || type==BT::Bridge || type==BT::Well || type==BT::Hatch ||
        type==BT::GrateFloor || type==BT::BarsFloor || type==BT::WaterWheel ||
        type==BT::AxleHorizontal || type==BT::AxleVertical || type==BT::GearAssembly || type==BT::Rollers;
}
bool reachable(df::item* item, df::coord anchor, bool allow_adjacent) {
    const auto p = Items::getPosition(item);
    // An open bridge/well or a wall blueprint is reached from an adjacent floor.
    if(Maps::canWalkBetween(p, anchor)) return true;
    if(!allow_adjacent) return false;
    for(const auto offset : {df::coord(0,-1,0),df::coord(0,1,0),df::coord(1,0,0),df::coord(-1,0,0)})
        if(Maps::canWalkBetween(p, anchor + offset)) return true;
    return false;
}
bool choiceMatches(df::item* item, const MaterialChoice& choice) {
    return choice.auto_closest ||
        ((choice.item_type < 0 || item->getType() == choice.item_type) &&
         (choice.item_subtype < 0 || item->getSubtype() == choice.item_subtype) &&
         (choice.mat_type < 0 || item->getMaterial() == choice.mat_type) &&
         (choice.mat_index < 0 || item->getMaterialIndex() == choice.mat_index));
}
struct Box { int x1,y1,z1,x2,y2,z2; };
bool clippedBox(const Phase7CommandPayload& p, Box& b, color_ostream& out) {
    if(p.corner_ax == -30000 || p.corner_ay == -30000 || p.corner_az == -30000 ||
       p.corner_bx == -30000 || p.corner_by == -30000 || p.corner_bz == -30000) return error(out,"box corners are missing.");
    normalizeBoxBounds(p.corner_ax,p.corner_ay,p.corner_az,p.corner_bx,p.corner_by,p.corner_bz,b.x1,b.y1,b.z1,b.x2,b.y2,b.z2);
    b.x1=std::max(0,b.x1); b.y1=std::max(0,b.y1); b.z1=std::max(0,b.z1);
    b.x2=std::min(world->map.x_count-1,b.x2); b.y2=std::min(world->map.y_count-1,b.y2); b.z2=std::min(world->map.z_count-1,b.z2);
    if(b.x1>b.x2 || b.y1>b.y2 || b.z1>b.z2) return error(out,"box is outside the loaded map.");
    return true;
}
bool inBox(df::coord p, const Box& b) {
    return p.x>=b.x1 && p.x<=b.x2 && p.y>=b.y1 && p.y<=b.y2 && p.z>=b.z1 && p.z<=b.z2;
}
bool naturalRock(df::tiletype tt) {
    auto mat=tileMaterial(tt);
    return mat==df::tiletype_material::STONE || mat==df::tiletype_material::MINERAL || mat==df::tiletype_material::LAVA_STONE;
}
bool treeInBox(df::plant* plant, const Box& b) {
    auto visibleTree=[](df::coord pos) {
        auto des=Maps::getTileDesignation(pos);
        auto tt=Maps::getTileType(pos);
        return des && !des->bits.hidden && tt && tileMaterial(*tt)==df::tiletype_material::TREE;
    };
    auto tree=plant->tree_info;
    if(!tree) return inBox(plant->pos,b) && visibleTree(plant->pos);
    const int x0=plant->pos.x-tree->dim_x/2, y0=plant->pos.y-tree->dim_y/2;
    for(int z=std::max(b.z1,plant->pos.z-tree->roots_depth);z<=std::min(b.z2,plant->pos.z+tree->body_height-1);++z)
        for(int y=std::max(b.y1,y0);y<=std::min(b.y2,y0+tree->dim_y-1);++y)
            for(int x=std::max(b.x1,x0);x<=std::min(b.x2,x0+tree->dim_x-1);++x) {
                const int index=(y-y0)*tree->dim_x+x-x0;
                const int dz=z-plant->pos.z;
                const auto part=dz<0?tree->roots[-1-dz][index].whole:tree->body[dz][index].whole;
                if((part&0x7f)!=0 && visibleTree(df::coord(x,y,z))) return true;
            }
    return false;
}
void priorityAt(df::map_block* block, int x, int y, int priority) {
    df::block_square_event_designation_priorityst* event=nullptr;
    for(auto candidate:block->block_events)
        if((event=virtual_cast<df::block_square_event_designation_priorityst>(candidate))) break;
    if(!event) {
        event=df::allocate<df::block_square_event_designation_priorityst>();
        for(auto& column:event->priority) column.fill(4000);
        block->block_events.push_back(event);
    }
    event->priority[x][y]=std::clamp(priority,1,7)*1000;
}
bool applyDesignation(const Phase7CommandPayload& p, color_ostream& out) {
    if(p.designation_tool<=DT::None || p.designation_tool>DT::EraseDesignation) return error(out,"invalid designation tool.");
    Box b;
    if(!clippedBox(p,b,out)) return false;
    const auto tool=p.designation_tool;
    bool changed=false;
    if(tool>=DT::ItemForbid && tool<=DT::ItemUnhide) {
        for(auto item:world->items.all) {
            if(!item || item->flags.bits.trader || item->flags.bits.in_building || item->flags.bits.garbage_collect || item->flags.bits.removed) continue;
            // Containers on the ground are permitted; unit inventories are not.
            auto container=item;
            while(auto parent=Items::getContainer(container)) container=parent;
            if(!container->flags.bits.on_ground || container->flags.bits.in_inventory || container->flags.bits.in_building ||
               container->flags.bits.garbage_collect || container->flags.bits.removed) continue;
            auto pos=Items::getPosition(item);
            auto des=Maps::getTileDesignation(pos);
            if(!inBox(pos,b) || !des || des->bits.hidden) continue;
            switch(tool) {
            case DT::ItemForbid: item->flags.bits.forbid=true; break;
            case DT::ItemReclaim: item->flags.bits.forbid=false; break;
            case DT::ItemDump: item->flags.bits.dump=true; break;
            case DT::ItemUndump: item->flags.bits.dump=false; break;
            case DT::ItemMelt:
                if(!Items::markForMelting(item) && !item->flags.bits.melt) { out.printerr("chronicle-ui: item #{} cannot be melted.\n",item->id); continue; }
                break;
            case DT::ItemUnmelt: Items::cancelMelting(item); break;
            case DT::ItemHide: item->flags.bits.hidden=true; break;
            case DT::ItemUnhide: item->flags.bits.hidden=false; break;
            default: break;
            }
            changed=true;
        }
    } else {
        for(int z=b.z1;z<=b.z2;++z) for(int y=b.y1;y<=b.y2;++y) for(int x=b.x1;x<=b.x2;++x) {
            df::coord pos(x,y,z);
            auto block=Maps::getTileBlock(pos);
            if(!block) continue;
            auto& des=block->designation[x&15][y&15];
            auto& occ=block->occupancy[x&15][y&15];
            const auto tt=block->tiletype[x&15][y&15];
            const auto shape=tileShape(tt);
            bool applied=false;
            if(des.bits.hidden && tool!=DT::EraseDesignation) {
                if(tool<DT::Mine || tool>DT::Ramp || x==0 || y==0 || x==world->map.x_count-1 || y==world->map.y_count-1) continue;
                switch(tool) {
                case DT::Mine: des.bits.dig=df::tile_dig_designation::Default; break;
                case DT::Channel: des.bits.dig=df::tile_dig_designation::Channel; break;
                case DT::UpStair: des.bits.dig=df::tile_dig_designation::UpStair; break;
                case DT::DownStair: des.bits.dig=df::tile_dig_designation::DownStair; break;
                case DT::UpDownStair: des.bits.dig=df::tile_dig_designation::UpDownStair; break;
                case DT::Ramp: des.bits.dig=df::tile_dig_designation::Ramp; break;
                default: break;
                }
                occ.bits.dig_auto=p.auto_mine_veins && tool==DT::Mine;
                applied=true;
            } else if(tool>=DT::TrafficHigh && tool<=DT::TrafficRestricted) {
                switch(tool) {
                case DT::TrafficHigh: des.bits.traffic=df::tile_traffic::High; break;
                case DT::TrafficNormal: des.bits.traffic=df::tile_traffic::Normal; break;
                case DT::TrafficLow: des.bits.traffic=df::tile_traffic::Low; break;
                default: des.bits.traffic=df::tile_traffic::Restricted; break;
                }
                applied=true;
            } else if(tool==DT::EraseDesignation) {
                des.bits.dig=df::tile_dig_designation::No; des.bits.smooth=0;
                occ.bits.dig_auto=0; occ.bits.dig_marked=0;
                occ.bits.carve_track_north=0; occ.bits.carve_track_south=0; occ.bits.carve_track_east=0; occ.bits.carve_track_west=0;
                if(auto cons=virtual_cast<df::building_constructionst>(Buildings::findAtTile(pos)); cons && cons->getBuildStage()<cons->getMaxBuildStage())
                    Buildings::deconstruct(cons);
                applied=true;
            } else if(tool==DT::Mine && (tileMaterial(tt)==df::tiletype_material::CONSTRUCTION ||
                      virtual_cast<df::building_constructionst>(Buildings::findAtTile(pos)))) {
                applied=Constructions::designateRemove(pos);
            } else if(tool>=DT::Mine && tool<=DT::Ramp) {
                if(x==0 || y==0 || x==world->map.x_count-1 || y==world->map.y_count-1) continue;
                const auto mat=tileMaterial(tt);
                if(!(naturalRock(tt) || mat==df::tiletype_material::SOIL || mat==df::tiletype_material::FROZEN_LIQUID ||
                     mat==df::tiletype_material::GRASS_LIGHT || mat==df::tiletype_material::GRASS_DARK ||
                     mat==df::tiletype_material::GRASS_DRY || mat==df::tiletype_material::GRASS_DEAD)) continue;
                const bool wall=shape==Shape::WALL, floor=shape==Shape::FLOOR || shape==Shape::BOULDER || shape==Shape::PEBBLES;
                const bool stairs=shape==Shape::STAIR_UP || shape==Shape::STAIR_DOWN || shape==Shape::STAIR_UPDOWN;
                df::tile_dig_designation dig=df::tile_dig_designation::No;
                switch(tool) {
                case DT::Mine: if(wall || shape==Shape::RAMP || shape==Shape::STAIR_UP || shape==Shape::STAIR_UPDOWN) dig=df::tile_dig_designation::Default; break;
                case DT::Channel: if(wall || floor || stairs || shape==Shape::RAMP) dig=df::tile_dig_designation::Channel; break;
                case DT::UpStair: if(wall || shape==Shape::RAMP) dig=df::tile_dig_designation::UpStair; break;
                case DT::DownStair: if(wall || floor || shape==Shape::STAIR_UP || shape==Shape::RAMP) dig=df::tile_dig_designation::DownStair; break;
                case DT::UpDownStair: if(wall || shape==Shape::STAIR_UP || shape==Shape::STAIR_DOWN || shape==Shape::RAMP) dig=df::tile_dig_designation::UpDownStair; break;
                case DT::Ramp: if(wall) dig=df::tile_dig_designation::Ramp; break;
                default: break;
                }
                if(dig!=df::tile_dig_designation::No) {
                    des.bits.dig=dig;
                    // DF suppresses non-default jobs when dig_auto is set (dig.cpp).
                    occ.bits.dig_auto=p.auto_mine_veins && tool==DT::Mine;
                    applied=true;
                }
            } else if(tool==DT::GatherPlants && shape==Shape::SHRUB) {
                des.bits.dig=df::tile_dig_designation::Default; applied=true;
            } else if(naturalRock(tt)) {
                bool smooth=tileSpecial(tt)==df::tiletype_special::SMOOTH;
                if(tool==DT::SmoothStone && !smooth && (shape==Shape::WALL || shape==Shape::FLOOR)) { des.bits.smooth=1; applied=true; }
                if(tool==DT::EngraveStone && smooth && (shape==Shape::WALL || shape==Shape::FLOOR)) { des.bits.smooth=2; applied=true; }
                if(tool==DT::CarveFortification && smooth && shape==Shape::WALL) { des.bits.smooth=1; applied=true; }
                if(tool==DT::CarveTrack && (shape==Shape::FLOOR || shape==Shape::RAMP)) {
                    auto mask=computeTrackConnectivityMask(x,y,b.x1,b.y1,b.x2,b.y2);
                    occ.bits.carve_track_north|=(mask&1)!=0; occ.bits.carve_track_south|=(mask&2)!=0;
                    occ.bits.carve_track_east|=(mask&4)!=0; occ.bits.carve_track_west|=(mask&8)!=0;
                    for(auto* link=world->jobs.list.next; link; link=link->next) {
                        auto* job=link->item;
                        if(!job || job->pos!=pos || job->job_type!=df::job_type::CarveTrack) continue;
                        auto& flags=job->specflag.carve_track_flags.bits;
                        flags.carve_track_north|=occ.bits.carve_track_north;
                        flags.carve_track_south|=occ.bits.carve_track_south;
                        flags.carve_track_east|=occ.bits.carve_track_east;
                        flags.carve_track_west|=occ.bits.carve_track_west;
                    }
                    applied=true;
                }
            }
            if(applied) {
                if(tool<DT::TrafficHigh) priorityAt(block,x&15,y&15,p.priority);
                block->flags.bits.designated=true; changed=true;
            }
        }
    }
    if(tool==DT::ChopTrees) {
        for(auto plant:world->plants.all) {
            if(!plant || ENUM_ATTR(plant_type,is_shrub,plant->type) || !treeInBox(plant,b)) continue;
            const auto des_pos=Designations::getPlantDesignationTile(plant);
            auto block=Maps::getTileBlock(des_pos);
            if(!block || block->designation[des_pos.x&15][des_pos.y&15].bits.hidden) continue;
            if(Designations::isPlantMarked(plant) || Designations::markPlant(plant)) {
                priorityAt(block,des_pos.x&15,des_pos.y&15,p.priority);
                block->flags.bits.designated=true; changed=true;
            }
        }
    }
    if(tool==DT::EraseDesignation) {
        for(auto plant:world->plants.all) {
            if(!plant || ENUM_ATTR(plant_type,is_shrub,plant->type) || !treeInBox(plant,b)) continue;
            const auto des_pos=Designations::getPlantDesignationTile(plant);
            auto block=Maps::getTileBlock(des_pos);
            if(!block) continue;
            auto& dig=block->designation[des_pos.x&15][des_pos.y&15].bits;
            if(dig.dig!=df::tile_dig_designation::No) { dig.dig=df::tile_dig_designation::No; changed=true; }
            for(auto* link=world->jobs.list.next; link; ) {
                auto* job=link->item;
                link=link->next;
                if(job && job->pos==des_pos && job->job_type==df::job_type::FellTree) {
                    Job::removeJob(job); changed=true;
                }
            }
        }
        for(auto* link=world->jobs.list.next; link; ) {
            auto* next=link->next;
            auto* job=link->item;
            link=next;
            if(!job || !inBox(job->pos,b)) continue;
            switch(job->job_type) {
            case df::job_type::Dig: case df::job_type::CarveUpwardStaircase:
            case df::job_type::CarveDownwardStaircase: case df::job_type::CarveUpDownStaircase:
            case df::job_type::CarveRamp: case df::job_type::DigChannel:
            case df::job_type::FellTree: case df::job_type::GatherPlants:
            case df::job_type::SmoothWall: case df::job_type::SmoothFloor:
            case df::job_type::DetailWall: case df::job_type::DetailFloor:
            case df::job_type::CarveFortification: case df::job_type::CarveTrack:
            case df::job_type::RemoveConstruction: case df::job_type::RemoveStairs:
                Job::removeJob(job); changed=true; break;
            default: break;
            }
        }
    }
    if(changed) { Job::checkDesignationsNow(); redraw(); }
    else error(out,"no applicable tiles or items in designation box.");
    return changed;
}

// Recipes follow dfhack/buildings.lua, with concrete items validated here because
// Buildings::constructWithItems only checks in_job, not the building's recipe.
using Recipe=std::vector<df::job_item>;
df::job_item& need(Recipe& recipe, IT type=IT::NONE, int count=1) {
    auto& req=recipe.emplace_back(); req.item_type=type; req.quantity=count; return req;
}
void material(Recipe& r, int count=1) { need(r,IT::NONE,count).flags2.bits.building_material=true; }
bool furnitureRecipe(BT type, Recipe& r) {
    switch(type) {
    case BT::Bed: need(r,IT::BED); break;
    case BT::Table: need(r,IT::TABLE); break;
    case BT::Chair: need(r,IT::CHAIR); break;
    case BT::Cabinet: need(r,IT::CABINET); break;
    case BT::Box: need(r,IT::BOX).flags1.bits.empty=true; break;
    case BT::Coffin: need(r,IT::COFFIN); break;
    case BT::Armorstand: need(r,IT::ARMORSTAND); break;
    case BT::Weaponrack: need(r,IT::WEAPONRACK); break;
    case BT::Statue: need(r,IT::STATUE); break;
    case BT::Door: need(r,IT::DOOR); break;
    case BT::Floodgate: need(r,IT::FLOODGATE); break;
    case BT::Hatch: need(r,IT::HATCH_COVER); break;
    case BT::GrateWall: case BT::GrateFloor: need(r,IT::GRATE); break;
    case BT::BarsVertical: case BT::BarsFloor: need(r,IT::BAR).flags3.bits.metal=true; break;
    case BT::Cage: need(r,IT::CAGE); break;
    case BT::Chain: need(r,IT::CHAIN); break;
    case BT::TractionBench: need(r,IT::TRACTION_BENCH); break;
    case BT::Slab: need(r,IT::SLAB); break;
    case BT::NestBox: need(r,IT::TOOL).has_tool_use=df::tool_uses::NEST_BOX; break;
    case BT::Hive: need(r,IT::TOOL).has_tool_use=df::tool_uses::HIVE; break;
    case BT::Bookcase: need(r,IT::TOOL).has_tool_use=df::tool_uses::BOOKCASE; break;
    case BT::Well: need(r,IT::BLOCKS); need(r,IT::BUCKET).flags2.bits.lye_milk_free=true; need(r,IT::CHAIN); need(r,IT::TRAPPARTS); break;
    case BT::TradeDepot: material(r,3); break;
    case BT::Support: case BT::ArcheryTarget: material(r); break;
    case BT::AnimalTrap: need(r,IT::ANIMALTRAP).flags1.bits.empty=true; break;
    case BT::WindowGlass: need(r,IT::WINDOW); break;
    case BT::WindowGem: need(r,IT::SMALLGEM,3); break;
    case BT::Instrument: need(r,IT::INSTRUMENT); break;
    case BT::DisplayFurniture: need(r,IT::TOOL).has_tool_use=df::tool_uses::DISPLAY_OBJECT; break;
    case BT::OfferingPlace: need(r,IT::TOOL).has_tool_use=df::tool_uses::PLACE_OFFERING; break;
    default: return false;
    }
    return true;
}
bool recipeFor(const BlueprintSpec& s, BT& type, Recipe& r) {
    if(!validBlueprintSpecBounds(s)) return false;
    const bool custom=(s.kind==BlueprintKind::Workshop && s.subtype==df::workshop_type::Custom) ||
                      (s.kind==BlueprintKind::Furnace && s.subtype==df::furnace_type::Custom);
    if(!custom && s.custom_type!=-1) return false;
    switch(s.kind) {
    case BlueprintKind::Construction:
        if(s.subtype<0 || s.subtype>df::construction_type::ReinforcedWall) return false;
        type=BT::Construction;
        if(s.subtype==df::construction_type::ReinforcedWall) {
            material(r,2); need(r,IT::BAR).flags3.bits.metal=true;
        } else material(r);
        break;
    case BlueprintKind::FarmPlot: type=BT::FarmPlot; break;
    case BlueprintKind::RoadDirt: type=BT::RoadDirt; break;
    case BlueprintKind::RoadPaved: type=BT::RoadPaved; material(r); break;
    case BlueprintKind::Bridge: type=BT::Bridge; material(r); break;
    case BlueprintKind::Furniture: type=static_cast<BT>(s.subtype); return furnitureRecipe(type,r);
    case BlueprintKind::Mechanical:
        type=static_cast<BT>(s.subtype);
        switch(type) {
        case BT::GearAssembly: need(r,IT::TRAPPARTS); break;
        case BT::AxleHorizontal: if(s.direction>1) return false; need(r,IT::WOOD); break;
        case BT::AxleVertical: need(r,IT::WOOD); break;
        case BT::WaterWheel: if(s.direction>1) return false; need(r,IT::WOOD,3); break;
        case BT::Windmill: need(r,IT::WOOD,4); break;
        case BT::ScrewPump: need(r,IT::BLOCKS); need(r,IT::TRAPCOMP).flags2.bits.screw=true; need(r,IT::PIPE_SECTION); break;
        case BT::Rollers: need(r,IT::TRAPPARTS); need(r,IT::CHAIN); break;
        default: return false;
        }
        break;
    case BlueprintKind::Trap:
        if(s.subtype<0 || s.subtype>df::trap_type::TrackStop) return false;
        type=BT::Trap;
        if(s.subtype==df::trap_type::TrackStop) material(r);
        else {
            need(r,IT::TRAPPARTS);
            if(s.subtype==df::trap_type::WeaponTrap) need(r).vector_id=df::job_item_vector_id::ANY_WEAPON;
        }
        break;
    case BlueprintKind::SiegeEngine:
        if(s.subtype<0 || s.subtype>df::siegeengine_type::BoltThrower) return false;
        type=BT::SiegeEngine;
        if(s.subtype==df::siegeengine_type::Catapult) need(r,IT::CATAPULTPARTS,3);
        else if(s.subtype==df::siegeengine_type::Ballista) need(r,IT::BALLISTAPARTS,3);
        else { need(r,IT::BOLT_THROWER_PARTS); need(r,IT::BIN).flags1.bits.empty=true; need(r,IT::TRAPPARTS); need(r,IT::CHAIN); }
        break;
    case BlueprintKind::Workshop: case BlueprintKind::Furnace: {
        const bool furnace=s.kind==BlueprintKind::Furnace;
        type=furnace?BT::Furnace:BT::Workshop;
        if(s.subtype<0 || s.subtype>(furnace?int(df::furnace_type::Custom):int(df::workshop_type::Tool))) return false;
        if(s.subtype==(furnace?int(df::furnace_type::Custom):int(df::workshop_type::Custom))) {
            auto def=df::building_def::find(s.custom_type);
            if(!def || def->building_type!=type || def->build_items.empty()) return false;
            for(auto raw:def->build_items) {
                auto& req=need(r,raw->item_type,std::max(1,raw->quantity));
                req.item_subtype=raw->item_subtype; req.mat_type=raw->mat_type; req.mat_index=raw->mat_index;
                req.flags1=raw->flags1; req.flags2=raw->flags2; req.flags3=raw->flags3; req.flags4=raw->flags4; req.flags5=raw->flags5;
                req.metal_ore=raw->metal_ore; req.min_dimension=raw->min_dimension; req.has_tool_use=raw->has_tool_use;
                req.reaction_class=raw->reaction_class; req.has_material_reaction_product=raw->has_material_reaction_product;
            }
        } else if(furnace) {
            material(r);
            r.back().flags2.bits.fire_safe=s.subtype<df::furnace_type::MagmaSmelter;
            r.back().flags2.bits.magma_safe=s.subtype>=df::furnace_type::MagmaSmelter;
        } else switch(static_cast<df::workshop_type>(s.subtype)) {
        case df::workshop_type::MetalsmithsForge: case df::workshop_type::MagmaForge: {
            const bool magma=s.subtype==df::workshop_type::MagmaForge;
            need(r,IT::ANVIL); material(r);
            for(auto& req:r) { req.flags2.bits.fire_safe=!magma; req.flags2.bits.magma_safe=magma; }
            break;
        }
        case df::workshop_type::Quern: need(r,IT::QUERN); break;
        case df::workshop_type::Millstone: need(r,IT::MILLSTONE); need(r,IT::TRAPPARTS); break;
        case df::workshop_type::Ashery: need(r,IT::BLOCKS); need(r,IT::BARREL).flags1.bits.empty=true; need(r,IT::BUCKET).flags2.bits.lye_milk_free=true; break;
        case df::workshop_type::Dyers: need(r,IT::BARREL).flags1.bits.empty=true; need(r,IT::BUCKET).flags2.bits.lye_milk_free=true; break;
        case df::workshop_type::Siege: material(r,3); break;
        default: material(r); break;
        }
        break;
    }
    default: return false;
    }
    return true;
}
bool matches(df::item* item, const df::job_item& req) {
    const auto type=item->getType();
    if(req.item_type!=IT::NONE && type!=req.item_type && !(req.item_type==IT::BOX && type==IT::BAG)) return false;
    if(req.item_subtype>=0 && item->getSubtype()!=req.item_subtype) return false;
    if(req.mat_type>=0 && item->getMaterial()!=req.mat_type) return false;
    if(req.mat_index>=0 && item->getMaterialIndex()!=req.mat_index) return false;
    if(req.has_tool_use!=df::tool_uses::NONE && !toolUse(item,req.has_tool_use)) return false;
    if(req.flags1.bits.empty || req.flags2.bits.lye_milk_free) {
        std::vector<df::item*> contents; Items::getContainedItems(item,&contents);
        if(req.flags1.bits.empty && !contents.empty()) return false;
        if(req.flags2.bits.lye_milk_free)
            for(auto contained:contents) if(MaterialInfo(contained).getToken()!="WATER") return false;
    }
    if(req.min_dimension>0 && item->getTotalDimension()<req.min_dimension) return false;
    ItemTypeInfo info(item); MaterialInfo mat(item);
    if(req.flags2.bits.building_material && type==IT::BAR && (!mat.isValid() || !mat.material->flags.is_set(df::material_flags::IS_METAL))) return false;
    if(req.flags3.bits.metal && (!mat.isValid() || !mat.material->flags.is_set(df::material_flags::IS_METAL))) return false;
    return info.matches(req,&mat);
}
std::vector<df::item*> candidates(const std::vector<int32_t>& ids, df::coord anchor, bool allow_adjacent) {
    std::vector<df::item*> result;
    for(auto id:ids) if(auto item=df::item::find(id); available(item) && reachable(item,anchor,allow_adjacent)) result.push_back(item);
    std::sort(result.begin(),result.end(),[&](auto a,auto b) {
        return std::make_pair(distance(Items::getPosition(a),anchor),a->id)<std::make_pair(distance(Items::getPosition(b),anchor),b->id);
    });
    return result;
}
// Distances also encode reachability: -1 means no connected work tile.
int materialDistance(df::item* item, BT type, df::coord pos, df::coord work_pos,
                     int w, int h, const std::set<uint16_t>& groups) {
    const auto p=Items::getPosition(item);
    if(!allowsAdjacentWork(type)) return reachable(item,work_pos,false)?distance(p,work_pos):-1;
    const auto group=Maps::getWalkableGroup(p);
    if(!group || !groups.contains(group)) return -1;
    return distance(p,df::coord(std::clamp<int>(p.x,pos.x,pos.x+w-1),
                               std::clamp<int>(p.y,pos.y,pos.y+h-1),pos.z));
}
std::vector<df::item*> candidates(const std::vector<int32_t>& ids, BT type, df::coord pos,
                                  df::coord work_pos, int w, int h,
                                  std::map<int32_t,int>& distances) {
    std::set<uint16_t> groups;
    std::unordered_map<uint16_t,std::vector<df::coord>> group_origins;
    if(type==BT::Construction)
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            const auto origin=pos+df::coord(x,y,0);
            std::vector<uint16_t> origin_groups;
            for(auto offset:{df::coord(0,0,0),df::coord(1,0,0),df::coord(-1,0,0),
                             df::coord(0,1,0),df::coord(0,-1,0)}) {
                const auto group=Maps::getWalkableGroup(origin+offset);
                if(group && std::find(origin_groups.begin(),origin_groups.end(),group)==origin_groups.end()) {
                    origin_groups.push_back(group);
                    group_origins[group].push_back(origin);
                }
            }
        }
    if(type!=BT::Construction && allowsAdjacentWork(type))
        for(int y=-1;y<=h;++y) for(int x=-1;x<=w;++x) {
            if((x<0 || x==w) && (y<0 || y==h)) continue;
            const auto tile=pos+df::coord(x,y,0);
            if(const auto group=Maps::getWalkableGroup(tile)) groups.insert(group);
        }
    std::vector<df::item*> result;
    for(auto id:ids) if(auto item=df::item::find(id); available(item)) {
        int d;
        if(type==BT::Construction) {
            const auto p=Items::getPosition(item);
            const auto g=Maps::getWalkableGroup(p);
            if(!g || !group_origins.contains(g)) continue;
            const auto& origins=group_origins.at(g);
            if(static_cast<int>(origins.size())==w*h)
                d=distance(p,df::coord(std::clamp<int>(p.x,pos.x,pos.x+w-1),
                                      std::clamp<int>(p.y,pos.y,pos.y+h-1),pos.z));
            else {
                d=-1;
                for(auto origin:origins) {
                    const int candidate=distance(p,origin);
                    if(d<0 || candidate<d) d=candidate;
                }
            }
        } else d=materialDistance(item,type,pos,work_pos,w,h,groups);
        if(d>=0) { result.push_back(item); distances.emplace(id,d); }
    }
    std::sort(result.begin(),result.end(),[&](auto a,auto b) {
        return std::make_pair(distances.at(a->id),a->id)<std::make_pair(distances.at(b->id),b->id);
    });
    return result;
}
std::vector<int32_t> scanItems() {
    std::vector<int32_t> ids;
    for(auto item:world->items.all) if(available(item)) ids.push_back(item->id);
    return ids;
}
bool pick(const Recipe& recipe, const std::vector<df::item*>& items, const MaterialChoice& choice,
          std::vector<df::item*>& picked) {
    bool choice_used=choice.auto_closest;
    for(const auto& req:recipe) {
        int remaining=req.quantity;
        // A precise group restricts its own component; ancillary components use nearest.
        const bool building_type=choice.item_type==IT::BOULDER || choice.item_type==IT::WOOD || choice.item_type==IT::BLOCKS || choice.item_type==IT::BAR;
        bool constrain=choice.item_type<0 || req.item_type==choice.item_type ||
            (req.item_type==IT::BOX && choice.item_type==IT::BAG);
        if(req.item_type==IT::NONE) {
            if(req.flags2.bits.building_material) constrain=building_type || choice.item_type<0;
            else if(req.vector_id==df::job_item_vector_id::ANY_WEAPON)
                constrain=choice.item_type<0 || choice.item_type==IT::WEAPON || choice.item_type==IT::TRAPCOMP;
            else constrain=choice.item_type<0;
        }
        constrain &= !choice.auto_closest;
        choice_used |= constrain;
        for(auto item:items) if(matches(item,req) && (!constrain || choiceMatches(item,choice)) &&
                               std::find(picked.begin(),picked.end(),item)==picked.end()) {
            picked.push_back(item); if(--remaining==0) break;
        }
        if(remaining>0) return false;
    }
    return choice_used || recipe.empty();
}
bool pickBlueprint(const Recipe& unit_recipe, BT type, df::coord pos, int w, int h,
                   const std::vector<df::item*>& items, const MaterialChoice& choice,
                   std::vector<df::item*>& picked, std::vector<std::vector<df::item*>>& per_tile_items,
                   bool assign_items) {
    if(type!=BT::Construction) return pick(unit_recipe,items,choice,picked);
    struct Slot { int tile_index; size_t r; };
    std::vector<Slot> slots;
    std::vector<bool> constrained;
    bool choice_used=choice.auto_closest;
    for(const auto& req:unit_recipe) {
        const bool building_type=choice.item_type==IT::BOULDER || choice.item_type==IT::WOOD || choice.item_type==IT::BLOCKS || choice.item_type==IT::BAR;
        bool constrain=choice.item_type<0 || req.item_type==choice.item_type ||
            (req.item_type==IT::BOX && choice.item_type==IT::BAG);
        if(req.item_type==IT::NONE) {
            if(req.flags2.bits.building_material) constrain=building_type || choice.item_type<0;
            else if(req.vector_id==df::job_item_vector_id::ANY_WEAPON)
                constrain=choice.item_type<0 || choice.item_type==IT::WEAPON || choice.item_type==IT::TRAPCOMP;
            else constrain=choice.item_type<0;
        }
        constrain &= !choice.auto_closest;
        choice_used |= constrain;
        constrained.push_back(constrain);
    }
    if(unit_recipe.empty()) return true;
    if(!choice_used) return false;
    // Reachability and recipe compatibility are identical within each bucket.
    using BucketKey=std::pair<uint16_t,uint8_t>;
    struct Bucket {
        uint16_t group;
        uint8_t mask;
        std::vector<df::item*> items;
        std::vector<int> assigned_slots;
    };
    struct BucketHash {
        size_t operator()(const BucketKey& key) const {
            return (static_cast<size_t>(key.first)<<2) | key.second;
        }
    };
    std::unordered_map<BucketKey,int,BucketHash> bucket_indices;
    std::vector<Bucket> buckets;
    for(auto item:items) {
        const uint16_t group=Maps::getWalkableGroup(Items::getPosition(item));
        if(!group) continue;
        uint8_t mask=0;
        for(size_t r=0;r<unit_recipe.size();++r)
            if(matches(item,unit_recipe[r]) && (!constrained[r] || choiceMatches(item,choice)))
                mask |= (1u<<r);
        if(!mask) continue;
        auto [it,inserted]=bucket_indices.emplace(BucketKey{group,mask},static_cast<int>(buckets.size()));
        if(inserted) buckets.push_back({group,mask,{},{}});
        buckets[it->second].items.push_back(item);
    }
    std::vector<std::vector<uint16_t>> tile_groups(w*h);
    for(int index=0;index<w*h;++index) {
        const auto origin=pos+df::coord(index%w,index/w,0);
        for(auto offset:{df::coord(0,0,0),df::coord(1,0,0),df::coord(-1,0,0),
                         df::coord(0,1,0),df::coord(0,-1,0)}) {
            const auto group=Maps::getWalkableGroup(origin+offset);
            auto& groups=tile_groups[index];
            if(group && std::find(groups.begin(),groups.end(),group)==groups.end()) groups.push_back(group);
        }
        for(size_t r=0;r<unit_recipe.size();++r)
            for(int n=0;n<unit_recipe[r].quantity;++n) slots.push_back({index,r});
    }
    const int total_slots=static_cast<int>(slots.size());
    const int bucket_count=static_cast<int>(buckets.size());
    std::vector<std::vector<int>> slot_buckets(total_slots);
    for(int u=0;u<total_slots;++u) {
        const auto& groups=tile_groups[slots[u].tile_index];
        for(int b=0;b<bucket_count;++b)
            if((buckets[b].mask & (1u<<slots[u].r)) &&
               std::find(groups.begin(),groups.end(),buckets[b].group)!=groups.end())
                slot_buckets[u].push_back(b);
        if(slot_buckets[u].size()>1) {
            const auto origin=pos+df::coord(slots[u].tile_index%w,slots[u].tile_index/w,0);
            std::vector<std::pair<std::pair<int,int32_t>,int>> nearest;
            for(int b:slot_buckets[u]) {
                auto item=buckets[b].items.front();
                auto key=std::make_pair(distance(Items::getPosition(item),origin),item->id);
                for(auto candidate:buckets[b].items)
                    key=std::min(key,std::make_pair(distance(Items::getPosition(candidate),origin),candidate->id));
                nearest.emplace_back(key,b);
            }
            std::sort(nearest.begin(),nearest.end());
            for(size_t i=0;i<nearest.size();++i) slot_buckets[u][i]=nearest[i].second;
        }
    }
    const auto has_capacity=[&](int b) {
        return buckets[b].assigned_slots.size()<buckets[b].items.size();
    };
    for(int u=0;u<total_slots;++u) {
        int free_bucket=-1;
        for(int b:slot_buckets[u]) if(has_capacity(b)) { free_bucket=b; break; }
        if(free_bucket>=0) {
            buckets[free_bucket].assigned_slots.push_back(u);
            continue;
        }
        // Only full buckets need augmenting; each bucket enters the queue once.
        std::vector<bool> visited_bucket(bucket_count,false);
        std::vector<int> parent_bucket(bucket_count,-1),witness_slot(bucket_count,-1),queue;
        for(int b:slot_buckets[u]) { visited_bucket[b]=true; queue.push_back(b); }
        for(size_t head=0;head<queue.size() && free_bucket<0;++head) {
            const int b=queue[head];
            for(int owner:buckets[b].assigned_slots) {
                for(int next:slot_buckets[owner]) {
                    if(visited_bucket[next]) continue;
                    visited_bucket[next]=true;
                    parent_bucket[next]=b;
                    witness_slot[next]=owner;
                    if(has_capacity(next)) { free_bucket=next; break; }
                    queue.push_back(next);
                }
                if(free_bucket>=0) break;
            }
        }
        if(free_bucket<0) return false;
        while(parent_bucket[free_bucket]>=0) {
            const int parent=parent_bucket[free_bucket],owner=witness_slot[free_bucket];
            auto& owners=buckets[parent].assigned_slots;
            owners.erase(std::find(owners.begin(),owners.end(),owner));
            buckets[free_bucket].assigned_slots.push_back(owner);
            free_bucket=parent;
        }
        buckets[free_bucket].assigned_slots.push_back(u);
    }
    if(!assign_items) return true;
    std::vector<df::item*> slot_item(total_slots,nullptr);
    for(auto& bucket:buckets) {
        // Augmentation can reorder owners; restore tile/recipe priority before picking.
        std::sort(bucket.assigned_slots.begin(),bucket.assigned_slots.end());
        std::vector<bool> used_in_bucket(bucket.items.size(),false);
        for(int u:bucket.assigned_slots) {
            const auto origin=pos+df::coord(slots[u].tile_index%w,slots[u].tile_index/w,0);
            size_t best=bucket.items.size();
            std::pair<int,int32_t> best_key;
            for(size_t i=0;i<bucket.items.size();++i) if(!used_in_bucket[i]) {
                auto item=bucket.items[i];
                const auto key=std::make_pair(distance(Items::getPosition(item),origin),item->id);
                if(best==bucket.items.size() || key<best_key) { best=i; best_key=key; }
            }
            used_in_bucket[best]=true;
            slot_item[u]=bucket.items[best];
        }
    }
    per_tile_items.resize(w*h);
    for(int u=0;u<total_slots;++u) {
        auto item=slot_item[u];
        per_tile_items[slots[u].tile_index].push_back(item);
        picked.push_back(item);
    }
    return true;
}
void sizeRecipe(BT type, int w, int h, Recipe& recipe) {
    if(type==BT::Bridge || type==BT::RoadPaved || type==BT::AxleHorizontal || type==BT::Rollers)
        recipe.front().quantity=(w*h)/4+1;
}
bool farmSoil(df::map_block* block, df::coord tile, df::tiletype tt) {
    const auto mat=tileMaterial(tt);
    if(mat==df::tiletype_material::SOIL || mat==df::tiletype_material::GRASS_LIGHT || mat==df::tiletype_material::GRASS_DARK ||
       mat==df::tiletype_material::GRASS_DRY || mat==df::tiletype_material::GRASS_DEAD) return true;
    for(auto event:block->block_events)
        if(auto spatter=virtual_cast<df::block_square_event_material_spatterst>(event);
           spatter && spatter->mat_type==df::builtin_mats::MUD && spatter->amount[tile.x&15][tile.y&15]>0) return true;
    return false;
}
bool needsMagma(const BlueprintSpec& s) {
    if(s.kind==BlueprintKind::Workshop && s.subtype==df::workshop_type::MagmaForge) return true;
    if(s.kind==BlueprintKind::Furnace && s.subtype>=df::furnace_type::MagmaSmelter && s.subtype<=df::furnace_type::MagmaKiln) return true;
    if(s.custom_type>=0) if(auto def=df::building_def::find(s.custom_type)) return def->needs_magma;
    return false;
}
BlueprintFootprintPreview footprint(const BlueprintSpec& s, df::coord pos, Recipe& recipe, BT type, df::coord& work_pos) {
    BlueprintFootprintPreview p;
    p.valid_query=true; p.origin_x=pos.x; p.origin_y=pos.y; p.origin_z=pos.z;
    p.queried_kind=s.kind; p.queried_subtype=s.subtype; p.queried_custom_type=s.custom_type; p.queried_direction=s.direction;
    df::coord2d size(s.width,s.height),center;
    if(type!=BT::Construction) Buildings::getCorrectSize(size,center,type,
        (s.kind==BlueprintKind::Furniture || s.kind==BlueprintKind::Mechanical)?-1:s.subtype,s.custom_type,s.direction);
    work_pos=type==BT::Construction?pos:pos+df::coord(center.x,center.y,0);
    p.width=size.x; p.height=size.y;
    sizeRecipe(type,size.x,size.y,recipe);
    for(const auto& req:recipe) p.required_item_count+=req.quantity;
    if(type==BT::Construction) p.required_item_count*=size.x*size.y;
    p.requires_material=p.required_item_count>0;
    if(!validPos(pos.x,pos.y,pos.z) || int64_t{pos.x}+size.x>world->map.x_count || int64_t{pos.y}+size.y>world->map.y_count) {
        p.blocked_reason_key="out_of_bounds"; return p;
    }
    p.tile_valid_mask.reserve(size.x*size.y);
    p.tiles_free=true;
    bool magma=false;
    const bool needs_magma=needsMagma(s);
    for(int y=0;y<size.y;++y) for(int x=0;x<size.x;++x) {
        auto tile=pos+df::coord(x,y,0);
        auto block=Maps::getTileBlock(tile);
        bool valid=false;
        if(!block) p.blocked_reason_key="out_of_bounds";
        else if(block->designation[tile.x&15][tile.y&15].bits.hidden) p.blocked_reason_key="unexplored";
        else {
            const auto tt=block->tiletype[tile.x&15][tile.y&15];
            const auto shape=tileShape(tt);
            valid=Buildings::checkFreeTiles(tile,df::coord2d(1,1));
            if(valid && needs_magma)
                valid=ENUM_ATTR(tiletype_shape,walkable,shape) || (tile!=work_pos && FlowPassableDown(tt));
            else if(valid && type!=BT::Construction && type!=BT::Bridge && type!=BT::Well && type!=BT::Hatch && type!=BT::GrateFloor && type!=BT::BarsFloor &&
               type!=BT::WaterWheel && type!=BT::AxleHorizontal && type!=BT::AxleVertical && type!=BT::GearAssembly && type!=BT::Rollers &&
               (type!=BT::ScrewPump || tile==pos+df::coord(center.x,center.y,0)))
                valid=ENUM_ATTR(tiletype_shape,walkable,shape);
            if(valid && type==BT::Construction && tileMaterial(tt)==df::tiletype_material::CONSTRUCTION) {
                // Finished floors/ramps may receive walls, stairs or built tracks.
                valid=(shape==Shape::FLOOR || shape==Shape::RAMP) &&
                      !(shape==Shape::FLOOR && s.subtype==df::construction_type::Floor) &&
                      !(shape==Shape::RAMP && s.subtype==df::construction_type::Ramp);
            }
            if(valid && type==BT::Well) valid=shape==Shape::EMPTY || shape==Shape::RAMP_TOP;
            if(valid && type==BT::Door) {
                valid=false;
                for(auto offset:{df::coord(0,-1,0),df::coord(0,1,0),df::coord(1,0,0),df::coord(-1,0,0)})
                    if(auto neighbor=Maps::getTileType(tile+offset); neighbor &&
                       (tileShape(*neighbor)==Shape::WALL || tileShape(*neighbor)==Shape::FORTIFICATION)) valid=true;
            }
            if(valid && type==BT::FarmPlot) valid=farmSoil(block,tile,tt);
            if(!valid && p.blocked_reason_key.empty()) p.blocked_reason_key="blocked_tile";
            if(auto below=Maps::getTileDesignation(tile+df::coord(0,0,-1)); below && below->bits.liquid_type==df::tile_liquid::Magma && below->bits.flow_size>=4) {
                const auto below_tt=Maps::getTileType(tile+df::coord(0,0,-1));
                if(below_tt && FlowPassableDown(tt) && FlowPassable(*below_tt)) magma=true;
            }
        }
        p.tile_valid_mask.push_back(valid?1:0); p.tiles_free &= valid;
    }
    p.has_support=Buildings::hasSupport(pos,size);
    if(!p.has_support && p.blocked_reason_key.empty()) p.blocked_reason_key="no_support";
    if(needs_magma && !magma && p.blocked_reason_key.empty()) p.blocked_reason_key="needs_magma";
    return p;
}
void finishPreview(BlueprintFootprintPreview& p, bool materials) {
    p.materials_available=materials;
    if(!materials && p.blocked_reason_key.empty()) p.blocked_reason_key="no_material";
    p.can_place=p.valid_query && p.tiles_free && p.has_support && materials && p.blocked_reason_key.empty();
}
void configureStop(df::building_trapst* trap, const BlueprintSpec& s) {
    auto& info=trap->track_stop_info; info.friction=s.track_stop_friction;
    info.track_flags.bits.use_dump=s.track_stop_dump!=TrackDumpDir::None;
    info.dump_x_shift=s.track_stop_dump==TrackDumpDir::East?1:s.track_stop_dump==TrackDumpDir::West?-1:0;
    info.dump_y_shift=s.track_stop_dump==TrackDumpDir::South?1:s.track_stop_dump==TrackDumpDir::North?-1:0;
}
bool placeBlueprint(const UiCommand& command, color_ostream& out) {
    auto s=command.phase7.blueprint;
    df::coord pos;
    const auto target=command.target_coord;
    if(s.kind==BlueprintKind::Construction && command.phase7.corner_ax!=-30000) {
        Box b; if(!clippedBox(command.phase7,b,out)) return false;
        if(b.z1!=b.z2) return error(out,"construction blueprints require one Z level.");
        pos=df::coord(b.x1,b.y1,b.z1); s.width=b.x2-b.x1+1; s.height=b.y2-b.y1+1;
    } else {
        if(!validPos(target.x,target.y,target.z)) return error(out,"blueprint target is outside the loaded map.");
        pos=df::coord(target.x,target.y,target.z);
    }
    BT type=BT::NONE; Recipe recipe;
    if(!recipeFor(s,type,recipe)) return error(out,"invalid or unsupported blueprint specification.");
    df::coord work_pos;
    auto preview=footprint(s,pos,recipe,type,work_pos);
    std::map<int32_t,int> distances;
    auto items=recipe.empty()?std::vector<df::item*>{}:candidates(scanItems(),type,pos,work_pos,preview.width,preview.height,distances);
    std::vector<df::item*> picked;
    std::vector<std::vector<df::item*>> per_tile_items;
    finishPreview(preview,pickBlueprint(recipe,type,pos,preview.width,preview.height,items,command.phase7.material,picked,per_tile_items,true));
    if(!preview.can_place) return error(out,"cannot place blueprint: "+preview.blocked_reason_key+".");
    const bool construction=type==BT::Construction;
    const int count=construction?preview.width*preview.height:1;
    bool changed=false;
    for(int index=0;index<count;++index) {
        auto origin=construction?pos+df::coord(index%preview.width,index/preview.width,0):pos;
        const bool subtyped=s.kind==BlueprintKind::Workshop || s.kind==BlueprintKind::Furnace || s.kind==BlueprintKind::Trap || s.kind==BlueprintKind::SiegeEngine;
        auto bld=Buildings::allocInstance(origin,type,subtyped?s.subtype:-1,s.custom_type);
        if(!bld) { error(out,"could not allocate blueprint building."); break; }
        if(auto cons=virtual_cast<df::building_constructionst>(bld)) cons->type=static_cast<df::construction_type>(s.subtype);
        if(auto siege=virtual_cast<df::building_siegeenginest>(bld)) {
            siege->facing=static_cast<decltype(siege->facing)>((s.direction&3)*2);
            siege->resting_orientation=siege->facing;
        }
        if(!Buildings::setSize(bld,df::coord2d(construction?1:preview.width,construction?1:preview.height),s.direction)) {
            if(bld->id==-1) { delete[] bld->room.extents; bld->room.extents=nullptr; delete bld; }
            error(out,"blueprint footprint became blocked."); break;
        }
        std::vector<df::item*> building_items=construction?per_tile_items[index]:picked;
        const bool forge=s.kind==BlueprintKind::Workshop &&
            (s.subtype==df::workshop_type::MetalsmithsForge || s.subtype==df::workshop_type::MagmaForge);
        auto main_material=building_items.empty()?nullptr:(forge?building_items.back():building_items.front());
        if(building_items.size()>1) {
            bld->mat_type=main_material->getMaterial(); bld->mat_index=main_material->getMaterialIndex();
        }
        if(!Buildings::constructWithItems(bld,building_items)) {
            if(bld->id==-1) { delete[] bld->room.extents; bld->room.extents=nullptr; delete bld; }
            error(out,"could not create building construction job."); break;
        }
        if(forge) {
            bld->mat_type=main_material->getMaterial(); bld->mat_index=main_material->getMaterialIndex();
            if(!bld->jobs.empty() && bld->jobs[0]) {
                bld->jobs[0]->mat_type=bld->mat_type; bld->jobs[0]->mat_index=bld->mat_index;
            }
        }
        if(auto trap=virtual_cast<df::building_trapst>(bld); trap && trap->trap_type==df::trap_type::TrackStop) configureStop(trap,s);
        if(auto trap=virtual_cast<df::building_trapst>(bld); trap && trap->trap_type==df::trap_type::PressurePlate)
            trap->plate_info.flags.bits.units=true;
        changed=true;
    }
    if(changed) { Job::checkBuildingsNow(); redraw(); }
    return changed;
}

bool complete(df::building* bld) { return bld && bld->getBuildStage()>=bld->getMaxBuildStage(); }
bool isTrigger(df::building_trapst* trap) {
    return trap && (trap->trap_type==df::trap_type::Lever || trap->trap_type==df::trap_type::PressurePlate);
}
bool linkable(df::building* bld) {
    if(!complete(bld)) return false;
    switch(bld->getType()) {
    case BT::Bridge: case BT::Door: case BT::Floodgate: case BT::Hatch: case BT::GrateWall: case BT::GrateFloor:
    case BT::BarsVertical: case BT::BarsFloor: case BT::Cage: case BT::Chain: case BT::Support: case BT::GearAssembly: case BT::Weapon: return true;
    default: return false;
    }
}
std::vector<MechanismTriggerLinkInfo> triggerLinks(df::building_trapst* trap) {
    std::vector<MechanismTriggerLinkInfo> links;
    auto append=[&](df::building* target,bool pending) {
        if(!target) return;
        if(std::any_of(links.begin(),links.end(),[&](const auto& l){return l.target_building_id==target->id && l.pending_job==pending;})) return;
        links.push_back({target->id,DF2UTF(Buildings::getName(target)),ENUM_KEY_STR(building_type,target->getType()),target->centerx,target->centery,target->z,pending});
    };
    for(auto item:trap->linked_mechanisms) if(item)
        for(auto ref:item->general_refs) if(ref && ref->getType()==df::general_ref_type::BUILDING_HOLDER) append(ref->getBuilding(),false);
    for(auto job:trap->jobs) if(job && job->job_type==df::job_type::LinkBuildingToTrigger)
        for(auto ref:job->general_refs) if(ref && ref->getType()==df::general_ref_type::BUILDING_TRIGGERTARGET) append(ref->getBuilding(),true);
    return links;
}
bool linkMechanisms(const Phase7CommandPayload& p, color_ostream& out) {
    auto trigger=virtual_cast<df::building_trapst>(df::building::find(p.trigger_building_id));
    auto target=df::building::find(p.target_building_id);
    if(!isTrigger(trigger) || !complete(trigger) || !linkable(target) || target==trigger) return error(out,"invalid or unfinished mechanism trigger/target.");
    for(const auto& link:triggerLinks(trigger)) if(link.target_building_id==target->id) return error(out,"trigger is already linked or has a pending link to this target.");
    const df::coord pos(trigger->centerx,trigger->centery,trigger->z);
    auto items=candidates(scanItems(),pos,false);
    df::item* item_trigger=nullptr;
    df::item* item_target=nullptr;
    // Reserve the target candidate only when the remaining trigger candidate exists.
    for(auto a:items) if(a->getType()==IT::TRAPPARTS && choiceMatches(a,p.mechanism_mat_target) &&
                         reachable(a,df::coord(target->centerx,target->centery,target->z),true)) {
        for(auto b:items) if(b!=a && b->getType()==IT::TRAPPARTS && choiceMatches(b,p.mechanism_mat_trigger)) {
            item_target=a; item_trigger=b; break;
        }
        if(item_trigger) break;
    }
    if(!item_trigger || !item_target) return error(out,"linking requires two distinct available mechanisms matching the chosen materials.");
    auto job=new df::job(); job->job_type=df::job_type::LinkBuildingToTrigger; job->pos=pos;
    if(!Job::addGeneralRef(job,df::general_ref_type::BUILDING_HOLDER,trigger->id) ||
       !Job::addGeneralRef(job,df::general_ref_type::BUILDING_TRIGGERTARGET,target->id)) {
        for(auto ref:job->general_refs) delete ref;
        delete job; return error(out,"could not create mechanism job building references.");
    }
    Job::attachJobItem(job,item_target,df::job_role_type::LinkToTarget);
    Job::attachJobItem(job,item_trigger,df::job_role_type::LinkToTrigger);
    trigger->jobs.push_back(job); Job::linkIntoWorld(job,true); Job::checkBuildingsNow();
    return true;
}
bool pullLever(const Phase7CommandPayload& p, color_ostream& out) {
    auto trap=virtual_cast<df::building_trapst>(df::building::find(p.trigger_building_id));
    if(!trap || trap->trap_type!=df::trap_type::Lever || !complete(trap)) return error(out,"pull requires a completed lever.");
    std::vector<df::job*> pulls;
    for(auto job:trap->jobs) if(job && job->job_type==df::job_type::PullLever) pulls.push_back(job);
    if(p.cancel_pull) {
        if(pulls.empty()) return error(out,"lever has no pull jobs to cancel.");
        for(auto job:pulls) Job::removeJob(job);
        Job::checkBuildingsNow(); return true;
    }
    if(!pulls.empty()) return error(out,"lever already has a pending pull job.");
    auto job=new df::job(); job->job_type=df::job_type::PullLever;
    job->pos=df::coord(trap->centerx,trap->centery,trap->z);
    job->flags.bits.do_now=p.high_priority_pull; job->flags.bits.repeat=p.repeat_pull;
    if(!Job::addGeneralRef(job,df::general_ref_type::BUILDING_HOLDER,trap->id)) {
        delete job; return error(out,"could not create lever job building reference.");
    }
    trap->jobs.push_back(job); Job::linkIntoWorld(job,true); Job::checkBuildingsNow(); return true;
}

void clearHaulingView() {
    auto& h=plotinfo->hauling;
    h.view_routes.clear(); h.view_stops.clear(); h.view_bad.clear();
    h.in_stop=false; h.adding_stop_route_id=-1; h.nickname_route_id=-1; h.nickname_stop_id=-1; h.entering_nickname=false;
}
void releaseVehicles(df::hauling_route* route) {
    for(auto vehicle:world->vehicles.all) if(vehicle && vehicle->route_id==route->id) { vehicle->route_id=-1; vehicle->time_stopped=0; }
    route->vehicle_ids.clear(); route->vehicle_stops.clear();
    for(auto stop:route->stops) stop->cart_id=-1;
}
void freeStop(df::hauling_stop* stop) {
    // Stockpiles retain raw stop pointers independently of stop.stockpiles.
    for(auto pile:world->buildings.other.STOCKPILE) if(pile) std::erase(pile->linked_stops,stop);
    for(auto link:stop->stockpiles) delete link;
    stop->stockpiles.clear();
    for(auto condition:stop->conditions) delete condition;
    stop->conditions.clear();
    delete stop;
}
bool validTrack(df::coord p) {
    auto tt=Maps::getTileType(p); auto des=Maps::getTileDesignation(p);
    return tt && des && !des->bits.hidden && tileSpecial(*tt)==df::tiletype_special::TRACK;
}
std::string haulingName(const std::string& name, const std::string& fallback) {
    auto converted=UTF2DF(name);
    if(name.empty() || std::count(converted.begin(),converted.end(),'?')>std::count(name.begin(),name.end(),'?')) return fallback;
    return converted;
}
bool haulingCommand(const UiCommand& c, color_ostream& out) {
    auto& h=plotinfo->hauling; const auto& p=c.phase7;
    if(c.type==CommandType::CreateHaulingRoute) {
        if(h.next_id<0 || h.next_id==std::numeric_limits<int32_t>::max()) return error(out,"hauling route ID limit reached.");
        auto route=new df::hauling_route(); route->id=h.next_id++; route->name=haulingName(p.route_or_stop_name,"Route #"+std::to_string(route->id));
        h.routes.push_back(route);
        // The game assigns a cart only once a route has a first stop. An optional
        // initial target provides that stop; otherwise assignment is deferred.
        if(c.target_coord.valid()) {
            UiCommand add=c; add.type=CommandType::AddHaulingStop; add.phase7.route_id=route->id; add.phase7.route_or_stop_name.clear();
            if(!haulingCommand(add,out)) { h.routes.pop_back(); delete route; return false; }
        } else if(p.assign_free_minecart) {
            out.print("chronicle-ui: route #{} created; assign a minecart when adding its first stop.\n",route->id);
        }
        clearHaulingView(); return true;
    }
    auto found=std::find_if(h.routes.begin(),h.routes.end(),[&](auto route){return route && route->id==p.route_id;});
    if(found==h.routes.end()) return error(out,"hauling route no longer exists.");
    auto route=*found;
    if(c.type==CommandType::AddHaulingStop) {
        const auto pos=c.target_coord;
        if(!validPos(pos.x,pos.y,pos.z) || !validTrack(df::coord(pos.x,pos.y,pos.z))) return error(out,"hauling stop requires an explored track tile.");
        int next=1;
        for(auto stop:route->stops) {
            if(stop->pos==df::coord(pos.x,pos.y,pos.z)) return error(out,"hauling route already has a stop at this tile.");
            if(stop->id==std::numeric_limits<int32_t>::max()) return error(out,"hauling stop ID limit reached.");
            next=std::max(next,stop->id+1);
        }
        df::vehicle* free_vehicle=nullptr;
        if(p.assign_free_minecart && route->vehicle_ids.empty()) {
            for(auto vehicle:world->vehicles.active) if(vehicle && vehicle->route_id<0) {
                auto item=df::item::find(vehicle->item_id);
                if(available(item) && toolUse(item,df::tool_uses::TRACK_CART)) { free_vehicle=vehicle; break; }
            }
            if(!free_vehicle) return error(out,"no free usable minecart is available; disable automatic assignment to add an unassigned stop.");
        }
        auto stop=new df::hauling_stop(); stop->id=next; stop->pos=df::coord(pos.x,pos.y,pos.z); stop->name=haulingName(p.route_or_stop_name,"Stop #"+std::to_string(next)); stop->cart_id=-1;
        route->stops.push_back(stop);
        if(free_vehicle) { route->vehicle_ids.push_back(free_vehicle->id); route->vehicle_stops.push_back(0); free_vehicle->route_id=route->id; }
    } else if(c.type==CommandType::RemoveHaulingStop) {
        auto stop=std::find_if(route->stops.begin(),route->stops.end(),[&](auto s){return s && s->id==p.stop_id;});
        if(stop==route->stops.end()) return error(out,"hauling stop no longer exists.");
        const int index=static_cast<int>(stop-route->stops.begin());
        if(route->stops.size()==1) releaseVehicles(route);
        else for(auto& vehicle_stop:route->vehicle_stops) {
            if(vehicle_stop>index) --vehicle_stop;
            else if(vehicle_stop==index) vehicle_stop=index==static_cast<int>(route->stops.size())-1?0:index;
        }
        freeStop(*stop); route->stops.erase(stop);
    } else {
        releaseVehicles(route);
        for(auto stop:route->stops) freeStop(stop);
        route->stops.clear(); h.routes.erase(found); delete route;
    }
    clearHaulingView(); redraw(); return true;
}
} // namespace

std::shared_ptr<const Phase7ConstructionSnapshot> collectPhase7Construction(
    Phase7ConstructionCache& cache, const FrontendDemandState& demand,
    const ViewportState& viewport, uint64_t sequence, bool dirty) {
    const auto start=std::chrono::steady_clock::now();
    WorldCoord anchor{viewport.window_x+viewport.map_dim_x/2,viewport.window_y+viewport.map_dim_y/2,viewport.window_z};
    if(demand.blueprint_query.active) anchor={demand.blueprint_query.anchor_x,demand.blueprint_query.anchor_y,demand.blueprint_query.anchor_z};
    const bool refresh=dirty || !cache.snapshot || sequence-cache.refreshed_sequence>=16;
    if(!refresh && cache.demand==demand && cache.anchor.x==anchor.x && cache.anchor.y==anchor.y && cache.anchor.z==anchor.z) return cache.snapshot;
    if(refresh) { cache.available_item_ids=scanItems(); cache.refreshed_sequence=sequence; }
    auto result=std::make_shared<Phase7ConstructionSnapshot>(); auto& s=*result;
    s.generation=++cache.generation;
    if(!cache.custom_buildings_loaded) {
        for(auto def:world->raws.buildings.all) if(def && (def->building_type==BT::Workshop || def->building_type==BT::Furnace))
            cache.custom_buildings.push_back({def->building_type==BT::Furnace,def->id,def->code,DF2UTF(def->name),def->dim_x,def->dim_y});
        cache.custom_buildings_loaded=true;
    }
    s.custom_buildings=cache.custom_buildings;
    for(auto id:cache.available_item_ids) if(auto item=df::item::find(id); available(item)) {
        if(item->getType()==IT::TRAPPARTS) ++s.free_mechanism_count;
    }
    for(auto vehicle:world->vehicles.active) if(vehicle && vehicle->route_id<0)
        if(auto item=df::item::find(vehicle->item_id); available(item) && toolUse(item,df::tool_uses::TRACK_CART)) ++s.free_minecart_count;
    if(demand.blueprint_query.active) {
        const auto& q=demand.blueprint_query;
        BT type=BT::NONE; Recipe recipe;
        if(!recipeFor(q.spec,type,recipe)) s.footprint.blocked_reason_key="blocked_tile";
        else if(!validPos(anchor.x,anchor.y,anchor.z)) {
            s.footprint.valid_query=true; s.footprint.blocked_reason_key="out_of_bounds";
            s.footprint.queried_kind=q.spec.kind; s.footprint.queried_subtype=q.spec.subtype;
            s.footprint.queried_custom_type=q.spec.custom_type; s.footprint.queried_direction=q.spec.direction;
        }
        else {
            const df::coord pos(anchor.x,anchor.y,anchor.z);
            df::coord work_pos;
            s.footprint=footprint(q.spec,pos,recipe,type,work_pos);
            std::map<int32_t,int> distances;
            auto items=candidates(cache.available_item_ids,type,pos,work_pos,s.footprint.width,s.footprint.height,distances);
            std::vector<df::item*> picked;
            std::vector<std::vector<df::item*>> per_tile_items;
            finishPreview(s.footprint,pickBlueprint(recipe,type,pos,s.footprint.width,s.footprint.height,items,{},picked,per_tile_items,false));
            using Key=std::tuple<int,int,int,int>;
            std::map<Key,MaterialCandidateGroup> groups;
            for(auto item:items) {
                if(!std::any_of(recipe.begin(),recipe.end(),[&](const auto& req){return matches(item,req);})) continue;
                const Key key{item->getType(),item->getSubtype(),item->getMaterial(),item->getMaterialIndex()};
                auto [it,inserted]=groups.try_emplace(key); auto& g=it->second;
                const int d=distances.at(item->id);
                if(inserted) {
                    std::tie(g.item_type,g.item_subtype,g.mat_type,g.mat_index)=key;
                    g.item_type_key=ENUM_KEY_STR(item_type,item->getType());
                    g.raw_name=DF2UTF(Items::getDescription(item,0,false)); g.display_name.clear(); g.nearest_distance=d;
                    MaterialInfo mat(item);
                    g.economic_warning=(mat.isValid() && mat.material->flags.is_set(df::material_flags::IS_METAL)) ||
                        (g.mat_type==0 && g.mat_index>=0 && static_cast<size_t>(g.mat_index)<plotinfo->economic_stone.size() && plotinfo->economic_stone[g.mat_index]);
                }
                ++g.available_count; g.nearest_distance=std::min(g.nearest_distance,d);
            }
            for(auto& [key,group]:groups) s.material_groups.push_back(std::move(group));
            std::sort(s.material_groups.begin(),s.material_groups.end(),[](const auto& a,const auto& b){return a.nearest_distance<b.nearest_distance;});
        }
    }
    if(demand.flags & kDemandPhase7Mechanisms) {
        std::set<int32_t> selected_links;
        for(auto trap:world->buildings.other.TRAP) if(isTrigger(trap)) {
            MechanismTriggerItem row;
            row.building_id=trap->id; row.is_pressure_plate=trap->trap_type==df::trap_type::PressurePlate;
            row.display_name=DF2UTF(Buildings::getName(trap)); row.x=trap->centerx; row.y=trap->centery; row.z=trap->z;
            row.constructed=complete(trap); row.pulled_or_active=trap->state!=0;
            for(auto job:trap->jobs) if(job && job->job_type==df::job_type::PullLever) { row.pull_job_pending=true; row.pull_job_repeat |= job->flags.bits.repeat; }
            row.links=triggerLinks(trap);
            if(trap->id==demand.selected_trigger_building_id) for(const auto& link:row.links) selected_links.insert(link.target_building_id);
            s.triggers.push_back(std::move(row));
        }
        auto selected=df::building::find(demand.selected_trigger_building_id);
        for(auto bld:world->buildings.all) if(linkable(bld)) {
            s.linkable_targets.push_back({bld->id,DF2UTF(Buildings::getName(bld)),ENUM_KEY_STR(building_type,bld->getType()),bld->centerx,bld->centery,bld->z,
                selected?distance(df::coord(bld->centerx,bld->centery,bld->z),df::coord(selected->centerx,selected->centery,selected->z)):0,selected_links.contains(bld->id)});
        }
    }
    if(demand.flags & kDemandPhase7Hauling) for(auto route:plotinfo->hauling.routes) if(route) {
        HaulingRouteSummary row; row.route_id=route->id; row.name=DF2UTF(route->name); row.assigned_minecarts=static_cast<int32_t>(route->vehicle_ids.size());
        for(auto stop:route->stops) if(stop) row.stops.push_back({stop->id,DF2UTF(stop->name),stop->pos.x,stop->pos.y,stop->pos.z,static_cast<int32_t>(stop->stockpiles.size())});
        s.hauling_routes.push_back(std::move(row));
    }
    s.collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    cache.demand=demand; cache.anchor=anchor; cache.snapshot=result; return result;
}

bool executePhase7Command(const UiCommand& c, DFHack::color_ostream& out) {
    if(!world || !plotinfo || !World::IsSiteLoaded() || !df::global::gamemode || *df::global::gamemode!=df::game_mode::DWARF) return error(out,"construction commands require a loaded fortress site.");
    switch(c.type) {
    case CommandType::ApplyDesignationBox: return applyDesignation(c.phase7,out);
    case CommandType::PlaceBlueprint: return placeBlueprint(c,out);
    case CommandType::ConfigureTrackStop: {
        auto trap=virtual_cast<df::building_trapst>(df::building::find(c.phase7.target_building_id));
        if(!trap || trap->trap_type!=df::trap_type::TrackStop) return error(out,"target is not a track stop.");
        BlueprintSpec spec=c.phase7.blueprint; spec.kind=BlueprintKind::Trap;
        if(!validBlueprintSpecBounds(spec)) return error(out,"invalid track stop friction or dump direction.");
        configureStop(trap,spec); redraw(); return true;
    }
    case CommandType::LinkMechanismTrigger: return linkMechanisms(c.phase7,out);
    case CommandType::PullLever: return pullLever(c.phase7,out);
    case CommandType::CreateHaulingRoute: case CommandType::AddHaulingStop: case CommandType::RemoveHaulingStop: case CommandType::DeleteHaulingRoute: return haulingCommand(c,out);
    default: return error(out,"invalid construction command.");
    }
}
} // namespace modern_ui
