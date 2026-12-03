#include "phase3_orders_military.h"
#include "ColorText.h"
#include "MiscUtils.h"
#include "modules/Buildings.h"
#include "modules/Items.h"
#include "modules/Job.h"
#include "modules/Materials.h"
#include "modules/Maps.h"
#include "modules/Translation.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/global_objects.h"
#include "df/world.h"
#include "df/plotinfost.h"
#include "df/historical_entity.h"
#include "df/historical_figure.h"
#include "df/entity_position.h"
#include "df/entity_position_assignment.h"
#include "df/building_workshopst.h"
#include "df/building_furnacest.h"
#include "df/building_civzonest.h"
#include "df/manager_order.h"
#include "df/manager_order_condition_item.h"
#include "df/manager_order_condition_order.h"
#include "df/job_reqst.h"
#include "df/job_item.h"
#include "df/job_list_link.h"
#include "df/reaction.h"
#include "df/reaction_reagent_itemst.h"
#include "df/material.h"
#include "df/inorganic_raw.h"
#include "df/builtin_mats.h"
#include "df/item.h"
#include "df/item_corpsepiecest.h"
#include "df/item_body_component.h"
#include "df/item_slabst.h"
#include "df/item_constructed.h"
#include "df/itemimprovement_sewn_imagest.h"
#include "df/item_fish_rawst.h"
#include "df/item_critter.h"
#include "df/caste_raw.h"
#include "df/plant_raw.h"
#include "df/plant_material_def.h"
#include "df/itemdef_toolst.h"
#include "df/itemdef_weaponst.h"
#include "df/itemdef_armorst.h"
#include "df/itemdef_helmst.h"
#include "df/itemdef_pantsst.h"
#include "df/itemdef_glovesst.h"
#include "df/itemdef_shoesst.h"
#include "df/itemdef_shieldst.h"
#include "df/itemdef_ammost.h"
#include "df/unit.h"
#include "df/creature_raw.h"
#include "df/unit_soul.h"
#include "df/unit_inventory_item.h"
#include "df/squad.h"
#include "df/squad_position.h"
#include "df/squad_uniform_spec.h"
#include "df/squad_ammo_spec.h"
#include "df/squad_routine_schedulest.h"
#include "df/squad_schedule_entry.h"
#include "df/squad_schedule_order.h"
#include "df/squad_month_positionst.h"
#include "df/squad_order_trainst.h"
#include "df/squad_order_defend_burrowsst.h"
#include "df/squad_order_patrol_routest.h"
#include "df/military_routinest.h"
#include "df/burrow.h"
#include "df/routest.h"
#include <algorithm>
#include <chrono>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace modern_ui {
namespace {
using namespace DFHack;
using namespace df::global;
WorldCoord coord(df::coord p) { return p.isValid() ? WorldCoord{p.x,p.y,p.z} : WorldCoord{}; }
std::string unitName(df::unit* u) { return DF2UTF(Translation::translateName(Units::getVisibleName(u))); }
bool adultCitizen(df::unit* u) {
    return u && Units::isCitizen(u) && Units::isActive(u) && !Units::isBaby(u) && !Units::isChild(u);
}
df::reaction* reactionFor(const df::manager_order& o) {
    if(o.job_type != df::job_type::CustomReaction) return nullptr;
    for(auto r : world->raws.reactions.reactions) if(r && r->code == o.reaction_name) return r;
    return nullptr;
}
struct Shop {
    df::building* building;
    df::workshop_profile* profile;
    df::building_type type;
    int subtype;
    int custom;
    bool magma;
};
std::vector<Shop> shops() {
    std::vector<Shop> result;
    for(auto b : world->buildings.other.WORKSHOP_ANY) {
        if(!b || b->getBuildStage() < b->getMaxBuildStage()) continue;
        result.push_back({b,&b->profile,df::building_type::Workshop,b->type,b->custom_type,
                          b->type == df::workshop_type::MagmaForge});
    }
    for(auto b : world->buildings.other.FURNACE_ANY) {
        if(!b || b->getBuildStage() < b->getMaxBuildStage()) continue;
        result.push_back({b,&b->profile,df::building_type::Furnace,b->type,b->custom_type,
                          b->type == df::furnace_type::MagmaSmelter || b->type == df::furnace_type::MagmaGlassFurnace || b->type == df::furnace_type::MagmaKiln});
    }
    return result;
}
int canonicalSubtype(df::building_type type, int subtype) {
    if(type == df::building_type::Workshop && subtype == df::workshop_type::MagmaForge) return df::workshop_type::MetalsmithsForge;
    if(type == df::building_type::Furnace) {
        if(subtype == df::furnace_type::MagmaSmelter) return df::furnace_type::Smelter;
        if(subtype == df::furnace_type::MagmaGlassFurnace) return df::furnace_type::GlassFurnace;
        if(subtype == df::furnace_type::MagmaKiln) return df::furnace_type::Kiln;
    }
    return subtype;
}
df::job_material_category orderCategory(const df::manager_order& o) {
    auto cat=o.material_category;
    if(cat.whole || o.mat_type<0 || o.job_type==df::job_type::PrepareMeal) return cat;
    MaterialInfo mat(o.mat_type,o.mat_index);
    if(!mat.isValid()) return cat;
    const auto has=[&](df::material_flags flag){ return mat.material->flags.is_set(flag); };
    cat.bits.wood=has(df::material_flags::WOOD);
    cat.bits.leather=has(df::material_flags::LEATHER);
    cat.bits.cloth=has(df::material_flags::THREAD_PLANT);
    cat.bits.silk=has(df::material_flags::SILK);
    cat.bits.yarn=has(df::material_flags::YARN);
    cat.bits.bone=has(df::material_flags::BONE);
    cat.bits.shell=has(df::material_flags::SHELL);
    cat.bits.tooth=has(df::material_flags::TOOTH);
    cat.bits.horn=has(df::material_flags::HORN);
    cat.bits.pearl=has(df::material_flags::PEARL);
    return cat;
}
bool metalOrder(const df::manager_order& o) {
    if(o.mat_type!=0) return false;
    MaterialInfo mat(o.mat_type,o.mat_index);
    return mat.isValid() && mat.material->flags.is_set(df::material_flags::IS_METAL);
}
bool glassOrder(const df::manager_order& o) {
    return o.job_type!=df::job_type::PrepareMeal && (o.mat_type==df::builtin_mats::GLASS_GREEN || o.mat_type==df::builtin_mats::GLASS_CLEAR || o.mat_type==df::builtin_mats::GLASS_CRYSTAL);
}
bool ceramicOrder(const df::manager_order& o) {
    MaterialInfo mat(o.mat_type,o.mat_index);
    if(!mat.isValid()) return false;
    return mat.material->flags.is_set(df::material_flags::IS_CERAMIC) ||
        std::any_of(mat.material->reaction_product.id.begin(),mat.material->reaction_product.id.end(),[](auto id){return id && *id=="FIRED_MAT";});
}
bool woodenCraft(df::job_type job) {
    using J=df::job_type;
    return job==J::MakeAmmo || job==J::MakeCrafts || job==J::MakeToy || job==J::MakeGoblet ||
        (job>=J::MakeFigurine && job<=J::MakeGem);
}
bool trainingWeapon(int subtype) {
    auto entity=df::historical_entity::find(plotinfo->civ_id);
    return entity && std::find(entity->resources.training_weapon_type.begin(),entity->resources.training_weapon_type.end(),subtype)!=entity->resources.training_weapon_type.end();
}
bool diggingWeapon(int subtype) {
    auto entity=df::historical_entity::find(plotinfo->civ_id);
    return entity && std::find(entity->resources.digger_type.begin(),entity->resources.digger_type.end(),subtype)!=entity->resources.digger_type.end();
}
// Fixed-skill jobs must not inherit the skill of their input material (e.g. weaving).
df::job_skill baseOrderSkill(const df::manager_order& o) {
    using S=df::job_skill;
    using J=df::job_type;
    if(auto r=reactionFor(o)) return r->skill;
    if(o.job_type==J::MakeBackpack || o.job_type==J::MakeQuiver) return S::LEATHERWORK;
    if(o.job_type==J::EngraveSlab) return S::ENGRAVE_STONE;
    if(o.job_type==J::SpinThread) return S::SPINNING;
    if(o.job_type==J::ShearCreature) return S::SHEARING;
    if(o.job_type==J::CollectSand) return S::NONE;
    if(o.job_type==J::ConstructBag) return orderCategory(o).bits.leather ? S::LEATHERWORK : S::CLOTHESMAKING;
    if(o.job_type==J::DyeThread || o.job_type==J::DyeCloth || o.job_type==J::MixDye || o.job_type==J::DyeLeather) return S::DYER;
    if(o.job_type==J::InstallColonyInHive || o.job_type==J::CollectHiveProducts) return S::BEEKEEPING;
    if(o.job_type==J::PolishStones) return S::STONECRAFT;
    if(o.job_type==J::ConstructTractionBench) return S::MECHANICS;
    if(o.job_type==J::ConstructMechanisms) return metalOrder(o) ? S::FORGE_FURNITURE : S::MECHANICS;
    if(o.job_type==J::CollectClay) return S::POTTERY;
    if(o.job_type==J::ConstructCatapultParts || o.job_type==J::ConstructBallistaParts ||
       o.job_type==J::ConstructBoltThrowerParts || o.job_type==J::AssembleSiegeAmmo)
        return metalOrder(o) ? S::FORGE_WEAPON : S::SIEGECRAFT;
    auto skill=ENUM_ATTR(job_type,skill,o.job_type);
    if(skill!=S::NONE && o.job_type!=J::ConstructBlocks) return skill;
    const auto cat=orderCategory(o);
    if(glassOrder(o)) return S::GLASSMAKER;
    if(ceramicOrder(o)) return S::POTTERY;
    if(cat.bits.wood || cat.bits.wood2) {
        if(o.job_type==J::MakeWeapon) return trainingWeapon(o.item_subtype) ? S::CARPENTRY : S::BOWYER;
        if(o.job_type==J::MakeTool) return S::CARPENTRY;
        if(woodenCraft(o.job_type)) return S::WOODCRAFT;
        return S::CARPENTRY;
    }
    if(metalOrder(o)) {
        if(o.job_type==J::StudWith || o.job_type==J::DecorateWith) return S::METALCRAFT;
        skill=ENUM_ATTR(job_type,skill_metal,o.job_type);
        if(skill==S::NONE && o.job_type==J::MakeTool) return S::METALCRAFT;
        return skill==S::NONE ? S::FORGE_FURNITURE : skill;
    }
    if(cat.bits.leather) return S::LEATHERWORK;
    if(cat.bits.cloth || cat.bits.silk || cat.bits.yarn) return S::CLOTHESMAKING;
    if(cat.bits.bone && o.job_type==J::MakeWeapon) return S::BOWYER;
    if(cat.bits.bone || cat.bits.shell || cat.bits.tooth || cat.bits.horn || cat.bits.pearl) return S::BONECARVE;
    if(o.job_type==J::MakeTool || o.job_type==J::MakeWeapon) return S::STONECRAFT;
    const auto stone=ENUM_ATTR(job_type,skill_stone,o.job_type);
    if(stone!=S::NONE) return stone;
    if(skill==S::NONE && ((o.job_type>=J::ConstructDoor && o.job_type<=J::ConstructBlocks) ||
            o.job_type==J::ConstructHatchCover || o.job_type==J::ConstructGrate || o.job_type==J::ConstructSlab ||
            o.job_type==J::ConstructQuern || o.job_type==J::ConstructMillstone)) return S::CARVE_STONE;
    return skill;
}
// Job labor is not always the labor of its displayed skill (sand, spinning,
// stone polishing, and material-dependent manufacture are notable exceptions).
df::unit_labor orderLabor(const df::manager_order& o) {
    using J=df::job_type;
    using L=df::unit_labor;
    switch(o.job_type) {
    case J::SpinThread: return L::SPINNER;
    case J::ShearCreature: return L::SHEARER;
    case J::CollectClay: return L::POTTERY;
    case J::CollectSand: return L::HAUL_ITEM;
    case J::ConstructTractionBench: return L::MECHANIC;
    case J::ConstructMechanisms: return metalOrder(o) ? L::FORGE_FURNITURE : L::MECHANIC;
    case J::ConstructBag: return orderCategory(o).bits.leather ? L::LEATHER : L::CLOTHESMAKER;
    case J::PolishStones: return L::STONE_CRAFT;
    case J::DyeThread: case J::DyeCloth: case J::MixDye: case J::DyeLeather: return L::DYER;
    case J::ConstructCatapultParts: case J::ConstructBallistaParts:
    case J::ConstructBoltThrowerParts: case J::AssembleSiegeAmmo:
        return metalOrder(o) ? L::FORGE_WEAPON : L::SIEGECRAFT;
    case J::MakeAnimalTrap: return L::TRAPPER;
    case J::MakeTotem: return L::BONE_CARVE;
    case J::EncrustWithStones: return L::ENCRUST_GEM;
    case J::InstallColonyInHive: case J::CollectHiveProducts: return L::BEEKEEPING;
    default: break;
    }
    const auto skill=baseOrderSkill(o);
    if(skill!=df::job_skill::NONE) {
        const auto labor=ENUM_ATTR(job_skill,labor,skill);
        if(labor!=L::NONE) return labor;
    }
    return ENUM_ATTR(job_type,labor,o.job_type);
}
df::job_skill orderSkill(const df::manager_order& o) {
    const auto skill=baseOrderSkill(o);
    if(skill!=df::job_skill::NONE) return skill;
    const auto labor=orderLabor(o);
    if(labor==df::unit_labor::NONE) return skill;
    auto standard=df::job_skill::NONE;
    FOR_ENUM_ITEMS(job_skill,s) if(ENUM_ATTR(job_skill,labor,s)==labor) {
        if(standard!=df::job_skill::NONE) return skill; // Ambiguous labor has no single skill gate.
        standard=s;
    }
    return standard;
}
bool compatible(const df::manager_order& o, const Shop& s) {
    using J=df::job_type;
    using W=df::workshop_type;
    using F=df::furnace_type;
    const auto w=[&](W type){return s.type==df::building_type::Workshop && canonicalSubtype(s.type,s.subtype)==type;};
    const auto f=[&](F type){return s.type==df::building_type::Furnace && canonicalSubtype(s.type,s.subtype)==type;};
    if(o.job_type==J::CustomReaction) {
        // Soap, tanning, pottery, pressing and generated instrument jobs all
        // declare their workshops in the raws, including custom workshop IDs.
        const auto r=reactionFor(o);
        if(!r) return false;
        const auto count=std::min({r->building.type.size(),r->building.subtype.size(),r->building.custom.size()});
        for(size_t i=0;i<count;++i)
            if(r->building.type[i]==s.type && canonicalSubtype(s.type,r->building.subtype[i])==canonicalSubtype(s.type,s.subtype) &&
               (r->building.custom[i]==-1 || r->building.custom[i]==s.custom)) return true;
        return false;
    }
    switch(o.job_type) {
    case J::MakeCharcoal: case J::MakeAsh: return f(F::WoodFurnace);
    case J::SmeltOre: case J::MeltMetalObject: return f(F::Smelter);
    case J::ExtractMetalStrands: case J::EngraveSlab: return w(W::Craftsdwarfs);
    case J::MakeRawGlass: return f(F::GlassFurnace);
    case J::CollectSand: return f(F::GlassFurnace);
    case J::CollectClay: return f(F::Kiln);
    case J::CollectWebs: case J::WeaveCloth: return w(W::Loom);
    case J::CatchLiveLandAnimal: case J::ExtractFromLandAnimal: return w(W::Butchers);
    case J::PrepareMeal: return w(W::Kitchen);
    case J::ButcherAnimal: return w(W::Butchers);
    case J::CatchLiveFish: case J::PrepareRawFish: case J::ExtractFromRawFish: return w(W::Fishery);
    case J::MillPlants: return w(W::Quern) || w(W::Millstone);
    case J::MakeLye: case J::MakePotashFromLye: case J::MakePotashFromAsh: return w(W::Ashery);
    case J::DyeThread: case J::DyeCloth: case J::MixDye: case J::DyeLeather: return w(W::Dyers);
    case J::MilkCreature: case J::MakeCheese: case J::ProcessPlants:
    case J::ProcessPlantsVial: case J::ProcessPlantsBarrel: case J::ShearCreature: case J::SpinThread: return w(W::Farmers);
    case J::ExtractFromPlants: return w(W::Still);
    case J::CutGems: case J::CutGlass: case J::EncrustWithGems: case J::EncrustWithGlass: return w(W::Jewelers);
    case J::ConstructTractionBench: return w(W::Mechanics);
    case J::ConstructMechanisms: return metalOrder(o) ? w(W::MetalsmithsForge) : w(W::Mechanics);
    case J::ConstructCatapultParts: case J::ConstructBallistaParts: case J::ConstructBoltThrowerParts: case J::AssembleSiegeAmmo:
        return metalOrder(o) ? w(W::MetalsmithsForge) : w(W::Siege);
    case J::MakeTotem: case J::EncrustWithStones: case J::PolishStones: return w(W::Craftsdwarfs);
    case J::MakeBackpack: case J::MakeQuiver: return w(W::Leatherworks);
    default: break;
    }
    if(metalOrder(o)) return w(W::MetalsmithsForge);
    if(glassOrder(o)) return f(F::GlassFurnace);
    if(ceramicOrder(o)) return f(F::Kiln);
    const auto cat=orderCategory(o);
    if(cat.bits.leather) return w(W::Leatherworks);
    if(cat.bits.cloth || cat.bits.silk || cat.bits.yarn) return w(W::Clothiers);
    if(cat.bits.bone && o.job_type==J::MakeWeapon) return w(W::Bowyers);
    if(cat.bits.bone || cat.bits.shell || cat.bits.tooth || cat.bits.horn || cat.bits.pearl) return w(W::Craftsdwarfs);
    if(cat.bits.wood || cat.bits.wood2) {
        if(o.job_type==J::MakeWeapon) return trainingWeapon(o.item_subtype) ? w(W::Carpenters) : w(W::Bowyers);
        return woodenCraft(o.job_type) ? w(W::Craftsdwarfs) : w(W::Carpenters);
    }
    switch(o.job_type) {
    case J::MakeCrafts: case J::MakeGoblet: case J::MakeToy: case J::MakeRing: case J::MakeAmulet:
    case J::MakeScepter: case J::MakeCrown: case J::MakeEarring: case J::MakeBracelet: case J::MakeFigurine:
    case J::MakeGem: case J::MakeTool: case J::MakeWeapon: return w(W::Craftsdwarfs);
    default: break;
    }
    const auto skill=orderSkill(o);
    return (skill==df::job_skill::MASONRY || skill==df::job_skill::CARVE_STONE || skill==df::job_skill::CUT_STONE) && w(W::Masons);
}

bool unavailable(df::item* item,bool allow_artifact=false) {
    const auto& f = item->flags.bits;
    return f.forbid || f.dump || f.in_building || f.owned || f.rotten || f.trader || f.hostile || f.removed || f.garbage_collect ||
           f.in_job || f.construction || f.encased || f.on_fire || (f.artifact && !allow_artifact) || item->flags2.bits.location_reserved || item->flags2.bits.utterly_destroyed;
}
struct StockBucket {
    df::item_type type;
    int subtype;
    int mat_type;
    int mat_index;
    bool empty;
    bool food_storage;
    int count;
    int64_t dimension;
    int min_dimension;
    int stacks = 0;
    bool spider_web = false;
    bool melt = false;
    bool engraved_slab = false;
    bool has_sewn_image = false;
    bool unbutchered = false;
    bool skull = false;
    bool spinnable = false;
    bool has_extract = false;
};
bool creatureExtract(int race,int caste) {
    const auto raw=df::creature_raw::find(race);
    if(!raw) return false;
    for(size_t i=0;i<raw->caste.size();++i)
        if((caste<0 || static_cast<int>(i)==caste) && !raw->caste[i]->extracts.extract_mat.empty()) return true;
    return false;
}
bool hasCreatureExtract(const StockBucket& b) {
    return b.has_extract || (b.mat_type>=0 && creatureExtract(b.mat_type,b.mat_index));
}
struct Stock {
    std::vector<StockBucket> buckets;
    std::vector<df::item*> available_items;
    explicit Stock(bool scan=true) {
        if(!scan) return;
        std::map<std::tuple<int,int,int,int,bool,bool,int,bool,bool,bool,bool,bool,bool,bool,bool>,std::tuple<int,int64_t,int>> counts;
        for(auto item : world->items.all) {
            if(!item || unavailable(item) || Items::getHolderUnit(item)) continue;
            const auto pos=Items::getPosition(item);
            if(!pos.isValid() || !Maps::isValidTilePos(pos.x,pos.y,pos.z)) continue;
            bool stored = false;
            for(auto container = Items::getContainer(item); container; container = Items::getContainer(container)) {
                if(unavailable(container) || Items::getHolderUnit(container)) { stored = true; break; }
            }
            if(stored) continue;
            std::vector<df::item*> contents;
            Items::getContainedItems(item,&contents);
            const bool food_storage=item->getType()==df::item_type::BARREL ||
                (item->getType()==df::item_type::TOOL && item->hasToolUse(df::tool_uses::FOOD_STORAGE));
            bool engraved_slab=false,has_sewn_image=false,unbutchered=false,skull=false,spinnable=false,has_extract=false;
            if(auto slab=virtual_cast<df::item_slabst>(item)) engraved_slab=slab->engraving_type!=df::slab_engraving_type::Slab;
            if(auto constructed=virtual_cast<df::item_constructed>(item))
                for(auto imp:constructed->improvements)
                    if(virtual_cast<df::itemimprovement_sewn_imagest>(imp)) {has_sewn_image=true;break;}
            if(auto body=virtual_cast<df::item_body_component>(item)) {
                unbutchered=body->corpse_flags.bits.unbutchered;
                skull=body->corpse_flags.bits.skull;
                spinnable=body->corpse_flags.bits.hair_wool || body->corpse_flags.bits.yarn;
            }
            if(auto fish=virtual_cast<df::item_fish_rawst>(item)) has_extract=creatureExtract(fish->race,fish->caste);
            if(auto critter=virtual_cast<df::item_critter>(item)) has_extract=creatureExtract(critter->race,critter->caste);
            auto& count=counts[{item->getType(),item->getSubtype(),item->getMaterial(),item->getMaterialIndex(),contents.empty(),food_storage,std::max(0,item->getDimension()),bool(item->flags.bits.spider_web),bool(item->flags.bits.melt),engraved_slab,has_sewn_image,unbutchered,skull,spinnable,has_extract}];
            std::get<0>(count)+=std::max(0,item->getStackSize());
            std::get<1>(count)+=std::max(0,item->getDimension());
            ++std::get<2>(count);
            available_items.push_back(item);
        }
        for(const auto& [key,n] : counts) {
            const auto& [type,subtype,mt,mi,empty,food_storage,min_dimension,spider_web,melt,engraved_slab,has_sewn_image,unbutchered,skull,spinnable,has_extract] = key;
            buckets.push_back({static_cast<df::item_type>(type),subtype,mt,mi,empty,food_storage,std::get<0>(n),std::get<1>(n),min_dimension,std::get<2>(n),spider_web,melt,engraved_slab,has_sewn_image,unbutchered,skull,spinnable,has_extract});
        }
    }
    template<class Predicate> int countIf(Predicate predicate) const {
        int result=0;
        for(const auto& b : buckets) if(predicate(b)) result+=b.count;
        return result;
    }
    int count(df::item_type type, int mt=-1, int mi=-1) const {
        return countIf([&](const auto& b) { return b.type == type && (mt == -1 || b.mat_type == mt) && (mi == -1 || b.mat_index == mi); });
    }
    int material(df::item_type type, df::material_flags flag) const {
        return countIf([&](const auto& b) { MaterialInfo mat(b.mat_type,b.mat_index); return b.type == type && mat.isValid() && mat.material->flags.is_set(flag); });
    }
};
int conditionStock(const df::manager_order_condition_item& c, const Stock& stock) {
    // Unsupported reaction-specific predicates stay explicitly unknown.
    if(!c.contains.empty() || c.reaction_id >= 0 || c.metal_ore >= 0 || c.min_dimension > 0 || (c.has_tool_use != df::tool_uses::NONE && c.has_tool_use != df::tool_uses::FOOD_STORAGE) || c.dye_color >= 0 || c.flags4 || c.flags5) return -1;
    const uint32_t known1 = df::job_item_flags1::mask_unrotten | df::job_item_flags1::mask_empty | df::job_item_flags1::mask_cookable | df::job_item_flags1::mask_solid;
    const uint32_t known2=df::job_item_flags2::mask_non_economic | df::job_item_flags2::mask_silk | df::job_item_flags2::mask_leather |
        df::job_item_flags2::mask_bone | df::job_item_flags2::mask_shell | df::job_item_flags2::mask_horn | df::job_item_flags2::mask_pearl |
        df::job_item_flags2::mask_soap | df::job_item_flags2::mask_ivory_tooth | df::job_item_flags2::mask_yarn | df::job_item_flags2::mask_plant;
    const uint32_t known3=df::job_item_flags3::mask_food_storage | df::job_item_flags3::mask_hard | df::job_item_flags3::mask_metal |
        df::job_item_flags3::mask_wood | df::job_item_flags3::mask_stone | df::job_item_flags3::mask_woven;
    if((c.flags1.whole & ~known1) || (c.flags2.whole & ~known2) || (c.flags3.whole & ~known3)) return -1;
    df::job_item filter;
    filter.flags1=c.flags1; filter.flags2=c.flags2; filter.flags3=c.flags3;
    return stock.countIf([&](const auto& b) {
        if(c.item_type != df::item_type::NONE && c.item_type != b.type) return false;
        if(c.item_subtype >= 0 && c.item_subtype != b.subtype) return false;
        if(c.mat_type >= 0 && c.mat_type != b.mat_type) return false;
        if(c.mat_index >= 0 && c.mat_index != b.mat_index) return false;
        if(c.flags1.bits.empty && !b.empty) return false;
        if((c.flags3.bits.food_storage || c.has_tool_use==df::tool_uses::FOOD_STORAGE) && !b.food_storage) return false;
        MaterialInfo mat(b.mat_type,b.mat_index);
        if(!mat.isValid()) return c.reaction_class.empty() && c.has_material_reaction_product.empty() && !c.flags1.bits.cookable;
        if(!mat.matches(filter,b.type)) return false;
        if(c.flags3.bits.metal && !mat.material->flags.is_set(df::material_flags::IS_METAL)) return false;
        if(c.flags3.bits.wood && !mat.material->flags.is_set(df::material_flags::WOOD)) return false;
        if(c.flags3.bits.stone && !mat.material->flags.is_set(df::material_flags::IS_STONE)) return false;
        if(c.flags3.bits.woven && !mat.isAnyCloth()) return false;
        if(c.flags1.bits.solid && b.type == df::item_type::DRINK) return false;
        if(!c.reaction_class.empty() && std::none_of(mat.material->reaction_class.begin(),mat.material->reaction_class.end(),[&](auto p){ return p && *p == c.reaction_class; })) return false;
        if(!c.has_material_reaction_product.empty()) {
            const auto& products = mat.material->reaction_product.id;
            if(std::none_of(products.begin(),products.end(),[&](auto p){ return p && *p == c.has_material_reaction_product; })) return false;
        }
        return true;
    });
}
bool satisfied(df::logic_condition_type type,int have,int target) {
    using C=df::logic_condition_type;
    switch(type) {
    case C::AtLeast: return have >= target;
    case C::AtMost: return have <= target;
    case C::GreaterThan: return have > target;
    case C::LessThan: return have < target;
    case C::Exactly: return have == target;
    case C::Not: return have != target;
    default: return false;
    }
}
// Capacitated Kuhn matching: identical independent demand units share a node,
// and stacks/batches retain their capacity. Each DFS augments an alternating
// path, moving prior matches when a more restrictive demand needs their stock.
using EquipmentMatches=std::vector<std::map<size_t,int64_t>>;
struct EquipmentMatcher {
    EquipmentMatches owners;
    std::vector<int64_t> remaining, left;
    EquipmentMatcher(const std::vector<int64_t>& demand,const std::vector<int64_t>& capacity)
        : owners(capacity.size()),remaining(capacity),left(demand) {}
    void extend(const std::vector<std::vector<size_t>>& edges) {
        std::vector<bool> visited(remaining.size());
        const auto augment=[&](auto&& self,size_t need,int64_t limit)->int64_t {
            for(const auto supply:edges[need]) {
                if(visited[supply]) continue;
                visited[supply]=true;
                if(remaining[supply]>0) {
                    const auto amount=std::min(limit,remaining[supply]);
                    owners[supply][need]+=amount; remaining[supply]-=amount;
                    return amount;
                }
                for(auto& [previous,count]:owners[supply]) {
                    if(count==0) continue;
                    const auto amount=self(self,previous,std::min(limit,count));
                    if(amount==0) continue;
                    count-=amount; owners[supply][need]+=amount;
                    return amount;
                }
            }
            return 0;
        };
        for(size_t need=0;need<left.size();++need) while(left[need]>0) {
            std::fill(visited.begin(),visited.end(),false);
            const auto amount=augment(augment,need,left[need]);
            if(amount==0) break;
            left[need]-=amount;
        }
    }
};
std::string missingReagent(const df::manager_order& o,const Stock& stock,bool magma) {
    using I=df::item_type;
    using J=df::job_type;
    const auto category=orderCategory(o);
    const auto& cat=category.bits;
    const auto matMatch=[&](const auto& b){return (o.mat_type<0 || b.mat_type==o.mat_type) && (o.mat_index<0 || b.mat_index==o.mat_index);};
    const auto isEmptyBag=[](const auto& b){
        MaterialInfo m(b.mat_type,b.mat_index);
        return b.empty && (b.type==I::BAG || (b.type==I::BOX && m.isValid() && (m.isAnyCloth() || m.material->flags.is_set(df::material_flags::LEATHER))));
    };
    const auto isEmptyGlassVial=[](const auto& b){
        MaterialInfo m(b.mat_type,b.mat_index);
        return b.type==I::FLASK && b.empty && m.isValid() && m.material->flags.is_set(df::material_flags::IS_GLASS);
    };
    if(o.job_type==J::ConstructTractionBench) {
        if(stock.count(I::TABLE)==0) return "缺少牵引床用桌子 (可用 0)";
        if(stock.count(I::TRAPPARTS)==0) return "缺少牵引床用机关 (可用 0)";
        if(stock.count(I::CHAIN)==0) return "缺少牵引床用绳索或锁链 (可用 0)";
        return {};
    }
    if((cat.wood || cat.wood2 || o.job_type == J::MakeCharcoal || o.job_type == J::MakeAsh) && stock.countIf([&](const auto& b){return b.type==I::WOOD && matMatch(b);})==0) return "缺少原木 (可用 0)";
    if(o.job_type == J::CustomReaction && o.reaction_name.rfind("BREW_DRINK_FROM_PLANT",0)==0) {
        df::manager_order_condition_item plants;
        plants.item_type = o.reaction_name == "BREW_DRINK_FROM_PLANT_GROWTH" ? I::PLANT_GROWTH : I::PLANT;
        plants.has_material_reaction_product="DRINK_MAT";
        if(conditionStock(plants,stock)==0 || stock.countIf([](const auto& b){return b.food_storage && b.empty;})==0) return "缺少可酿造植物或空食物容器";
    }
    if(auto r=reactionFor(o)) {
        // The stock scan already combines identical physical stacks. Reagent
        // compatibility and per-piece dimension further collapse equivalent
        // supplies, so independent bars do not create combinatorial choices.
        const auto& items=stock.buckets;
        std::vector<int64_t> demand;
        std::vector<bool> dimensional;
        std::vector<std::vector<size_t>> edges;
        std::vector<df::item_type> types;
        const auto add=[&](const df::manager_order_condition_item& c,int quantity,int min_dimension,bool dimension) {
            if(conditionStock(c,stock)<0) return;
            demand.push_back(std::max(1,quantity)); dimensional.push_back(dimension);types.push_back(c.item_type);
            auto& compatible_items=edges.emplace_back();
            for(size_t i=0;i<items.size();++i) {
                const auto& bucket=items[i];
                if(dimension && bucket.min_dimension<min_dimension) continue;
                Stock single(false);single.buckets={bucket};
                if(conditionStock(c,single)>0) compatible_items.push_back(i);
            }
        };
        for(auto reagent:r->reagents) {
            auto item=virtual_cast<df::reaction_reagent_itemst>(reagent);
            if(!item) continue;
            df::manager_order_condition_item c;
            c.item_type=item->item_type;c.item_subtype=item->item_subtype;c.mat_type=item->mat_type;c.mat_index=item->mat_index;
            c.flags1=item->flags1;c.flags2=item->flags2;c.flags3=item->flags3;c.flags4=item->flags4;c.flags5=item->flags5;
            c.reaction_class=item->reaction_class;c.has_material_reaction_product=item->has_material_reaction_product;
            c.metal_ore=item->metal_ore;c.contains=item->contains;c.has_tool_use=item->has_tool_use;c.dye_color=item->dye_color;
            const int min_dimension=std::max(0,item->min_dimension);
            const bool dimension=min_dimension>0 || c.item_type==I::BAR || c.item_type==I::CLOTH || c.item_type==I::THREAD ||
                c.item_type==I::GLOB || c.item_type==I::LIQUID_MISC || c.item_type==I::POWDER_MISC;
            add(c,item->quantity,min_dimension,dimension);
        }
        if(r->flags.is_set(df::reaction_flags::FUEL) && !magma) {
            df::manager_order_condition_item fuel;fuel.item_type=I::BAR;fuel.mat_type=df::builtin_mats::COAL;
            add(fuel,1,0,false);
        }
        using BucketKey=std::pair<std::vector<size_t>,int64_t>;
        std::map<BucketKey,int64_t> grouped;
        for(size_t i=0;i<items.size();++i) {
            if(items[i].count<=0) continue;
            std::vector<size_t> compatible;
            for(size_t n=0;n<demand.size();++n)
                if(std::find(edges[n].begin(),edges[n].end(),i)!=edges[n].end()) compatible.push_back(n);
            if(!compatible.empty()) grouped[{compatible,items[i].min_dimension}]+=items[i].count;
        }
        std::vector<int64_t> capacity,unit_dim;
        edges.assign(demand.size(),{});
        for(const auto& [key,count]:grouped) {
            const auto p=capacity.size();
            capacity.push_back(count);unit_dim.push_back(key.second);
            for(auto n:key.first) if(!dimensional[n] || key.second>0) edges[n].push_back(p);
        }
        // Reserve whole pieces from dimensional slack before unlocking all supply.
        auto counted_demand=demand;
        for(size_t n=0;n<demand.size();++n) {
            std::stable_sort(edges[n].begin(),edges[n].end(),[&](auto a,auto b) {
                return dimensional[n] ? unit_dim[a]>unit_dim[b] : unit_dim[a]<unit_dim[b];
            });
            if(dimensional[n]) counted_demand[n]=0;
        }
        auto dim_demand=demand;
        for(size_t n=0;n<demand.size();++n) if(!dimensional[n]) dim_demand[n]=0;
        const auto total_dim_demand=std::accumulate(dim_demand.begin(),dim_demand.end(),int64_t{0});
        std::vector<int64_t> full_dim(capacity.size()),spare_cap(capacity.size());
        for(size_t p=0;p<capacity.size();++p)
            full_dim[p]=unit_dim[p]>0 ? capacity[p]*unit_dim[p] : 0;
        EquipmentMatcher init_dim(dim_demand,full_dim);
        if(total_dim_demand>0) init_dim.extend(edges);
        for(size_t p=0;p<capacity.size();++p)
            spare_cap[p]=(total_dim_demand>0 && unit_dim[p]>0) ?
                std::clamp<int64_t>(init_dim.remaining[p]/unit_dim[p],0,capacity[p]) : capacity[p];
        EquipmentMatcher counted(counted_demand,spare_cap);
        counted.extend(edges);
        for(size_t p=0;p<capacity.size();++p) counted.remaining[p]+=capacity[p]-spare_cap[p];
        counted.extend(edges);
        const auto missing=[&](size_t n,int64_t left) {
            return "缺少反应原料 "+std::string(ENUM_KEY_STR(item_type,types[n]))+
                " (可用 "+std::to_string(demand[n]-left)+" / 需要 "+std::to_string(demand[n])+")";
        };
        for(size_t n=0;n<demand.size();++n)
            if(counted.left[n]>0) return missing(n,counted.left[n]);
        if(total_dim_demand==0) return {};
        for(size_t n=0;n<demand.size();++n)
            if(init_dim.left[n]>0) return missing(n,init_dim.left[n]);
        struct CountState { std::vector<int64_t> used_cnt; EquipmentMatches count_owners; };
        struct SearchState { CountState counts; EquipmentMatcher dimensions; int64_t matched; };
        const auto lower=[](const SearchState& a,const SearchState& b) { return a.matched<b.matched; };
        std::priority_queue<SearchState,std::vector<SearchState>,decltype(lower)> pending(lower);
        std::set<std::vector<int64_t>> visited_states;
        constexpr size_t kMaxExpanded=128,kMaxVisited=1024;
        size_t expanded=0;
        bool truncated=false;
        auto best_left=dim_demand;
        int64_t best_matched=-1;
        // Every state gets an independent dimensional maximum flow. Counted
        // alternating paths never modify a dimensional match in progress.
        const auto evaluate=[&](CountState st) {
            std::vector<int64_t> rem_dim(capacity.size());
            for(size_t p=0;p<capacity.size();++p)
                rem_dim[p]=unit_dim[p]>0 ? (capacity[p]-st.used_cnt[p])*unit_dim[p] : 0;
            EquipmentMatcher dimensions(dim_demand,rem_dim);
            dimensions.extend(edges);
            const auto matched=total_dim_demand-std::accumulate(dimensions.left.begin(),dimensions.left.end(),int64_t{0});
            if(matched==total_dim_demand) return true;
            if(matched>best_matched) { best_matched=matched;best_left=dimensions.left; }
            pending.push({std::move(st),std::move(dimensions),matched});
            return false;
        };
        CountState initial{{},std::move(counted.owners)};
        for(size_t p=0;p<capacity.size();++p) initial.used_cnt.push_back(capacity[p]-counted.remaining[p]);
        visited_states.insert(initial.used_cnt);
        if(evaluate(std::move(initial))) return {};
        while(!pending.empty()) {
            if(expanded>=kMaxExpanded) { truncated=true;break; }
            ++expanded;
            auto current=pending.top();pending.pop();
            const auto& st=current.counts;
            const auto& dimensions=current.dimensions;
            // Residual reachability identifies the deficient side of the cut.
            std::vector<bool> in_Z(capacity.size()),visited_n(demand.size());
            std::vector<size_t> needs;
            for(size_t n=0;n<demand.size();++n) if(dimensions.left[n]>0) {
                visited_n[n]=true;needs.push_back(n);
            }
            for(size_t i=0;i<needs.size();++i) for(auto p:edges[needs[i]]) if(!in_Z[p]) {
                in_Z[p]=true;
                for(const auto& [n,count]:dimensions.owners[p]) if(count>0 && !visited_n[n]) {
                    visited_n[n]=true;needs.push_back(n);
                }
            }
            int64_t cut_deficit=0;
            for(size_t n=0;n<demand.size();++n) if(visited_n[n]) cut_deficit+=dimensions.left[n];
            for(size_t p=0;p<capacity.size();++p) if(in_Z[p] && st.used_cnt[p]>0 && unit_dim[p]>0) {
                std::vector<bool> visited_b(capacity.size()),visited_c(demand.size());
                std::vector<size_t> parent_b(capacity.size()),parent_c(demand.size()),reagents;
                visited_b[p]=true;
                const auto visit_owners=[&](size_t b) {
                    for(const auto& [c,count]:st.count_owners[b]) if(count>0 && !visited_c[c]) {
                        visited_c[c]=true;parent_c[c]=b;reagents.push_back(c);
                    }
                };
                visit_owners(p);
                for(size_t i=0;i<reagents.size();++i) for(auto nb:edges[reagents[i]]) if(!visited_b[nb]) {
                    visited_b[nb]=true;parent_b[nb]=reagents[i];
                    if(st.used_cnt[nb]<capacity[nb] && (!in_Z[nb] || unit_dim[nb]<unit_dim[p])) {
                        int64_t max_move=capacity[nb]-st.used_cnt[nb];
                        for(auto cur_b=nb;cur_b!=p;) {
                            const auto rc=parent_b[cur_b],src_b=parent_c[rc];
                            max_move=std::min(max_move,st.count_owners[src_b].at(rc));cur_b=src_b;
                        }
                        const auto gain=in_Z[nb] ? unit_dim[p]-unit_dim[nb] : unit_dim[p];
                        const auto step_jump=std::clamp<int64_t>((cut_deficit+gain-1)/gain,1,max_move);
                        const auto step_slack=unit_dim[nb]>0 ? std::clamp<int64_t>(dimensions.remaining[nb]/unit_dim[nb],1,step_jump) : step_jump;
                        std::set<int64_t> steps;
                        for(auto step:{step_slack,step_jump,int64_t{1}}) if(steps.insert(step).second) {
                            auto next_st=st;
                            for(auto cur_b=nb;cur_b!=p;) {
                                const auto rc=parent_b[cur_b],src_b=parent_c[rc];
                                next_st.count_owners[src_b][rc]-=step;next_st.count_owners[cur_b][rc]+=step;cur_b=src_b;
                            }
                            next_st.used_cnt[p]-=step;next_st.used_cnt[nb]+=step;
                            if(!visited_states.contains(next_st.used_cnt)) {
                                if(visited_states.size()>=kMaxVisited) { truncated=true;continue; }
                                visited_states.insert(next_st.used_cnt);
                                if(evaluate(std::move(next_st))) return {};
                            }
                        }
                    }
                    visit_owners(nb);
                }
            }
        }
        // An incomplete search cannot prove that reagents are missing.
        if(truncated) return {};
        for(size_t n=0;n<demand.size();++n) if(best_left[n]>0) return missing(n,best_left[n]);
    }
    if(o.job_type==J::SpinThread)
        return stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return matMatch(b) && (b.spinnable || (b.type==I::CORPSEPIECE && m.isValid() && m.material->flags.is_set(df::material_flags::YARN)));})==0 ? "缺少可纺毛发或羊毛 (可用 0)" : "";

    if(o.job_type == J::PrepareMeal) {
        const int needed=std::clamp<int>(o.mat_type<=0 ? 2 : o.mat_type,2,4);
        int have=0,solid_have=0;
        for(const auto& b : stock.buckets) {
            if(b.type==I::FOOD) continue;
            bool excluded=false;
            if(plotinfo) {
                const auto& k=plotinfo->kitchen;
                for(size_t i=0;i<k.exc_types.size();++i)
                    if(k.exc_types[i].bits.Cook && k.item_types[i]==b.type &&
                       (k.item_subtypes[i]==-1 || k.item_subtypes[i]==b.subtype) &&
                       (k.mat_types[i]==-1 || k.mat_types[i]==b.mat_type) &&
                       (k.mat_indices[i]==-1 || k.mat_indices[i]==b.mat_index)) { excluded=true;break; }
            }
            if(excluded) continue;
            bool cookable=b.type==I::FISH || b.type==I::EGG;
            switch(b.type) {
            case I::MEAT: case I::PLANT: case I::PLANT_GROWTH: case I::SEEDS: case I::DRINK:
            case I::POWDER_MISC: case I::CHEESE: case I::LIQUID_MISC: case I::GLOB: {
                MaterialInfo m(b.mat_type,b.mat_index);
                cookable=m.isValid() && m.material->flags.is_set(df::material_flags::EDIBLE_COOKED);
                break;
            }
            default: break;
            }
            if(cookable) {
                const int stacks=b.stacks>0 ? b.stacks : b.count;
                have+=stacks;
                if(b.type!=I::DRINK && b.type!=I::LIQUID_MISC) solid_have+=stacks;
            }
        }
        if(have<needed) return "缺少可烹饪食材 (可用 " + std::to_string(have) + " / 需要 " + std::to_string(needed) + ")";
        if(solid_have==0) return "缺少固体可烹饪食材 (可用 0 / 需要 1)";
        return {};
    }
    if(o.job_type==J::WeaveCloth || o.job_type==J::SewImage) {
        const int have=stock.countIf([&](const auto& b) {
            if(!matMatch(b)) return false;
            if(o.job_type==J::SewImage && cat.leather) return b.type==I::SKIN_TANNED;
            if(b.type!=I::THREAD || b.spider_web || b.min_dimension<15000) return false;
            MaterialInfo m(b.mat_type,b.mat_index);
            if(cat.plant || cat.cloth) return m.isValid() && m.material->flags.is_set(df::material_flags::THREAD_PLANT);
            if(cat.silk) return m.isValid() && m.material->flags.is_set(df::material_flags::SILK);
            if(cat.yarn) return m.isValid() && m.material->flags.is_set(df::material_flags::YARN);
            return true;
        });
        if(have==0) return cat.leather ? "缺少皮革 (可用 0)" : "缺少对应线材 (可用 0)";
        if(o.job_type==J::SewImage && stock.countIf([](const auto& b){
            if(!b.empty || b.has_sewn_image) return false;
            switch(b.type) {
            case I::ARMOR: case I::SHOES: case I::HELM: case I::GLOVES: case I::PANTS:
            case I::BAG: case I::BOX: case I::BACKPACK: case I::QUIVER: case I::SHIELD: break;
            default: return false;
            }
            MaterialInfo m(b.mat_type,b.mat_index);
            return m.isValid() && (m.isAnyCloth() || m.material->flags.is_set(df::material_flags::LEATHER));
        })==0) return "缺少可缝图目标物品 (可用 0)";
        return {};
    }
    if(o.job_type==J::PrepareRawFish) return stock.count(I::FISH_RAW)==0 ? "缺少生鱼 (可用 0)" : "";
    if(o.job_type==J::CutGems) return stock.count(I::ROUGH,o.mat_type,o.mat_index)==0 ? "缺少对应宝石原石 (可用 0)" : "";
    if(o.job_type==J::CutGlass) return stock.count(I::ROUGH,o.mat_type,o.mat_index)==0 ? "缺少对应玻璃原坯 (可用 0)" : "";
    const auto decorationTarget=[](const auto& b,bool ammo,bool furniture,bool finished_goods,bool weapons) {
        switch(b.type) {
        case I::AMMO: return ammo;
        case I::FLOODGATE: case I::HATCH_COVER: case I::GRATE: case I::DOOR: case I::CATAPULTPARTS:
        case I::BALLISTAPARTS: case I::BOLT_THROWER_PARTS: case I::TRAPPARTS: case I::BED:
        case I::TRACTION_BENCH: case I::WINDOW: case I::CHAIR: case I::TABLE: case I::COFFIN:
        case I::STATUE: case I::SLAB: case I::QUERN: case I::MILLSTONE: case I::ARMORSTAND:
        case I::WEAPONRACK: case I::CABINET: case I::ANVIL: case I::BUCKET: case I::BIN: case I::BOX:
        case I::BAG: case I::SIEGEAMMO: case I::BARREL: case I::BALLISTAARROWHEAD: case I::PIPE_SECTION:
        case I::CAGE: case I::ANIMALTRAP: return furniture;
        case I::CHAIN: case I::FLASK: case I::GOBLET: case I::INSTRUMENT: case I::TOY: case I::ARMOR:
        case I::SHOES: case I::HELM: case I::GLOVES: case I::FIGURINE: case I::AMULET: case I::SCEPTER:
        case I::CROWN: case I::RING: case I::EARRING: case I::BRACELET: case I::GEM: case I::TOTEM:
        case I::PANTS: case I::BACKPACK: case I::QUIVER: case I::SPLINT: case I::CRUTCH: case I::BOOK: return finished_goods;
        case I::TOOL: {
            auto* def=static_cast<df::itemdef_toolst*>(Items::getSubtypeDef(I::TOOL,b.subtype));
            if(!def || def->flags.is_set(df::tool_flags::UNIMPROVABLE) || def->flags.is_set(df::tool_flags::INCOMPLETE_ITEM)) return false;
            return def->flags.is_set(df::tool_flags::FURNITURE) ? furniture : finished_goods;
        }
        case I::WEAPON: case I::SHIELD: case I::TRAPCOMP: return weapons;
        default: return false;
        }
    };
    if(o.job_type==J::EncrustWithGems || o.job_type==J::EncrustWithGlass || o.job_type==J::EncrustWithStones) {
        if(stock.countIf([&](const auto& b){
            if(b.type!=I::SMALLGEM || !matMatch(b)) return false;
            if(o.mat_type>=0 || o.job_type==J::EncrustWithGems) return true;
            MaterialInfo m(b.mat_type,b.mat_index);
            return m.isValid() && m.material->flags.is_set(o.job_type==J::EncrustWithGlass ? df::material_flags::IS_GLASS : df::material_flags::IS_STONE);
        })==0) return "缺少对应镶嵌宝石或玻璃 (可用 0)";
        const auto ef=o.specflag.encrust_flags;
        const bool any_group=ef.whole==0;
        return stock.countIf([&](const auto& b){return decorationTarget(b,any_group || ef.bits.ammo,any_group || ef.bits.furniture,any_group || ef.bits.finished_goods,false);})==0 ? "缺少可镶嵌目标物品 (可用 0)" : "";
    }
    if(o.job_type==J::EngraveSlab) return stock.countIf([&](const auto& b){return b.type==I::SLAB && !b.engraved_slab && matMatch(b);})==0 ? "缺少空白石碑坯 (可用 0)" : "";
    if(o.job_type==J::CollectWebs) return stock.countIf([](const auto& b){return b.type==I::THREAD && b.spider_web && b.min_dimension>=10;})==0 ? "缺少未采集蛛网 (可用 0)" : "";
    if(o.job_type==J::DyeThread || o.job_type==J::DyeCloth) {
        if(stock.material(I::POWDER_MISC,df::material_flags::IS_DYE)==0) return "缺少染料 (可用 0)";
        return stock.countIf([&](const auto& b){return o.job_type==J::DyeThread ? b.type==I::THREAD && !b.spider_web && b.min_dimension>=15000 : b.type==I::CLOTH && b.min_dimension>=10000;})==0 ? "缺少待染线材或布料 (可用 0)" : "";
    }
    if(o.job_type==J::MakeLye || o.job_type==J::MakePotashFromAsh || o.job_type==J::MakePotashFromLye) {
        if(o.job_type==J::MakePotashFromLye) {
            if(stock.count(I::LIQUID_MISC,df::builtin_mats::LYE)==0) return "缺少碱液 (可用 0)";
        } else if(stock.count(I::BAR,df::builtin_mats::ASH)==0) return "缺少灰烬 (可用 0)";
        if(o.job_type==J::MakeLye) {
            if(stock.countIf([](const auto& b){return b.type==I::BUCKET && b.empty;})==0) return "缺少空桶 (可用 0)";
        }
        return {};
    }
    if(o.job_type==J::MakeCheese) {
        return stock.countIf([](const auto& b){
            MaterialInfo m(b.mat_type,b.mat_index);
            return b.type==I::LIQUID_MISC && m.isValid() && std::any_of(m.material->reaction_product.id.begin(),m.material->reaction_product.id.end(),[](auto id){return id && *id=="CHEESE_MAT";});
        })==0 ? "缺少可制奶酪乳液 (可用 0)" : "";
    }
    if(o.job_type==J::ExtractMetalStrands) {
        return stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::BOULDER && m.inorganic && !m.inorganic->thread_metal.mat_index.empty() && (o.mat_index<0 || b.mat_index==o.mat_index);})==0 ? "缺少可抽丝矿石 (可用 0)" : "";
    }
    if(o.job_type==J::MeltMetalObject) {
        if(stock.countIf([](const auto& b){return b.melt;})==0) return "缺少待熔炼金属物品 (可用 0)";
        if(!magma && stock.count(I::BAR,df::builtin_mats::COAL)==0) return "缺少燃料木炭/焦炭 (可用 0)";
        return {};
    }
    if(o.job_type==J::MillPlants || o.job_type==J::ProcessPlants || o.job_type==J::ProcessPlantsBarrel || o.job_type==J::ProcessPlantsVial || o.job_type==J::ExtractFromPlants) {
        const int have=stock.countIf([&](const auto& b){
            if(b.type!=I::PLANT || !matMatch(b)) return false;
            MaterialInfo m(b.mat_type,b.mat_index);
            if(!m.plant) return false;
            const auto& idx=m.plant->material_defs.idx;
            using P=df::plant_material_def;
            switch(o.job_type) {
            case J::MillPlants: return idx[P::mill]!=-1;
            case J::ProcessPlants: return idx[P::thread]!=-1;
            case J::ProcessPlantsBarrel: return idx[P::extract_barrel]!=-1;
            case J::ProcessPlantsVial: return idx[P::extract_vial]!=-1;
            default: return idx[P::extract_still_vial]!=-1;
            }
        });
        if(have==0) return "缺少对应可加工植物 (可用 0)";
        if(o.job_type==J::MillPlants && stock.countIf(isEmptyBag)==0) return "缺少空袋 (可用 0)";
        if(o.job_type==J::ProcessPlantsBarrel && stock.countIf([](const auto& b){return b.food_storage && b.empty;})==0) return "缺少空食物容器 (可用 0)";
        if((o.job_type==J::ProcessPlantsVial || o.job_type==J::ExtractFromPlants) && stock.countIf(isEmptyGlassVial)==0) return "缺少空玻璃瓶 (可用 0)";
        return {};
    }
    if(o.job_type==J::ExtractFromRawFish || o.job_type==J::ExtractFromLandAnimal) {
        if(stock.countIf([&](const auto& b){return b.type==(o.job_type==J::ExtractFromRawFish ? I::FISH_RAW : I::VERMIN) && hasCreatureExtract(b);})==0) return "缺少含提取物的生鱼或小动物 (可用 0)";
        return stock.countIf(isEmptyGlassVial)==0 ? "缺少空玻璃瓶 (可用 0)" : "";
    }
    if(o.job_type==J::ButcherAnimal) return stock.countIf([](const auto& b){return (b.type==I::CORPSE || b.type==I::CORPSEPIECE) && b.unbutchered;})==0 ? "缺少未屠宰尸体或残骸 (可用 0)" : "";
    if(o.job_type==J::MakeTotem) return stock.countIf([&](const auto& b){return b.type==I::CORPSEPIECE && b.skull && matMatch(b);})==0 ? "缺少头骨 (可用 0)" : "";
    if(o.job_type==J::CollectSand) return stock.countIf(isEmptyBag)==0 ? "缺少空袋 (可用 0)" : "";
    if(o.job_type==J::MilkCreature) return stock.countIf([](const auto& b){return b.type==I::BUCKET && b.empty;})==0 ? "缺少空桶 (可用 0)" : "";
    if(o.job_type==J::CatchLiveLandAnimal) return stock.countIf([](const auto& b){return b.type==I::ANIMALTRAP && b.empty;})==0 ? "缺少空捕兽笼 (可用 0)" : "";
    if(o.job_type==J::DyeLeather || o.job_type==J::MixDye) {
        if(stock.material(I::POWDER_MISC,df::material_flags::IS_DYE)<(o.job_type==J::MixDye ? 2 : 1)) return "缺少足量染料";
        if(o.job_type==J::DyeLeather) return stock.countIf([&](const auto& b){return b.type==I::SKIN_TANNED && matMatch(b);})==0 ? "缺少皮革 (可用 0)" : "";
        return stock.countIf(isEmptyBag)==0 ? "缺少空袋 (可用 0)" : "";
    }
    if(ceramicOrder(o)) {
        MaterialInfo mat(o.mat_type,o.mat_index);
        const bool raw_clay=std::any_of(mat.material->reaction_product.id.begin(),mat.material->reaction_product.id.end(),[](auto id){return id && *id=="FIRED_MAT";});
        if(stock.countIf([&](const auto& b){
            if(b.type!=I::BOULDER) return false;
            MaterialInfo m(b.mat_type,b.mat_index);
            if(!m.isValid()) return false;
            const auto& rp=m.material->reaction_product;
            if(raw_clay) return matMatch(b) && std::any_of(rp.id.begin(),rp.id.end(),[](auto id){return id && *id=="FIRED_MAT";});
            const auto n=std::min({rp.id.size(),rp.material.mat_type.size(),rp.material.mat_index.size()});
            for(size_t i=0;i<n;++i)
                if(rp.id[i] && *rp.id[i]=="FIRED_MAT" && rp.material.mat_type[i]==o.mat_type && (o.mat_index<0 || rp.material.mat_index[i]==o.mat_index)) return true;
            return false;
        })==0) return "缺少对应黏土原石 (可用 0)";
        if(!magma && stock.count(I::BAR,df::builtin_mats::COAL)==0) return "缺少燃料木炭/焦炭 (可用 0)";
        return {};
    }
    if(glassOrder(o)) {
        using M=df::builtin_mats;
        if(o.mat_type==M::GLASS_GREEN || o.mat_type==M::GLASS_CLEAR) {
            if(stock.countIf([](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::POWDER_MISC && m.inorganic && m.inorganic->flags.is_set(df::inorganic_flags::SOIL_SAND);})==0) return "缺少沙子 (可用 0)";
        } else if(stock.material(I::ROUGH,df::material_flags::CRYSTAL_GLASSABLE)==0) return "缺少可制水晶玻璃原石 (可用 0)";
        if(o.mat_type!=M::GLASS_GREEN && stock.count(I::BAR,M::PEARLASH)==0) return "缺少珍珠灰 (可用 0)";
        if(!magma && stock.count(I::BAR,M::COAL)==0) return "缺少燃料木炭/焦炭 (可用 0)";
        return {};
    }
    if((cat.leather || (!metalOrder(o) && (o.job_type==J::MakeBackpack || o.job_type==J::MakeQuiver))) && stock.countIf([&](const auto& b){return b.type==I::SKIN_TANNED && matMatch(b);})==0) return "缺少皮革 (可用 0)";
    if((cat.cloth || cat.silk || cat.yarn) && stock.countIf([&](const auto& b) { MaterialInfo m(b.mat_type,b.mat_index); return b.type==I::CLOTH && matMatch(b) && m.isValid() && m.matches(category); })==0) return "缺少对应布料 (可用 0)";
    if(cat.bone && stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::CORPSEPIECE && matMatch(b) && m.isValid() && m.material->flags.is_set(df::material_flags::BONE);})==0) return "缺少骨头 (可用 0)";
    if(cat.shell && stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::CORPSEPIECE && matMatch(b) && m.isValid() && m.material->flags.is_set(df::material_flags::SHELL);})==0) return "缺少对应工艺原料 (可用 0)";
    if(cat.tooth && stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::CORPSEPIECE && matMatch(b) && m.isValid() && m.material->flags.is_set(df::material_flags::TOOTH);})==0) return "缺少对应工艺原料 (可用 0)";
    if(cat.horn && stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::CORPSEPIECE && matMatch(b) && m.isValid() && m.material->flags.is_set(df::material_flags::HORN);})==0) return "缺少对应工艺原料 (可用 0)";
    if(cat.pearl && stock.countIf([&](const auto& b){MaterialInfo m(b.mat_type,b.mat_index);return b.type==I::CORPSEPIECE && matMatch(b) && m.isValid() && m.material->flags.is_set(df::material_flags::PEARL);})==0) return "缺少对应工艺原料 (可用 0)";
    if(!metalOrder(o) && (o.job_type==J::ConstructCatapultParts || o.job_type==J::ConstructBallistaParts || o.job_type==J::ConstructBoltThrowerParts || o.job_type==J::AssembleSiegeAmmo) &&
       stock.countIf([&](const auto& b){return b.type==I::WOOD && matMatch(b);})==0) return "缺少原木 (可用 0)";
    const auto skill=orderSkill(o);
    if(!metalOrder(o) && !glassOrder(o) && !ceramicOrder(o) && category.whole==0 && (skill==df::job_skill::CARVE_STONE || skill==df::job_skill::CUT_STONE || skill==df::job_skill::STONECRAFT || skill==df::job_skill::MASONRY || o.job_type==J::ConstructMechanisms) &&
       stock.countIf([&](const auto& b){
           MaterialInfo m(b.mat_type,b.mat_index);
           return b.type==I::BOULDER && m.isValid() && m.material->flags.is_set(df::material_flags::IS_STONE) && (o.mat_index<0 || b.mat_index==o.mat_index);
       })==0) return "缺少对应石料 (可用 0)";
    if(o.job_type == J::SmeltOre && stock.countIf([&](const auto& b) {
        MaterialInfo m(b.mat_type,b.mat_index);
        return b.type==I::BOULDER && m.inorganic && !m.inorganic->metal_ore.mat_index.empty() &&
               (o.mat_type<0 || o.mat_type==b.mat_type) && (o.mat_index<0 || o.mat_index==b.mat_index);
    })==0) return "缺少对应矿石 (可用 0)";
    const bool forge = metalOrder(o) && o.job_type != J::SmeltOre && o.job_type != J::ExtractMetalStrands && o.job_type != J::MeltMetalObject && o.job_type != J::CustomReaction;
    if(forge && stock.count(I::BAR,0,o.mat_index)==0) return "缺少对应金属锭 (可用 0)";
    if((forge || o.job_type==J::SmeltOre || o.job_type==J::MeltMetalObject) && !magma && stock.count(I::BAR,df::builtin_mats::COAL)==0) return "缺少燃料木炭/焦炭 (可用 0)";
    if((o.job_type==J::StudWith || o.job_type==J::DecorateWith) && stock.countIf([&](const auto& b){return decorationTarget(b,true,true,true,true);})==0) return "缺少可装饰目标物品 (可用 0)";
    return {};
}

