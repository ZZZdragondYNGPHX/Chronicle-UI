#include "icon_atlas.h"

#include "lodepng.h"
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

namespace modern_ui {

namespace fs = std::filesystem;

namespace {

constexpr size_t iconIndex(IconId id) noexcept {
    return static_cast<size_t>(id);
}

ImTextureID toImTextureId(SDL_Texture* tex) noexcept {
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(tex));
}

struct IconNameEntry {
    std::string_view key;
    IconId id;
};

constexpr std::array<IconNameEntry, static_cast<size_t>(IconId::Count)> kIconKeyTable = {{
    {"dig",            IconId::Dig},
    {"build",          IconId::Build},
    {"mechanism",      IconId::Mechanism},
    {"stockpile",      IconId::Stockpile},
    {"zone",           IconId::Zone},
    {"burrow",         IconId::Burrow},
    {"labor",          IconId::Labor},
    {"orders",         IconId::Orders},
    {"military",       IconId::Military},
    {"layers",         IconId::Layers},
    {"stocks",         IconId::Stocks},
    {"nobles",         IconId::Nobles},
    {"trade",          IconId::Trade},
    {"diplomacy",      IconId::Diplomacy},
    {"missions",       IconId::Missions},
    {"justice",        IconId::Justice},
    {"artifacts",      IconId::Artifacts},
    {"logs",           IconId::Logs},
    {"system_menu",    IconId::SystemMenu},
    {"settings",       IconId::Settings},
    {"glossary",       IconId::Glossary},
    {"play",           IconId::Play},
    {"pause",          IconId::Pause},
    {"speed_fast",     IconId::SpeedFast},
    {"z_up",           IconId::ZUp},
    {"z_down",         IconId::ZDown},
    {"zoom_in",        IconId::ZoomIn},
    {"zoom_out",       IconId::ZoomOut},
    {"population",     IconId::Population},
    {"drink",          IconId::Drink},
    {"food",           IconId::Food},
    {"wood",           IconId::Wood},
    {"fuel",           IconId::Fuel},
    {"bed",            IconId::Bed},
    {"wounded",        IconId::Wounded},
    {"mood_happy",     IconId::MoodHappy},
    {"mood_neutral",   IconId::MoodNeutral},
    {"mood_stressed",  IconId::MoodStressed},
    {"mood_crisis",    IconId::MoodCrisis},
    {"season_spring",  IconId::SeasonSpring},
    {"season_summer",  IconId::SeasonSummer},
    {"season_autumn",  IconId::SeasonAutumn},
    {"season_winter",  IconId::SeasonWinter},
    {"alert_crisis",   IconId::AlertCrisis},
    {"alert_warning",  IconId::AlertWarning},
    {"alert_info",     IconId::AlertInfo},
    {"minimap",        IconId::Minimap},
    {"clear",          IconId::Clear},
    {"cat_terrain",    IconId::CatTerrain},
    {"cat_workshop",   IconId::CatWorkshop},
    {"cat_furnace",    IconId::CatFurnace},
    {"cat_furniture",  IconId::CatFurniture},
    {"cat_doors",      IconId::CatDoors},
    {"cat_farm_road",  IconId::CatFarmRoad},
    {"cat_traps",      IconId::CatTraps},
    {"cat_mechanical", IconId::CatMechanical},
}};

bool lookupIconId(std::string_view key, size_t& out_idx) noexcept {
    for (const auto& entry : kIconKeyTable) {
        if (entry.key == key) {
            out_idx = iconIndex(entry.id);
            return true;
        }
    }
    return false;
}

template <typename EnumT>
struct NamedSpriteEntry {
    std::string_view key;
    EnumT id;
};

constexpr std::array<NamedSpriteEntry<BuildingSpriteId>, static_cast<size_t>(BuildingSpriteId::Count)>
    kBuildingKeyTable = {{
        // 25 挖掘
        {"desig_mine",                BuildingSpriteId::DesigMine},
        {"desig_channel",             BuildingSpriteId::DesigChannel},
        {"desig_up_stair",            BuildingSpriteId::DesigUpStair},
        {"desig_down_stair",          BuildingSpriteId::DesigDownStair},
        {"desig_up_down_stair",       BuildingSpriteId::DesigUpDownStair},
        {"desig_ramp",                BuildingSpriteId::DesigRamp},
        {"desig_chop_trees",          BuildingSpriteId::DesigChopTrees},
        {"desig_gather_plants",       BuildingSpriteId::DesigGatherPlants},
        {"desig_smooth_stone",        BuildingSpriteId::DesigSmoothStone},
        {"desig_engrave_stone",       BuildingSpriteId::DesigEngraveStone},
        {"desig_carve_fortification", BuildingSpriteId::DesigCarveFortification},
        {"desig_carve_track",         BuildingSpriteId::DesigCarveTrack},
        {"desig_traffic_high",        BuildingSpriteId::DesigTrafficHigh},
        {"desig_traffic_normal",      BuildingSpriteId::DesigTrafficNormal},
        {"desig_traffic_low",         BuildingSpriteId::DesigTrafficLow},
        {"desig_traffic_restricted",  BuildingSpriteId::DesigTrafficRestricted},
        {"desig_item_forbid",         BuildingSpriteId::DesigItemForbid},
        {"desig_item_reclaim",        BuildingSpriteId::DesigItemReclaim},
        {"desig_item_dump",           BuildingSpriteId::DesigItemDump},
        {"desig_item_undump",         BuildingSpriteId::DesigItemUndump},
        {"desig_item_melt",           BuildingSpriteId::DesigItemMelt},
        {"desig_item_unmelt",         BuildingSpriteId::DesigItemUnmelt},
        {"desig_item_hide",           BuildingSpriteId::DesigItemHide},
        {"desig_item_unhide",         BuildingSpriteId::DesigItemUnhide},
        {"desig_erase",               BuildingSpriteId::DesigErase},

        // 16 地形
        {"cons_wall",                 BuildingSpriteId::ConsWall},
        {"cons_floor",                BuildingSpriteId::ConsFloor},
        {"cons_ramp",                 BuildingSpriteId::ConsRamp},
        {"cons_up_stair",             BuildingSpriteId::ConsUpStair},
        {"cons_down_stair",           BuildingSpriteId::ConsDownStair},
        {"cons_up_down_stair",        BuildingSpriteId::ConsUpDownStair},
        {"cons_fortification",        BuildingSpriteId::ConsFortification},
        {"cons_track_ns",             BuildingSpriteId::ConsTrackNS},
        {"cons_track_ew",             BuildingSpriteId::ConsTrackEW},
        {"cons_track_nsew",           BuildingSpriteId::ConsTrackNSEW},
        {"cons_track_ne",             BuildingSpriteId::ConsTrackNE},
        {"cons_track_nw",             BuildingSpriteId::ConsTrackNW},
        {"cons_track_se",             BuildingSpriteId::ConsTrackSE},
        {"cons_track_sw",             BuildingSpriteId::ConsTrackSW},
        {"cons_track_ramp_ns",        BuildingSpriteId::ConsTrackRampNS},
        {"cons_track_ramp_ew",        BuildingSpriteId::ConsTrackRampEW},

        // 23 车间
        {"ws_carpenter",              BuildingSpriteId::WsCarpenter},
        {"ws_farmer",                 BuildingSpriteId::WsFarmer},
        {"ws_mason",                  BuildingSpriteId::WsMason},
        {"ws_craftsdwarf",            BuildingSpriteId::WsCraftsdwarf},
        {"ws_jeweler",                BuildingSpriteId::WsJeweler},
        {"ws_metalsmith",             BuildingSpriteId::WsMetalsmith},
        {"ws_magma_forge",            BuildingSpriteId::WsMagmaForge},
        {"ws_bowyer",                 BuildingSpriteId::WsBowyer},
        {"ws_mechanic",               BuildingSpriteId::WsMechanic},
        {"ws_siege",                  BuildingSpriteId::WsSiege},
        {"ws_butcher",                BuildingSpriteId::WsButcher},
        {"ws_leatherworks",           BuildingSpriteId::WsLeatherworks},
        {"ws_tanner",                 BuildingSpriteId::WsTanner},
        {"ws_clothier",               BuildingSpriteId::WsClothier},
        {"ws_fishery",                BuildingSpriteId::WsFishery},
        {"ws_still",                  BuildingSpriteId::WsStill},
        {"ws_loom",                   BuildingSpriteId::WsLoom},
        {"ws_quern",                  BuildingSpriteId::WsQuern},
        {"ws_kennels",                BuildingSpriteId::WsKennels},
        {"ws_kitchen",                BuildingSpriteId::WsKitchen},
        {"ws_ashery",                 BuildingSpriteId::WsAshery},
        {"ws_dyer",                   BuildingSpriteId::WsDyer},
        {"ws_millstone",              BuildingSpriteId::WsMillstone},

        // 7 熔炉
        {"fur_wood",                  BuildingSpriteId::FurWood},
        {"fur_smelter",               BuildingSpriteId::FurSmelter},
        {"fur_glass",                 BuildingSpriteId::FurGlass},
        {"fur_kiln",                  BuildingSpriteId::FurKiln},
        {"fur_magma_smelter",         BuildingSpriteId::FurMagmaSmelter},
        {"fur_magma_glass",           BuildingSpriteId::FurMagmaGlass},
        {"fur_magma_kiln",            BuildingSpriteId::FurMagmaKiln},

        // 17 家具
        {"furn_bed",                  BuildingSpriteId::FurnBed},
        {"furn_table",                BuildingSpriteId::FurnTable},
        {"furn_chair",                BuildingSpriteId::FurnChair},
        {"furn_cabinet",              BuildingSpriteId::FurnCabinet},
        {"furn_box",                  BuildingSpriteId::FurnBox},
        {"furn_coffin",               BuildingSpriteId::FurnCoffin},
        {"furn_armor_stand",          BuildingSpriteId::FurnArmorStand},
        {"furn_weapon_rack",          BuildingSpriteId::FurnWeaponRack},
        {"furn_statue",               BuildingSpriteId::FurnStatue},
        {"furn_well",                 BuildingSpriteId::FurnWell},
        {"furn_archery_target",       BuildingSpriteId::FurnArcheryTarget},
        {"furn_traction_bench",       BuildingSpriteId::FurnTractionBench},
        {"furn_nest_box",             BuildingSpriteId::FurnNestBox},
        {"furn_hive",                 BuildingSpriteId::FurnHive},
        {"furn_bookcase",             BuildingSpriteId::FurnBookcase},
        {"furn_slab",                 BuildingSpriteId::FurnSlab},
        {"furn_trade_depot",          BuildingSpriteId::FurnTradeDepot},

        // 12 门窗
        {"door_door",                 BuildingSpriteId::DoorDoor},
        {"door_floodgate",            BuildingSpriteId::DoorFloodgate},
        {"door_hatch",                BuildingSpriteId::DoorHatch},
        {"door_wall_grate",           BuildingSpriteId::DoorWallGrate},
        {"door_floor_grate",          BuildingSpriteId::DoorFloorGrate},
        {"door_vert_bars",            BuildingSpriteId::DoorVertBars},
        {"door_floor_bars",           BuildingSpriteId::DoorFloorBars},
        {"door_cage",                 BuildingSpriteId::DoorCage},
        {"door_chain",                BuildingSpriteId::DoorChain},
        {"door_support",              BuildingSpriteId::DoorSupport},
        {"door_glass_window",         BuildingSpriteId::DoorGlassWindow},
        {"door_gem_window",           BuildingSpriteId::DoorGemWindow},

        // 4 农田道路桥
        {"farm_plot",                 BuildingSpriteId::FarmPlot},
        {"road_dirt",                 BuildingSpriteId::RoadDirt},
        {"road_paved",                BuildingSpriteId::RoadPaved},
        {"bridge",                    BuildingSpriteId::Bridge},

        // 9 陷阱攻城
        {"trap_lever",                BuildingSpriteId::TrapLever},
        {"trap_pressure_plate",       BuildingSpriteId::TrapPressurePlate},
        {"trap_cage",                 BuildingSpriteId::TrapCage},
        {"trap_stone_fall",           BuildingSpriteId::TrapStoneFall},
        {"trap_weapon",               BuildingSpriteId::TrapWeapon},
        {"trap_track_stop",           BuildingSpriteId::TrapTrackStop},
        {"siege_catapult",            BuildingSpriteId::SiegeCatapult},
        {"siege_ballista",            BuildingSpriteId::SiegeBallista},
        {"siege_bolt_thrower",        BuildingSpriteId::SiegeBoltThrower},

        // 7 机械
        {"mech_gear",                 BuildingSpriteId::MechGear},
        {"mech_horiz_axle",           BuildingSpriteId::MechHorizAxle},
        {"mech_vert_axle",            BuildingSpriteId::MechVertAxle},
        {"mech_water_wheel",          BuildingSpriteId::MechWaterWheel},
        {"mech_windmill",             BuildingSpriteId::MechWindmill},
        {"mech_screw_pump",           BuildingSpriteId::MechScrewPump},
        {"mech_rollers",              BuildingSpriteId::MechRollers},
    }};

constexpr std::array<NamedSpriteEntry<PortraitSpriteId>, static_cast<size_t>(PortraitSpriteId::Count)>
    kPortraitKeyTable = {{
        {"dwarf_miner_m",          PortraitSpriteId::DwarfMinerM},
        {"dwarf_miner_f",          PortraitSpriteId::DwarfMinerF},
        {"dwarf_mason_m",          PortraitSpriteId::DwarfMasonM},
        {"dwarf_mason_f",          PortraitSpriteId::DwarfMasonF},
        {"dwarf_carpenter_m",      PortraitSpriteId::DwarfCarpenterM},
        {"dwarf_carpenter_f",      PortraitSpriteId::DwarfCarpenterF},
        {"dwarf_smith_m",          PortraitSpriteId::DwarfSmithM},
        {"dwarf_smith_f",          PortraitSpriteId::DwarfSmithF},
        {"dwarf_farmer_m",         PortraitSpriteId::DwarfFarmerM},
        {"dwarf_farmer_f",         PortraitSpriteId::DwarfFarmerF},
        {"dwarf_brewer_cook_m",    PortraitSpriteId::DwarfBrewerCookM},
        {"dwarf_brewer_cook_f",    PortraitSpriteId::DwarfBrewerCookF},
        {"dwarf_craft_jeweler_m",  PortraitSpriteId::DwarfCraftJewelerM},
        {"dwarf_craft_jeweler_f",  PortraitSpriteId::DwarfCraftJewelerF},
        {"dwarf_doctor_scholar_m", PortraitSpriteId::DwarfDoctorScholarM},
        {"dwarf_doctor_scholar_f", PortraitSpriteId::DwarfDoctorScholarF},
        {"dwarf_soldier_melee_m",  PortraitSpriteId::DwarfSoldierMeleeM},
        {"dwarf_soldier_melee_f",  PortraitSpriteId::DwarfSoldierMeleeF},
        {"dwarf_marksman_m",       PortraitSpriteId::DwarfMarksmanM},
        {"dwarf_marksman_f",       PortraitSpriteId::DwarfMarksmanF},
        {"dwarf_noble_m",          PortraitSpriteId::DwarfNobleM},
        {"dwarf_noble_f",          PortraitSpriteId::DwarfNobleF},
        {"dwarf_child",            PortraitSpriteId::DwarfChild},
        {"dwarf_baby",             PortraitSpriteId::DwarfBaby},
        {"visitor_human",          PortraitSpriteId::VisitorHuman},
        {"visitor_elf",            PortraitSpriteId::VisitorElf},
        {"hostile_goblin",         PortraitSpriteId::HostileGoblin},
        {"hostile_beast",          PortraitSpriteId::HostileBeast},
        {"animal_dog",             PortraitSpriteId::AnimalDog},
        {"animal_cat",             PortraitSpriteId::AnimalCat},
        {"animal_livestock",       PortraitSpriteId::AnimalLivestock},
        {"animal_fowl_wild",       PortraitSpriteId::AnimalFowlWild},
    }};

constexpr std::array<NamedSpriteEntry<ItemZoneSpriteId>, static_cast<size_t>(ItemZoneSpriteId::Count)>
    kItemZoneKeyTable = {{
        // 32 物品
        {"item_bar",          ItemZoneSpriteId::ItemBar},
        {"item_boulder",      ItemZoneSpriteId::ItemBoulder},
        {"item_ore_economic", ItemZoneSpriteId::ItemOreEconomic},
        {"item_blocks",       ItemZoneSpriteId::ItemBlocks},
        {"item_wood",         ItemZoneSpriteId::ItemWood},
        {"item_charcoal",     ItemZoneSpriteId::ItemCharcoal},
        {"item_food_meal",    ItemZoneSpriteId::ItemFoodMeal},
        {"item_drink_barrel", ItemZoneSpriteId::ItemDrinkBarrel},
        {"item_seeds",        ItemZoneSpriteId::ItemSeeds},
        {"item_plant",        ItemZoneSpriteId::ItemPlant},
        {"item_meat_fish",    ItemZoneSpriteId::ItemMeatFish},
        {"item_cheese_egg",   ItemZoneSpriteId::ItemCheeseEgg},
        {"item_weapon",       ItemZoneSpriteId::ItemWeapon},
        {"item_armor",        ItemZoneSpriteId::ItemArmor},
        {"item_ammo",         ItemZoneSpriteId::ItemAmmo},
        {"item_shield",       ItemZoneSpriteId::ItemShield},
        {"item_furniture",    ItemZoneSpriteId::ItemFurniture},
        {"item_crafts",       ItemZoneSpriteId::ItemCrafts},
        {"item_gem",          ItemZoneSpriteId::ItemGem},
        {"item_coins",        ItemZoneSpriteId::ItemCoins},
        {"item_leather",      ItemZoneSpriteId::ItemLeather},
        {"item_cloth",        ItemZoneSpriteId::ItemCloth},
        {"item_sheet",        ItemZoneSpriteId::ItemSheet},
        {"item_container",    ItemZoneSpriteId::ItemContainer},
        {"item_animals",      ItemZoneSpriteId::ItemAnimals},
        {"item_corpse",       ItemZoneSpriteId::ItemCorpse},
        {"item_refuse",       ItemZoneSpriteId::ItemRefuse},
        {"item_splint",       ItemZoneSpriteId::ItemSplint},
        {"item_thread",       ItemZoneSpriteId::ItemThread},
        {"item_crutch",       ItemZoneSpriteId::ItemCrutch},
        {"item_plaster",      ItemZoneSpriteId::ItemPlaster},
        {"item_soap",         ItemZoneSpriteId::ItemSoap},

        // 10 槽位
        {"slot_weapon",       ItemZoneSpriteId::SlotWeapon},
        {"slot_shield",       ItemZoneSpriteId::SlotShield},
        {"slot_helm",         ItemZoneSpriteId::SlotHelm},
        {"slot_armor",        ItemZoneSpriteId::SlotArmor},
        {"slot_legs",         ItemZoneSpriteId::SlotLegs},
        {"slot_gloves",       ItemZoneSpriteId::SlotGloves},
        {"slot_boots",        ItemZoneSpriteId::SlotBoots},
        {"slot_quiver",       ItemZoneSpriteId::SlotQuiver},
        {"slot_pack",         ItemZoneSpriteId::SlotPack},
        {"slot_flask",        ItemZoneSpriteId::SlotFlask},

        // 24 医疗/关系/排班/动作
        {"med_diagnose",      ItemZoneSpriteId::MedDiagnose},
        {"med_recovery",      ItemZoneSpriteId::MedRecovery},
        {"med_immobilize",    ItemZoneSpriteId::MedImmobilize},
        {"med_dressing",      ItemZoneSpriteId::MedDressing},
        {"med_suture",        ItemZoneSpriteId::MedSuture},
        {"med_crutch",        ItemZoneSpriteId::MedCrutch},
        {"rel_spouse",        ItemZoneSpriteId::RelSpouse},
        {"rel_family",        ItemZoneSpriteId::RelFamily},
        {"rel_lover",         ItemZoneSpriteId::RelLover},
        {"rel_friend",        ItemZoneSpriteId::RelFriend},
        {"rel_deity",         ItemZoneSpriteId::RelDeity},
        {"rel_grudge",        ItemZoneSpriteId::RelGrudge},
        {"duty_off",          ItemZoneSpriteId::DutyOff},
        {"duty_train",        ItemZoneSpriteId::DutyTrain},
        {"duty_defend",       ItemZoneSpriteId::DutyDefend},
        {"duty_patrol",       ItemZoneSpriteId::DutyPatrol},
        {"duty_ready",        ItemZoneSpriteId::DutyReady},
        {"act_focus",         ItemZoneSpriteId::ActFocus},
        {"act_follow",        ItemZoneSpriteId::ActFollow},
        {"act_rename",        ItemZoneSpriteId::ActRename},
        {"act_copy",          ItemZoneSpriteId::ActCopy},
        {"act_suspend",       ItemZoneSpriteId::ActSuspend},
        {"act_deconstruct",   ItemZoneSpriteId::ActDeconstruct},
        {"act_expel",         ItemZoneSpriteId::ActExpel},

        // 23 活动区
        {"zone_meeting",      ItemZoneSpriteId::ZoneMeeting},
        {"zone_bedroom",      ItemZoneSpriteId::ZoneBedroom},
        {"zone_dining",       ItemZoneSpriteId::ZoneDining},
        {"zone_dormitory",    ItemZoneSpriteId::ZoneDormitory},
        {"zone_office",       ItemZoneSpriteId::ZoneOffice},
        {"zone_tomb",         ItemZoneSpriteId::ZoneTomb},
        {"zone_hospital",     ItemZoneSpriteId::ZoneHospital},
        {"zone_temple",       ItemZoneSpriteId::ZoneTemple},
        {"zone_tavern",       ItemZoneSpriteId::ZoneTavern},
        {"zone_library",      ItemZoneSpriteId::ZoneLibrary},
        {"zone_guildhall",    ItemZoneSpriteId::ZoneGuildhall},
        {"zone_pen_pasture",  ItemZoneSpriteId::ZonePenPasture},
        {"zone_pit_pond",     ItemZoneSpriteId::ZonePitPond},
        {"zone_animal_train", ItemZoneSpriteId::ZoneAnimalTrain},
        {"zone_water_source", ItemZoneSpriteId::ZoneWaterSource},
        {"zone_gather_fruit", ItemZoneSpriteId::ZoneGatherFruit},
        {"zone_sand",         ItemZoneSpriteId::ZoneSand},
        {"zone_clay",         ItemZoneSpriteId::ZoneClay},
        {"zone_fishing",      ItemZoneSpriteId::ZoneFishing},
        {"zone_dump",         ItemZoneSpriteId::ZoneDump},
        {"zone_barracks",     ItemZoneSpriteId::ZoneBarracks},
        {"zone_archery",      ItemZoneSpriteId::ZoneArchery},
        {"zone_dungeon",      ItemZoneSpriteId::ZoneDungeon},

        // 7 贵族
        {"noble_mayor",       ItemZoneSpriteId::NobleMayor},
        {"noble_manager",     ItemZoneSpriteId::NobleManager},
        {"noble_bookkeeper",  ItemZoneSpriteId::NobleBookkeeper},
        {"noble_broker",      ItemZoneSpriteId::NobleBroker},
        {"noble_chief_med",   ItemZoneSpriteId::NobleChiefMed},
        {"noble_sheriff",     ItemZoneSpriteId::NobleSheriff},
        {"noble_baron",       ItemZoneSpriteId::NobleBaron},
    }};

template <typename EnumT, size_t N>
bool lookupNamedSprite(const std::array<NamedSpriteEntry<EnumT>, N>& table,
                       std::string_view key,
                       size_t& out_idx) noexcept {
    for (const auto& entry : table) {
        if (entry.key == key) {
            out_idx = static_cast<size_t>(entry.id);
            return true;
        }
    }
    return false;
}

bool containsIcase(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > haystack.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool containsWordIcase(std::string_view haystack, std::string_view word) noexcept {
    if (word.empty() || word.size() > haystack.size()) {
        return false;
    }
    auto isWordChar = [](char c) noexcept {
        return std::isalnum(static_cast<unsigned char>(c)) != 0;
    };
    for (size_t i = 0; i + word.size() <= haystack.size(); ++i) {
        if (i > 0 && isWordChar(haystack[i - 1])) {
            continue;
        }
        const size_t end = i + word.size();
        if (end < haystack.size() && isWordChar(haystack[end])) {
            continue;
        }
        bool match = true;
        for (size_t j = 0; j < word.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(word[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool equalsIcase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

ImU32 tintColor(ImU32 base_col, ImU32 tint) noexcept {
    if (tint == IM_COL32_WHITE) {
        return base_col;
    }
    const ImVec4 b = ImGui::ColorConvertU32ToFloat4(base_col);
    const ImVec4 t = ImGui::ColorConvertU32ToFloat4(tint);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(b.x * t.x, b.y * t.y, b.z * t.z, b.w * t.w));
}

bool isRegularFile(const fs::path& p) noexcept {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && !ec;
}

SDL_Texture* createRgbaTexture(SDL_Renderer* renderer,
                               const unsigned char* rgba,
                               int w,
                               int h) {
    if (renderer == nullptr || rgba == nullptr || w <= 0 || h <= 0) {
        return nullptr;
    }
    SDL_Texture* tex = SDL_CreateTexture(renderer,
                                         SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC,
                                         w,
                                         h);
    if (tex == nullptr) {
        return nullptr;
    }
    if (SDL_UpdateTexture(tex, nullptr, rgba, w * 4) != 0) {
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
    return tex;
}

bool decodePngRgba(const fs::path& png_path,
                   std::vector<unsigned char>& out_rgba,
                   int& out_w,
                   int& out_h) {
    out_rgba.clear();
    out_w = 0;
    out_h = 0;
    if (!isRegularFile(png_path)) {
        return false;
    }
    unsigned w = 0;
    unsigned h = 0;
    const unsigned err = lodepng::decode(out_rgba, w, h, png_path.string());
    if (err != 0 || w == 0 || h == 0 ||
        out_rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
        out_rgba.clear();
        return false;
    }
    out_w = static_cast<int>(w);
    out_h = static_cast<int>(h);
    return true;
}

SDL_Texture* loadPngTexture(SDL_Renderer* renderer,
                            const fs::path& png_path,
                            int& out_w,
                            int& out_h) {
    out_w = 0;
    out_h = 0;
    if (renderer == nullptr) {
        return nullptr;
    }
    std::vector<unsigned char> rgba;
    int w = 0;
    int h = 0;
    if (!decodePngRgba(png_path, rgba, w, h)) {
        return nullptr;
    }
    SDL_Texture* tex = createRgbaTexture(renderer, rgba.data(), w, h);
    if (tex == nullptr) {
        return nullptr;
    }
    out_w = w;
    out_h = h;
    return tex;
}

// 严格在每个单元格内部执行 2x2 预乘 Alpha 盒式下采样，杜绝邻格渗色；
// 单色图集（monochrome_white_transparent=true）将全透明像素 RGB 归一白，
// 彩色图集在每个单元格内部执行 2 轮 8 邻域颜色扩散（保持 alpha==0），消除线性采样边缘泛白
std::vector<unsigned char> downsampleAtlasCellsHalf(const std::vector<unsigned char>& src,
                                                    int src_w,
                                                    int src_h,
                                                    int src_cell,
                                                    bool monochrome_white_transparent) {
    const int dst_w = src_w / 2;
    const int dst_h = src_h / 2;
    const int dst_cell = src_cell / 2;
    std::vector<unsigned char> dst(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4u, 0u);

    const int cols = src_w / src_cell;
    const int rows = src_h / src_cell;
    const size_t cell_pixels = static_cast<size_t>(dst_cell) * static_cast<size_t>(dst_cell);
    std::vector<uint8_t> has_color;
    std::vector<uint8_t> next_has_color;
    std::vector<unsigned char> cell_rgb;
    if (!monochrome_white_transparent) {
        has_color.resize(cell_pixels);
        next_has_color.resize(cell_pixels);
        cell_rgb.resize(cell_pixels * 3u);
    }

    for (int row = 0; row < rows; ++row) {
        const int src_cell_y0 = row * src_cell;
        const int dst_cell_y0 = row * dst_cell;
        for (int col = 0; col < cols; ++col) {
            const int src_cell_x0 = col * src_cell;
            const int dst_cell_x0 = col * dst_cell;
            for (int dy = 0; dy < dst_cell; ++dy) {
                const int sy0 = src_cell_y0 + dy * 2;
                const int sy1 = sy0 + 1;
                const int dst_y = dst_cell_y0 + dy;
                for (int dx = 0; dx < dst_cell; ++dx) {
                    const int sx0 = src_cell_x0 + dx * 2;
                    const int sx1 = sx0 + 1;

                    float a_sum = 0.0f;
                    float r_pre = 0.0f;
                    float g_pre = 0.0f;
                    float b_pre = 0.0f;
                    const int sample_coords[4][2] = {
                        {sx0, sy0}, {sx1, sy0}, {sx0, sy1}, {sx1, sy1}
                    };
                    for (int k = 0; k < 4; ++k) {
                        const size_t sidx = (static_cast<size_t>(sample_coords[k][1]) * static_cast<size_t>(src_w) +
                                             static_cast<size_t>(sample_coords[k][0])) * 4u;
                        const float a = static_cast<float>(src[sidx + 3u]) / 255.0f;
                        a_sum += a;
                        r_pre += (static_cast<float>(src[sidx + 0u]) / 255.0f) * a;
                        g_pre += (static_cast<float>(src[sidx + 1u]) / 255.0f) * a;
                        b_pre += (static_cast<float>(src[sidx + 2u]) / 255.0f) * a;
                    }

                    const float a_out = std::clamp(a_sum * 0.25f, 0.0f, 1.0f);
                    float r_out = monochrome_white_transparent ? 1.0f : 0.0f;
                    float g_out = monochrome_white_transparent ? 1.0f : 0.0f;
                    float b_out = monochrome_white_transparent ? 1.0f : 0.0f;
                    if (a_sum > 1e-6f) {
                        r_out = std::clamp(r_pre / a_sum, 0.0f, 1.0f);
                        g_out = std::clamp(g_pre / a_sum, 0.0f, 1.0f);
                        b_out = std::clamp(b_pre / a_sum, 0.0f, 1.0f);
                    }

                    const size_t didx = (static_cast<size_t>(dst_y) * static_cast<size_t>(dst_w) +
                                         static_cast<size_t>(dst_cell_x0 + dx)) * 4u;
                    const unsigned char rc = static_cast<unsigned char>(std::lround(r_out * 255.0f));
                    const unsigned char gc = static_cast<unsigned char>(std::lround(g_out * 255.0f));
                    const unsigned char bc = static_cast<unsigned char>(std::lround(b_out * 255.0f));
                    const unsigned char ac = static_cast<unsigned char>(std::lround(a_out * 255.0f));
                    dst[didx + 0u] = rc;
                    dst[didx + 1u] = gc;
                    dst[didx + 2u] = bc;
                    dst[didx + 3u] = ac;

                    if (!monochrome_white_transparent) {
                        const size_t cidx = static_cast<size_t>(dy) * static_cast<size_t>(dst_cell) +
                                            static_cast<size_t>(dx);
                        has_color[cidx] = (ac > 0u) ? 1u : 0u;
                    }
                }
            }

            if (!monochrome_white_transparent) {
                for (int pass = 0; pass < 2; ++pass) {
                    next_has_color = has_color;
                    for (int dy = 0; dy < dst_cell; ++dy) {
                        const int dst_y = dst_cell_y0 + dy;
                        for (int dx = 0; dx < dst_cell; ++dx) {
                            const size_t cidx = static_cast<size_t>(dy) * static_cast<size_t>(dst_cell) +
                                                static_cast<size_t>(dx);
                            const size_t didx = (static_cast<size_t>(dst_y) * static_cast<size_t>(dst_w) +
                                                 static_cast<size_t>(dst_cell_x0 + dx)) * 4u;
                            if (has_color[cidx] != 0u) {
                                cell_rgb[cidx * 3u + 0u] = dst[didx + 0u];
                                cell_rgb[cidx * 3u + 1u] = dst[didx + 1u];
                                cell_rgb[cidx * 3u + 2u] = dst[didx + 2u];
                                continue;
                            }

                            int r_acc = 0;
                            int g_acc = 0;
                            int b_acc = 0;
                            int count = 0;
                            for (int oy = -1; oy <= 1; ++oy) {
                                const int ny = dy + oy;
                                if (ny < 0 || ny >= dst_cell) {
                                    continue;
                                }
                                for (int ox = -1; ox <= 1; ++ox) {
                                    if (ox == 0 && oy == 0) {
                                        continue;
                                    }
                                    const int nx = dx + ox;
                                    if (nx < 0 || nx >= dst_cell) {
                                        continue;
                                    }
                                    const size_t ncidx = static_cast<size_t>(ny) * static_cast<size_t>(dst_cell) +
                                                         static_cast<size_t>(nx);
                                    if (has_color[ncidx] == 0u) {
                                        continue;
                                    }
                                    const size_t ndidx =
                                        (static_cast<size_t>(dst_cell_y0 + ny) * static_cast<size_t>(dst_w) +
                                         static_cast<size_t>(dst_cell_x0 + nx)) * 4u;
                                    r_acc += dst[ndidx + 0u];
                                    g_acc += dst[ndidx + 1u];
                                    b_acc += dst[ndidx + 2u];
                                    ++count;
                                }
                            }

                            if (count > 0) {
                                cell_rgb[cidx * 3u + 0u] = static_cast<unsigned char>((r_acc + count / 2) / count);
                                cell_rgb[cidx * 3u + 1u] = static_cast<unsigned char>((g_acc + count / 2) / count);
                                cell_rgb[cidx * 3u + 2u] = static_cast<unsigned char>((b_acc + count / 2) / count);
                                next_has_color[cidx] = 1u;
                            } else {
                                cell_rgb[cidx * 3u + 0u] = dst[didx + 0u];
                                cell_rgb[cidx * 3u + 1u] = dst[didx + 1u];
                                cell_rgb[cidx * 3u + 2u] = dst[didx + 2u];
                            }
                        }
                    }

                    for (int dy = 0; dy < dst_cell; ++dy) {
                        const int dst_y = dst_cell_y0 + dy;
                        for (int dx = 0; dx < dst_cell; ++dx) {
                            const size_t cidx = static_cast<size_t>(dy) * static_cast<size_t>(dst_cell) +
                                                static_cast<size_t>(dx);
                            if (has_color[cidx] == 0u && next_has_color[cidx] != 0u) {
                                const size_t didx = (static_cast<size_t>(dst_y) * static_cast<size_t>(dst_w) +
                                                     static_cast<size_t>(dst_cell_x0 + dx)) * 4u;
                                dst[didx + 0u] = cell_rgb[cidx * 3u + 0u];
                                dst[didx + 1u] = cell_rgb[cidx * 3u + 1u];
                                dst[didx + 2u] = cell_rgb[cidx * 3u + 2u];
                                // 保持 alpha == 0 不变
                            }
                        }
                    }
                    has_color.swap(next_has_color);
                }
            }
        }
    }
    return dst;
}

uint32_t hashTile2D(int x, int y, uint32_t seed) noexcept {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u +
                 static_cast<uint32_t>(y) * 668265263u +
                 seed * 2246822519u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return h ^ (h >> 16u);
}

float tileValueNoise(float x, float y, int period_x, int period_y, uint32_t seed) noexcept {
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const int ix = static_cast<int>(fx);
    const int iy = static_cast<int>(fy);
    const float tx = x - fx;
    const float ty = y - fy;
    const float ux = tx * tx * (3.0f - 2.0f * tx);
    const float uy = ty * ty * (3.0f - 2.0f * ty);

    const int mask_x = period_x - 1;
    const int mask_y = period_y - 1;
    const int x0 = ix & mask_x;
    const int y0 = iy & mask_y;
    const int x1 = (x0 + 1) & mask_x;
    const int y1 = (y0 + 1) & mask_y;

    auto sample = [seed](int gx, int gy) noexcept -> float {
        return static_cast<float>(hashTile2D(gx, gy, seed) & 0xFFFFu) / 65535.0f;
    };

    const float v00 = sample(x0, y0);
    const float v10 = sample(x1, y0);
    const float v01 = sample(x0, y1);
    const float v11 = sample(x1, y1);
    const float vx0 = v00 + (v10 - v00) * ux;
    const float vx1 = v01 + (v11 - v01) * ux;
    return vx0 + (vx1 - vx0) * uy;
}

// 确定性程序化生成 256x256 无缝平铺做旧羊皮纸纤维微纹理（仅轻微有机纸纤与古籍横纹）
SDL_Texture* createProceduralParchmentTexture(SDL_Renderer* renderer) {
    if (renderer == nullptr) {
        return nullptr;
    }
    constexpr int kSize = 256;
    constexpr float kTwoPi = 6.28318530718f;
    std::vector<unsigned char> rgba(static_cast<size_t>(kSize) * static_cast<size_t>(kSize) * 4u, 255u);

    for (int y = 0; y < kSize; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(kSize);
        // 极轻古籍手工抄纸横纹（每 256px 周期 32 道）
        const float laid_line = std::sin(v * kTwoPi * 32.0f) * 0.5f;
        for (int x = 0; x < kSize; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(kSize);
            // 多频周期值噪声（X/Y 各自按 2 的幂严格无缝环绕）
            const float n_broad = tileValueNoise(u * 8.0f,  v * 8.0f,  8,  8,  101u) - 0.5f;
            const float n_mid   = tileValueNoise(u * 16.0f, v * 16.0f, 16, 16, 202u) - 0.5f;
            const float n_fine  = tileValueNoise(u * 64.0f, v * 64.0f, 64, 64, 303u) - 0.5f;
            // 水平拉长纤维感
            const float n_fiber = tileValueNoise(u * 16.0f, v * 64.0f, 16, 64, 404u) - 0.5f;

            // 组合扰动 [-1, 1]，在温暖卷轴基色 #DECBA4 附近做柔和肌理变化（叠加低透明后约 ±2.5%）
            const float grain = n_broad * 0.44f + n_mid * 0.28f + n_fine * 0.16f + n_fiber * 0.12f;
            const float delta = grain * 34.0f + laid_line * 4.5f;

            // 轻微有机暖棕纤维点（低概率，避免噪点感）
            const uint32_t speck_h = hashTile2D(x, y, 707u) & 0xFFu;
            const float speck = (speck_h < 5u) ? -12.0f : ((speck_h > 251u) ? 7.0f : 0.0f);

            const float r = std::clamp(222.0f + delta * 1.00f + speck * 0.90f, 178.0f, 246.0f);
            const float g = std::clamp(203.0f + delta * 0.96f + speck * 0.98f, 158.0f, 234.0f);
            const float b = std::clamp(164.0f + delta * 0.92f + speck * 1.08f, 122.0f, 202.0f);

            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(kSize) + static_cast<size_t>(x)) * 4u;
            rgba[idx + 0u] = static_cast<unsigned char>(std::lround(r));
            rgba[idx + 1u] = static_cast<unsigned char>(std::lround(g));
            rgba[idx + 2u] = static_cast<unsigned char>(std::lround(b));
            rgba[idx + 3u] = 255u;
        }
    }

    return createRgbaTexture(renderer, rgba.data(), kSize, kSize);
}

// 轻量 JSON 游标，仅用于解析 ui_atlas.json 的固定字段
class MiniJsonCursor {
public:
    explicit MiniJsonCursor(std::string_view src) noexcept : src_(src) {}

    void skipWs() noexcept {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_])) != 0) {
            ++pos_;
        }
    }

    bool consume(char ch) noexcept {
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseString(std::string& out) {
        skipWs();
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseInt(int& out) noexcept {
        skipWs();
        if (pos_ >= src_.size()) {
            return false;
        }
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || std::isdigit(static_cast<unsigned char>(src_[pos_])) == 0) {
            return false;
        }
        int64_t val = 0;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])) != 0) {
            val = val * 10 + (src_[pos_] - '0');
            ++pos_;
        }
        out = static_cast<int>(neg ? -val : val);
        return true;
    }

    bool skipValue() {
        skipWs();
        if (pos_ >= src_.size()) {
            return false;
        }
        const char c = src_[pos_];
        if (c == '"') {
            std::string ignored;
            return parseString(ignored);
        }
        if (c == '{') {
            ++pos_;
            if (consume('}')) {
                return true;
            }
            while (true) {
                std::string k;
                if (!parseString(k) || !consume(':') || !skipValue()) {
                    return false;
                }
                if (consume('}')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        if (c == '[') {
            ++pos_;
            if (consume(']')) {
                return true;
            }
            while (true) {
                if (!skipValue()) {
                    return false;
                }
                if (consume(']')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        while (pos_ < src_.size()) {
            const char ch = src_[pos_];
            if (ch == ',' || ch == '}' || ch == ']' || std::isspace(static_cast<unsigned char>(ch)) != 0) {
                return true;
            }
            ++pos_;
        }
        return true;
    }

private:
    std::string_view src_;
    size_t pos_ = 0;
};

struct ParsedAtlasMeta {
    int width = 0;
    int height = 0;
    int cell_size = 0;
    struct GridCoord {
        int col = -1;
        int row = -1;
        bool present = false;
    };
    std::vector<GridCoord> coords;
};

template <typename LookupFn>
bool parseAtlasJson(const fs::path& json_path,
                    size_t slot_count,
                    LookupFn&& lookup_fn,
                    ParsedAtlasMeta& out_meta) {
    out_meta = ParsedAtlasMeta{};
    out_meta.coords.assign(slot_count, ParsedAtlasMeta::GridCoord{});
    std::ifstream file(json_path);
    if (!file.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    const std::string text = ss.str();

    MiniJsonCursor cur(text);
    if (!cur.consume('{')) {
        return false;
    }
    if (cur.consume('}')) {
        return false;
    }

    while (true) {
        std::string key;
        if (!cur.parseString(key) || !cur.consume(':')) {
            return false;
        }
        if (key == "width") {
            if (!cur.parseInt(out_meta.width)) {
                return false;
            }
        } else if (key == "height") {
            if (!cur.parseInt(out_meta.height)) {
                return false;
            }
        } else if (key == "cell_size") {
            if (!cur.parseInt(out_meta.cell_size)) {
                return false;
            }
        } else if (key == "icons") {
            if (!cur.consume('{')) {
                return false;
            }
            if (!cur.consume('}')) {
                while (true) {
                    std::string icon_key;
                    if (!cur.parseString(icon_key) || !cur.consume(':') || !cur.consume('{')) {
                        return false;
                    }
                    int col = -1;
                    int row = -1;
                    if (!cur.consume('}')) {
                        while (true) {
                            std::string field;
                            if (!cur.parseString(field) || !cur.consume(':')) {
                                return false;
                            }
                            if (field == "col") {
                                if (!cur.parseInt(col)) {
                                    return false;
                                }
                            } else if (field == "row") {
                                if (!cur.parseInt(row)) {
                                    return false;
                                }
                            } else if (!cur.skipValue()) {
                                return false;
                            }
                            if (cur.consume('}')) {
                                break;
                            }
                            if (!cur.consume(',')) {
                                return false;
                            }
                        }
                    }
                    size_t slot_idx = 0;
                    if (lookup_fn(icon_key, slot_idx) && slot_idx < slot_count && col >= 0 && row >= 0) {
                        out_meta.coords[slot_idx] = {col, row, true};
                    }
                    if (cur.consume('}')) {
                        break;
                    }
                    if (!cur.consume(',')) {
                        return false;
                    }
                }
            }
        } else if (!cur.skipValue()) {
            return false;
        }

        if (cur.consume('}')) {
            break;
        }
        if (!cur.consume(',')) {
            return false;
        }
    }

    return out_meta.width > 0 && out_meta.height > 0 && out_meta.cell_size > 0;
}

// 无图集时绘制简洁克制的矢量几何图标，保证无头回归测试与离线环境 100% 清晰可读
void drawFallbackVectorIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint) {
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    const float s = std::min(w, h);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = s * 0.34f;
    const float stroke = std::max(1.2f, s * 0.09f);

    switch (id) {
        case IconId::Play:
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.65f, c.y - r * 0.85f),
                                  ImVec2(c.x - r * 0.65f, c.y + r * 0.85f),
                                  ImVec2(c.x + r * 0.90f, c.y),
                                  tint);
            break;
        case IconId::Pause: {
            const float bw = r * 0.42f;
            dl->AddRectFilled(ImVec2(c.x - r * 0.72f, c.y - r * 0.82f),
                              ImVec2(c.x - r * 0.72f + bw, c.y + r * 0.82f), tint, stroke * 0.5f);
            dl->AddRectFilled(ImVec2(c.x + r * 0.72f - bw, c.y - r * 0.82f),
                              ImVec2(c.x + r * 0.72f, c.y + r * 0.82f), tint, stroke * 0.5f);
            break;
        }
        case IconId::SpeedFast:
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.90f, c.y - r * 0.72f),
                                  ImVec2(c.x - r * 0.90f, c.y + r * 0.72f),
                                  ImVec2(c.x + r * 0.05f, c.y),
                                  tint);
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.05f, c.y - r * 0.72f),
                                  ImVec2(c.x - r * 0.05f, c.y + r * 0.72f),
                                  ImVec2(c.x + r * 0.90f, c.y),
                                  tint);
            break;
        case IconId::ZUp:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.25f), ImVec2(c.x, c.y - r * 0.50f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.50f), ImVec2(c.x + r * 0.75f, c.y + r * 0.25f), tint, stroke * 1.1f);
            break;
        case IconId::ZDown:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y - r * 0.25f), ImVec2(c.x, c.y + r * 0.50f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.50f), ImVec2(c.x + r * 0.75f, c.y - r * 0.25f), tint, stroke * 1.1f);
            break;
        case IconId::ZoomIn:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.42f, c.y), ImVec2(c.x + r * 0.42f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.42f), ImVec2(c.x, c.y + r * 0.42f), tint, stroke);
            break;
        case IconId::ZoomOut:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.42f, c.y), ImVec2(c.x + r * 0.42f, c.y), tint, stroke);
            break;
        case IconId::Clear:
            dl->AddLine(ImVec2(c.x - r * 0.65f, c.y - r * 0.65f), ImVec2(c.x + r * 0.65f, c.y + r * 0.65f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x + r * 0.65f, c.y - r * 0.65f), ImVec2(c.x - r * 0.65f, c.y + r * 0.65f), tint, stroke * 1.1f);
            break;
        case IconId::Dig:
        case IconId::CatTerrain:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.75f), ImVec2(c.x + r * 0.55f, c.y - r * 0.55f), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.15f, c.y - r * 0.80f), ImVec2(c.x + r * 0.80f, c.y + r * 0.15f), tint, stroke * 1.2f);
            break;
        case IconId::Build:
        case IconId::CatWorkshop:
        case IconId::CatFurniture:
            dl->AddRect(ImVec2(c.x - r * 0.80f, c.y - r * 0.70f), ImVec2(c.x + r * 0.80f, c.y + r * 0.70f), tint, stroke, 0, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.80f, c.y), ImVec2(c.x + r * 0.80f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.70f), ImVec2(c.x, c.y), tint, stroke);
            break;
        case IconId::Mechanism:
        case IconId::Settings:
        case IconId::CatMechanical:
            dl->AddCircle(c, r * 0.78f, tint, 12, stroke);
            dl->AddCircleFilled(c, r * 0.28f, tint, 10);
            break;
        case IconId::Military:
        case IconId::Burrow: {
            const ImVec2 pts[5] = {
                ImVec2(c.x, c.y - r * 0.88f),
                ImVec2(c.x + r * 0.76f, c.y - r * 0.48f),
                ImVec2(c.x + r * 0.60f, c.y + r * 0.36f),
                ImVec2(c.x, c.y + r * 0.90f),
                ImVec2(c.x - r * 0.60f, c.y + r * 0.36f),
            };
            dl->AddPolyline(pts, 5, tint, ImDrawFlags_Closed, stroke);
            break;
        }
        case IconId::Population:
        case IconId::Labor:
            dl->AddCircle(ImVec2(c.x, c.y - r * 0.40f), r * 0.36f, tint, 12, stroke);
            dl->AddRect(ImVec2(c.x - r * 0.65f, c.y + r * 0.12f), ImVec2(c.x + r * 0.65f, c.y + r * 0.82f), tint, r * 0.30f, ImDrawFlags_RoundCornersTop, stroke);
            break;
        case IconId::AlertCrisis:
        case IconId::AlertWarning:
            dl->AddTriangle(ImVec2(c.x, c.y - r * 0.85f),
                            ImVec2(c.x + r * 0.88f, c.y + r * 0.75f),
                            ImVec2(c.x - r * 0.88f, c.y + r * 0.75f),
                            tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.25f), ImVec2(c.x, c.y + r * 0.25f), tint, stroke);
            dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.50f), stroke * 0.65f, tint);
            break;
        case IconId::AlertInfo:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.35f), stroke * 0.65f, tint);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.05f), ImVec2(c.x, c.y + r * 0.45f), tint, stroke);
            break;
        case IconId::Wounded:
            dl->AddLine(ImVec2(c.x - r * 0.68f, c.y), ImVec2(c.x + r * 0.68f, c.y), tint, stroke * 1.4f);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.68f), ImVec2(c.x, c.y + r * 0.68f), tint, stroke * 1.4f);
            break;
        case IconId::SystemMenu:
        case IconId::Orders:
        case IconId::Logs:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y - r * 0.48f), ImVec2(c.x + r * 0.75f, c.y - r * 0.48f), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y), ImVec2(c.x + r * 0.75f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.48f), ImVec2(c.x + r * 0.75f, c.y + r * 0.48f), tint, stroke);
            break;
        case IconId::Layers:
        case IconId::Minimap:
            dl->AddQuad(ImVec2(c.x, c.y - r * 0.80f),
                        ImVec2(c.x + r * 0.85f, c.y - r * 0.18f),
                        ImVec2(c.x, c.y + r * 0.44f),
                        ImVec2(c.x - r * 0.85f, c.y - r * 0.18f),
                        tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.72f, c.y + r * 0.22f), ImVec2(c.x, c.y + r * 0.76f), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.76f), ImVec2(c.x + r * 0.72f, c.y + r * 0.22f), tint, stroke);
            break;
        default: {
            // 通用克制圆角几何徽标（棱形 + 圆心）
            dl->AddQuad(ImVec2(c.x, c.y - r * 0.82f),
                        ImVec2(c.x + r * 0.82f, c.y),
                        ImVec2(c.x, c.y + r * 0.82f),
                        ImVec2(c.x - r * 0.82f, c.y),
                        tint, stroke);
            dl->AddCircleFilled(c, r * 0.22f, tint, 8);
            break;
        }
    }
}

