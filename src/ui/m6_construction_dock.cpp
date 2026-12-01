#include "m6_construction_dock.h"

#include "bridge/viewport_projector.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kM6WindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

constexpr ImGuiWindowFlags kM6PreviewCanvasFlags =
    ImGuiWindowFlags_NoInputs |
    ImGuiWindowFlags_NoBackground |
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

struct DesignationDef {
    DesignationTool tool;
    uint8_t category; // 0=DigStairs, 1=GatherModify, 2=Traffic, 3=Items, 4=Erase
    const char* zh_label;
    const char* tip;
};

constexpr DesignationDef kDesignationDefs[] = {
    {DesignationTool::Mine,              0, "挖矿",     "挖掘岩壁与矿脉 (Default)"},
    {DesignationTool::Channel,           0, "挖沟渠",   "向下开凿沟渠并移除下方地面"},
    {DesignationTool::UpStair,           0, "上阶梯",   "开凿向上通行的阶梯"},
    {DesignationTool::DownStair,         0, "下阶梯",   "开凿向下通行的阶梯"},
    {DesignationTool::UpDownStair,       0, "双阶梯",   "开凿上下贯通双向阶梯"},
    {DesignationTool::Ramp,              0, "挖坡道",   "挖掘上行斜坡"},

    {DesignationTool::ChopTrees,         1, "砍树",     "标记框内树木进行砍伐"},
    {DesignationTool::GatherPlants,      1, "采摘植物", "采摘地面灌木与野生植物"},
    {DesignationTool::SmoothStone,       1, "打磨石面", "打磨粗糙天然石壁与石地"},
    {DesignationTool::EngraveStone,      1, "雕琢石面", "在已打磨石壁与石地上雕琢浮雕"},
    {DesignationTool::CarveFortification,1, "凿刻垛口", "将光滑石壁凿刻为射击垛口"},
    {DesignationTool::CarveTrack,        1, "雕凿轨道", "在石地上雕凿矿车运行轨道"},

    {DesignationTool::TrafficHigh,       2, "高频通道", "提高寻路优先级 (High)"},
    {DesignationTool::TrafficNormal,     2, "标准通道", "恢复默认寻路权重 (Normal)"},
    {DesignationTool::TrafficLow,        2, "低频通道", "降低寻路优先级 (Low)"},
    {DesignationTool::TrafficRestricted, 2, "限行通道", "尽量绕行该区域 (Restricted)"},

    {DesignationTool::ItemForbid,        3, "禁用物品", "禁止矮人拾取框内地面物品"},
    {DesignationTool::ItemReclaim,       3, "解禁回收", "解除禁用标记并允许搬运使用"},
    {DesignationTool::ItemDump,          3, "标记倾倒", "标记地面物品运往垃圾倾倒区"},
    {DesignationTool::ItemUndump,        3, "取消倾倒", "取消框内物品的倾倒标记"},
    {DesignationTool::ItemMelt,          3, "标记熔炼", "标记金属物品送往熔炉回炉"},
    {DesignationTool::ItemUnmelt,        3, "取消熔炼", "取消框内物品的熔炼标记"},
    {DesignationTool::ItemHide,          3, "隐藏物品", "在地图视图中隐藏框内物品"},
    {DesignationTool::ItemUnhide,        3, "取消隐藏", "恢复显示框内已隐藏物品"},

    {DesignationTool::EraseDesignation,  4, "擦除标记", "清除挖掘、打磨、轨道标记或取消未完工地形施工"},
};

const char* designationToolLabel(DesignationTool tool) noexcept {
    for (const auto& def : kDesignationDefs) {
        if (def.tool == tool) {
            return def.zh_label;
        }
    }
    return "无工具";
}

struct BlueprintCatalogEntry {
    uint8_t category; // 0..7 matching BlueprintCategory
    BlueprintKind kind;
    int32_t subtype;
    int32_t default_w;
    int32_t default_h;
    int32_t default_dir;
    bool resizable;
    const char* zh_name;
    const char* en_name;
    const char* desc;
};

