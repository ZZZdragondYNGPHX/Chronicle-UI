#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace modern_ui {

struct WorldCoord;

// ============================================================================
// Phase 7 — M6 挖掘地形指令、建筑蓝图放置、选材弹窗与机关连线契约
// ============================================================================

// 前端按需采集门控位（常规无面板帧 flags == 0，确保 250 名市民常规快照稳定 < 500 us）
inline constexpr uint32_t kDemandNone                = 0u;
inline constexpr uint32_t kDemandPhase7Construction  = 1u << 0; // 打开建造/蓝图/选材或悬停预览时置位
inline constexpr uint32_t kDemandPhase7Mechanisms    = 1u << 1; // 打开机关连线或拉杆面板时置位
inline constexpr uint32_t kDemandPhase7Hauling       = 1u << 2; // 打开货运路线/轨道站面板时置位
inline constexpr uint32_t kDemandPhase8ZonesBurrows  = 1u << 3; // 打开储藏区/活动区域/防区抽屉或涂刷激活时置位
inline constexpr uint32_t kDemandPhase8UnitInspector = 1u << 4; // 打开单位深度检视面板时置位
inline constexpr uint32_t kDemandPhase8BldInspector  = 1u << 5; // 打开建筑/车间/农田/房间检视面板时置位
inline constexpr uint32_t kDemandPhase8StocksKitchen = 1u << 6; // 打开全局库存/厨房/石材面板时置位
inline constexpr uint32_t kDemandPhase9Nobles        = 1u << 7; // 打开贵族与行政官页签时置位
inline constexpr uint32_t kDemandPhase9Trade         = 1u << 8; // 打开贸易站与商队以物易物页签时置位
inline constexpr uint32_t kDemandPhase9Diplomacy     = 1u << 9; // 打开外交协定与请愿页签时置位
inline constexpr uint32_t kDemandPhase9Missions      = 1u << 10;// 打开世界地图军团远征页签时置位
inline constexpr uint32_t kDemandPhase9Justice       = 1u << 11;// 打开司法审讯与地牢页签时置位
inline constexpr uint32_t kDemandPhase9LogsArtifacts = 1u << 12;// 打开传世神器或战报事件日志页签时置位
inline constexpr uint32_t kDemandMinimap             = 1u << 13;

enum class DesignationTool : uint8_t {
    None = 0,
    Mine = 1,               // 挖掘岩壁/矿脉 (tile_dig_designation::Default)
    Channel = 2,            // 向下挖沟渠 (tile_dig_designation::Channel)
    UpStair = 3,            // 挖掘上行阶梯 (tile_dig_designation::UpStair)
    DownStair = 4,          // 挖掘下行阶梯 (tile_dig_designation::DownStair)
    UpDownStair = 5,        // 挖掘双向阶梯 (tile_dig_designation::UpDownStair)
    Ramp = 6,               // 挖掘坡道 (tile_dig_designation::Ramp)
    ChopTrees = 7,          // 砍伐树木 (树木格 Default)
    GatherPlants = 8,       // 采集地面灌木植物 (灌木格 Default)
    SmoothStone = 9,        // 打磨粗糙石墙/石地 (粗糙岩面 des.bits.smooth = 1)
    EngraveStone = 10,      // 雕琢已打磨石墙/石地 (光滑岩面 des.bits.smooth = 2)
    CarveFortification = 11,// 凿刻射击垛口 (光滑石墙 des.bits.smooth = 1，粗糙石墙先打磨或对光滑墙直接凿垛)
    CarveTrack = 12,        // 雕凿矿车轨道 (occ.bits.carve_track_north/south/east/west)
    TrafficHigh = 13,       // 高频通道权重 (tile_traffic::High)
    TrafficNormal = 14,     // 标准通道权重 (tile_traffic::Normal)
    TrafficLow = 15,        // 低频通道权重 (tile_traffic::Low)
    TrafficRestricted = 16, // 限行通道权重 (tile_traffic::Restricted)
    ItemForbid = 17,        // 禁用地面物品 (flags.bits.forbid = true)
    ItemReclaim = 18,       // 解禁回收物品 (flags.bits.forbid = false)
    ItemDump = 19,          // 标记倾倒物品 (flags.bits.dump = true)
    ItemUndump = 20,        // 取消倾倒标记 (flags.bits.dump = false)
    ItemMelt = 21,          // 标记熔炼金属物 (flags.bits.melt = true)
    ItemUnmelt = 22,        // 取消熔炼标记 (flags.bits.melt = false)
    ItemHide = 23,          // 隐藏物品显示 (flags.bits.hidden = true)
    ItemUnhide = 24,        // 取消隐藏物品 (flags.bits.hidden = false)
    EraseDesignation = 25,  // 擦除挖掘/打磨/轨道标记或取消未完工地形建造
};