// 扩展图集缺失时的古籍矢量/色块徽标回退（建筑/蓝图）
void drawFallbackBuildingSprite(ImDrawList* dl,
                                BuildingSpriteId id,
                                ImVec2 p0,
                                ImVec2 p1,
                                ImU32 tint) {
    const float s = std::min(p1.x - p0.x, p1.y - p0.y);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = s * 0.36f;
    const float stroke = std::max(1.2f, s * 0.065f);
    const size_t idx = static_cast<size_t>(id);

    // 依建筑分类选用克制古籍矿物色块底纹
    ImU32 badge_bg = IM_COL32(0xC9, 0xB1, 0x84, 0xD8);
    ImU32 ink = IM_COL32(0x2B, 0x1B, 0x10, 0xFF);
    if (idx <= static_cast<size_t>(BuildingSpriteId::DesigErase)) {
        badge_bg = IM_COL32(0xCA, 0xAE, 0x82, 0xE0); // 挖掘赭黄
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::ConsTrackRampEW)) {
        badge_bg = IM_COL32(0xB8, 0xB1, 0xA2, 0xE0); // 石砌灰褐
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::WsMillstone)) {
        badge_bg = IM_COL32(0xC9, 0xA8, 0x7A, 0xE0); // 车间暖木
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::FurMagmaKiln)) {
        badge_bg = IM_COL32(0xD2, 0x9C, 0x7D, 0xE0); // 熔炉赤赭
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::FurnTradeDepot)) {
        badge_bg = IM_COL32(0xCE, 0xB8, 0x8C, 0xE0); // 家具亚麻
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::DoorGemWindow)) {
        badge_bg = IM_COL32(0xB5, 0xBC, 0xB8, 0xE0); // 门窗冷铁
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::Bridge)) {
        badge_bg = IM_COL32(0xB5, 0xC4, 0x9A, 0xE0); // 农田道路苔绿
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::SiegeBoltThrower)) {
        badge_bg = IM_COL32(0xCE, 0x9D, 0x93, 0xE0); // 陷阱攻城朱砂灰
    } else {
        badge_bg = IM_COL32(0xC2, 0xB0, 0x86, 0xE0); // 机械古铜
    }

    const ImU32 bg_col = tintColor(badge_bg, tint);
    const ImU32 fg_col = tintColor(ink, tint);
    const ImU32 rim_col = tintColor(IM_COL32(0x6E, 0x4E, 0x2A, 0xE8), tint);

    const float pad = std::max(1.5f, s * 0.08f);
    const ImVec2 b0(p0.x + pad, p0.y + pad);
    const ImVec2 b1(p1.x - pad, p1.y - pad);
    const float rad = std::max(1.5f, s * 0.08f);
    dl->AddRectFilled(b0, b1, bg_col, rad);
    dl->AddRect(b0, b1, rim_col, rad, 0, std::max(1.0f, stroke * 0.7f));

    if (idx <= static_cast<size_t>(BuildingSpriteId::DesigErase)) {
        // 挖掘镐头矢量
        dl->AddLine(ImVec2(c.x - r * 0.65f, c.y + r * 0.65f), ImVec2(c.x + r * 0.45f, c.y - r * 0.45f), fg_col, stroke);
        dl->AddLine(ImVec2(c.x - r * 0.15f, c.y - r * 0.72f), ImVec2(c.x + r * 0.72f, c.y + r * 0.15f), fg_col, stroke * 1.25f);
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::ConsTrackRampEW)) {
        // 砖墙矢量
        dl->AddRect(ImVec2(c.x - r * 0.72f, c.y - r * 0.56f), ImVec2(c.x + r * 0.72f, c.y + r * 0.56f), fg_col, 1.0f, 0, stroke);
        dl->AddLine(ImVec2(c.x - r * 0.72f, c.y), ImVec2(c.x + r * 0.72f, c.y), fg_col, stroke * 0.85f);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.56f), ImVec2(c.x, c.y), fg_col, stroke * 0.85f);
        dl->AddLine(ImVec2(c.x - r * 0.36f, c.y), ImVec2(c.x - r * 0.36f, c.y + r * 0.56f), fg_col, stroke * 0.85f);
        dl->AddLine(ImVec2(c.x + r * 0.36f, c.y), ImVec2(c.x + r * 0.36f, c.y + r * 0.56f), fg_col, stroke * 0.85f);
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::WsMillstone)) {
        // 车间屋顶与铁砧
        dl->AddTriangle(ImVec2(c.x, c.y - r * 0.75f), ImVec2(c.x + r * 0.76f, c.y - r * 0.12f),
                        ImVec2(c.x - r * 0.76f, c.y - r * 0.12f), fg_col, stroke);
        dl->AddRect(ImVec2(c.x - r * 0.54f, c.y - r * 0.12f), ImVec2(c.x + r * 0.54f, c.y + r * 0.65f), fg_col, 0.5f, 0, stroke);
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::FurMagmaKiln)) {
        // 熔炉拱门与焰芯
        dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.62f), ImVec2(c.x + r * 0.62f, c.y + r * 0.65f), fg_col, r * 0.25f, ImDrawFlags_RoundCornersTop, stroke);
        dl->AddTriangleFilled(ImVec2(c.x, c.y - r * 0.28f), ImVec2(c.x + r * 0.30f, c.y + r * 0.38f),
                              ImVec2(c.x - r * 0.30f, c.y + r * 0.38f), tintColor(IM_COL32(0x9C, 0x2B, 0x22, 0xFF), tint));
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::FurnTradeDepot)) {
        // 家具方框与脚架
        dl->AddRect(ImVec2(c.x - r * 0.66f, c.y - r * 0.34f), ImVec2(c.x + r * 0.66f, c.y + r * 0.24f), fg_col, 1.0f, 0, stroke);
        dl->AddLine(ImVec2(c.x - r * 0.50f, c.y + r * 0.24f), ImVec2(c.x - r * 0.50f, c.y + r * 0.68f), fg_col, stroke);
        dl->AddLine(ImVec2(c.x + r * 0.50f, c.y + r * 0.24f), ImVec2(c.x + r * 0.50f, c.y + r * 0.68f), fg_col, stroke);
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::DoorGemWindow)) {
        // 拱门与门环
        dl->AddRect(ImVec2(c.x - r * 0.48f, c.y - r * 0.72f), ImVec2(c.x + r * 0.48f, c.y + r * 0.72f), fg_col, r * 0.35f, ImDrawFlags_RoundCornersTop, stroke);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.20f, c.y + r * 0.08f), std::max(1.2f, stroke * 0.75f), fg_col);
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::Bridge)) {
        // 田垄/道路斜纹
        for (int k = -1; k <= 1; ++k) {
            const float dy = static_cast<float>(k) * r * 0.42f;
            dl->AddLine(ImVec2(c.x - r * 0.68f, c.y + dy), ImVec2(c.x + r * 0.68f, c.y + dy), fg_col, stroke);
        }
    } else if (idx <= static_cast<size_t>(BuildingSpriteId::SiegeBoltThrower)) {
        // 陷阱/攻城交叉芒星
        dl->AddTriangle(ImVec2(c.x, c.y - r * 0.72f), ImVec2(c.x + r * 0.70f, c.y + r * 0.58f),
                        ImVec2(c.x - r * 0.70f, c.y + r * 0.58f), fg_col, stroke);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.16f), r * 0.18f, fg_col);
    } else {
        // 机械齿轮
        dl->AddCircle(c, r * 0.64f, fg_col, 12, stroke);
        dl->AddCircleFilled(c, r * 0.22f, fg_col, 8);
    }
}