// 严格对齐 reference/dfhack/library/include/df/{construction,workshop,furnace,building,trap,siegeengine}_type.h
constexpr BlueprintCatalogEntry kBlueprintCatalog[] = {
    // 0: 地形墙地 (df::construction_type)
    {0, BlueprintKind::Construction, 1,  1, 1, 0, true,  "砌筑墙体",     "Wall",                "砌筑承重墙体，支持拖拽框选"},
    {0, BlueprintKind::Construction, 2,  1, 1, 0, true,  "铺砌地板",     "Floor",               "铺设平面地板，支持拖拽框选"},
    {0, BlueprintKind::Construction, 6,  1, 1, 0, true,  "砌筑坡道",     "Ramp",                "建造上行斜坡，支持拖拽框选"},
    {0, BlueprintKind::Construction, 3,  1, 1, 0, true,  "上行阶梯",     "UpStair",             "建造上行阶梯，支持拖拽框选"},
    {0, BlueprintKind::Construction, 4,  1, 1, 0, true,  "下行阶梯",     "DownStair",           "建造下行阶梯，支持拖拽框选"},
    {0, BlueprintKind::Construction, 5,  1, 1, 0, true,  "双向阶梯",     "UpDownStair",         "建造双向阶梯，支持拖拽框选"},
    {0, BlueprintKind::Construction, 0,  1, 1, 0, true,  "射击垛口",     "Fortification",       "建造可供弩手射击的防御垛口"},
    {0, BlueprintKind::Construction, 11, 1, 1, 0, true,  "南北轨道",     "TrackNS",             "建造南北向矿车轨道"},
    {0, BlueprintKind::Construction, 16, 1, 1, 0, true,  "东西轨道",     "TrackEW",             "建造东西向矿车轨道"},
    {0, BlueprintKind::Construction, 21, 1, 1, 0, true,  "十字轨道",     "TrackNSEW",           "建造十字交叉矿车轨道"},
    {0, BlueprintKind::Construction, 12, 1, 1, 0, false, "东北弯道轨道", "TrackNE",             "连接北与东的弯道轨道"},
    {0, BlueprintKind::Construction, 13, 1, 1, 0, false, "西北弯道轨道", "TrackNW",             "连接北与西的弯道轨道"},
    {0, BlueprintKind::Construction, 14, 1, 1, 0, false, "东南弯道轨道", "TrackSE",             "连接南与东的弯道轨道"},
    {0, BlueprintKind::Construction, 15, 1, 1, 0, false, "西南弯道轨道", "TrackSW",             "连接南与西的弯道轨道"},
    {0, BlueprintKind::Construction, 26, 1, 1, 0, false, "南北坡道轨道", "TrackRampNS",         "南北向爬坡矿车轨道"},
    {0, BlueprintKind::Construction, 31, 1, 1, 0, false, "东西坡道轨道", "TrackRampEW",         "东西向爬坡矿车轨道"},

    // 1: 生产车间 (df::workshop_type)
    {1, BlueprintKind::Workshop, 0,  3, 3, 0, false, "木匠坊",   "Carpenter's Workshop",   "打造木床、木桶、储物箱等木器"},
    {1, BlueprintKind::Workshop, 2,  3, 3, 0, false, "石匠坊",   "Mason's Workshop",       "切制石砖、石门、石桌与棺材"},
    {1, BlueprintKind::Workshop, 3,  3, 3, 0, false, "工艺坊",   "Craftsdwarf's Workshop", "制作工艺品、骨器、陶器和工具"},
    {1, BlueprintKind::Workshop, 15, 3, 3, 0, false, "酿酒坊",   "Still",                  "用作物与果实酿造矮人酒水"},
    {1, BlueprintKind::Workshop, 19, 3, 3, 0, false, "厨房",     "Kitchen",                "烹制简易、精细与丰盛熟食"},
    {1, BlueprintKind::Workshop, 5,  3, 3, 0, false, "铁匠锻炉", "Metalsmith's Forge",     "锻造金属武器、护甲与铁艺家具"},
    {1, BlueprintKind::Workshop, 6,  3, 3, 0, false, "岩浆锻炉", "Magma Forge",            "无需燃料的岩浆金属锻造炉"},
    {1, BlueprintKind::Workshop, 8,  3, 3, 0, false, "机械坊",   "Mechanic's Workshop",    "制作机关零件与牵引台部件"},
    {1, BlueprintKind::Workshop, 1,  3, 3, 0, false, "农事坊",   "Farmer's Workshop",      "挤奶、制酪、剪毛与加工植物"},
    {1, BlueprintKind::Workshop, 4,  3, 3, 0, false, "珠宝坊",   "Jeweler's Workshop",     "切割宝石并镶嵌装饰成品"},
    {1, BlueprintKind::Workshop, 7,  3, 3, 0, false, "制弓坊",   "Bowyer's Workshop",      "打造木制/骨制十字弩与弓"},
    {1, BlueprintKind::Workshop, 9,  5, 5, 0, false, "攻城坊",   "Siege Workshop",         "制造攻城器械零件与巨箭"},
    {1, BlueprintKind::Workshop, 10, 3, 3, 0, false, "屠宰坊",   "Butcher's Shop",         "屠宰牲畜获取肉类、油脂与骨皮"},
    {1, BlueprintKind::Workshop, 11, 3, 3, 0, false, "制革坊",   "Leather Works",          "用鞣制兽皮缝制皮甲、水袋与背包"},
    {1, BlueprintKind::Workshop, 12, 3, 3, 0, false, "鞣革坊",   "Tanner's Shop",          "将生兽皮鞣制为可用皮革"},
    {1, BlueprintKind::Workshop, 13, 3, 3, 0, false, "裁缝铺",   "Clothier's Shop",        "缝制布衣、斗篷、布袋与绳索"},
    {1, BlueprintKind::Workshop, 14, 3, 3, 0, false, "渔业坊",   "Fishery",                "清洗加工渔获并处理壳类"},
    {1, BlueprintKind::Workshop, 16, 3, 3, 0, false, "织布机",   "Loom",                   "将纱线与蛛丝织成布匹"},
    {1, BlueprintKind::Workshop, 17, 1, 1, 0, false, "手推磨",   "Quern",                  "人力研磨谷物面粉与染料"},
    {1, BlueprintKind::Workshop, 18, 5, 5, 0, false, "驯兽舍",   "Kennels",                "驯服动物与诱捕小型生物"},
    {1, BlueprintKind::Workshop, 20, 3, 3, 0, false, "制碱坊",   "Ashery",                 "以草木灰制取碱液与钾碱"},
    {1, BlueprintKind::Workshop, 21, 3, 3, 0, false, "染坊",     "Dyer's Shop",            "用天然染料为纱线和布匹染色"},
    {1, BlueprintKind::Workshop, 22, 1, 1, 0, false, "磨盘",     "Millstone",              "借助机械动力高速研磨谷物与染料"},

    // 2: 冶炼熔炉 (df::furnace_type)
    {2, BlueprintKind::Furnace, 0, 3, 3, 0, false, "木炭炉",     "Wood Furnace",        "燃烧原木生产木炭与草木灰"},
    {2, BlueprintKind::Furnace, 1, 3, 3, 0, false, "冶炼炉",     "Smelter",             "冶炼矿石、精钢、青铜与炼焦"},
    {2, BlueprintKind::Furnace, 2, 3, 3, 0, false, "玻璃炉",     "Glass Furnace",       "烧制绿玻璃、透明玻璃与水晶器皿"},
    {2, BlueprintKind::Furnace, 3, 3, 3, 0, false, "窑炉",       "Kiln",                "烧制陶罐、瓷砖与生石灰"},
    {2, BlueprintKind::Furnace, 4, 3, 3, 0, false, "岩浆冶炼炉", "Magma Smelter",       "借助地底岩浆免燃料冶炼金属"},
    {2, BlueprintKind::Furnace, 5, 3, 3, 0, false, "岩浆玻璃炉", "Magma Glass Furnace", "借助岩浆免燃料烧制玻璃制品"},
    {2, BlueprintKind::Furnace, 6, 3, 3, 0, false, "岩浆窑炉",   "Magma Kiln",          "借助岩浆免燃料烧制陶器与砖瓦"},

    // 3: 生活家具 (df::building_type)
    {3, BlueprintKind::Furniture, 1,  1, 1, 0, false, "床铺",   "Bed",               "供矮人休息睡眠的床铺"},
    {3, BlueprintKind::Furniture, 2,  1, 1, 0, false, "餐桌",   "Table",             "餐厅用餐桌或医院手术台"},
    {3, BlueprintKind::Furniture, 0,  1, 1, 0, false, "座椅",   "Chair",             "办公王座或餐厅座椅"},
    {3, BlueprintKind::Furniture, 14, 1, 1, 0, false, "衣柜",   "Cabinet",           "卧室衣物收纳柜"},
    {3, BlueprintKind::Furniture, 10, 1, 1, 0, false, "储物箱", "Box",               "房间个人箱柜或医院物资箱"},
    {3, BlueprintKind::Furniture, 3,  1, 1, 0, false, "棺材",   "Coffin",            "安葬逝去市民的石木棺椁"},
    {3, BlueprintKind::Furniture, 12, 1, 1, 0, false, "盔甲架", "Armor Stand",       "兵营存放盔甲的装备架"},
    {3, BlueprintKind::Furniture, 11, 1, 1, 0, false, "武器架", "Weapon Rack",       "兵营存放武器的兵器架"},
    {3, BlueprintKind::Furniture, 15, 1, 1, 0, false, "雕像",   "Statue",            "提升大厅与神殿美观度的雕像"},
    {3, BlueprintKind::Furniture, 18, 1, 1, 0, false, "水井",   "Well",              "从下方水源提水供饮用与清洗"},
    {3, BlueprintKind::Furniture, 26, 1, 1, 0, false, "靶场",   "Archery Target",    "弩手射击训练箭靶"},
    {3, BlueprintKind::Furniture, 45, 1, 1, 0, false, "牵引床", "Traction Bench",    "医院用于骨折牵引治疗的医疗床"},
    {3, BlueprintKind::Furniture, 48, 1, 1, 0, false, "巢箱",   "Nest Box",          "供家禽产蛋孵化的巢箱"},
    {3, BlueprintKind::Furniture, 49, 1, 1, 0, false, "蜂箱",   "Hive",              "养殖蜜蜂采集蜂蜜与蜂蜡"},
    {3, BlueprintKind::Furniture, 52, 1, 1, 0, false, "书架",   "Bookcase",          "图书馆存放书籍与卷轴的书架"},
    {3, BlueprintKind::Furniture, 46, 1, 1, 0, false, "纪念碑", "Slab",              "立碑悼念失踪或阵亡矮人以安抚亡魂"},
    {3, BlueprintKind::Furniture, 6,  5, 5, 0, false, "贸易站", "Trade Depot",       "接待商队篷车进行物资交易"},

    // 4: 门窗格栅 (df::building_type)
    {4, BlueprintKind::Furniture, 8,  1, 1, 0, false, "房门",   "Door",          "可上锁或连线控制的房门"},
    {4, BlueprintKind::Furniture, 9,  1, 1, 0, false, "水闸门", "Floodgate",     "由机关远程开关的阻水防线闸门"},
    {4, BlueprintKind::Furniture, 35, 1, 1, 0, false, "舱口盖", "Hatch",         "覆盖阶梯或竖井口的活板盖门"},
    {4, BlueprintKind::Furniture, 36, 1, 1, 0, false, "墙格栅", "Wall Grate",    "通水透气的竖直防御格栅"},
    {4, BlueprintKind::Furniture, 37, 1, 1, 0, false, "地格栅", "Floor Grate",   "通水透气的地面排水格栅"},
    {4, BlueprintKind::Furniture, 38, 1, 1, 0, false, "竖栏杆", "Vertical Bars", "可连线开启的金属竖栏杆"},
    {4, BlueprintKind::Furniture, 39, 1, 1, 0, false, "地栏杆", "Floor Bars",    "可连线开启的地面金属栏杆"},
    {4, BlueprintKind::Furniture, 28, 1, 1, 0, false, "笼子",   "Cage",          "关押囚犯或猛兽，可连线开启"},
    {4, BlueprintKind::Furniture, 27, 1, 1, 0, false, "铁链",   "Chain",         "拴系看门犬或审讯囚犯的束缚链"},
    {4, BlueprintKind::Furniture, 25, 1, 1, 0, false, "支柱",   "Support",       "承托顶板，连线拉动后可引发塌方"},
    {4, BlueprintKind::Furniture, 16, 1, 1, 0, false, "玻璃窗", "Glass Window",  "透光隔断的玻璃窗"},
    {4, BlueprintKind::Furniture, 17, 1, 1, 0, false, "宝石窗", "Gem Window",    "以切割宝石镶嵌的华丽彩窗"},

    // 5: 农田道路桥梁
    {5, BlueprintKind::FarmPlot,  4,  3, 3, 0, true, "农田",   "Farm Plot",  "无需建材，可拖拽框选开垦农田"},
    {5, BlueprintKind::RoadDirt,  20, 3, 3, 0, true, "土路",   "Dirt Road",  "无需建材，铺设防杂木生长的土路"},
    {5, BlueprintKind::RoadPaved, 21, 3, 3, 0, true, "铺石路", "Paved Road", "铺砌石砖或石材的宽阔大道"},
    {5, BlueprintKind::Bridge,    19, 3, 1, 0, true, "吊桥",   "Bridge",     "可调尺寸与收放方向的升降/伸缩吊桥"},

    // 6: 陷阱攻城 (df::trap_type / df::siegeengine_type)
    {6, BlueprintKind::Trap,        0, 1, 1, 0, false, "拉杆",     "Lever",          "核心手动触发器，连线控制吊桥闸门"},
    {6, BlueprintKind::Trap,        1, 1, 1, 0, false, "压力板",   "Pressure Plate", "踩踏或液位变化时自动触发连线目标"},
    {6, BlueprintKind::Trap,        2, 1, 1, 0, false, "笼陷阱",   "Cage Trap",      "生擒入侵者与野兽的捕笼陷阱"},
    {6, BlueprintKind::Trap,        3, 1, 1, 0, false, "落石陷阱", "Stone-Fall Trap","触发后砸落巨石重创敌军"},
    {6, BlueprintKind::Trap,        4, 1, 1, 0, false, "武器陷阱", "Weapon Trap",    "装配锋利兵器的致命通道陷阱"},
    {6, BlueprintKind::Trap,        5, 1, 1, 0, false, "轨道站",   "Track Stop",     "可调摩擦阻力与自动倾倒方向的矿车停靠站"},
    {6, BlueprintKind::SiegeEngine, 0, 3, 3, 0, false, "投石机",   "Catapult",       "抛射巨石轰击远程目标 (按 R 旋转)"},
    {6, BlueprintKind::SiegeEngine, 1, 3, 3, 0, false, "弩炮",     "Ballista",       "发射重型攻城巨箭贯穿敌阵 (按 R 旋转)"},
    {6, BlueprintKind::SiegeEngine, 2, 1, 1, 0, false, "射箭机",   "Bolt Thrower",   "连发弩矢压制冲锋敌军 (按 R 旋转)"},

    // 7: 机械动力 (df::building_type)
    {7, BlueprintKind::Mechanical, 40, 1, 1, 0, false, "齿轮组",     "Gear Assembly",   "动力传导枢纽，可连线离合通断"},
    {7, BlueprintKind::Mechanical, 41, 3, 1, 0, false, "水平传动轴", "Horizontal Axle", "水平跨格传输机械动力 (按 R 旋转)"},
    {7, BlueprintKind::Mechanical, 42, 1, 1, 0, false, "垂直传动轴", "Vertical Axle",   "跨 Z 层上下传输机械动力"},
    {7, BlueprintKind::Mechanical, 43, 3, 1, 0, false, "水车",       "Water Wheel",     "借水流提供充沛机械动力 (按 R 旋转)"},
    {7, BlueprintKind::Mechanical, 44, 3, 3, 0, false, "风车",       "Windmill",        "在地表借助风力输出机械动力"},
    {7, BlueprintKind::Mechanical, 33, 1, 2, 0, false, "螺旋水泵",   "Screw Pump",      "抽水/泵送岩浆与净化水源 (按 R 旋转)"},
    {7, BlueprintKind::Mechanical, 50, 1, 3, 0, false, "滚筒输送带", "Rollers",         "借助动力自动推动矿车前行 (按 R 旋转)"},
};

const char* bridgeDirLabel(int32_t dir) noexcept {
    switch (static_cast<BridgeDirection>(dir)) {
        case BridgeDirection::Retracting: return "伸缩";
        case BridgeDirection::Left:       return "向左升起";
        case BridgeDirection::Right:      return "向右升起";
        case BridgeDirection::Up:         return "向上升起";
        case BridgeDirection::Down:       return "向下降起";
    }
    return "向左升起";
}

const char* cardinalDirLabel(int32_t dir) noexcept {
    switch (dir & 3) {
        case 0: return "向北";
        case 1: return "向东";
        case 2: return "向南";
        case 3: return "向西";
    }
    return "向北";
}

const char* screwPumpDirLabel(int32_t dir) noexcept {
    switch (dir & 3) {
        case 0: return "从北取水";
        case 1: return "从东取水";
        case 2: return "从南取水";
        case 3: return "从西取水";
    }
    return "从北取水";
}

const char* rollersDirLabel(int32_t dir) noexcept {
    switch (dir & 3) {
        case 0: return "北→南推送";
        case 1: return "东→西推送";
        case 2: return "南→北推送";
        case 3: return "西→东推送";
    }
    return "北→南推送";
}

const char* blueprintDirLabel(const BlueprintSpec& spec) noexcept {
    if (spec.kind == BlueprintKind::Bridge) {
        return bridgeDirLabel(spec.direction);
    }
    if (spec.kind == BlueprintKind::SiegeEngine) {
        return cardinalDirLabel(spec.direction);
    }
    if (spec.kind == BlueprintKind::Mechanical) {
        if (spec.subtype == 41 || spec.subtype == 43) {
            return spec.direction == 0 ? "东西水平" : "南北垂直";
        }
        if (spec.subtype == 33) {
            return screwPumpDirLabel(spec.direction);
        }
        if (spec.subtype == 50) {
            return rollersDirLabel(spec.direction);
        }
    }
    return nullptr;
}

const char* trackDumpDirLabel(TrackDumpDir dir) noexcept {
    switch (dir) {
        case TrackDumpDir::None:  return "不倾倒";
        case TrackDumpDir::North: return "向北倾倒";
        case TrackDumpDir::South: return "向南倾倒";
        case TrackDumpDir::East:  return "向东倾倒";
        case TrackDumpDir::West:  return "向西倾倒";
    }
    return "不倾倒";
}

const char* blockedReasonZh(std::string_view key) noexcept {
    if (key == "out_of_bounds") return "超出地图边界";
    if (key == "unexplored")    return "未探索区域";
    if (key == "blocked_tile")  return "地形被阻挡";
    if (key == "no_support")    return "缺乏承重支撑";
    if (key == "needs_magma")   return "需要岩浆邻接";
    if (key == "no_material")   return "缺少可用建材";
    return "此处无法建造";
}