df::manager_order* findOrder(int id) {
    for(auto o:world->manager_orders.all) if(o && o->id==id) return o;
    return nullptr;
}
void appendOrder(df::manager_order* o,int amount,OrderFrequency frequency=OrderFrequency::OneTime) {
    o->id=world->manager_orders.manager_order_next_id++;
    o->amount_total=o->amount_left=std::clamp(amount,1,static_cast<int>(std::numeric_limits<int16_t>::max()));
    o->frequency=static_cast<df::workquota_frequency_type>(frequency);
    o->status.whole=0;
    world->manager_orders.all.push_back(o);
}
constexpr std::array<int,7> uniformIndex={6,5,1,0,2,3,4};
constexpr std::array<df::job_type,11> equipJobs={df::job_type::MakeWeapon,df::job_type::MakeShield,df::job_type::MakeHelm,df::job_type::MakeArmor,df::job_type::MakePants,df::job_type::MakeGloves,df::job_type::MakeShoes,df::job_type::MakeQuiver,df::job_type::MakeBackpack,df::job_type::MakeFlask,df::job_type::MakeAmmo};
constexpr std::array<df::item_type,11> equipTypes={df::item_type::WEAPON,df::item_type::SHIELD,df::item_type::HELM,df::item_type::ARMOR,df::item_type::PANTS,df::item_type::GLOVES,df::item_type::SHOES,df::item_type::QUIVER,df::item_type::BACKPACK,df::item_type::FLASK,df::item_type::AMMO};
struct Recipe {
    df::job_type job=df::job_type::NONE;
    int16_t subtype=-1;
    int16_t mt=-1;
    int32_t mi=-1;
    df::job_material_category category;
    auto key() const { return std::tuple{job,subtype,mt,mi,category.whole}; }
};
df::armor_properties* armorProps(df::item_type type,int subtype) {
    auto def=Items::getSubtypeDef(type,subtype);
    if(!def) return nullptr;
    switch(type) {
    case df::item_type::ARMOR: return &static_cast<df::itemdef_armorst*>(def)->props;
    case df::item_type::HELM: return &static_cast<df::itemdef_helmst*>(def)->props;
    case df::item_type::PANTS: return &static_cast<df::itemdef_pantsst*>(def)->props;
    case df::item_type::GLOVES: return &static_cast<df::itemdef_glovesst*>(def)->props;
    case df::item_type::SHOES: return &static_cast<df::itemdef_shoesst*>(def)->props;
    default: return nullptr;
    }
}
bool legalMaterial(df::item_type type,int subtype,const MaterialInfo& mat) {
    if(!mat.isValid()) return false;
    const auto has=[&](df::material_flags f){ return mat.material->flags.is_set(f); };
    if(type==df::item_type::QUIVER || type==df::item_type::BACKPACK) return has(df::material_flags::LEATHER);
    if(type==df::item_type::FLASK) return has(df::material_flags::LEATHER) || has(df::material_flags::IS_METAL);
    if(type==df::item_type::WEAPON) {
        auto def=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(type,subtype));
        if(!def) return false;
        if(def->flags.is_set(df::weapon_flags::TRAINING) || trainingWeapon(subtype)) return has(df::material_flags::WOOD);
        if(diggingWeapon(subtype)) return has(df::material_flags::IS_METAL) && has(df::material_flags::ITEMS_DIGGER);
        return def->skill_ranged!=df::job_skill::NONE ? has(df::material_flags::ITEMS_WEAPON_RANGED) || has(df::material_flags::WOOD) || has(df::material_flags::BONE) : has(df::material_flags::ITEMS_WEAPON);
    }
    if(type==df::item_type::AMMO) return has(df::material_flags::ITEMS_AMMO) || has(df::material_flags::WOOD) || has(df::material_flags::BONE);
    if(type==df::item_type::SHIELD) return has(df::material_flags::ITEMS_ARMOR) || has(df::material_flags::WOOD) || has(df::material_flags::LEATHER);
    if(auto p=armorProps(type,subtype)) {
        return (p->flags.is_set(df::armor_general_flags::METAL) && has(df::material_flags::ITEMS_ARMOR)) ||
               (p->flags.is_set(df::armor_general_flags::SOFT) && mat.isAnyCloth()) ||
               (p->flags.is_set(df::armor_general_flags::LEATHER) && has(df::material_flags::LEATHER)) ||
               (p->flags.is_set(df::armor_general_flags::HARD) && (has(df::material_flags::BONE) || has(df::material_flags::SHELL)));
    }
    return false;
}
const std::vector<int16_t>* entitySubtypes(df::historical_entity* entity,int slot) {
    if(!entity) return nullptr;
    switch(slot) {
    case 0: return &entity->resources.weapon_type;
    case 1: return &entity->resources.shield_type;
    case 2: return &entity->resources.helm_type;
    case 3: return &entity->resources.armor_type;
    case 4: return &entity->resources.pants_type;
    case 5: return &entity->resources.gloves_type;
    case 6: return &entity->resources.shoes_type;
    case 10: return &entity->resources.ammo_type;
    default: return nullptr;
    }
}
bool recipeFor(int slot,int subtype,int mt,int mi,df::entity_material_category material_class,
               df::uniform_indiv_choice choice,const Stock& stock,Recipe& result) {
    using C=df::entity_material_category;
    const auto type=equipTypes[slot];
    auto entity=df::historical_entity::find(plotinfo->civ_id);
    auto allowed=entitySubtypes(entity,slot);
    if(slot==0 && entity) {
        if(material_class==C::Pick) allowed=&entity->resources.digger_type;
        else if(material_class==C::Wood && !choice.bits.ranged) allowed=&entity->resources.training_weapon_type;
    }
    if(subtype==-1 && allowed) {
        for(auto candidate:*allowed) {
            if(!Items::getSubtypeDef(type,candidate)) continue;
            if(slot==0) {
                auto weapon=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(type,candidate));
                if(material_class==C::Pick) {subtype=candidate;break;}
                if(weapon->flags.is_set(df::weapon_flags::TRAINING)) {
                    if(material_class==C::Wood) {subtype=candidate;break;}
                    continue;
                }
                const bool ranged=weapon->skill_ranged!=df::job_skill::NONE;
                const bool want_ranged=(choice.bits.ranged && !choice.bits.melee) || material_class==C::WeaponRanged;
                if(want_ranged!=ranged) continue;
            }
            subtype=candidate;
            break;
        }
    }
    if(allowed && (subtype<0 || (std::find(allowed->begin(),allowed->end(),subtype)==allowed->end() &&
        !(slot==0 && (trainingWeapon(subtype) || diggingWeapon(subtype)))))) return false;
    if(allowed && !Items::getSubtypeDef(type,subtype)) return false;
    if(slot==0 && material_class==C::Pick && !diggingWeapon(subtype)) return false;
    result={}; result.job=equipJobs[slot]; result.subtype=subtype;
    if(mt>=0 && (mt!=0 || mi>=0)) {
        MaterialInfo mat(mt,mi);
        if(!legalMaterial(type,subtype,mat)) return false;
        result.mt=mt; result.mi=mi;
        return true;
    }
    const auto setCategory=[&](uint32_t category){result.category.whole=category;};
    switch(material_class) {
    case C::Leather: setCategory(df::job_material_category::mask_leather); break;
    case C::Clothing: case C::Cloth: case C::PlantFiber: setCategory(df::job_material_category::mask_cloth); break;
    case C::Silk: setCategory(df::job_material_category::mask_silk); break;
    case C::Wool: setCategory(df::job_material_category::mask_yarn); break;
    case C::Wood: setCategory(df::job_material_category::mask_wood); break;
    case C::Bone: setCategory(df::job_material_category::mask_bone); break;
    case C::None:
        if(slot==0 && trainingWeapon(subtype)) setCategory(df::job_material_category::mask_wood);
        else if(slot>=7 && slot<=9) setCategory(df::job_material_category::mask_leather);
        else if(auto p=armorProps(type,subtype); p && !p->flags.is_set(df::armor_general_flags::METAL)) {
            setCategory(p->flags.is_set(df::armor_general_flags::SOFT) ? df::job_material_category::mask_cloth : df::job_material_category::mask_leather);
        }
        break;
    case C::Armor: case C::WeaponMelee: case C::WeaponRanged: case C::Ammo: case C::AmmoMetal: case C::Pick: break;
    default: return false;
    }
    if(result.category.whole) {
        // Category specifications still have to describe a producible item subtype.
        if(slot==7 || slot==8) return result.category.bits.leather;
        if(slot==9) return result.category.bits.leather;
        if(slot==0) {
            auto def=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(type,subtype));
            return def && ((result.category.bits.wood && (def->skill_ranged!=df::job_skill::NONE || (def->flags.is_set(df::weapon_flags::TRAINING) || trainingWeapon(subtype)))) || (result.category.bits.bone && def->skill_ranged!=df::job_skill::NONE));
        }
        if(slot==1 || slot==10) return result.category.bits.wood || (slot==10 && result.category.bits.bone) || (slot==1 && result.category.bits.leather);
        const auto p=armorProps(type,subtype);
        return p && ((result.category.bits.leather && p->flags.is_set(df::armor_general_flags::LEATHER)) ||
                     ((result.category.bits.cloth || result.category.bits.silk || result.category.bits.yarn) && p->flags.is_set(df::armor_general_flags::SOFT)) ||
                     (result.category.bits.bone && p->flags.is_set(df::armor_general_flags::HARD)));
    }
    // Prefer on-hand military metal; use iron when all eligible bars are absent.
    for(const char* token:{"INORGANIC:STEEL","INORGANIC:IRON","INORGANIC:BRONZE","INORGANIC:COPPER","INORGANIC:BISMUTH_BRONZE"}) {
        MaterialInfo mat;
        if(mat.find(token) && legalMaterial(type,subtype,mat) && stock.count(df::item_type::BAR,mat.type,mat.index)>0) {
            result.mt=mat.type; result.mi=mat.index; return true;
        }
    }
    for(const auto& b:stock.buckets) {
        if(b.type!=df::item_type::BAR || b.mat_type!=0 || b.count<=0) continue;
        MaterialInfo mat(b.mat_type,b.mat_index);
        if(legalMaterial(type,subtype,mat)) {result.mt=mat.type;result.mi=mat.index;return true;}
    }
    MaterialInfo iron;
    if(!iron.find("INORGANIC:IRON") || !legalMaterial(type,subtype,iron)) return false;
    result.mt=iron.type; result.mi=iron.index;
    return true;
}
using RecipeKey=decltype(Recipe{}.key());
struct EquipTarget {
    int squad=-1,unit=-1,slot=-1,position=-1,histfig=-1;
    bool operator==(const EquipTarget&) const = default;
    auto key() const { return std::tuple{squad,unit,slot,position,histfig}; }
};
struct Need {
    Recipe recipe;
    int count;
    EquipTarget target;
    const df::squad_uniform_spec* uniform=nullptr;
    const df::squad_ammo_spec* ammo=nullptr;
    int hand=0; // 1 = right, 2 = left; zero for non-glove demands.
    bool craftable=false;
    int free_count=0;
    WorldCoord free_pos;
    int pending_count=0;
    std::vector<int> assigned_items{};
};
int ammoBatchYield(const Recipe& recipe) {
    if(recipe.category.bits.bone) return 5;
    MaterialInfo mat(recipe.mt,recipe.mi);
    return mat.isValid() && mat.material->flags.is_set(df::material_flags::BONE) ? 5 : 25;
}
int batchYield(const Recipe& recipe) {
    if(recipe.job==df::job_type::MakeAmmo) return ammoBatchYield(recipe);
    // Gloves have two independent channels, each yielding one item per batch.
    if(recipe.job==df::job_type::MakeShoes) return 2;
    return 1;
}
int64_t jobCount(const Need& need,const std::vector<Need>& needs) {
    std::array<int64_t,3> counts{};
    for(const auto& other:needs) {
        if(other.target==need.target && other.recipe.key()==need.recipe.key()) counts[other.hand]+=other.count;
    }
    if(need.recipe.job==df::job_type::MakeGloves) return std::max(counts[1],counts[2]);
    const int yield=batchYield(need.recipe);
    return (counts[0]+yield-1)/yield;
}
Recipe orderRecipe(const df::manager_order& order) {
    return {order.job_type,order.item_subtype,order.mat_type,order.mat_index,order.material_category};
}
struct EquipReservation {
    EquipTarget target;
    const df::manager_order* order;
    RecipeKey recipe;
};
// Simulation-thread state only; no fields or tags are written into native orders.
std::map<int,EquipReservation> equip_reservations;
const df::world* reservation_world=nullptr;
int reservation_site=-1;
void pruneReservations() {
    const int site=World::GetCurrentSiteId();
    if(reservation_world!=world || reservation_site!=site) equip_reservations.clear();
    reservation_world=world; reservation_site=site;
    std::unordered_map<int,df::manager_order*> live;
    for(auto order:world->manager_orders.all) if(order && !(order->amount_total>0 && order->amount_left<=0)) live.emplace(order->id,order);
    std::erase_if(equip_reservations,[&](const auto& entry){
        const auto it=live.find(entry.first);
        if(it==live.end() || it->second!=entry.second.order || orderRecipe(*it->second).key()!=entry.second.recipe) return true;
        auto squad=df::squad::find(entry.second.target.squad);
        if(!squad || squad->entity_id!=plotinfo->group_id) return true;
        const auto& target=entry.second.target;
        if(target.slot==10) return false;
        if(target.position<0 || static_cast<size_t>(target.position)>=squad->positions.size()) return true;
        const auto pos=squad->positions[target.position];
        if(!pos || pos->occupant<0 || pos->occupant!=target.histfig) return true;
        const auto hf=df::historical_figure::find(pos->occupant);
        return target.unit>=0 && (!hf || hf->unit_id!=target.unit);
    });
}