// 扩展图集缺失时的角色肖像剪影回退
void drawFallbackPortrait(ImDrawList* dl,
                          PortraitSpriteId id,
                          ImVec2 p0,
                          ImVec2 p1,
                          ImU32 tint) {
    const float s = std::min(p1.x - p0.x, p1.y - p0.y);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = s * 0.42f;
    const float stroke = std::max(1.2f, s * 0.055f);
    const size_t idx = static_cast<size_t>(id);

    ImU32 bg = IM_COL32(0xD2, 0xBD, 0x94, 0xFF);
    ImU32 accent = IM_COL32(0x6E, 0x4E, 0x2A, 0xFF);
    if (idx >= static_cast<size_t>(PortraitSpriteId::HostileGoblin) &&
        idx <= static_cast<size_t>(PortraitSpriteId::HostileBeast)) {
        bg = IM_COL32(0xD4, 0xA8, 0x9C, 0xFF);
        accent = IM_COL32(0x9C, 0x2B, 0x22, 0xFF);
    } else if (idx >= static_cast<size_t>(PortraitSpriteId::VisitorHuman) &&
               idx <= static_cast<size_t>(PortraitSpriteId::VisitorElf)) {
        bg = IM_COL32(0xBD, 0xC8, 0xC8, 0xFF);
        accent = IM_COL32(0x26, 0x4E, 0x73, 0xFF);
    } else if (idx >= static_cast<size_t>(PortraitSpriteId::AnimalDog)) {
        bg = IM_COL32(0xC2, 0xCE, 0xAC, 0xFF);
        accent = IM_COL32(0x24, 0x5C, 0x34, 0xFF);
    }

    const ImU32 bg_col = tintColor(bg, tint);
    const ImU32 rim_col = tintColor(accent, tint);
    const ImU32 ink_col = tintColor(IM_COL32(0x2B, 0x1B, 0x10, 0xFF), tint);

    dl->AddRectFilled(p0, p1, bg_col, std::max(1.5f, s * 0.06f));
    dl->AddRect(p0, p1, rim_col, std::max(1.5f, s * 0.06f), 0, stroke);

    if (idx >= static_cast<size_t>(PortraitSpriteId::AnimalDog)) {
        // 动物圆耳轮廓
        dl->AddCircleFilled(ImVec2(c.x - r * 0.36f, c.y - r * 0.36f), r * 0.22f, ink_col, 10);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.36f, c.y - r * 0.36f), r * 0.22f, ink_col, 10);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.04f), r * 0.42f, ink_col, 16);
    } else {
        // 矮人/访客半身剪影
        dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.28f), r * 0.32f, ink_col, 14);
        dl->AddRectFilled(ImVec2(c.x - r * 0.56f, c.y + r * 0.14f),
                          ImVec2(c.x + r * 0.56f, p1.y - stroke),
                          ink_col,
                          r * 0.34f,
                          ImDrawFlags_RoundCornersTop);
        if (idx <= static_cast<size_t>(PortraitSpriteId::DwarfNobleF)) {
            // 矮人标志性短须菱形
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.24f, c.y - r * 0.06f),
                                  ImVec2(c.x + r * 0.24f, c.y - r * 0.06f),
                                  ImVec2(c.x, c.y + r * 0.34f),
                                  rim_col);
        }
    }
}