const char* itemTypeKeyZh(std::string_view key) noexcept {
    if (key == "BOULDER")    return "原石";
    if (key == "BLOCKS")     return "砖块";
    if (key == "WOOD")       return "原木";
    if (key == "BAR")        return "金属锭";
    if (key == "BED")        return "床";
    if (key == "DOOR")       return "门";
    if (key == "TRAPPARTS")  return "机关";
    if (key == "CHAIR")      return "座椅";
    if (key == "TABLE")      return "餐桌";
    if (key == "BOX")        return "箱子";
    if (key == "CABINET")    return "衣柜";
    if (key == "COFFIN")     return "棺材";
    if (key == "FLOODGATE")  return "闸门";
    if (key == "HATCH_COVER")return "舱口盖";
    if (key == "GRATE")      return "格栅";
    if (key == "CAGE")       return "笼子";
    if (key == "CHAIN")      return "锁链";
    if (key == "STATUE")     return "雕像";
    if (key == "SLAB")       return "石碑";
    return "";
}

std::string resolveMaterialGroupDisplayName(const MaterialCandidateGroup& g,
                                            const I18nManager& i18n,
                                            GlossaryMode mode) {
    if (mode == GlossaryMode::Original) {
        return !g.raw_name.empty() ? g.raw_name : g.display_name;
    }
    if (!g.display_name.empty() && g.display_name != g.raw_name) {
        return g.display_name;
    }
    const std::string_view full_tr = i18n.translateTerm(g.raw_name, mode);
    if (!full_tr.empty() && full_tr != g.raw_name) {
        return svToStr(full_tr);
    }
    const size_t last_space = g.raw_name.rfind(' ');
    if (last_space != std::string::npos && last_space > 0) {
        const std::string_view prefix(g.raw_name.data(), last_space);
        const std::string_view prefix_tr = i18n.translateTerm(prefix, mode);
        if (!prefix_tr.empty() && prefix_tr != prefix) {
            return svToStr(prefix_tr);
        }
    }
    return g.raw_name;
}

const char* linkTargetTypeZh(std::string_view key) noexcept {
    if (key == "Bridge")       return "吊桥";
    if (key == "Door")         return "房门";
    if (key == "Floodgate")    return "水闸门";
    if (key == "Hatch")        return "舱口盖";
    if (key == "GrateWall")    return "墙格栅";
    if (key == "GrateFloor")   return "地格栅";
    if (key == "BarsVertical") return "竖栏杆";
    if (key == "BarsFloor")    return "地栏杆";
    if (key == "Cage")         return "笼子";
    if (key == "Chain")        return "铁链";
    if (key == "Support")      return "支柱";
    if (key == "GearAssembly") return "齿轮组";
    if (key == "Weapon")       return "穿刺尖刺";
    return "受控建筑";
}

bool matchesBlueprintEntry(const BlueprintCatalogEntry& entry,
                           std::string_view query,
                           const I18nManager& i18n,
                           GlossaryMode mode) noexcept {
    if (query.empty()) {
        return true;
    }
    if (matchesTextOrPinyin(entry.zh_name, query) ||
        matchesTextOrPinyin(entry.en_name, query) ||
        matchesTextOrPinyin(entry.desc, query)) {
        return true;
    }
    const std::string_view tr = i18n.translateTerm(entry.en_name, mode);
    if (!tr.empty() && tr != entry.en_name && matchesTextOrPinyin(tr, query)) {
        return true;
    }
    return false;
}

bool isKindResizable(const BlueprintSpec& spec) noexcept {
    switch (spec.kind) {
        case BlueprintKind::Construction:
            return spec.subtype == 0 || spec.subtype == 1 || spec.subtype == 2 ||
                   spec.subtype == 3 || spec.subtype == 4 || spec.subtype == 5 ||
                   spec.subtype == 6 || spec.subtype == 11 || spec.subtype == 16 ||
                   spec.subtype == 21;
        case BlueprintKind::FarmPlot:
        case BlueprintKind::RoadDirt:
        case BlueprintKind::RoadPaved:
        case BlueprintKind::Bridge:
            return true;
        default:
            return false;
    }
}

bool footprintMatchesSpec(const BlueprintFootprintPreview& fp,
                          const BlueprintSpec& spec,
                          const WorldCoord& origin,
                          int32_t w,
                          int32_t h) noexcept {
    if (!fp.valid_query ||
        fp.origin_x != origin.x || fp.origin_y != origin.y || fp.origin_z != origin.z ||
        fp.width != w || fp.height != h) {
        return false;
    }
    if (fp.queried_kind != BlueprintKind::None) {
        return fp.queried_kind == spec.kind &&
               fp.queried_subtype == spec.subtype &&
               fp.queried_custom_type == spec.custom_type &&
               fp.queried_direction == spec.direction;
    }
    return true;
}

void drawPillButtonColor(bool active, const ThemePalette& palette, int& pushed_colors) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
        pushed_colors = 2;
    } else {
        pushed_colors = 0;
    }
}

} // namespace

bool M6ConstructionDock::blueprintRequiresMaterial(BlueprintKind kind) noexcept {
    return kind != BlueprintKind::None &&
           kind != BlueprintKind::FarmPlot &&
           kind != BlueprintKind::RoadDirt;
}

bool M6ConstructionDock::isActiveBlueprintResizable() const noexcept {
    return isKindResizable(active_blueprint_);
}

void M6ConstructionDock::openTab(M6Tab tab) noexcept {
    drawer_open_ = true;
    active_tab_ = tab;
    synced_track_stop_building_id_ = -1;
    synced_track_stop_snap_friction_ = -1;
    synced_track_stop_snap_dump_ = TrackDumpDir::None;
    if (tab == M6Tab::Mechanisms) {
        // 打开机关与轨道页时保持或进入子页，退出地图框选工具防止误点
        active_designation_ = DesignationTool::None;
        active_blueprint_ = {};
        active_blueprint_label_.clear();
        material_picker_open_ = false;
        locked_anchor_ = {};
        clearDragState();
    } else if (tab == M6Tab::Designation) {
        active_blueprint_ = {};
        active_blueprint_label_.clear();
        material_picker_open_ = false;
        locked_anchor_ = {};
    } else if (tab == M6Tab::Blueprint) {
        active_designation_ = DesignationTool::None;
    }
}

void M6ConstructionDock::toggleTab(M6Tab tab) noexcept {
    if (drawer_open_ && active_tab_ == tab) {
        closeDrawer();
    } else {
        openTab(tab);
    }
}

void M6ConstructionDock::closeDrawer() noexcept {
    drawer_open_ = false;
    synced_track_stop_building_id_ = -1;
    synced_track_stop_snap_friction_ = -1;
    synced_track_stop_snap_dump_ = TrackDumpDir::None;
}

void M6ConstructionDock::closeMaterialPicker() noexcept {
    material_picker_open_ = false;
    locked_anchor_ = {};
    pending_blueprint_ = {};
}

void M6ConstructionDock::clearActiveTool() noexcept {
    active_designation_ = DesignationTool::None;
    active_blueprint_ = {};
    active_blueprint_label_.clear();
    closeMaterialPicker();
    clearDragState();
    status_banner_msg_.clear();
}

void M6ConstructionDock::closeAll() noexcept {
    drawer_open_ = false;
    synced_track_stop_building_id_ = -1;
    synced_track_stop_snap_friction_ = -1;
    synced_track_stop_snap_dump_ = TrackDumpDir::None;
    clearActiveTool();
}

void M6ConstructionDock::resetSessionState() noexcept {
    closeAll();
    active_tab_ = M6Tab::Designation;
    mech_subtab_ = M6MechSubTab::Mechanisms;
    desig_category_ = DesigCategory::DigStairs;
    designation_priority_ = 4;
    auto_mine_veins_ = false;
    bp_category_ = BlueprintCategory::Terrain;
    bp_search_.fill('\0');
    auto_closest_material_ = true;
    material_search_.fill('\0');
    material_sort_ = MaterialSortMode::Nearest;
    selected_trigger_building_id_ = -1;
    target_search_.fill('\0');
    target_filter_ = TargetTypeFilter::All;
    synced_track_stop_building_id_ = -1;
    synced_track_stop_snap_friction_ = -1;
    synced_track_stop_snap_dump_ = TrackDumpDir::None;
    track_stop_edit_friction_ = 50000;
    track_stop_edit_dump_ = TrackDumpDir::None;
    new_route_name_.fill('\0');
    new_stop_name_.fill('\0');
    new_route_assign_minecart_ = true;
}

void M6ConstructionDock::setDesignationPriority(int32_t priority) noexcept {
    designation_priority_ = std::clamp<int32_t>(priority, 1, 7);
}

bool M6ConstructionDock::rotateActiveBlueprint() noexcept {
    if (!hasActiveBlueprintTool()) {
        return false;
    }
    if (active_blueprint_.kind == BlueprintKind::Bridge) {
        int32_t d = active_blueprint_.direction + 1;
        if (d > static_cast<int32_t>(BridgeDirection::Down)) {
            d = static_cast<int32_t>(BridgeDirection::Retracting);
        }
        active_blueprint_.direction = d;
        return true;
    }
    if (active_blueprint_.kind == BlueprintKind::SiegeEngine) {
        active_blueprint_.direction = (active_blueprint_.direction + 1) & 3;
        return true;
    }
    if (active_blueprint_.kind == BlueprintKind::Mechanical) {
        if (active_blueprint_.subtype == 41 || active_blueprint_.subtype == 43) {
            // AxleHorizontal (41) / WaterWheel (43): 0=水平, 1=垂直
            active_blueprint_.direction = (active_blueprint_.direction == 0) ? 1 : 0;
            std::swap(active_blueprint_.width, active_blueprint_.height);
            return true;
        }
        if (active_blueprint_.subtype == 33 || active_blueprint_.subtype == 50) {
            // ScrewPump (33) / Rollers (50): 0=FromNorth(纵), 1=FromEast(横), 2=FromSouth(纵), 3=FromWest(横)
            const int32_t prev_dir = active_blueprint_.direction & 3;
            const int32_t next_dir = (prev_dir + 1) & 3;
            active_blueprint_.direction = next_dir;
            const bool prev_ns = ((prev_dir & 1) == 0);
            const bool next_ns = ((next_dir & 1) == 0);
            if (prev_ns != next_ns) {
                std::swap(active_blueprint_.width, active_blueprint_.height);
            }
            return true;
        }
    }
    return false;
}

void M6ConstructionDock::setDragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept {
    drag_active_ = active;
    drag_start_ = start;
    drag_end_ = end;
}

void M6ConstructionDock::clearDragState() noexcept {
    drag_active_ = false;
    drag_start_ = {};
    drag_end_ = {};
}

void M6ConstructionDock::emitPlaceBlueprint(const BlueprintSpec& spec,
                                            const WorldCoord& origin,
                                            const MaterialChoice& choice,
                                            std::vector<UiCommand>& out_commands) {
    if (!origin.valid() || spec.kind == BlueprintKind::None) {
        return;
    }
    const int32_t w = std::max<int32_t>(1, spec.width);
    const int32_t h = std::max<int32_t>(1, spec.height);
    UiCommand cmd{};
    cmd.type = CommandType::PlaceBlueprint;
    cmd.target_coord = origin;
    cmd.phase7.corner_ax = origin.x;
    cmd.phase7.corner_ay = origin.y;
    cmd.phase7.corner_az = origin.z;
    cmd.phase7.corner_bx = origin.x + w - 1;
    cmd.phase7.corner_by = origin.y + h - 1;
    cmd.phase7.corner_bz = origin.z;
    cmd.phase7.blueprint = spec;
    cmd.phase7.blueprint.width = w;
    cmd.phase7.blueprint.height = h;
    cmd.phase7.material = choice;
    out_commands.push_back(std::move(cmd));
}