std::string recipeSummary(const Recipe& r,int slot) {
    ItemTypeInfo type(equipTypes[slot],r.subtype);
    std::string material;
    if(r.mt>=0) material=DF2UTF(MaterialInfo(r.mt,r.mi).toString());
    else if(r.category.bits.leather) material="皮革";
    else if(r.category.bits.wood) material="木制";
    else if(r.category.bits.bone) material="骨制";
    else if(r.category.bits.silk) material="丝绸";
    else if(r.category.bits.yarn) material="纱线";
    else material="布制";
    return material+" "+DF2UTF(type.toString());
}
df::unit* soldierUnit(df::squad_position* position) {
    auto hf=df::historical_figure::find(position->occupant);
    return hf ? df::unit::find(hf->unit_id) : nullptr;
}
bool matchesUniformProperties(const df::squad_uniform_spec& spec,df::item_type slot_type,int subtype,int mt,int mi) {
    if(spec.item_subtype>=0 && spec.item_subtype!=subtype) return false;
    if(spec.mattype>=0 && spec.mattype!=mt) return false;
    if(spec.matindex>=0 && spec.matindex!=mi) return false;
    MaterialInfo mat(mt,mi);
    if(!mat.isValid()) return false;
    const auto has=[&](df::material_flags f){return mat.material->flags.is_set(f);};
    using C=df::entity_material_category;
    switch(spec.material_class) {
    case C::Leather: if(!has(df::material_flags::LEATHER)) return false; break;
    case C::Clothing: if(!mat.isAnyCloth() && !has(df::material_flags::LEATHER)) return false; break;
    case C::Cloth: if(!mat.isAnyCloth()) return false; break;
    case C::PlantFiber: if(!has(df::material_flags::THREAD_PLANT)) return false; break;
    case C::Silk: if(!has(df::material_flags::SILK)) return false; break;
    case C::Wool: if(!has(df::material_flags::YARN)) return false; break;
    case C::Wood: if(!has(df::material_flags::WOOD)) return false; break;
    case C::Bone: if(!has(df::material_flags::BONE)) return false; break;
    case C::Armor: case C::WeaponMelee: case C::WeaponRanged: case C::AmmoMetal: case C::Pick:
        if(!has(df::material_flags::IS_METAL)) return false;
        break;
    case C::Ammo: if(!has(df::material_flags::IS_METAL) && !has(df::material_flags::WOOD) && !has(df::material_flags::BONE)) return false; break;
    case C::None: break;
    default: return false;
    }
    if(spec.material_class==C::Pick && slot_type==df::item_type::WEAPON && !diggingWeapon(subtype)) return false;
    if(slot_type==df::item_type::WEAPON && (spec.indiv_choice.bits.melee || spec.indiv_choice.bits.ranged)) {
        auto def=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(slot_type,subtype));
        if(!def) return false;
        const bool ranged=def->skill_ranged!=df::job_skill::NONE;
        if(ranged && !spec.indiv_choice.bits.ranged) return false;
        if(!ranged && !spec.indiv_choice.bits.melee) return false;
    }
    return true;
}
bool matchesUniform(const df::squad_uniform_spec& spec,df::item* item,df::item_type slot_type) {
    if(item->getType()!=slot_type) return false;
    if(spec.item>=0) return spec.item==item->id;
    return matchesUniformProperties(spec,slot_type,item->getSubtype(),item->getMaterial(),item->getMaterialIndex());
}
bool matchesHand(df::item* item,int hand) {
    if(hand==0) return true;
    const int handedness=item->getGloveHandedness() & 3;
    return handedness==0 || handedness==3 || (handedness & hand)!=0;
}
df::item_type needType(const Need& need) { return need.ammo ? need.ammo->item_type : equipTypes[need.target.slot]; }
df::squad_uniform_spec ammoUniform(const df::squad_ammo_spec& ammo) {
    df::squad_uniform_spec spec;
    spec.item_subtype=ammo.item_subtype; spec.mattype=ammo.mattype;
    spec.matindex=ammo.matindex; spec.material_class=ammo.material_class;
    return spec;
}
int soldierRace(const EquipTarget& target) {
    if(auto u=df::unit::find(target.unit)) return u->race;
    if(auto hf=df::historical_figure::find(target.histfig)) return hf->race;
    return plotinfo->race_id;
}
bool armorSlot(int slot) { return slot>=2 && slot<=6; }
bool armorFits(const Need& need,int maker_race) {
    if(!armorSlot(need.target.slot)) return true;
    if(maker_race<0) return false;
    auto unit_raw=df::creature_raw::find(soldierRace(need.target));
    auto maker_raw=df::creature_raw::find(maker_race);
    if(!unit_raw || !maker_raw || unit_raw->adultsize<=0 || maker_raw->adultsize<=0) return false;
    // DFHack Items.cpp getWarMultiplier uses the native armor size tolerance.
    const int64_t size=maker_raw->adultsize;
    return unit_raw->adultsize>=size*6/7 && unit_raw->adultsize<=size*8/7;
}
bool needMatchesItem(const Need& need,df::item* item) {
    if(item->flags.bits.artifact && (!need.uniform || need.uniform->item!=item->id)) return false;
    if(item->getType()!=needType(need) || !matchesHand(item,need.hand) || !armorFits(need,item->getMakerRace())) return false;
    if(need.uniform) return matchesUniform(*need.uniform,item,needType(need));
    if(need.ammo) return matchesUniform(ammoUniform(*need.ammo),item,needType(need));
    return legalMaterial(needType(need),item->getSubtype(),MaterialInfo(item->getMaterial(),item->getMaterialIndex()));
}
// All materials a category order may choose must satisfy the original spec;
// a generic cloth order cannot reserve a particular silk or concrete material.
bool categorySatisfiesSpec(const df::manager_order& order,const Need& need,const df::squad_uniform_spec* spec) {
    using C=df::entity_material_category;
    using M=df::job_material_category;
    const uint32_t wood=M::mask_wood | M::mask_wood2;
    const uint32_t cloth=M::mask_cloth | M::mask_silk | M::mask_yarn;
    uint32_t allowed=0;
    const auto type=needType(need);
    const int subtype=order.item_subtype;
    if(type==df::item_type::QUIVER || type==df::item_type::BACKPACK || type==df::item_type::FLASK) allowed=M::mask_leather;
    else if(type==df::item_type::SHIELD) allowed=wood | M::mask_leather;
    else if(type==df::item_type::AMMO) allowed=wood | M::mask_bone;
    else if(type==df::item_type::WEAPON) {
        auto def=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(type,subtype));
        if(!def) return false;
        if(trainingWeapon(subtype) || def->flags.is_set(df::weapon_flags::TRAINING)) allowed=wood;
        else if(!diggingWeapon(subtype) && def->skill_ranged!=df::job_skill::NONE) allowed=wood | M::mask_bone;
    } else if(auto props=armorProps(type,subtype)) {
        if(props->flags.is_set(df::armor_general_flags::SOFT)) allowed |= cloth;
        if(props->flags.is_set(df::armor_general_flags::LEATHER)) allowed |= M::mask_leather;
        if(props->flags.is_set(df::armor_general_flags::HARD)) allowed |= M::mask_bone | M::mask_shell;
    }
    if(spec) {
        if(spec->item>=0 || spec->mattype>=0 || spec->matindex>=0 ||
           (spec->item_subtype>=0 && spec->item_subtype!=subtype)) return false;
        switch(spec->material_class) {
        case C::None: break;
        case C::Leather: allowed &= M::mask_leather; break;
        case C::Clothing: allowed &= cloth | M::mask_leather; break;
        case C::Cloth: allowed &= cloth; break;
        case C::PlantFiber: allowed &= M::mask_cloth; break;
        case C::Silk: allowed &= M::mask_silk; break;
        case C::Wool: allowed &= M::mask_yarn; break;
        case C::Wood: allowed &= wood; break;
        case C::Bone: allowed &= M::mask_bone; break;
        case C::Ammo: allowed &= wood | M::mask_bone; break;
        default: return false;
        }
        if(type==df::item_type::WEAPON && (spec->indiv_choice.bits.melee || spec->indiv_choice.bits.ranged)) {
            auto def=static_cast<df::itemdef_weaponst*>(Items::getSubtypeDef(type,subtype));
            const bool ranged=def && def->skill_ranged!=df::job_skill::NONE;
            if((ranged && !spec->indiv_choice.bits.ranged) || (!ranged && !spec->indiv_choice.bits.melee)) return false;
        }
    }
    return order.material_category.whole!=0 && (order.material_category.whole & ~allowed)==0;
}
bool orderSatisfiesSpec(const df::manager_order& order,const Need& need,int hand) {
    const auto type=needType(need);
    if(!armorFits(need,order.specdata.race>=0 ? order.specdata.race : plotinfo->race_id)) return false;
    if(order.job_type!=equipJobs[need.target.slot] || hand!=need.hand ||
       (order.item_type!=df::item_type::NONE && order.item_type!=type) ||
       !order.reaction_name.empty() || order.specflag.whole || (order.items && !order.items->elements.empty())) return false;
    if((need.target.slot<7 || need.target.slot==10) && !Items::getSubtypeDef(type,order.item_subtype)) return false;
    auto ammo=need.ammo ? ammoUniform(*need.ammo) : df::squad_uniform_spec{};
    const auto spec=need.uniform ? need.uniform : need.ammo ? &ammo : nullptr;
    if(spec && spec->item>=0) return false;
    if(order.mat_type>=0) {
        MaterialInfo mat(order.mat_type,order.mat_index);
        if(!legalMaterial(type,order.item_subtype,mat) || (order.material_category.whole && !mat.matches(order.material_category))) return false;
        return !spec || matchesUniformProperties(*spec,type,order.item_subtype,order.mat_type,order.mat_index);
    }
    return categorySatisfiesSpec(order,need,spec);
}
bool wornRole(df::inv_item_role_type mode) {
    using R=df::inv_item_role_type;
    return mode==R::Weapon || mode==R::Worn || mode==R::Flask || mode==R::Strapped;
}
struct FreeEquipmentPool {
    struct Entry { df::item* item; int left; };
    std::vector<Entry> entries;
    explicit FreeEquipmentPool(const Stock& stock) {
        std::unordered_set<int> assigned,explicit_artifacts;
        for(auto squad:world->squads.all) if(squad) {
            for(auto pos:squad->positions) if(pos) {
                for(const auto& specs:pos->equipment.uniform) for(auto spec:specs) if(spec) {
                    assigned.insert(spec->assigned.begin(),spec->assigned.end());
                    if(squad->entity_id==plotinfo->group_id && pos->occupant>=0 && spec->item>=0)
                        explicit_artifacts.insert(spec->item);
                }
                assigned.insert(pos->equipment.quiver); assigned.insert(pos->equipment.backpack); assigned.insert(pos->equipment.flask);
            }
            for(auto spec:squad->ammo.ammunition) if(spec) assigned.insert(spec->assigned.begin(),spec->assigned.end());
        }
        for(auto item:stock.available_items) {
            if(!assigned.contains(item->id) && std::find(equipTypes.begin(),equipTypes.end(),item->getType())!=equipTypes.end())
                entries.push_back({item,std::max(0,item->getStackSize())});
        }
        for(int id:explicit_artifacts) {
            auto item=df::item::find(id);
            if(!item || !item->flags.bits.artifact || assigned.contains(id) || unavailable(item,true) || Items::getHolderUnit(item)) continue;
            const auto pos=Items::getPosition(item);
            if(!pos.isValid() || !Maps::isValidTilePos(pos.x,pos.y,pos.z)) continue;
            bool stored=false;
            for(auto container=Items::getContainer(item);container;container=Items::getContainer(container))
                if(unavailable(container) || Items::getHolderUnit(container)) { stored=true;break; }
            if(!stored && std::find(equipTypes.begin(),equipTypes.end(),item->getType())!=equipTypes.end())
                entries.push_back({item,std::max(0,item->getStackSize())});
        }
    }
};
// All demands remain in one graph. Unlock owned items, free physical stock,
// target reservations, then general pending output. An augmenting path never
// empties a saturated supply, so later stages preserve physical coverage.
void allocatePending(std::vector<Need>& needs,const std::vector<df::manager_order*>* new_orders=nullptr,
                     const FreeEquipmentPool* free=nullptr) {
    pruneReservations();
    struct Supply { df::item* item; const df::manager_order* order; int hand,stage; int64_t capacity; };
    std::vector<Supply> supply;
    using Soldier=std::tuple<int,int,int,int>;
    const auto soldier=[](const EquipTarget& t){return Soldier{t.squad,t.unit,t.position,t.histfig};};
    std::map<int,std::set<Soldier>> owned;
    std::set<Soldier> scanned;
    if(free) for(const auto& need:needs) if(need.target.slot<10 && scanned.insert(soldier(need.target)).second) {
        const auto& t=need.target;
        auto squad=df::squad::find(t.squad);
        auto pos=squad->positions[t.position];
        for(const auto& specs:pos->equipment.uniform) for(auto spec:specs) if(spec)
            for(int id:spec->assigned) owned[id].insert(soldier(t));
        for(int id:{pos->equipment.quiver,pos->equipment.backpack,pos->equipment.flask})
            if(id>=0) owned[id].insert(soldier(t));
        if(auto u=df::unit::find(t.unit)) for(auto inv:u->inventory)
            if(inv && inv->item && wornRole(inv->mode)) owned[inv->item->id].insert(soldier(t));
    }
    for(const auto& [id,targets]:owned) if(auto item=df::item::find(id)) supply.push_back({item,nullptr,0,0,1});
    if(free) for(const auto& entry:free->entries) supply.push_back({entry.item,nullptr,0,1,entry.left});
    const auto& orders=new_orders ? *new_orders : world->manager_orders.all;
    for(auto order:orders) {
        if(!order || (order->amount_total>0 && order->amount_left<=0)) continue;
        if(std::find(equipJobs.begin(),equipJobs.end(),order->job_type)==equipJobs.end()) continue;
        const int64_t left=order->amount_total==0 && order->amount_left==0 ? 1'000'000 : std::max<int>(0,order->amount_left);
        const int stage=equip_reservations.contains(order->id)?2:3;
        if(order->job_type==df::job_type::MakeGloves) {
            supply.push_back({nullptr,order,1,stage,left});supply.push_back({nullptr,order,2,stage,left});
        } else supply.push_back({nullptr,order,0,stage,left*batchYield(orderRecipe(*order))});
    }
    std::vector<int64_t> demand,capacity;
    for(const auto& need:needs) demand.push_back(need.count);
    for(const auto& s:supply) capacity.push_back(s.capacity);
    EquipmentMatcher matcher(demand,capacity);
    std::vector<std::vector<size_t>> edges(needs.size());
    for(int stage=0;stage<4;++stage) {
        for(size_t n=0;n<needs.size();++n) for(size_t p=0;p<supply.size();++p) {
            const auto& s=supply[p];
            if(s.item) {
                if(s.stage!=stage || !needMatchesItem(needs[n],s.item)) continue;
                if(stage==0 && !owned[s.item->id].contains(soldier(needs[n].target))) continue;
            } else {
                if(!orderSatisfiesSpec(*s.order,needs[n],s.hand)) continue;
                if(s.stage==2) {
                    const bool target=equip_reservations.at(s.order->id).target==needs[n].target;
                    if(!((stage==2 && target) || (stage==3 && !target))) continue;
                } else if(s.stage!=stage) continue;
            }
            edges[n].push_back(p);
        }
        if(stage==0) for(size_t n=0;n<needs.size();++n) {
            const auto rank=[&](size_t p) {
                const auto item=supply[p].item;
                const auto spec=needs[n].uniform;
                if(spec && std::find(spec->assigned.begin(),spec->assigned.end(),item->id)!=spec->assigned.end()) return 0;
                if(auto u=df::unit::find(needs[n].target.unit)) for(auto inv:u->inventory)
                    if(inv && inv->item==item && wornRole(inv->mode)) return 1;
                return 2;
            };
            std::stable_sort(edges[n].begin(),edges[n].end(),[&](auto a,auto b){return rank(a)<rank(b);});
        }
        matcher.extend(edges);
    }
    for(size_t p=0;p<supply.size();++p) for(const auto& [n,count]:matcher.owners[p]) if(count>0) {
        auto& need=needs[n];need.count-=static_cast<int>(count);
        const auto& s=supply[p];
        if(s.order) need.pending_count+=static_cast<int>(count);
        else if(s.stage==0) need.assigned_items.push_back(s.item->id);
        else {
            need.free_count+=static_cast<int>(count);
            if(!need.free_pos.valid()) need.free_pos=coord(Items::getPosition(s.item));
        }
    }
}
using Inventory=std::map<int32_t,df::inv_item_role_type>;
void assignedItem(EquipSlotDiag& d,int id,const Inventory& inventory) {
    auto item=df::item::find(id);
    if(!item) return;
    ++d.assigned_count;
    const auto it=inventory.find(id);
    if(it!=inventory.end() && wornRole(it->second)) ++d.worn_count;
    else if(!d.pending_item_pos.valid()) d.pending_item_pos=coord(Items::getPosition(item));
    if(d.item_summary.empty()) d.item_summary=DF2UTF(Items::getDescription(item));
}
// Collect every uniform demand before matching any of the four supply tiers.
SoldierEquipRow soldierEquipment(df::squad* squad,int position_index,const Stock& stock,std::vector<Need>& needs) {
    const auto position=squad->positions[position_index];
    SoldierEquipRow row;
    row.position_index=position_index; row.histfig_id=position->occupant;
    auto u=soldierUnit(position);
    row.off_site_or_missing=!u || !Units::isActive(u) || Units::isDead(u);
    if(u) {
        row.unit_id=u->id; row.display_name=unitName(u); row.pos=coord(u->pos);
        if(u->job.current_job) row.current_job=DF2UTF(Job::getName(u->job.current_job));
        else row.current_job="Idle";
        const int stress=u->status.current_soul ? u->status.current_soul->personality.stress : 0;
        row.stress_tier=stress>=50000?3:stress>=10000?2:stress< -10000?0:1;
    } else row.display_name="离场或单位不可用";
    for(int slot=0;slot<10;++slot) {
        auto& d=row.slots[slot]; d.slot=static_cast<EquipSlotKind>(slot);
        const EquipTarget target{squad->id,row.unit_id,slot,position_index,position->occupant};
        if(slot<7) {
            for(auto spec:position->equipment.uniform[uniformIndex[slot]]) {
                if(!spec) continue;
                const int required=spec->item<0 && (slot==5 || slot==6) ? 2 : 1;
                d.required_count+=required;
                Recipe recipe;
                const bool craftable=spec->item==-1 && recipeFor(slot,spec->item_subtype,spec->mattype,spec->matindex,spec->material_class,spec->indiv_choice,stock,recipe);
                if(d.spec_summary.empty()) d.spec_summary=craftable ? recipeSummary(recipe,slot) : (spec->item!=-1 ? "指定物品，无法制造替代品" : "当前规格无法自动制造");
                if(slot==5 && spec->item<0) {
                    needs.push_back({recipe,1,target,spec,nullptr,1,craftable,0,{}});
                    needs.push_back({recipe,1,target,spec,nullptr,2,craftable,0,{}});
                } else needs.push_back({recipe,required,target,spec,nullptr,0,craftable,0,{}});
            }
        } else {
            const int id=slot==7?position->equipment.quiver:slot==8?position->equipment.backpack:position->equipment.flask;
            const bool required=slot==7 ? !squad->ammo.ammunition.empty() : slot==8 ? squad->supplies.carry_food>0 : squad->supplies.carry_water>df::squad_water_level_type::NoWater;
            if(required || id>=0) {
                d.required_count=1;
                Recipe recipe;
                const bool craftable=recipeFor(slot,-1,-1,-1,df::entity_material_category::Leather,{},stock,recipe);
                d.spec_summary=craftable ? recipeSummary(recipe,slot) : "当前规格无法自动制造";
                needs.push_back({recipe,1,target,nullptr,nullptr,0,craftable,0,{}});
            }
        }
    }
    return row;
}
SquadAmmoSummary squadAmmo(df::squad* squad,const Stock& stock,std::vector<Need>& needs) {
    SquadAmmoSummary summary;
    std::unordered_set<int> assigned_items;
    for(auto spec:squad->ammo.ammunition) {
        if(!spec) continue;
        ++summary.spec_count;
        summary.total_quota+=std::max(0,spec->amount);
        int assigned=0;
        for(int id:spec->assigned) if(assigned_items.insert(id).second) if(auto item=df::item::find(id)) assigned+=std::max(0,item->getStackSize());
        summary.total_assigned+=assigned;
        const int missing=std::max(0,spec->amount-assigned);
        Recipe recipe;
        const bool craftable=spec->item_type==df::item_type::AMMO && recipeFor(10,spec->item_subtype,spec->mattype,spec->matindex,spec->material_class,{},stock,recipe);
        if(missing) needs.push_back({recipe,missing,{squad->id,-1,10,-1},nullptr,spec,0,craftable,0,{}});
    }
    return summary;
}
struct MilitaryEquipment {
    std::vector<SquadSnapshot> squads;
    std::vector<Need> needs;
};
MilitaryEquipment militaryEquipment(const Stock& stock) {
    MilitaryEquipment result;
    FreeEquipmentPool free(stock);
    for(auto squad:world->squads.all) {
        if(!squad || squad->entity_id!=plotinfo->group_id) continue;
        SquadSnapshot view;
        view.squad_id=squad->id;
        for(size_t i=0;i<squad->positions.size();++i) {
            if(!squad->positions[i] || squad->positions[i]->occupant<0) continue;
            view.soldiers.push_back(soldierEquipment(squad,i,stock,result.needs));
        }
        view.ammo=squadAmmo(squad,stock,result.needs);
        result.squads.push_back(std::move(view));
    }
    allocatePending(result.needs,nullptr,&free);
    // Missing remains a physical diagnosis; only net demand can be crafted.
    struct Coverage { int missing=0,net_missing=0,free_count=0,pending_count=0; bool craftable=false; WorldCoord free_pos; };
    std::map<decltype(EquipTarget{}.key()),Coverage> coverage;
    for(const auto& need:result.needs) {
        auto& c=coverage[need.target.key()];
        c.missing+=need.count+need.pending_count; c.net_missing+=need.count; c.free_count+=need.free_count;
        c.pending_count+=need.pending_count;
        if(need.count>0 && need.craftable) c.craftable=true;
        if(!c.free_pos.valid()) c.free_pos=need.free_pos;
    }
    for(auto& view:result.squads) {
        for(auto& row:view.soldiers) for(int slot=0;slot<10;++slot) {
            auto& d=row.slots[slot];
            const auto& c=coverage[EquipTarget{view.squad_id,row.unit_id,slot,row.position_index,row.histfig_id}.key()];
            Inventory inventory;
            if(auto u=df::unit::find(row.unit_id)) for(auto inv:u->inventory)
                if(inv && inv->item) inventory.emplace(inv->item->id,inv->mode);
            for(const auto& need:result.needs) if(need.target.key()==EquipTarget{view.squad_id,row.unit_id,slot,row.position_index,row.histfig_id}.key())
                for(int id:need.assigned_items) assignedItem(d,id,inventory);
            d.missing_count=c.missing; d.craftable=c.net_missing>0 && c.craftable;
            if(d.required_count==0) d.state=EquipSlotState::Unspecified;
            else if(d.missing_count>0) {d.state=EquipSlotState::Missing;d.item_summary="缺少 "+std::to_string(d.missing_count)+" 件装备";
                if(c.net_missing==0 && c.pending_count>0) d.item_summary+="（已在途生产）";}
            else if(d.worn_count>=d.required_count) d.state=EquipSlotState::Equipped;
            else d.state=EquipSlotState::AssignedPending;
            if(c.free_count>0) {
                if(d.state==EquipSlotState::AssignedPending) d.item_summary="库中有 "+std::to_string(c.free_count)+" 件可领现货，待分配/拾取";
                d.pending_item_pos=c.free_pos;
            }
        }
        auto& ammo=view.ammo;
        const auto& c=coverage[EquipTarget{view.squad_id,-1,10,-1}.key()];
        ammo.total_missing=c.missing; ammo.craftable=c.net_missing>0 && c.craftable;
        ammo.summary="弹药 "+std::to_string(ammo.total_assigned)+" / "+std::to_string(ammo.total_quota);
        if(c.free_count>0) ammo.summary+="（另有库内待领现货 "+std::to_string(c.free_count)+" 支）";
    }
    std::erase_if(result.needs,[](const auto& need){return need.count==0 || !need.craftable;});
    return result;
}