// 扩展图集缺失时的物品/槽位/医疗/活动区/贵族矢量回退
void drawFallbackItemZoneSprite(ImDrawList* dl,
                                ItemZoneSpriteId id,
                                ImVec2 p0,
                                ImVec2 p1,
                                ImU32 tint) {
    const float s = std::min(p1.x - p0.x, p1.y - p0.y);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = s * 0.34f;
    const float stroke = std::max(1.2f, s * 0.08f);
    const size_t idx = static_cast<size_t>(id);

    const ImU32 ink = tintColor(IM_COL32(0x2B, 0x1B, 0x10, 0xFF), tint);

    if (idx >= static_cast<size_t>(ItemZoneSpriteId::SlotWeapon) &&
        idx <= static_cast<size_t>(ItemZoneSpriteId::SlotFlask)) {
        // 纸娃娃空槽淡墨剪影（直接遵循调用方传入 tint 的透明度与色彩）
        const ImU32 sil = (tint == IM_COL32_WHITE) ? IM_COL32(0x57, 0x3F, 0x28, 0xCC) : tint;
        switch (id) {
            case ItemZoneSpriteId::SlotWeapon:
                dl->AddLine(ImVec2(c.x - r * 0.65f, c.y + r * 0.65f), ImVec2(c.x + r * 0.65f, c.y - r * 0.65f), sil, stroke * 1.2f);
                dl->AddLine(ImVec2(c.x - r * 0.42f, c.y + r * 0.10f), ImVec2(c.x - r * 0.10f, c.y + r * 0.42f), sil, stroke);
                break;
            case ItemZoneSpriteId::SlotShield:
                dl->AddQuad(ImVec2(c.x, c.y - r * 0.80f), ImVec2(c.x + r * 0.68f, c.y - r * 0.25f),
                            ImVec2(c.x, c.y + r * 0.82f), ImVec2(c.x - r * 0.68f, c.y - r * 0.25f), sil, stroke);
                break;
            case ItemZoneSpriteId::SlotHelm:
                dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.58f), ImVec2(c.x + r * 0.62f, c.y + r * 0.48f),
                            sil, r * 0.45f, ImDrawFlags_RoundCornersTop, stroke);
                break;
            case ItemZoneSpriteId::SlotArmor:
                dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.62f), ImVec2(c.x + r * 0.62f, c.y + r * 0.66f), sil, 1.5f, 0, stroke);
                break;
            default:
                dl->AddCircle(c, r * 0.66f, sil, 12, stroke);
                dl->AddCircleFilled(c, r * 0.18f, sil, 8);
                break;
        }
        return;
    }

    if (idx >= static_cast<size_t>(ItemZoneSpriteId::MedDiagnose) &&
        idx <= static_cast<size_t>(ItemZoneSpriteId::MedCrutch)) {
        const ImU32 red = tintColor(IM_COL32(0x9C, 0x2B, 0x22, 0xFF), tint);
        dl->AddLine(ImVec2(c.x - r * 0.70f, c.y), ImVec2(c.x + r * 0.70f, c.y), red, stroke * 1.4f);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.70f), ImVec2(c.x, c.y + r * 0.70f), red, stroke * 1.4f);
        return;
    }

    if (idx >= static_cast<size_t>(ItemZoneSpriteId::ZoneMeeting) &&
        idx <= static_cast<size_t>(ItemZoneSpriteId::ZoneDungeon)) {
        const ImU32 zone_bg = tintColor(IM_COL32(0xBD, 0xC9, 0xB4, 0xD8), tint);
        dl->AddRectFilled(ImVec2(c.x - r * 0.88f, c.y - r * 0.78f), ImVec2(c.x + r * 0.88f, c.y + r * 0.78f), zone_bg, 2.0f);
        dl->AddRect(ImVec2(c.x - r * 0.88f, c.y - r * 0.78f), ImVec2(c.x + r * 0.88f, c.y + r * 0.78f), ink, 2.0f, 0, stroke);
        dl->AddCircleFilled(c, r * 0.24f, ink, 10);
        return;
    }

    if (idx >= static_cast<size_t>(ItemZoneSpriteId::NobleMayor)) {
        // 贵族三尖冠徽标
        const ImU32 gold = tintColor(IM_COL32(0x9E, 0x7B, 0x44, 0xFF), tint);
        const ImVec2 crown[5] = {
            ImVec2(c.x - r * 0.75f, c.y + r * 0.55f),
            ImVec2(c.x - r * 0.65f, c.y - r * 0.45f),
            ImVec2(c.x,             c.y + r * 0.05f),
            ImVec2(c.x + r * 0.65f, c.y - r * 0.45f),
            ImVec2(c.x + r * 0.75f, c.y + r * 0.55f),
        };
        dl->AddPolyline(crown, 5, gold, ImDrawFlags_Closed, stroke * 1.15f);
        dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.56f), stroke * 0.9f, ink, 8);
        return;
    }

    // 物品/关系/排班/动作通用古籍菱形印记
    const ImU32 fill = tintColor(IM_COL32(0xD2, 0xBC, 0x90, 0xD8), tint);
    dl->AddQuadFilled(ImVec2(c.x, c.y - r * 0.82f), ImVec2(c.x + r * 0.82f, c.y),
                      ImVec2(c.x, c.y + r * 0.82f), ImVec2(c.x - r * 0.82f, c.y), fill);
    dl->AddQuad(ImVec2(c.x, c.y - r * 0.82f), ImVec2(c.x + r * 0.82f, c.y),
                ImVec2(c.x, c.y + r * 0.82f), ImVec2(c.x - r * 0.82f, c.y), ink, stroke);
    dl->AddCircleFilled(c, r * 0.22f, ink, 8);
}