void M6ConstructionDock::commitMapAction(const WorldCoord& a,
                                         const WorldCoord& b,
                                         const std::shared_ptr<const Phase7ConstructionSnapshot>& construction,
                                         std::vector<UiCommand>& out_commands) {
    if (!a.valid()) {
        return;
    }
    const WorldCoord end = b.valid() ? b : a;
    status_banner_msg_.clear();

    if (hasActiveDesignationTool()) {
        int32_t min_x = 0, min_y = 0, min_z = 0;
        int32_t max_x = 0, max_y = 0, max_z = 0;
        normalizeBoxBounds(a.x, a.y, a.z, end.x, end.y, end.z,
                           min_x, min_y, min_z, max_x, max_y, max_z);
        UiCommand cmd{};
        cmd.type = CommandType::ApplyDesignationBox;
        cmd.target_coord = WorldCoord{min_x, min_y, min_z};
        cmd.phase7.designation_tool = active_designation_;
        cmd.phase7.corner_ax = min_x;
        cmd.phase7.corner_ay = min_y;
        cmd.phase7.corner_az = min_z;
        cmd.phase7.corner_bx = max_x;
        cmd.phase7.corner_by = max_y;
        cmd.phase7.corner_bz = max_z;
        cmd.phase7.priority = designation_priority_;
        cmd.phase7.auto_mine_veins = auto_mine_veins_;
        out_commands.push_back(std::move(cmd));
        return;
    }

    if (hasActiveBlueprintTool()) {
        BlueprintSpec spec = active_blueprint_;
        WorldCoord origin = end;
        if (isActiveBlueprintResizable()) {
            if (a.x == end.x && a.y == end.y) {
                origin = a;
                spec.width = std::max<int32_t>(1, spec.width);
                spec.height = std::max<int32_t>(1, spec.height);
            } else {
                int32_t min_x = 0, min_y = 0, min_z = 0;
                int32_t max_x = 0, max_y = 0, max_z = 0;
                normalizeBoxBounds(a.x, a.y, a.z, end.x, end.y, end.z,
                                   min_x, min_y, min_z, max_x, max_y, max_z);
                origin = WorldCoord{min_x, min_y, a.z};
                spec.width = std::max<int32_t>(1, max_x - min_x + 1);
                spec.height = std::max<int32_t>(1, max_y - min_y + 1);
            }
        } else {
            origin = end;
            spec.width = std::max<int32_t>(1, spec.width);
            spec.height = std::max<int32_t>(1, spec.height);
        }

        const bool req_mat = blueprintRequiresMaterial(spec.kind);
        // 若后端已针对完全匹配的锚点、尺寸与蓝图身份回传了占地校验且明确阻挡，则拦截并发出提示
        if (construction != nullptr &&
            footprintMatchesSpec(construction->footprint, spec, origin, spec.width, spec.height)) {
            const auto& fp = construction->footprint;
            if (!fp.can_place) {
                const bool block_due_to_geom = (!req_mat || fp.blocked_reason_key != "no_material");
                if (block_due_to_geom) {
                    status_banner_msg_ = std::string("无法放置：") + blockedReasonZh(fp.blocked_reason_key);
                    return;
                }
            }
        }

        if (!req_mat || auto_closest_material_) {
            MaterialChoice auto_mat{};
            auto_mat.auto_closest = true;
            emitPlaceBlueprint(spec, origin, auto_mat, out_commands);
        } else {
            pending_blueprint_ = spec;
            locked_anchor_ = origin;
            material_picker_open_ = true;
        }
    }
}

FrontendDemandState M6ConstructionDock::buildDemandState(const WorldCoord& hovered_tile) const noexcept {
    FrontendDemandState state{};
    const bool wants_construction =
        (drawer_open_ && active_tab_ == M6Tab::Blueprint) ||
        material_picker_open_ ||
        hasActiveBlueprintTool();

    if (wants_construction) {
        state.flags |= kDemandPhase7Construction;
        if (material_picker_open_ && pending_blueprint_.kind != BlueprintKind::None) {
            state.blueprint_query.active = true;
            state.blueprint_query.spec = pending_blueprint_;
            if (locked_anchor_.valid()) {
                state.blueprint_query.anchor_x = locked_anchor_.x;
                state.blueprint_query.anchor_y = locked_anchor_.y;
                state.blueprint_query.anchor_z = locked_anchor_.z;
            }
        } else if (hasActiveBlueprintTool()) {
            state.blueprint_query.active = true;
            state.blueprint_query.spec = active_blueprint_;
            WorldCoord anchor = hovered_tile;
            if (drag_active_ && drag_start_.valid()) {
                const WorldCoord end = drag_end_.valid() ? drag_end_ : drag_start_;
                if (isActiveBlueprintResizable()) {
                    if (drag_start_.x == end.x && drag_start_.y == end.y) {
                        anchor = drag_start_;
                        state.blueprint_query.spec.width = std::max<int32_t>(1, state.blueprint_query.spec.width);
                        state.blueprint_query.spec.height = std::max<int32_t>(1, state.blueprint_query.spec.height);
                    } else {
                        int32_t min_x = 0, min_y = 0, min_z = 0;
                        int32_t max_x = 0, max_y = 0, max_z = 0;
                        normalizeBoxBounds(drag_start_.x, drag_start_.y, drag_start_.z,
                                           end.x, end.y, end.z,
                                           min_x, min_y, min_z, max_x, max_y, max_z);
                        anchor = WorldCoord{min_x, min_y, drag_start_.z};
                        state.blueprint_query.spec.width = std::max<int32_t>(1, max_x - min_x + 1);
                        state.blueprint_query.spec.height = std::max<int32_t>(1, max_y - min_y + 1);
                    }
                } else {
                    anchor = end;
                }
            } else if (locked_anchor_.valid()) {
                anchor = locked_anchor_;
            }
            if (anchor.valid()) {
                state.blueprint_query.anchor_x = anchor.x;
                state.blueprint_query.anchor_y = anchor.y;
                state.blueprint_query.anchor_z = anchor.z;
            }
        }
    }

    if (drawer_open_ && active_tab_ == M6Tab::Mechanisms) {
        if (mech_subtab_ == M6MechSubTab::Mechanisms) {
            state.flags |= kDemandPhase7Mechanisms;
            state.selected_trigger_building_id = selected_trigger_building_id_;
        } else {
            state.flags |= kDemandPhase7Hauling;
        }
    }

    return state;
}

std::string M6ConstructionDock::activeBlueprintDisplayName(
    const std::shared_ptr<const Phase7ConstructionSnapshot>& construction) const {
    if (!active_blueprint_label_.empty()) {
        return active_blueprint_label_;
    }
    if (active_blueprint_.custom_type >= 0 && construction != nullptr) {
        for (const auto& cb : construction->custom_buildings) {
            if (cb.custom_type == active_blueprint_.custom_type) {
                return cb.raw_name.empty() ? cb.code : cb.raw_name;
            }
        }
    }
    for (const auto& entry : kBlueprintCatalog) {
        if (entry.kind == active_blueprint_.kind && entry.subtype == active_blueprint_.subtype) {
            return entry.zh_name;
        }
    }
    return "蓝图";
}

