#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace modern_ui {

struct WorldCoord;
struct TileRowSpan;
struct HospitalSummary;

// ============================================================================
// Phase 8 — M7 储藏区/活动区域/场所/防区 & M8 实体深度检视/车间农田/全局库存厨石契约
// ============================================================================

// 储藏区 17 大类位掩码（严格对齐 df::stockpile_group_set::Mask）
inline constexpr uint32_t kStockpileCatAnimals       = 1u << 0;
inline constexpr uint32_t kStockpileCatFood          = 1u << 1;
inline constexpr uint32_t kStockpileCatFurniture     = 1u << 2;
inline constexpr uint32_t kStockpileCatCorpses       = 1u << 3;
inline constexpr uint32_t kStockpileCatRefuse        = 1u << 4;
inline constexpr uint32_t kStockpileCatStone         = 1u << 5;
inline constexpr uint32_t kStockpileCatAmmo          = 1u << 6;
inline constexpr uint32_t kStockpileCatCoins         = 1u << 7;
inline constexpr uint32_t kStockpileCatBarsBlocks    = 1u << 8;
inline constexpr uint32_t kStockpileCatGems          = 1u << 9;
inline constexpr uint32_t kStockpileCatFinishedGoods = 1u << 10;
inline constexpr uint32_t kStockpileCatLeather       = 1u << 11;
inline constexpr uint32_t kStockpileCatCloth         = 1u << 12;
inline constexpr uint32_t kStockpileCatWood          = 1u << 13;
inline constexpr uint32_t kStockpileCatWeapons       = 1u << 14;
inline constexpr uint32_t kStockpileCatArmor         = 1u << 15;
inline constexpr uint32_t kStockpileCatSheet         = 1u << 16;
inline constexpr uint32_t kStockpileCatAllMask       = (1u << 17) - 1u;

// 品质 7 档位掩码（Ordinary=bit0 .. Artifact=bit6）
inline constexpr uint8_t kQualityAllMask = 0x7Fu;

enum class StockpileLinkMode : uint8_t {
    GiveToPile = 0,       // 储藏区 -> 目标储藏区
    TakeFromPile = 1,     // 目标储藏区 -> 储藏区
    GiveToWorkshop = 2,   // 储藏区 -> 目标车间/熔炉
    TakeFromWorkshop = 3, // 目标车间/熔炉 -> 储藏区
};

// 活动区域与场所预设类型（涵盖 18 种要塞原生活动区 + 5 种自动挂载场所区域）
enum class CivzoneKind : uint8_t {
    MeetingHall = 0,     // 集会区 (df::civzone_type::MeetingHall)
    Bedroom = 1,         // 卧室 (df::civzone_type::Bedroom)
    DiningHall = 2,      // 餐厅 (df::civzone_type::DiningHall)
    Dormitory = 3,       // 集体宿舍 (df::civzone_type::Dormitory)
    Office = 4,          // 办公室 (df::civzone_type::Office)
    Tomb = 5,            // 墓室 (df::civzone_type::Tomb)
    Hospital = 6,        // 医院 (MeetingHall + abstract_building_hospitalst)
    PenPasture = 7,      // 牧场围栏 (df::civzone_type::Pen)
    PitPond = 8,         // 陷坑/水塘 (df::civzone_type::Pond)
    Temple = 9,          // 神殿 (MeetingHall + abstract_building_templest)
    InnTavern = 10,      // 酒馆旅店 (MeetingHall + abstract_building_inn_tavernst)
    Library = 11,        // 图书馆 (MeetingHall + abstract_building_libraryst)
    Guildhall = 12,      // 行会大厅 (MeetingHall + abstract_building_guildhallst)
    Barracks = 13,       // 兵营训练场 (df::civzone_type::Barracks)
    ArcheryRange = 14,   // 靶场 (df::civzone_type::ArcheryRange)
    Dungeon = 15,        // 地牢监禁区 (df::civzone_type::Dungeon)
    AnimalTraining = 16, // 驯兽区 (df::civzone_type::AnimalTraining)
    WaterSource = 17,    // 取水点 (df::civzone_type::WaterSource)
    PlantGathering = 18, // 采果采集区 (df::civzone_type::PlantGathering)
    SandCollection = 19, // 采沙区 (df::civzone_type::SandCollection)
    ClayCollection = 20, // 采陶土区 (df::civzone_type::ClayCollection)
    FishingArea = 21,    // 垂钓区 (df::civzone_type::FishingArea)
    Dump = 22,           // 垃圾倾倒区 (df::civzone_type::Dump)
};