void makeCellUv(int col, int row, int cell_sz, int w, int h, ImVec2& out_uv0, ImVec2& out_uv1) noexcept {
    const float inv_w = 1.0f / static_cast<float>(w);
    const float inv_h = 1.0f / static_cast<float>(h);
    const float px0 = static_cast<float>(col * cell_sz);
    const float py0 = static_cast<float>(row * cell_sz);
    const float cell = static_cast<float>(cell_sz);
    // 每级 Mip 独立半像素内缩，杜绝双线性采样跨格渗色
    out_uv0 = ImVec2((px0 + 0.5f) * inv_w, (py0 + 0.5f) * inv_h);
    out_uv1 = ImVec2((px0 + cell - 0.5f) * inv_w, (py0 + cell - 0.5f) * inv_h);
}

} // namespace

// ============================================================================
// 领域枚举/字符串 -> 图集精灵映射
// ============================================================================

BuildingSpriteId buildingSpriteForDesignation(DesignationTool tool) noexcept {
    switch (tool) {
        case DesignationTool::Mine:               return BuildingSpriteId::DesigMine;
        case DesignationTool::Channel:            return BuildingSpriteId::DesigChannel;
        case DesignationTool::UpStair:            return BuildingSpriteId::DesigUpStair;
        case DesignationTool::DownStair:          return BuildingSpriteId::DesigDownStair;
        case DesignationTool::UpDownStair:        return BuildingSpriteId::DesigUpDownStair;
        case DesignationTool::Ramp:               return BuildingSpriteId::DesigRamp;
        case DesignationTool::ChopTrees:          return BuildingSpriteId::DesigChopTrees;
        case DesignationTool::GatherPlants:       return BuildingSpriteId::DesigGatherPlants;
        case DesignationTool::SmoothStone:        return BuildingSpriteId::DesigSmoothStone;
        case DesignationTool::EngraveStone:       return BuildingSpriteId::DesigEngraveStone;
        case DesignationTool::CarveFortification: return BuildingSpriteId::DesigCarveFortification;
        case DesignationTool::CarveTrack:         return BuildingSpriteId::DesigCarveTrack;
        case DesignationTool::TrafficHigh:        return BuildingSpriteId::DesigTrafficHigh;
        case DesignationTool::TrafficNormal:      return BuildingSpriteId::DesigTrafficNormal;
        case DesignationTool::TrafficLow:         return BuildingSpriteId::DesigTrafficLow;
        case DesignationTool::TrafficRestricted:  return BuildingSpriteId::DesigTrafficRestricted;
        case DesignationTool::ItemForbid:         return BuildingSpriteId::DesigItemForbid;
        case DesignationTool::ItemReclaim:        return BuildingSpriteId::DesigItemReclaim;
        case DesignationTool::ItemDump:           return BuildingSpriteId::DesigItemDump;
        case DesignationTool::ItemUndump:         return BuildingSpriteId::DesigItemUndump;
        case DesignationTool::ItemMelt:           return BuildingSpriteId::DesigItemMelt;
        case DesignationTool::ItemUnmelt:         return BuildingSpriteId::DesigItemUnmelt;
        case DesignationTool::ItemHide:           return BuildingSpriteId::DesigItemHide;
        case DesignationTool::ItemUnhide:         return BuildingSpriteId::DesigItemUnhide;
        case DesignationTool::EraseDesignation:   return BuildingSpriteId::DesigErase;
        case DesignationTool::None:               break;
    }
    return BuildingSpriteId::Count;
}