void M6ConstructionDock::renderPreviewCanvas(const ImVec2& display_size,
                                             float scale,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ThemePalette& palette) const {
    if (!snapshot.ui_takeover_active || !snapshot.map_loaded) {
        return;
    }
    if (!hasActiveTool() && !material_picker_open_) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##ModernUiBlueprintPreviewCanvas", nullptr, kM6PreviewCanvasFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();

        auto drawFloatingBadge = [&](ImVec2 anchor_px, const char* text, ImU32 accent_col) {
            const ImVec2 txt_sz = ImGui::CalcTextSize(text);
            const ImVec2 pad(6.0f * scale, 3.0f * scale);
            float bx = std::clamp(anchor_px.x, 8.0f * scale, std::max(8.0f * scale, display_size.x - txt_sz.x - pad.x * 2.0f - 8.0f * scale));
            float by = anchor_px.y - txt_sz.y - pad.y * 2.0f - 6.0f * scale;
            if (by < 44.0f * scale) {
                by = anchor_px.y + 8.0f * scale;
            }
            const ImVec2 p0(bx, by);
            const ImVec2 p1(bx + txt_sz.x + pad.x * 2.0f, by + txt_sz.y + pad.y * 2.0f);
            dl->AddRectFilled(p0, p1, IM_COL32(18, 15, 13, 225), 4.0f * scale);
            dl->AddRect(p0, p1, accent_col, 4.0f * scale, 0, 1.4f * scale);
            dl->AddText(ImVec2(p0.x + pad.x, p0.y + pad.y), palette.col_text_primary, text);
        };

        if (hasActiveDesignationTool()) {
            WorldCoord a = drag_active_ ? drag_start_ : hovered_tile;
            WorldCoord b = drag_active_ ? (drag_end_.valid() ? drag_end_ : drag_start_) : hovered_tile;
            if (a.valid() && b.valid() && a.z == snapshot.viewport.window_z) {
                int32_t min_x = 0, min_y = 0, min_z = 0;
                int32_t max_x = 0, max_y = 0, max_z = 0;
                normalizeBoxBounds(a.x, a.y, a.z, b.x, b.y, b.z,
                                   min_x, min_y, min_z, max_x, max_y, max_z);
                const bool is_erase = (active_designation_ == DesignationTool::EraseDesignation);
                const ImU32 fill_col = is_erase ? IM_COL32(220, 76, 76, 68) : IM_COL32(236, 178, 66, 62);
                const ImU32 rim_col  = is_erase ? IM_COL32(255, 108, 108, 235) : IM_COL32(246, 198, 92, 235);

                float box_min_x = 1e9f, box_min_y = 1e9f, box_max_x = -1e9f, box_max_y = -1e9f;
                bool any_visible = false;
                for (int32_t ty = min_y; ty <= max_y; ++ty) {
                    float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
                    if (ViewportProjector::tileSpanToLogicalRect(
                            snapshot.viewport, snapshot.viewport.window_z, ty, min_x, max_x, rx0, ry0, rx1, ry1)) {
                        dl->AddRectFilled(ImVec2(rx0, ry0), ImVec2(rx1, ry1), fill_col);
                        box_min_x = std::min(box_min_x, rx0);
                        box_min_y = std::min(box_min_y, ry0);
                        box_max_x = std::max(box_max_x, rx1);
                        box_max_y = std::max(box_max_y, ry1);
                        any_visible = true;
                    }
                }
                if (any_visible) {
                    dl->AddRect(ImVec2(box_min_x, box_min_y), ImVec2(box_max_x, box_max_y), rim_col, 2.0f * scale, 0, 2.0f * scale);
                    char info[128];
                    const int32_t w = max_x - min_x + 1;
                    const int32_t h = max_y - min_y + 1;
                    if (auto_mine_veins_) {
                        std::snprintf(info, sizeof(info), "%s %d×%d · 优先级 %d · 追踪矿脉",
                                      designationToolLabel(active_designation_),
                                      static_cast<int>(w), static_cast<int>(h),
                                      static_cast<int>(designation_priority_));
                    } else {
                        std::snprintf(info, sizeof(info), "%s %d×%d · 优先级 %d",
                                      designationToolLabel(active_designation_),
                                      static_cast<int>(w), static_cast<int>(h),
                                      static_cast<int>(designation_priority_));
                    }
                    drawFloatingBadge(ImVec2(box_min_x, box_min_y), info, rim_col);
                }
            }
        } else if (hasActiveBlueprintTool() || material_picker_open_) {
            BlueprintSpec spec = material_picker_open_ ? pending_blueprint_ : active_blueprint_;
            WorldCoord origin = material_picker_open_ ? locked_anchor_ : hovered_tile;
            if (!material_picker_open_ && drag_active_ && drag_start_.valid()) {
                const WorldCoord end = drag_end_.valid() ? drag_end_ : drag_start_;
                if (isActiveBlueprintResizable()) {
                    if (drag_start_.x == end.x && drag_start_.y == end.y) {
                        origin = drag_start_;
                        spec.width = std::max<int32_t>(1, spec.width);
                        spec.height = std::max<int32_t>(1, spec.height);
                    } else {
                        int32_t min_x = 0, min_y = 0, min_z = 0;
                        int32_t max_x = 0, max_y = 0, max_z = 0;
                        normalizeBoxBounds(drag_start_.x, drag_start_.y, drag_start_.z,
                                           end.x, end.y, end.z,
                                           min_x, min_y, min_z, max_x, max_y, max_z);
                        origin = WorldCoord{min_x, min_y, drag_start_.z};
                        spec.width = std::max<int32_t>(1, max_x - min_x + 1);
                        spec.height = std::max<int32_t>(1, max_y - min_y + 1);
                    }
                } else {
                    origin = end;
                }
            }

            if (origin.valid() && origin.z == snapshot.viewport.window_z) {
                const int32_t w = std::max<int32_t>(1, spec.width);
                const int32_t h = std::max<int32_t>(1, spec.height);
                const BlueprintFootprintPreview* fp =
                    (snapshot.construction != nullptr &&
                     footprintMatchesSpec(snapshot.construction->footprint, spec, origin, w, h))
                        ? &snapshot.construction->footprint
                        : nullptr;
                const bool has_mask =
                    (fp != nullptr &&
                     fp->tile_valid_mask.size() == static_cast<size_t>(w) * static_cast<size_t>(h));

                const ImU32 ok_fill = IM_COL32(46, 196, 118, 86);
                const ImU32 ok_rim  = IM_COL32(72, 236, 148, 235);
                const ImU32 bad_fill = IM_COL32(224, 58, 58, 108);
                const ImU32 bad_rim  = IM_COL32(255, 96, 96, 240);

                float box_min_x = 1e9f, box_min_y = 1e9f, box_max_x = -1e9f, box_max_y = -1e9f;
                bool any_visible = false;
                for (int32_t dy = 0; dy < h; ++dy) {
                    for (int32_t dx = 0; dx < w; ++dx) {
                        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
                        if (!ViewportProjector::tileSpanToLogicalRect(
                                snapshot.viewport, origin.z, origin.y + dy,
                                origin.x + dx, origin.x + dx, rx0, ry0, rx1, ry1)) {
                            continue;
                        }
                        const bool tile_ok = has_mask
                            ? (fp->tile_valid_mask[static_cast<size_t>(dy * w + dx)] != 0u)
                            : (fp == nullptr || fp->can_place);
                        dl->AddRectFilled(ImVec2(rx0, ry0), ImVec2(rx1, ry1), tile_ok ? ok_fill : bad_fill);
                        dl->AddRect(ImVec2(rx0, ry0), ImVec2(rx1, ry1), tile_ok ? ok_rim : bad_rim, 1.0f * scale, 0, 1.2f * scale);
                        box_min_x = std::min(box_min_x, rx0);
                        box_min_y = std::min(box_min_y, ry0);
                        box_max_x = std::max(box_max_x, rx1);
                        box_max_y = std::max(box_max_y, ry1);
                        any_visible = true;
                    }
                }

                if (any_visible) {
                    const bool overall_ok = (fp == nullptr || fp->can_place);
                    dl->AddRect(ImVec2(box_min_x, box_min_y), ImVec2(box_max_x, box_max_y),
                                overall_ok ? ok_rim : bad_rim, 2.0f * scale, 0, 2.0f * scale);
                    const std::string name = activeBlueprintDisplayName(snapshot.construction);
                    char info[192];
                    const char* dir_lbl = blueprintDirLabel(spec);
                    if (fp != nullptr && !fp->can_place && !fp->blocked_reason_key.empty()) {
                        std::snprintf(info, sizeof(info), "%s %d×%d · %s",
                                      name.c_str(), static_cast<int>(w), static_cast<int>(h),
                                      blockedReasonZh(fp->blocked_reason_key));
                    } else if (dir_lbl != nullptr) {
                        std::snprintf(info, sizeof(info), "%s %d×%d (%s)",
                                      name.c_str(), static_cast<int>(w), static_cast<int>(h),
                                      dir_lbl);
                    } else {
                        std::snprintf(info, sizeof(info), "%s %d×%d",
                                      name.c_str(), static_cast<int>(w), static_cast<int>(h));
                    }
                    drawFloatingBadge(ImVec2(box_min_x, box_min_y), info, overall_ok ? ok_rim : bad_rim);
                }
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

bool M6ConstructionDock::renderDrawer(const ImVec2& display_size,
                                      float top_bar_h,
                                      float bottom_reserve,
                                      float scale,
                                      const FortressSnapshot& snapshot,
                                      const WorldCoord& hovered_tile,
                                      const ModConfig& config,
                                      const I18nManager& i18n,
                                      const FontManager& fonts,
                                      const ThemePalette& palette,
                                      std::vector<UiCommand>& out_commands,
                                      ImVec2* out_pos,
                                      ImVec2* out_size) {
    if (!drawer_open_) {
        return false;
    }

    const float avail_w = std::max(320.0f, display_size.x - 16.0f * scale);
    const float drawer_w = std::min(avail_w, std::max(720.0f * scale, display_size.x * 0.78f));
    const float max_h = std::max(160.0f * scale, display_size.y - top_bar_h - bottom_reserve - 16.0f * scale);
    const float drawer_h = std::min(310.0f * scale, max_h);
    const float bottom_y = display_size.y - bottom_reserve - 4.0f * scale;

    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, bottom_y), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(drawer_w, drawer_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.97f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiConstructionDock", nullptr, kM6WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        // 顶部主标签栏：挖掘与地形 / 蓝图建造 / 机关与轨道
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "建造工坊");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        auto renderMainTabBtn = [&](const char* lbl, M6Tab tab) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            int pushed = 0;
            drawPillButtonColor(active_tab_ == tab, palette, pushed);
            if (ImGui::Button(lbl)) {
                openTab(tab);
            }
            if (pushed > 0) ImGui::PopStyleColor(pushed);
        };

        renderMainTabBtn("挖掘与地形 [B]", M6Tab::Designation);
        renderMainTabBtn("蓝图建造 [V]", M6Tab::Blueprint);
        renderMainTabBtn("机关与轨道 [M]", M6Tab::Mechanisms);

        if (hasActiveTool()) {
            ImGui::SameLine(0.0f, 10.0f * scale);
            if (hasActiveDesignationTool()) {
                ImGui::TextColored(palette.warning, "激活: %s (P%d)",
                                   designationToolLabel(active_designation_),
                                   static_cast<int>(designation_priority_));
            } else {
                const std::string name = activeBlueprintDisplayName(snapshot.construction);
                ImGui::TextColored(palette.healthy, "激活: %s (%d×%d)",
                                   name.c_str(),
                                   static_cast<int>(active_blueprint_.width),
                                   static_cast<int>(active_blueprint_.height));
            }
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (ImGui::SmallButton("退出工具")) {
                clearActiveTool();
            }
        }

        if (!status_banner_msg_.empty()) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::TextColored(palette.crisis, "%s", status_banner_msg_.c_str());
        }

        ImGui::SameLine();
        const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
        if (close_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::SmallButton("×##CloseM6")) {
            closeDrawer();
        }

        ImGui::Separator();

        switch (active_tab_) {
            case M6Tab::Designation:
                renderDesignationTab(scale, palette);
                break;
            case M6Tab::Blueprint:
                renderBlueprintTab(scale, snapshot, hovered_tile, config, i18n, palette);
                break;
            case M6Tab::Mechanisms:
                renderMechanismsTab(scale, snapshot, hovered_tile, config, i18n, palette, out_commands);
                break;
        }

        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             wp,
                             ImVec2(wp.x + ws.x, wp.y + ws.y),
                             palette,
                             scale,
                             true);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    return rendered;
}