enum class BlueprintKind : uint8_t {
    None = 0,
    Construction = 1, // 墙/地板/坡道/阶梯/垛口/建造轨道 (df::construction_type)
    Workshop = 2,     // 车间 (df::workshop_type + custom_type)
    Furnace = 3,      // 熔炉 (df::furnace_type + custom_type)
    Furniture = 4,    // 家具与门窗设施 (df::building_type: Bed/Table/Chair/Door/Floodgate/Well/TradeDepot 等)
    Bridge = 5,       // 桥梁/吊桥 (df::building_type::Bridge, WxH + BridgeDirection)
    Trap = 6,         // 机关陷阱与轨道站 (df::trap_type: Lever/PressurePlate/CageTrap/StoneFallTrap/WeaponTrap/TrackStop)
    SiegeEngine = 7,  // 攻城器械 (df::siegeengine_type: Catapult/Ballista/BoltThrower)
    FarmPlot = 8,     // 农田 (df::building_type::FarmPlot, WxH，无需选材)
    RoadDirt = 9,     // 土路 (df::building_type::RoadDirt, WxH，无需选材)
    RoadPaved = 10,   // 铺石路 (df::building_type::RoadPaved, WxH)
    Mechanical = 11,  // 机械动力组件 (GearAssembly/AxleHorizontal/AxleVertical/WaterWheel/Windmill/ScrewPump/Rollers)
};

// 桥梁收放方向（严格对齐 df::building_bridgest::T_direction）
enum class BridgeDirection : int8_t {
    Retracting = -1,
    Left = 0,
    Right = 1,
    Up = 2,
    Down = 3,
};

// 轨道站倾倒方向
enum class TrackDumpDir : uint8_t {
    None = 0,
    North = 1, // dump_x_shift = 0, dump_y_shift = -1
    South = 2, // dump_x_shift = 0, dump_y_shift = +1
    East = 3,  // dump_x_shift = +1, dump_y_shift = 0
    West = 4,  // dump_x_shift = -1, dump_y_shift = 0
};

struct BlueprintSpec {
    BlueprintKind kind = BlueprintKind::None;
    // 对应 DF 枚举值：
    // - Construction: df::construction_type (Wall=1, Floor=2, Ramp=6, UpStair=3, DownStair=4, UpDownStair=5, Fortification=0, TrackNS=11, TrackEW=16, TrackNSEW=21 等)
    // - Workshop: df::workshop_type (Carpenters=0..Tool=24, Custom=23)
    // - Furnace: df::furnace_type (WoodFurnace=0..MagmaKiln=6, Custom=7)
    // - Furniture / Mechanical: df::building_type (Bed=1, Table=2, Chair=0, Door=8, Floodgate=9, Hatch=35, Well=18, GearAssembly=40, AxleHorizontal=41, AxleVertical=42, WaterWheel=43, Windmill=44, ScrewPump=33, Rollers=50 等)
    // - Trap: df::trap_type (Lever=0, PressurePlate=1, CageTrap=2, StoneFallTrap=3, WeaponTrap=4, TrackStop=5)
    // - SiegeEngine: df::siegeengine_type (Catapult=0, Ballista=1, BoltThrower=2)
    int32_t subtype = -1;
    int32_t custom_type = -1; // 自定义车间/熔炉（如 SOAP_MAKER / SCREW_PRESS）在 world->raws.buildings.all 中的 id；常规为 -1
    int32_t width = 1;        // 可变尺寸蓝图（Bridge/FarmPlot/Road/Axle/Rollers/Construction 框选）宽 >= 1
    int32_t height = 1;       // 可变尺寸蓝图高 >= 1
    // Bridge: BridgeDirection(-1..3);
    // ScrewPump/Rollers: df::screw_pump_direction (0=FromNorth 纵向, 1=FromEast 横向, 2=FromSouth 纵向, 3=FromWest 横向);
    // SiegeEngine: 0=北(North), 1=东(East), 2=南(South), 3=西(West) -> 后端映射为 df::siegeengine_orientation((dir&3)*2);
    // AxleHorizontal/WaterWheel: 0=水平(东西), 1=垂直(南北)
    int32_t direction = 0;
    // 轨道站初始参数（仅 Trap + TrackStop 时使用）
    int32_t track_stop_friction = 50000;
    TrackDumpDir track_stop_dump = TrackDumpDir::None;