BuildingSpriteId buildingSpriteForBlueprint(BlueprintKind kind, int32_t subtype) noexcept {
    switch (kind) {
        case BlueprintKind::Construction:
            switch (subtype) {
                case 0:  return BuildingSpriteId::ConsFortification;
                case 1:  return BuildingSpriteId::ConsWall;
                case 2:  return BuildingSpriteId::ConsFloor;
                case 3:  return BuildingSpriteId::ConsUpStair;
                case 4:  return BuildingSpriteId::ConsDownStair;
                case 5:  return BuildingSpriteId::ConsUpDownStair;
                case 6:  return BuildingSpriteId::ConsRamp;
                case 11: return BuildingSpriteId::ConsTrackNS;
                case 12: return BuildingSpriteId::ConsTrackNE;
                case 13: return BuildingSpriteId::ConsTrackNW;
                case 14: return BuildingSpriteId::ConsTrackSE;
                case 15: return BuildingSpriteId::ConsTrackSW;
                case 16: return BuildingSpriteId::ConsTrackEW;
                case 21: return BuildingSpriteId::ConsTrackNSEW;
                case 26: return BuildingSpriteId::ConsTrackRampNS;
                case 31: return BuildingSpriteId::ConsTrackRampEW;
                default: return BuildingSpriteId::ConsWall;
            }
        case BlueprintKind::Workshop:
            switch (subtype) {
                case 0:  return BuildingSpriteId::WsCarpenter;
                case 1:  return BuildingSpriteId::WsFarmer;
                case 2:  return BuildingSpriteId::WsMason;
                case 3:  return BuildingSpriteId::WsCraftsdwarf;
                case 4:  return BuildingSpriteId::WsJeweler;
                case 5:  return BuildingSpriteId::WsMetalsmith;
                case 6:  return BuildingSpriteId::WsMagmaForge;
                case 7:  return BuildingSpriteId::WsBowyer;
                case 8:  return BuildingSpriteId::WsMechanic;
                case 9:  return BuildingSpriteId::WsSiege;
                case 10: return BuildingSpriteId::WsButcher;
                case 11: return BuildingSpriteId::WsLeatherworks;
                case 12: return BuildingSpriteId::WsTanner;
                case 13: return BuildingSpriteId::WsClothier;
                case 14: return BuildingSpriteId::WsFishery;
                case 15: return BuildingSpriteId::WsStill;
                case 16: return BuildingSpriteId::WsLoom;
                case 17: return BuildingSpriteId::WsQuern;
                case 18: return BuildingSpriteId::WsKennels;
                case 19: return BuildingSpriteId::WsKitchen;
                case 20: return BuildingSpriteId::WsAshery;
                case 21: return BuildingSpriteId::WsDyer;
                case 22: return BuildingSpriteId::WsMillstone;
                default: return BuildingSpriteId::WsCraftsdwarf; // 自定义车间(23)及未知类型
            }
        case BlueprintKind::Furnace:
            switch (subtype) {
                case 0:  return BuildingSpriteId::FurWood;
                case 1:  return BuildingSpriteId::FurSmelter;
                case 2:  return BuildingSpriteId::FurGlass;
                case 3:  return BuildingSpriteId::FurKiln;
                case 4:  return BuildingSpriteId::FurMagmaSmelter;
                case 5:  return BuildingSpriteId::FurMagmaGlass;
                case 6:  return BuildingSpriteId::FurMagmaKiln;
                default: return BuildingSpriteId::FurSmelter; // 自定义熔炉(7)及未知类型
            }
        case BlueprintKind::Furniture:
            switch (subtype) {
                case 0:  return BuildingSpriteId::FurnChair;
                case 1:  return BuildingSpriteId::FurnBed;
                case 2:  return BuildingSpriteId::FurnTable;
                case 3:  return BuildingSpriteId::FurnCoffin;
                case 6:  return BuildingSpriteId::FurnTradeDepot;
                case 8:  return BuildingSpriteId::DoorDoor;
                case 9:  return BuildingSpriteId::DoorFloodgate;
                case 10: return BuildingSpriteId::FurnBox;
                case 11: return BuildingSpriteId::FurnWeaponRack;
                case 12: return BuildingSpriteId::FurnArmorStand;
                case 14: return BuildingSpriteId::FurnCabinet;
                case 15: return BuildingSpriteId::FurnStatue;
                case 16: return BuildingSpriteId::DoorGlassWindow;
                case 17: return BuildingSpriteId::DoorGemWindow;
                case 18: return BuildingSpriteId::FurnWell;
                case 25: return BuildingSpriteId::DoorSupport;
                case 26: return BuildingSpriteId::FurnArcheryTarget;
                case 27: return BuildingSpriteId::DoorChain;
                case 28: return BuildingSpriteId::DoorCage;
                case 35: return BuildingSpriteId::DoorHatch;
                case 36: return BuildingSpriteId::DoorWallGrate;
                case 37: return BuildingSpriteId::DoorFloorGrate;
                case 38: return BuildingSpriteId::DoorVertBars;
                case 39: return BuildingSpriteId::DoorFloorBars;
                case 45: return BuildingSpriteId::FurnTractionBench;
                case 46: return BuildingSpriteId::FurnSlab;
                case 48: return BuildingSpriteId::FurnNestBox;
                case 49: return BuildingSpriteId::FurnHive;
                case 52: return BuildingSpriteId::FurnBookcase;
                default: return BuildingSpriteId::FurnBox;
            }
        case BlueprintKind::FarmPlot:
            return BuildingSpriteId::FarmPlot;
        case BlueprintKind::RoadDirt:
            return BuildingSpriteId::RoadDirt;
        case BlueprintKind::RoadPaved:
            return BuildingSpriteId::RoadPaved;
        case BlueprintKind::Bridge:
            return BuildingSpriteId::Bridge;
        case BlueprintKind::Trap:
            switch (subtype) {
                case 0:  return BuildingSpriteId::TrapLever;
                case 1:  return BuildingSpriteId::TrapPressurePlate;
                case 2:  return BuildingSpriteId::TrapCage;
                case 3:  return BuildingSpriteId::TrapStoneFall;
                case 4:  return BuildingSpriteId::TrapWeapon;
                case 5:  return BuildingSpriteId::TrapTrackStop;
                default: return BuildingSpriteId::TrapLever;
            }
        case BlueprintKind::SiegeEngine:
            switch (subtype) {
                case 0:  return BuildingSpriteId::SiegeCatapult;
                case 1:  return BuildingSpriteId::SiegeBallista;
                case 2:  return BuildingSpriteId::SiegeBoltThrower;
                default: return BuildingSpriteId::SiegeCatapult;
            }
        case BlueprintKind::Mechanical:
            switch (subtype) {
                case 33: return BuildingSpriteId::MechScrewPump;
                case 40: return BuildingSpriteId::MechGear;
                case 41: return BuildingSpriteId::MechHorizAxle;
                case 42: return BuildingSpriteId::MechVertAxle;
                case 43: return BuildingSpriteId::MechWaterWheel;
                case 44: return BuildingSpriteId::MechWindmill;
                case 50: return BuildingSpriteId::MechRollers;
                default: return BuildingSpriteId::MechGear;
            }
        case BlueprintKind::None:
            break;
    }
    return BuildingSpriteId::Count;
}

PortraitSpriteId portraitForUnit(std::string_view race_name,
                                 std::string_view raw_profession,
                                 int8_t sex,
                                 bool is_animal,
                                 int32_t age_years) noexcept {
    if (is_animal) {
        if (containsIcase(race_name, "bird") || containsIcase(race_name, "fowl") ||
            containsIcase(race_name, "chicken") || containsIcase(race_name, "duck") ||
            containsIcase(race_name, "goose") || containsIcase(race_name, "turkey") ||
            containsIcase(race_name, "kea") || containsIcase(race_name, "raven") ||
            containsIcase(race_name, "owl") || containsIcase(race_name, "eagle") ||
            containsIcase(race_name, "cassowary")) {
            return PortraitSpriteId::AnimalFowlWild;
        }
        if (containsIcase(race_name, "dog") || containsIcase(race_name, "hound") ||
            containsIcase(race_name, "wolf")) {
            return PortraitSpriteId::AnimalDog;
        }
        if (containsWordIcase(race_name, "cat") || containsIcase(race_name, "tiger") ||
            containsIcase(race_name, "lion") || containsIcase(race_name, "leopard") ||
            containsIcase(race_name, "jaguar") || containsIcase(race_name, "cougar")) {
            return PortraitSpriteId::AnimalCat;
        }
        if (containsWordIcase(race_name, "cow") || containsWordIcase(race_name, "bull") ||
            containsIcase(race_name, "cattle") || containsWordIcase(race_name, "yak") ||
            containsWordIcase(race_name, "pig") || containsIcase(race_name, "boar") ||
            containsWordIcase(race_name, "sow") || containsIcase(race_name, "sheep") ||
            containsWordIcase(race_name, "ram") || containsWordIcase(race_name, "ewe") ||
            containsIcase(race_name, "goat") || containsIcase(race_name, "horse") ||
            containsIcase(race_name, "donkey") || containsIcase(race_name, "mule") ||
            containsIcase(race_name, "alpaca") || containsIcase(race_name, "llama") ||
            containsIcase(race_name, "reindeer") || containsIcase(race_name, "buffalo") ||
            containsIcase(race_name, "rabbit") || containsIcase(race_name, "cavy")) {
            return PortraitSpriteId::AnimalLivestock;
        }
        return PortraitSpriteId::AnimalFowlWild;
    }

    if (!race_name.empty() && !containsIcase(race_name, "dwarf") && !containsIcase(race_name, "dwarv")) {
        if (containsIcase(race_name, "human")) {
            return PortraitSpriteId::VisitorHuman;
        }
        if (containsIcase(race_name, "elf") || containsIcase(race_name, "elv")) {
            return PortraitSpriteId::VisitorElf;
        }
        if (containsIcase(race_name, "goblin") || containsIcase(race_name, "kobold") ||
            containsIcase(race_name, "orc") || containsIcase(race_name, "troll") ||
            containsIcase(race_name, "ogre")) {
            return PortraitSpriteId::HostileGoblin;
        }
        return PortraitSpriteId::HostileBeast;
    }

    if (containsIcase(raw_profession, "baby") || (raw_profession.empty() && age_years == 0)) {
        return PortraitSpriteId::DwarfBaby;
    }
    if (containsIcase(raw_profession, "child") || (age_years > 0 && age_years < 12)) {
        return PortraitSpriteId::DwarfChild;
    }

    const bool female = (sex == 0);
    auto pick = [female](PortraitSpriteId male_id, PortraitSpriteId female_id) noexcept {
        return female ? female_id : male_id;
    };

    if (containsIcase(raw_profession, "mayor") || containsIcase(raw_profession, "expedition") ||
        containsIcase(raw_profession, "manager") || containsIcase(raw_profession, "bookkeeper") ||
        containsIcase(raw_profession, "broker") || containsIcase(raw_profession, "baron") ||
        containsIcase(raw_profession, "count") || containsIcase(raw_profession, "duke") ||
        containsIcase(raw_profession, "duchess") || containsIcase(raw_profession, "monarch") ||
        containsIcase(raw_profession, "king") || containsIcase(raw_profession, "queen") ||
        containsIcase(raw_profession, "sheriff") || containsIcase(raw_profession, "captain") ||
        containsIcase(raw_profession, "hammerer") || containsIcase(raw_profession, "administrator") ||
        containsIcase(raw_profession, "noble") || containsIcase(raw_profession, "diplomat") ||
        containsIcase(raw_profession, "liaison") || containsIcase(raw_profession, "merchant") ||
        containsIcase(raw_profession, "trader") || containsIcase(raw_profession, "leader")) {
        return pick(PortraitSpriteId::DwarfNobleM, PortraitSpriteId::DwarfNobleF);
    }

    if (containsIcase(raw_profession, "marks") || containsIcase(raw_profession, "archer") ||
        containsIcase(raw_profession, "bowman") || containsIcase(raw_profession, "crossbow") ||
        containsIcase(raw_profession, "hunter") || containsIcase(raw_profession, "ranger")) {
        return pick(PortraitSpriteId::DwarfMarksmanM, PortraitSpriteId::DwarfMarksmanF);
    }

    if (containsIcase(raw_profession, "soldier") || containsIcase(raw_profession, "militia") ||
        containsIcase(raw_profession, "axe") || containsIcase(raw_profession, "sword") ||
        containsIcase(raw_profession, "hammer") || containsIcase(raw_profession, "mace") ||
        containsIcase(raw_profession, "spear") || containsIcase(raw_profession, "pike") ||
        containsIcase(raw_profession, "wrestler") || containsIcase(raw_profession, "champion") ||
        containsIcase(raw_profession, "guard") || containsIcase(raw_profession, "warrior") ||
        containsIcase(raw_profession, "recruit") || containsIcase(raw_profession, "lasher")) {
        return pick(PortraitSpriteId::DwarfSoldierMeleeM, PortraitSpriteId::DwarfSoldierMeleeF);
    }

    if (containsIcase(raw_profession, "doctor") || containsIcase(raw_profession, "medic") ||
        containsIcase(raw_profession, "surgeon") || containsIcase(raw_profession, "diagnos") ||
        containsIcase(raw_profession, "suture") || containsIcase(raw_profession, "scholar") ||
        containsIcase(raw_profession, "scribe") || containsIcase(raw_profession, "astronomer") ||
        containsIcase(raw_profession, "chemist") || containsIcase(raw_profession, "historian") ||
        containsIcase(raw_profession, "philosopher") || containsIcase(raw_profession, "mathematician") ||
        containsIcase(raw_profession, "engineer") || containsIcase(raw_profession, "poet") ||
        containsIcase(raw_profession, "bard") || containsIcase(raw_profession, "musician") ||
        containsIcase(raw_profession, "dancer") || containsIcase(raw_profession, "priest") ||
        containsIcase(raw_profession, "cleric")) {
        return pick(PortraitSpriteId::DwarfDoctorScholarM, PortraitSpriteId::DwarfDoctorScholarF);
    }

    if (containsIcase(raw_profession, "miner") || containsIcase(raw_profession, "mining")) {
        return pick(PortraitSpriteId::DwarfMinerM, PortraitSpriteId::DwarfMinerF);
    }

    if (containsIcase(raw_profession, "mason") || containsIcase(raw_profession, "stone") ||
        containsIcase(raw_profession, "engraver") || containsIcase(raw_profession, "architect") ||
        containsIcase(raw_profession, "mechanic") || containsIcase(raw_profession, "siege") ||
        containsIcase(raw_profession, "pump")) {
        return pick(PortraitSpriteId::DwarfMasonM, PortraitSpriteId::DwarfMasonF);
    }

    if (containsIcase(raw_profession, "smith") || containsIcase(raw_profession, "forge") ||
        containsIcase(raw_profession, "metal") || containsIcase(raw_profession, "weapon") ||
        containsIcase(raw_profession, "armor") || containsIcase(raw_profession, "furnace") ||
        containsIcase(raw_profession, "smelter") || containsIcase(raw_profession, "kiln") ||
        containsIcase(raw_profession, "glass") || containsIcase(raw_profession, "burner") ||
        containsIcase(raw_profession, "soap")) {
        return pick(PortraitSpriteId::DwarfSmithM, PortraitSpriteId::DwarfSmithF);
    }

    if (containsIcase(raw_profession, "carpenter") || containsIcase(raw_profession, "wood") ||
        containsIcase(raw_profession, "bowyer") || containsIcase(raw_profession, "lumber")) {
        return pick(PortraitSpriteId::DwarfCarpenterM, PortraitSpriteId::DwarfCarpenterF);
    }

    if (containsIcase(raw_profession, "brew") || containsIcase(raw_profession, "cook") ||
        containsIcase(raw_profession, "kitchen") || containsIcase(raw_profession, "butcher") ||
        containsIcase(raw_profession, "fish") || containsIcase(raw_profession, "cheese") ||
        containsIcase(raw_profession, "milk") || containsIcase(raw_profession, "miller") ||
        containsIcase(raw_profession, "thresher") || containsIcase(raw_profession, "tavern")) {
        return pick(PortraitSpriteId::DwarfBrewerCookM, PortraitSpriteId::DwarfBrewerCookF);
    }

    if (containsIcase(raw_profession, "craft") || containsIcase(raw_profession, "jewel") ||
        containsIcase(raw_profession, "gem") || containsIcase(raw_profession, "bone") ||
        containsIcase(raw_profession, "carver") || containsIcase(raw_profession, "cloth") ||
        containsIcase(raw_profession, "weaver") || containsIcase(raw_profession, "tailor") ||
        containsIcase(raw_profession, "dyer") || containsIcase(raw_profession, "leather") ||
        containsIcase(raw_profession, "tanner") || containsIcase(raw_profession, "potter") ||
        containsIcase(raw_profession, "glazer") || containsIcase(raw_profession, "wax") ||
        containsIcase(raw_profession, "paper") || containsIcase(raw_profession, "bookbinder")) {
        return pick(PortraitSpriteId::DwarfCraftJewelerM, PortraitSpriteId::DwarfCraftJewelerF);
    }

    return pick(PortraitSpriteId::DwarfFarmerM, PortraitSpriteId::DwarfFarmerF);
}