void M6ConstructionDock::renderDesignationTab(float scale, const ThemePalette& palette) {
    // 分类胶囊 + 1..7 优先级 + 自动追踪矿脉
    static constexpr std::pair<DesigCategory, const char*> kCats[] = {
        {DesigCategory::DigStairs,    "挖掘阶梯"},
        {DesigCategory::GatherModify, "采集修饰"},
        {DesigCategory::Traffic,      "通道权重"},
        {DesigCategory::Items,        "物品标记"},
        {DesigCategory::Erase,        "擦除标记"},
    };
    for (size_t i = 0; i < std::size(kCats); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
        int pushed = 0;
        drawPillButtonColor(desig_category_ == kCats[i].first, palette, pushed);
        if (ImGui::SmallButton(kCats[i].second)) {
            desig_category_ = kCats[i].first;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    ImGui::SameLine(0.0f, 12.0f * scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(palette.text_secondary, "优先级:");
    for (int32_t p = 1; p <= 7; ++p) {
        ImGui::SameLine(0.0f, 2.5f * scale);
        char p_lbl[16];
        std::snprintf(p_lbl, sizeof(p_lbl), "%d##Prio%d", static_cast<int>(p), static_cast<int>(p));
        int pushed = 0;
        drawPillButtonColor(designation_priority_ == p, palette, pushed);
        if (ImGui::SmallButton(p_lbl)) {
            designation_priority_ = p;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::Checkbox("自动追踪矿脉", &auto_mine_veins_);

    ImGui::Spacing();
    if (ImGui::BeginChild("##M6DesigPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float btn_w = std::max(108.0f * scale, 118.0f * scale);
        const float btn_h = 34.0f * scale;
        const int cols = std::max(1, static_cast<int>(std::floor((avail_x + 6.0f * scale) / (btn_w + 6.0f * scale))));
        int idx = 0;
        for (const auto& def : kDesignationDefs) {
            if (def.category != static_cast<uint8_t>(desig_category_)) {
                continue;
            }
            if (idx % cols != 0) {
                ImGui::SameLine(0.0f, 6.0f * scale);
            }
            const bool active = (active_designation_ == def.tool);
            int pushed = 0;
            drawPillButtonColor(active, palette, pushed);
            if (ImGui::Button(def.zh_label, ImVec2(btn_w, btn_h))) {
                if (active) {
                    active_designation_ = DesignationTool::None;
                } else {
                    active_designation_ = def.tool;
                    active_blueprint_ = {};
                    active_blueprint_label_.clear();
                    closeMaterialPicker();
                }
            }
            if (pushed > 0) ImGui::PopStyleColor(pushed);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n左键在地图拖拽框选执行 · 右键或 Esc 退出", def.tip);
            }
            ++idx;
        }
    }
    ImGui::EndChild();
}

void M6ConstructionDock::renderBlueprintTab(float scale,
                                            const FortressSnapshot& snapshot,
                                            const WorldCoord& hovered_tile,
                                            const ModConfig& config,
                                            const I18nManager& i18n,
                                            const ThemePalette& palette) {
    // 顶部搜索与选材开关
    ImGui::SetNextItemWidth(std::min(240.0f * scale, ImGui::GetContentRegionAvail().x * 0.36f));
    ImGui::InputTextWithHint("##M6BlueprintSearch", "搜索蓝图(中/英/拼音)...", bp_search_.data(), bp_search_.size());
    if (bp_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("×##M6BpClear")) {
            bp_search_[0] = '\0';
        }
    }

    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::Checkbox("就近自动选材", &auto_closest_material_);

    const bool can_pick_mat = hasActiveBlueprintTool() && blueprintRequiresMaterial(active_blueprint_.kind);
    ImGui::SameLine(0.0f, 8.0f * scale);
    ImGui::BeginDisabled(!can_pick_mat);
    if (ImGui::SmallButton("指定材料…")) {
        pending_blueprint_ = active_blueprint_;
        if (!locked_anchor_.valid()) {
            if (hovered_tile.valid()) {
                locked_anchor_ = hovered_tile;
            } else if (snapshot.selected_map_coord.valid()) {
                locked_anchor_ = snapshot.selected_map_coord;
            } else {
                locked_anchor_ = WorldCoord{
                    snapshot.viewport.window_x + snapshot.viewport.map_dim_x / 2,
                    snapshot.viewport.window_y + snapshot.viewport.map_dim_y / 2,
                    snapshot.viewport.window_z};
            }
        }
        material_picker_open_ = true;
    }
    ImGui::EndDisabled();

    // 可配置蓝图参数栏（尺寸、方向、轨道站摩擦/倾倒）
    if (hasActiveBlueprintTool()) {
        if (active_blueprint_.kind == BlueprintKind::FarmPlot ||
            active_blueprint_.kind == BlueprintKind::RoadDirt ||
            active_blueprint_.kind == BlueprintKind::RoadPaved ||
            active_blueprint_.kind == BlueprintKind::Bridge) {
            ImGui::SameLine(0.0f, 10.0f * scale);
            ImGui::TextColored(palette.text_secondary, "尺寸:");
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::SmallButton("-##BpWDec")) active_blueprint_.width = std::max<int32_t>(1, active_blueprint_.width - 1);
            ImGui::SameLine(0.0f, 2.0f * scale);
            ImGui::Text("W%d", static_cast<int>(active_blueprint_.width));
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("+##BpWInc")) active_blueprint_.width = std::min<int32_t>(30, active_blueprint_.width + 1);
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (ImGui::SmallButton("-##BpHDec")) active_blueprint_.height = std::max<int32_t>(1, active_blueprint_.height - 1);
            ImGui::SameLine(0.0f, 2.0f * scale);
            ImGui::Text("H%d", static_cast<int>(active_blueprint_.height));
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("+##BpHInc")) active_blueprint_.height = std::min<int32_t>(30, active_blueprint_.height + 1);
        }

        if (active_blueprint_.kind == BlueprintKind::Bridge) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            char dir_btn[48];
            std::snprintf(dir_btn, sizeof(dir_btn), "方向:%s [R]##BpRot", bridgeDirLabel(active_blueprint_.direction));
            if (ImGui::SmallButton(dir_btn)) {
                rotateActiveBlueprint();
            }
        } else if (active_blueprint_.kind == BlueprintKind::SiegeEngine ||
                   (active_blueprint_.kind == BlueprintKind::Mechanical &&
                    (active_blueprint_.subtype == 33 || active_blueprint_.subtype == 41 ||
                     active_blueprint_.subtype == 43 || active_blueprint_.subtype == 50))) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            const char* dir_txt = blueprintDirLabel(active_blueprint_);
            char dir_btn[64];
            std::snprintf(dir_btn, sizeof(dir_btn), "朝向:%s [R]##BpRot", dir_txt != nullptr ? dir_txt : "");
            if (ImGui::SmallButton(dir_btn)) {
                rotateActiveBlueprint();
            }
            if (active_blueprint_.kind == BlueprintKind::Mechanical &&
                (active_blueprint_.subtype == 41 || active_blueprint_.subtype == 50)) {
                const bool horiz = (active_blueprint_.subtype == 41)
                    ? (active_blueprint_.direction == 0)
                    : ((active_blueprint_.direction & 1) == 1);
                int32_t& len_ref = horiz ? active_blueprint_.width : active_blueprint_.height;
                ImGui::SameLine(0.0f, 6.0f * scale);
                if (ImGui::SmallButton("-##LenDec")) len_ref = std::max<int32_t>(1, len_ref - 1);
                ImGui::SameLine(0.0f, 2.0f * scale);
                ImGui::Text("长%d", static_cast<int>(len_ref));
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton("+##LenInc")) len_ref = std::min<int32_t>(10, len_ref + 1);
            }
        } else if (active_blueprint_.kind == BlueprintKind::Trap && active_blueprint_.subtype == 5) {
            // TrackStop 初始摩擦与倾倒方向配置
            ImGui::SameLine(0.0f, 8.0f * scale);
            char fr_btn[48];
            std::snprintf(fr_btn, sizeof(fr_btn), "摩擦:%d##TsFric", static_cast<int>(active_blueprint_.track_stop_friction));
            if (ImGui::SmallButton(fr_btn)) {
                static constexpr int32_t kFrics[] = {10, 50, 500, 10000, 50000};
                size_t cur = 4;
                for (size_t i = 0; i < std::size(kFrics); ++i) {
                    if (active_blueprint_.track_stop_friction == kFrics[i]) {
                        cur = i;
                        break;
                    }
                }
                active_blueprint_.track_stop_friction = kFrics[(cur + 1) % std::size(kFrics)];
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            char dp_btn[48];
            std::snprintf(dp_btn, sizeof(dp_btn), "%s##TsDump", trackDumpDirLabel(active_blueprint_.track_stop_dump));
            if (ImGui::SmallButton(dp_btn)) {
                const uint8_t next = static_cast<uint8_t>((static_cast<uint8_t>(active_blueprint_.track_stop_dump) + 1u) % 5u);
                active_blueprint_.track_stop_dump = static_cast<TrackDumpDir>(next);
            }
        }
    }

    // 8 组二级分类标签
    static constexpr std::pair<BlueprintCategory, const char*> kBpCats[] = {
        {BlueprintCategory::Terrain,           "地形墙地"},
        {BlueprintCategory::Workshops,         "生产车间"},
        {BlueprintCategory::Furnaces,          "冶炼熔炉"},
        {BlueprintCategory::Furniture,         "生活家具"},
        {BlueprintCategory::DoorsGrates,       "门窗格栅"},
        {BlueprintCategory::FarmsRoadsBridges, "农田道路桥梁"},
        {BlueprintCategory::TrapsSiege,        "陷阱攻城"},
        {BlueprintCategory::Mechanical,        "机械动力"},
    };
    for (size_t i = 0; i < std::size(kBpCats); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
        int pushed = 0;
        drawPillButtonColor(bp_category_ == kBpCats[i].first && bp_search_[0] == '\0', palette, pushed);
        if (ImGui::SmallButton(kBpCats[i].second)) {
            bp_category_ = kBpCats[i].first;
            bp_search_[0] = '\0';
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    const std::string_view query(bp_search_.data());
    const bool searching_all = !query.empty();

    if (ImGui::BeginChild("##M6BlueprintPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float card_w = std::max(122.0f * scale, 132.0f * scale);
        const float card_h = 34.0f * scale;
        const int cols = std::max(1, static_cast<int>(std::floor((avail_x + 6.0f * scale) / (card_w + 6.0f * scale))));
        int shown = 0;

        for (const auto& entry : kBlueprintCatalog) {
            if (!searching_all && entry.category != static_cast<uint8_t>(bp_category_)) {
                continue;
            }
            if (!matchesBlueprintEntry(entry, query, i18n, config.glossary_mode)) {
                continue;
            }
            if (shown % cols != 0) {
                ImGui::SameLine(0.0f, 6.0f * scale);
            }
            const bool active = (active_blueprint_.kind == entry.kind &&
                                 active_blueprint_.subtype == entry.subtype &&
                                 active_blueprint_.custom_type == -1);
            int pushed = 0;
            drawPillButtonColor(active, palette, pushed);
            if (ImGui::Button(entry.zh_name, ImVec2(card_w, card_h))) {
                if (active) {
                    clearActiveTool();
                } else {
                    active_designation_ = DesignationTool::None;
                    active_blueprint_ = BlueprintSpec{};
                    active_blueprint_.kind = entry.kind;
                    active_blueprint_.subtype = entry.subtype;
                    active_blueprint_.custom_type = -1;
                    active_blueprint_.width = entry.default_w;
                    active_blueprint_.height = entry.default_h;
                    active_blueprint_.direction = entry.default_dir;
                    active_blueprint_label_ = entry.zh_name;
                    closeMaterialPicker();
                }
            }
            if (pushed > 0) ImGui::PopStyleColor(pushed);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(palette.border_gold, "%s (%s)", entry.zh_name, entry.en_name);
                ImGui::TextColored(palette.text_primary, "%s", entry.desc);
                ImGui::TextColored(palette.text_secondary, "占地: %d×%d%s · %s",
                                   static_cast<int>(entry.default_w),
                                   static_cast<int>(entry.default_h),
                                   entry.resizable ? " (支持地图拖拽定尺寸)" : "",
                                   blueprintRequiresMaterial(entry.kind) ? "需选建材" : "无需建材");
                ImGui::EndTooltip();
            }
            ++shown;
        }

        // 动态合并 snapshot.construction->custom_buildings（如肥皂坊、螺旋压榨机）
        if (snapshot.construction != nullptr) {
            for (const auto& cb : snapshot.construction->custom_buildings) {
                const BlueprintCategory target_cat =
                    cb.is_furnace ? BlueprintCategory::Furnaces : BlueprintCategory::Workshops;
                if (!searching_all && bp_category_ != target_cat) {
                    continue;
                }
                const std::string translated = svToStr(
                    i18n.translateTerm(cb.raw_name.empty() ? std::string_view(cb.code) : std::string_view(cb.raw_name),
                                       config.glossary_mode));
                if (!query.empty() &&
                    !matchesTextOrPinyin(translated, query) &&
                    !matchesTextOrPinyin(cb.raw_name, query) &&
                    !matchesTextOrPinyin(cb.code, query)) {
                    continue;
                }
                if (shown % cols != 0) {
                    ImGui::SameLine(0.0f, 6.0f * scale);
                }
                const BlueprintKind kind = cb.is_furnace ? BlueprintKind::Furnace : BlueprintKind::Workshop;
                const int32_t subtype = cb.is_furnace ? 7 : 23; // furnace_type::Custom=7, workshop_type::Custom=23
                const bool active = (active_blueprint_.kind == kind &&
                                     active_blueprint_.subtype == subtype &&
                                     active_blueprint_.custom_type == cb.custom_type);
                int pushed = 0;
                drawPillButtonColor(active, palette, pushed);
                ImGui::PushID(10000 + cb.custom_type);
                if (ImGui::Button(translated.c_str(), ImVec2(card_w, card_h))) {
                    if (active) {
                        clearActiveTool();
                    } else {
                        active_designation_ = DesignationTool::None;
                        active_blueprint_ = BlueprintSpec{};
                        active_blueprint_.kind = kind;
                        active_blueprint_.subtype = subtype;
                        active_blueprint_.custom_type = cb.custom_type;
                        active_blueprint_.width = std::max<int32_t>(1, cb.dim_x);
                        active_blueprint_.height = std::max<int32_t>(1, cb.dim_y);
                        active_blueprint_label_ = translated;
                        closeMaterialPicker();
                    }
                }
                ImGui::PopID();
                if (pushed > 0) ImGui::PopStyleColor(pushed);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s (%s · 自定义)\n占地: %d×%d",
                                      translated.c_str(), cb.raw_name.c_str(),
                                      static_cast<int>(cb.dim_x), static_cast<int>(cb.dim_y));
                }
                ++shown;
            }
        }

        if (shown == 0) {
            ImGui::TextColored(palette.text_secondary, "未找到匹配「%s」的蓝图", bp_search_.data());
        }
    }
    ImGui::EndChild();
}