    bool operator==(const BlueprintSpec&) const noexcept = default;
};

struct MaterialChoice {
    bool auto_closest = true; // true 表示由模拟线程按最近曼哈顿距离自动挑可用合规物品；false 表示按下方精确分组挑拣
    int32_t item_type = -1;   // df::item_type
    int32_t item_subtype = -1;
    int32_t mat_type = -1;
    int32_t mat_index = -1;

    bool operator==(const MaterialChoice&) const noexcept = default;
};

struct FrontendBlueprintQuery {
    bool active = false;
    BlueprintSpec spec{};
    int32_t anchor_x = -30000;
    int32_t anchor_y = -30000;
    int32_t anchor_z = -30000;

    bool operator==(const FrontendBlueprintQuery&) const noexcept = default;
};

struct FrontendDemandState {
    uint32_t flags = kDemandNone;
    FrontendBlueprintQuery blueprint_query{};
    int32_t selected_trigger_building_id = -1;
    int32_t inspected_unit_id = -1;
    int32_t inspected_building_id = -1;
    int32_t selected_trade_depot_id = -1;

    bool operator==(const FrontendDemandState&) const noexcept = default;
};

// 选材弹窗候选材料组（按 item_type + item_subtype + mat_type + mat_index 聚合可用非禁用物品）
struct MaterialCandidateGroup {
    int32_t item_type = -1;
    int32_t item_subtype = -1;
    int32_t mat_type = -1;
    int32_t mat_index = -1;
    std::string item_type_key; // 如 "BOULDER", "BLOCKS", "WOOD", "BAR", "BED", "DOOR", "TRAPPARTS"
    std::string raw_name;      // 英文原名（如 "granite boulder", "oak logs", "iron bars"）
    std::string display_name;  // UTF-8 展示名（供词表翻译与拼音检索）
    int32_t available_count = 0;
    int32_t nearest_distance = 0; // 距 anchor（若有效）或视口中心的最近曼哈顿距离
    bool economic_warning = false; // 是否属于经济矿石/金属
};

// 蓝图占地与碰撞/承重实时校验反馈
struct BlueprintFootprintPreview {
    bool valid_query = false;
    BlueprintKind queried_kind = BlueprintKind::None;
    int32_t queried_subtype = -1;
    int32_t queried_custom_type = -1;
    int32_t queried_direction = 0;
    int32_t origin_x = -30000;
    int32_t origin_y = -30000;
    int32_t origin_z = -30000;
    int32_t width = 1;
    int32_t height = 1;
    int32_t required_item_count = 0; // 0 表示无需建材（如 FarmPlot / RoadDirt）
    bool requires_material = false;
    bool has_support = true;
    bool tiles_free = false;
    bool materials_available = false;
    bool can_place = false;
    std::string blocked_reason_key; // "", "out_of_bounds", "unexplored", "blocked_tile", "no_support", "needs_magma", "no_material"
    // 行优先 width * height，1 表示该格合法可建，0 表示冲突阻挡（供前端逐格绿/红像素级高亮）
    std::vector<uint8_t> tile_valid_mask;
};

// 自定义车间/熔炉定义条目（如肥皂坊、螺旋压榨机）
struct CustomBuildingDefItem {
    bool is_furnace = false;
    int32_t custom_type = -1;
    std::string code;         // 如 "SOAP_MAKER", "SCREW_PRESS"
    std::string raw_name;     // 如 "Soap Maker's Workshop", "Screw Press"
    int32_t dim_x = 3;
    int32_t dim_y = 3;
};

// 机关触发器（拉杆 Lever / 压力板 PressurePlate）条目
struct MechanismTriggerLinkInfo {
    int32_t target_building_id = -1;
    std::string target_name;
    std::string target_type_key;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    bool pending_job = false; // true 表示正在连线施工中（LinkBuildingToTrigger 任务在途）
};

struct MechanismTriggerItem {
    int32_t building_id = -1;
    bool is_pressure_plate = false;
    std::string display_name;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    bool constructed = false;
    bool pulled_or_active = false;
    bool pull_job_pending = false;
    bool pull_job_repeat = false;
    std::vector<MechanismTriggerLinkInfo> links;
};

