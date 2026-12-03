#include "phase8_zones_inspector_stocks.h"
#include "command_executor.h"
#include "ColorText.h"
#include "MiscUtils.h"
#include "TileTypes.h"
#include "modules/Buildings.h"
#include "modules/Burrows.h"
#include "modules/Items.h"
#include "modules/Job.h"
#include "modules/Kitchen.h"
#include "modules/Maps.h"
#include "modules/Materials.h"
#include "modules/Military.h"
#include "modules/Translation.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/abstract_building_hospitalst.h"
#include "df/abstract_building_templest.h"
#include "df/abstract_building_inn_tavernst.h"
#include "df/abstract_building_libraryst.h"
#include "df/abstract_building_guildhallst.h"
#include "df/alert_statest.h"
#include "df/block_burrow.h"
#include "df/building_actual.h"
#include "df/building_cagest.h"
#include "df/building_chainst.h"
#include "df/building_civzonest.h"
#include "df/building_farmplotst.h"
#include "df/building_stockpilest.h"
#include "df/building_squad_infost.h"
#include "df/burrow.h"
#include "df/caste_raw.h"
#include "df/creature_raw.h"
#include "df/crime.h"
#include "df/general_ref_building_civzone_assignedst.h"
#include "df/general_ref_building_holderst.h"
#include "df/general_ref_contains_unitst.h"
#include "df/general_ref_unit_cageest.h"
#include "df/global_objects.h"
#include "df/hauling_route.h"
#include "df/entity_raw.h"
#include "df/entity_position.h"
#include "df/entity_position_flags.h"
#include "df/entity_position_responsibility.h"
#include "df/biome_type.h"
#include "df/hauling_stop.h"
#include "df/histfig_entity_link_memberst.h"
#include "df/histfig_entity_link_former_memberst.h"
#include "df/histfig_hf_link.h"
#include "df/historical_entity.h"
#include "df/historical_figure.h"
#include "df/history_event_entity_expels_hfst.h"
#include "df/inorganic_raw.h"
#include "df/item.h"
#include "df/item_cagest.h"
#include "df/job.h"
#include "df/job_item.h"
#include "df/occupation.h"
#include "df/map_block.h"
#include "df/material.h"
#include "df/personality_moodst.h"
#include "df/personality_needst.h"
#include "df/personality_preferencest.h"
#include "df/plant_raw.h"
#include "df/plant_growth.h"
#include "df/plotinfost.h"
#include "df/punishment.h"
#include "df/reaction.h"
#include "df/reaction_reagent_itemst.h"
#include "df/route_stockpile_link.h"
#include "df/squad.h"
#include "df/squad_order_defend_burrowsst.h"
#include "df/unit.h"
#include "df/unit_health_info.h"
#include "df/unit_inventory_item.h"
#include "df/unit_skill.h"
#include "df/unit_soul.h"
#include "df/unit_wound.h"
#include "df/unit_wound_layerst.h"
#include "df/work_detail.h"
#include "df/workshop_profile.h"
#include "df/world.h"
#include "df/world_data.h"
#include "df/world_site.h"
#include "df/workshop_type.h"
#include "df/furnace_type.h"
#include "df/body_part_raw.h"
#include "df/caste_body_info.h"
#include "df/historical_figure_info.h"
#include "df/historical_figure_relationships.h"
#include "df/relationship_profile_hf_visualst.h"
#include "df/nemesis_record.h"
#include "df/itemdef.h"
#include "df/squad_routine_schedulest.h"
#include "df/squad_schedule_order.h"
#include "df/unit_preference.h"
#include "df/building_actual.h"
#include "df/furniture_type.h"
#include "df/game_mode.h"
#include "df/itemdef_armorst.h"
#include "df/itemdef_ammost.h"
#include "df/itemdef_weaponst.h"
#include "df/itemdef_toolst.h"
#include "df/item_seedsst.h"
#include "df/unit_relationship_type.h"
#include "df/buildingitemst.h"
#include <type_traits>
#include <chrono>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <unordered_set>