bool M6ConstructionDock::renderMaterialPicker(const ImVec2& display_size,
                                              float top_bar_h,
                                              float bottom_reserve,
                                              float scale,
                                              const FortressSnapshot& snapshot,
                                              const ModConfig& config,
                                              const I18nManager& i18n,
                                              const FontManager& fonts,
                                              const ThemePalette& palette,
                                              std::vector<UiCommand>& out_commands,
                                              ImVec2* out_pos,
                                              ImVec2* out_size) {
    if (!material_picker_open_) {
        return false;
    }

    const float picker_w = std::min(520.0f * scale, std::max(300.0f, display_size.x - 24.0f * scale));
    const float max_h = std::max(180.0f * scale, display_size.y - top_bar_h - bottom_reserve - 28.0f * scale);
    const float picker_h = std::min(360.0f * scale, max_h);
    const float center_y = top_bar_h + (display_size.y - top_bar_h - bottom_reserve) * 0.44f;

    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, center_y), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(picker_w, picker_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiMaterialPicker", nullptr, kM6WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        const std::string bp_name = activeBlueprintDisplayName(snapshot.construction);
        ImGui::TextColored(palette.border_gold, "选择建造材料 · %s", bp_name.c_str());
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::SameLine();
        const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
        if (close_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::SmallButton("×##CloseMatPicker")) {
            closeMaterialPicker();
        }

        if (locked_anchor_.valid()) {
            ImGui::TextColored(palette.text_secondary, "锚点坐标: (%d, %d, Z:%d) · 尺寸 %d×%d",
                               static_cast<int>(locked_anchor_.x),
                               static_cast<int>(locked_anchor_.y),
                               static_cast<int>(locked_anchor_.z),
                               static_cast<int>(pending_blueprint_.width),
                               static_cast<int>(pending_blueprint_.height));
        }
        ImGui::Separator();

        // 搜索框与排序切换
        ImGui::SetNextItemWidth(std::max(140.0f * scale, picker_w * 0.48f));
        ImGui::InputTextWithHint("##M6MaterialSearch", "搜索材料(中/英/拼音)...", material_search_.data(), material_search_.size());
        if (material_search_[0] != '\0') {
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::SmallButton("×##M6MatClear")) {
                material_search_[0] = '\0';
            }
        }
        ImGui::SameLine(0.0f, 8.0f * scale);
        {
            int p1 = 0;
            drawPillButtonColor(material_sort_ == MaterialSortMode::Nearest, palette, p1);
            if (ImGui::SmallButton("最近距离")) material_sort_ = MaterialSortMode::Nearest;
            if (p1 > 0) ImGui::PopStyleColor(p1);
            ImGui::SameLine(0.0f, 4.0f * scale);
            int p2 = 0;
            drawPillButtonColor(material_sort_ == MaterialSortMode::StockDesc, palette, p2);
            if (ImGui::SmallButton("库存优先")) material_sort_ = MaterialSortMode::StockDesc;
            if (p2 > 0) ImGui::PopStyleColor(p2);
        }

        ImGui::Spacing();
        // 置顶项：任意可用材料（就近自动挑拣）
        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
        if (ImGui::Button("任意可用材料（就近自动挑拣）", ImVec2(-1.0f, 28.0f * scale))) {
            MaterialChoice auto_mat{};
            auto_mat.auto_closest = true;
            emitPlaceBlueprint(pending_blueprint_, locked_anchor_, auto_mat, out_commands);
            closeMaterialPicker();
        }
        ImGui::PopStyleColor();

        ImGui::Spacing();
        if (ImGui::BeginChild("##M6MaterialList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
            const bool snapshot_matches_pending =
                snapshot.construction != nullptr &&
                (!locked_anchor_.valid() ||
                 footprintMatchesSpec(snapshot.construction->footprint,
                                      pending_blueprint_,
                                      locked_anchor_,
                                      std::max<int32_t>(1, pending_blueprint_.width),
                                      std::max<int32_t>(1, pending_blueprint_.height)));
            if (!snapshot_matches_pending || snapshot.construction->material_groups.empty()) {
                ImGui::TextColored(palette.warning, "暂无可用候选建材（或正在等待快照刷新）");
            } else {
                const std::string_view query(material_search_.data());
                std::vector<const MaterialCandidateGroup*> items;
                items.reserve(snapshot.construction->material_groups.size());
                for (const auto& g : snapshot.construction->material_groups) {
                    const std::string disp = resolveMaterialGroupDisplayName(g, i18n, config.glossary_mode);
                    const char* type_zh = itemTypeKeyZh(g.item_type_key);
                    if (!query.empty() &&
                        !matchesTextOrPinyin(disp, query) &&
                        !matchesTextOrPinyin(g.raw_name, query) &&
                        !matchesTextOrPinyin(g.item_type_key, query) &&
                        !matchesTextOrPinyin(type_zh, query)) {
                        continue;
                    }
                    items.push_back(&g);
                }

                std::stable_sort(items.begin(), items.end(), [this](const MaterialCandidateGroup* a, const MaterialCandidateGroup* b) {
                    if (material_sort_ == MaterialSortMode::Nearest) {
                        if (a->nearest_distance != b->nearest_distance) {
                            return a->nearest_distance < b->nearest_distance;
                        }
                        return a->available_count > b->available_count;
                    }
                    if (a->available_count != b->available_count) {
                        return a->available_count > b->available_count;
                    }
                    return a->nearest_distance < b->nearest_distance;
                });

                if (items.empty()) {
                    ImGui::TextColored(palette.text_secondary, "未找到匹配「%s」的材料", material_search_.data());
                } else {
                    for (size_t i = 0; i < items.size(); ++i) {
                        const MaterialCandidateGroup& g = *items[i];
                        const std::string disp = resolveMaterialGroupDisplayName(g, i18n, config.glossary_mode);
                        const char* type_zh = itemTypeKeyZh(g.item_type_key);

                        char row_lbl[256];
                        if (g.economic_warning) {
                            std::snprintf(row_lbl, sizeof(row_lbl),
                                          "%s%s%s  [库存 %d · 距 %d 格] [经济矿石]##MatRow%zu",
                                          disp.c_str(),
                                          type_zh[0] != '\0' ? " · " : "",
                                          type_zh,
                                          static_cast<int>(g.available_count),
                                          static_cast<int>(g.nearest_distance),
                                          i);
                        } else {
                            std::snprintf(row_lbl, sizeof(row_lbl),
                                          "%s%s%s  [库存 %d · 距 %d 格]##MatRow%zu",
                                          disp.c_str(),
                                          type_zh[0] != '\0' ? " · " : "",
                                          type_zh,
                                          static_cast<int>(g.available_count),
                                          static_cast<int>(g.nearest_distance),
                                          i);
                        }

                        if (g.economic_warning) {
                            ImGui::PushStyleColor(ImGuiCol_Border, palette.warning);
                        }
                        if (ImGui::Button(row_lbl, ImVec2(-1.0f, 28.0f * scale))) {
                            MaterialChoice choice{};
                            choice.auto_closest = false;
                            choice.item_type = g.item_type;
                            choice.item_subtype = g.item_subtype;
                            choice.mat_type = g.mat_type;
                            choice.mat_index = g.mat_index;
                            emitPlaceBlueprint(pending_blueprint_, locked_anchor_, choice, out_commands);
                            closeMaterialPicker();
                        }
                        if (g.economic_warning) {
                            ImGui::PopStyleColor();
                        }
                        if (ImGui::IsItemHovered() && g.economic_warning) {
                            ImGui::SetTooltip("经济矿石/金属警告：该材料可用于冶炼金属，谨慎用于普通建筑");
                        }
                    }
                }
            }
        }
        ImGui::EndChild();

        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             wp,
                             ImVec2(wp.x + ws.x, wp.y + ws.y),
                             palette,
                             scale,
                             true);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    return rendered;
}