// 可被拉杆/压力板连线控制的受控目标建筑
struct MechanismLinkableTarget {
    int32_t building_id = -1;
    std::string display_name;
    std::string building_type_key; // "Bridge", "Door", "Floodgate", "Hatch", "GrateWall", "GrateFloor", "BarsVertical", "BarsFloor", "Cage", "Chain", "Support", "GearAssembly", "Weapon"
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    int32_t distance_to_trigger = 0;
    bool already_linked_to_selected = false;
};

// 货运路线与站点摘要
struct HaulingStopSummary {
    int32_t stop_id = -1;
    std::string name;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    int32_t linked_stockpiles = 0;
};

struct HaulingRouteSummary {
    int32_t route_id = -1;
    std::string name;
    int32_t assigned_minecarts = 0;
    std::vector<HaulingStopSummary> stops;
};

struct Phase7ConstructionSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t free_mechanism_count = 0; // 可用于机关连线的空闲 TRAPPARTS 数量（连线一次需 2 个）
    int32_t free_minecart_count = 0;  // 可分配给货运路线的空闲矿车 (TOOL:ITEM_TOOL_MINECART) 数量
    std::vector<CustomBuildingDefItem> custom_buildings;
    BlueprintFootprintPreview footprint;
    std::vector<MaterialCandidateGroup> material_groups;
    std::vector<MechanismTriggerItem> triggers;
    std::vector<MechanismLinkableTarget> linkable_targets;
    std::vector<HaulingRouteSummary> hauling_routes;
};

struct Phase7CommandPayload {
    // 1) ApplyDesignationBox: 对 [corner_a .. corner_b] 闭区间应用 tool + priority(1..7) + auto_mine_veins
    DesignationTool designation_tool = DesignationTool::None;
    int32_t corner_ax = -30000;
    int32_t corner_ay = -30000;
    int32_t corner_az = -30000;
    int32_t corner_bx = -30000;
    int32_t corner_by = -30000;
    int32_t corner_bz = -30000;
    int32_t priority = 4;        // 1..7 -> priority * 1000
    bool auto_mine_veins = false;// occ.bits.dig_auto

    // 2) PlaceBlueprint: 放置建筑蓝图或框选建造地形
    BlueprintSpec blueprint{};
    MaterialChoice material{};

    // 3) ConfigureTrackStop / LinkMechanismTrigger / PullLever / HaulingRoute
    int32_t trigger_building_id = -1;
    int32_t target_building_id = -1;
    MaterialChoice mechanism_mat_trigger{}; // 连线触发端机关材料（默认 auto_closest）
    MaterialChoice mechanism_mat_target{};  // 连线受控端机关材料（默认 auto_closest）
    bool high_priority_pull = false;
    bool repeat_pull = false;
    bool cancel_pull = false;

    int32_t route_id = -1;
    int32_t stop_id = -1;
    std::string route_or_stop_name;
    bool assign_free_minecart = true;
};

// 纯值辅助：规范化三维框选闭区间 [min..max]
inline void normalizeBoxBounds(int32_t ax, int32_t ay, int32_t az,
                               int32_t bx, int32_t by, int32_t bz,
                               int32_t& min_x, int32_t& min_y, int32_t& min_z,
                               int32_t& max_x, int32_t& max_y, int32_t& max_z) noexcept {
    min_x = ax < bx ? ax : bx;
    max_x = ax < bx ? bx : ax;
    min_y = ay < by ? ay : by;
    max_y = ay < by ? by : ay;
    min_z = az < bz ? az : bz;
    max_z = az < bz ? bz : az;
}

// 纯值辅助：根据框选矩形 [min_x..max_x, min_y..max_y] 计算某格 (x, y) 的轨道连通方向位 (N=1, S=2, E=4, W=8)
inline uint8_t computeTrackConnectivityMask(int32_t x, int32_t y,
                                            int32_t min_x, int32_t min_y,
                                            int32_t max_x, int32_t max_y) noexcept {
    if (min_x == max_x && min_y == max_y) {
        return 0x03u; // 单格默认南北向 (N|S)
    }
    uint8_t mask = 0u;
    if (y > min_y) mask |= 0x01u; // North (y - 1 在框内)
    if (y < max_y) mask |= 0x02u; // South (y + 1 在框内)
    if (x < max_x) mask |= 0x04u; // East  (x + 1 在框内)
    if (x > min_x) mask |= 0x08u; // West  (x - 1 在框内)
    return mask;
}

} // namespace modern_ui