enum class LocationKind : uint8_t {
    None = 0,
    Hospital = 1,
    Temple = 2,
    InnTavern = 3,
    Library = 4,
    Guildhall = 5,
};

enum class StockBatchAction : uint8_t {
    Forbid = 0,
    Reclaim = 1,
    Dump = 2,
    Undump = 3,
    Melt = 4,
    Unmelt = 5,
};

// ----------------------------------------------------------------------------
// 1) M7 储藏区、活动区域与防区快照模型
// ----------------------------------------------------------------------------

struct StockpileLinkSummary {
    int32_t target_building_id = -1;
    std::string target_name;
    StockpileLinkMode mode = StockpileLinkMode::GiveToPile;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct StockpileDetailEntry {
    int32_t building_id = -1;
    int32_t stockpile_number = -1;
    std::string display_name;
    std::string custom_name;
    int32_t z = -30000;
    int32_t center_x = -30000;
    int32_t center_y = -30000;
    int32_t total_tiles = 0;
    int32_t occupied_tiles = 0;
    uint32_t category_mask = 0; // bit0..bit16 对应 kStockpileCat*
    bool allow_organic = true;
    bool allow_inorganic = true;
    uint8_t core_quality_mask = kQualityAllMask;
    uint8_t total_quality_mask = kQualityAllMask;
    int32_t max_barrels = 0;
    int32_t max_bins = 0;
    int32_t max_wheelbarrows = 0;
    int32_t assigned_barrels = 0;
    int32_t assigned_bins = 0;
    int32_t assigned_wheelbarrows = 0;
    bool use_links_only = false;
    std::vector<StockpileLinkSummary> links;
};

struct LinkableWorkshopEntry {
    int32_t building_id = -1;
    std::string display_name;
    std::string raw_type_key;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct SquadBarracksAssignment {
    int32_t squad_id = -1;
    std::string squad_name;
    bool sleep = false;
    bool train = false;
    bool indiv_eq = false;
    bool squad_eq = false;
};

struct ZoneAssignableAnimal {
    int32_t unit_id = -1;
    std::string display_name;
    std::string race_name;
    bool is_male = false;
    bool is_adult = true;
    bool is_grazer = false;
    bool is_caged = false;
    bool is_pet = false;
    bool is_tame = true;
    bool can_assign_pond = true;
    bool unit_missing = false;
    int32_t assigned_zone_id = -1;
};

struct SiteLocationOption {
    int32_t location_id = -1;
    LocationKind kind = LocationKind::None;
    std::string display_name;
    std::string detail; // 神明/教派名或行会职业名
    int32_t attached_zone_count = 0;
};

struct TempleDeityOption {
    int32_t id = -1;
    bool is_religion = false; // false=WORSHIP_HFID(神明), true=RELIGION_ENID(教团)
    std::string display_name;
};

struct GuildProfessionOption {
    int32_t profession_id = -1;
    std::string raw_key;
    std::string display_name;
};

struct CivzoneDetailEntry {
    int32_t building_id = -1;
    int32_t zone_num = -1;
    int32_t raw_civzone_type = -1;
    std::string zone_type_key;
    std::string display_name;
    std::string custom_name;
    bool active = true;
    int32_t z = -30000;
    int32_t center_x = -30000;
    int32_t center_y = -30000;
    int32_t total_tiles = 0;
    int32_t room_furniture_count = 0;
    // 房间归属（Bedroom / Office / Tomb 等）
    bool accepts_owner = false;
    int32_t owner_unit_id = -1;
    std::string owner_name;
    // 墓室 / 水塘 / 采果特殊开关
    bool tomb_allow_citizens = true;
    bool tomb_allow_pets = false;
    bool pond_keep_filled = false;
    bool gather_trees = true;
    bool gather_shrubs = true;
    bool gather_fallen = true;
    // 牧场 / 陷坑已指派动物
    std::vector<int32_t> assigned_unit_ids;
    // 兵营已绑定小队
    std::vector<SquadBarracksAssignment> barracks_squads;
    // 关联场所（医院 / 神殿 / 酒馆 / 图书馆 / 行会）
    int32_t location_id = -1;
    LocationKind location_kind = LocationKind::None;
    std::string location_name;
    std::string location_detail;
    // 医院配额（折算后的直观单位：夹板1、缝合线15000/轴、布匹10000/匹、拐杖1、石膏粉150/袋、水桶1、肥皂150/块）
    int32_t hospital_beds = 0;
    int32_t hospital_tables = 0;
    int32_t hospital_traction_benches = 0;
    int32_t hospital_containers = 0;
    uint8_t hospital_medical_roles = 0; // bit0=诊断, bit1=手术, bit2=接骨；实际医院岗位
    int32_t desired_splints = 5;
    int32_t desired_thread_spools = 5;
    int32_t desired_cloth_bolts = 5;
    int32_t desired_crutches = 5;
    int32_t desired_powder_bags = 5;
    int32_t desired_buckets = 2;
    int32_t desired_soap_bars = 5;
    int32_t count_splints = 0;
    int32_t count_thread_raw = 0;
    int32_t count_cloth_raw = 0;
    int32_t count_crutches = 0;
    int32_t count_powder_raw = 0;
    int32_t count_buckets = 0;
    int32_t count_soap_raw = 0;
};

struct BurrowZLayerSpans {
    int32_t z = -30000;
    std::vector<TileRowSpan> spans;
};

struct BurrowDetailEntry {
    int32_t burrow_id = -1;
    std::string display_name;
    std::string raw_name;
    bool limit_workshops = false;
    // DF v50 中 suspended == false 表示防区处于激活限行状态（紧急避难/驻守生效）；suspended == true 表示暂停限行
    bool paused = false;
    int32_t total_tiles = 0;
    int32_t center_x = -30000;
    int32_t center_y = -30000;
    int32_t center_z = -30000;
    std::vector<int32_t> assigned_unit_ids;
    std::vector<BurrowZLayerSpans> z_layers; // 供地图画布渲染防区覆盖瓦片
};

struct AssignableCitizenBrief {
    int32_t unit_id = -1;
    std::string display_name;
    std::string raw_profession;
    bool is_adult = true;
    bool can_assign_burrow = true;
    bool has_bedroom = false;
    bool has_office = false;
    bool has_tomb = false;
};

struct Phase8ZonesBurrowsSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t active_emergency_burrow_count = 0; // 当前未暂停且指派了市民的激活防区数
    std::vector<StockpileDetailEntry> stockpiles;
    std::vector<LinkableWorkshopEntry> linkable_workshops;
    std::vector<CivzoneDetailEntry> zones;
    std::vector<SiteLocationOption> locations;
    std::vector<TempleDeityOption> deities;
    std::vector<GuildProfessionOption> guild_professions;
    std::vector<ZoneAssignableAnimal> animals;
    std::vector<AssignableCitizenBrief> citizens;
    std::vector<BurrowDetailEntry> burrows;
};

// ----------------------------------------------------------------------------
// 2) M8 深度实体检视面板快照模型（Unit Inspector & Building/Workshop/Room Inspector）
// ----------------------------------------------------------------------------

struct UnitEmotionThoughtEntry {
    std::string emotion_key;    // ENUM_KEY_STR(emotion_type, type)
    std::string thought_caption;// ENUM_ATTR(unit_thought_type, caption, thought) 或键值
    int32_t strength = 0;
    int32_t severity = 0;
    int32_t year = 0;
    int32_t year_tick = 0;
};

struct UnitNeedEntry {
    std::string need_key;       // ENUM_KEY_STR(need_type, id)
    std::string deity_name;     // PrayOrMedidate 关联神明名
    int32_t focus_level = 0;    // < 0 表示需求未满足分心
    int32_t need_level = 0;
};

struct UnitWoundEntry {
    int32_t wound_id = -1;
    std::string body_part_summary;
    int32_t bleeding = 0;
    int32_t pain = 0;
    bool broken = false;
    bool infected = false;
    bool sutured = false;
    bool splinted = false;
    bool artery_torn = false;
};

struct UnitInventoryEntry {
    int32_t item_id = -1;
    std::string display_name;
    std::string mode_key;       // "Worn" | "Weapon" | "Hauled" | "Strapped" | "StuckIn"
    std::string body_part_name;
    int32_t quality = 0;        // 0..6
    int32_t wear = 0;           // 0..3
};

struct UnitRelationEntry {
    int32_t target_unit_id = -1;
    int32_t target_hf_id = -1;
    std::string relation_key;   // "Spouse" | "Mother" | "Father" | "Child" | "Lover" | "Deity" | "Friend" | "Grudge" | "PetOwner"
    std::string target_name;
    int32_t strength = 0;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct UnitOwnedRoomEntry {
    int32_t building_id = -1;
    std::string display_name;
    std::string zone_type_key;
    int32_t furniture_count = 0;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct UnitSkillDetailEntry {
    std::string skill_key;
    std::string skill_caption;
    int32_t rating = 0;
    int32_t experience = 0;
};

struct UnitAttributeEntry {
    bool is_mental = false;
    std::string attr_key;
    int32_t value = 1000;
    int32_t max_value = 2000;
};

struct Phase8UnitInspectorSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    bool valid = false;
    int32_t unit_id = -1;
    std::string display_name;
    std::string nickname;
    std::string race_name;
    std::string caste_key;
    int8_t sex = -1; // 0=雌, 1=雄, -1=无
    int32_t age_years = 0;
    std::string raw_profession;
    std::string current_job;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    bool is_citizen = false;
    bool is_resident = false;
    bool is_visitor = false;
    bool is_animal = false;
    bool is_tame = false;
    bool is_pet = false;
    int32_t stress = 0;
    int32_t longterm_stress = 0;
    uint8_t stress_tier = 1;
    int32_t current_focus = 0;
    int32_t undistracted_focus = 0;
    // 医疗诊断摘要
    bool needs_healthcare = false;
    bool needs_diagnosis = false;
    bool needs_recovery = false;
    bool needs_immobilize = false;
    bool needs_dressing = false;
    bool needs_suture = false;
    bool needs_crutch = false;
    std::string medical_summary;
    // 驱逐 / 屠宰 / 阉割状态
    bool can_expel = false;
    std::string cannot_expel_reason;
    bool can_slaughter = false;
    bool marked_for_slaughter = false;
    bool is_geldable = false;
    bool is_gelded = false;
    bool marked_for_gelding = false;
    std::vector<std::string> personality_facets;
    std::vector<std::string> preferences;
    std::vector<UnitEmotionThoughtEntry> emotions;
    std::vector<UnitNeedEntry> unmet_needs;
    std::vector<UnitWoundEntry> wounds;
    std::vector<UnitInventoryEntry> inventory;
    std::vector<UnitRelationEntry> relations;
    std::vector<UnitOwnedRoomEntry> owned_rooms;
    std::vector<UnitSkillDetailEntry> skills;
    std::vector<UnitAttributeEntry> attributes;
};

struct WorkshopQueuedJobEntry {
    int32_t job_id = -1;
    int32_t queue_index = -1;
    std::string title;
    std::string raw_job_key;
    bool repeat = false;
    bool suspended = false;
    std::string worker_name;
};

struct WorkshopRecipeOption {
    int32_t recipe_id = 0;      // 后端稳定配方索引
    int32_t raw_job_type = -1;  // df::job_type
    std::string reaction_code;  // CustomReaction 的 reaction->code，常规为空
    std::string raw_name;       // 英文配方名（供词表翻译与英文搜索）
    std::string display_name;   // UTF-8 展示名
    int16_t item_type = -1;
    int16_t item_subtype = -1;
    int16_t mat_type = -1;
    int32_t mat_index = -1;
    uint32_t material_category_whole = 0;
};

struct FarmCropOption {
    int16_t plant_id = -1;
    std::string plant_code;
    std::string raw_name;
    std::string display_name;
    int32_t available_seeds = 0;
    std::array<bool, 4> season_allowed{false, false, false, false}; // 春/夏/秋/冬
};

struct BuildingContainedItemEntry {
    int32_t item_id = -1;
    std::string display_name;
    bool is_architecture = false;
};

struct Phase8BuildingInspectorSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    bool valid = false;
    int32_t building_id = -1;
    std::string display_name;
    std::string raw_type_name;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    int32_t width = 1;
    int32_t height = 1;
    bool is_actual = true;
    bool is_constructed = true;
    bool is_suspended = false;
    bool marked_for_removal = false;
    bool can_deconstruct = false;
    // 车间/熔炉队列与工人配置
    bool is_workshop_or_furnace = false;
    int32_t min_skill_level = 0;
    int32_t max_skill_level = 3000; // 3000 表示不限上限
    int32_t max_general_orders = 5;
    bool block_general_orders = false;
    std::vector<int32_t> permitted_worker_ids;
    std::vector<WorkshopQueuedJobEntry> jobs;
    std::vector<WorkshopRecipeOption> available_recipes;
    // 农田四季轮作与施肥
    bool is_farm_plot = false;
    bool seasonal_fertilize = false;
    int32_t current_fertilization = 0;
    int32_t max_fertilization = 0;
    std::array<int16_t, 4> season_plant_ids{-1, -1, -1, -1};
    std::vector<FarmCropOption> available_crops;
    // 房间/区域归属指派
    bool is_civzone = false;
    bool accepts_owner = false;
    int32_t owner_unit_id = -1;
    std::string owner_name;
    std::vector<AssignableCitizenBrief> assignable_citizens;
    std::vector<BuildingContainedItemEntry> contained_items;
};

// ----------------------------------------------------------------------------
// 3) M8 全局库存、厨房禁令与经济石材管理快照模型
// ----------------------------------------------------------------------------

struct StockGroupEntry {
    int16_t item_type = -1;
    int16_t item_subtype = -1;
    int16_t mat_type = -1;
    int32_t mat_index = -1;
    std::string category_key;  // "BAR" | "BOULDER" | "BLOCKS" | "WOOD" | "FOOD" | "DRINK" | "SEEDS" | "PLANT" | "WEAPON" | "ARMOR" | "FURNITURE" | "CRAFTS" | "OTHER"
    std::string item_type_key; // ENUM_KEY_STR(item_type, ...)
    std::string raw_name;
    std::string display_name;
    int32_t stack_total = 0;   // getStackSize() 累加总数量
    int32_t item_count = 0;    // 独立 df::item 实体数
    int32_t forbidden_count = 0;
    int32_t dump_count = 0;
    int32_t melt_count = 0;
    bool can_melt = false;
    int32_t sample_x = -30000;
    int32_t sample_y = -30000;
    int32_t sample_z = -30000;
};

struct KitchenItemEntry {
    bool is_plant_seed_group = false; // true 表示植物原料+种子联动条目 (plant_id >= 0)
    int32_t plant_id = -1;
    int16_t item_type = -1;
    int16_t item_subtype = -1;
    int16_t mat_type = -1;
    int32_t mat_index = -1;
    std::string raw_name;
    std::string display_name;
    int32_t available_amount = 0;
    int32_t seed_amount = 0;
    bool can_cook = true;
    bool allow_cook = true;
    bool can_seed_cook = false;
    bool allow_seed_cook = false;
    bool can_brew = false;
    bool allow_brew = true;
};

struct EconomicStoneEntry {
    int32_t mat_index = -1;
    std::string raw_id;
    std::string raw_name;
    std::string display_name;
    bool is_flux = false;
    bool is_metal_ore = false;
    int32_t available_boulders = 0;
    // restricted_as_economic == true 对应 plotinfo->economic_stone[mat_index] != 0（保护为经济石材，禁止普通石工消耗）
    bool restricted_as_economic = true;
};

struct Phase8StocksKitchenSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t total_stock_items = 0;
    std::vector<StockGroupEntry> stock_groups;
    std::vector<KitchenItemEntry> kitchen_items;
    std::vector<EconomicStoneEntry> economic_stones;
};