void M6ConstructionDock::renderMechanismsTab(float scale,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ModConfig& config,
                                             const I18nManager& i18n,
                                             const ThemePalette& palette,
                                             std::vector<UiCommand>& out_commands) {
    // 子栏切换：机关连线工作台 / 矿车货运路线
    {
        int p1 = 0;
        drawPillButtonColor(mech_subtab_ == M6MechSubTab::Mechanisms, palette, p1);
        if (ImGui::SmallButton("机关连线工作台")) {
            mech_subtab_ = M6MechSubTab::Mechanisms;
        }
        if (p1 > 0) ImGui::PopStyleColor(p1);

        ImGui::SameLine(0.0f, 6.0f * scale);
        int p2 = 0;
        drawPillButtonColor(mech_subtab_ == M6MechSubTab::Hauling, palette, p2);
        if (ImGui::SmallButton("矿车货运路线")) {
            mech_subtab_ = M6MechSubTab::Hauling;
        }
        if (p2 > 0) ImGui::PopStyleColor(p2);
    }

    if (mech_subtab_ == M6MechSubTab::Hauling) {
        renderHaulingSubTab(scale, snapshot, hovered_tile, palette, out_commands);
        return;
    }

    const int32_t free_mech = (snapshot.construction != nullptr) ? snapshot.construction->free_mechanism_count : 0;
    ImGui::SameLine(0.0f, 14.0f * scale);
    ImGui::TextColored(free_mech >= 2 ? palette.healthy : palette.warning,
                       "空闲机关: %d 个 (连线需 2 个)", static_cast<int>(free_mech));

    // 若当前选中建筑为轨道站，提供快捷摩擦与倾倒方向配置条
    const bool is_selected_track_stop =
        snapshot.selected_building.present &&
        (snapshot.selected_building.is_track_stop ||
         snapshot.selected_building.raw_type_name == "TrackStop" ||
         snapshot.selected_building.raw_name.find("Track Stop") != std::string::npos ||
         snapshot.selected_building.raw_name.find("轨道站") != std::string::npos);
    if (is_selected_track_stop) {
        if (synced_track_stop_building_id_ != snapshot.selected_building.building_id ||
            synced_track_stop_snap_friction_ != snapshot.selected_building.track_stop_friction ||
            synced_track_stop_snap_dump_ != snapshot.selected_building.track_stop_dump) {
            synced_track_stop_building_id_ = snapshot.selected_building.building_id;
            synced_track_stop_snap_friction_ = snapshot.selected_building.track_stop_friction;
            synced_track_stop_snap_dump_ = snapshot.selected_building.track_stop_dump;
            track_stop_edit_friction_ = snapshot.selected_building.track_stop_friction;
            track_stop_edit_dump_ = snapshot.selected_building.track_stop_dump;
        }
        ImGui::SameLine(0.0f, 10.0f * scale);
        char fr_lbl[48];
        std::snprintf(fr_lbl, sizeof(fr_lbl), "轨道站摩擦:%d##CfgFric", static_cast<int>(track_stop_edit_friction_));
        if (ImGui::SmallButton(fr_lbl)) {
            static constexpr int32_t kFrics[] = {10, 50, 500, 10000, 50000};
            size_t cur = 4;
            for (size_t i = 0; i < std::size(kFrics); ++i) {
                if (track_stop_edit_friction_ == kFrics[i]) { cur = i; break; }
            }
            track_stop_edit_friction_ = kFrics[(cur + 1) % std::size(kFrics)];
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        char dp_lbl[48];
        std::snprintf(dp_lbl, sizeof(dp_lbl), "%s##CfgDump", trackDumpDirLabel(track_stop_edit_dump_));
        if (ImGui::SmallButton(dp_lbl)) {
            track_stop_edit_dump_ = static_cast<TrackDumpDir>((static_cast<uint8_t>(track_stop_edit_dump_) + 1u) % 5u);
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("应用轨道站配置")) {
            UiCommand cmd{};
            cmd.type = CommandType::ConfigureTrackStop;
            cmd.phase7.target_building_id = snapshot.selected_building.building_id;
            cmd.phase7.blueprint.kind = BlueprintKind::Trap;
            cmd.phase7.blueprint.subtype = 5;
            cmd.phase7.blueprint.track_stop_friction = track_stop_edit_friction_;
            cmd.phase7.blueprint.track_stop_dump = track_stop_edit_dump_;
            out_commands.push_back(std::move(cmd));
        }
    } else {
        synced_track_stop_building_id_ = -1;
        synced_track_stop_snap_friction_ = -1;
        synced_track_stop_snap_dump_ = TrackDumpDir::None;
    }

    ImGui::Spacing();
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float left_w = std::max(220.0f * scale, avail_w * 0.47f);

    // 左列：拉杆 / 压力板列表
    if (ImGui::BeginChild("##M6MechLeft", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "触发器（拉杆 / 压力板）");
        ImGui::Separator();
        if (snapshot.construction == nullptr || snapshot.construction->triggers.empty()) {
            ImGui::TextColored(palette.text_secondary, "当前要塞尚无已建成的拉杆或压力板");
        } else {
            for (const auto& trig : snapshot.construction->triggers) {
                ImGui::PushID(trig.building_id);
                const bool selected = (selected_trigger_building_id_ == trig.building_id);
                int pushed = 0;
                drawPillButtonColor(selected, palette, pushed);
                const std::string t_name = trig.display_name.empty()
                    ? (trig.is_pressure_plate ? "压力板" : "拉杆")
                    : trig.display_name;
                char hdr[160];
                std::snprintf(hdr, sizeof(hdr), "%s #%d [%s · %s]##TrigSel",
                              t_name.c_str(),
                              static_cast<int>(trig.building_id),
                              trig.constructed ? "完工" : "施工中",
                              trig.pulled_or_active ? "已触发" : "待机");
                if (ImGui::Button(hdr, ImVec2(-1.0f, 0.0f))) {
                    selected_trigger_building_id_ = trig.building_id;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);

                char pos_btn[48];
                std::snprintf(pos_btn, sizeof(pos_btn), "(%d,%d,Z:%d)##TrigPos",
                              static_cast<int>(trig.x), static_cast<int>(trig.y), static_cast<int>(trig.z));
                if (ImGui::SmallButton(pos_btn)) {
                    UiCommand fcmd{};
                    fcmd.type = CommandType::FocusCoord;
                    fcmd.target_coord = WorldCoord{trig.x, trig.y, trig.z};
                    out_commands.push_back(std::move(fcmd));
                }

                if (!trig.is_pressure_plate) {
                    auto emitPull = [&](bool high, bool repeat, bool cancel) {
                        UiCommand cmd{};
                        cmd.type = CommandType::PullLever;
                        cmd.phase7.trigger_building_id = trig.building_id;
                        cmd.phase7.high_priority_pull = high;
                        cmd.phase7.repeat_pull = repeat;
                        cmd.phase7.cancel_pull = cancel;
                        out_commands.push_back(std::move(cmd));
                    };
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton("拉动拉杆")) emitPull(false, false, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton("紧急拉动")) emitPull(true, false, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton("循环拉动")) emitPull(false, true, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton("取消拉动")) emitPull(false, false, true);
                }

                if (trig.pull_job_pending) {
                    ImGui::TextColored(palette.info, "  挂起拉动任务%s", trig.pull_job_repeat ? "（循环）" : "");
                }
                for (const auto& lk : trig.links) {
                    ImGui::TextColored(lk.pending_job ? palette.warning : palette.healthy,
                                       "  -> %s (%s)%s",
                                       lk.target_name.c_str(),
                                       linkTargetTypeZh(lk.target_type_key),
                                       lk.pending_job ? " [施工中]" : "");
                }
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右列：可连线受控目标
    if (ImGui::BeginChild("##M6MechRight", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "可连线受控目标");
        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::SetNextItemWidth(std::max(110.0f * scale, ImGui::GetContentRegionAvail().x - 26.0f * scale));
        ImGui::InputTextWithHint("##M6TargetSearch", "搜索目标(中/英/拼音)...", target_search_.data(), target_search_.size());
        if (target_search_[0] != '\0') {
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("×##M6TgtClear")) target_search_[0] = '\0';
        }

        static constexpr std::pair<TargetTypeFilter, const char*> kFilters[] = {
            {TargetTypeFilter::All,              "全部"},
            {TargetTypeFilter::Bridge,           "吊桥"},
            {TargetTypeFilter::DoorFloodgate,    "门闸"},
            {TargetTypeFilter::GrateBars,        "格栅栏杆"},
            {TargetTypeFilter::CageChainSupport, "笼链柱"},
            {TargetTypeFilter::MechanicalWeapon, "机械尖刺"},
        };
        for (size_t i = 0; i < std::size(kFilters); ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 3.0f * scale);
            int p = 0;
            drawPillButtonColor(target_filter_ == kFilters[i].first, palette, p);
            if (ImGui::SmallButton(kFilters[i].second)) {
                target_filter_ = kFilters[i].first;
            }
            if (p > 0) ImGui::PopStyleColor(p);
        }
        ImGui::Separator();

        if (snapshot.construction == nullptr || snapshot.construction->linkable_targets.empty()) {
            ImGui::TextColored(palette.text_secondary, "暂无可连线的受控目标建筑");
        } else {
            const std::string_view q(target_search_.data());
            for (const auto& tgt : snapshot.construction->linkable_targets) {
                const std::string_view tk(tgt.building_type_key);
                bool filter_ok = true;
                switch (target_filter_) {
                    case TargetTypeFilter::All: break;
                    case TargetTypeFilter::Bridge: filter_ok = (tk == "Bridge"); break;
                    case TargetTypeFilter::DoorFloodgate: filter_ok = (tk == "Door" || tk == "Floodgate" || tk == "Hatch"); break;
                    case TargetTypeFilter::GrateBars: filter_ok = (tk == "GrateWall" || tk == "GrateFloor" || tk == "BarsVertical" || tk == "BarsFloor"); break;
                    case TargetTypeFilter::CageChainSupport: filter_ok = (tk == "Cage" || tk == "Chain" || tk == "Support"); break;
                    case TargetTypeFilter::MechanicalWeapon: filter_ok = (tk == "GearAssembly" || tk == "Weapon"); break;
                }
                if (!filter_ok) continue;

                const char* type_zh = linkTargetTypeZh(tk);
                const std::string disp = !tgt.display_name.empty()
                    ? tgt.display_name
                    : svToStr(i18n.translateTerm(tk, config.glossary_mode));
                if (!q.empty() &&
                    !matchesTextOrPinyin(disp, q) &&
                    !matchesTextOrPinyin(type_zh, q) &&
                    !matchesTextOrPinyin(tk, q)) {
                    continue;
                }

                ImGui::PushID(tgt.building_id);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_primary, "%s [%s] · 距 %d 格",
                                   disp.c_str(), type_zh, static_cast<int>(tgt.distance_to_trigger));
                ImGui::SameLine();
                const float right_x = ImGui::GetWindowContentRegionMax().x - 76.0f * scale;
                if (right_x > ImGui::GetCursorPosX()) {
                    ImGui::SetCursorPosX(right_x);
                }
                if (tgt.already_linked_to_selected) {
                    ImGui::TextColored(palette.healthy, "已连线");
                } else {
                    ImGui::BeginDisabled(selected_trigger_building_id_ < 0);
                    if (ImGui::SmallButton("连线绑定")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LinkMechanismTrigger;
                        cmd.phase7.trigger_building_id = selected_trigger_building_id_;
                        cmd.phase7.target_building_id = tgt.building_id;
                        cmd.phase7.mechanism_mat_trigger.auto_closest = true;
                        cmd.phase7.mechanism_mat_target.auto_closest = true;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                }
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
}

void M6ConstructionDock::renderHaulingSubTab(float scale,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ThemePalette& palette,
                                             std::vector<UiCommand>& out_commands) {
    const int32_t free_carts = (snapshot.construction != nullptr) ? snapshot.construction->free_minecart_count : 0;
    ImGui::SameLine(0.0f, 14.0f * scale);
    ImGui::TextColored(free_carts > 0 ? palette.healthy : palette.warning,
                       "空闲矿车: %d 辆", static_cast<int>(free_carts));

    ImGui::Spacing();
    ImGui::SetNextItemWidth(160.0f * scale);
    ImGui::InputTextWithHint("##M6NewRouteName", "新货运路线名称...", new_route_name_.data(), new_route_name_.size());
    ImGui::SameLine(0.0f, 6.0f * scale);
    ImGui::Checkbox("自动分配矿车", &new_route_assign_minecart_);
    ImGui::SameLine(0.0f, 6.0f * scale);
    if (ImGui::SmallButton("新建路线")) {
        UiCommand cmd{};
        cmd.type = CommandType::CreateHaulingRoute;
        cmd.phase7.route_or_stop_name = (new_route_name_[0] != '\0') ? std::string(new_route_name_.data()) : std::string();
        cmd.phase7.assign_free_minecart = new_route_assign_minecart_;
        out_commands.push_back(std::move(cmd));
        new_route_name_[0] = '\0';
    }

    ImGui::SameLine(0.0f, 12.0f * scale);
    ImGui::SetNextItemWidth(130.0f * scale);
    ImGui::InputTextWithHint("##M6NewStopName", "新站点名称(可选)...", new_stop_name_.data(), new_stop_name_.size());

    const WorldCoord stop_coord = snapshot.selected_map_coord.valid()
        ? snapshot.selected_map_coord
        : (hovered_tile.valid()
               ? hovered_tile
               : WorldCoord{
                     snapshot.viewport.window_x + snapshot.viewport.map_dim_x / 2,
                     snapshot.viewport.window_y + snapshot.viewport.map_dim_y / 2,
                     snapshot.viewport.window_z});

    ImGui::Spacing();
    if (ImGui::BeginChild("##M6HaulingList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        if (snapshot.construction == nullptr || snapshot.construction->hauling_routes.empty()) {
            ImGui::TextColored(palette.text_secondary, "尚无矿车货运路线，可在上方输入名称创建");
        } else {
            for (const auto& route : snapshot.construction->hauling_routes) {
                ImGui::PushID(route.route_id);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.border_gold, "%s (#%d) · 已配矿车 %d · 站点 %zu",
                                   route.name.empty() ? "未命名路线" : route.name.c_str(),
                                   static_cast<int>(route.route_id),
                                   static_cast<int>(route.assigned_minecarts),
                                   route.stops.size());
                ImGui::SameLine(0.0f, 8.0f * scale);
                if (ImGui::SmallButton("添加当前格站点")) {
                    UiCommand cmd{};
                    cmd.type = CommandType::AddHaulingStop;
                    cmd.target_coord = stop_coord;
                    cmd.phase7.route_id = route.route_id;
                    cmd.phase7.corner_ax = stop_coord.x;
                    cmd.phase7.corner_ay = stop_coord.y;
                    cmd.phase7.corner_az = stop_coord.z;
                    cmd.phase7.route_or_stop_name = (new_stop_name_[0] != '\0') ? std::string(new_stop_name_.data()) : std::string();
                    cmd.phase7.assign_free_minecart = new_route_assign_minecart_;
                    out_commands.push_back(std::move(cmd));
                    new_stop_name_[0] = '\0';
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton("删除路线")) {
                    UiCommand cmd{};
                    cmd.type = CommandType::DeleteHaulingRoute;
                    cmd.phase7.route_id = route.route_id;
                    out_commands.push_back(std::move(cmd));
                }

                for (const auto& stop : route.stops) {
                    ImGui::PushID(100000 + stop.stop_id);
                    ImGui::Indent(14.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(palette.text_primary, "• %s (%d,%d,Z:%d) · 关联储藏区 %d",
                                       stop.name.empty() ? "站点" : stop.name.c_str(),
                                       static_cast<int>(stop.x), static_cast<int>(stop.y), static_cast<int>(stop.z),
                                       static_cast<int>(stop.linked_stockpiles));
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    if (ImGui::SmallButton("定位")) {
                        UiCommand fcmd{};
                        fcmd.type = CommandType::FocusCoord;
                        fcmd.target_coord = WorldCoord{stop.x, stop.y, stop.z};
                        out_commands.push_back(std::move(fcmd));
                    }
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton("移除站点")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::RemoveHaulingStop;
                        cmd.phase7.route_id = route.route_id;
                        cmd.phase7.stop_id = stop.stop_id;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::Unindent(14.0f * scale);
                    ImGui::PopID();
                }
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
}

} // namespace modern_ui