ItemZoneSpriteId itemZoneSpriteForStockCategory(std::string_view category_key) noexcept {
    if (equalsIcase(category_key, "BAR") || equalsIcase(category_key, "BARS") ||
        equalsIcase(category_key, "bars_blocks")) {
        return ItemZoneSpriteId::ItemBar;
    }
    if (equalsIcase(category_key, "BOULDER") || equalsIcase(category_key, "STONE")) {
        return ItemZoneSpriteId::ItemBoulder;
    }
    if (equalsIcase(category_key, "ORE") || equalsIcase(category_key, "ORE_ECONOMIC") ||
        equalsIcase(category_key, "ECONOMIC")) {
        return ItemZoneSpriteId::ItemOreEconomic;
    }
    if (equalsIcase(category_key, "BLOCKS") || equalsIcase(category_key, "BLOCK")) {
        return ItemZoneSpriteId::ItemBlocks;
    }
    if (equalsIcase(category_key, "WOOD") || equalsIcase(category_key, "LOG") ||
        equalsIcase(category_key, "LOGS")) {
        return ItemZoneSpriteId::ItemWood;
    }
    if (equalsIcase(category_key, "CHARCOAL") || equalsIcase(category_key, "FUEL") ||
        equalsIcase(category_key, "COAL")) {
        return ItemZoneSpriteId::ItemCharcoal;
    }
    if (equalsIcase(category_key, "FOOD") || equalsIcase(category_key, "MEAL")) {
        return ItemZoneSpriteId::ItemFoodMeal;
    }
    if (equalsIcase(category_key, "DRINK") || equalsIcase(category_key, "DRINKS") ||
        equalsIcase(category_key, "ALCOHOL")) {
        return ItemZoneSpriteId::ItemDrinkBarrel;
    }
    if (equalsIcase(category_key, "SEEDS") || equalsIcase(category_key, "SEED")) {
        return ItemZoneSpriteId::ItemSeeds;
    }
    if (equalsIcase(category_key, "PLANT") || equalsIcase(category_key, "PLANTS")) {
        return ItemZoneSpriteId::ItemPlant;
    }
    if (equalsIcase(category_key, "MEAT") || equalsIcase(category_key, "FISH") ||
        equalsIcase(category_key, "MEAT_FISH")) {
        return ItemZoneSpriteId::ItemMeatFish;
    }
    if (equalsIcase(category_key, "CHEESE") || equalsIcase(category_key, "EGG") ||
        equalsIcase(category_key, "CHEESE_EGG")) {
        return ItemZoneSpriteId::ItemCheeseEgg;
    }
    if (equalsIcase(category_key, "WEAPON") || equalsIcase(category_key, "WEAPONS")) {
        return ItemZoneSpriteId::ItemWeapon;
    }
    if (equalsIcase(category_key, "ARMOR") || equalsIcase(category_key, "ARMOUR")) {
        return ItemZoneSpriteId::ItemArmor;
    }
    if (equalsIcase(category_key, "AMMO") || equalsIcase(category_key, "BOLTS")) {
        return ItemZoneSpriteId::ItemAmmo;
    }
    if (equalsIcase(category_key, "SHIELD") || equalsIcase(category_key, "SHIELDS")) {
        return ItemZoneSpriteId::ItemShield;
    }
    if (equalsIcase(category_key, "FURNITURE")) {
        return ItemZoneSpriteId::ItemFurniture;
    }
    if (equalsIcase(category_key, "CRAFTS") || equalsIcase(category_key, "FINISHED_GOODS") ||
        equalsIcase(category_key, "FINISHEDGOODS")) {
        return ItemZoneSpriteId::ItemCrafts;
    }
    if (equalsIcase(category_key, "GEM") || equalsIcase(category_key, "GEMS")) {
        return ItemZoneSpriteId::ItemGem;
    }
    if (equalsIcase(category_key, "COIN") || equalsIcase(category_key, "COINS")) {
        return ItemZoneSpriteId::ItemCoins;
    }
    if (equalsIcase(category_key, "LEATHER") || equalsIcase(category_key, "SKIN")) {
        return ItemZoneSpriteId::ItemLeather;
    }
    if (equalsIcase(category_key, "CLOTH") || equalsIcase(category_key, "FABRIC")) {
        return ItemZoneSpriteId::ItemCloth;
    }
    if (equalsIcase(category_key, "SHEET") || equalsIcase(category_key, "PAPER") ||
        equalsIcase(category_key, "PARCHMENT")) {
        return ItemZoneSpriteId::ItemSheet;
    }
    if (equalsIcase(category_key, "CONTAINER") || equalsIcase(category_key, "CONTAINERS") ||
        equalsIcase(category_key, "BIN") || equalsIcase(category_key, "BARREL")) {
        return ItemZoneSpriteId::ItemContainer;
    }
    if (equalsIcase(category_key, "ANIMALS") || equalsIcase(category_key, "ANIMAL")) {
        return ItemZoneSpriteId::ItemAnimals;
    }
    if (equalsIcase(category_key, "CORPSE") || equalsIcase(category_key, "CORPSES")) {
        return ItemZoneSpriteId::ItemCorpse;
    }
    if (equalsIcase(category_key, "REFUSE")) {
        return ItemZoneSpriteId::ItemRefuse;
    }
    if (equalsIcase(category_key, "SPLINT")) {
        return ItemZoneSpriteId::ItemSplint;
    }
    if (equalsIcase(category_key, "THREAD")) {
        return ItemZoneSpriteId::ItemThread;
    }
    if (equalsIcase(category_key, "CRUTCH")) {
        return ItemZoneSpriteId::ItemCrutch;
    }
    if (equalsIcase(category_key, "PLASTER") || equalsIcase(category_key, "POWDER")) {
        return ItemZoneSpriteId::ItemPlaster;
    }
    if (equalsIcase(category_key, "SOAP")) {
        return ItemZoneSpriteId::ItemSoap;
    }
    return ItemZoneSpriteId::ItemCrafts;
}

ItemZoneSpriteId itemZoneSpriteForCivzone(CivzoneKind kind) noexcept {
    switch (kind) {
        case CivzoneKind::MeetingHall:    return ItemZoneSpriteId::ZoneMeeting;
        case CivzoneKind::Bedroom:        return ItemZoneSpriteId::ZoneBedroom;
        case CivzoneKind::DiningHall:     return ItemZoneSpriteId::ZoneDining;
        case CivzoneKind::Dormitory:      return ItemZoneSpriteId::ZoneDormitory;
        case CivzoneKind::Office:         return ItemZoneSpriteId::ZoneOffice;
        case CivzoneKind::Tomb:           return ItemZoneSpriteId::ZoneTomb;
        case CivzoneKind::Hospital:       return ItemZoneSpriteId::ZoneHospital;
        case CivzoneKind::PenPasture:     return ItemZoneSpriteId::ZonePenPasture;
        case CivzoneKind::PitPond:        return ItemZoneSpriteId::ZonePitPond;
        case CivzoneKind::Temple:         return ItemZoneSpriteId::ZoneTemple;
        case CivzoneKind::InnTavern:      return ItemZoneSpriteId::ZoneTavern;
        case CivzoneKind::Library:        return ItemZoneSpriteId::ZoneLibrary;
        case CivzoneKind::Guildhall:      return ItemZoneSpriteId::ZoneGuildhall;
        case CivzoneKind::Barracks:       return ItemZoneSpriteId::ZoneBarracks;
        case CivzoneKind::ArcheryRange:   return ItemZoneSpriteId::ZoneArchery;
        case CivzoneKind::Dungeon:        return ItemZoneSpriteId::ZoneDungeon;
        case CivzoneKind::AnimalTraining: return ItemZoneSpriteId::ZoneAnimalTrain;
        case CivzoneKind::WaterSource:    return ItemZoneSpriteId::ZoneWaterSource;
        case CivzoneKind::PlantGathering: return ItemZoneSpriteId::ZoneGatherFruit;
        case CivzoneKind::SandCollection: return ItemZoneSpriteId::ZoneSand;
        case CivzoneKind::ClayCollection: return ItemZoneSpriteId::ZoneClay;
        case CivzoneKind::FishingArea:    return ItemZoneSpriteId::ZoneFishing;
        case CivzoneKind::Dump:           return ItemZoneSpriteId::ZoneDump;
    }
    return ItemZoneSpriteId::ZoneMeeting;
}

ItemZoneSpriteId itemZoneSpriteForEquipSlot(size_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0: return ItemZoneSpriteId::SlotWeapon;
        case 1: return ItemZoneSpriteId::SlotShield;
        case 2: return ItemZoneSpriteId::SlotHelm;
        case 3: return ItemZoneSpriteId::SlotArmor;
        case 4: return ItemZoneSpriteId::SlotLegs;
        case 5: return ItemZoneSpriteId::SlotGloves;
        case 6: return ItemZoneSpriteId::SlotBoots;
        case 7: return ItemZoneSpriteId::SlotQuiver;
        case 8: return ItemZoneSpriteId::SlotPack;
        case 9: return ItemZoneSpriteId::SlotFlask;
        default: return ItemZoneSpriteId::Count;
    }
}

// ============================================================================
// SpriteSheetAtlas（多图集复用核心）
// ============================================================================