// ----------------------------------------------------------------------------
// 4) Phase 8 命令载荷
// ----------------------------------------------------------------------------

struct Phase8CommandPayload {
    // 框选坐标（供储藏区/活动区域/防区涂刷与擦除复用）
    int32_t corner_ax = -30000;
    int32_t corner_ay = -30000;
    int32_t corner_az = -30000;
    int32_t corner_bx = -30000;
    int32_t corner_by = -30000;
    int32_t corner_bz = -30000;
    bool erase = false;

    // 储藏区涂刷、参数配置与物流链接
    int32_t building_id = -1;         // -1 表示新建储藏区/活动区域；>=0 表示扩展/擦除/修改指定建筑
    int32_t target_building_id = -1;  // 储藏区链接对端建筑 ID
    uint32_t stockpile_category_mask = kStockpileCatAllMask;
    bool allow_organic = true;
    bool allow_inorganic = true;
    uint8_t core_quality_mask = kQualityAllMask;
    uint8_t total_quality_mask = kQualityAllMask;
    int32_t max_barrels = 0;
    int32_t max_bins = 0;
    int32_t max_wheelbarrows = 0;
    bool use_links_only = false;
    StockpileLinkMode link_mode = StockpileLinkMode::GiveToPile;
    bool enable_flag = true;
    std::string custom_name;