SquadMonthCell monthCell(const df::squad_schedule_entry& entry) {
    SquadMonthCell cell;
    cell.wear_uniform_always=entry.uniform_mode==df::squad_civilian_uniform_type::Regular;
    cell.sleep_mode=entry.sleep_mode;
    if(entry.orders.empty()) {
        cell.duty=cell.wear_uniform_always ? ScheduleDutyType::ReadyStandby : ScheduleDutyType::OffDuty;
        cell.summary=cell.wear_uniform_always ? "战备执勤" : "休整待命";
    } else if(entry.orders.size()==1 && entry.orders.front() && entry.orders.front()->order) {
        auto scheduled=entry.orders.front(); cell.min_count=scheduled->min_count;
        auto order=scheduled->order;
        if(virtual_cast<df::squad_order_trainst>(order)) {cell.duty=ScheduleDutyType::Train; cell.summary="兵营训练";}
        else if(auto defend=virtual_cast<df::squad_order_defend_burrowsst>(order); defend && defend->burrows.size()==1) { cell.duty=ScheduleDutyType::DefendBurrow; cell.primary_target_id=defend->burrows.front(); cell.summary="驻守防区"; }
        else if(auto patrol=virtual_cast<df::squad_order_patrol_routest>(order)) { cell.duty=ScheduleDutyType::PatrolRoute; cell.primary_target_id=patrol->route_id; cell.summary="路线巡逻"; }
        else { cell.duty=ScheduleDutyType::CustomOther; cell.summary="其它日程命令"; }
    } else { cell.duty=ScheduleDutyType::CustomOther; cell.summary="复合日程命令"; }
    return cell;
}
std::shared_ptr<WorkOrdersSnapshot> collectWorkOrders(uint64_t generation, const Stock& stock) {
    const auto start=std::chrono::steady_clock::now();
    auto result=std::make_shared<WorkOrdersSnapshot>(); result->orders_generation=generation;
    auto entity=df::historical_entity::find(plotinfo->group_id);
    if(entity) for(auto assignment:entity->positions.assignments) {
        if(!assignment || assignment->histfig<0) continue;
        auto position=std::find_if(entity->positions.own.begin(),entity->positions.own.end(),[&](auto p){return p && p->id==assignment->position_id;});
        if(position==entity->positions.own.end() || !(*position)->responsibilities[df::entity_position_responsibility::MANAGE_PRODUCTION]) continue;
        auto hf=df::historical_figure::find(assignment->histfig);
        auto manager=hf?df::unit::find(hf->unit_id):nullptr;
        if(!adultCitizen(manager)) continue;
        result->has_appointed_manager=true; result->manager_name=unitName(manager);
        for(auto zone:world->buildings.other.ACTIVITY_ZONE)
            if(zone && zone->type==df::civzone_type::Office && zone->assigned_unit_id==manager->id) result->manager_has_office=true;
        if(result->manager_has_office) break;
    }
    const auto all_shops=shops();
    for(const auto& s:all_shops) {
        WorkshopOptionInfo w;
        w.building_id=s.building->id; w.display_name=DF2UTF(Buildings::getName(s.building));
        w.raw_type_key=s.type==df::building_type::Workshop ? ENUM_KEY_STR(workshop_type,static_cast<df::workshop_type>(s.subtype)) : ENUM_KEY_STR(furnace_type,static_cast<df::furnace_type>(s.subtype));
        w.pos=WorldCoord{s.building->centerx,s.building->centery,s.building->z}; w.min_skill_level=s.profile->min_level; w.max_skill_level=s.profile->max_level;
        w.permitted_worker_count=s.profile->permitted_workers.size(); w.block_general_orders=s.profile->flags.bits.block_general_orders;
        result->workshops.push_back(std::move(w));
    }
    std::unordered_map<int,std::pair<int,int>> job_counts;
    for(auto link=world->jobs.list.next;link;link=link->next) if(auto job=link->item; job && job->order_id>=0) {
        auto& count=job_counts[job->order_id];
        if(job->flags.bits.suspend) ++count.second; else ++count.first;
    }
    std::vector<df::unit*> adults;
    for(auto unit:world->units.active) if(adultCitizen(unit)) adults.push_back(unit);
    result->total_orders=world->manager_orders.all.size();
    for(size_t index=0;index<world->manager_orders.all.size();++index) {
        auto o=world->manager_orders.all[index]; if(!o) continue;
        WorkOrderCard card;
        card.order_id=o->id; card.queue_index=index; card.title=DF2UTF(Job::getManagerOrderName(o));
        card.raw_job_key=ENUM_KEY_STR(job_type,o->job_type); card.reaction_name=o->reaction_name;
        card.amount_total=o->amount_total; card.amount_left=o->amount_left; card.frequency=static_cast<OrderFrequency>(o->frequency);
        card.validated=o->status.bits.validated; card.active=o->status.bits.active; card.workshop_id=o->workshop_id; card.max_workshops=o->max_workshops;
        if(const auto it=job_counts.find(o->id);it!=job_counts.end()) {card.active_job_count=it->second.first;card.suspended_job_count=it->second.second;}
        std::vector<const Shop*> targets;
        for(const auto& s:all_shops) if(compatible(*o,s)) {
            card.compatible_workshop_ids.push_back(s.building->id);
            if(o->workshop_id==-1 || o->workshop_id==s.building->id) targets.push_back(&s);
        }
        if(auto b=df::building::find(o->workshop_id)) {card.workshop_name=DF2UTF(Buildings::getName(b));card.workshop_pos=WorldCoord{b->centerx,b->centery,b->z};}
        for(auto c:o->item_conditions) if(c) {
            OrderItemConditionView view;
            view.compare_key=ENUM_KEY_STR(logic_condition_type,c->compare_type); view.item_key=ENUM_KEY_STR(item_type,c->item_type);
            if(c->mat_type>=0) view.material_key=MaterialInfo(c->mat_type,c->mat_index).getToken();
            view.compare_val=c->compare_val; view.current_stock=conditionStock(*c,stock);
            view.satisfied_hint=view.current_stock>=0 && satisfied(c->compare_type,view.current_stock,c->compare_val);
            const std::string item_summary=c->flags3.bits.food_storage ? "食物容器" : view.item_key;
            view.summary=(c->flags1.bits.empty ? "空的 " : "")+item_summary+" "+view.material_key+" "+view.compare_key+" "+std::to_string(c->compare_val);
            if(!c->reaction_class.empty()) view.summary+=" ("+c->reaction_class+")";
            if(!c->has_material_reaction_product.empty()) view.summary+=" ("+c->has_material_reaction_product+")";
            card.item_conditions.push_back(std::move(view));
        }
        for(auto c:o->order_conditions) if(c) {
            OrderDependencyView view;
            view.target_order_id=c->order_id; view.require_completed=c->condition==df::workquota_order_condition_type::Completed;
            view.satisfied=c->flags.bits.satisfied;
            if(auto target=findOrder(c->order_id)) view.target_title=DF2UTF(Job::getManagerOrderName(target));
            else view.target_title="工单已不存在";
            card.order_dependencies.push_back(std::move(view));
        }
        const auto block=[&](OrderBlockerKind kind,std::string reason){card.board_state=OrderBoardState::Blocked;card.blocker_kind=kind;card.blocker_reason=std::move(reason);};
        if(card.active_job_count>0) card.board_state=OrderBoardState::Executing;
        else if(card.suspended_job_count>0) block(OrderBlockerKind::JobsSuspended,"关联车间制作任务已被挂起");
        else if(!card.validated) {
            card.board_state=OrderBoardState::Unvalidated;
            card.blocker_kind=result->has_appointed_manager?OrderBlockerKind::None:OrderBlockerKind::MissingManager;
            card.blocker_reason=!result->has_appointed_manager?"尚未任命管理员":!result->manager_has_office?"管理员尚未分配办公室，等待审批":"等待管理员审批";
        } else if(!card.active) {
            card.board_state=OrderBoardState::WaitingCondition;
            for(const auto& d:card.order_dependencies) if(!d.satisfied) {card.blocker_reason="等待前置工单："+d.target_title;break;}
            if(card.blocker_reason.empty()) for(const auto& c:card.item_conditions) if(c.current_stock>=0 && !c.satisfied_hint) {card.blocker_reason="等待库存条件："+c.summary;break;}
            if(card.blocker_reason.empty()) card.blocker_reason="等待条件核验或下一周期";
        } else if(targets.empty()) block(OrderBlockerKind::MissingWorkshop,o->workshop_id==-1?"缺少对应的完工车间或熔炉":"绑定车间已失效、未完工或类型不兼容");
        else {
            const auto skill=orderSkill(*o);
            const auto labor=orderLabor(*o);
            std::vector<df::unit*> workers;
            for(auto u:adults) if(labor==df::unit_labor::NONE || u->status.labors[labor]) workers.push_back(u);
            bool can_work=false,can_magma=false;
            for(const auto s:targets) {
                if(o->workshop_id==-1 && s->profile->flags.bits.block_general_orders) continue;
                if(o->workshop_id == -1 && labor!=df::unit_labor::NONE && s->profile->blocked_labors[labor]) continue;
                for(auto u:workers) {
                    const auto& permitted=s->profile->permitted_workers;
                    if(!permitted.empty() && std::find(permitted.begin(),permitted.end(),u->id)==permitted.end()) continue;
                    const int level=skill==df::job_skill::NONE?0:Units::getNominalSkill(u,skill);
                    if(level<s->profile->min_level || level>s->profile->max_level) continue;
                    can_work=true; can_magma |= s->magma;
                }
            }
            if(workers.empty()) block(OrderBlockerKind::NoAssignedLaborer,"没有成年市民开启所需工种："+std::string(ENUM_KEY_STR(unit_labor,labor)));
            else if(!can_work) block(OrderBlockerKind::WorkshopProfileBlocked,"车间通用单限制、工人名单或技能门槛阻止接单");
            else if(auto reason=missingReagent(*o,stock,can_magma);!reason.empty()) block(OrderBlockerKind::MissingReagent,std::move(reason));
            else card.board_state=OrderBoardState::Queued;
        }
        switch(card.board_state) {
        case OrderBoardState::Executing: ++result->executing_count; break;
        case OrderBoardState::Blocked: ++result->blocked_count; break;
        case OrderBoardState::WaitingCondition: ++result->waiting_count; break;
        case OrderBoardState::Unvalidated: ++result->unvalidated_count; break;
        case OrderBoardState::Queued: ++result->queued_count; break;
        }
        result->orders.push_back(std::move(card));
    }
    result->last_orders_collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    return result;
}
std::shared_ptr<const MilitarySnapshot> collectMilitary(uint64_t generation, const Stock& stock) {
    const auto start=std::chrono::steady_clock::now();
    auto result=std::make_shared<MilitarySnapshot>(); result->military_generation=generation;
    result->fortress_group_id=plotinfo->group_id; result->total_world_squads=world->squads.all.size();
    for(auto routine:plotinfo->alerts.routines) result->routine_names.push_back(routine?DF2UTF(routine->name):"未命名班次");
    for(auto b:plotinfo->burrows.list) if(b) result->burrows.push_back({b->id,b->name.empty()?"防区 "+std::to_string(b->id):DF2UTF(b->name)});
    for(auto r:plotinfo->waypoints.routes) if(r) result->patrol_routes.push_back({r->id,r->name.empty()?"路线 "+std::to_string(r->id):DF2UTF(r->name)});
    auto equipment=militaryEquipment(stock);
    for(auto& view:equipment.squads) {
        auto squad=df::squad::find(view.squad_id);
        view.display_name=squad->alias.empty()?DF2UTF(Translation::translateName(&squad->name)):DF2UTF(squad->alias);
        view.cur_routine_idx=squad->cur_routine_idx; view.total_positions=squad->positions.size();
        view.routine_months.resize(result->routine_names.size());
        for(size_t routine=0;routine<view.routine_months.size();++routine) {
            if(routine>=squad->schedule.routine.size() || !squad->schedule.routine[routine]) continue;
            for(size_t month=0;month<kSquadMonthCount;++month) view.routine_months[routine][month]=monthCell(squad->schedule.routine[routine]->month[month]);
        }
        for(auto& row:view.soldiers) {
            ++view.filled_positions;
            for(auto& slot:row.slots) {
                if(slot.state==EquipSlotState::Equipped) ++view.equipped_slots;
                if(slot.state==EquipSlotState::AssignedPending) ++view.pending_pickup_slots;
                if(slot.state==EquipSlotState::Missing) ++view.missing_slots;
                slot.craftable=slot.craftable && std::any_of(equipment.needs.begin(),equipment.needs.end(),[&](const auto& need){
                    return need.count>0 && need.target.squad==view.squad_id && need.target.position==row.position_index && need.target.slot==static_cast<int>(slot.slot);
                });
            }
        }
        view.ammo.craftable=view.ammo.craftable && std::any_of(equipment.needs.begin(),equipment.needs.end(),[&](const auto& need){return need.count>0 && need.target.squad==view.squad_id && need.target.slot==10;});
        int64_t ammo_batches=0,craftable_items=0;
        std::set<std::pair<RecipeKey,decltype(EquipTarget{}.key())>> counted_ammo;
        for(const auto& need:equipment.needs) if(need.target.squad==view.squad_id) {
            // Equipment pieces plus ammunition batches, never bolt count.
            if(need.target.slot==10) {
                if(counted_ammo.emplace(need.recipe.key(),need.target.key()).second) ammo_batches+=jobCount(need,equipment.needs);
            } else craftable_items+=need.count;
        }
        view.craftable_missing_items=static_cast<int32_t>(std::min<int64_t>(craftable_items+ammo_batches,std::numeric_limits<int32_t>::max()));
        if(view.ammo.spec_count>0) view.ammo.summary+="；净需补造 "+std::to_string(ammo_batches)+" 批";
        result->squads.push_back(std::move(view));
    }
    result->last_military_collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    return result;
}
} // namespace