void IconAtlas::SpriteSheetAtlas::shutdown(bool destroy_textures) noexcept {
    if (tex_1x != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(tex_1x);
        }
        tex_1x = nullptr;
    }
    if (tex_half != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(tex_half);
        }
        tex_half = nullptr;
    }
    if (tex_quarter != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(tex_quarter);
        }
        tex_quarter = nullptr;
    }
    width = 0;
    height = 0;
    cell_size = 0;
    slots.clear();
}

bool IconAtlas::SpriteSheetAtlas::draw(ImDrawList* dl,
                                       size_t idx,
                                       ImVec2 p0,
                                       ImVec2 p1,
                                       ImU32 tint) const {
    if (tex_1x == nullptr || idx >= slots.size() || !slots[idx].valid) {
        return false;
    }
    const float target_sz = std::max(p1.x - p0.x, p1.y - p0.y);
    const float base_cell = (cell_size > 0) ? static_cast<float>(cell_size) : 64.0f;
    // cell_size == 64 时阈值严格为 20.0f (0.25x=16px) 与 40.0f (0.5x=32px)
    const float quarter_thresh = base_cell * 0.3125f;
    const float half_thresh = base_cell * 0.625f;

    SDL_Texture* tex = tex_1x;
    ImVec2 uv0 = slots[idx].uv0;
    ImVec2 uv1 = slots[idx].uv1;
    if (target_sz <= quarter_thresh && tex_quarter != nullptr) {
        tex = tex_quarter;
        uv0 = slots[idx].uv0_quarter;
        uv1 = slots[idx].uv1_quarter;
    } else if (target_sz <= half_thresh && tex_half != nullptr) {
        tex = tex_half;
        uv0 = slots[idx].uv0_half;
        uv1 = slots[idx].uv1_half;
    }
    dl->AddImage(toImTextureId(tex), p0, p1, uv0, uv1, tint);
    return true;
}

IconAtlas::~IconAtlas() {
    shutdown();
}

bool IconAtlas::init(SDL_Renderer* renderer, const std::string& game_root, const std::string& hack_root) {
    shutdown();
    if (renderer == nullptr) {
        return false;
    }

    std::vector<fs::path> search_dirs;
    search_dirs.reserve(3);
    if (!game_root.empty()) {
        search_dirs.push_back(fs::path(game_root) / "data" / "chronicle-ui" / "assets");
    }
    if (!hack_root.empty()) {
        search_dirs.push_back(fs::path(hack_root).parent_path() / "data" / "chronicle-ui" / "assets");
    }
#ifdef MODERN_UI_SOURCE_DIR
    search_dirs.push_back(fs::path(MODERN_UI_SOURCE_DIR) / "data" / "assets");
#endif

    // 生成 256x256 确定性无缝平铺羊皮纸纤维微纹理（独立于外部图集）
    parchment_tex_ = createProceduralParchmentTexture(renderer);

    auto loadSheet = [&](std::string_view base_name,
                         size_t slot_count,
                         auto&& lookup_fn,
                         bool normalize_transparent_white,
                         SpriteSheetAtlas& out_sheet) {
        const std::string png_name = std::string(base_name) + ".png";
        const std::string json_name = std::string(base_name) + ".json";
        for (const fs::path& dir : search_dirs) {
            const fs::path png_path = dir / png_name;
            const fs::path json_path = dir / json_name;
            if (!isRegularFile(png_path) || !isRegularFile(json_path)) {
                continue;
            }

            ParsedAtlasMeta meta;
            if (!parseAtlasJson(json_path, slot_count, lookup_fn, meta)) {
                continue;
            }

            std::vector<unsigned char> rgba_1x;
            int tex_w = 0;
            int tex_h = 0;
            if (!decodePngRgba(png_path, rgba_1x, tex_w, tex_h)) {
                continue;
            }

            if (normalize_transparent_white) {
                // 将全透明像素的 RGB 归一化为白色（与 0.5x/0.25x Mip 层一致），消除线性采样暗灰边
                for (size_t idx = 0; idx + 3u < rgba_1x.size(); idx += 4u) {
                    if (rgba_1x[idx + 3u] == 0u) {
                        rgba_1x[idx + 0u] = 255u;
                        rgba_1x[idx + 1u] = 255u;
                        rgba_1x[idx + 2u] = 255u;
                    }
                }
            }

            SDL_Texture* tex_1x = createRgbaTexture(renderer, rgba_1x.data(), tex_w, tex_h);
            if (tex_1x == nullptr) {
                continue;
            }

            out_sheet.tex_1x = tex_1x;
            out_sheet.width = tex_w;
            out_sheet.height = tex_h;
            out_sheet.cell_size = meta.cell_size;
            out_sheet.slots.assign(slot_count, SpriteSlot{});

            int tex_w_half = 0;
            int tex_h_half = 0;
            int cell_half = 0;
            int tex_w_quarter = 0;
            int tex_h_quarter = 0;
            int cell_quarter = 0;

            if (meta.cell_size >= 4 && (meta.cell_size % 4) == 0 &&
                (tex_w % meta.cell_size) == 0 && (tex_h % meta.cell_size) == 0) {
                const std::vector<unsigned char> rgba_half =
                    downsampleAtlasCellsHalf(rgba_1x, tex_w, tex_h, meta.cell_size, normalize_transparent_white);
                tex_w_half = tex_w / 2;
                tex_h_half = tex_h / 2;
                cell_half = meta.cell_size / 2;
                out_sheet.tex_half = createRgbaTexture(renderer, rgba_half.data(), tex_w_half, tex_h_half);

                if (out_sheet.tex_half != nullptr) {
                    const std::vector<unsigned char> rgba_quarter =
                        downsampleAtlasCellsHalf(rgba_half, tex_w_half, tex_h_half, cell_half, normalize_transparent_white);
                    tex_w_quarter = tex_w_half / 2;
                    tex_h_quarter = tex_h_half / 2;
                    cell_quarter = cell_half / 2;
                    out_sheet.tex_quarter =
                        createRgbaTexture(renderer, rgba_quarter.data(), tex_w_quarter, tex_h_quarter);
                }
            }

            for (size_t i = 0; i < slot_count; ++i) {
                const auto& g = meta.coords[i];
                if (!g.present) {
                    continue;
                }
                const int px0 = g.col * meta.cell_size;
                const int py0 = g.row * meta.cell_size;
                if (px0 < 0 || py0 < 0 || px0 + meta.cell_size > tex_w || py0 + meta.cell_size > tex_h) {
                    continue;
                }
                SpriteSlot slot{};
                makeCellUv(g.col, g.row, meta.cell_size, tex_w, tex_h, slot.uv0, slot.uv1);
                if (out_sheet.tex_half != nullptr && cell_half > 0) {
                    makeCellUv(g.col, g.row, cell_half, tex_w_half, tex_h_half, slot.uv0_half, slot.uv1_half);
                } else {
                    slot.uv0_half = slot.uv0;
                    slot.uv1_half = slot.uv1;
                }
                if (out_sheet.tex_quarter != nullptr && cell_quarter > 0) {
                    makeCellUv(g.col, g.row, cell_quarter, tex_w_quarter, tex_h_quarter,
                               slot.uv0_quarter, slot.uv1_quarter);
                } else {
                    slot.uv0_quarter = slot.uv0_half;
                    slot.uv1_quarter = slot.uv1_half;
                }
                slot.valid = true;
                out_sheet.slots[i] = slot;
            }
            break;
        }
    };

    // 1. 主线 56 枚单色木刻图标图集（必选基础）
    loadSheet("ui_atlas",
              static_cast<size_t>(IconId::Count),
              lookupIconId,
              true,
              ui_atlas_);

    // 2. 可选扩展图集（建筑/挖掘 120 枚、肖像 32 枚、物品/槽位/活动区/贵族 96 枚）
    loadSheet("buildings_atlas",
              static_cast<size_t>(BuildingSpriteId::Count),
              [](std::string_view key, size_t& out_idx) noexcept {
                  return lookupNamedSprite(kBuildingKeyTable, key, out_idx);
              },
              false,
              buildings_atlas_);

    loadSheet("portraits_atlas",
              static_cast<size_t>(PortraitSpriteId::Count),
              [](std::string_view key, size_t& out_idx) noexcept {
                  return lookupNamedSprite(kPortraitKeyTable, key, out_idx);
              },
              false,
              portraits_atlas_);

    loadSheet("items_zones_atlas",
              static_cast<size_t>(ItemZoneSpriteId::Count),
              [](std::string_view key, size_t& out_idx) noexcept {
                  return lookupNamedSprite(kItemZoneKeyTable, key, out_idx);
              },
              false,
              items_zones_atlas_);

    // 独立查找并加载标题主视觉横幅
    for (const fs::path& dir : search_dirs) {
        const fs::path hero_path = dir / "title_hero.png";
        if (!isRegularFile(hero_path)) {
            continue;
        }
        int hw = 0;
        int hh = 0;
        SDL_Texture* hero_tex = loadPngTexture(renderer, hero_path, hw, hh);
        if (hero_tex != nullptr) {
            title_hero_tex_ = hero_tex;
            title_hero_size_ = ImVec2(static_cast<float>(hw), static_cast<float>(hh));
            break;
        }
    }

    return ui_atlas_.loaded();
}

void IconAtlas::shutdown(bool destroy_textures) {
    ui_atlas_.shutdown(destroy_textures);
    buildings_atlas_.shutdown(destroy_textures);
    portraits_atlas_.shutdown(destroy_textures);
    items_zones_atlas_.shutdown(destroy_textures);

    if (parchment_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(parchment_tex_);
        }
        parchment_tex_ = nullptr;
    }

    if (title_hero_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(title_hero_tex_);
        }
        title_hero_tex_ = nullptr;
    }
    title_hero_size_ = ImVec2(0.0f, 0.0f);

    if (minimap_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(minimap_tex_);
        }
        minimap_tex_ = nullptr;
    }
    minimap_renderer_ = nullptr;
    minimap_generation_ = 0;
    minimap_w_ = 0;
    minimap_h_ = 0;
    minimap_valid_ = false;
}

ImTextureID IconAtlas::titleHeroTexture() const noexcept {
    return toImTextureId(title_hero_tex_);
}

ImTextureID IconAtlas::parchmentTexture() const noexcept {
    return toImTextureId(parchment_tex_);
}

void IconAtlas::updateMinimap(SDL_Renderer* renderer, const MinimapSnapshot* snapshot) {
    if (renderer == nullptr || snapshot == nullptr || snapshot->width <= 0 || snapshot->height <= 0) {
        minimap_valid_ = false;
        return;
    }

    const size_t expected_bytes =
        static_cast<size_t>(snapshot->width) * static_cast<size_t>(snapshot->height) * 4u;
    if (snapshot->rgba.size() < expected_bytes) {
        minimap_valid_ = false;
        return;
    }

    const bool need_recreate = (minimap_tex_ == nullptr) ||
                               (minimap_renderer_ != renderer) ||
                               (minimap_w_ != snapshot->width) ||
                               (minimap_h_ != snapshot->height);
    if (need_recreate) {
        if (minimap_tex_ != nullptr) {
            SDL_DestroyTexture(minimap_tex_);
            minimap_tex_ = nullptr;
        }
        minimap_tex_ = SDL_CreateTexture(renderer,
                                         SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STREAMING,
                                         snapshot->width,
                                         snapshot->height);
        if (minimap_tex_ == nullptr) {
            minimap_renderer_ = nullptr;
            minimap_w_ = 0;
            minimap_h_ = 0;
            minimap_generation_ = 0;
            minimap_valid_ = false;
            return;
        }
        SDL_SetTextureBlendMode(minimap_tex_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(minimap_tex_, SDL_ScaleModeNearest);
        minimap_renderer_ = renderer;
        minimap_w_ = snapshot->width;
        minimap_h_ = snapshot->height;
        minimap_generation_ = 0;
    }

    if (need_recreate || !minimap_valid_ || minimap_generation_ != snapshot->generation) {
        if (SDL_UpdateTexture(minimap_tex_, nullptr, snapshot->rgba.data(), snapshot->width * 4) == 0) {
            minimap_generation_ = snapshot->generation;
            minimap_valid_ = true;
        }
    }
}

ImTextureID IconAtlas::minimapTexture() const noexcept {
    return minimap_valid_ ? toImTextureId(minimap_tex_) : static_cast<ImTextureID>(0);
}

void IconAtlas::drawIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint) const {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y || id == IconId::Count) {
        return;
    }
    if (ui_atlas_.draw(dl, iconIndex(id), p0, p1, tint)) {
        return;
    }
    drawFallbackVectorIcon(dl, id, p0, p1, tint);
}

void IconAtlas::drawBuildingIcon(ImDrawList* dl,
                                 BuildingSpriteId id,
                                 ImVec2 p0,
                                 ImVec2 p1,
                                 ImU32 tint) const {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y || id == BuildingSpriteId::Count) {
        return;
    }
    if (buildings_atlas_.draw(dl, static_cast<size_t>(id), p0, p1, tint)) {
        return;
    }
    drawFallbackBuildingSprite(dl, id, p0, p1, tint);
}

void IconAtlas::drawPortrait(ImDrawList* dl,
                             PortraitSpriteId id,
                             ImVec2 p0,
                             ImVec2 p1,
                             ImU32 tint) const {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y || id == PortraitSpriteId::Count) {
        return;
    }
    if (portraits_atlas_.draw(dl, static_cast<size_t>(id), p0, p1, tint)) {
        return;
    }
    drawFallbackPortrait(dl, id, p0, p1, tint);
}

void IconAtlas::drawItemZoneIcon(ImDrawList* dl,
                                 ItemZoneSpriteId id,
                                 ImVec2 p0,
                                 ImVec2 p1,
                                 ImU32 tint) const {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y || id == ItemZoneSpriteId::Count) {
        return;
    }
    if (items_zones_atlas_.draw(dl, static_cast<size_t>(id), p0, p1, tint)) {
        return;
    }
    drawFallbackItemZoneSprite(dl, id, p0, p1, tint);
}

} // namespace modern_ui