    // 活动区域、医院配额、牧场动物、场所绑定与兵营小队配置
    CivzoneKind civzone_kind = CivzoneKind::MeetingHall;
    bool tomb_allow_citizens = true;
    bool tomb_allow_pets = false;
    bool pond_keep_filled = false;
    bool gather_trees = true;
    bool gather_shrubs = true;
    bool gather_fallen = true;
    LocationKind location_kind = LocationKind::None;
    int32_t location_id = -1;          // -1 表示新建对应类型场所；>=0 表示绑定既有场所（location_kind==None 时解绑）
    int32_t deity_or_religion_id = -1; // 神殿信奉对象 ID（-1 表示泛神殿）
    bool deity_is_religion = false;
    int32_t guild_profession_id = -1;  // 行会职业 df::profession
    int32_t desired_splints = 5;
    int32_t desired_thread_spools = 5;
    int32_t desired_cloth_bolts = 5;
    int32_t desired_crutches = 5;
    int32_t desired_powder_bags = 5;
    int32_t desired_buckets = 2;
    int32_t desired_soap_bars = 5;
    int32_t squad_id = -1;
    bool squad_sleep = false;
    bool squad_train = false;
    bool squad_indiv_eq = false;
    bool squad_squad_eq = false;

    // 防区管理
    int32_t burrow_id = -1;
    bool limit_workshops = false;
    bool burrow_paused = false;

    // 单位检视与车间/农田/房间控制
    int32_t unit_id = -1;
    int32_t job_id = -1;
    int32_t recipe_id = -1;
    int32_t target_index = 0;
    int32_t min_skill_level = 0;
    int32_t max_skill_level = 3000;
    int32_t max_general_orders = 5;
    bool block_general_orders = false;
    std::vector<int32_t> worker_unit_ids;
    std::array<int16_t, 4> season_plant_ids{-1, -1, -1, -1};
    bool seasonal_fertilize = false;

    // 全局库存批处理、厨房禁令与经济石材开关
    StockBatchAction stock_action = StockBatchAction::Forbid;
    int16_t item_type = -1;
    int16_t item_subtype = -1;
    int16_t mat_type = -1;
    int32_t mat_index = -1;
    int32_t plant_id = -1;
    bool is_plant_seed_group = false;
    bool kitchen_toggle_brew = false;   // false=切换烹饪(Cook)，true=切换酿造(Brew)
    bool kitchen_toggle_seeds = false;  // is_plant_seed_group 时区分切换种子烹饪还是植物本体烹饪
};

} // namespace modern_ui