void clearPhase3EquipmentReservations() {
    equip_reservations.clear(); reservation_world=nullptr; reservation_site=-1;
}

std::pair<std::shared_ptr<const WorkOrdersSnapshot>, std::shared_ptr<const MilitarySnapshot>>
collectOrdersAndMilitary(uint64_t orders_generation, uint64_t military_generation) {
    const auto start=std::chrono::steady_clock::now();
    pruneReservations();
    const Stock stock;
    const double stock_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    auto orders=collectWorkOrders(orders_generation,stock);
    orders->last_orders_collect_us+=stock_us; // Charge the shared scan once.
    return {std::move(orders),collectMilitary(military_generation,stock)};
}

bool executePhase3Command(const UiCommand& cmd,DFHack::color_ostream& out) {
    const auto reject=[&](const char* reason){out.printerr("chronicle-ui: {}\n",reason);return false;};
    if(!World::IsSiteLoaded() || !world || !plotinfo) return reject("Phase 3 commands require a loaded fortress site.");
    pruneReservations();
    if(cmd.type>=CommandType::SetSquadRoutine && cmd.type<=CommandType::EnqueueMissingEquipOrders) {
        auto squad=df::squad::find(cmd.squad_id);
        if(!squad || !plotinfo || squad->entity_id!=plotinfo->group_id) return reject("squad does not belong to this fortress.");
        if(cmd.type==CommandType::EnqueueMissingEquipOrders) {
            if(cmd.equip_unit_id< -1) return reject("invalid unit id.");
            if(cmd.equip_slot_kind< -1 || cmd.equip_slot_kind>10) return reject("invalid equipment slot.");
            if(cmd.equip_unit_id>=0 && cmd.equip_slot_kind==10) return reject("ammunition belongs to the squad, not an individual soldier.");
            const Stock stock;
            auto equipment=militaryEquipment(stock);
            const auto target_view=std::find_if(equipment.squads.begin(),equipment.squads.end(),[&](const auto& view){return view.squad_id==squad->id;});
            if(cmd.equip_unit_id>=0 && (target_view==equipment.squads.end() || std::none_of(target_view->soldiers.begin(),target_view->soldiers.end(),[&](const auto& row){return row.unit_id==cmd.equip_unit_id;})))
                return reject("soldier is no longer assigned to this squad.");
            const bool include_ammo=cmd.equip_unit_id==-1 && (cmd.equip_slot_kind==-1 || cmd.equip_slot_kind==10);
            bool changed=false;
            for(auto& need:equipment.needs) {
                if(need.target.squad!=squad->id || need.count<=0) continue;
                if(need.target.slot==10) {if(!include_ammo) continue;}
                else if((cmd.equip_unit_id>=0 && need.target.unit!=cmd.equip_unit_id) || (cmd.equip_slot_kind!=-1 && need.target.slot!=cmd.equip_slot_kind)) continue;
                int64_t jobs=jobCount(need,equipment.needs);
                std::vector<df::manager_order*> created;
                while(jobs>0) {
                    auto order=new df::manager_order;
                    order->job_type=need.recipe.job; order->item_subtype=need.recipe.subtype;
                    order->mat_type=need.recipe.mt; order->mat_index=need.recipe.mi; order->material_category=need.recipe.category;
                    const int amount=static_cast<int>(std::min<int64_t>(jobs,std::numeric_limits<int16_t>::max()));
                    const int race=soldierRace(need.target);
                    if(armorSlot(need.target.slot) && race>=0 && race!=plotinfo->race_id) order->specdata.race=race;
                    appendOrder(order,amount); jobs-=amount; changed=true;
                    created.push_back(order);
                    equip_reservations.emplace(order->id,EquipReservation{need.target,order,need.recipe.key()});
                }
                // Each new glove batch contributes one item to each hand.
                // Allocate its entire output once, with target priority and
                // global matching of surplus, before planning the next order.
                allocatePending(equipment.needs,&created);
            }
            if(!changed) out.print("chronicle-ui: no net craftable equipment shortage after pending work orders.\n");
            return changed;
        }
        if(cmd.routine_idx<0 || static_cast<size_t>(cmd.routine_idx)>=plotinfo->alerts.routines.size() || !plotinfo->alerts.routines[cmd.routine_idx] ||
           static_cast<size_t>(cmd.routine_idx)>=squad->schedule.routine.size() || !squad->schedule.routine[cmd.routine_idx]) return reject("invalid squad routine.");
        if(cmd.type==CommandType::SetSquadRoutine) {
            if(squad->cur_routine_idx==cmd.routine_idx) return false;
            squad->cur_routine_idx=cmd.routine_idx; plotinfo->equipment.update.whole|=0x7ffu; return true;
        }
        if(cmd.schedule_duty==ScheduleDutyType::CustomOther || static_cast<unsigned>(cmd.schedule_duty)>static_cast<unsigned>(ScheduleDutyType::CustomOther)) return reject("unsupported schedule brush.");
        if(cmd.schedule_duty==ScheduleDutyType::DefendBurrow && std::none_of(plotinfo->burrows.list.begin(),plotinfo->burrows.list.end(),[&](auto b){return b && b->id==cmd.schedule_target_id;})) return reject("burrow does not exist in this fortress.");
        if(cmd.schedule_duty==ScheduleDutyType::PatrolRoute && std::none_of(plotinfo->waypoints.routes.begin(),plotinfo->waypoints.routes.end(),[&](auto r){return r && r->id==cmd.schedule_target_id;})) return reject("patrol route does not exist in this fortress.");
        if(!(cmd.months_mask & 0xfffu)) return false;
        const int pos_count=squad->positions.size();
        for(size_t month=0;month<kSquadMonthCount;++month) {
            if(!(cmd.months_mask & (1u<<month))) continue;
            auto& entry=squad->schedule.routine[cmd.routine_idx]->month[month];
            for(auto order:entry.orders) {if(order) {delete order->order;delete order;}}
            entry.orders.clear();
            for(auto assignment:entry.order_assignments) delete assignment;
            entry.order_assignments.clear();
            for(int i=0;i<pos_count;++i) {auto a=new df::squad_month_positionst;a->assigned_order_idx=-1;entry.order_assignments.push_back(a);}
            entry.name.clear();
            entry.uniform_mode=cmd.schedule_duty==ScheduleDutyType::OffDuty?df::squad_civilian_uniform_type::Civilian:df::squad_civilian_uniform_type::Regular;
            entry.sleep_mode=cmd.schedule_duty==ScheduleDutyType::ReadyStandby?df::squad_sleep_option_type::InBarracksAtNeed:df::squad_sleep_option_type::AnywhereAtWill;
            df::squad_order* order=nullptr;
            if(cmd.schedule_duty==ScheduleDutyType::Train) order=df::allocate<df::squad_order_trainst>();
            if(cmd.schedule_duty==ScheduleDutyType::DefendBurrow) {auto d=df::allocate<df::squad_order_defend_burrowsst>();d->burrows.push_back(cmd.schedule_target_id);order=d;}
            if(cmd.schedule_duty==ScheduleDutyType::PatrolRoute) {auto p=df::allocate<df::squad_order_patrol_routest>();p->route_id=cmd.schedule_target_id;order=p;}
            if(order) {
                order->year=*cur_year; order->year_tick=*cur_year_tick;
                auto scheduled=new df::squad_schedule_order;
                scheduled->order=order; scheduled->min_count=std::clamp(cmd.schedule_min_count,1,std::max(1,pos_count)); scheduled->positions.assign(pos_count,false);
                entry.orders.push_back(scheduled);
            }
        }
        plotinfo->equipment.update.whole|=0x7ffu;
        return true;
    }
    if(cmd.type==CommandType::CreateQuickWorkOrder) {
        if(static_cast<unsigned>(cmd.order_frequency)>4) return reject("invalid work order frequency.");
        auto order=new df::manager_order;
        auto product=df::item_type::NONE;
        switch(cmd.order_template) {
        case OrderQuickTemplate::BrewDrinksFromPlants:
            order->job_type=df::job_type::CustomReaction; order->reaction_name="BREW_DRINK_FROM_PLANT"; product=df::item_type::DRINK;
            if(!reactionFor(*order)) {delete order;return reject("BREW_DRINK_FROM_PLANT is not available in this world's raws.");} break;
        case OrderQuickTemplate::PrepareLavishMeals: order->job_type=df::job_type::PrepareMeal;order->mat_type=4;product=df::item_type::FOOD;break;
        case OrderQuickTemplate::MakeCharcoal: order->job_type=df::job_type::MakeCharcoal;product=df::item_type::BAR;break;
        case OrderQuickTemplate::ConstructWoodenBeds: order->job_type=df::job_type::ConstructBed;order->material_category.bits.wood=true;product=df::item_type::BED;break;
        case OrderQuickTemplate::ConstructWoodenBins: order->job_type=df::job_type::ConstructBin;order->material_category.bits.wood=true;product=df::item_type::BIN;break;
        case OrderQuickTemplate::MakeWoodenBarrels: order->job_type=df::job_type::MakeBarrel;order->material_category.bits.wood=true;product=df::item_type::BARREL;break;
        case OrderQuickTemplate::ConstructRockBlocks: order->job_type=df::job_type::ConstructBlocks;order->mat_type=0;product=df::item_type::BLOCKS;break;
        default: delete order; return reject("invalid quick order template.");
        }
        if(cmd.order_threshold>0 && cmd.order_frequency!=OrderFrequency::OneTime) {
            auto c=new df::manager_order_condition_item;
            c->compare_type=df::logic_condition_type::AtMost; c->compare_val=cmd.order_threshold; c->item_type=product;
            if(cmd.order_template==OrderQuickTemplate::MakeCharcoal) c->mat_type=df::builtin_mats::COAL;
            if(cmd.order_template==OrderQuickTemplate::ConstructRockBlocks) c->mat_type=0;
            order->item_conditions.push_back(c);
        }
        appendOrder(order,std::max<int16_t>(1,cmd.order_amount_total),cmd.order_frequency); return true;
    }
    auto order=findOrder(cmd.order_id);
    if(!order) return reject("work order no longer exists; refresh and retry.");
    auto& all=world->manager_orders.all;
    switch(cmd.type) {
    case CommandType::ReorderWorkOrder: {
        auto from=std::find(all.begin(),all.end(),order);
        const auto target=std::clamp(cmd.order_target_index,0,static_cast<int>(all.size())-1);
        if(from-all.begin()==target) return false;
        all.erase(from); all.insert(all.begin()+target,order); return true;
    }
    case CommandType::SetWorkOrderAmountAndFreq: {
        if(static_cast<unsigned>(cmd.order_frequency)>4) return reject("invalid work order frequency.");
        const int min_total=(order->amount_total==0 && cmd.order_amount_total==0) ? 0 : 1;
        const int total=std::max<int>(min_total,cmd.order_amount_total);
        const int done=std::max<int>(0,order->amount_total-order->amount_left);
        order->amount_total=total;order->amount_left=std::clamp(total-done,0,total);order->frequency=static_cast<df::workquota_frequency_type>(cmd.order_frequency);return true;
    }
    case CommandType::SetWorkOrderWorkshop:
        if(cmd.workshop_id!= -1) {
            const auto options=shops();
            if(std::none_of(options.begin(),options.end(),[&](const auto& shop){return shop.building->id==cmd.workshop_id && compatible(*order,shop);})) return reject("workshop is unfinished, missing, or incompatible with this order.");
        }
        order->workshop_id=cmd.workshop_id;order->max_workshops=std::max(0,cmd.max_workshops);return true;
    case CommandType::SetWorkOrderJobsSuspended: {
        bool changed=false;
        for(auto link=world->jobs.list.next;link;link=link->next) if(auto job=link->item;job && job->order_id==cmd.order_id && job->flags.bits.suspend!=cmd.bool_arg) {job->flags.bits.suspend=cmd.bool_arg;changed=true;}
        return changed;
    }
    case CommandType::DuplicateWorkOrder: {
        auto copy=new df::manager_order(*order);
        copy->items=nullptr;copy->item_conditions.clear();copy->order_conditions.clear();
        if(order->items) {
            copy->items=new df::job_reqst;
            for(auto item:order->items->elements) copy->items->elements.push_back(item ? new df::job_item(*item) : nullptr);
        }
        for(auto c:order->item_conditions) if(c) copy->item_conditions.push_back(new df::manager_order_condition_item(*c));
        for(auto c:order->order_conditions) if(c) copy->order_conditions.push_back(new df::manager_order_condition_order(*c));
        appendOrder(copy,order->amount_total,static_cast<OrderFrequency>(order->frequency));
        copy->amount_total=copy->amount_left=order->amount_total;return true;
    }
    case CommandType::RecheckWorkOrder:
        if(!order->item_conditions.empty() && order->status.bits.active) {order->status.bits.active=false;return true;} return false;
    case CommandType::DeleteWorkOrder:
        equip_reservations.erase(order->id);
        all.erase(std::find(all.begin(),all.end(),order));
        for(auto link=world->jobs.list.next;link;link=link->next) if(auto job=link->item;job && job->order_id==cmd.order_id) job->order_id=-1;
        for(auto other:all) if(other) std::erase_if(other->order_conditions,[&](auto condition){if(condition && condition->order_id==cmd.order_id) {delete condition;return true;}return false;});
        for(auto c:order->item_conditions) delete c;
        for(auto c:order->order_conditions) delete c;
        if(order->items) {for(auto item:order->items->elements) delete item;delete order->items;}
        delete order;return true;
    default: return reject("unsupported Phase 3 command.");
    }
}
} // namespace modern_ui