namespace modern_ui {
namespace {
using namespace DFHack;
using df::global::world;
using df::global::plotinfo;
using IT = df::item_type;
using BT = df::building_type;
using CT = df::civzone_type;
using JT = df::job_type;
using XY = std::pair<int,int>;
using Tiles = std::set<XY>;
bool flux(df::inorganic_raw* raw);
bool fail(color_ostream& out,const std::string& text) { out.printerr("chronicle-ui: {}\n",text); return false; }
template<class T,class U> void eraseValue(std::vector<T>& values, const U& value) { std::erase(values,value); }
template<class T> void member(std::vector<T>& values, const T& value, bool enabled) {
    eraseValue(values,value);
    if(enabled) { values.push_back(value); std::sort(values.begin(),values.end(),[](const T& a,const T& b) { if constexpr(std::is_pointer_v<T>) return a->id<b->id; else return a<b; }); }
}
bool complete(df::building* b) { return b && !b->flags.bits.almost_deleted && b->getBuildStage()>=b->getMaxBuildStage(); }
using LiveZones = std::unordered_set<df::building_civzonest*>;
LiveZones liveZones() {
    LiveZones result;
    for(auto b:world->buildings.all) if(b && !b->flags.bits.almost_deleted)
        if(auto z=virtual_cast<df::building_civzonest>(b)) result.insert(z);
    return result;
}
bool live(df::unit* u) { return u && !Units::isDead(u) && Maps::isValidTilePos(Units::getPosition(u)); }
bool citizen(df::unit* u) { return live(u) && Units::isCitizen(u) && Units::isAdult(u); }
std::string safeCaption(const char* cap,std::string_view fallback_key) {
    return cap && *cap?DF2UTF(cap):std::string(fallback_key);
}
std::string name(df::unit* u) { if(!u) return {}; auto visible=Units::getVisibleName(u); return DF2UTF(Translation::translateName(visible?visible:&u->name,false)); }
std::string name(df::building* b) { return b?DF2UTF(Buildings::getName(b)):std::string(); }
std::string hfName(int id) { auto hf=df::historical_figure::find(id); return hf?DF2UTF(Translation::translateName(&hf->name,false)):std::string(); }
bool cp437(const std::string& input,std::string& converted) {
    converted=UTF2DF(input);
    return std::count(converted.begin(),converted.end(),'?')<=std::count(input.begin(),input.end(),'?');
}
void safeName(std::string& dest,const std::string& input,const std::string& fallback="") {
    std::string converted;
    if(cp437(input,converted)) dest=converted;
    else if(dest.empty()) dest=fallback;
}
bool ownsRoom(df::building_civzonest* z) { return z && (z->type==CT::Bedroom || z->type==CT::Office || z->type==CT::Tomb || z->type==CT::DiningHall); }
df::stockpile_links* workshopLinks(df::building* b) {
    if(!b || (b->getType()!=BT::Workshop && b->getType()!=BT::Furnace)) return nullptr;
    auto links=b->getStockpileLinks();
    auto profile=b->getWorkshopProfile();
    return links?links:(profile?&profile->links:nullptr);
}
bool contains(df::building* b,int x,int y) {
    auto& r=b->room;
    return r.extents && x>=r.x && y>=r.y && x<r.x+r.width && y<r.y+r.height &&
        r.extents[x-r.x+(y-r.y)*r.width]!=df::building_extents_type::None;
}
Tiles tiles(df::building* b) {
    Tiles result;
    for(int y=b->y1;y<=b->y2;++y) for(int x=b->x1;x<=b->x2;++x) if(contains(b,x,y)) result.emplace(x,y);
    return result;
}
void reshape(df::building* b,const Tiles& cells,df::building_extents_type type) {
    if(cells.empty()) return;
    int x1=cells.begin()->first,x2=x1,y1=cells.begin()->second,y2=y1;
    for(auto [x,y]:cells) { x1=std::min(x1,x); x2=std::max(x2,x); y1=std::min(y1,y); y2=std::max(y2,y); }
    auto& r=b->room;
    delete[] r.extents;
    r.x=x1; r.y=y1; r.width=x2-x1+1; r.height=y2-y1+1;
    r.extents=new df::building_extents_type[size_t(r.width)*r.height]{};
    for(auto [x,y]:cells) r.extents[x-x1+(y-y1)*r.width]=type;
    b->x1=x1; b->x2=x2; b->y1=y1; b->y2=y2;
    b->centerx=(x1+x2)/2; b->centery=(y1+y2)/2;
    if(!cells.contains({b->centerx,b->centery})) { b->centerx=cells.begin()->first; b->centery=cells.begin()->second; }
    b->setMaterialAmount(static_cast<int>(cells.size())/4+1);
}
void unlinkStockpiles(df::building* b) {
    // Inspect both directions, including stale one-sided references.
    for(auto other:world->buildings.all) {
        if(auto sp=virtual_cast<df::building_stockpilest>(other)) {
            eraseValue(sp->links.give_to_pile,b); eraseValue(sp->links.take_from_pile,b);
            eraseValue(sp->links.give_to_workshop,b); eraseValue(sp->links.take_from_workshop,b);
        }
        if(auto links=workshopLinks(other)) {
            eraseValue(links->give_to_pile,b); eraseValue(links->take_from_pile,b);
        }
    }
    for(auto route:plotinfo->hauling.routes) if(route) for(auto stop:route->stops) if(stop) {
        std::erase_if(stop->stockpiles,[&](df::route_stockpile_link* link) {
            if(!link || link->building_id!=b->id) return false;
            delete link; return true;
        });
    }
    if(auto sp=virtual_cast<df::building_stockpilest>(b)) { sp->links={}; sp->linked_stops.clear(); }
    if(auto links=workshopLinks(b)) *links={};
}
std::pair<uint8_t,uint8_t> pileQuality(const df::stockpile_settings& s) {
    auto read=[](const auto& category) {
        uint8_t core=0,total=0;
        for(int i=0;i<7;++i) { if(category.quality_core[i]) core|=1u<<i; if(category.quality_total[i]) total|=1u<<i; }
        return std::pair{core,total};
    };
    if(s.flags.whole&kStockpileCatFurniture) return read(s.furniture);
    if(s.flags.whole&kStockpileCatAmmo) return read(s.ammo);
    if(s.flags.whole&kStockpileCatFinishedGoods) return read(s.finished_goods);
    if(s.flags.whole&kStockpileCatWeapons) return read(s.weapons);
    if(s.flags.whole&kStockpileCatArmor) return read(s.armor);
    return {kQualityAllMask,kQualityAllMask};
}
void quality(auto& v,uint8_t mask) { for(size_t i=0;i<v.size();++i) v[i]=(mask&(1u<<i))!=0; }
void configurePile(df::building_stockpilest* sp,const Phase8CommandPayload& p,bool fresh) {
    auto& s=sp->settings;
    const uint32_t old_flags=s.flags.whole&kStockpileCatAllMask;
    const auto [cur_core,cur_total]=pileQuality(s);
    s.flags.whole=p.stockpile_category_mask&kStockpileCatAllMask;
    // Each category selects whether its filters are new; existing vectors only need sizing repairs.
    bool reset_filters=false;
    auto init=[&](uint32_t cat) { reset_filters=fresh || !(old_flags&cat); return (s.flags.whole&cat)!=0; };
    auto fill=[&](std::vector<char>& v,size_t n) {
        if(reset_filters) v.assign(std::max(v.size(),n),1);
        else if(v.size()<n) v.resize(n,1);
    };
    constexpr size_t kStockpileItemTypeSlots=std::max<size_t>(112,df::enum_traits<IT>::last_item_value+1);
    const size_t stone=world->raws.inorganics.all.size(), creatures=world->raws.creatures.all.size();
    const size_t colors=world->raws.descriptors.colors.size(), builtin=world->raws.mat_table.builtin.size();
    auto organic=[&](std::vector<char>& v,df::organic_mat_category c) { fill(v,world->raws.mat_table.organic_types[c].size()); };
    auto subtype=[&](std::vector<char>& v,IT it) { fill(v,Items::getSubtypeCount(it)); };
    if(init(kStockpileCatAnimals)) { fill(s.animals.enabled,creatures); if(reset_filters) s.animals.empty_cages=s.animals.empty_traps=true; }
    if(init(kStockpileCatFood)) {
#define FOOD(field,cat) organic(s.food.field,df::organic_mat_category::cat)
        FOOD(meat,Meat); FOOD(fish,Fish); FOOD(unprepared_fish,UnpreparedFish); FOOD(egg,Eggs);
        FOOD(plants,Plants); FOOD(drink_plant,PlantDrink); FOOD(drink_animal,CreatureDrink);
        FOOD(cheese_plant,PlantCheese); FOOD(cheese_animal,CreatureCheese); FOOD(seeds,Seed);
        FOOD(leaves,PlantGrowth); FOOD(powder_plant,PlantPowder); FOOD(powder_creature,CreaturePowder);
        FOOD(glob,Glob); FOOD(glob_paste,Paste); FOOD(glob_pressed,Pressed); FOOD(liquid_plant,PlantLiquid);
        FOOD(liquid_animal,CreatureLiquid); FOOD(liquid_misc,MiscLiquid); if(reset_filters) s.food.prepared_meals=true;
#undef FOOD
    }
    if(init(kStockpileCatFurniture)) { fill(s.furniture.type,df::enum_traits<df::furniture_type>::last_item_value+1); fill(s.furniture.mats,stone); fill(s.furniture.other_mats,15); }
    if(init(kStockpileCatCorpses)) fill(s.corpses.corpses,creatures);
    if(init(kStockpileCatRefuse)) {
        fill(s.refuse.type,kStockpileItemTypeSlots);
        for(auto v:{&s.refuse.corpses,&s.refuse.body_parts,&s.refuse.skulls,&s.refuse.bones,&s.refuse.hair,&s.refuse.shells,&s.refuse.teeth,&s.refuse.horns}) fill(*v,creatures);
        if(reset_filters) s.refuse.fresh_raw_hide=s.refuse.rotten_raw_hide=true;
    }
    if(init(kStockpileCatStone)) fill(s.stone.mats,stone);
    if(init(kStockpileCatAmmo)) { subtype(s.ammo.type,IT::AMMO); fill(s.ammo.mats,stone); fill(s.ammo.other_mats,2); }
    if(init(kStockpileCatCoins)) fill(s.coins.mats,stone);
    if(init(kStockpileCatBarsBlocks)) { fill(s.bars_blocks.bars_mats,stone); fill(s.bars_blocks.blocks_mats,stone); fill(s.bars_blocks.bars_other_mats,5); fill(s.bars_blocks.blocks_other_mats,4); }
    if(init(kStockpileCatGems)) { fill(s.gems.rough_mats,stone); fill(s.gems.cut_mats,stone); fill(s.gems.rough_other_mats,builtin); fill(s.gems.cut_other_mats,builtin); }
    if(init(kStockpileCatFinishedGoods)) { fill(s.finished_goods.type,kStockpileItemTypeSlots); fill(s.finished_goods.mats,stone); fill(s.finished_goods.other_mats,16); fill(s.finished_goods.color,colors); if(reset_filters) s.finished_goods.dyed=s.finished_goods.undyed=true; }
    if(init(kStockpileCatLeather)) { organic(s.leather.mats,df::organic_mat_category::Leather); fill(s.leather.color,colors); if(reset_filters) s.leather.dyed=s.leather.undyed=true; }
    if(init(kStockpileCatCloth)) {
        organic(s.cloth.thread_silk,df::organic_mat_category::Silk); organic(s.cloth.cloth_silk,df::organic_mat_category::Silk);
        organic(s.cloth.thread_plant,df::organic_mat_category::PlantFiber); organic(s.cloth.cloth_plant,df::organic_mat_category::PlantFiber);
        organic(s.cloth.thread_yarn,df::organic_mat_category::Yarn); organic(s.cloth.cloth_yarn,df::organic_mat_category::Yarn);
        organic(s.cloth.thread_metal,df::organic_mat_category::MetalThread); organic(s.cloth.cloth_metal,df::organic_mat_category::MetalThread);
        fill(s.cloth.color,colors); if(reset_filters) s.cloth.dyed=s.cloth.undyed=true;
    }
    if(init(kStockpileCatWood)) fill(s.wood.mats,world->raws.plants.all.size());
    if(init(kStockpileCatWeapons)) { subtype(s.weapons.weapon_type,IT::WEAPON); subtype(s.weapons.trapcomp_type,IT::TRAPCOMP); fill(s.weapons.mats,stone); fill(s.weapons.other_mats,10); if(reset_filters) s.weapons.usable=s.weapons.unusable=true; }
    if(init(kStockpileCatArmor)) {
        subtype(s.armor.body,IT::ARMOR); subtype(s.armor.head,IT::HELM); subtype(s.armor.feet,IT::SHOES);
        subtype(s.armor.hands,IT::GLOVES); subtype(s.armor.legs,IT::PANTS); subtype(s.armor.shield,IT::SHIELD);
        fill(s.armor.mats,stone); fill(s.armor.other_mats,10); fill(s.armor.color,colors);
        if(reset_filters) s.armor.usable=s.armor.unusable=s.armor.dyed=s.armor.undyed=true;
    }
    if(init(kStockpileCatSheet)) { organic(s.sheet.paper,df::organic_mat_category::Paper); organic(s.sheet.parchment,df::organic_mat_category::Parchment); }
    auto setQuality=[&](uint32_t cat,auto& category) {
        const bool newly_enabled=(s.flags.whole&cat) && !(old_flags&cat);
        if(fresh || newly_enabled || ((s.flags.whole&cat) && p.core_quality_mask!=cur_core)) quality(category.quality_core,p.core_quality_mask);
        if(fresh || newly_enabled || ((s.flags.whole&cat) && p.total_quality_mask!=cur_total)) quality(category.quality_total,p.total_quality_mask);
    };
    setQuality(kStockpileCatFurniture,s.furniture); setQuality(kStockpileCatAmmo,s.ammo);
    setQuality(kStockpileCatFinishedGoods,s.finished_goods); setQuality(kStockpileCatWeapons,s.weapons); setQuality(kStockpileCatArmor,s.armor);
    s.misc.allow_organic=p.allow_organic; s.misc.allow_inorganic=p.allow_inorganic;
    const int count=static_cast<int>(tiles(sp).size());
    constexpr auto bins=kStockpileCatFurniture|kStockpileCatAmmo|kStockpileCatCoins|kStockpileCatBarsBlocks|kStockpileCatGems|kStockpileCatFinishedGoods|kStockpileCatLeather|kStockpileCatCloth|kStockpileCatWeapons|kStockpileCatArmor|kStockpileCatSheet;
    sp->storage.max_barrels=phase8ContainerLimit(fresh && p.max_barrels==0 && (s.flags.whole&kStockpileCatFood)?count:p.max_barrels,count);
    sp->storage.max_bins=phase8ContainerLimit(fresh && p.max_bins==0 && (s.flags.whole&bins)?count:p.max_bins,count);
    sp->storage.max_wheelbarrows=phase8ContainerLimit(fresh && p.max_wheelbarrows==0 && s.flags.whole==kStockpileCatStone?1:p.max_wheelbarrows,count);
    sp->stockpile_flag.bits.use_links_only=p.use_links_only;
    safeName(sp->name,p.custom_name);
}
df::world_site* currentSite() {
    auto site=df::world_site::find(World::GetCurrentSiteId());
    return site?site:df::world_site::find(plotinfo->site_id);
}
df::abstract_building* location(df::building_civzonest* z) {
    auto site=df::world_site::find(z->site_id);
    if(!site) site=currentSite();
    if(site) for(auto loc:site->buildings) if(loc && !loc->flags.is_set(df::abstract_building_flags::DOES_NOT_EXIST) && loc->id==z->location_id) return loc;
    return nullptr;
}
LocationKind locationKind(df::abstract_building* loc) {
    if(virtual_cast<df::abstract_building_hospitalst>(loc)) return LocationKind::Hospital;
    if(virtual_cast<df::abstract_building_templest>(loc)) return LocationKind::Temple;
    if(virtual_cast<df::abstract_building_inn_tavernst>(loc)) return LocationKind::InnTavern;
    if(virtual_cast<df::abstract_building_libraryst>(loc)) return LocationKind::Library;
    if(virtual_cast<df::abstract_building_guildhallst>(loc)) return LocationKind::Guildhall;
    return LocationKind::None;
}
std::string locationName(df::abstract_building* loc) {
    return loc && loc->getName()?DF2UTF(Translation::translateName(loc->getName(),true)):std::string();
}
std::string locationDetail(df::abstract_building* loc) {
    if(auto temple=virtual_cast<df::abstract_building_templest>(loc)) {
        if(temple->deity_type==df::religious_practice_type::WORSHIP_HFID) return hfName(temple->deity_data.practice_id);
        if(temple->deity_type==df::religious_practice_type::RELIGION_ENID)
            if(auto entity=df::historical_entity::find(temple->deity_data.practice_id)) return DF2UTF(Translation::translateName(&entity->name,true));
        return "Temple";
    }
    if(auto guild=virtual_cast<df::abstract_building_guildhallst>(loc))
        return safeCaption(ENUM_ATTR(profession,caption,guild->contents.profession),ENUM_KEY_STR(profession,guild->contents.profession));
    return {};
}
void detach(df::building_civzonest* z) {
    if(auto old=location(z)) if(auto c=old->getContents()) eraseValue(c->building_ids,z->id);
    z->location_id=-1; z->site_id=-1;
}
bool attach(df::building_civzonest* z,const Phase8CommandPayload& p,color_ostream& out) {
    if(p.location_kind==LocationKind::None) { detach(z); return true; }
    auto site=currentSite();
    if(!site) return fail(out,"current site is unavailable");
    if(p.location_kind==LocationKind::Temple && p.location_id<0 && p.deity_or_religion_id>=0) {
        auto religion=df::historical_entity::find(p.deity_or_religion_id);
        if(p.deity_is_religion ? (!religion || religion->type!=df::historical_entity_type::Religion) : !df::historical_figure::find(p.deity_or_religion_id)) return fail(out,"temple deity or religion no longer exists");
    }
    if(z->type!=CT::MeetingHall) return fail(out,"locations require a meeting hall zone");
    df::abstract_building* loc=nullptr;
    if(p.location_id>=0) {
        for(auto candidate:site->buildings) if(candidate && !candidate->flags.is_set(df::abstract_building_flags::DOES_NOT_EXIST) && candidate->id==p.location_id) loc=candidate;
        if(!loc || locationKind(loc)!=p.location_kind || !loc->getContents()) return fail(out,"invalid location or location type");
    } else {
        std::string prefix; df::language_name_type nt=df::language_name_type::NONE;
        switch(p.location_kind) {
        case LocationKind::Hospital: loc=df::allocate<df::abstract_building_hospitalst>(); prefix="Hospital"; nt=df::language_name_type::Hospital; break;
        case LocationKind::Temple: {
            auto temple=df::allocate<df::abstract_building_templest>(); loc=temple; prefix="Temple"; nt=df::language_name_type::Temple;
            temple->deity_type=p.deity_or_religion_id<0?df::religious_practice_type::NONE:
                (p.deity_is_religion?df::religious_practice_type::RELIGION_ENID:df::religious_practice_type::WORSHIP_HFID);
            temple->deity_data.practice_id=p.deity_or_religion_id;
            break;
        }
        case LocationKind::InnTavern: loc=df::allocate<df::abstract_building_inn_tavernst>(); prefix="Tavern"; nt=df::language_name_type::FoodStore; break;
        case LocationKind::Library: {
            auto library=df::allocate<df::abstract_building_libraryst>(); loc=library; prefix="Library"; nt=df::language_name_type::Library;
            library->last_check_year=library->last_check_season_tick=library->last_posting_year=library->last_posting_season_tick=-1;
            break;
        }
        case LocationKind::Guildhall: loc=df::allocate<df::abstract_building_guildhallst>(); prefix="Guildhall"; nt=df::language_name_type::Guildhall; break;
        default: return fail(out,"unsupported location type");
        }
        loc->id=site->next_building_id++; loc->site_owner_id=plotinfo->group_id; loc->site_id=site->id; loc->pos=site->pos;
        auto n=loc->getName(); n->words.fill(-1); n->language=-1; n->type=nt; n->has_name=true;
        safeName(n->first_name,p.custom_name,prefix+" "+std::to_string(loc->id));
        if(n->first_name.empty()) n->first_name=prefix+" "+std::to_string(loc->id);
        auto c=loc->getContents();
        if(p.location_kind==LocationKind::Hospital) {
            c->desired_splints=5; c->desired_thread=75000; c->desired_cloth=50000;
            c->desired_crutches=5; c->desired_powder=750; c->desired_buckets=2; c->desired_soap=750;
        }
        if(p.location_kind==LocationKind::Guildhall) c->profession=p.guild_profession_id>=0 && df::enum_traits<df::profession>::is_valid(p.guild_profession_id)?static_cast<df::profession>(p.guild_profession_id):df::profession::MINER;
        site->buildings.insert(std::lower_bound(site->buildings.begin(),site->buildings.end(),loc->id,[](auto a,int id){return a->id<id;}),loc);
    }
    detach(z); z->site_id=site->id; z->location_id=loc->id; member(loc->getContents()->building_ids,z->id,true);
    return true;
}
CT zoneType(CivzoneKind kind) {
    switch(kind) {
    case CivzoneKind::Bedroom: return CT::Bedroom;
    case CivzoneKind::DiningHall: return CT::DiningHall;
    case CivzoneKind::Dormitory: return CT::Dormitory;
    case CivzoneKind::Office: return CT::Office;
    case CivzoneKind::Tomb: return CT::Tomb;
    case CivzoneKind::PenPasture: return CT::Pen;
    case CivzoneKind::PitPond: return CT::Pond;
    case CivzoneKind::Barracks: return CT::Barracks;
    case CivzoneKind::ArcheryRange: return CT::ArcheryRange;
    case CivzoneKind::Dungeon: return CT::Dungeon;
    case CivzoneKind::AnimalTraining: return CT::AnimalTraining;
    case CivzoneKind::WaterSource: return CT::WaterSource;
    case CivzoneKind::PlantGathering: return CT::PlantGathering;
    case CivzoneKind::SandCollection: return CT::SandCollection;
    case CivzoneKind::ClayCollection: return CT::ClayCollection;
    case CivzoneKind::FishingArea: return CT::FishingArea;
    case CivzoneKind::Dump: return CT::Dump;
    default: return CT::MeetingHall;
    }
}
LocationKind presetLocation(CivzoneKind k) {
    switch(k) {
    case CivzoneKind::Hospital: return LocationKind::Hospital;
    case CivzoneKind::Temple: return LocationKind::Temple;
    case CivzoneKind::InnTavern: return LocationKind::InnTavern;
    case CivzoneKind::Library: return LocationKind::Library;
    case CivzoneKind::Guildhall: return LocationKind::Guildhall;
    default: return LocationKind::None;
    }
}
void zoneFlags(df::building_civzonest* z,const Phase8CommandPayload& p,bool fresh) {
    z->spec_sub_flag.bits.active=fresh || p.enable_flag; safeName(z->name,p.custom_name);
    if(z->type==CT::Tomb) { z->zone_settings.tomb.flags.bits.no_citizens=!p.tomb_allow_citizens; z->zone_settings.tomb.flags.bits.no_pets=!p.tomb_allow_pets; }
    if(z->type==CT::Pond) z->zone_settings.pond.flag.bits.keep_filled=p.pond_keep_filled;
    if(z->type==CT::PlantGathering) {
        z->zone_settings.gather.flags.bits.pick_trees=fresh || p.gather_trees;
        z->zone_settings.gather.flags.bits.pick_shrubs=fresh || p.gather_shrubs;
        z->zone_settings.gather.flags.bits.gather_fallen=fresh || p.gather_fallen;
    }
}
void hospitalConfig(df::building_civzonest* z,const Phase8CommandPayload& p) {
    if(auto h=virtual_cast<df::abstract_building_hospitalst>(location(z))) {
        auto& c=h->contents;
        c.desired_splints=std::clamp(p.desired_splints,0,999); c.desired_thread=std::clamp(p.desired_thread_spools,0,999)*15000;
        c.desired_cloth=std::clamp(p.desired_cloth_bolts,0,999)*10000; c.desired_crutches=std::clamp(p.desired_crutches,0,999);
        c.desired_powder=std::clamp(p.desired_powder_bags,0,999)*150; c.desired_buckets=std::clamp(p.desired_buckets,0,999);
        c.desired_soap=std::clamp(p.desired_soap_bars,0,999)*150;
    }
}
bool paintArea(const Phase8CommandPayload& p,bool pile,color_ostream& out) {
    auto box=phase8ClipBox(p,world->map.x_count,world->map.y_count,world->map.z_count,false);
    if(!box.valid()) return fail(out,"paint rectangle does not intersect the map");
    auto target=df::building::find(p.building_id);
    if(p.building_id>=0 && (!target || target->z!=box.z1 || (pile?target->getType()!=BT::Stockpile:target->getType()!=BT::Civzone))) return fail(out,"invalid paint target or Z level");
    if(!pile && p.civzone_kind>CivzoneKind::Dump) return fail(out,"invalid civzone kind");
    if(!pile && !p.erase && !target && presetLocation(p.civzone_kind)!=LocationKind::None && !currentSite()) return fail(out,"location requires a current site");
    if(p.erase) {
        std::vector<df::building*> targets;
        if(target) targets.push_back(target);
        else for(auto b:world->buildings.all) if(b && b->z==box.z1 && b->getType()==(pile?BT::Stockpile:BT::Civzone) && b->x1<=box.x2 && b->x2>=box.x1 && b->y1<=box.y2 && b->y2>=box.y1) targets.push_back(b);
        bool changed=false;
        for(auto b:targets) {
            if(b->flags.bits.almost_deleted) continue;
            auto cells=tiles(b); Tiles removed;
            bool erased=false;
            for(int y=box.y1;y<=box.y2;++y) for(int x=box.x1;x<=box.x2;++x) if(cells.erase({x,y})) {
                erased=changed=true;
                removed.emplace(x,y);
            }
            if(!erased) continue;
            if(cells.empty()) {
                if(pile) unlinkStockpiles(b); else detach(static_cast<df::building_civzonest*>(b));
                Buildings::deconstruct(b);
            } else {
                reshape(b,cells,pile?df::building_extents_type::Stockpile:df::building_extents_type::Stockpile);
                if(!pile) Buildings::notifyCivzoneModified(b);
                else {
                    for(auto [x,y]:removed) if(auto block=Maps::getTileBlock(df::coord(x,y,b->z))) {
                        block->designation[x&15][y&15].bits.pile=false;
                        block->occupancy[x&15][y&15].bits.building=df::tile_building_occ::None;
                        block->flags.bits.update_liquid=true;
                        block->flags.bits.update_liquid_twice=true;
                    }
                    auto sp=static_cast<df::building_stockpilest*>(b);
                    auto& storage=sp->storage;
                    std::vector<int32_t> removed_containers;
                    for(size_t k=0;k<storage.container_item_id.size();++k)
                        if(removed.contains({storage.container_x[k],storage.container_y[k]})) removed_containers.push_back(storage.container_item_id[k]);
                    for(int32_t id:removed_containers) if(auto item=df::item::find(id)) item->detachStockpileAssignment();
                    // Invalid item IDs cannot detach themselves; erase all parallel slots together.
                    for(size_t k=storage.container_item_id.size();k-->0;) if(removed.contains({storage.container_x[k],storage.container_y[k]})) {
                        storage.container_type.erase(storage.container_type.begin()+k);
                        storage.container_item_id.erase(storage.container_item_id.begin()+k);
                        storage.container_x.erase(storage.container_x.begin()+k);
                        storage.container_y.erase(storage.container_y.begin()+k);
                    }
                    sp->storage.max_barrels=phase8ContainerLimit(sp->storage.max_barrels,cells.size());
                    sp->storage.max_bins=phase8ContainerLimit(sp->storage.max_bins,cells.size());
                    sp->storage.max_wheelbarrows=phase8ContainerLimit(sp->storage.max_wheelbarrows,cells.size());
                }
            }
        }
        if(changed) Job::checkBuildingsNow();
        return changed;
    }
    Tiles cells=target?tiles(target):Tiles{}, added;
    for(int y=box.y1;y<=box.y2;++y) for(int x=box.x1;x<=box.x2;++x) {
        df::coord pos(x,y,box.z1); auto block=Maps::getTileBlock(pos);
        if(!Maps::isValidTilePos(pos) || !block) continue;
        auto& des=block->designation[x&15][y&15];
        if(des.bits.hidden) continue;
        if(pile && (!HighPassable(block->tiletype[x&15][y&15]) || block->occupancy[x&15][y&15].bits.building!=df::tile_building_occ::None ||
            des.bits.flow_size>1 || (des.bits.flow_size && des.bits.liquid_type==df::tile_liquid::Magma) || (des.bits.pile && !cells.contains({x,y})))) continue;
        if(cells.emplace(x,y).second) added.emplace(x,y);
    }
    if(added.empty()) return fail(out,"no new legal tiles in paint rectangle");
    const bool fresh=!target;
    if(fresh) {
        target=Buildings::allocInstance(df::coord(cells.begin()->first,cells.begin()->second,box.z1),pile?BT::Stockpile:BT::Civzone);
        if(!target) return fail(out,"building allocation failed");
        // setSize initializes abstract-building bookkeeping; reshape supplies the exact legal footprint.
        Buildings::setSize(target,df::coord2d(1,1));
    }
    reshape(target,cells,pile?df::building_extents_type::Stockpile:df::building_extents_type::Stockpile);
    if(pile) {
        auto sp=static_cast<df::building_stockpilest*>(target);
        if(fresh) configurePile(sp,p,true);
        else { sp->storage.max_barrels=phase8ContainerLimit(sp->storage.max_barrels,cells.size()); sp->storage.max_bins=phase8ContainerLimit(sp->storage.max_bins,cells.size()); sp->storage.max_wheelbarrows=phase8ContainerLimit(sp->storage.max_wheelbarrows,cells.size()); }
    } else if(fresh) { auto z=static_cast<df::building_civzonest*>(target); z->type=zoneType(p.civzone_kind); zoneFlags(z,p,true); }
    if(fresh && !Buildings::constructAbstract(target)) { delete target; return fail(out,"engine rejected abstract building footprint"); }
    if(pile) for(auto [x,y]:added) if(auto d=Maps::getTileDesignation(df::coord(x,y,target->z))) { d->bits.pile=true; d->bits.dig=df::tile_dig_designation::No; }
    if(pile && !fresh) for(auto [x,y]:added) target->updateOccupancy(x,y);
    if(!pile) {
        auto z=static_cast<df::building_civzonest*>(target);
        Buildings::notifyCivzoneModified(z);
        if(fresh && presetLocation(p.civzone_kind)!=LocationKind::None) {
            auto copy=p; copy.location_kind=presetLocation(p.civzone_kind); copy.location_id=-1;
            if(!attach(z,copy,out)) { Buildings::deconstruct(z); return false; }
        }
    }
    Job::checkBuildingsNow(); return true;
}
bool linkPile(const Phase8CommandPayload& p,color_ostream& out) {
    auto sp=virtual_cast<df::building_stockpilest>(df::building::find(p.building_id));
    auto target=df::building::find(p.target_building_id);
    if(!sp || !target || target==sp) return fail(out,"invalid stockpile link endpoints");
    if(p.link_mode==StockpileLinkMode::GiveToPile || p.link_mode==StockpileLinkMode::TakeFromPile) {
        auto to=virtual_cast<df::building_stockpilest>(target);
        if(!to) return fail(out,"link target is not a stockpile");
        auto from=sp; if(p.link_mode==StockpileLinkMode::TakeFromPile) std::swap(from,to);
        if(p.enable_flag) { member(to->links.give_to_pile,from,false); member(from->links.take_from_pile,to,false); }
        member(from->links.give_to_pile,to,p.enable_flag); member(to->links.take_from_pile,from,p.enable_flag);
    } else {
        auto ws=workshopLinks(target);
        if(!ws || !complete(target) || p.link_mode>StockpileLinkMode::TakeFromWorkshop) return fail(out,"link requires a completed workshop or furnace");
        const bool give=p.link_mode==StockpileLinkMode::GiveToWorkshop;
        member(give?sp->links.give_to_workshop:sp->links.take_from_workshop,target,p.enable_flag);
        member(give?ws->take_from_pile:ws->give_to_pile,sp,p.enable_flag);
    }
    Job::checkBuildingsNow(); return true;
}
bool tameAnimal(df::unit* u) {
    return live(u) && Units::isAnimal(u) && Units::isTame(u) && Units::isFortControlled(u);
}
bool validPitCage(df::item* cage) {
    return cage && cage->getType()==IT::CAGE && !cage->flags.bits.garbage_collect &&
        !cage->flags.bits.removed && !cage->flags.bits.trader && !cage->flags.bits.hostile &&
        Maps::isValidTilePos(Items::getPosition(cage));
}
bool pitCreature(df::unit* u) {
    return u && !Units::isDead(u) && !Units::isCitizen(u) && !Units::isMerchant(u) && !Units::isDiplomat(u);
}
std::unordered_set<int32_t> cagedPitUnits() {
    std::unordered_set<int32_t> result;
    for(auto cage:world->items.other.CAGE) if(validPitCage(cage))
        for(auto ref:cage->general_refs) if(auto cr=virtual_cast<df::general_ref_contains_unitst>(ref))
            if(auto u=df::unit::find(cr->unit_id); pitCreature(u)) result.insert(u->id);
    for(auto u:world->units.all) if(pitCreature(u)) {
        auto cage=Units::getContainer(u);
        if(!validPitCage(cage)) continue;
        if(u->flags1.bits.caged) result.insert(u->id);
        else for(auto ref:cage->general_refs)
            if(auto cr=virtual_cast<df::general_ref_contains_unitst>(ref); cr && cr->unit_id==u->id) { result.insert(u->id); break; }
    }
    return result;
}
void unassignAnimal(df::unit* u) {
    std::erase_if(u->general_refs,[&](df::general_ref* ref) {
        auto zr=virtual_cast<df::general_ref_building_civzone_assignedst>(ref);
        if(!zr) return false;
        if(auto old=virtual_cast<df::building_civzonest>(df::building::find(zr->building_id))) eraseValue(old->assigned_units,u->id);
        delete zr; return true;
    });
    for(auto z:liveZones()) if(z->type==CT::Pen || z->type==CT::Pond) eraseValue(z->assigned_units,u->id);
    for(auto b:world->buildings.other.CAGE) if(auto cage=virtual_cast<df::building_cagest>(b); cage && !cage->flags.bits.almost_deleted) {
        if(std::find(cage->assigned_units.begin(),cage->assigned_units.end(),u->id)!=cage->assigned_units.end()) {
            eraseValue(cage->assigned_units,u->id);
            cage->cage_flags.bits.check_occupants=true;
        }
    }
    for(auto b:world->buildings.other.CHAIN) if(auto chain=virtual_cast<df::building_chainst>(b); chain && !chain->flags.bits.almost_deleted && chain->assigned==u) {
        chain->assigned=nullptr;
        std::vector<df::job*> jobs;
        for(auto job:chain->jobs) if(job && job->job_type==JT::ChainAnimal)
            for(auto ref:job->general_refs) if(auto cr=virtual_cast<df::general_ref_unit_cageest>(ref); cr && cr->unit_id==u->id) {
                jobs.push_back(job); break;
            }
        for(auto job:jobs) Job::removeJob(job);
    }
}
df::burrow* findBurrow(int id) { for(auto b:plotinfo->burrows.list) if(b && b->id==id) return b; return nullptr; }
void pauseBurrow(df::burrow* b,bool paused) {
    b->flags.bits.suspended=paused;
    for(int id:b->units) if(auto u=df::unit::find(id)) {
        member(u->burrows,b->id,!paused); member(u->inactive_burrows,b->id,paused);
    }
    Job::checkDesignationsNow();
}
bool burrowCommand(CommandType type,const Phase8CommandPayload& p,color_ostream& out) {
    if(type==CommandType::CreateBurrow) {
        auto b=df::allocate<df::burrow>(); b->id=plotinfo->burrows.next_id++;
        safeName(b->name,p.custom_name,"Burrow "+std::to_string(b->id+1));
        if(b->name.empty()) b->name="Burrow "+std::to_string(b->id+1);
        b->tile='#'; b->fg_color=2; b->bg_color=0;
        b->flags.bits.limit_workshops=p.limit_workshops; b->flags.bits.suspended=p.burrow_paused;
        plotinfo->burrows.list.push_back(b); Job::checkDesignationsNow(); return true;
    }
    auto b=findBurrow(p.burrow_id);
    if(!b) return fail(out,"burrow no longer exists");
    switch(type) {
    case CommandType::RenameBurrow: {
        std::string converted; if(!cp437(p.custom_name,converted)) return fail(out,"burrow name contains characters outside CP437; no burrow settings were changed");
        b->name=converted; b->flags.bits.limit_workshops=p.limit_workshops; Job::checkDesignationsNow(); return true;
    }
    case CommandType::DeleteBurrow: {
        Burrows::clearUnits(b); Burrows::clearTiles(b);
        auto clean=[&](df::squad_order* order) { if(auto d=virtual_cast<df::squad_order_defend_burrowsst>(order)) eraseValue(d->burrows,b->id); };
        for(auto squad:world->squads.all) if(squad) {
            for(auto order:squad->orders) clean(order);
            for(auto routine:squad->schedule.routine) if(routine) for(auto& month:routine->month) for(auto o:month.orders) if(o) clean(o->order);
        }
        for(auto alert:plotinfo->alerts.list) if(alert) eraseValue(alert->burrows,b->id);
        auto& bs=plotinfo->burrows; const int old_index=bs.sel_index;
        const int erased_index=static_cast<int>(std::find(bs.list.begin(),bs.list.end(),b)-bs.list.begin());
        eraseValue(bs.list,b);
        if(bs.sel_id==b->id || old_index==erased_index) { bs.sel_index=-1; bs.sel_id=-1; }
        else if(old_index>erased_index) --bs.sel_index;
        if(bs.sel_index>=static_cast<int>(bs.list.size())) { bs.sel_index=-1; bs.sel_id=-1; }
        delete b; Job::checkDesignationsNow(); return true;
    }
    case CommandType::PaintBurrowBox: {
        auto box=phase8ClipBox(p,world->map.x_count,world->map.y_count,world->map.z_count,true);
        if(!box.valid()) return fail(out,"burrow rectangle does not intersect the map");
        bool changed=false;
        for(int z=box.z1;z<=box.z2;++z) for(int y=box.y1;y<=box.y2;++y) for(int x=box.x1;x<=box.x2;++x) {
            df::coord pos(x,y,z);
            if(p.erase && !Burrows::isAssignedTile(b,pos)) continue;
            changed|=Burrows::setAssignedTile(b,pos,!p.erase);
        }
        if(changed) Job::checkDesignationsNow();
        return changed;
    }
    case CommandType::SetBurrowUnit: {
        auto u=df::unit::find(p.unit_id);
        if(!p.enable_flag) {
            bool assigned=std::find(b->units.begin(),b->units.end(),p.unit_id)!=b->units.end();
            if(u) assigned|=std::find(u->burrows.begin(),u->burrows.end(),b->id)!=u->burrows.end() ||
                std::find(u->inactive_burrows.begin(),u->inactive_burrows.end(),b->id)!=u->inactive_burrows.end();
            if(!assigned) return false;
            if(u) Burrows::setAssignedUnit(b,u,false);
            eraseValue(b->units,p.unit_id);
            Job::checkDesignationsNow(); return true;
        }
        if(!live(u) || !Units::isCitizen(u)) return fail(out,"burrows require a living fortress citizen");
        Burrows::setAssignedUnit(b,u,true); Job::checkDesignationsNow(); return true;
    }
    case CommandType::SetBurrowPaused: pauseBurrow(b,p.burrow_paused); return true;
    default: return false;
    }
}
std::string expelReason(df::unit* u) {
    if(!u || Units::isDead(u)) return "Unit is dead or missing";
    if(!live(u) || u->flags1.bits.inactive) return "Unit is outside the fortress map";
    if(u->flags1.bits.caged || u->flags1.bits.chained) return "Unit is caged or restrained";
    for(auto pun:plotinfo->punishments) if(pun && pun->criminal==u->id)
        return "Unit is serving an active justice punishment";
    for(auto crime:world->crimes.all) if(crime && crime->site==World::GetCurrentSiteId() &&
        crime->flags.bits.discovered && !crime->flags.bits.sentenced && crime->accused==u->id)
        return "Unit is awaiting a justice sentence";
    if(u->job.current_job && u->job.current_job->flags.bits.special) return "Unit is engaged in a special or strange mood job";
    if(Units::isInvader(u) || u->flags1.bits.marauder || Units::isOpposedToLife(u)) return "Hostile units cannot be expelled";
    if(Units::isMerchant(u) || Units::isDiplomat(u)) return "Caravan members and diplomats cannot be expelled";
    if(!Units::isCitizen(u,true) && !Units::isResident(u,true) && !Units::isVisitor(u) && !Units::isFortControlled(u)) return "Unit is not a fortress citizen, resident, visitor or controlled animal";
    std::vector<Units::NoblePosition> nobles; Units::getNoblePositions(&nobles,u);
    if(!nobles.empty()) return "Remove noble and administrator positions before expelling";
    if((Units::isCitizen(u,true) || Units::isResident(u,true)) && !Units::isAdult(u)) return "Children cannot be expelled independently";
    auto hasRelativeBlockingPosition=[](df::historical_figure* hf,df::unit* rel) {
        std::vector<Units::NoblePosition> positions;
        if(hf) Units::getNoblePositions(&positions,hf);
        else if(rel) Units::getNoblePositions(&positions,rel);
        for(const auto& np:positions) if(auto pos=np.position) {
            if(pos->flags.is_set(df::entity_position_flags::SUCCESSION_BY_HEIR) || pos->land_holder>0 ||
                pos->flags.is_set(df::entity_position_flags::ELECTED) ||
                pos->responsibilities[df::entity_position_responsibility::MEET_WORKERS]) return true;
        }
        return false;
    };
    auto isMinorChild=[](df::historical_figure* chf,df::unit* cu) {
        if(cu) return !Units::isAdult(cu);
        return chf && (chf->profession==df::profession::BABY || chf->profession==df::profession::CHILD);
    };
    auto presentOnMap=[](df::unit* rel) {
        return live(rel) && !rel->flags1.bits.inactive && !rel->flags1.bits.forest;
    };
    auto hf=df::historical_figure::find(u->hist_figure_id);
    std::map<int32_t,df::unit*> spouses,children;
    if(auto spouse=df::unit::find(u->relationship_ids[df::unit_relationship_type::Spouse]))
        spouses.emplace(spouse->hist_figure_id,spouse);
    if(hf) for(auto link:hf->histfig_links) if(link) {
        if(link->getType()==df::histfig_hf_link_type::SPOUSE)
            spouses.try_emplace(link->target_hf,nullptr);
        else if(link->getType()==df::histfig_hf_link_type::CHILD)
            children.try_emplace(link->target_hf,nullptr);
    }
    for(auto [id,su]:spouses) {
        auto shf=df::historical_figure::find(id);
        if(!su && shf) su=df::unit::find(shf->unit_id);
        if(su==u || (shf && shf==hf) || (shf && shf->died_year!=-1) || (su && Units::isDead(su))) continue;
        if(hasRelativeBlockingPosition(shf,su)) return "Spouse holds a noble, elected, or administrator position";
        if(!presentOnMap(su)) return "Spouse is not currently present at the fortress";
    }
    for(auto child:world->units.all) if(child && (child->relationship_ids[df::unit_relationship_type::Mother]==u->id ||
        child->relationship_ids[df::unit_relationship_type::Father]==u->id)) {
        // Check units directly as several non-historical children can share hist_figure_id -1.
        if(child->hist_figure_id>=0) children.insert_or_assign(child->hist_figure_id,child);
        auto chf=df::historical_figure::find(child->hist_figure_id);
        if(child==u || (chf && chf->died_year!=-1) || Units::isDead(child)) continue;
        if(hasRelativeBlockingPosition(chf,child)) return "Child holds a noble, elected, or administrator position";
        if(isMinorChild(chf,child) && !presentOnMap(child)) return "Minor child is not currently present at the fortress";
    }
    for(auto [id,cu]:children) {
        auto chf=df::historical_figure::find(id);
        if(!cu && chf) cu=df::unit::find(chf->unit_id);
        if(cu==u || (chf && chf==hf) || (chf && chf->died_year!=-1) || (cu && Units::isDead(cu))) continue;
        if(hasRelativeBlockingPosition(chf,cu)) return "Child holds a noble, elected, or administrator position";
        if(isMinorChild(chf,cu) && !presentOnMap(cu)) return "Minor child is not currently present at the fortress";
    }
    if(u->flags1.bits.forest) return "Unit is already leaving";
    return {};
}
bool canSlaughter(df::unit* u) { return live(u) && Units::isAnimal(u) && Units::isTame(u) && Units::isFortControlled(u) && !Units::isPet(u); }
bool canGeld(df::unit* u) { return live(u) && Units::isAnimal(u) && Units::isTame(u) && Units::isFortControlled(u) && Units::isGeldable(u) && !Units::isGelded(u) && u->sex==df::pronoun_type::he; }
bool expel(df::unit* u,color_ostream& out) {
    auto reason=expelReason(u); if(!reason.empty()) return fail(out,reason);
    auto hf=df::historical_figure::find(u->hist_figure_id);
    bool member_link=false;
    if(hf) for(auto link:hf->entity_links) if(link && link->entity_id==plotinfo->group_id && link->getType()==df::histfig_entity_link_type::MEMBER) member_link=true;
    if(member_link && !df::global::hist_event_next_id) return fail(out,"history event allocator unavailable");
    const auto live_zones=liveZones();
    auto spouse=df::unit::find(u->relationship_ids[df::unit_relationship_type::Spouse]);
    for(auto room:live_zones) if(room->assigned_unit_id==u->id) {
        const bool shared=spouse && spouse!=u && live(spouse) && !spouse->flags1.bits.forest && !spouse->flags1.bits.inactive && std::find(spouse->owned_buildings.begin(),spouse->owned_buildings.end(),room)!=spouse->owned_buildings.end();
        Buildings::setOwner(room,shared?spouse:nullptr);
    }
    u->owned_buildings.clear();
    Military::removeFromSquad(u->id);
    for(auto detail:plotinfo->labor_info.work_details) if(detail) eraseValue(detail->assigned_units,u->id);
    for(auto b:plotinfo->burrows.list) if(b) Burrows::setAssignedUnit(b,u,false);
    for(auto b:world->buildings.all) if(b && !b->flags.bits.almost_deleted)
        if(auto profile=b->getWorkshopProfile()) eraseValue(profile->permitted_workers,u->id);
    unassignAnimal(u);
    if(auto job=u->job.current_job) {
        job->flags.bits.working=false;
        // removeWorker only accepts building queue jobs. Personal jobs must be cancelled.
        if(!Job::removeWorker(job,0) && !Job::getHolder(job)) Job::removeJob(job);
    }
    if(member_link) {
        for(auto& link:hf->entity_links) if(link && link->entity_id==plotinfo->group_id && link->getType()==df::histfig_entity_link_type::MEMBER) {
            auto former=df::allocate<df::histfig_entity_link_former_memberst>();
            former->entity_id=link->entity_id; former->entity_vector_idx=link->entity_vector_idx; former->link_strength=link->link_strength;
            delete link; link=former;
        }
        if(auto entity=df::historical_entity::find(plotinfo->group_id)) {
            eraseValue(entity->histfig_ids,hf->id);
            eraseValue(entity->hist_figures,hf);
            if(auto nemesis=Units::getNemesis(u)) { eraseValue(entity->nemesis_ids,nemesis->id); eraseValue(entity->nemesis,nemesis); }
        }
        auto event=df::allocate<df::history_event_entity_expels_hfst>();
        event->id=(*df::global::hist_event_next_id)++; event->year=df::global::cur_year?*df::global::cur_year:0;
        event->seconds=df::global::cur_year_tick?*df::global::cur_year_tick:0;
        event->civ=plotinfo->group_id; event->site=World::GetCurrentSiteId(); event->expelled=hf->id;
        world->history.events.push_back(event);
    }
    u->flags1.bits.forest=true; u->animal.leave_countdown=2;
    Job::checkDesignationsNow(); return true;
}
struct Recipe {
    WorkshopRecipeOption value;
    std::vector<df::job_item> inputs;
    df::reaction* reaction=nullptr;
};
df::job_item input(IT type,int quantity=1,int mt=-1,int mi=-1) {
    df::job_item f; f.item_type=type; f.item_subtype=-1; f.mat_type=mt; f.mat_index=mi; f.quantity=quantity;
    f.vector_id=df::job_item_vector_id::ANY; f.flags1.bits.unrotten=true;
    return f;
}
std::vector<Recipe> recipes(df::building* b) {
    std::vector<Recipe> result;
    if(!workshopLinks(b) || !complete(b)) return result;
    auto add=[&](JT job,const std::string& title,df::job_item f,int mt=-1,int mi=-1,int subtype=-1) -> Recipe& {
        Recipe r; r.value.recipe_id=static_cast<int>(result.size()); r.value.raw_job_type=job;
        r.value.raw_name=DF2UTF(title); r.value.display_name=r.value.raw_name; r.value.mat_type=mt; r.value.mat_index=mi; r.value.item_subtype=subtype;
        if(f.quantity>0) r.inputs.push_back(f);
        result.push_back(std::move(r)); return result.back();
    };
    auto simple=[&](JT jt,const std::string& title,IT it,int mt=-1) -> Recipe& {return add(jt,title,input(it),mt);};
    auto civ=df::historical_entity::find(plotinfo->civ_id);
    if(b->getType()==BT::Workshop) {
        using W=df::workshop_type;
        switch(static_cast<W>(b->getSubtype())) {
        case W::Carpenters: {
            for(auto [job,label]:{std::pair{JT::ConstructBed,"Make wooden bed"},{JT::ConstructChest,"Make wooden chest"},{JT::ConstructBin,"Make wooden bin"},{JT::MakeBarrel,"Make wooden barrel"},{JT::ConstructTable,"Make wooden table"},{JT::ConstructThrone,"Make wooden chair"},{JT::ConstructDoor,"Make wooden door"},{JT::ConstructCabinet,"Make wooden cabinet"}}) {
                auto& r=simple(job,label,IT::WOOD); r.value.material_category_whole=df::job_material_category::mask_wood;
            }
            auto wood=input(IT::WOOD);
            wood.vector_id=df::job_item_vector_id::WOOD;
            wood.flags1.bits.unrotten=false;
            auto& blocks=add(JT::ConstructBlocks,"Make four wooden blocks",wood);
            blocks.value.material_category_whole=df::job_material_category::mask_wood;
            auto& casket=add(JT::ConstructCoffin,"Make wooden casket",wood);
            casket.value.material_category_whole=df::job_material_category::mask_wood;
            auto& bucket=add(JT::MakeBucket,"Make wooden bucket",wood);
            bucket.value.material_category_whole=df::job_material_category::mask_wood;
            break;
        }
        case W::Bowyers:
            if(civ) for(int16_t st:civ->resources.weapon_type) {
                auto def=df::itemdef_weaponst::find(st);
                if(!def || def->skill_ranged==df::job_skill::NONE) continue;
                auto bone=input(IT::NONE);
                bone.vector_id=df::job_item_vector_id::ANY_REFUSE;
                bone.flags2.bits.bone=true; bone.flags2.bits.body_part=true;
                auto& bone_recipe=add(JT::MakeWeapon,"Make bone "+def->name,bone,-1,-1,st);
                bone_recipe.value.material_category_whole=df::job_material_category::mask_bone;
                auto wood=input(IT::WOOD);
                wood.vector_id=df::job_item_vector_id::WOOD;
                wood.flags1.bits.unrotten=false;
                auto& wood_recipe=add(JT::MakeWeapon,"Make wooden "+def->name,wood,-1,-1,st);
                wood_recipe.value.material_category_whole=df::job_material_category::mask_wood;
            }
            break;
        case W::Masons:
            for(auto [job,label]:{std::pair{JT::ConstructBlocks,"Make rock blocks"},{JT::ConstructTable,"Make rock table"},{JT::ConstructThrone,"Make rock throne"},{JT::ConstructDoor,"Make rock door"},{JT::ConstructCoffin,"Make rock coffin"},{JT::ConstructStatue,"Make rock statue"}}) {
                auto& r=add(job,label,input(IT::BOULDER,1,0),0); r.inputs.back().flags2.bits.non_economic=true;
            }
            break;
        case W::Craftsdwarfs: {
            auto& stone=add(JT::MakeCrafts,"Make rock crafts",input(IT::BOULDER,1,0),0); stone.inputs.back().flags2.bits.non_economic=true;
            auto& wood=simple(JT::MakeCrafts,"Make wooden crafts",IT::WOOD); wood.value.material_category_whole=df::job_material_category::mask_wood;
            auto f=input(IT::NONE); f.flags2.bits.bone=true;
            auto& bone=add(JT::MakeCrafts,"Make bone crafts",f); bone.value.material_category_whole=df::job_material_category::mask_bone;
            if(civ) for(int16_t st:civ->resources.ammo_type) {
                auto def=df::itemdef_ammost::find(st);
                if(!def) continue;
                auto wood_input=input(IT::WOOD);
                wood_input.vector_id=df::job_item_vector_id::WOOD;
                wood_input.flags1.bits.unrotten=false;
                auto& wood_ammo=add(JT::MakeAmmo,"Make wooden "+def->name_plural,wood_input,-1,-1,st);
                wood_ammo.value.material_category_whole=df::job_material_category::mask_wood;
                auto bone_input=input(IT::NONE);
                bone_input.vector_id=df::job_item_vector_id::ANY_REFUSE;
                bone_input.flags2.bits.bone=true; bone_input.flags2.bits.body_part=true;
                auto& bone_ammo=add(JT::MakeAmmo,"Make bone "+def->name_plural,bone_input,-1,-1,st);
                bone_ammo.value.material_category_whole=df::job_material_category::mask_bone;
            }
            break;
        }
        case W::Kitchen:
            for(int level:{2,3,4}) {
                auto f=input(IT::NONE); f.flags1.bits.cookable=true; f.flags1.bits.solid=true;
                auto& r=add(JT::PrepareMeal,level==2?"Prepare easy meal":(level==3?"Prepare fine meal":"Prepare lavish meal"),f,level);
                f.flags1.bits.solid=false;
                for(int slot=1;slot<level;++slot) r.inputs.push_back(f);
            }
            break;
        case W::Farmers: {
            auto f=input(IT::PLANT); f.flags1.bits.processable=true; add(JT::ProcessPlants,"Process plants",f);
            f=input(IT::NONE); f.flags2.bits.hair_wool=true; add(JT::SpinThread,"Spin thread",f);
            f=input(IT::BUCKET); f.flags1.bits.empty=true; add(JT::MilkCreature,"Milk animal",f); break;
        }
        case W::Loom: { auto f=input(IT::THREAD,15000); add(JT::WeaveCloth,"Weave cloth",f); break; }
        case W::Mechanics: { auto& r=add(JT::ConstructMechanisms,"Make rock mechanisms",input(IT::BOULDER,1,0),0); r.inputs.back().flags2.bits.non_economic=true; break; }
        case W::Leatherworks:
            for(auto [jt,label]:{std::pair{JT::MakeBackpack,"Make leather backpack"},{JT::MakeQuiver,"Make leather quiver"},{JT::MakeFlask,"Make leather waterskin"}}) {
                auto& r=simple(jt,label,IT::SKIN_TANNED); r.value.material_category_whole=df::job_material_category::mask_leather;
            }
            break;
        case W::Clothiers:
            for(int st=0;st<Items::getSubtypeCount(IT::ARMOR);++st) {
                auto def=df::itemdef_armorst::find(st);
                if(!def || !def->props.flags.is_set(df::armor_general_flags::SOFT) || !civ ||
                   std::find(civ->resources.armor_type.begin(),civ->resources.armor_type.end(),static_cast<int16_t>(st))==civ->resources.armor_type.end()) continue;
                auto& r=add(JT::MakeArmor,"Make cloth "+def->name,input(IT::CLOTH,10000),-1,-1,st);
                r.value.material_category_whole=df::job_material_category::mask_cloth; r.inputs.back().flags3.bits.woven=true;
            }
            break;
        case W::Jewelers:
            for(size_t i=0;i<world->raws.inorganics.all.size();++i) if(world->raws.inorganics.all[i]->material.flags.is_set(df::material_flags::IS_GEM))
                add(JT::CutGems,"Cut "+world->raws.inorganics.all[i]->id,input(IT::ROUGH,1,0,i),0,i);
            break;
        case W::Butchers: { auto f=input(IT::NONE); f.flags1.bits.butcherable=true; add(JT::ButcherAnimal,"Butcher animal",f); break; }
        case W::Fishery: simple(JT::PrepareRawFish,"Prepare raw fish",IT::FISH_RAW); break;
        case W::Tanners: break; // Tanning is a raw CustomReaction in this version.
        case W::Ashery: {
            auto& lye=simple(JT::MakeLye,"Make lye",IT::BAR); lye.inputs.back().mat_type=df::builtin_mats::ASH;
            auto f=input(IT::BUCKET); f.flags1.bits.empty=true; lye.inputs.push_back(f);
            auto& potash=simple(JT::MakePotashFromAsh,"Make potash from ash",IT::BAR,df::builtin_mats::POTASH); potash.inputs.back().mat_type=df::builtin_mats::ASH; break;
        }
        case W::Quern: case W::Millstone: { auto f=input(IT::PLANT); f.flags1.bits.millable=true; auto& r=add(JT::MillPlants,"Mill plants",f); auto bag=input(IT::BAG); bag.flags1.bits.empty=true; r.inputs.push_back(bag); break; }
        case W::MetalsmithsForge: case W::MagmaForge: {
            // Concrete raw material and subtype choices prevent unusable generic forge jobs.
            for(size_t mi=0;mi<world->raws.inorganics.all.size();++mi) {
                auto raw=world->raws.inorganics.all[mi];
                if(!raw->material.flags.is_set(df::material_flags::IS_METAL)) continue;
                auto forge=[&](JT jt,IT type,const char* id,const char* label,const std::vector<int16_t>& subtypes) {
                    for(int st=0;st<Items::getSubtypeCount(type);++st) {
                        auto def=Items::getSubtypeDef(type,st);
                        if(!def || def->id!=id || std::find(subtypes.begin(),subtypes.end(),static_cast<int16_t>(st))==subtypes.end()) continue;
                        const int material_size=type==IT::WEAPON?df::itemdef_weaponst::find(st)->material_size:df::itemdef_armorst::find(st)->material_size;
                        const bool wafers=raw->flags.is_set(df::inorganic_flags::DEEP_SPECIAL) || raw->flags.is_set(df::inorganic_flags::WAFERS);
                        const int bars=std::max(1,wafers?material_size:material_size/3);
                        auto& r=add(jt,std::string("Forge ")+raw->id+" "+label,input(IT::BAR,bars*150,0,mi),0,mi,st);
                        if(b->getSubtype()==W::MetalsmithsForge) r.inputs.push_back(input(IT::BAR,150,df::builtin_mats::COAL,-1));
                    }
                };
                if(civ && raw->material.flags.is_set(df::material_flags::ITEMS_DIGGER)) forge(JT::MakeWeapon,IT::WEAPON,"ITEM_WEAPON_PICK","pick",civ->resources.digger_type);
                if(civ && raw->material.flags.is_set(df::material_flags::ITEMS_WEAPON)) forge(JT::MakeWeapon,IT::WEAPON,"ITEM_WEAPON_AXE_BATTLE","battle axe",civ->resources.weapon_type);
                if(civ && raw->material.flags.is_set(df::material_flags::ITEMS_ARMOR)) forge(JT::MakeArmor,IT::ARMOR,"ITEM_ARMOR_BREASTPLATE","breastplate",civ->resources.armor_type);
                if(raw->material.flags.is_set(df::material_flags::ITEMS_HARD)) {
                    auto& r=add(JT::ConstructMechanisms,"Forge "+raw->id+" mechanisms",input(IT::BAR,150,0,mi),0,mi);
                    if(b->getSubtype()==W::MetalsmithsForge) r.inputs.push_back(input(IT::BAR,150,df::builtin_mats::COAL,-1));
                }
            }
            break;
        }
        default: break;
        }
    } else {
        using F=df::furnace_type;
        switch(static_cast<F>(b->getSubtype())) {
        case F::WoodFurnace: simple(JT::MakeCharcoal,"Make charcoal",IT::WOOD); simple(JT::MakeAsh,"Make ash",IT::WOOD); break;
        case F::Smelter: case F::MagmaSmelter: {
            auto f=input(IT::NONE); f.flags2.bits.melt_designated=true; f.flags2.bits.allow_melt_dump=true;
            auto& r=add(JT::MeltMetalObject,"Melt a metal object",f);
            if(b->getSubtype()==F::Smelter) r.inputs.push_back(input(IT::BAR,150,df::builtin_mats::COAL));
            for(size_t i=0;i<world->raws.inorganics.all.size();++i) if(!world->raws.inorganics.all[i]->metal_ore.mat_index.empty()) {
                auto& ore=add(JT::SmeltOre,"Smelt "+world->raws.inorganics.all[i]->id,input(IT::BOULDER,1,0,i),0,i);
                if(b->getSubtype()==F::Smelter) ore.inputs.push_back(input(IT::BAR,150,df::builtin_mats::COAL));
            }
            break;
        }
        case F::GlassFurnace: case F::MagmaGlassFurnace: {
            auto bag=input(IT::BAG); bag.flags1.bits.empty=true;
            add(JT::CollectSand,"Collect sand",bag);
            auto f=input(IT::BAG); f.flags1.bits.sand_bearing=true;
            auto& glass=add(JT::MakeRawGlass,"Make raw green glass",f,df::builtin_mats::GLASS_GREEN);
            if(b->getSubtype()==F::GlassFurnace) glass.inputs.push_back(input(IT::BAR,150,df::builtin_mats::COAL));
            break;
        }
        case F::Kiln: case F::MagmaKiln: add(JT::CollectClay,"Collect clay",input(IT::NONE,0)); break;
        default: break;
        }
    }
    if(!civ) return result;
    std::unordered_set<int32_t> permitted;
    if(civ->entity_raw) for(int id:civ->entity_raw->workshops.permitted_reaction_id) permitted.insert(id);
    for(size_t id=0;id<world->raws.reactions.reactions.size();++id) {
        auto reaction=world->raws.reactions.reactions[id];
        if(!reaction || (!permitted.contains(static_cast<int32_t>(id)) && reaction->source_enid!=civ->id)) continue;
        bool matches=false;
        auto& rb=reaction->building;
        for(size_t i=0;i<rb.type.size() && i<rb.subtype.size() && i<rb.custom.size();++i)
            if(rb.type[i]==b->getType() && rb.subtype[i]==b->getSubtype() && rb.custom[i]==b->getCustomType()) matches=true;
        if(!matches) continue;
        auto& r=add(JT::CustomReaction,reaction->name,input(IT::NONE,0));
        r.reaction=reaction; r.value.reaction_code=reaction->code;
    }
    return result;
}
bool addWorkshopJob(df::building* b,int recipe_id,color_ostream& out) {
    if(!complete(b) || !workshopLinks(b)) return fail(out,"job requires a completed workshop or furnace");
    if(Buildings::markedForRemoval(b)) return fail(out,"workshop is marked for removal");
    if(b->jobs.size()>=10) return fail(out,"workshop queue is full (10 jobs)");
    auto options=recipes(b);
    if(recipe_id<0 || recipe_id>=static_cast<int>(options.size())) return fail(out,"recipe is not available at this workshop");
    auto& r=options[recipe_id]; auto job=new df::job();
    job->job_type=static_cast<JT>(r.value.raw_job_type); job->pos=df::coord(b->centerx,b->centery,b->z);
    job->mat_type=r.value.mat_type; job->mat_index=r.value.mat_index; job->item_subtype=r.value.item_subtype;
    job->material_category.whole=r.value.material_category_whole;
    auto holder=df::allocate<df::general_ref_building_holderst>(); holder->building_id=b->id; job->general_refs.push_back(holder);
    if(r.reaction) {
        job->reaction_name=r.reaction->code;
        // Contained reagents are matched through their container, not as a
        // second standalone input (e.g. lye inside a bucket when making soap).
        std::unordered_set<int32_t> contained_reagents;
        for(auto reagent:r.reaction->reagents)
            if(auto item=virtual_cast<df::reaction_reagent_itemst>(reagent))
                for(auto index:item->contains) contained_reagents.insert(index);
        for(size_t i=0;i<r.reaction->reagents.size();++i) {
            if(contained_reagents.contains(static_cast<int32_t>(i))) continue;
            auto reagent=r.reaction->reagents[i];
            if(auto ri=virtual_cast<df::reaction_reagent_itemst>(reagent)) {
                auto f=new df::job_item(); f->item_type=ri->item_type; f->item_subtype=ri->item_subtype;
                f->vector_id=df::job_item_vector_id::ANY;
                f->mat_type=ri->mat_type; f->mat_index=ri->mat_index; f->quantity=ri->quantity; f->reagent_index=i; f->reaction_id=r.reaction->index;
                f->flags1=ri->flags1; f->flags2=ri->flags2; f->flags3=ri->flags3; f->flags4=ri->flags4; f->flags5=ri->flags5;
                f->metal_ore=ri->metal_ore; f->min_dimension=ri->min_dimension; f->contains=ri->contains;
                f->reaction_class=ri->reaction_class; f->has_material_reaction_product=ri->has_material_reaction_product;
                f->has_tool_use=ri->has_tool_use; f->dye_color=ri->dye_color;
                job->job_items.elements.push_back(f);
            } else {
                Job::deleteJobStruct(job,true); return fail(out,"recipe contains an unsupported non-item reagent");
            }
        }
        const bool magma=(b->getType()==BT::Workshop && b->getSubtype()==df::workshop_type::MagmaForge) ||
            (b->getType()==BT::Furnace && (b->getSubtype()==df::furnace_type::MagmaSmelter || b->getSubtype()==df::furnace_type::MagmaGlassFurnace || b->getSubtype()==df::furnace_type::MagmaKiln));
        if(r.reaction->flags.is_set(df::reaction_flags::FUEL) && !magma)
            job->job_items.elements.push_back(new df::job_item(input(IT::BAR,150,df::builtin_mats::COAL,-1)));
    } else for(const auto& f:r.inputs) job->job_items.elements.push_back(new df::job_item(f));
    b->jobs.push_back(job); Job::linkIntoWorld(job); Job::checkBuildingsNow(); return true;
}
bool stockItem(df::item* item,df::coord* position=nullptr) {
    if(!item || item->getType()==IT::CORPSE || item->getType()==IT::CORPSEPIECE || item->getType()==IT::REMAINS) return false;
    auto cur=item;
    for(int depth=0;;++depth) {
        if(depth>32) return false;
        auto& f=cur->flags.bits;
        if(f.garbage_collect || f.removed || f.trader || f.hostile || f.in_building || f.construction || f.rotten || f.encased || f.on_fire) return false;
        if(Items::getHolderUnit(cur)) return false;
        auto parent=Items::getContainer(cur);
        if(!parent) { if(!f.on_ground || f.in_inventory) return false; break; }
        cur=parent;
    }
    auto pos=Items::getPosition(cur); auto d=Maps::getTileDesignation(pos);
    if(!Maps::isValidTilePos(pos) || !d || d->bits.hidden) return false;
    if(position) *position=pos;
    return true;
}
using StockKey=std::tuple<int16_t,int16_t,int16_t,int32_t>;
StockKey stockKey(df::item* i) {return {i->getType(),i->getSubtype(),i->getMaterial(),i->getMaterialIndex()};}
StockKey stockKey(const Phase8CommandPayload& p) {return {p.item_type,p.item_subtype,p.mat_type,p.mat_index};}
bool kitchenFood(IT it) {
    return it==IT::MEAT || it==IT::FISH || it==IT::EGG || it==IT::DRINK || it==IT::CHEESE || it==IT::POWDER_MISC || it==IT::LIQUID_MISC || it==IT::PLANT_GROWTH || it==IT::GLOB;
}
bool edible(int mt,int mi) {
    MaterialInfo material(mt,mi);
    return material.isValid() && material.material->flags.is_set(df::material_flags::EDIBLE_COOKED);
}
bool kitchenPlantGrowth(int16_t st,int16_t mt,int32_t mi) {
    MaterialInfo mat(mt,mi);
    if(!mat.isValid() || !mat.plant || st<0 || static_cast<size_t>(st)>=mat.plant->growths.size()) return false;
    auto growth=mat.plant->growths[st];
    return growth && growth->mat_type==mt && growth->mat_index==mi;
}
bool kitchenItemCookable(IT it,int16_t st,int16_t mt,int32_t mi) {
    auto organic=[&](df::organic_mat_category category) {
        const auto& types=world->raws.mat_table.organic_types[category];
        const auto& indexes=world->raws.mat_table.organic_indexes[category];
        for(size_t i=0;i<std::min(types.size(),indexes.size());++i) if(types[i]==mt && indexes[i]==mi) return true;
        return false;
    };
    if(it==IT::FISH) {
        auto raw=df::creature_raw::find(mt);
        if(st!=-1 || !raw || mi<0 || static_cast<size_t>(mi)>=raw->caste.size()) return false;
        if(organic(df::organic_mat_category::Fish)) return true;
        for(auto mat:raw->material) if(mat && mat->flags.is_set(df::material_flags::EDIBLE_COOKED)) return true;
        return false;
    }
    if(it==IT::EGG) {
        auto caste=Units::getCasteRaw(mt,mi);
        if(st!=-1 || !caste) return false;
        if(organic(df::organic_mat_category::Eggs)) return true;
        const auto& extracts=caste->extracts;
        for(size_t i=0;i<std::min(extracts.egg_material_mattype.size(),extracts.egg_material_matindex.size());++i)
            if(edible(extracts.egg_material_mattype[i],extracts.egg_material_matindex[i])) return true;
        return false;
    }
    if(it==IT::PLANT_GROWTH) return kitchenPlantGrowth(st,mt,mi) && edible(mt,mi);
    return kitchenFood(it) && st==-1 && edible(mt,mi);
}
bool hasDrinkReactionProduct(int mt,int mi) {
    MaterialInfo mat(mt,mi);
    if(!mat.isValid() || !mat.material) return false;
    for(auto id:mat.material->reaction_product.id) if(id && *id=="DRINK_MAT") return true;
    return false;
}
bool cropHabitat(df::plant_raw* raw,const std::set<df::biome_type>& biomes) {
    if(!raw || !raw->flags.is_set(df::plant_raw_flags::SEED) || raw->flags.is_set(df::plant_raw_flags::TREE) || raw->material_defs.type[df::plant_material_def::seed]<0) return false;
    static const std::map<df::plant_raw_flags, df::biome_type> biomeFlagMap = {
        { df::plant_raw_flags::BIOME_MOUNTAIN, df::biome_type::MOUNTAIN },
        { df::plant_raw_flags::BIOME_GLACIER, df::biome_type::GLACIER },
        { df::plant_raw_flags::BIOME_TUNDRA, df::biome_type::TUNDRA },
        { df::plant_raw_flags::BIOME_SWAMP_TEMPERATE_FRESHWATER, df::biome_type::SWAMP_TEMPERATE_FRESHWATER },
        { df::plant_raw_flags::BIOME_SWAMP_TEMPERATE_SALTWATER, df::biome_type::SWAMP_TEMPERATE_SALTWATER },
        { df::plant_raw_flags::BIOME_MARSH_TEMPERATE_FRESHWATER, df::biome_type::MARSH_TEMPERATE_FRESHWATER },
        { df::plant_raw_flags::BIOME_MARSH_TEMPERATE_SALTWATER, df::biome_type::MARSH_TEMPERATE_SALTWATER },
        { df::plant_raw_flags::BIOME_SWAMP_TROPICAL_FRESHWATER, df::biome_type::SWAMP_TROPICAL_FRESHWATER },
        { df::plant_raw_flags::BIOME_SWAMP_TROPICAL_SALTWATER, df::biome_type::SWAMP_TROPICAL_SALTWATER },
        { df::plant_raw_flags::BIOME_SWAMP_MANGROVE, df::biome_type::SWAMP_MANGROVE },
        { df::plant_raw_flags::BIOME_MARSH_TROPICAL_FRESHWATER, df::biome_type::MARSH_TROPICAL_FRESHWATER },
        { df::plant_raw_flags::BIOME_MARSH_TROPICAL_SALTWATER, df::biome_type::MARSH_TROPICAL_SALTWATER },
        { df::plant_raw_flags::BIOME_FOREST_TAIGA, df::biome_type::FOREST_TAIGA },
        { df::plant_raw_flags::BIOME_FOREST_TEMPERATE_CONIFER, df::biome_type::FOREST_TEMPERATE_CONIFER },
        { df::plant_raw_flags::BIOME_FOREST_TEMPERATE_BROADLEAF, df::biome_type::FOREST_TEMPERATE_BROADLEAF },
        { df::plant_raw_flags::BIOME_FOREST_TROPICAL_CONIFER, df::biome_type::FOREST_TROPICAL_CONIFER },
        { df::plant_raw_flags::BIOME_FOREST_TROPICAL_DRY_BROADLEAF, df::biome_type::FOREST_TROPICAL_DRY_BROADLEAF },
        { df::plant_raw_flags::BIOME_FOREST_TROPICAL_MOIST_BROADLEAF, df::biome_type::FOREST_TROPICAL_MOIST_BROADLEAF },
        { df::plant_raw_flags::BIOME_GRASSLAND_TEMPERATE, df::biome_type::GRASSLAND_TEMPERATE },
        { df::plant_raw_flags::BIOME_SAVANNA_TEMPERATE, df::biome_type::SAVANNA_TEMPERATE },
        { df::plant_raw_flags::BIOME_SHRUBLAND_TEMPERATE, df::biome_type::SHRUBLAND_TEMPERATE },
        { df::plant_raw_flags::BIOME_GRASSLAND_TROPICAL, df::biome_type::GRASSLAND_TROPICAL },
        { df::plant_raw_flags::BIOME_SAVANNA_TROPICAL, df::biome_type::SAVANNA_TROPICAL },
        { df::plant_raw_flags::BIOME_SHRUBLAND_TROPICAL, df::biome_type::SHRUBLAND_TROPICAL },
        { df::plant_raw_flags::BIOME_DESERT_BADLAND, df::biome_type::DESERT_BADLAND },
        { df::plant_raw_flags::BIOME_DESERT_ROCK, df::biome_type::DESERT_ROCK },
        { df::plant_raw_flags::BIOME_DESERT_SAND, df::biome_type::DESERT_SAND },
        { df::plant_raw_flags::BIOME_OCEAN_TROPICAL, df::biome_type::OCEAN_TROPICAL },
        { df::plant_raw_flags::BIOME_OCEAN_TEMPERATE, df::biome_type::OCEAN_TEMPERATE },
        { df::plant_raw_flags::BIOME_OCEAN_ARCTIC, df::biome_type::OCEAN_ARCTIC },
        { df::plant_raw_flags::BIOME_POOL_TEMPERATE_FRESHWATER, df::biome_type::POOL_TEMPERATE_FRESHWATER },
        { df::plant_raw_flags::BIOME_POOL_TEMPERATE_BRACKISHWATER, df::biome_type::POOL_TEMPERATE_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_POOL_TEMPERATE_SALTWATER, df::biome_type::POOL_TEMPERATE_SALTWATER },
        { df::plant_raw_flags::BIOME_POOL_TROPICAL_FRESHWATER, df::biome_type::POOL_TROPICAL_FRESHWATER },
        { df::plant_raw_flags::BIOME_POOL_TROPICAL_BRACKISHWATER, df::biome_type::POOL_TROPICAL_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_POOL_TROPICAL_SALTWATER, df::biome_type::POOL_TROPICAL_SALTWATER },
        { df::plant_raw_flags::BIOME_LAKE_TEMPERATE_FRESHWATER, df::biome_type::LAKE_TEMPERATE_FRESHWATER },
        { df::plant_raw_flags::BIOME_LAKE_TEMPERATE_BRACKISHWATER, df::biome_type::LAKE_TEMPERATE_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_LAKE_TEMPERATE_SALTWATER, df::biome_type::LAKE_TEMPERATE_SALTWATER },
        { df::plant_raw_flags::BIOME_LAKE_TROPICAL_FRESHWATER, df::biome_type::LAKE_TROPICAL_FRESHWATER },
        { df::plant_raw_flags::BIOME_LAKE_TROPICAL_BRACKISHWATER, df::biome_type::LAKE_TROPICAL_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_LAKE_TROPICAL_SALTWATER, df::biome_type::LAKE_TROPICAL_SALTWATER },
        { df::plant_raw_flags::BIOME_RIVER_TEMPERATE_FRESHWATER, df::biome_type::RIVER_TEMPERATE_FRESHWATER },
        { df::plant_raw_flags::BIOME_RIVER_TEMPERATE_BRACKISHWATER, df::biome_type::RIVER_TEMPERATE_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_RIVER_TEMPERATE_SALTWATER, df::biome_type::RIVER_TEMPERATE_SALTWATER },
        { df::plant_raw_flags::BIOME_RIVER_TROPICAL_FRESHWATER, df::biome_type::RIVER_TROPICAL_FRESHWATER },
        { df::plant_raw_flags::BIOME_RIVER_TROPICAL_BRACKISHWATER, df::biome_type::RIVER_TROPICAL_BRACKISHWATER },
        { df::plant_raw_flags::BIOME_RIVER_TROPICAL_SALTWATER, df::biome_type::RIVER_TROPICAL_SALTWATER },
        { df::plant_raw_flags::BIOME_SUBTERRANEAN_WATER, df::biome_type::SUBTERRANEAN_WATER },
        { df::plant_raw_flags::BIOME_SUBTERRANEAN_CHASM, df::biome_type::SUBTERRANEAN_CHASM },
        { df::plant_raw_flags::BIOME_SUBTERRANEAN_LAVA, df::biome_type::SUBTERRANEAN_LAVA }
    };
    for(const auto& [flag,biome]:biomeFlagMap) if(biomes.contains(biome) && raw->flags.is_set(flag)) return true;
    return false;
}
std::vector<FarmCropOption> farmCrops(df::building_farmplotst* farm) {
    std::set<df::biome_type> biomes;
    for(int y=farm->y1;y<=farm->y2;++y) for(int x=farm->x1;x<=farm->x2;++x) if(Buildings::containsTile(farm,df::coord2d(x,y))) {
        auto des=Maps::getTileDesignation(df::coord(x,y,farm->z));
        if(!des) continue;
        if(des->bits.subterranean) {
            biomes.insert(df::biome_type::SUBTERRANEAN_WATER);
            biomes.insert(df::biome_type::SUBTERRANEAN_CHASM);
            biomes.insert(df::biome_type::SUBTERRANEAN_LAVA);
        } else {
            auto region=Maps::getTileBiomeRgn(df::coord(x,y,farm->z));
            if(Maps::getRegionBiome(region)) biomes.insert(Maps::getBiomeType(region.x,region.y));
        }
    }
    std::vector<FarmCropOption> result;
    if(biomes.empty()) return result;
    for(size_t id=0;id<world->raws.plants.all.size();++id) {
        auto raw=world->raws.plants.all[id]; if(!cropHabitat(raw,biomes)) continue;
        FarmCropOption r; r.plant_id=id; r.plant_code=raw->id; r.raw_name=DF2UTF(raw->name); r.display_name=r.raw_name;
        for(int season=0;season<4;++season) r.season_allowed[season]=raw->flags.is_set(static_cast<df::plant_raw_flags>(season));
        for(auto seed:world->items.other.SEEDS) if(stockItem(seed) && !seed->flags.bits.forbid && !seed->flags.bits.in_job && !seed->flags.bits.dump && seed->getMaterial()==raw->material_defs.type[df::plant_material_def::seed] && seed->getMaterialIndex()==raw->material_defs.idx[df::plant_material_def::seed]) r.available_seeds+=seed->getStackSize();
        result.push_back(std::move(r));
    }
    return result;
}
void detachJobWorkerOnSuspend(df::job* job) {
    if(!Job::getWorker(job) || Job::removeWorker(job,0)) job->flags.bits.working=false;
}
bool buildingCommand(CommandType type,const Phase8CommandPayload& p,MapSelectionState& selection,color_ostream& out) {
    auto b=df::building::find(p.building_id);
    if(!b || b->flags.bits.almost_deleted) return fail(out,"building no longer exists");
    switch(type) {
    case CommandType::SetBuildingSuspended: {
        size_t suspendable=0;
        for(auto job:b->jobs) if(job && !job->flags.bits.special) {
            ++suspendable;
            job->flags.bits.suspend=p.enable_flag;
            if(p.enable_flag) detachJobWorkerOnSuspend(job);
        }
        if(!suspendable) return fail(out,"building has no suspendable non-special jobs");
        Job::checkBuildingsNow(); return true;
    }
    case CommandType::DeconstructBuilding: {
        const int id=b->id;
        if(Buildings::markedForRemoval(b)) return fail(out,"building is already marked for removal");
        if(!(b->isActual() && b->getBuildStage()>0)) {
            unlinkStockpiles(b);
            if(auto zone=virtual_cast<df::building_civzonest>(b)) detach(zone);
        }
        Buildings::deconstruct(b);
        if(!df::building::find(id) && selection.selected_building_id==id) selection.selected_building_id=-1;
        Job::checkBuildingsNow(); return true;
    }
    case CommandType::SetRoomOwner: {
        auto zone=virtual_cast<df::building_civzonest>(b); auto u=df::unit::find(p.unit_id);
        if(!ownsRoom(zone) || (p.unit_id>=0 && !citizen(u))) return fail(out,"room owner requires an adult fortress citizen and an ownable zone");
        if(!Buildings::setOwner(zone,u)) return fail(out,"engine rejected room owner");
        return true;
    }
    case CommandType::SetFarmPlotConfig: {
        auto farm=virtual_cast<df::building_farmplotst>(b);
        if(!farm) return fail(out,"building is not a farm plot");
        auto options=farmCrops(farm);
        for(int season=0;season<4;++season) {
            int plant=p.season_plant_ids[season]; if(plant==-1) continue;
            auto it=std::find_if(options.begin(),options.end(),[&](const auto& c) {return c.plant_id==plant && c.season_allowed[season];});
            if(it==options.end()) return fail(out,"crop cannot grow in this farm habitat and season");
        }
        farm->plant_id=p.season_plant_ids; farm->farm_flags.bits.seasonal_fertilize=p.seasonal_fertilize; Job::checkBuildingsNow(); return true;
    }
    default: break;
    }
    if(!complete(b) || !workshopLinks(b)) return fail(out,"operation requires a completed workshop or furnace");
    if(type==CommandType::AddWorkshopJob) return addWorkshopJob(b,p.recipe_id,out);
    if(type==CommandType::SetWorkshopProfile) {
        auto profile=b->getWorkshopProfile();
        if(!profile) return fail(out,"workshop has no worker profile");
        const int min=std::clamp(p.min_skill_level,0,15), max=p.max_skill_level==3000?3000:std::clamp(p.max_skill_level,0,15);
        if(min>max) return fail(out,"minimum skill level exceeds maximum");
        for(int id:p.worker_unit_ids) if(!citizen(df::unit::find(id))) return fail(out,"selected workshop worker is no longer an active fortress citizen");
        profile->min_level=min; profile->max_level=max; profile->max_general_orders=std::clamp(p.max_general_orders,0,10);
        profile->flags.bits.block_general_orders=p.block_general_orders; profile->permitted_workers.clear();
        for(int id:p.worker_unit_ids) member(profile->permitted_workers,id,true);
        Job::checkBuildingsNow(); return true;
    }
    auto it=std::find_if(b->jobs.begin(),b->jobs.end(),[&](df::job* j) {return j && j->id==p.job_id && j->job_type!=JT::DestroyBuilding;});
    if(it==b->jobs.end()) return fail(out,"workshop job no longer exists");
    auto job=*it;
    if(job->flags.bits.special) return fail(out,"special or strange mood workshop jobs cannot be modified or cancelled");
    switch(type) {
    case CommandType::RemoveWorkshopJob:
        if(!Job::removeJob(job)) return fail(out,"engine rejected job removal");
        break;
    case CommandType::ReorderWorkshopJob: {
        auto jobs=b->jobs; eraseValue(jobs,job);
        int index=0; auto dest=jobs.begin();
        for(;dest!=jobs.end();++dest) if(*dest && (*dest)->job_type!=JT::DestroyBuilding && index++>=std::max(0,p.target_index)) break;
        jobs.insert(dest,job); b->jobs=std::move(jobs); break;
    }
    case CommandType::SetWorkshopJobRepeat: job->flags.bits.repeat=p.enable_flag; break;
    case CommandType::SetWorkshopJobSuspended:
        job->flags.bits.suspend=p.enable_flag;
        if(p.enable_flag) detachJobWorkerOnSuspend(job);
        break;
    default: return fail(out,"unsupported workshop operation");
    }
    Job::checkBuildingsNow(); return true;
}
bool stocksCommand(CommandType type,const Phase8CommandPayload& p,color_ostream& out) {
    if(type==CommandType::SetEconomicStone) {
        if(p.mat_index<0 || p.mat_index>=static_cast<int>(plotinfo->economic_stone.size()) || p.mat_index>=static_cast<int>(world->raws.inorganics.all.size())) return fail(out,"invalid economic stone material");
        auto raw=world->raws.inorganics.all[p.mat_index];
        if(raw->economic_uses.empty() && !raw->isOre() && !flux(raw)) return fail(out,"material is not an economic stone");
        plotinfo->economic_stone[p.mat_index]=p.enable_flag?1:0; Job::checkDesignationsNow(); return true;
    }
    if(type==CommandType::SetKitchenPermission) {
        df::kitchen_exc_type exc; exc.bits.Brew=p.kitchen_toggle_brew; exc.bits.Cook=!p.kitchen_toggle_brew;
        IT it=static_cast<IT>(p.item_type); int16_t st=p.item_subtype,mt=p.mat_type; int32_t mi=p.mat_index;
        if(p.is_plant_seed_group) {
            if(p.plant_id<0 || p.plant_id>=static_cast<int>(world->raws.plants.all.size())) return fail(out,"invalid kitchen plant");
            auto raw=world->raws.plants.all[p.plant_id];
            const bool seed=p.kitchen_toggle_seeds && !p.kitchen_toggle_brew;
            const auto def=seed?df::plant_material_def::seed:df::plant_material_def::basic_mat;
            it=seed?IT::SEEDS:IT::PLANT; st=-1; mt=raw->material_defs.type[def]; mi=raw->material_defs.idx[def];
            if(p.kitchen_toggle_brew && !hasDrinkReactionProduct(mt,mi)) return fail(out,"plant cannot be brewed");
            if(!p.kitchen_toggle_brew && !edible(mt,mi)) return fail(out,"plant material cannot be cooked");
        } else if(p.kitchen_toggle_brew) {
            if(it!=IT::PLANT_GROWTH || !kitchenPlantGrowth(st,mt,mi) || !hasDrinkReactionProduct(mt,mi)) return fail(out,"invalid brewing ingredient");
        } else if(p.kitchen_toggle_seeds || !kitchenFood(it) || !kitchenItemCookable(it,st,mt,mi)) return fail(out,"invalid kitchen ingredient");
        if(p.enable_flag) Kitchen::removeExclusion(exc,it,st,mt,mi); else Kitchen::addExclusion(exc,it,st,mt,mi);
        return true;
    }
    if(p.stock_action>StockBatchAction::Unmelt) return fail(out,"invalid stock action");
    bool changed=false; int melt_rejected=0;
    for(auto item:world->items.all) if(stockItem(item) && stockKey(item)==stockKey(p)) {
        switch(p.stock_action) {
        case StockBatchAction::Forbid: item->flags.bits.forbid=true; break;
        case StockBatchAction::Reclaim: item->flags.bits.forbid=false; break;
        case StockBatchAction::Dump: item->flags.bits.dump=true; break;
        case StockBatchAction::Undump: item->flags.bits.dump=false; break;
        case StockBatchAction::Melt:
            if(!Items::canMelt(item)) { ++melt_rejected; continue; }
            if(!Items::markForMelting(item) && !item->flags.bits.melt) { ++melt_rejected; continue; }
            // Repair missing/duplicate index entries even for an already designated item.
            member(world->items.other.ANY_MELT_DESIGNATED,item,true);
            break;
        case StockBatchAction::Unmelt: Items::cancelMelting(item); eraseValue(world->items.other.ANY_MELT_DESIGNATED,item); break;
        }
        changed=true;
    }
    if(melt_rejected) out.printerr("chronicle-ui: {} stock items cannot be melted.\n",melt_rejected);
    if(changed) Job::checkDesignationsNow();
    return changed;
}
AssignableCitizenBrief citizenBrief(df::unit* u,const LiveZones& live_zones) {
    AssignableCitizenBrief r; r.unit_id=u->id; r.display_name=name(u); r.raw_profession=DF2UTF(Units::getProfessionName(u));
    r.is_adult=live(u) && Units::isCitizen(u) && Units::isAdult(u);
    r.can_assign_burrow=live(u) && Units::isCitizen(u);
    if(r.display_name.empty()) r.display_name="#"+std::to_string(u->id);
    for(auto room:u->owned_buildings) if(live_zones.contains(room)) {
        r.has_bedroom|=room->type==CT::Bedroom; r.has_office|=room->type==CT::Office; r.has_tomb|=room->type==CT::Tomb;
    }
    return r;
}
std::shared_ptr<Phase8ZonesBurrowsSnapshot> collectZones() {
    auto s=std::make_shared<Phase8ZonesBurrowsSnapshot>();
    const auto live_zones=liveZones();
    for(auto b:world->buildings.all) if(b && !b->flags.bits.almost_deleted) {
        if(auto sp=virtual_cast<df::building_stockpilest>(b)) {
            StockpileDetailEntry r; r.building_id=b->id; r.stockpile_number=sp->stockpile_number;
            r.display_name=name(b); r.custom_name=DF2UTF(b->name); r.z=b->z; r.center_x=b->centerx; r.center_y=b->centery;
            auto cells=tiles(b); r.total_tiles=cells.size();
            for(auto [x,y]:cells) if(auto occ=Maps::getTileOccupancy(df::coord(x,y,b->z)); occ && occ->bits.item) ++r.occupied_tiles;
            r.category_mask=sp->settings.flags.whole&kStockpileCatAllMask;
            r.allow_organic=sp->settings.misc.allow_organic; r.allow_inorganic=sp->settings.misc.allow_inorganic;
            std::tie(r.core_quality_mask,r.total_quality_mask)=pileQuality(sp->settings);
            r.max_barrels=sp->storage.max_barrels; r.max_bins=sp->storage.max_bins; r.max_wheelbarrows=sp->storage.max_wheelbarrows;
            for(auto type:sp->storage.container_type) { if(type==IT::BARREL || type==IT::TOOL) ++r.assigned_barrels; if(type==IT::BIN) ++r.assigned_bins; }
            // The storage vector includes heavy object hauling tools as well as pots.
            for(int id:sp->storage.container_item_id) if(auto item=df::item::find(id); item && item->getType()==IT::TOOL) {
                auto def=Items::getSubtypeDef(IT::TOOL,item->getSubtype());
                auto tool=virtual_cast<df::itemdef_toolst>(def);
                if(tool && std::find(tool->tool_use.begin(),tool->tool_use.end(),df::tool_uses::HEAVY_OBJECT_HAULING)!=tool->tool_use.end()) { ++r.assigned_wheelbarrows; --r.assigned_barrels; }
            }
            r.use_links_only=sp->stockpile_flag.bits.use_links_only;
            auto links=[&](const auto& values,StockpileLinkMode mode) { for(auto target:values) if(target && df::building::find(target->id)==target) r.links.push_back({target->id,name(target),mode,target->centerx,target->centery,target->z}); };
            links(sp->links.give_to_pile,StockpileLinkMode::GiveToPile); links(sp->links.take_from_pile,StockpileLinkMode::TakeFromPile);
            links(sp->links.give_to_workshop,StockpileLinkMode::GiveToWorkshop); links(sp->links.take_from_workshop,StockpileLinkMode::TakeFromWorkshop);
            s->stockpiles.push_back(std::move(r));
        }
        if(workshopLinks(b) && complete(b)) {
            std::string key=b->getType()==BT::Workshop?ENUM_KEY_STR(workshop_type,static_cast<df::workshop_type>(b->getSubtype())):ENUM_KEY_STR(furnace_type,static_cast<df::furnace_type>(b->getSubtype()));
            s->linkable_workshops.push_back({b->id,name(b),key,b->centerx,b->centery,b->z});
        }
        if(auto z=virtual_cast<df::building_civzonest>(b)) {
            CivzoneDetailEntry r; r.building_id=b->id; r.zone_num=z->zone_num; r.raw_civzone_type=z->type;
            r.zone_type_key=ENUM_KEY_STR(civzone_type,z->type); r.display_name=name(b); r.custom_name=DF2UTF(b->name);
            r.active=z->spec_sub_flag.bits.active; r.z=b->z; r.center_x=b->centerx; r.center_y=b->centery; r.total_tiles=tiles(b).size();
            r.accepts_owner=ownsRoom(z); r.owner_unit_id=z->assigned_unit_id; r.owner_name=name(df::unit::find(z->assigned_unit_id));
            for(auto furniture:z->contained_buildings) if(complete(furniture)) {
                ++r.room_furniture_count;
                switch(furniture->getType()) {
                case BT::Bed: ++r.hospital_beds; break;
                case BT::Table: ++r.hospital_tables; break;
                case BT::TractionBench: ++r.hospital_traction_benches; break;
                case BT::Box: ++r.hospital_containers; break;
                default: break;
                }
            }
            if(z->type==CT::Tomb) { r.tomb_allow_citizens=!z->zone_settings.tomb.flags.bits.no_citizens; r.tomb_allow_pets=!z->zone_settings.tomb.flags.bits.no_pets; }
            if(z->type==CT::Pond) r.pond_keep_filled=z->zone_settings.pond.flag.bits.keep_filled;
            if(z->type==CT::PlantGathering) { r.gather_trees=z->zone_settings.gather.flags.bits.pick_trees; r.gather_shrubs=z->zone_settings.gather.flags.bits.pick_shrubs; r.gather_fallen=z->zone_settings.gather.flags.bits.gather_fallen; }
            r.assigned_unit_ids=z->assigned_units;
            for(auto room:z->squad_room_info) if(room) if(auto squad=df::squad::find(room->squad_id)) {
                const auto flags=room->mode.bits;
                r.barracks_squads.push_back({squad->id,DF2UTF(Translation::translateName(&squad->name,true)),bool(flags.sleep),bool(flags.train),bool(flags.indiv_eq),bool(flags.squad_eq)});
            }
            if(auto loc=location(z)) {
                r.location_id=loc->id; r.location_kind=locationKind(loc); r.location_name=locationName(loc);
                r.location_detail=locationDetail(loc);
                if(auto h=virtual_cast<df::abstract_building_hospitalst>(loc)) {
                    auto& c=h->contents;
                    for(auto occupation:h->occupations) {
                        if(!occupation || !live(df::unit::find(occupation->unit_id))) continue;
                        switch(occupation->type) {
                        case df::occupation_type::DOCTOR: r.hospital_medical_roles|=0x7u; break;
                        case df::occupation_type::DIAGNOSTICIAN: r.hospital_medical_roles|=0x1u; break;
                        case df::occupation_type::SURGEON: r.hospital_medical_roles|=0x2u; break;
                        case df::occupation_type::BONE_DOCTOR: r.hospital_medical_roles|=0x4u; break;
                        default: break;
                        }
                    }
                    r.hospital_beds=r.hospital_tables=r.hospital_traction_benches=r.hospital_containers=0;
                    std::unordered_set<int32_t> counted;
                    for(int zone_id:c.building_ids) {
                        auto zone=virtual_cast<df::building_civzonest>(df::building::find(zone_id));
                        if(!live_zones.contains(zone)) continue;
                        for(auto furniture:zone->contained_buildings) if(complete(furniture) && counted.insert(furniture->id).second) {
                            switch(furniture->getType()) {
                            case BT::Bed: ++r.hospital_beds; break;
                            case BT::Table: ++r.hospital_tables; break;
                            case BT::TractionBench: ++r.hospital_traction_benches; break;
                            case BT::Box: ++r.hospital_containers; break;
                            default: break;
                            }
                        }
                    }
                    r.desired_splints=c.desired_splints; r.desired_thread_spools=c.desired_thread/15000; r.desired_cloth_bolts=c.desired_cloth/10000;
                    r.desired_crutches=c.desired_crutches; r.desired_powder_bags=c.desired_powder/150; r.desired_buckets=c.desired_buckets; r.desired_soap_bars=c.desired_soap/150;
                    r.count_splints=c.count_splints; r.count_thread_raw=c.count_thread; r.count_cloth_raw=c.count_cloth; r.count_crutches=c.count_crutches;
                    r.count_powder_raw=c.count_powder; r.count_buckets=c.count_buckets; r.count_soap_raw=c.count_soap;
                }
            }
            s->zones.push_back(std::move(r));
        }
    }
    if(auto site=currentSite()) for(auto loc:site->buildings) if(loc && !loc->flags.is_set(df::abstract_building_flags::DOES_NOT_EXIST) && locationKind(loc)!=LocationKind::None) {
        SiteLocationOption r; r.location_id=loc->id; r.kind=locationKind(loc); r.display_name=locationName(loc); r.detail=locationDetail(loc);
        if(auto contents=loc->getContents()) r.attached_zone_count=contents->building_ids.size();
        s->locations.push_back(std::move(r));
    }
    std::set<int> deities;
    std::unordered_set<int32_t> citizen_ids;
    for(auto u:world->units.active) if(live(u)) {
        if(Units::isCitizen(u)) {
            s->citizens.push_back(citizenBrief(u,live_zones));
            citizen_ids.insert(u->id);
        }
        if(Units::isCitizen(u)) if(auto hf=df::historical_figure::find(u->hist_figure_id)) for(auto link:hf->histfig_links) if(link && link->getType()==df::histfig_hf_link_type::DEITY) deities.insert(link->target_hf);
    }
    for(auto b:plotinfo->burrows.list) if(b) for(int uid:b->units) if(citizen_ids.insert(uid).second) {
        if(auto u=df::unit::find(uid)) s->citizens.push_back(citizenBrief(u,live_zones));
        else s->citizens.push_back({uid,"#"+std::to_string(uid),"UNKNOWN",false,false,false,false,false});
    }
    const auto caged_unit_ids=cagedPitUnits();
    std::map<int32_t,int32_t> assigned_zones;
    for(auto z:live_zones) if(z->type==CT::Pen || z->type==CT::Pond)
        for(int uid:z->assigned_units) assigned_zones.try_emplace(uid,z->id);
    std::set<int32_t> animal_ids(caged_unit_ids.begin(),caged_unit_ids.end());
    for(auto u:world->units.active) if(tameAnimal(u)) animal_ids.insert(u->id);
    for(auto [uid,zone_id]:assigned_zones) animal_ids.insert(uid);
    for(int uid:animal_ids) if(auto u=df::unit::find(uid)) {
        ZoneAssignableAnimal r; r.unit_id=u->id; r.display_name=name(u); r.race_name=DF2UTF(Units::getRaceName(u)); r.is_male=u->sex==df::pronoun_type::he;
        r.is_adult=Units::isAdult(u); r.is_pet=Units::isPet(u); r.is_caged=u->flags1.bits.caged || caged_unit_ids.contains(u->id);
        r.is_tame=tameAnimal(u);
        r.can_assign_pond=r.is_tame || caged_unit_ids.contains(u->id);
        if(r.display_name.empty()) r.display_name="#"+std::to_string(uid);
        if(auto caste=Units::getCasteRaw(u)) r.is_grazer=caste->misc.grazer>0;
        if(auto it=assigned_zones.find(uid); it!=assigned_zones.end()) r.assigned_zone_id=it->second;
        for(auto ref:u->general_refs) if(auto zr=virtual_cast<df::general_ref_building_civzone_assignedst>(ref)) r.assigned_zone_id=zr->building_id;
        s->animals.push_back(std::move(r));
    } else {
        ZoneAssignableAnimal r; r.unit_id=uid; r.display_name="#"+std::to_string(uid); r.race_name="UNKNOWN";
        r.unit_missing=true; r.is_tame=false; r.can_assign_pond=false; r.assigned_zone_id=assigned_zones[uid];
        s->animals.push_back(std::move(r));
    }
    for(int id:deities) s->deities.push_back({id,false,hfName(id)});
    for(auto entity:world->entities.all) if(entity && entity->type==df::historical_entity_type::Religion) s->deities.push_back({entity->id,true,DF2UTF(Translation::translateName(&entity->name,true))});
    for(int i=0;i<=df::enum_traits<df::profession>::last_item_value;++i) {
        auto prof=static_cast<df::profession>(i); const auto key=ENUM_KEY_STR(profession,prof);
        s->guild_professions.push_back({i,key,safeCaption(ENUM_ATTR(profession,caption,prof),key)});
    }
    for(auto b:plotinfo->burrows.list) if(b) {
        BurrowDetailEntry r; r.burrow_id=b->id; r.display_name=DF2UTF(Burrows::getName(b)); r.raw_name=DF2UTF(b->name);
        r.limit_workshops=b->flags.bits.limit_workshops; r.paused=b->flags.bits.suspended; r.assigned_unit_ids=b->units;
        if(!r.paused && !b->units.empty()) ++s->active_emergency_burrow_count;
        std::vector<df::map_block*> blocks; Burrows::listBlocks(&blocks,b); std::map<int,std::map<int,std::set<int>>> layers;
        for(auto block:blocks) if(block) for(int y=0;y<16;++y) for(int x=0;x<16;++x) if(Burrows::isAssignedBlockTile(b,block,df::coord2d(x,y))) layers[block->map_pos.z][block->map_pos.y+y].insert(block->map_pos.x+x);
        int64_t cx=0,cy=0,cz=0;
        for(auto& [z,rows]:layers) {
            BurrowZLayerSpans layer; layer.z=z;
            for(auto& [y,xs]:rows) for(auto it=xs.begin();it!=xs.end();) {
                int x1=*it,x2=x1; ++it;
                while(it!=xs.end() && *it==x2+1) x2=*it++;
                layer.spans.push_back({y,x1,x2}); const int count=x2-x1+1;
                r.total_tiles+=count; cx+=(int64_t{x1}+x2)*count/2; cy+=int64_t{y}*count; cz+=int64_t{z}*count;
            }
            r.z_layers.push_back(std::move(layer));
        }
        if(r.total_tiles) { r.center_x=cx/r.total_tiles; r.center_y=cy/r.total_tiles; r.center_z=cz/r.total_tiles; }
        s->burrows.push_back(std::move(r));
    }
    return s;
}
std::string bodyPart(df::unit* u,int id) {
    auto plan=u->body.body_plan;
    if(!plan || id<0 || id>=static_cast<int>(plan->body_parts.size())) return {};
    auto part=plan->body_parts[id];
    return part->name_singular.empty()?part->token:DF2UTF(*part->name_singular.front());
}
std::shared_ptr<Phase8UnitInspectorSnapshot> collectUnit(int id) {
    const auto live_zones=liveZones();
    auto s=std::make_shared<Phase8UnitInspectorSnapshot>(); s->unit_id=id;
    auto u=df::unit::find(id); if(!u) return s;
    s->valid=true; s->display_name=name(u); auto visible=Units::getVisibleName(u); s->nickname=DF2UTF((visible?visible:&u->name)->nickname);
    s->race_name=DF2UTF(Units::getRaceName(u)); if(auto caste=Units::getCasteRaw(u)) s->caste_key=caste->caste_id;
    s->sex=static_cast<int8_t>(u->sex); s->age_years=static_cast<int>(Units::getAge(u)); s->raw_profession=DF2UTF(Units::getProfessionName(u));
    if(u->job.current_job) s->current_job=DF2UTF(Job::getName(u->job.current_job)); else s->current_job="Idle";
    auto pos=Units::getPosition(u); s->x=pos.x; s->y=pos.y; s->z=pos.z;
    s->is_citizen=Units::isCitizen(u); s->is_resident=Units::isResident(u); s->is_visitor=Units::isVisitor(u);
    s->is_animal=Units::isAnimal(u); s->is_tame=Units::isTame(u); s->is_pet=Units::isPet(u);
    s->cannot_expel_reason=expelReason(u); s->can_expel=s->cannot_expel_reason.empty();
    s->can_slaughter=canSlaughter(u); s->marked_for_slaughter=u->flags2.bits.slaughter;
    s->is_geldable=canGeld(u); s->is_gelded=Units::isGelded(u); s->marked_for_gelding=u->flags3.bits.marked_for_gelding;
    if(auto soul=u->status.current_soul) {
        auto& p=soul->personality; s->stress=p.stress; s->longterm_stress=p.longterm_stress;
        s->stress_tier=p.stress>=50000?3:(p.stress>=10000?2:(p.stress<-10000?0:1));
        s->current_focus=p.current_focus; s->undistracted_focus=p.undistracted_focus;
        for(auto e:p.emotions) if(e) {
            const auto key=ENUM_KEY_STR(unit_thought_type,e->thought);
            auto caption=safeCaption(ENUM_ATTR(unit_thought_type,caption,e->thought),key);
            // Parameterized captions require event-specific context. Show the
            // authoritative event category instead of unresolved template tokens.
            if(caption.find('[')!=std::string::npos)
                caption=safeCaption(ENUM_ATTR(unit_thought_type,xml_caption,e->thought),key);
            s->emotions.push_back({ENUM_KEY_STR(emotion_type,e->type),std::move(caption),e->strength,e->severity,e->year,e->year_tick});
        }
        std::stable_sort(s->emotions.begin(),s->emotions.end(),[](const auto& a,const auto& b){return std::tie(a.year,a.year_tick)>std::tie(b.year,b.year_tick);});
        for(auto need:p.needs) if(need) s->unmet_needs.push_back({ENUM_KEY_STR(need_type,need->id),hfName(need->deity_id),need->focus_level,need->need_level});
        std::stable_sort(s->unmet_needs.begin(),s->unmet_needs.end(),[](const auto& a,const auto& b){return a.focus_level<b.focus_level;});
        for(size_t i=0;i<p.traits.size();++i) s->personality_facets.push_back(std::string(ENUM_KEY_STR(personality_facet_type,static_cast<df::personality_facet_type>(i)))+": "+std::to_string(p.traits[i]));
        for(auto pref:soul->preferences) if(pref) {
            std::string text=ENUM_KEY_STR(unitpref_type,pref->type);
            switch(pref->type) {
            case df::unitpref_type::LikeMaterial: { MaterialInfo mat(pref->mattype,pref->matindex); if(mat.isValid()) text+=" "+DF2UTF(mat.toString()); break; }
            case df::unitpref_type::LikeCreature: case df::unitpref_type::HateCreature: text+=" "+DF2UTF(Units::getRaceNameById(pref->creature_id)); break;
            case df::unitpref_type::LikePlant: case df::unitpref_type::LikeTree:
                if(pref->plant_id>=0 && pref->plant_id<static_cast<int>(world->raws.plants.all.size())) text+=" "+DF2UTF(world->raws.plants.all[pref->plant_id]->name);
                break;
            case df::unitpref_type::LikeFood: case df::unitpref_type::LikeItem: {
                if(df::enum_traits<IT>::is_valid(pref->item_type)) text+=" "+std::string(ENUM_KEY_STR(item_type,static_cast<IT>(pref->item_type)));
                MaterialInfo mat(pref->mattype,pref->matindex); if(mat.isValid()) text+=" "+DF2UTF(mat.toString()); break;
            }
            default: text+=" "+std::to_string(pref->item_type); break;
            }
            s->preferences.push_back(std::move(text));
        }
        for(auto skill:soul->skills) if(skill) s->skills.push_back({ENUM_KEY_STR(job_skill,skill->id),safeCaption(ENUM_ATTR(job_skill,caption,skill->id),ENUM_KEY_STR(job_skill,skill->id)),skill->rating,skill->experience});
        for(size_t i=0;i<soul->mental_attrs.size();++i) s->attributes.push_back({true,ENUM_KEY_STR(mental_attribute_type,static_cast<df::mental_attribute_type>(i)),soul->mental_attrs[i].value,soul->mental_attrs[i].max_value});
    }
    for(size_t i=0;i<u->body.physical_attrs.size();++i) s->attributes.push_back({false,ENUM_KEY_STR(physical_attribute_type,static_cast<df::physical_attribute_type>(i)),u->body.physical_attrs[i].value,u->body.physical_attrs[i].max_value});
    if(auto health=u->health) {
        const auto& f=health->flags.bits;
        s->needs_healthcare=f.needs_healthcare; s->needs_diagnosis=f.rq_diagnosis; s->needs_recovery=f.should_not_move;
        s->needs_immobilize=f.rq_immobilize; s->needs_dressing=f.rq_dressing; s->needs_suture=f.rq_suture; s->needs_crutch=f.rq_crutch;
        for(auto [needed,label]:{std::pair{bool(f.rq_diagnosis),"Diagnosis"},{bool(f.should_not_move),"Recovery"},{bool(f.rq_immobilize),"Immobilization"},{bool(f.rq_dressing),"Dressing"},{bool(f.rq_suture),"Suture"},{bool(f.rq_crutch),"Crutch"},{bool(f.rq_surgery),"Surgery"},{bool(f.rq_setting),"Bone setting"},{bool(f.rq_cleaning),"Cleaning"}}) if(needed) { if(!s->medical_summary.empty()) s->medical_summary+=", "; s->medical_summary+=label; }
    }
    for(auto wound:u->body.wounds) if(wound) {
        UnitWoundEntry r; r.wound_id=wound->id; r.pain=wound->pain; r.infected=wound->flags.bits.infection; r.sutured=wound->flags.bits.sutured;
        std::set<int> parts;
        for(auto part:wound->parts) if(part) {
            parts.insert(part->body_part_id); r.bleeding+=part->bleeding; r.pain+=part->pain;
            r.broken|=part->flags1.bits.broken || part->flags1.bits.compound_fracture; r.artery_torn|=part->flags1.bits.artery || part->flags1.bits.major_artery;
            if(part->body_part_id>=0 && part->body_part_id<static_cast<int>(u->body.components.body_part_status.size())) r.splinted|=u->body.components.body_part_status[part->body_part_id].bits.has_splint;
        }
        for(int part:parts) { if(!r.body_part_summary.empty()) r.body_part_summary+=", "; r.body_part_summary+=bodyPart(u,part); }
        s->wounds.push_back(std::move(r));
    }
    for(auto inv:u->inventory) if(inv && inv->item) s->inventory.push_back({inv->item->id,DF2UTF(Items::getDescription(inv->item,0,true)),ENUM_KEY_STR(inv_item_role_type,inv->mode),bodyPart(u,inv->body_part_id),inv->item->getQuality(),inv->item->getWear()});
    std::set<std::pair<std::string,int>> seen;
    auto relation=[&](const std::string& key,int hfid,int unitid,int strength) {
        if(hfid<0 && unitid<0) return;
        auto hf=df::historical_figure::find(hfid); if(hf && unitid<0) unitid=hf->unit_id;
        auto target=df::unit::find(unitid); if(target && hfid<0) hfid=target->hist_figure_id;
        if(!seen.emplace(key,hfid>=0?hfid:-(unitid+2)).second) return;
        UnitRelationEntry r; r.relation_key=key; r.target_hf_id=hfid; r.target_unit_id=unitid; r.strength=strength;
        r.target_name=target?name(target):hfName(hfid);
        if(target && live(target)) { auto p=Units::getPosition(target); r.x=p.x; r.y=p.y; r.z=p.z; }
        s->relations.push_back(std::move(r));
    };
    for(auto type:{df::unit_relationship_type::Spouse,df::unit_relationship_type::Mother,df::unit_relationship_type::Father,df::unit_relationship_type::PetOwner}) relation(ENUM_KEY_STR(unit_relationship_type,type),-1,u->relationship_ids[type],0);
    if(auto hf=df::historical_figure::find(u->hist_figure_id)) {
        for(auto link:hf->histfig_links) if(link) {
            std::string key;
            switch(link->getType()) {
            case df::histfig_hf_link_type::SPOUSE: key="Spouse"; break;
            case df::histfig_hf_link_type::MOTHER: key="Mother"; break;
            case df::histfig_hf_link_type::FATHER: key="Father"; break;
            case df::histfig_hf_link_type::CHILD: key="Child"; break;
            case df::histfig_hf_link_type::DEITY: key="Deity"; break;
            case df::histfig_hf_link_type::LOVER: key="Lover"; break;
            case df::histfig_hf_link_type::COMPANION: key="Friend"; break;
            case df::histfig_hf_link_type::PET_OWNER: key="PetOwner"; break;
            default: continue;
            }
            relation(key,link->target_hf,-1,link->link_strength);
        }
        if(hf->info && hf->info->relationships) for(auto rel:hf->info->relationships->hf_visual) if(rel) {
            if(rel->core.love>=50) relation("Friend",rel->histfig_id,-1,rel->core.love);
            else if(rel->core.love<=-50) relation("Grudge",rel->histfig_id,-1,-rel->core.love);
        }
    }
    for(auto room:u->owned_buildings) if(live_zones.contains(room)) s->owned_rooms.push_back({room->id,name(room),ENUM_KEY_STR(civzone_type,room->type),static_cast<int>(std::count_if(room->contained_buildings.begin(),room->contained_buildings.end(),complete)),room->centerx,room->centery,room->z});
    return s;
}
std::shared_ptr<Phase8BuildingInspectorSnapshot> collectBuilding(int id) {
    auto s=std::make_shared<Phase8BuildingInspectorSnapshot>(); s->building_id=id;
    auto b=df::building::find(id); if(!b || b->flags.bits.almost_deleted) return s;
    s->valid=true; s->display_name=name(b); s->raw_type_name=ENUM_KEY_STR(building_type,b->getType());
    s->x=b->centerx; s->y=b->centery; s->z=b->z; s->width=b->x2-b->x1+1; s->height=b->y2-b->y1+1;
    s->is_actual=b->isActual(); s->is_constructed=complete(b); s->can_deconstruct=true;
    s->is_workshop_or_furnace=workshopLinks(b)!=nullptr;
    if(auto profile=b->getWorkshopProfile()) { s->min_skill_level=profile->min_level; s->max_skill_level=profile->max_level; s->max_general_orders=profile->max_general_orders; s->block_general_orders=profile->flags.bits.block_general_orders; s->permitted_worker_ids=profile->permitted_workers; }
    int index=0;
    for(auto job:b->jobs) if(job) {
        s->is_suspended|=job->flags.bits.suspend; s->marked_for_removal|=job->job_type==JT::DestroyBuilding;
        if(job->job_type==JT::DestroyBuilding) continue;
        s->jobs.push_back({job->id,index++,DF2UTF(Job::getName(job)),ENUM_KEY_STR(job_type,job->job_type),bool(job->flags.bits.repeat),bool(job->flags.bits.suspend),name(Job::getWorker(job))});
    }
    for(auto& recipe:recipes(b)) s->available_recipes.push_back(std::move(recipe.value));
    if(auto farm=virtual_cast<df::building_farmplotst>(b)) {
        s->is_farm_plot=true; s->seasonal_fertilize=farm->farm_flags.bits.seasonal_fertilize; s->current_fertilization=farm->current_fertilization; s->max_fertilization=farm->max_fertilization;
        s->season_plant_ids=farm->plant_id; s->available_crops=farmCrops(farm);
    }
    if(auto zone=virtual_cast<df::building_civzonest>(b)) {
        s->is_civzone=true; s->accepts_owner=ownsRoom(zone); s->owner_unit_id=zone->assigned_unit_id; s->owner_name=name(df::unit::find(zone->assigned_unit_id));
    }
    if(s->accepts_owner || s->is_workshop_or_furnace) {
        const auto live_zones=liveZones();
        for(auto u:world->units.active) if(citizen(u)) s->assignable_citizens.push_back(citizenBrief(u,live_zones));
    }
    if(auto actual=virtual_cast<df::building_actual>(b)) for(auto contained:actual->contained_items) if(contained && contained->item) s->contained_items.push_back({contained->item->id,DF2UTF(Items::getDescription(contained->item,0,true)),contained->use_mode==df::building_item_role_type::PERM});
    return s;
}
std::string stockCategory(IT it) {
    switch(it) {
    case IT::BAR: case IT::BOULDER: case IT::BLOCKS: case IT::WOOD: case IT::FOOD: case IT::DRINK: case IT::SEEDS: case IT::PLANT: case IT::WEAPON: return ENUM_KEY_STR(item_type,it);
    case IT::ARMOR: case IT::HELM: case IT::PANTS: case IT::SHOES: case IT::GLOVES: case IT::SHIELD: return "ARMOR";
    case IT::BED: case IT::TABLE: case IT::CHAIR: case IT::DOOR: case IT::CABINET: case IT::COFFIN: case IT::BOX: case IT::BIN: case IT::BARREL: case IT::STATUE: return "FURNITURE";
    case IT::MEAT: case IT::FISH: case IT::EGG: case IT::CHEESE: case IT::PLANT_GROWTH: return "FOOD";
    case IT::FIGURINE: case IT::AMULET: case IT::BRACELET: case IT::CROWN: case IT::RING: case IT::SCEPTER: case IT::EARRING: return "CRAFTS";
    default: return "OTHER";
    }
}
bool flux(df::inorganic_raw* raw) {
    for(auto cls:raw->material.reaction_class) if(cls && *cls=="FLUX") return true;
    return false;
}
std::shared_ptr<Phase8StocksKitchenSnapshot> collectStocks() {
    auto s=std::make_shared<Phase8StocksKitchenSnapshot>();
    std::map<StockKey,StockGroupEntry> groups; std::map<StockKey,int> available;
    for(auto item:world->items.all) {
        df::coord pos; if(!stockItem(item,&pos)) continue;
        ++s->total_stock_items; auto key=stockKey(item); auto& r=groups[key];
        const int amount=std::max(1,item->getStackSize());
        if(r.item_count==0) {
            std::tie(r.item_type,r.item_subtype,r.mat_type,r.mat_index)=key;
            r.category_key=stockCategory(item->getType()); r.item_type_key=ENUM_KEY_STR(item_type,item->getType());
            r.raw_name=DF2UTF(Items::getDescription(item,0,false)); r.display_name=r.raw_name;
            if(item->getType()==IT::GLOVES) {
                // This group contains both hands; a sample item's handed name is misleading.
                ItemTypeInfo type(item);
                MaterialInfo material(item);
                r.raw_name=DF2UTF(material.toString()+" "+type.toString());
                r.display_name=r.raw_name+"（左右手合计）";
            }
            r.sample_x=pos.x; r.sample_y=pos.y; r.sample_z=pos.z;
        }
        r.stack_total+=amount; ++r.item_count; r.forbidden_count+=item->flags.bits.forbid; r.dump_count+=item->flags.bits.dump; r.melt_count+=item->flags.bits.melt;
        r.can_melt|=Items::canMelt(item); if(!item->flags.bits.forbid && !item->flags.bits.in_job && !item->flags.bits.dump && !item->flags.bits.melt) available[key]+=amount;
    }
    df::kitchen_exc_type cook; cook.bits.Cook=true;
    df::kitchen_exc_type brew; brew.bits.Brew=true;
    std::set<StockKey> seen_kitchen_keys;
    for(size_t i=0;i<world->raws.plants.all.size();++i) {
        auto raw=world->raws.plants.all[i];
        const int mt=raw->material_defs.type[df::plant_material_def::basic_mat],mi=raw->material_defs.idx[df::plant_material_def::basic_mat];
        const int smt=raw->material_defs.type[df::plant_material_def::seed],smi=raw->material_defs.idx[df::plant_material_def::seed];
        const bool can_cook=edible(mt,mi),seed_cook=raw->flags.is_set(df::plant_raw_flags::SEED) && edible(smt,smi),can_brew=hasDrinkReactionProduct(mt,mi);
        if(can_cook || seed_cook || can_brew) {
            KitchenItemEntry r; r.is_plant_seed_group=true; r.plant_id=i; r.item_type=IT::PLANT; r.mat_type=mt; r.mat_index=mi;
            r.raw_name=DF2UTF(raw->name); r.display_name=r.raw_name;
            r.available_amount=available[{IT::PLANT,-1,mt,mi}]; r.seed_amount=available[{IT::SEEDS,-1,smt,smi}];
            r.can_cook=can_cook; r.allow_cook=Kitchen::isPlantCookeryAllowed(i); r.can_seed_cook=seed_cook; r.allow_seed_cook=Kitchen::isSeedCookeryAllowed(i);
            r.can_brew=can_brew; r.allow_brew=Kitchen::findExclusion(brew,IT::PLANT,-1,mt,mi)<0;
            s->kitchen_items.push_back(std::move(r));
        }
        for(size_t sub=0;sub<raw->growths.size();++sub) {
            auto g=raw->growths[sub]; if(!g) continue;
            const int16_t st=static_cast<int16_t>(sub),gmt=g->mat_type; const int32_t gmi=g->mat_index;
            MaterialInfo gmat(gmt,gmi);
            const StockKey key{IT::PLANT_GROWTH,st,gmt,gmi};
            if(!(gmat.isValid() && gmat.material->flags.is_set(df::material_flags::STOCKPILE_PLANT_GROWTH)) && !available.contains(key)) continue;
            const bool g_cook=edible(gmt,gmi),g_brew=hasDrinkReactionProduct(gmt,gmi);
            if((!g_cook && !g_brew) || !seen_kitchen_keys.insert(key).second) continue;
            KitchenItemEntry r; r.is_plant_seed_group=false; r.item_type=IT::PLANT_GROWTH; r.item_subtype=st; r.mat_type=gmt; r.mat_index=gmi;
            r.raw_name=DF2UTF(g->name); r.display_name=r.raw_name; r.available_amount=available[key];
            r.can_cook=g_cook; r.allow_cook=Kitchen::findExclusion(cook,IT::PLANT_GROWTH,st,gmt,gmi)<0;
            r.can_brew=g_brew; r.allow_brew=Kitchen::findExclusion(brew,IT::PLANT_GROWTH,st,gmt,gmi)<0;
            s->kitchen_items.push_back(std::move(r));
        }
    }
    for(auto& [key,r]:groups) {
        const auto it=static_cast<IT>(r.item_type);
        const bool can_cook=kitchenItemCookable(it,r.item_subtype,r.mat_type,r.mat_index);
        const bool can_brew=it==IT::PLANT_GROWTH && hasDrinkReactionProduct(r.mat_type,r.mat_index);
        if((can_cook || can_brew) && seen_kitchen_keys.insert(key).second) {
            KitchenItemEntry k; std::tie(k.item_type,k.item_subtype,k.mat_type,k.mat_index)=key;
            k.raw_name=r.raw_name; k.display_name=r.display_name; k.available_amount=available[key];
            k.can_cook=can_cook; k.allow_cook=Kitchen::findExclusion(cook,it,k.item_subtype,k.mat_type,k.mat_index)<0;
            k.can_brew=can_brew; k.allow_brew=Kitchen::findExclusion(brew,it,k.item_subtype,k.mat_type,k.mat_index)<0;
            s->kitchen_items.push_back(std::move(k));
        }
        s->stock_groups.push_back(std::move(r));
    }
    const size_t count=std::min(world->raws.inorganics.all.size(),plotinfo->economic_stone.size());
    for(size_t i=0;i<count;++i) {
        auto raw=world->raws.inorganics.all[i];
        if(raw->economic_uses.empty() && !raw->isOre() && !flux(raw)) continue;
        EconomicStoneEntry r; r.mat_index=i; r.raw_id=raw->id; r.raw_name=DF2UTF(raw->material.state_name[df::matter_state::Solid]); r.display_name=r.raw_name;
        r.is_flux=flux(raw); r.is_metal_ore=raw->isOre(); r.restricted_as_economic=plotinfo->economic_stone[i]!=0;
        if(r.is_metal_ore) {
            std::string products;
            for(int metal:raw->metal_ore.mat_index) if(metal>=0 && metal<static_cast<int>(world->raws.inorganics.all.size())) {
                if(!products.empty()) products+=", ";
                products+=DF2UTF(world->raws.inorganics.all[metal]->material.state_name[df::matter_state::Solid]);
            }
            if(!products.empty()) r.display_name+=" ("+products+")";
        }
        r.available_boulders=available[{IT::BOULDER,-1,0,static_cast<int32_t>(i)}];
        s->economic_stones.push_back(std::move(r));
    }
    return s;
}
} // namespace
void collectPhase8(Phase8Cache& cache,FortressSnapshot& s,const FrontendDemandState& demand,uint64_t sequence,bool dirty) {
    if(dirty) ++cache.revision;
    // Each panel carries its own revision: opening one must not consume another panel's invalidation.
    auto refresh=[&](uint32_t bit,uint64_t& revision,uint64_t& last,auto& saved,auto collect) {
        if(!(demand.flags&bit)) return;
        if(!saved || revision!=cache.revision || !(cache.previous_flags&bit) || sequence-last>=30) {
            auto start=std::chrono::steady_clock::now(); auto value=collect();
            value->generation=++cache.generation; value->collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
            saved=std::move(value); revision=cache.revision; last=sequence;
        }
    };
    if(demand.inspected_unit_id!=cache.unit_id) { cache.unit_id=demand.inspected_unit_id; cache.unit.reset(); }
    if(demand.inspected_building_id!=cache.building_id) { cache.building_id=demand.inspected_building_id; cache.building.reset(); }
    refresh(kDemandPhase8ZonesBurrows,cache.zones_revision,cache.zones_sequence,cache.zones,collectZones);
    refresh(kDemandPhase8UnitInspector,cache.unit_revision,cache.unit_sequence,cache.unit,[&]{return collectUnit(cache.unit_id);});
    refresh(kDemandPhase8BldInspector,cache.building_revision,cache.building_sequence,cache.building,[&]{return collectBuilding(cache.building_id);});
    refresh(kDemandPhase8StocksKitchen,cache.stocks_revision,cache.stocks_sequence,cache.stocks,collectStocks);
    if(demand.flags&kDemandPhase8ZonesBurrows) s.zones_burrows=cache.zones; else s.zones_burrows.reset();
    if(demand.flags&kDemandPhase8UnitInspector) s.unit_inspector=cache.unit; else s.unit_inspector.reset();
    if(demand.flags&kDemandPhase8BldInspector) s.building_inspector=cache.building; else s.building_inspector.reset();
    if(demand.flags&kDemandPhase8StocksKitchen) s.stocks_kitchen=cache.stocks; else s.stocks_kitchen.reset();
    cache.previous_flags=demand.flags;
}
bool executePhase8Command(const UiCommand& command,MapSelectionState& selection,DFHack::color_ostream& out) {
    if(!World::IsSiteLoaded() || !world || !plotinfo || !df::global::gamemode || *df::global::gamemode!=df::game_mode::DWARF) return fail(out,"Phase 8 commands require a loaded fortress site");
    const auto type=command.type; const auto& p=command.phase8;
    if(type>=CommandType::CreateBurrow && type<=CommandType::SetBurrowPaused) return burrowCommand(type,p,out);
    if(type>=CommandType::SetBuildingSuspended && type<=CommandType::SetRoomOwner) return buildingCommand(type,p,selection,out);
    if(type>=CommandType::ApplyStockGroupAction && type<=CommandType::SetEconomicStone) return stocksCommand(type,p,out);
    switch(type) {
    case CommandType::PaintStockpileBox: case CommandType::PaintCivzoneBox: {
        bool changed=paintArea(p,type==CommandType::PaintStockpileBox,out);
        if(changed && selection.selected_building_id>=0 && !df::building::find(selection.selected_building_id)) selection.selected_building_id=-1;
        return changed;
    }
    case CommandType::ConfigureStockpile: {
        auto sp=virtual_cast<df::building_stockpilest>(df::building::find(p.building_id));
        if(!sp) return fail(out,"stockpile no longer exists");
        configurePile(sp,p,false); Job::checkBuildingsNow(); return true;
    }
    case CommandType::SetStockpileLink: return linkPile(p,out);
    case CommandType::ConfigureCivzone: case CommandType::AttachCivzoneLocation: case CommandType::SetCivzoneAnimal: case CommandType::SetBarracksSquad: {
        auto z=virtual_cast<df::building_civzonest>(df::building::find(p.building_id));
        if(!z) return fail(out,"civzone no longer exists");
        if(type==CommandType::AttachCivzoneLocation) return attach(z,p,out);
        if(type==CommandType::ConfigureCivzone) { zoneFlags(z,p,false); hospitalConfig(z,p); Buildings::notifyCivzoneModified(z); return true; }
        if(type==CommandType::SetCivzoneAnimal) {
            auto u=df::unit::find(p.unit_id);
            if(z->type!=CT::Pen && z->type!=CT::Pond) return fail(out,"animal assignment requires a pasture or pit");
            if(!p.enable_flag) {
                bool assigned=std::find(z->assigned_units.begin(),z->assigned_units.end(),p.unit_id)!=z->assigned_units.end();
                if(u) for(auto ref:u->general_refs) if(auto zr=virtual_cast<df::general_ref_building_civzone_assignedst>(ref); zr && zr->building_id==z->id) assigned=true;
                if(!assigned) return false;
                eraseValue(z->assigned_units,p.unit_id);
                if(u) std::erase_if(u->general_refs,[&](df::general_ref* ref) {
                    auto zr=virtual_cast<df::general_ref_building_civzone_assignedst>(ref);
                    if(!zr || zr->building_id!=z->id) return false;
                    delete zr; return true;
                });
                Job::checkBuildingsNow(); return true;
            }
            if(!tameAnimal(u) && (z->type!=CT::Pond || !u || !cagedPitUnits().contains(u->id)))
                return fail(out,"assignment requires a controlled tame animal or an eligible caged pit creature");
            for(auto pun:plotinfo->punishments) if(pun && pun->criminal==u->id && pun->chain>=0)
                return fail(out,"unit is restrained under an active justice punishment");
            unassignAnimal(u);
            auto ref=df::allocate<df::general_ref_building_civzone_assignedst>(); ref->building_id=z->id;
            u->general_refs.push_back(ref); member(z->assigned_units,u->id,true);
            Job::checkBuildingsNow(); return true;
        }
        auto squad=df::squad::find(p.squad_id);
        if(z->type!=CT::Barracks || !squad || squad->entity_id!=plotinfo->group_id) return fail(out,"barracks assignment requires a fortress squad");
        df::squad_use_flags flags; flags.bits.sleep=p.squad_sleep; flags.bits.train=p.squad_train; flags.bits.indiv_eq=p.squad_indiv_eq; flags.bits.squad_eq=p.squad_squad_eq;
        Military::updateRoomAssignments(squad->id,z->id,flags);
        if(flags.whole==0) std::erase_if(z->squad_room_info,[&](auto r) { if(r && r->squad_id==squad->id) {delete r; return true;} return false; });
        return true;
    }
    case CommandType::SetUnitNickname: case CommandType::ExpelUnit: case CommandType::SetAnimalSlaughter: case CommandType::SetAnimalGelding: {
        auto u=df::unit::find(p.unit_id); if(!u) return fail(out,"unit no longer exists");
        if(type==CommandType::ExpelUnit) return expel(u,out);
        if(type==CommandType::SetUnitNickname) {
            std::string converted; if(!cp437(p.custom_name,converted)) return fail(out,"nickname contains characters outside CP437; no nickname was changed");
            Units::setNickname(u,converted); return true;
        }
        if(type==CommandType::SetAnimalSlaughter) { if(!canSlaughter(u)) return fail(out,"only living tame fortress animals without pet owners may be slaughtered"); u->flags2.bits.slaughter=p.enable_flag; }
        else { if(!canGeld(u)) return fail(out,"animal is not a living, controlled, ungelded male eligible for gelding"); u->flags3.bits.marked_for_gelding=p.enable_flag; }
        Job::checkDesignationsNow(); return true;
    }
    default: return fail(out,"unsupported Phase 8 command");
    }
}
} // namespace modern_ui
