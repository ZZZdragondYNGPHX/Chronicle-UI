#include "m6_construction_dock.h"

#include "bridge/viewport_projector.h"
#include "modern_widgets.h"
#include "ui_locale.h"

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
    const char* en_label;
    const char* tip;
    const char* en_tip;
};

constexpr DesignationDef kDesignationDefs[] = {
    {DesignationTool::Mine,              0, "挖矿",     "Mine",           "挖掘岩壁与矿脉 (Default)",                       "Dig rock walls and ore veins (Default)"},
    {DesignationTool::Channel,           0, "挖沟渠",   "Channel",        "向下开凿沟渠并移除下方地面",                     "Dig downward and remove the floor below"},
    {DesignationTool::UpStair,           0, "上阶梯",   "Up Stairs",      "开凿向上通行的阶梯",                             "Carve stairs going up"},
    {DesignationTool::DownStair,         0, "下阶梯",   "Down Stairs",    "开凿向下通行的阶梯",                             "Carve stairs going down"},
    {DesignationTool::UpDownStair,       0, "双阶梯",   "Up/Down Stairs", "开凿上下贯通双向阶梯",                           "Carve stairs going both up and down"},
    {DesignationTool::Ramp,              0, "挖坡道",   "Ramp",           "挖掘上行斜坡",                                   "Carve an upward ramp"},

    {DesignationTool::ChopTrees,         1, "砍树",     "Chop Trees",     "标记框内树木进行砍伐",                           "Designate trees in box for chopping"},
    {DesignationTool::GatherPlants,      1, "采摘植物", "Gather Plants",  "采摘地面灌木与野生植物",                         "Harvest surface shrubs and wild plants"},
    {DesignationTool::SmoothStone,       1, "打磨石面", "Smooth Stone",   "打磨粗糙天然石壁与石地",                         "Smooth rough natural stone walls and floors"},
    {DesignationTool::EngraveStone,      1, "雕琢石面", "Engrave Stone",  "在已打磨石壁与石地上雕琢浮雕",                   "Engrave smoothed stone walls and floors"},
    {DesignationTool::CarveFortification,1, "凿刻垛口", "Fortification",  "将光滑石壁凿刻为射击垛口",                       "Carve smoothed stone walls into fortifications"},
    {DesignationTool::CarveTrack,        1, "雕凿轨道", "Carve Track",    "在石地上雕凿矿车运行轨道",                       "Carve minecart track into stone floor"},

    {DesignationTool::TrafficHigh,       2, "高频通道", "High Traffic",   "提高寻路优先级 (High)",                          "Raise pathfinding preference (High)"},
    {DesignationTool::TrafficNormal,     2, "标准通道", "Normal Traffic", "恢复默认寻路权重 (Normal)",                      "Restore default pathfinding weight (Normal)"},
    {DesignationTool::TrafficLow,        2, "低频通道", "Low Traffic",    "降低寻路优先级 (Low)",                           "Lower pathfinding preference (Low)"},
    {DesignationTool::TrafficRestricted, 2, "限行通道", "Restricted",     "尽量绕行该区域 (Restricted)",                    "Strongly discourage pathing here (Restricted)"},

    {DesignationTool::ItemForbid,        3, "禁用物品", "Forbid",         "禁止矮人拾取框内地面物品",                       "Forbid dwarves from claiming items in box"},
    {DesignationTool::ItemReclaim,       3, "解禁回收", "Reclaim",        "解除禁用标记并允许搬运使用",                     "Unforbid items and allow hauling/use"},
    {DesignationTool::ItemDump,          3, "标记倾倒", "Dump",           "标记地面物品运往垃圾倾倒区",                     "Mark items to be hauled to a garbage dump"},
    {DesignationTool::ItemUndump,        3, "取消倾倒", "Undump",         "取消框内物品的倾倒标记",                         "Clear dump designation on items in box"},
    {DesignationTool::ItemMelt,          3, "标记熔炼", "Melt",           "标记金属物品送往熔炉回炉",                       "Mark metal items to be melted at a smelter"},
    {DesignationTool::ItemUnmelt,        3, "取消熔炼", "Unmelt",         "取消框内物品的熔炼标记",                         "Clear melt designation on items in box"},
    {DesignationTool::ItemHide,          3, "隐藏物品", "Hide",           "在地图视图中隐藏框内物品",                       "Hide items in box from map view"},
    {DesignationTool::ItemUnhide,        3, "取消隐藏", "Unhide",         "恢复显示框内已隐藏物品",                         "Reveal hidden items in box"},

    {DesignationTool::EraseDesignation,  4, "擦除标记", "Erase",          "清除挖掘、打磨、轨道标记或取消未完工地形施工",   "Clear dig/smooth/track designations or cancel unbuilt terrain constructions"},
};

const char* designationToolLabel(DesignationTool tool, bool en) noexcept {
    for (const auto& def : kDesignationDefs) {
        if (def.tool == tool) {
            return uiText(en, def.zh_label, def.en_label);
        }
    }
    return uiText(en, "无工具", "No Tool");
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
    const char* en_desc;
};

// 严格对齐 reference/dfhack/library/include/df/{construction,workshop,furnace,building,trap,siegeengine}_type.h
constexpr BlueprintCatalogEntry kBlueprintCatalog[] = {
    // 0: 地形墙地 (df::construction_type)
    {0, BlueprintKind::Construction, 1,  1, 1, 0, true,  "砌筑墙体",     "Wall",                "砌筑承重墙体，支持拖拽框选", "Construct load-bearing walls; supports box drag"},
    {0, BlueprintKind::Construction, 2,  1, 1, 0, true,  "铺砌地板",     "Floor",               "铺设平面地板，支持拖拽框选", "Lay flat flooring; supports box drag"},
    {0, BlueprintKind::Construction, 6,  1, 1, 0, true,  "砌筑坡道",     "Ramp",                "建造上行斜坡，支持拖拽框选", "Construct upward ramps; supports box drag"},
    {0, BlueprintKind::Construction, 3,  1, 1, 0, true,  "上行阶梯",     "UpStair",             "建造上行阶梯，支持拖拽框选", "Construct upward stairs; supports box drag"},
    {0, BlueprintKind::Construction, 4,  1, 1, 0, true,  "下行阶梯",     "DownStair",           "建造下行阶梯，支持拖拽框选", "Construct downward stairs; supports box drag"},
    {0, BlueprintKind::Construction, 5,  1, 1, 0, true,  "双向阶梯",     "UpDownStair",         "建造双向阶梯，支持拖拽框选", "Construct up/down stairs; supports box drag"},
    {0, BlueprintKind::Construction, 0,  1, 1, 0, true,  "射击垛口",     "Fortification",       "建造可供弩手射击的防御垛口", "Construct defensive fortifications for marksdwarves"},
    {0, BlueprintKind::Construction, 11, 1, 1, 0, true,  "南北轨道",     "TrackNS",             "建造南北向矿车轨道",         "Construct north-south minecart track"},
    {0, BlueprintKind::Construction, 16, 1, 1, 0, true,  "东西轨道",     "TrackEW",             "建造东西向矿车轨道",         "Construct east-west minecart track"},
    {0, BlueprintKind::Construction, 21, 1, 1, 0, true,  "十字轨道",     "TrackNSEW",           "建造十字交叉矿车轨道",       "Construct four-way minecart track intersection"},
    {0, BlueprintKind::Construction, 12, 1, 1, 0, false, "东北弯道轨道", "TrackNE",             "连接北与东的弯道轨道",       "Curved minecart track connecting north and east"},
    {0, BlueprintKind::Construction, 13, 1, 1, 0, false, "西北弯道轨道", "TrackNW",             "连接北与西的弯道轨道",       "Curved minecart track connecting north and west"},
    {0, BlueprintKind::Construction, 14, 1, 1, 0, false, "东南弯道轨道", "TrackSE",             "连接南与东的弯道轨道",       "Curved minecart track connecting south and east"},
    {0, BlueprintKind::Construction, 15, 1, 1, 0, false, "西南弯道轨道", "TrackSW",             "连接南与西的弯道轨道",       "Curved minecart track connecting south and west"},
    {0, BlueprintKind::Construction, 26, 1, 1, 0, false, "南北坡道轨道", "TrackRampNS",         "南北向爬坡矿车轨道",         "North-south ramped minecart track"},
    {0, BlueprintKind::Construction, 31, 1, 1, 0, false, "东西坡道轨道", "TrackRampEW",         "东西向爬坡矿车轨道",         "East-west ramped minecart track"},

    // 1: 生产车间 (df::workshop_type)
    {1, BlueprintKind::Workshop, 0,  3, 3, 0, false, "木匠坊",   "Carpenter's Workshop",   "打造木床、木桶、储物箱等木器",         "Craft wooden beds, barrels, bins, and furniture"},
    {1, BlueprintKind::Workshop, 2,  3, 3, 0, false, "石匠坊",   "Mason's Workshop",       "切制石砖、石门、石桌与棺材",           "Cut stone blocks, doors, tables, and coffins"},
    {1, BlueprintKind::Workshop, 3,  3, 3, 0, false, "工艺坊",   "Craftsdwarf's Workshop", "制作工艺品、骨器、陶器和工具",         "Produce crafts, bone goods, pottery, and tools"},
    {1, BlueprintKind::Workshop, 15, 3, 3, 0, false, "酿酒坊",   "Still",                  "用作物与果实酿造矮人酒水",             "Brew dwarven alcohol from plants and fruit"},
    {1, BlueprintKind::Workshop, 19, 3, 3, 0, false, "厨房",     "Kitchen",                "烹制简易、精细与丰盛熟食",             "Prepare easy, fine, and lavish meals"},
    {1, BlueprintKind::Workshop, 5,  3, 3, 0, false, "铁匠锻炉", "Metalsmith's Forge",     "锻造金属武器、护甲与铁艺家具",         "Forge metal weapons, armor, and furniture"},
    {1, BlueprintKind::Workshop, 6,  3, 3, 0, false, "岩浆锻炉", "Magma Forge",            "无需燃料的岩浆金属锻造炉",             "Fuel-free metal forge powered by magma"},
    {1, BlueprintKind::Workshop, 8,  3, 3, 0, false, "机械坊",   "Mechanic's Workshop",    "制作机关零件与牵引台部件",             "Make mechanisms and traction bench parts"},
    {1, BlueprintKind::Workshop, 1,  3, 3, 0, false, "农事坊",   "Farmer's Workshop",      "挤奶、制酪、剪毛与加工植物",           "Milk animals, make cheese, shear wool, process plants"},
    {1, BlueprintKind::Workshop, 4,  3, 3, 0, false, "珠宝坊",   "Jeweler's Workshop",     "切割宝石并镶嵌装饰成品",               "Cut rough gems and encrust finished goods"},
    {1, BlueprintKind::Workshop, 7,  3, 3, 0, false, "制弓坊",   "Bowyer's Workshop",      "打造木制/骨制十字弩与弓",              "Make wooden or bone crossbows and bows"},
    {1, BlueprintKind::Workshop, 9,  5, 5, 0, false, "攻城坊",   "Siege Workshop",         "制造攻城器械零件与巨箭",               "Build siege engine parts and ballista arrows"},
    {1, BlueprintKind::Workshop, 10, 3, 3, 0, false, "屠宰坊",   "Butcher's Shop",         "屠宰牲畜获取肉类、油脂与骨皮",         "Butcher animals for meat, fat, bones, and hides"},
    {1, BlueprintKind::Workshop, 11, 3, 3, 0, false, "制革坊",   "Leather Works",          "用鞣制兽皮缝制皮甲、水袋与背包",       "Craft leather armor, waterskins, and backpacks"},
    {1, BlueprintKind::Workshop, 12, 3, 3, 0, false, "鞣革坊",   "Tanner's Shop",          "将生兽皮鞣制为可用皮革",               "Tan raw hides into usable leather"},
    {1, BlueprintKind::Workshop, 13, 3, 3, 0, false, "裁缝铺",   "Clothier's Shop",        "缝制布衣、斗篷、布袋与绳索",           "Sew clothing, cloaks, bags, and ropes"},
    {1, BlueprintKind::Workshop, 14, 3, 3, 0, false, "渔业坊",   "Fishery",                "清洗加工渔获并处理壳类",               "Clean raw fish and process shells"},
    {1, BlueprintKind::Workshop, 16, 3, 3, 0, false, "织布机",   "Loom",                   "将纱线与蛛丝织成布匹",                 "Weave thread and silk into cloth"},
    {1, BlueprintKind::Workshop, 17, 1, 1, 0, false, "手推磨",   "Quern",                  "人力研磨谷物面粉与染料",               "Manually mill plants into flour and dye"},
    {1, BlueprintKind::Workshop, 18, 5, 5, 0, false, "驯兽舍",   "Kennels",                "驯服动物与诱捕小型生物",               "Tame animals and trap vermin"},
    {1, BlueprintKind::Workshop, 20, 3, 3, 0, false, "制碱坊",   "Ashery",                 "以草木灰制取碱液与钾碱",               "Make lye and potash from wood ash"},
    {1, BlueprintKind::Workshop, 21, 3, 3, 0, false, "染坊",     "Dyer's Shop",            "用天然染料为纱线和布匹染色",           "Dye thread and cloth with natural pigments"},
    {1, BlueprintKind::Workshop, 22, 1, 1, 0, false, "磨盘",     "Millstone",              "借助机械动力高速研磨谷物与染料",       "Mechanically powered mill for flour and dye"},

    // 2: 冶炼熔炉 (df::furnace_type)
    {2, BlueprintKind::Furnace, 0, 3, 3, 0, false, "木炭炉",     "Wood Furnace",        "燃烧原木生产木炭与草木灰",       "Burn wood logs into charcoal and ash"},
    {2, BlueprintKind::Furnace, 1, 3, 3, 0, false, "冶炼炉",     "Smelter",             "冶炼矿石、精钢、青铜与炼焦",     "Smelt ores, alloy metals, and refine coke"},
    {2, BlueprintKind::Furnace, 2, 3, 3, 0, false, "玻璃炉",     "Glass Furnace",       "烧制绿玻璃、透明玻璃与水晶器皿", "Make green, clear, and crystal glass goods"},
    {2, BlueprintKind::Furnace, 3, 3, 3, 0, false, "窑炉",       "Kiln",                "烧制陶罐、瓷砖与生石灰",         "Fire pottery, clay bricks, and quicklime"},
    {2, BlueprintKind::Furnace, 4, 3, 3, 0, false, "岩浆冶炼炉", "Magma Smelter",       "借助地底岩浆免燃料冶炼金属",     "Fuel-free smelter powered by magma"},
    {2, BlueprintKind::Furnace, 5, 3, 3, 0, false, "岩浆玻璃炉", "Magma Glass Furnace", "借助岩浆免燃料烧制玻璃制品",     "Fuel-free glass furnace powered by magma"},
    {2, BlueprintKind::Furnace, 6, 3, 3, 0, false, "岩浆窑炉",   "Magma Kiln",          "借助岩浆免燃料烧制陶器与砖瓦",   "Fuel-free kiln powered by magma"},

    // 3: 生活家具 (df::building_type)
    {3, BlueprintKind::Furniture, 1,  1, 1, 0, false, "床铺",   "Bed",               "供矮人休息睡眠的床铺",               "Bed for dwarves to sleep and rest"},
    {3, BlueprintKind::Furniture, 2,  1, 1, 0, false, "餐桌",   "Table",             "餐厅用餐桌或医院手术台",             "Dining table or hospital operating table"},
    {3, BlueprintKind::Furniture, 0,  1, 1, 0, false, "座椅",   "Chair",             "办公王座或餐厅座椅",                 "Office throne or dining chair"},
    {3, BlueprintKind::Furniture, 14, 1, 1, 0, false, "衣柜",   "Cabinet",           "卧室衣物收纳柜",                     "Bedroom clothing cabinet"},
    {3, BlueprintKind::Furniture, 10, 1, 1, 0, false, "储物箱", "Box",               "房间个人箱柜或医院物资箱",           "Personal chest or hospital supply container"},
    {3, BlueprintKind::Furniture, 3,  1, 1, 0, false, "棺材",   "Coffin",            "安葬逝去市民的石木棺椁",             "Burial casket for deceased citizens"},
    {3, BlueprintKind::Furniture, 12, 1, 1, 0, false, "盔甲架", "Armor Stand",       "兵营存放盔甲的装备架",               "Barracks armor storage stand"},
    {3, BlueprintKind::Furniture, 11, 1, 1, 0, false, "武器架", "Weapon Rack",       "兵营存放武器的兵器架",               "Barracks weapon storage rack"},
    {3, BlueprintKind::Furniture, 15, 1, 1, 0, false, "雕像",   "Statue",            "提升大厅与神殿美观度的雕像",         "Decorative statue raising room value"},
    {3, BlueprintKind::Furniture, 18, 1, 1, 0, false, "水井",   "Well",              "从下方水源提水供饮用与清洗",         "Draws water from below for drinking and cleaning"},
    {3, BlueprintKind::Furniture, 26, 1, 1, 0, false, "靶场",   "Archery Target",    "弩手射击训练箭靶",                   "Target for marksdwarf practice"},
    {3, BlueprintKind::Furniture, 45, 1, 1, 0, false, "牵引床", "Traction Bench",    "医院用于骨折牵引治疗的医疗床",       "Hospital bed for immobilizing fractures"},
    {3, BlueprintKind::Furniture, 48, 1, 1, 0, false, "巢箱",   "Nest Box",          "供家禽产蛋孵化的巢箱",               "Nest box for egg-laying animals"},
    {3, BlueprintKind::Furniture, 49, 1, 1, 0, false, "蜂箱",   "Hive",              "养殖蜜蜂采集蜂蜜与蜂蜡",             "Beekeeping hive for honey and wax"},
    {3, BlueprintKind::Furniture, 52, 1, 1, 0, false, "书架",   "Bookcase",          "图书馆存放书籍与卷轴的书架",         "Library storage for books and scrolls"},
    {3, BlueprintKind::Furniture, 46, 1, 1, 0, false, "纪念碑", "Slab",              "立碑悼念失踪或阵亡矮人以安抚亡魂",   "Memorial slab to put ghosts to rest"},
    {3, BlueprintKind::Furniture, 6,  5, 5, 0, false, "贸易站", "Trade Depot",       "接待商队篷车进行物资交易",           "Receives merchant caravans for trade"},

    // 4: 门窗格栅 (df::building_type)
    {4, BlueprintKind::Furniture, 8,  1, 1, 0, false, "房门",   "Door",          "可上锁或连线控制的房门",             "Lockable or mechanism-linked door"},
    {4, BlueprintKind::Furniture, 9,  1, 1, 0, false, "水闸门", "Floodgate",     "由机关远程开关的阻水防线闸门",       "Mechanism-controlled barrier blocking fluids"},
    {4, BlueprintKind::Furniture, 35, 1, 1, 0, false, "舱口盖", "Hatch",         "覆盖阶梯或竖井口的活板盖门",         "Floor hatch covering stairs or shafts"},
    {4, BlueprintKind::Furniture, 36, 1, 1, 0, false, "墙格栅", "Wall Grate",    "通水透气的竖直防御格栅",             "Vertical grate allowing fluid passage"},
    {4, BlueprintKind::Furniture, 37, 1, 1, 0, false, "地格栅", "Floor Grate",   "通水透气的地面排水格栅",             "Floor drainage grate allowing fluid passage"},
    {4, BlueprintKind::Furniture, 38, 1, 1, 0, false, "竖栏杆", "Vertical Bars", "可连线开启的金属竖栏杆",             "Mechanism-linkable vertical metal bars"},
    {4, BlueprintKind::Furniture, 39, 1, 1, 0, false, "地栏杆", "Floor Bars",    "可连线开启的地面金属栏杆",           "Mechanism-linkable floor metal bars"},
    {4, BlueprintKind::Furniture, 28, 1, 1, 0, false, "笼子",   "Cage",          "关押囚犯或猛兽，可连线开启",         "Holds prisoners or beasts; mechanism-linkable"},
    {4, BlueprintKind::Furniture, 27, 1, 1, 0, false, "铁链",   "Chain",         "拴系看门犬或审讯囚犯的束缚链",       "Restraint for guard animals or prisoners"},
    {4, BlueprintKind::Furniture, 25, 1, 1, 0, false, "支柱",   "Support",       "承托顶板，连线拉动后可引发塌方",     "Holds up ceilings; triggers cave-in when pulled"},
    {4, BlueprintKind::Furniture, 16, 1, 1, 0, false, "玻璃窗", "Glass Window",  "透光隔断的玻璃窗",                   "Light-passing glass window partition"},
    {4, BlueprintKind::Furniture, 17, 1, 1, 0, false, "宝石窗", "Gem Window",    "以切割宝石镶嵌的华丽彩窗",           "Ornate window crafted from cut gems"},

    // 5: 农田道路桥梁
    {5, BlueprintKind::FarmPlot,  4,  3, 3, 0, true, "农田",   "Farm Plot",  "无需建材，可拖拽框选开垦农田",           "No material needed; drag to size farm plot"},
    {5, BlueprintKind::RoadDirt,  20, 3, 3, 0, true, "土路",   "Dirt Road",  "无需建材，铺设防杂木生长的土路",         "No material needed; prevents tree growth"},
    {5, BlueprintKind::RoadPaved, 21, 3, 3, 0, true, "铺石路", "Paved Road", "铺砌石砖或石材的宽阔大道",               "Paved road built with stone or blocks"},
    {5, BlueprintKind::Bridge,    19, 3, 1, 0, true, "吊桥",   "Bridge",     "可调尺寸与收放方向的升降/伸缩吊桥",     "Resizable raising or retracting drawbridge"},

    // 6: 陷阱攻城 (df::trap_type / df::siegeengine_type)
    {6, BlueprintKind::Trap,        0, 1, 1, 0, false, "拉杆",     "Lever",          "核心手动触发器，连线控制吊桥闸门",             "Manual trigger linked to bridges and gates"},
    {6, BlueprintKind::Trap,        1, 1, 1, 0, false, "压力板",   "Pressure Plate", "踩踏或液位变化时自动触发连线目标",             "Triggers linked buildings on weight or fluid"},
    {6, BlueprintKind::Trap,        2, 1, 1, 0, false, "笼陷阱",   "Cage Trap",      "生擒入侵者与野兽的捕笼陷阱",                   "Captures invaders and beasts alive"},
    {6, BlueprintKind::Trap,        3, 1, 1, 0, false, "落石陷阱", "Stone-Fall Trap","触发后砸落巨石重创敌军",                       "Drops a boulder onto triggered hostiles"},
    {6, BlueprintKind::Trap,        4, 1, 1, 0, false, "武器陷阱", "Weapon Trap",    "装配锋利兵器的致命通道陷阱",                   "Lethal corridor trap armed with weapons"},
    {6, BlueprintKind::Trap,        5, 1, 1, 0, false, "轨道站",   "Track Stop",     "可调摩擦阻力与自动倾倒方向的矿车停靠站",       "Minecart stop with adjustable friction and dump"},
    {6, BlueprintKind::SiegeEngine, 0, 3, 3, 0, false, "投石机",   "Catapult",       "抛射巨石轰击远程目标 (按 R 旋转)",             "Hurls boulders at distant targets (R to rotate)"},
    {6, BlueprintKind::SiegeEngine, 1, 3, 3, 0, false, "弩炮",     "Ballista",       "发射重型攻城巨箭贯穿敌阵 (按 R 旋转)",         "Fires heavy piercing bolts (R to rotate)"},
    {6, BlueprintKind::SiegeEngine, 2, 1, 1, 0, false, "射箭机",   "Bolt Thrower",   "连发弩矢压制冲锋敌军 (按 R 旋转)",             "Rapid-fire crossbow emplacement (R to rotate)"},

    // 7: 机械动力 (df::building_type)
    {7, BlueprintKind::Mechanical, 40, 1, 1, 0, false, "齿轮组",     "Gear Assembly",   "动力传导枢纽，可连线离合通断",           "Power junction; linkable clutch to engage/disengage"},
    {7, BlueprintKind::Mechanical, 41, 3, 1, 0, false, "水平传动轴", "Horizontal Axle", "水平跨格传输机械动力 (按 R 旋转)",       "Transfers mechanical power horizontally (R to rotate)"},
    {7, BlueprintKind::Mechanical, 42, 1, 1, 0, false, "垂直传动轴", "Vertical Axle",   "跨 Z 层上下传输机械动力",                "Transfers mechanical power between Z-levels"},
    {7, BlueprintKind::Mechanical, 43, 3, 1, 0, false, "水车",       "Water Wheel",     "借水流提供充沛机械动力 (按 R 旋转)",     "Generates power from flowing water (R to rotate)"},
    {7, BlueprintKind::Mechanical, 44, 3, 3, 0, false, "风车",       "Windmill",        "在地表借助风力输出机械动力",             "Generates surface mechanical power from wind"},
    {7, BlueprintKind::Mechanical, 33, 1, 2, 0, false, "螺旋水泵",   "Screw Pump",      "抽水/泵送岩浆与净化水源 (按 R 旋转)",    "Pumps water/magma and purifies water (R to rotate)"},
    {7, BlueprintKind::Mechanical, 50, 1, 3, 0, false, "滚筒输送带", "Rollers",         "借助动力自动推动矿车前行 (按 R 旋转)",   "Powered rollers propelling minecarts (R to rotate)"},
};

const char* bridgeDirLabel(int32_t dir, bool en) noexcept {
    switch (static_cast<BridgeDirection>(dir)) {
        case BridgeDirection::Retracting: return uiText(en, "伸缩",     "Retracting");
        case BridgeDirection::Left:       return uiText(en, "向左升起", "Raise West");
        case BridgeDirection::Right:      return uiText(en, "向右升起", "Raise East");
        case BridgeDirection::Up:         return uiText(en, "向上升起", "Raise North");
        case BridgeDirection::Down:       return uiText(en, "向下降起", "Raise South");
    }
    return uiText(en, "向左升起", "Raise West");
}

const char* cardinalDirLabel(int32_t dir, bool en) noexcept {
    switch (dir & 3) {
        case 0: return uiText(en, "向北", "North");
        case 1: return uiText(en, "向东", "East");
        case 2: return uiText(en, "向南", "South");
        case 3: return uiText(en, "向西", "West");
    }
    return uiText(en, "向北", "North");
}

const char* screwPumpDirLabel(int32_t dir, bool en) noexcept {
    switch (dir & 3) {
        case 0: return uiText(en, "从北取水", "Pump from N");
        case 1: return uiText(en, "从东取水", "Pump from E");
        case 2: return uiText(en, "从南取水", "Pump from S");
        case 3: return uiText(en, "从西取水", "Pump from W");
    }
    return uiText(en, "从北取水", "Pump from N");
}

const char* rollersDirLabel(int32_t dir, bool en) noexcept {
    switch (dir & 3) {
        case 0: return uiText(en, "北→南推送", "Push N→S");
        case 1: return uiText(en, "东→西推送", "Push E→W");
        case 2: return uiText(en, "南→北推送", "Push S→N");
        case 3: return uiText(en, "西→东推送", "Push W→E");
    }
    return uiText(en, "北→南推送", "Push N→S");
}

const char* blueprintDirLabel(const BlueprintSpec& spec, bool en) noexcept {
    if (spec.kind == BlueprintKind::Bridge) {
        return bridgeDirLabel(spec.direction, en);
    }
    if (spec.kind == BlueprintKind::SiegeEngine) {
        return cardinalDirLabel(spec.direction, en);
    }
    if (spec.kind == BlueprintKind::Mechanical) {
        if (spec.subtype == 41 || spec.subtype == 43) {
            return spec.direction == 0 ? uiText(en, "东西水平", "E-W Horiz.")
                                       : uiText(en, "南北垂直", "N-S Vert.");
        }
        if (spec.subtype == 33) {
            return screwPumpDirLabel(spec.direction, en);
        }
        if (spec.subtype == 50) {
            return rollersDirLabel(spec.direction, en);
        }
    }
    return nullptr;
}

const char* trackDumpDirLabel(TrackDumpDir dir, bool en) noexcept {
    switch (dir) {
        case TrackDumpDir::None:  return uiText(en, "不倾倒",   "No Dump");
        case TrackDumpDir::North: return uiText(en, "向北倾倒", "Dump N");
        case TrackDumpDir::South: return uiText(en, "向南倾倒", "Dump S");
        case TrackDumpDir::East:  return uiText(en, "向东倾倒", "Dump E");
        case TrackDumpDir::West:  return uiText(en, "向西倾倒", "Dump W");
    }
    return uiText(en, "不倾倒", "No Dump");
}

const char* blockedReasonLabel(std::string_view key, bool en) noexcept {
    if (key == "out_of_bounds") return uiText(en, "超出地图边界", "Out of map bounds");
    if (key == "unexplored")    return uiText(en, "未探索区域",   "Unexplored area");
    if (key == "blocked_tile")  return uiText(en, "地形被阻挡",   "Tile blocked");
    if (key == "no_support")    return uiText(en, "缺乏承重支撑", "No structural support");
    if (key == "needs_magma")   return uiText(en, "需要岩浆邻接", "Requires magma");
    if (key == "no_material")   return uiText(en, "缺少可用建材", "No suitable material");
    return uiText(en, "此处无法建造", "Cannot build here");
}

const char* itemTypeKeyLabel(std::string_view key, bool en) noexcept {
    if (key == "BOULDER")    return uiText(en, "原石",   "Boulder");
    if (key == "BLOCKS")     return uiText(en, "砖块",   "Blocks");
    if (key == "WOOD")       return uiText(en, "原木",   "Wood");
    if (key == "BAR")        return uiText(en, "金属锭", "Bars");
    if (key == "BED")        return uiText(en, "床",     "Bed");
    if (key == "DOOR")       return uiText(en, "门",     "Door");
    if (key == "TRAPPARTS")  return uiText(en, "机关",   "Mechanisms");
    if (key == "CHAIR")      return uiText(en, "座椅",   "Chair");
    if (key == "TABLE")      return uiText(en, "餐桌",   "Table");
    if (key == "BOX")        return uiText(en, "箱子",   "Box");
    if (key == "CABINET")    return uiText(en, "衣柜",   "Cabinet");
    if (key == "COFFIN")     return uiText(en, "棺材",   "Coffin");
    if (key == "FLOODGATE")  return uiText(en, "闸门",   "Floodgate");
    if (key == "HATCH_COVER")return uiText(en, "舱口盖", "Hatch Cover");
    if (key == "GRATE")      return uiText(en, "格栅",   "Grate");
    if (key == "CAGE")       return uiText(en, "笼子",   "Cage");
    if (key == "CHAIN")      return uiText(en, "锁链",   "Chain");
    if (key == "STATUE")     return uiText(en, "雕像",   "Statue");
    if (key == "SLAB")       return uiText(en, "石碑",   "Slab");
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

const char* linkTargetTypeLabel(std::string_view key, bool en) noexcept {
    if (key == "Bridge")       return uiText(en, "吊桥",     "Bridge");
    if (key == "Door")         return uiText(en, "房门",     "Door");
    if (key == "Floodgate")    return uiText(en, "水闸门",   "Floodgate");
    if (key == "Hatch")        return uiText(en, "舱口盖",   "Hatch");
    if (key == "GrateWall")    return uiText(en, "墙格栅",   "Wall Grate");
    if (key == "GrateFloor")   return uiText(en, "地格栅",   "Floor Grate");
    if (key == "BarsVertical") return uiText(en, "竖栏杆",   "Vertical Bars");
    if (key == "BarsFloor")    return uiText(en, "地栏杆",   "Floor Bars");
    if (key == "Cage")         return uiText(en, "笼子",     "Cage");
    if (key == "Chain")        return uiText(en, "铁链",     "Chain");
    if (key == "Support")      return uiText(en, "支柱",     "Support");
    if (key == "GearAssembly") return uiText(en, "齿轮组",   "Gear Assembly");
    if (key == "Weapon")       return uiText(en, "穿刺尖刺", "Upright Spike");
    return uiText(en, "受控建筑", "Linked Building");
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
        matchesTextOrPinyin(entry.desc, query) ||
        matchesTextOrPinyin(entry.en_desc, query)) {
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
        ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.accent_container);
        ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent_container);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);
        pushed_colors = 4;
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, palette.surface_container);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.surface_container_high);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.outline_subtle);
        pushed_colors = 3;
    }
}

ImU32 withAlpha(const ImVec4& c, float a) noexcept {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(a, 0.0f, 1.0f)));
}

ImFont* resolveFont(ImFont* preferred) noexcept {
    return (preferred != nullptr) ? preferred : ImGui::GetFont();
}

size_t nextUtf8Boundary(std::string_view sv, size_t pos) noexcept {
    if (pos >= sv.size()) {
        return sv.size();
    }
    ++pos;
    while (pos < sv.size() && (static_cast<unsigned char>(sv[pos]) & 0xC0u) == 0x80u) {
        ++pos;
    }
    return pos;
}

std::string ellipsizeText(ImFont* font, float font_sz, std::string_view text, float max_w) {
    if (text.empty() || max_w <= 2.0f) {
        return {};
    }
    if (font == nullptr) {
        return std::string(text);
    }
    if (font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x <= max_w) {
        return std::string(text);
    }
    constexpr std::string_view kEll = "...";
    const float ell_w = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, kEll.data(), kEll.data() + kEll.size()).x;
    if (ell_w >= max_w) {
        return {};
    }
    const float budget = max_w - ell_w;
    size_t best = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t next = nextUtf8Boundary(text, pos);
        if (font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text.data(), text.data() + next).x > budget) {
            break;
        }
        best = next;
        pos = next;
    }
    std::string out(text.substr(0, best));
    out.append(kEll);
    return out;
}

const DesignationDef* findDesignationDef(DesignationTool tool) noexcept {
    for (const auto& def : kDesignationDefs) {
        if (def.tool == tool) {
            return &def;
        }
    }
    return nullptr;
}

const DesignationDef* firstDesignationInCategory(uint8_t cat) noexcept {
    for (const auto& def : kDesignationDefs) {
        if (def.category == cat) {
            return &def;
        }
    }
    return &kDesignationDefs[0];
}

const BlueprintCatalogEntry* findBlueprintEntry(const BlueprintSpec& spec) noexcept {
    if (spec.custom_type >= 0) {
        return nullptr;
    }
    for (const auto& entry : kBlueprintCatalog) {
        if (entry.kind == spec.kind && entry.subtype == spec.subtype) {
            return &entry;
        }
    }
    return nullptr;
}

int countBlueprintsInCategory(uint8_t cat) noexcept {
    int count = 0;
    for (const auto& entry : kBlueprintCatalog) {
        if (entry.category == cat) {
            ++count;
        }
    }
    return count;
}

bool isMagmaBlueprint(BlueprintKind kind, int32_t subtype) noexcept {
    if (kind == BlueprintKind::Workshop && subtype == 6) {
        return true; // Magma Forge
    }
    if (kind == BlueprintKind::Furnace && (subtype == 4 || subtype == 5 || subtype == 6)) {
        return true; // Magma Smelter / Magma Glass Furnace / Magma Kiln
    }
    return false;
}

ImU32 blueprintStatusDotColor(BlueprintKind kind, int32_t subtype, const ThemePalette& palette) noexcept {
    if (isMagmaBlueprint(kind, subtype)) {
        return palette.col_crisis;
    }
    if (M6ConstructionDock::blueprintRequiresMaterial(kind)) {
        return palette.col_warning;
    }
    return palette.col_healthy;
}

ItemZoneSpriteId materialSpriteForGroup(const MaterialCandidateGroup& g) noexcept {
    if (g.economic_warning) {
        return ItemZoneSpriteId::ItemOreEconomic;
    }
    const std::string_view k(g.item_type_key);
    if (k == "BOULDER" || k == "MILLSTONE" || k == "QUERN") return ItemZoneSpriteId::ItemBoulder;
    if (k == "BLOCKS")                                      return ItemZoneSpriteId::ItemBlocks;
    if (k == "WOOD")                                        return ItemZoneSpriteId::ItemWood;
    if (k == "BAR" || k == "ANVIL")                         return ItemZoneSpriteId::ItemBar;
    if (k == "TRAPPARTS")                                   return ItemZoneSpriteId::ItemCrafts;
    if (k == "BED" || k == "TABLE" || k == "CHAIR" || k == "BOX" ||
        k == "CABINET" || k == "COFFIN" || k == "STATUE" || k == "SLAB" ||
        k == "DOOR" || k == "FLOODGATE" || k == "HATCH_COVER" ||
        k == "GRATE" || k == "CAGE" || k == "CHAIN") {
        return ItemZoneSpriteId::ItemFurniture;
    }
    if (k == "GEM" || k == "ROUGH" || k == "SMALLGEM")      return ItemZoneSpriteId::ItemGem;
    if (k == "CLOTH")                                       return ItemZoneSpriteId::ItemCloth;
    if (k == "SKIN_TANNED")                                 return ItemZoneSpriteId::ItemLeather;
    if (k == "WEAPON")                                      return ItemZoneSpriteId::ItemWeapon;
    if (k == "ARMOR")                                       return ItemZoneSpriteId::ItemArmor;
    return ItemZoneSpriteId::ItemBlocks;
}

BuildingSpriteId buildingSpriteForLinkTarget(std::string_view key) noexcept {
    if (key == "Bridge")       return BuildingSpriteId::Bridge;
    if (key == "Door")         return BuildingSpriteId::DoorDoor;
    if (key == "Floodgate")    return BuildingSpriteId::DoorFloodgate;
    if (key == "Hatch")        return BuildingSpriteId::DoorHatch;
    if (key == "GrateWall")    return BuildingSpriteId::DoorWallGrate;
    if (key == "GrateFloor")   return BuildingSpriteId::DoorFloorGrate;
    if (key == "BarsVertical") return BuildingSpriteId::DoorVertBars;
    if (key == "BarsFloor")    return BuildingSpriteId::DoorFloorBars;
    if (key == "Cage")         return BuildingSpriteId::DoorCage;
    if (key == "Chain")        return BuildingSpriteId::DoorChain;
    if (key == "Support")      return BuildingSpriteId::DoorSupport;
    if (key == "GearAssembly") return BuildingSpriteId::MechGear;
    if (key == "Weapon")       return BuildingSpriteId::TrapWeapon;
    if (key == "TrackStop")    return BuildingSpriteId::TrapTrackStop;
    return BuildingSpriteId::MechGear;
}

void drawFramedBuildingArt(ImDrawList* dl,
                           ImVec2 p0,
                           float sz,
                           BuildingSpriteId sprite,
                           IconId fallback_icon,
                           const IconAtlas& icons,
                           const ThemePalette& palette,
                           float scale) {
    const ImVec2 p1(p0.x + sz, p0.y + sz);
    const float r = palette.radius_card;
    dl->AddRectFilled(p0, p1, palette.col_surface, r);
    const float pad = std::max(3.0f, 4.0f * scale);
    const ImVec2 a0(p0.x + pad, p0.y + pad);
    const ImVec2 a1(p1.x - pad, p1.y - pad);
    if (sprite != BuildingSpriteId::Count) {
        icons.drawBuildingIcon(dl, sprite, a0, a1, IM_COL32_WHITE);
    } else if (fallback_icon != IconId::Count) {
        icons.drawIcon(dl, fallback_icon, a0, a1, palette.col_text_primary);
    }
    dl->AddRect(p0, p1, palette.col_brass_rim, r, 0, 1.5f);
    dl->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f),
                ImVec2(p1.x + 1.0f, p1.y + 1.0f),
                withAlpha(palette.outline_strong, 0.72f),
                r + 0.5f,
                0,
                1.0f);
}

void drawDirArrow(ImDrawList* dl,
                  ImVec2 center,
                  float half_len,
                  float dx,
                  float dy,
                  ImU32 col,
                  float scale,
                  bool double_headed = false) {
    const float thick = std::max(1.5f, 1.8f * scale);
    const float head = std::max(4.0f, 4.8f * scale);
    const ImVec2 tip(center.x + dx * half_len, center.y + dy * half_len);
    const ImVec2 tail(center.x - dx * half_len, center.y - dy * half_len);
    dl->AddLine(tail, tip, col, thick);
    const float px = -dy;
    const float py = dx;
    dl->AddLine(tip, ImVec2(tip.x - dx * head + px * head * 0.65f, tip.y - dy * head + py * head * 0.65f), col, thick);
    dl->AddLine(tip, ImVec2(tip.x - dx * head - px * head * 0.65f, tip.y - dy * head - py * head * 0.65f), col, thick);
    if (double_headed) {
        dl->AddLine(tail, ImVec2(tail.x + dx * head + px * head * 0.65f, tail.y + dy * head + py * head * 0.65f), col, thick);
        dl->AddLine(tail, ImVec2(tail.x + dx * head - px * head * 0.65f, tail.y + dy * head - py * head * 0.65f), col, thick);
    }
}

void drawFootprintDiagram(ImDrawList* dl,
                          ImVec2 p0,
                          float box_sz,
                          const BlueprintSpec& spec,
                          bool resizable,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          float scale) {
    const ImVec2 p1(p0.x + box_sz, p0.y + box_sz);
    dl->AddRectFilled(p0, p1, palette.col_surface, palette.radius_card);
    dl->AddRect(p0, p1, palette.col_outline_subtle, palette.radius_card, 0, 1.0f);

    const int32_t w = std::max<int32_t>(1, spec.width);
    const int32_t h = std::max<int32_t>(1, spec.height);
    const int32_t cols = std::min<int32_t>(w, 5);
    const int32_t rows = std::min<int32_t>(h, 5);

    const float pad = 5.0f * scale;
    const float gap = std::max(1.5f, 2.0f * scale);
    const float inner = std::max(10.0f, box_sz - pad * 2.0f);
    const float cell = std::min((inner - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols),
                                (inner - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows));
    const float grid_w = cell * static_cast<float>(cols) + gap * static_cast<float>(cols - 1);
    const float grid_h = cell * static_cast<float>(rows) + gap * static_cast<float>(rows - 1);
    const float gx0 = p0.x + (box_sz - grid_w) * 0.5f;
    const float gy0 = p0.y + (box_sz - grid_h) * 0.5f;

    const ImU32 tile_fill = withAlpha(palette.accent_container, 0.94f);
    const ImU32 tile_rim = palette.col_outline_strong;
    for (int32_t r = 0; r < rows; ++r) {
        for (int32_t c = 0; c < cols; ++c) {
            const float x0 = gx0 + static_cast<float>(c) * (cell + gap);
            const float y0 = gy0 + static_cast<float>(r) * (cell + gap);
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + cell, y0 + cell), tile_fill, 1.0f);
            dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + cell, y0 + cell), tile_rim, 1.0f, 0, 1.0f);
        }
    }

    // 朝向 / 倾倒方向矢量叠加指示
    const ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float arrow_r = std::min(grid_w, grid_h) * 0.34f + 3.0f * scale;
    const ImU32 arrow_col = palette.col_accent_primary;

    if (spec.kind == BlueprintKind::Bridge) {
        switch (static_cast<BridgeDirection>(spec.direction)) {
            case BridgeDirection::Retracting: {
                const float r = std::max(4.0f, 5.5f * scale);
                const float t = std::max(1.5f, 1.8f * scale);
                dl->AddLine(ImVec2(center.x - r, center.y - r), ImVec2(center.x + r, center.y + r), arrow_col, t);
                dl->AddLine(ImVec2(center.x + r, center.y - r), ImVec2(center.x - r, center.y + r), arrow_col, t);
                break;
            }
            case BridgeDirection::Left:  drawDirArrow(dl, center, arrow_r, -1.0f, 0.0f, arrow_col, scale); break;
            case BridgeDirection::Right: drawDirArrow(dl, center, arrow_r,  1.0f, 0.0f, arrow_col, scale); break;
            case BridgeDirection::Up:    drawDirArrow(dl, center, arrow_r,  0.0f,-1.0f, arrow_col, scale); break;
            case BridgeDirection::Down:  drawDirArrow(dl, center, arrow_r,  0.0f, 1.0f, arrow_col, scale); break;
        }
    } else if (spec.kind == BlueprintKind::SiegeEngine) {
        switch (spec.direction & 3) {
            case 0: drawDirArrow(dl, center, arrow_r,  0.0f,-1.0f, arrow_col, scale); break;
            case 1: drawDirArrow(dl, center, arrow_r,  1.0f, 0.0f, arrow_col, scale); break;
            case 2: drawDirArrow(dl, center, arrow_r,  0.0f, 1.0f, arrow_col, scale); break;
            case 3: drawDirArrow(dl, center, arrow_r, -1.0f, 0.0f, arrow_col, scale); break;
        }
    } else if (spec.kind == BlueprintKind::Mechanical) {
        if (spec.subtype == 41 || spec.subtype == 43) {
            if (spec.direction == 0) {
                drawDirArrow(dl, center, arrow_r, 1.0f, 0.0f, arrow_col, scale, true);
            } else {
                drawDirArrow(dl, center, arrow_r, 0.0f, 1.0f, arrow_col, scale, true);
            }
        } else if (spec.subtype == 33) {
            switch (spec.direction & 3) {
                case 0: drawDirArrow(dl, center, arrow_r,  0.0f,-1.0f, arrow_col, scale); break;
                case 1: drawDirArrow(dl, center, arrow_r,  1.0f, 0.0f, arrow_col, scale); break;
                case 2: drawDirArrow(dl, center, arrow_r,  0.0f, 1.0f, arrow_col, scale); break;
                case 3: drawDirArrow(dl, center, arrow_r, -1.0f, 0.0f, arrow_col, scale); break;
            }
        } else if (spec.subtype == 50) {
            switch (spec.direction & 3) {
                case 0: drawDirArrow(dl, center, arrow_r,  0.0f, 1.0f, arrow_col, scale); break;
                case 1: drawDirArrow(dl, center, arrow_r, -1.0f, 0.0f, arrow_col, scale); break;
                case 2: drawDirArrow(dl, center, arrow_r,  0.0f,-1.0f, arrow_col, scale); break;
                case 3: drawDirArrow(dl, center, arrow_r,  1.0f, 0.0f, arrow_col, scale); break;
            }
        }
    } else if (spec.kind == BlueprintKind::Trap && spec.subtype == 5 &&
               spec.track_stop_dump != TrackDumpDir::None) {
        switch (spec.track_stop_dump) {
            case TrackDumpDir::North: drawDirArrow(dl, center, arrow_r,  0.0f,-1.0f, arrow_col, scale); break;
            case TrackDumpDir::South: drawDirArrow(dl, center, arrow_r,  0.0f, 1.0f, arrow_col, scale); break;
            case TrackDumpDir::East:  drawDirArrow(dl, center, arrow_r,  1.0f, 0.0f, arrow_col, scale); break;
            case TrackDumpDir::West:  drawDirArrow(dl, center, arrow_r, -1.0f, 0.0f, arrow_col, scale); break;
            case TrackDumpDir::None:  break;
        }
    }

    ImFont* cap_font = resolveFont(fonts.captionFont());
    if (cap_font != nullptr) {
        char dim_buf[24];
        std::snprintf(dim_buf, sizeof(dim_buf), resizable ? "%d×%d*" : "%d×%d",
                      static_cast<int>(w), static_cast<int>(h));
        const float csz = cap_font->FontSize * 0.92f;
        const ImVec2 tsz = cap_font->CalcTextSizeA(csz, FLT_MAX, 0.0f, dim_buf);
        dl->AddText(cap_font, csz,
                    ImVec2(p0.x + (box_sz - tsz.x) * 0.5f, p1.y + 2.0f * scale),
                    palette.col_text_secondary, dim_buf);
    }
}

float calcSmallButtonWidth(const char* label) {
    const ImVec2 txt = ImGui::CalcTextSize(label, nullptr, true);
    return txt.x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

float calcCheckboxWidth(const char* label) {
    const ImVec2 txt = ImGui::CalcTextSize(label, nullptr, true);
    const float square_sz = ImGui::GetFrameHeight();
    return square_sz + (txt.x > 0.0f ? (ImGui::GetStyle().ItemInnerSpacing.x + txt.x) : 0.0f);
}

float calcFilterChipWidth(const char* label, float scale, bool has_icon) {
    const char* text = (label != nullptr) ? label : "";
    const float icon_sz = 13.0f * scale;
    const float gap = (has_icon && text[0] != '\0') ? (5.0f * scale) : 0.0f;
    const float pad_x = 10.0f * scale;
    return pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + ImGui::CalcTextSize(text).x;
}

float calcTextWidth(const char* text) {
    return ImGui::CalcTextSize(text, nullptr, true).x;
}

struct FlowRow {
    float min_x = 0.0f;
    float max_x = 0.0f;
    bool has_item = false;

    FlowRow(float row_min_x, float row_max_x, bool already_started = false) noexcept
        : min_x(row_min_x), max_x(row_max_x), has_item(already_started) {}

    bool place(float item_w, float gap_x) {
        if (has_item) {
            const float prev_max_x = ImGui::GetItemRectMax().x;
            if (prev_max_x + gap_x + item_w <= max_x + 0.5f) {
                ImGui::SameLine(0.0f, gap_x);
                return true;
            }
            ImGui::SetCursorScreenPos(ImVec2(min_x, ImGui::GetCursorScreenPos().y));
        }
        has_item = true;
        return false;
    }
};

float estimateBlueprintParamsHeight(bool has_active_bp,
                                    const BlueprintSpec& bp,
                                    float scale,
                                    bool en,
                                    float max_width,
                                    float spacing_y) {
    const float frame_h = ImGui::GetFrameHeight();
    const float btn_h = ImGui::GetTextLineHeight();
    float cur_x = 0.0f;
    float cur_row_h = 0.0f;
    float total_h = 0.0f;
    bool has_row = false;

    auto addItem = [&](float item_w, float item_h, float gap_x) {
        if (!has_row) {
            has_row = true;
            cur_x = item_w;
            cur_row_h = item_h;
        } else if (cur_x + gap_x + item_w <= max_width + 0.5f) {
            cur_x += gap_x + item_w;
            cur_row_h = std::max(cur_row_h, item_h);
        } else {
            total_h += cur_row_h + spacing_y;
            cur_x = item_w;
            cur_row_h = item_h;
        }
    };

    if (has_active_bp) {
        if (bp.kind == BlueprintKind::FarmPlot ||
            bp.kind == BlueprintKind::RoadDirt ||
            bp.kind == BlueprintKind::RoadPaved ||
            bp.kind == BlueprintKind::Bridge) {
            const char* size_lbl = uiText(en, "尺寸:", "Size:");
            char w_buf[16];
            char h_buf[16];
            std::snprintf(w_buf, sizeof(w_buf), "W%d", static_cast<int>(bp.width));
            std::snprintf(h_buf, sizeof(h_buf), "H%d", static_cast<int>(bp.height));
            const float w_group_w = calcTextWidth(size_lbl) + 3.0f * scale +
                                    calcSmallButtonWidth("-##BpWDec") + 2.0f * scale +
                                    calcTextWidth(w_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##BpWInc");
            const float h_group_w = calcSmallButtonWidth("-##BpHDec") + 2.0f * scale +
                                    calcTextWidth(h_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##BpHInc");
            if (w_group_w + 4.0f * scale + h_group_w <= max_width + 0.5f) {
                addItem(w_group_w + 4.0f * scale + h_group_w, btn_h, 10.0f * scale);
            } else {
                addItem(w_group_w, btn_h, 10.0f * scale);
                addItem(h_group_w, btn_h, 4.0f * scale);
            }
        }

        if (bp.kind == BlueprintKind::Bridge) {
            char dir_btn[64];
            std::snprintf(dir_btn, sizeof(dir_btn),
                          uiText(en, "方向:%s [R]##BpRot", "Dir: %s [R]##BpRot"),
                          bridgeDirLabel(bp.direction, en));
            addItem(calcSmallButtonWidth(dir_btn), btn_h, 8.0f * scale);
        } else if (bp.kind == BlueprintKind::SiegeEngine ||
                   (bp.kind == BlueprintKind::Mechanical &&
                    (bp.subtype == 33 || bp.subtype == 41 ||
                     bp.subtype == 43 || bp.subtype == 50))) {
            const char* dir_txt = blueprintDirLabel(bp, en);
            char dir_btn[64];
            std::snprintf(dir_btn, sizeof(dir_btn),
                          uiText(en, "朝向:%s [R]##BpRot", "Facing: %s [R]##BpRot"),
                          dir_txt != nullptr ? dir_txt : "");
            addItem(calcSmallButtonWidth(dir_btn), btn_h, 8.0f * scale);
            if (bp.kind == BlueprintKind::Mechanical &&
                (bp.subtype == 41 || bp.subtype == 50)) {
                const bool horiz = (bp.subtype == 41)
                    ? (bp.direction == 0)
                    : ((bp.direction & 1) == 1);
                const int32_t len_val = horiz ? bp.width : bp.height;
                char len_buf[16];
                std::snprintf(len_buf, sizeof(len_buf), uiText(en, "长%d", "L%d"), static_cast<int>(len_val));
                const float len_w = calcSmallButtonWidth("-##LenDec") + 2.0f * scale +
                                    calcTextWidth(len_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##LenInc");
                addItem(len_w, btn_h, 6.0f * scale);
            }
        } else if (bp.kind == BlueprintKind::Trap && bp.subtype == 5) {
            char fr_btn[48];
            std::snprintf(fr_btn, sizeof(fr_btn),
                          uiText(en, "摩擦:%d##TsFric", "Friction: %d##TsFric"),
                          static_cast<int>(bp.track_stop_friction));
            addItem(calcSmallButtonWidth(fr_btn), btn_h, 8.0f * scale);
            char dp_btn[48];
            std::snprintf(dp_btn, sizeof(dp_btn), "%s##TsDump", trackDumpDirLabel(bp.track_stop_dump, en));
            addItem(calcSmallButtonWidth(dp_btn), btn_h, 4.0f * scale);
        }
    }

    const char* auto_lbl = uiText(en, "就近自动选材", "Auto Closest Material");
    const char* pick_lbl = uiText(en, "指定材料…", "Pick Material...");
    addItem(calcCheckboxWidth(auto_lbl), frame_h, 8.0f * scale);
    addItem(calcSmallButtonWidth(pick_lbl), btn_h, 8.0f * scale);

    if (has_row) {
        total_h += cur_row_h;
    }
    return total_h;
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
    last_icons_ = nullptr;
    desig_category_ = DesigCategory::DigStairs;
    designation_priority_ = 4;
    auto_mine_veins_ = false;
    bp_category_ = BlueprintCategory::Terrain;
    bp_search_.fill('\0');
    recent_blueprints_.clear();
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

void M6ConstructionDock::recordRecentBlueprint(const BlueprintSpec& spec, const std::string& label) {
    if (spec.kind == BlueprintKind::None) {
        return;
    }
    for (auto it = recent_blueprints_.begin(); it != recent_blueprints_.end(); ++it) {
        if (it->kind == spec.kind &&
            it->subtype == spec.subtype &&
            it->custom_type == spec.custom_type) {
            recent_blueprints_.erase(it);
            break;
        }
    }
    RecentBlueprintRef ref{};
    ref.kind = spec.kind;
    ref.subtype = spec.subtype;
    ref.custom_type = spec.custom_type;
    ref.width = spec.width;
    ref.height = spec.height;
    ref.direction = spec.direction;
    ref.label = label;
    recent_blueprints_.insert(recent_blueprints_.begin(), std::move(ref));
    if (recent_blueprints_.size() > kMaxRecentBlueprints) {
        recent_blueprints_.resize(kMaxRecentBlueprints);
    }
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
                    status_banner_msg_ = fp.blocked_reason_key.empty() ? std::string("cannot_place") : fp.blocked_reason_key;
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
    const std::shared_ptr<const Phase7ConstructionSnapshot>& construction,
    bool en) const {
    if (active_blueprint_.custom_type < 0) {
        for (const auto& entry : kBlueprintCatalog) {
            if (entry.kind == active_blueprint_.kind && entry.subtype == active_blueprint_.subtype) {
                return uiText(en, entry.zh_name, entry.en_name);
            }
        }
    }
    if (en && active_blueprint_.custom_type >= 0 && construction != nullptr) {
        for (const auto& cb : construction->custom_buildings) {
            if (cb.custom_type == active_blueprint_.custom_type) {
                return cb.raw_name.empty() ? cb.code : cb.raw_name;
            }
        }
    }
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
    return uiText(en, "蓝图", "Blueprint");
}

void M6ConstructionDock::renderPreviewCanvas(const ImVec2& display_size,
                                             float scale,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ThemePalette& palette,
                                             bool english_ui) const {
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
            const ImVec2 p1(bx + txt_sz.x + pad.x * 2.0f + 3.0f * scale, by + txt_sz.y + pad.y * 2.0f);
            dl->AddRectFilled(p0, p1, palette.col_surface_low, palette.radius_card);
            dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f * scale, p1.y), accent_col, palette.radius_card, ImDrawFlags_RoundCornersLeft);
            dl->AddRect(p0, p1, palette.col_outline_strong, palette.radius_card, 0, 1.4f * scale);
            dl->AddText(ImVec2(p0.x + pad.x + 3.0f * scale, p0.y + pad.y), palette.col_text_primary, text);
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
                    const bool en = english_ui;
                    dl->AddRect(ImVec2(box_min_x, box_min_y), ImVec2(box_max_x, box_max_y), rim_col, 2.0f * scale, 0, 2.0f * scale);
                    char info[128];
                    const int32_t w = max_x - min_x + 1;
                    const int32_t h = max_y - min_y + 1;
                    if (auto_mine_veins_) {
                        std::snprintf(info, sizeof(info),
                                      uiText(en, "%s %d×%d · 优先级 %d · 追踪矿脉",
                                                 "%s %d×%d · Priority %d · Auto-Mine Veins"),
                                      designationToolLabel(active_designation_, en),
                                      static_cast<int>(w), static_cast<int>(h),
                                      static_cast<int>(designation_priority_));
                    } else {
                        std::snprintf(info, sizeof(info),
                                      uiText(en, "%s %d×%d · 优先级 %d",
                                                 "%s %d×%d · Priority %d"),
                                      designationToolLabel(active_designation_, en),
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
                    const bool en = english_ui;
                    const bool overall_ok = (fp == nullptr || fp->can_place);
                    dl->AddRect(ImVec2(box_min_x, box_min_y), ImVec2(box_max_x, box_max_y),
                                overall_ok ? ok_rim : bad_rim, 2.0f * scale, 0, 2.0f * scale);
                    const std::string name = activeBlueprintDisplayName(snapshot.construction, en);
                    char info[192];
                    const char* dir_lbl = blueprintDirLabel(spec, en);
                    if (fp != nullptr && !fp->can_place && !fp->blocked_reason_key.empty()) {
                        std::snprintf(info, sizeof(info), "%s %d×%d · %s",
                                      name.c_str(), static_cast<int>(w), static_cast<int>(h),
                                      blockedReasonLabel(fp->blocked_reason_key, en));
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
                                      const IconAtlas& icons,
                                      std::vector<UiCommand>& out_commands,
                                      ImVec2* out_pos,
                                      ImVec2* out_size) {
    if (!drawer_open_) {
        return false;
    }

    last_icons_ = &icons;
    const bool en = i18n.isEnglishUi();

    const float avail_w = std::max(320.0f, display_size.x - 16.0f * scale);
    const float drawer_w = std::min(avail_w, std::max(720.0f * scale, display_size.x * 0.78f));
    const float avail_h = std::max(160.0f * scale, display_size.y - top_bar_h - bottom_reserve - 16.0f * scale);
    const float drawer_h = std::min(avail_h, std::max(160.0f * scale, std::min(340.0f * scale, avail_h * 0.64f)));
    const float bottom_y = display_size.y - bottom_reserve - 6.0f * scale;

    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, bottom_y), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(drawer_w, drawer_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiConstructionDock", nullptr, kM6WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        // 顶部主标签栏：挖掘与地形 / 蓝图建造 / 机关与轨道（带定制图标 + 胶囊态）
        const ImGuiStyle& style = ImGui::GetStyle();
        const float content_min_x = ImGui::GetCursorPosX();
        const float content_max_x = ImGui::GetWindowContentRegionMax().x;
        const float top_row_y = ImGui::GetCursorPosY();
        const float close_w = ImGui::CalcTextSize("×##CloseM6", nullptr, true).x + style.FramePadding.x * 2.0f;
        const float close_x = std::max(content_min_x, content_max_x - close_w);
        const float top_row_limit_x = std::max(content_min_x, close_x - 8.0f * scale);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "建造工坊", "Build & Designate"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        bool on_top_row = true;
        float last_right_x = ImGui::GetItemRectMax().x - wp.x;

        const float tab_gap = 6.0f * scale;
        const float chip_icon_sz = 13.0f * scale;
        const float chip_icon_gap = 5.0f * scale;
        const float chip_pad_x = 10.0f * scale;
        auto calcMainTabWidth = [&](const char* lbl) -> float {
            const float text_w = ImGui::CalcTextSize(lbl).x;
            return chip_pad_x * 2.0f + chip_icon_sz + (lbl[0] != '\0' ? chip_icon_gap : 0.0f) + text_w;
        };

        auto renderMainTabBtn = [&](const char* lbl, M6Tab tab, IconId icon) {
            const float limit_x = on_top_row ? top_row_limit_x : content_max_x;
            const float tab_w = calcMainTabWidth(lbl);
            if (last_right_x + tab_gap + tab_w <= limit_x) {
                ImGui::SameLine(0.0f, tab_gap);
            } else {
                on_top_row = false;
            }
            if (filterChip(lbl, lbl, active_tab_ == tab, palette, scale, icon, &icons)) {
                openTab(tab);
            }
            last_right_x = ImGui::GetItemRectMax().x - wp.x;
        };

        renderMainTabBtn(uiText(en, "挖掘与地形 [B]", "Designations [B]"), M6Tab::Designation, IconId::Dig);
        renderMainTabBtn(uiText(en, "蓝图建造 [V]", "Build [V]"), M6Tab::Blueprint, IconId::Build);
        renderMainTabBtn(uiText(en, "机关与轨道 [M]", "Mechanisms & Tracks [M]"), M6Tab::Mechanisms, IconId::Mechanism);

        if (hasActiveTool()) {
            char active_buf[256];
            ImVec4 active_col = palette.healthy;
            if (hasActiveDesignationTool()) {
                active_col = palette.warning;
                std::snprintf(active_buf, sizeof(active_buf),
                              en ? "Active: %s (P%d)" : "激活: %s (P%d)",
                              designationToolLabel(active_designation_, en),
                              static_cast<int>(designation_priority_));
            } else {
                const std::string name = activeBlueprintDisplayName(snapshot.construction, en);
                std::snprintf(active_buf, sizeof(active_buf),
                              en ? "Active: %s (%d×%d)" : "激活: %s (%d×%d)",
                              name.c_str(),
                              static_cast<int>(active_blueprint_.width),
                              static_cast<int>(active_blueprint_.height));
            }

            const char* exit_lbl = uiText(en, "退出工具", "Exit Tool");
            const float exit_w = ImGui::CalcTextSize(exit_lbl, nullptr, true).x + style.FramePadding.x * 2.0f;
            const float active_gap = 10.0f * scale;
            const float exit_gap = 6.0f * scale;
            const float active_text_w = ImGui::CalcTextSize(active_buf).x;
            const float active_group_w = active_text_w + exit_gap + exit_w;
            const float limit_x = on_top_row ? top_row_limit_x : content_max_x;

            if (last_right_x + active_gap + active_group_w <= limit_x) {
                ImGui::SameLine(0.0f, active_gap);
                ImGui::TextColored(active_col, "%s", active_buf);
            } else {
                on_top_row = false;
                const float max_text_w = std::max(24.0f * scale, (content_max_x - content_min_x) - exit_gap - exit_w);
                const std::string disp_active = ellipsizeText(ImGui::GetFont(), ImGui::GetFontSize(), active_buf, max_text_w);
                ImGui::TextColored(active_col, "%s", disp_active.c_str());
            }
            ImGui::SameLine(0.0f, exit_gap);
            if (ImGui::SmallButton(exit_lbl)) {
                clearActiveTool();
            }
            last_right_x = ImGui::GetItemRectMax().x - wp.x;
        }

        if (!status_banner_msg_.empty()) {
            char banner_buf[256];
            std::snprintf(banner_buf, sizeof(banner_buf),
                          en ? "Cannot place: %s" : "无法放置：%s",
                          blockedReasonLabel(status_banner_msg_, en));
            const float banner_gap = 8.0f * scale;
            const float banner_w = ImGui::CalcTextSize(banner_buf).x;
            const float limit_x = on_top_row ? top_row_limit_x : content_max_x;
            if (last_right_x + banner_gap + banner_w <= limit_x) {
                ImGui::SameLine(0.0f, banner_gap);
                ImGui::TextColored(palette.crisis, "%s", banner_buf);
            } else {
                on_top_row = false;
                const float max_banner_w = std::max(24.0f * scale, content_max_x - content_min_x);
                const std::string disp_banner = ellipsizeText(ImGui::GetFont(), ImGui::GetFontSize(), banner_buf, max_banner_w);
                ImGui::TextColored(palette.crisis, "%s", disp_banner.c_str());
            }
            last_right_x = ImGui::GetItemRectMax().x - wp.x;
        }

        const ImVec2 after_header_cursor = ImGui::GetCursorPos();
        const float close_y = top_row_y + std::max(0.0f, (24.0f * scale - ImGui::GetFontSize()) * 0.5f);
        ImGui::SetCursorPos(ImVec2(close_x, close_y));
        if (ImGui::SmallButton("×##CloseM6")) {
            closeDrawer();
        }
        ImGui::SetCursorPos(ImVec2(content_min_x, std::max(after_header_cursor.y, ImGui::GetCursorPosY())));

        ImGui::Separator();

        switch (active_tab_) {
            case M6Tab::Designation:
                renderDesignationTab(scale, en, fonts, palette, icons);
                break;
            case M6Tab::Blueprint:
                renderBlueprintTab(scale, snapshot, hovered_tile, config, i18n, fonts, palette, icons);
                break;
            case M6Tab::Mechanisms:
                renderMechanismsTab(scale, snapshot, hovered_tile, config, i18n, palette, icons, out_commands);
                break;
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

void M6ConstructionDock::renderDesignationPreviewCard(ImVec2 p0,
                                                      ImVec2 p1,
                                                      float scale,
                                                      bool en,
                                                      const FontManager& fonts,
                                                      const ThemePalette& palette,
                                                      const IconAtlas& icons) const {
    const float card_w = p1.x - p0.x;
    const float card_h = p1.y - p0.y;
    if (card_w < 80.0f * scale || card_h < 60.0f * scale) {
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawCardSection(dl, p0, p1, palette, scale, true);
    drawParchmentGrainOverlay(dl, p0, p1, palette, IM_COL32(255, 255, 255, 34));
    dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 2.0f),
                ImVec2(p1.x - 2.0f, p0.y + 2.0f),
                withAlpha(palette.brass_rim, 0.78f),
                1.0f);

    const DesignationDef* def = findDesignationDef(active_designation_);
    const bool is_active = (def != nullptr);
    if (def == nullptr) {
        def = firstDesignationInCategory(static_cast<uint8_t>(desig_category_));
    }

    const float pad = 10.0f * scale;
    const float inner_w = std::max(40.0f, card_w - pad * 2.0f);
    const float inner_h = std::max(40.0f, card_h - pad * 2.0f);
    const float art_sz = std::clamp(inner_h * 0.44f, 52.0f * scale, 76.0f * scale);

    ImGui::PushClipRect(p0, p1, true);

    const ImVec2 art_p0(p0.x + pad, p0.y + pad);
    drawFramedBuildingArt(dl,
                          art_p0,
                          art_sz,
                          buildingSpriteForDesignation(def->tool),
                          IconId::Dig,
                          icons,
                          palette,
                          scale);

    ImFont* title_font = resolveFont(fonts.titleFont());
    ImFont* body_font = resolveFont(fonts.bodyFont());
    ImFont* cap_font = resolveFont(fonts.captionFont());
    const float title_sz = (title_font != nullptr) ? title_font->FontSize : (17.0f * scale);
    const float body_sz = (body_font != nullptr) ? body_font->FontSize : (14.0f * scale);
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);

    const float info_x = art_p0.x + art_sz + 10.0f * scale;
    const float info_w = std::max(24.0f, p1.x - pad - info_x);
    float info_y = art_p0.y + 1.0f * scale;

    const char* primary_name = uiText(en, def->zh_label, def->en_label);
    if (title_font != nullptr) {
        const std::string t = ellipsizeText(title_font, title_sz, primary_name, info_w);
        dl->AddText(title_font, title_sz, ImVec2(info_x, info_y), palette.col_text_primary, t.c_str());
        info_y += title_sz + 2.0f * scale;
    }
    if (!en && cap_font != nullptr) {
        const std::string sub = ellipsizeText(cap_font, cap_sz, def->en_label, info_w);
        dl->AddText(cap_font, cap_sz, ImVec2(info_x, info_y), palette.col_text_secondary, sub.c_str());
        info_y += cap_sz + 4.0f * scale;
    } else {
        info_y += 3.0f * scale;
    }

    // 优先级印章与追踪矿脉状态微标
    if (cap_font != nullptr) {
        ImGui::PushFont(cap_font);
        char prio_buf[32];
        std::snprintf(prio_buf, sizeof(prio_buf),
                      uiText(en, "优先级 P%d", "Priority P%d"),
                      static_cast<int>(designation_priority_));
        ImVec2 pill_sz{};
        const ImU32 prio_col = is_active ? palette.col_accent_primary : palette.col_brass_rim;
        drawStatusPill(dl, ImVec2(info_x, info_y), prio_buf, prio_col, palette, scale, &pill_sz);

        float next_bx = info_x + pill_sz.x + 5.0f * scale;
        const char* state_txt = is_active ? uiText(en, "已激活", "Active") : uiText(en, "预览", "Preview");
        const float state_w = ImGui::CalcTextSize(state_txt).x + 12.0f * scale;
        if (next_bx + state_w <= p1.x - pad) {
            drawStatusPill(dl,
                           ImVec2(next_bx, info_y),
                           state_txt,
                           is_active ? palette.col_healthy : palette.col_outline_subtle,
                           palette,
                           scale);
        }
        if (auto_mine_veins_ && info_y + pill_sz.y + 4.0f * scale + pill_sz.y <= art_p0.y + art_sz + 2.0f * scale) {
            drawStatusPill(dl,
                           ImVec2(info_x, info_y + pill_sz.y + 4.0f * scale),
                           uiText(en, "自动追踪矿脉", "Auto-Mine Veins"),
                           palette.col_warning,
                           palette,
                           scale);
        }
        ImGui::PopFont();
    }

    const float div_y = art_p0.y + art_sz + 8.0f * scale;
    dl->AddLine(ImVec2(p0.x + pad, div_y), ImVec2(p1.x - pad, div_y), palette.col_outline_subtle, 1.0f);

    // 完整功能说明
    const float desc_y = div_y + 7.0f * scale;
    const char* tip_txt = uiText(en, def->tip, def->en_tip);
    if (body_font != nullptr) {
        dl->AddText(body_font, body_sz, ImVec2(p0.x + pad, desc_y), palette.col_text_primary,
                    tip_txt, nullptr, inner_w);
    }

    // 底部操作提示条（左键拖拽 / 右键退出）
    const float hint_h = std::max(24.0f * scale, cap_sz + 10.0f * scale);
    const ImVec2 hp0(p0.x + pad, p1.y - pad - hint_h);
    const ImVec2 hp1(p1.x - pad, p1.y - pad);
    if (hp0.y > desc_y + body_sz + 4.0f * scale) {
        dl->AddRectFilled(hp0, hp1, palette.col_surface, palette.radius_control);
        dl->AddRect(hp0, hp1, palette.col_outline_subtle, palette.radius_control, 0, 1.0f);
        if (cap_font != nullptr) {
            const char* hint_txt = uiText(en,
                                          "左键拖拽地图框选 · 右键 / Esc 退出",
                                          "Left-drag on map · Right-click / Esc to exit");
            const std::string h_str = ellipsizeText(cap_font, cap_sz, hint_txt, (hp1.x - hp0.x) - 12.0f * scale);
            dl->AddText(cap_font, cap_sz,
                        ImVec2(hp0.x + 6.0f * scale, hp0.y + (hint_h - cap_sz) * 0.5f),
                        palette.col_text_secondary, h_str.c_str());
        }
    }

    ImGui::PopClipRect();
}

void M6ConstructionDock::renderDesignationTab(float scale,
                                              bool en,
                                              const FontManager& fonts,
                                              const ThemePalette& palette,
                                              const IconAtlas& icons) {
    // 分类胶囊 + 1..7 优先级 + 自动追踪矿脉
    struct DesigCatDef {
        DesigCategory cat;
        const char* label;
        const char* en_label;
        IconId icon;
    };
    static constexpr DesigCatDef kCats[] = {
        {DesigCategory::DigStairs,    "挖掘阶梯", "Dig & Stairs",   IconId::Dig},
        {DesigCategory::GatherModify, "采集修饰", "Gather & Carve", IconId::Wood},
        {DesigCategory::Traffic,      "通道权重", "Traffic",        IconId::Layers},
        {DesigCategory::Items,        "物品标记", "Items",          IconId::Stocks},
        {DesigCategory::Erase,        "擦除标记", "Erase",          IconId::Clear},
    };
    const float row_min_x = ImGui::GetCursorScreenPos().x;
    const float row_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    FlowRow flow(row_min_x, row_max_x);

    for (size_t i = 0; i < std::size(kCats); ++i) {
        const char* cat_lbl = uiText(en, kCats[i].label, kCats[i].en_label);
        flow.place(calcFilterChipWidth(cat_lbl, scale, true), 5.0f * scale);
        if (filterChip(cat_lbl, cat_lbl, desig_category_ == kCats[i].cat, palette, scale, kCats[i].icon, &icons)) {
            desig_category_ = kCats[i].cat;
        }
    }

    const char* prio_lbl = uiText(en, "优先级:", "Priority:");
    float prio_group_w = calcTextWidth(prio_lbl);
    for (int32_t p = 1; p <= 7; ++p) {
        char p_lbl[16];
        std::snprintf(p_lbl, sizeof(p_lbl), "%d##Prio%d", static_cast<int>(p), static_cast<int>(p));
        prio_group_w += 2.5f * scale + calcSmallButtonWidth(p_lbl);
    }
    flow.place(prio_group_w, 12.0f * scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(palette.text_secondary, "%s", prio_lbl);
    for (int32_t p = 1; p <= 7; ++p) {
        char p_lbl[16];
        std::snprintf(p_lbl, sizeof(p_lbl), "%d##Prio%d", static_cast<int>(p), static_cast<int>(p));
        flow.place(calcSmallButtonWidth(p_lbl), 2.5f * scale);
        int pushed = 0;
        drawPillButtonColor(designation_priority_ == p, palette, pushed);
        if (ImGui::SmallButton(p_lbl)) {
            designation_priority_ = p;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    const char* vein_lbl = uiText(en, "自动追踪矿脉", "Auto-Mine Veins");
    flow.place(calcCheckboxWidth(vein_lbl), 10.0f * scale);
    ImGui::Checkbox(vein_lbl, &auto_mine_veins_);

    ImGui::Spacing();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool wide_two_col = (avail.x >= 680.0f * scale);
    const float gap = 8.0f * scale;
    const float left_w = wide_two_col ? std::floor((avail.x - gap) * 0.68f) : 0.0f;
    const float right_w = wide_two_col ? std::max(160.0f * scale, avail.x - gap - left_w) : 0.0f;
    const float pane_h = std::max(40.0f, avail.y);
    const ImVec2 split_origin = ImGui::GetCursorScreenPos();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M6DesigPane", ImVec2(left_w, pane_h), ImGuiChildFlags_Borders)) {
        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float card_w = 84.0f * scale;
        const float card_h = 78.0f * scale;
        const float card_gap = 6.0f * scale;
        const int cols = std::max(1, static_cast<int>(std::floor((avail_x + card_gap) / (card_w + card_gap))));
        int idx = 0;
        for (const auto& def : kDesignationDefs) {
            if (def.category != static_cast<uint8_t>(desig_category_)) {
                continue;
            }
            if (idx % cols != 0) {
                ImGui::SameLine(0.0f, card_gap);
            }
            const bool active = (active_designation_ == def.tool);
            const char* tool_lbl = uiText(en, def.zh_label, def.en_label);

            VisualCardSpec spec{};
            spec.label = tool_lbl;
            spec.building_sprite = buildingSpriteForDesignation(def.tool);
            spec.active = active;
            if (def.tool == DesignationTool::EraseDesignation) {
                spec.has_status_dot = true;
                spec.status_dot_col = palette.col_crisis;
            }
            spec.size = ImVec2(card_w, card_h);

            if (visualCardTile(tool_lbl, spec, icons, fonts, palette, scale)) {
                if (active) {
                    active_designation_ = DesignationTool::None;
                } else {
                    active_designation_ = def.tool;
                    active_blueprint_ = {};
                    active_blueprint_label_.clear();
                    closeMaterialPicker();
                }
            }
            ImGui::LogText("%s\n", tool_lbl);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uiText(en, "%s\n左键在地图拖拽框选执行 · 右键或 Esc 退出",
                                             "%s\nLeft-drag on map to apply · Right-click or Esc to exit"),
                                  uiText(en, def.tip, def.en_tip));
            }
            ++idx;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (wide_two_col) {
        const ImVec2 card_p0(split_origin.x + left_w + gap, split_origin.y);
        const ImVec2 card_p1(card_p0.x + right_w, card_p0.y + pane_h);
        ImGui::SetCursorScreenPos(card_p0);
        ImGui::BeginGroup();
        renderDesignationPreviewCard(card_p0, card_p1, scale, en, fonts, palette, icons);
        ImGui::SetCursorScreenPos(ImVec2(card_p0.x, card_p1.y));
        ImGui::Dummy(ImVec2(right_w, 0.0f));
        ImGui::EndGroup();
    }
}

void M6ConstructionDock::renderBlueprintParamControls(float scale,
                                                      bool en,
                                                      const FortressSnapshot& snapshot,
                                                      const WorldCoord& hovered_tile,
                                                      const ThemePalette& palette,
                                                      float max_width,
                                                      bool stacked_layout) {
    const bool can_pick_mat = hasActiveBlueprintTool() && blueprintRequiresMaterial(active_blueprint_.kind);
    auto openPickerAction = [&]() {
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
    };

    const float row_min_x = ImGui::GetCursorScreenPos().x;
    const float row_max_x = row_min_x + max_width;
    FlowRow flow(row_min_x, row_max_x, !stacked_layout);

    auto renderBlueprintSpecificControls = [&]() {
        if (!hasActiveBlueprintTool()) {
            return;
        }

        if (active_blueprint_.kind == BlueprintKind::FarmPlot ||
            active_blueprint_.kind == BlueprintKind::RoadDirt ||
            active_blueprint_.kind == BlueprintKind::RoadPaved ||
            active_blueprint_.kind == BlueprintKind::Bridge) {
            const char* size_lbl = uiText(en, "尺寸:", "Size:");
            char w_buf[16];
            char h_buf[16];
            std::snprintf(w_buf, sizeof(w_buf), "W%d", static_cast<int>(active_blueprint_.width));
            std::snprintf(h_buf, sizeof(h_buf), "H%d", static_cast<int>(active_blueprint_.height));
            const float w_group_w = calcTextWidth(size_lbl) + 3.0f * scale +
                                    calcSmallButtonWidth("-##BpWDec") + 2.0f * scale +
                                    calcTextWidth(w_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##BpWInc");
            const float h_group_w = calcSmallButtonWidth("-##BpHDec") + 2.0f * scale +
                                    calcTextWidth(h_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##BpHInc");
            if (w_group_w + 4.0f * scale + h_group_w <= max_width + 0.5f) {
                flow.place(w_group_w + 4.0f * scale + h_group_w, 10.0f * scale);
            } else {
                flow.place(w_group_w, 10.0f * scale);
            }
            if (!stacked_layout) {
                ImGui::AlignTextToFramePadding();
            }
            ImGui::TextColored(palette.text_secondary, "%s", size_lbl);
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::SmallButton("-##BpWDec")) active_blueprint_.width = std::max<int32_t>(1, active_blueprint_.width - 1);
            ImGui::SameLine(0.0f, 2.0f * scale);
            ImGui::Text("%s", w_buf);
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("+##BpWInc")) active_blueprint_.width = std::min<int32_t>(30, active_blueprint_.width + 1);
            flow.place(h_group_w, 4.0f * scale);
            if (ImGui::SmallButton("-##BpHDec")) active_blueprint_.height = std::max<int32_t>(1, active_blueprint_.height - 1);
            ImGui::SameLine(0.0f, 2.0f * scale);
            ImGui::Text("%s", h_buf);
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("+##BpHInc")) active_blueprint_.height = std::min<int32_t>(30, active_blueprint_.height + 1);
        }

        if (active_blueprint_.kind == BlueprintKind::Bridge) {
            char dir_btn[64];
            std::snprintf(dir_btn, sizeof(dir_btn),
                          uiText(en, "方向:%s [R]##BpRot", "Dir: %s [R]##BpRot"),
                          bridgeDirLabel(active_blueprint_.direction, en));
            flow.place(calcSmallButtonWidth(dir_btn), 8.0f * scale);
            if (ImGui::SmallButton(dir_btn)) {
                rotateActiveBlueprint();
            }
        } else if (active_blueprint_.kind == BlueprintKind::SiegeEngine ||
                   (active_blueprint_.kind == BlueprintKind::Mechanical &&
                    (active_blueprint_.subtype == 33 || active_blueprint_.subtype == 41 ||
                     active_blueprint_.subtype == 43 || active_blueprint_.subtype == 50))) {
            const char* dir_txt = blueprintDirLabel(active_blueprint_, en);
            char dir_btn[64];
            std::snprintf(dir_btn, sizeof(dir_btn),
                          uiText(en, "朝向:%s [R]##BpRot", "Facing: %s [R]##BpRot"),
                          dir_txt != nullptr ? dir_txt : "");
            flow.place(calcSmallButtonWidth(dir_btn), 8.0f * scale);
            if (ImGui::SmallButton(dir_btn)) {
                rotateActiveBlueprint();
            }
            if (active_blueprint_.kind == BlueprintKind::Mechanical &&
                (active_blueprint_.subtype == 41 || active_blueprint_.subtype == 50)) {
                const bool horiz = (active_blueprint_.subtype == 41)
                    ? (active_blueprint_.direction == 0)
                    : ((active_blueprint_.direction & 1) == 1);
                int32_t& len_ref = horiz ? active_blueprint_.width : active_blueprint_.height;
                char len_buf[16];
                std::snprintf(len_buf, sizeof(len_buf), uiText(en, "长%d", "L%d"), static_cast<int>(len_ref));
                const float len_w = calcSmallButtonWidth("-##LenDec") + 2.0f * scale +
                                    calcTextWidth(len_buf) + 2.0f * scale +
                                    calcSmallButtonWidth("+##LenInc");
                flow.place(len_w, 6.0f * scale);
                if (ImGui::SmallButton("-##LenDec")) len_ref = std::max<int32_t>(1, len_ref - 1);
                ImGui::SameLine(0.0f, 2.0f * scale);
                ImGui::Text("%s", len_buf);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton("+##LenInc")) len_ref = std::min<int32_t>(10, len_ref + 1);
            }
        } else if (active_blueprint_.kind == BlueprintKind::Trap && active_blueprint_.subtype == 5) {
            // TrackStop 初始摩擦与倾倒方向配置
            char fr_btn[48];
            std::snprintf(fr_btn, sizeof(fr_btn),
                          uiText(en, "摩擦:%d##TsFric", "Friction: %d##TsFric"),
                          static_cast<int>(active_blueprint_.track_stop_friction));
            flow.place(calcSmallButtonWidth(fr_btn), 8.0f * scale);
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
            char dp_btn[48];
            std::snprintf(dp_btn, sizeof(dp_btn), "%s##TsDump", trackDumpDirLabel(active_blueprint_.track_stop_dump, en));
            flow.place(calcSmallButtonWidth(dp_btn), 4.0f * scale);
            if (ImGui::SmallButton(dp_btn)) {
                const uint8_t next = static_cast<uint8_t>((static_cast<uint8_t>(active_blueprint_.track_stop_dump) + 1u) % 5u);
                active_blueprint_.track_stop_dump = static_cast<TrackDumpDir>(next);
            }
        }
    };

    const char* auto_lbl = uiText(en, "就近自动选材", "Auto Closest Material");
    const char* pick_lbl = uiText(en, "指定材料…", "Pick Material...");

    if (!stacked_layout) {
        // 窄屏顶部工具栏流式自动换行布局
        flow.place(calcCheckboxWidth(auto_lbl), 10.0f * scale);
        ImGui::Checkbox(auto_lbl, &auto_closest_material_);
        flow.place(calcSmallButtonWidth(pick_lbl), 8.0f * scale);
        ImGui::BeginDisabled(!can_pick_mat);
        if (ImGui::SmallButton(pick_lbl)) {
            openPickerAction();
        }
        ImGui::EndDisabled();
        renderBlueprintSpecificControls();
    } else {
        // 宽屏右侧详情预览卡内「参数与建材」流式换行分组
        renderBlueprintSpecificControls();
        flow.place(calcCheckboxWidth(auto_lbl), 8.0f * scale);
        ImGui::Checkbox(auto_lbl, &auto_closest_material_);
        flow.place(calcSmallButtonWidth(pick_lbl), 8.0f * scale);
        ImGui::BeginDisabled(!can_pick_mat);
        if (ImGui::SmallButton(pick_lbl)) {
            openPickerAction();
        }
        ImGui::EndDisabled();
    }
}

void M6ConstructionDock::renderBlueprintPreviewCard(ImVec2 p0,
                                                    ImVec2 p1,
                                                    float scale,
                                                    bool en,
                                                    const FortressSnapshot& snapshot,
                                                    const WorldCoord& hovered_tile,
                                                    const I18nManager& i18n,
                                                    GlossaryMode eff_mode,
                                                    const FontManager& fonts,
                                                    const ThemePalette& palette,
                                                    const IconAtlas& icons) {
    const float card_w = p1.x - p0.x;
    const float card_h = p1.y - p0.y;
    if (card_w < 120.0f * scale || card_h < 64.0f * scale) {
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawCardSection(dl, p0, p1, palette, scale, true);
    drawParchmentGrainOverlay(dl, p0, p1, palette, IM_COL32(255, 255, 255, 34));
    dl->AddLine(ImVec2(p0.x + 2.0f, p0.y + 2.0f),
                ImVec2(p1.x - 2.0f, p0.y + 2.0f),
                withAlpha(palette.brass_rim, 0.78f),
                1.0f);

    const bool tight_card = (card_h < 135.0f * scale);
    const float pad = tight_card ? (5.0f * scale) : (9.0f * scale);
    const float inner_w = std::max(60.0f, card_w - pad * 2.0f);
    const float inner_h = std::max(40.0f, card_h - pad * 2.0f);

    ImFont* title_font = resolveFont(fonts.titleFont());
    ImFont* cap_font = resolveFont(fonts.captionFont());
    const float title_sz = (title_font != nullptr) ? title_font->FontSize : (17.0f * scale);
    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);

    // 严格预算总可用高度：先核算必显参数区实际占用高度，确保每个参数与选材按钮严格 <= p1.y
    const float base_spacing_y = ImGui::GetStyle().ItemSpacing.y;
    const float param_spacing_y = tight_card ? std::min(base_spacing_y, 3.0f * scale) : base_spacing_y;
    const float params_est_h = estimateBlueprintParamsHeight(
        hasActiveBlueprintTool(), active_blueprint_, scale, en, inner_w, param_spacing_y);
    const float params_reserve = params_est_h + 2.0f * scale;
    const float div_gap_above = tight_card ? (3.0f * scale) : (5.0f * scale);
    const float div_gap_below = tight_card ? (3.0f * scale) : (5.0f * scale);
    const float header_budget = inner_h - params_reserve - div_gap_above - div_gap_below;
    const float max_params_top_y = std::max(p0.y + pad, p1.y - pad - params_reserve);

    ImGui::PushClipRect(p0, p1, true);

    float params_top_y = max_params_top_y;

    if (hasActiveBlueprintTool()) {
        const BlueprintCatalogEntry* entry = findBlueprintEntry(active_blueprint_);
        const CustomBuildingDefItem* custom_cb = nullptr;
        if (active_blueprint_.custom_type >= 0 && snapshot.construction != nullptr) {
            for (const auto& cb : snapshot.construction->custom_buildings) {
                if (cb.custom_type == active_blueprint_.custom_type) {
                    custom_cb = &cb;
                    break;
                }
            }
        }

        std::string main_name;
        std::string sub_name;
        std::string desc_text;
        if (entry != nullptr) {
            main_name = uiText(en, entry->zh_name, entry->en_name);
            if (!en) {
                sub_name = entry->en_name;
            }
            desc_text = uiText(en, entry->desc, entry->en_desc);
        } else if (custom_cb != nullptr) {
            main_name = svToStr(i18n.translateTerm(
                custom_cb->raw_name.empty() ? std::string_view(custom_cb->code) : std::string_view(custom_cb->raw_name),
                eff_mode));
            sub_name = custom_cb->raw_name.empty() ? custom_cb->code : custom_cb->raw_name;
            if (main_name == sub_name) {
                sub_name = uiText(en, "自定义建筑", "Custom Building");
            }
            desc_text = custom_cb->is_furnace
                ? uiText(en, "模组或扩展定义的自定义冶炼熔炉", "Custom furnace defined by fortress raws")
                : uiText(en, "模组或扩展定义的自定义生产车间", "Custom workshop defined by fortress raws");
        } else {
            main_name = activeBlueprintDisplayName(snapshot.construction, en);
        }

        const bool magma = isMagmaBlueprint(active_blueprint_.kind, active_blueprint_.subtype);
        const bool req_mat = blueprintRequiresMaterial(active_blueprint_.kind);
        const char* badge_txt = magma
            ? uiText(en, "需岩浆", "Magma")
            : (req_mat ? uiText(en, "需建材", "Material") : uiText(en, "免建材", "No Mat"));
        const ImU32 badge_col = blueprintStatusDotColor(active_blueprint_.kind, active_blueprint_.subtype, palette);

        if (header_budget >= 44.0f * scale) {
            // 标准/紧凑双栏头部：44–64*scale 图标与名称横排，仅在剩余高度充足时绘制占地示意图与一句话说明
            const float desc_need = (!desc_text.empty() && cap_font != nullptr) ? (cap_sz + 4.0f * scale) : 0.0f;
            const bool show_desc = (desc_need > 0.0f) && (header_budget - desc_need >= 44.0f * scale);
            const float art_avail_h = show_desc ? (header_budget - desc_need) : header_budget;
            const float art_sz = std::clamp(art_avail_h, 44.0f * scale, 64.0f * scale);

            const float max_diag_h = art_avail_h - cap_sz - 3.0f * scale;
            const float diagram_sz = std::clamp(max_diag_h, 30.0f * scale, std::min(52.0f * scale, art_sz));
            const bool show_diagram = (max_diag_h >= 30.0f * scale) &&
                                      (inner_w >= art_sz + diagram_sz + 88.0f * scale);

            const ImVec2 art_p0(p0.x + pad, p0.y + pad);
            drawFramedBuildingArt(dl,
                                  art_p0,
                                  art_sz,
                                  buildingSpriteForBlueprint(active_blueprint_.kind, active_blueprint_.subtype),
                                  IconId::Build,
                                  icons,
                                  palette,
                                  scale);

            const float diag_x = p1.x - pad - diagram_sz;
            if (show_diagram) {
                const bool resizable = (entry != nullptr) ? entry->resizable : isActiveBlueprintResizable();
                drawFootprintDiagram(dl, ImVec2(diag_x, p0.y + pad), diagram_sz, active_blueprint_, resizable, fonts, palette, scale);
            }

            const float mid_x = art_p0.x + art_sz + 8.0f * scale;
            const float mid_right = show_diagram ? (diag_x - 8.0f * scale) : (p1.x - pad);
            const float mid_w = std::max(28.0f, mid_right - mid_x);
            const float header_bottom_y = art_p0.y + art_sz;
            float mid_y = art_p0.y + 1.0f * scale;

            if (title_font != nullptr) {
                const std::string t = ellipsizeText(title_font, title_sz, main_name, mid_w);
                dl->AddText(title_font, title_sz, ImVec2(mid_x, mid_y), palette.col_text_primary, t.c_str());
                mid_y += title_sz + 2.0f * scale;
            }
            if (!sub_name.empty() && cap_font != nullptr && mid_y + cap_sz + 14.0f * scale <= header_bottom_y) {
                const std::string s = ellipsizeText(cap_font, cap_sz, sub_name, mid_w);
                dl->AddText(cap_font, cap_sz, ImVec2(mid_x, mid_y), palette.col_text_secondary, s.c_str());
                mid_y += cap_sz + 3.0f * scale;
            } else {
                mid_y += 2.0f * scale;
            }
            if (cap_font != nullptr && mid_y + cap_sz + 4.0f * scale <= header_bottom_y + 2.0f * scale) {
                ImGui::PushFont(cap_font);
                drawStatusPill(dl, ImVec2(mid_x, mid_y), badge_txt, badge_col, palette, scale);
                ImGui::PopFont();
            }

            float cur_y = art_p0.y + art_sz;
            if (show_diagram) {
                cur_y = std::max(cur_y, p0.y + pad + diagram_sz + cap_sz + 2.0f * scale);
            }
            if (show_desc) {
                cur_y += 3.0f * scale;
                const std::string d = ellipsizeText(cap_font, cap_sz, desc_text, inner_w);
                dl->AddText(cap_font, cap_sz, ImVec2(p0.x + pad, cur_y), palette.col_text_secondary, d.c_str());
                cur_y += cap_sz;
            }

            const float div_y = std::min(cur_y + div_gap_above, max_params_top_y - div_gap_below);
            dl->AddLine(ImVec2(p0.x + pad, div_y), ImVec2(p1.x - pad, div_y), palette.col_outline_subtle, 1.0f);
            params_top_y = std::min(div_y + div_gap_below, max_params_top_y);
        } else if (header_budget >= 16.0f * scale) {
            // 极紧凑头部：小图标 + 单行主名横排，省去占地网格与扩展说明，优先保障下方参数按钮全部可见
            const float art_sz = std::clamp(header_budget, 16.0f * scale, 44.0f * scale);
            const ImVec2 art_p0(p0.x + pad, p0.y + pad);
            drawFramedBuildingArt(dl,
                                  art_p0,
                                  art_sz,
                                  buildingSpriteForBlueprint(active_blueprint_.kind, active_blueprint_.subtype),
                                  IconId::Build,
                                  icons,
                                  palette,
                                  scale);

            const float mid_x = art_p0.x + art_sz + 6.0f * scale;
            float title_max_w = std::max(24.0f, (p1.x - pad) - mid_x);
            if (cap_font != nullptr) {
                ImGui::PushFont(cap_font);
                const float badge_w = ImGui::CalcTextSize(badge_txt).x + 14.0f * scale;
                const float badge_h = cap_sz + 4.0f * scale;
                if (title_max_w >= badge_w + 48.0f * scale && art_sz >= badge_h) {
                    const float bx = p1.x - pad - badge_w;
                    const float by = art_p0.y + (art_sz - badge_h) * 0.5f;
                    drawStatusPill(dl, ImVec2(bx, by), badge_txt, badge_col, palette, scale);
                    title_max_w = std::max(24.0f, bx - mid_x - 6.0f * scale);
                }
                ImGui::PopFont();
            }
            if (title_font != nullptr) {
                const float eff_sz = std::min(title_sz, std::max(cap_sz, art_sz - 2.0f * scale));
                const std::string t = ellipsizeText(title_font, eff_sz, main_name, title_max_w);
                dl->AddText(title_font,
                            eff_sz,
                            ImVec2(mid_x, art_p0.y + std::max(0.0f, (art_sz - eff_sz) * 0.5f)),
                            palette.col_text_primary,
                            t.c_str());
            }

            const float div_y = std::min(art_p0.y + art_sz + div_gap_above, max_params_top_y - div_gap_below);
            dl->AddLine(ImVec2(p0.x + pad, div_y), ImVec2(p1.x - pad, div_y), palette.col_outline_subtle, 1.0f);
            params_top_y = std::min(div_y + div_gap_below, max_params_top_y);
        } else {
            params_top_y = max_params_top_y;
        }
    } else {
        // 未选中蓝图时的轻量引导占位（同样遵守总高度预算）
        if (header_budget >= 20.0f * scale) {
            const float emblem_sz = std::clamp(header_budget, 20.0f * scale, 46.0f * scale);
            const ImVec2 ep0(p0.x + pad, p0.y + pad);
            drawFramedBuildingArt(dl, ep0, emblem_sz, BuildingSpriteId::Count, IconId::Build, icons, palette, scale);

            const float tx = ep0.x + emblem_sz + 8.0f * scale;
            const float tw = std::max(40.0f, p1.x - pad - tx);
            float ty = ep0.y + 1.0f * scale;
            if (title_font != nullptr) {
                const float eff_sz = std::min(title_sz, std::max(cap_sz, emblem_sz - 2.0f * scale));
                const std::string t = ellipsizeText(title_font, eff_sz, uiText(en, "建筑工作台", "Building Workbench"), tw);
                dl->AddText(title_font, eff_sz, ImVec2(tx, ty), palette.col_text_primary, t.c_str());
                ty += eff_sz + 3.0f * scale;
            }
            if (cap_font != nullptr && ty + cap_sz <= p0.y + pad + header_budget) {
                const char* guide = uiText(en,
                                           "点选左侧蓝图卡片查看占地、朝向与说明，再在地图左键放置。",
                                           "Pick a blueprint card on the left to inspect footprint & facing, then click map.");
                dl->AddText(cap_font, cap_sz, ImVec2(tx, ty), palette.col_text_secondary, guide, nullptr, tw);
            }

            // 图例三色圆点说明（仅在剩余高度充足时绘制）
            const float legend_y = std::max(ep0.y + emblem_sz + 6.0f * scale, ty + cap_sz * 2.2f + 4.0f * scale);
            if (cap_font != nullptr && legend_y + cap_sz <= p0.y + pad + header_budget) {
                struct LegendItem {
                    ImU32 col;
                    const char* zh;
                    const char* en;
                };
                const LegendItem kLeg[3] = {
                    {palette.col_crisis,  "岩浆",   "Magma"},
                    {palette.col_warning, "需建材", "Material"},
                    {palette.col_healthy, "免建材", "No Mat"},
                };
                float lx = p0.x + pad;
                const float dot_r = 3.5f * scale;
                for (const auto& lg : kLeg) {
                    const char* ltxt = uiText(en, lg.zh, lg.en);
                    dl->AddCircleFilled(ImVec2(lx + dot_r, legend_y + cap_sz * 0.5f), dot_r, lg.col, 10);
                    lx += dot_r * 2.0f + 4.0f * scale;
                    dl->AddText(cap_font, cap_sz, ImVec2(lx, legend_y), palette.col_text_secondary, ltxt);
                    lx += cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, ltxt).x + 12.0f * scale;
                }
                const float div_y = std::min(legend_y + cap_sz + div_gap_above, max_params_top_y - div_gap_below);
                dl->AddLine(ImVec2(p0.x + pad, div_y), ImVec2(p1.x - pad, div_y), palette.col_outline_subtle, 1.0f);
                params_top_y = std::min(div_y + div_gap_below, max_params_top_y);
            } else {
                const float div_y = std::min(ep0.y + emblem_sz + div_gap_above, max_params_top_y - div_gap_below);
                dl->AddLine(ImVec2(p0.x + pad, div_y), ImVec2(p1.x - pad, div_y), palette.col_outline_subtle, 1.0f);
                params_top_y = std::min(div_y + div_gap_below, max_params_top_y);
            }
        } else {
            params_top_y = max_params_top_y;
        }
    }

    // 参数与建材交互控件区（直接绘制在 ##ModernUiConstructionDock 窗口层级内，保持全部既有控件 ID）
    ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, params_top_y));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, param_spacing_y));
    ImGui::BeginGroup();
    renderBlueprintParamControls(scale, en, snapshot, hovered_tile, palette, inner_w, true);
    ImGui::EndGroup();
    ImGui::PopStyleVar();

    ImGui::PopClipRect();
}

void M6ConstructionDock::renderBlueprintTab(float scale,
                                            const FortressSnapshot& snapshot,
                                            const WorldCoord& hovered_tile,
                                            const ModConfig& config,
                                            const I18nManager& i18n,
                                            const FontManager& fonts,
                                            const ThemePalette& palette,
                                            const IconAtlas& icons) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const float tab_avail_w = ImGui::GetContentRegionAvail().x;
    const bool wide_two_col = (tab_avail_w >= 680.0f * scale);
    const float row_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;

    // 顶部搜索框
    const float search_w = wide_two_col
        ? std::min(210.0f * scale, tab_avail_w * 0.28f)
        : std::min(200.0f * scale, tab_avail_w * 0.36f);
    ImGui::SetNextItemWidth(search_w);
    ImGui::InputTextWithHint("##M6BlueprintSearch",
                             uiText(en, "搜索蓝图(中/英/拼音)...", "Search blueprints..."),
                             bp_search_.data(), bp_search_.size());
    if (bp_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("×##M6BpClear")) {
            bp_search_[0] = '\0';
        }
    }

    auto renderRecentStrip = [&](bool inline_after_search) {
        if (recent_blueprints_.empty()) {
            return;
        }
        ImFont* cap_font = resolveFont(fonts.captionFont());
        const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);
        if (inline_after_search) {
            ImGui::SameLine(0.0f, 10.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "最近:", "Recent:"));

        const float chip_h = 22.0f * scale;
        const float icon_sz = 16.0f * scale;
        const float pad_x = 6.0f * scale;
        const float gap_x = 4.0f * scale;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // 复制一份索引遍历，点击重排不会使循环迭代器失效
        const size_t n = recent_blueprints_.size();
        for (size_t i = 0; i < n; ++i) {
            const RecentBlueprintRef ref = recent_blueprints_[i];
            std::string lbl;
            const BlueprintCatalogEntry* cat_entry = nullptr;
            if (ref.custom_type < 0) {
                for (const auto& e : kBlueprintCatalog) {
                    if (e.kind == ref.kind && e.subtype == ref.subtype) {
                        cat_entry = &e;
                        lbl = uiText(en, e.zh_name, e.en_name);
                        break;
                    }
                }
            } else if (snapshot.construction != nullptr) {
                for (const auto& cb : snapshot.construction->custom_buildings) {
                    if (cb.custom_type == ref.custom_type) {
                        lbl = svToStr(i18n.translateTerm(
                            cb.raw_name.empty() ? std::string_view(cb.code) : std::string_view(cb.raw_name),
                            eff_mode));
                        break;
                    }
                }
            }
            if (lbl.empty()) {
                lbl = ref.label.empty() ? std::string(uiText(en, "蓝图", "Blueprint")) : ref.label;
            }

            const float text_w = (cap_font != nullptr)
                ? std::min(78.0f * scale, cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, lbl.c_str()).x)
                : 54.0f * scale;
            const float chip_w = pad_x * 2.0f + icon_sz + 4.0f * scale + text_w;
            if (ImGui::GetItemRectMax().x + gap_x + chip_w > row_max_x) {
                break;
            }
            ImGui::SameLine(0.0f, gap_x);

            const bool is_active = (active_blueprint_.kind == ref.kind &&
                                    active_blueprint_.subtype == ref.subtype &&
                                    active_blueprint_.custom_type == ref.custom_type);
            char rid[32];
            std::snprintf(rid, sizeof(rid), "##M6Recent_%zu", i);
            const bool clicked = ImGui::InvisibleButton(rid, ImVec2(chip_w, chip_h));
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 rp0 = ImGui::GetItemRectMin();
            const ImVec2 rp1 = ImGui::GetItemRectMax();

            const ImU32 bg = is_active ? palette.col_accent_container
                                       : (hovered ? palette.col_surface_high : palette.col_surface);
            const ImU32 rim = is_active ? palette.col_accent_primary
                                        : (hovered ? palette.col_outline_strong : palette.col_outline_subtle);
            dl->AddRectFilled(rp0, rp1, bg, palette.radius_chip);
            dl->AddRect(rp0, rp1, rim, palette.radius_chip, 0, is_active ? 1.5f : 1.0f);

            const float iy = rp0.y + (chip_h - icon_sz) * 0.5f;
            icons.drawBuildingIcon(dl,
                                   buildingSpriteForBlueprint(ref.kind, ref.subtype),
                                   ImVec2(rp0.x + pad_x, iy),
                                   ImVec2(rp0.x + pad_x + icon_sz, iy + icon_sz),
                                   IM_COL32_WHITE);
            if (cap_font != nullptr) {
                const std::string ell = ellipsizeText(cap_font, cap_sz, lbl, text_w + 1.0f);
                dl->AddText(cap_font, cap_sz,
                            ImVec2(rp0.x + pad_x + icon_sz + 4.0f * scale, rp0.y + (chip_h - cap_sz) * 0.5f),
                            is_active ? palette.col_on_accent_container : palette.col_text_primary,
                            ell.c_str());
            }

            if (hovered) {
                ImGui::SetTooltip("%s (%d×%d)", lbl.c_str(), static_cast<int>(ref.width), static_cast<int>(ref.height));
            }
            if (clicked) {
                if (is_active) {
                    clearActiveTool();
                } else {
                    active_designation_ = DesignationTool::None;
                    active_blueprint_ = BlueprintSpec{};
                    active_blueprint_.kind = ref.kind;
                    active_blueprint_.subtype = ref.subtype;
                    active_blueprint_.custom_type = ref.custom_type;
                    active_blueprint_.width = (cat_entry != nullptr) ? cat_entry->default_w : std::max<int32_t>(1, ref.width);
                    active_blueprint_.height = (cat_entry != nullptr) ? cat_entry->default_h : std::max<int32_t>(1, ref.height);
                    active_blueprint_.direction = (cat_entry != nullptr) ? cat_entry->default_dir : ref.direction;
                    active_blueprint_label_ = lbl;
                    closeMaterialPicker();
                    recordRecentBlueprint(active_blueprint_, lbl);
                }
                break;
            }
        }
    };

    if (wide_two_col) {
        renderRecentStrip(true);
    } else {
        // 窄屏无右栏时将选材与尺寸/方向控件回退至顶部工具栏，保证功能 100% 可达
        renderBlueprintParamControls(scale, en, snapshot, hovered_tile, palette, tab_avail_w, false);
    }

    // 8 组二级分类胶囊（绑定 8 枚定制建筑分类图标 + 内置蓝图数微标，widget_id 保持原名兼容）
    struct BpCatDef {
        BlueprintCategory cat;
        const char* label;
        const char* en_label;
        IconId icon;
    };
    static constexpr BpCatDef kBpCats[] = {
        {BlueprintCategory::Terrain,           "地形墙地",     "Constructions",         IconId::CatTerrain},
        {BlueprintCategory::Workshops,         "生产车间",     "Workshops",             IconId::CatWorkshop},
        {BlueprintCategory::Furnaces,          "冶炼熔炉",     "Furnaces",              IconId::CatFurnace},
        {BlueprintCategory::Furniture,         "生活家具",     "Furniture",             IconId::CatFurniture},
        {BlueprintCategory::DoorsGrates,       "门窗格栅",     "Doors & Grates",        IconId::CatDoors},
        {BlueprintCategory::FarmsRoadsBridges, "农田道路桥梁", "Farms, Roads & Bridges", IconId::CatFarmRoad},
        {BlueprintCategory::TrapsSiege,        "陷阱攻城",     "Traps & Siege",         IconId::CatTraps},
        {BlueprintCategory::Mechanical,        "机械动力",     "Mechanical",            IconId::CatMechanical},
    };
    for (size_t i = 0; i < std::size(kBpCats); ++i) {
        const char* cat_lbl = uiText(en, kBpCats[i].label, kBpCats[i].en_label);
        const int cat_count = countBlueprintsInCategory(static_cast<uint8_t>(kBpCats[i].cat));
        char display_lbl[64];
        std::snprintf(display_lbl, sizeof(display_lbl), "%s %d", cat_lbl, cat_count);
        const float est_w = 20.0f * scale + 13.0f * scale + 5.0f * scale + ImGui::CalcTextSize(display_lbl).x;
        if (i > 0 && ImGui::GetItemRectMax().x + 5.0f * scale + est_w <= row_max_x) {
            ImGui::SameLine(0.0f, 5.0f * scale);
        }
        const bool sel = (bp_category_ == kBpCats[i].cat && bp_search_[0] == '\0');
        if (filterChip(cat_lbl, display_lbl, sel, palette, scale, kBpCats[i].icon, &icons)) {
            bp_category_ = kBpCats[i].cat;
            bp_search_[0] = '\0';
        }
    }

    if (!wide_two_col && !recent_blueprints_.empty() && ImGui::GetContentRegionAvail().y >= 130.0f * scale) {
        renderRecentStrip(false);
    }

    const std::string_view query(bp_search_.data());
    const bool searching_all = !query.empty();

    const ImVec2 body_avail = ImGui::GetContentRegionAvail();
    const float gap = 8.0f * scale;
    const float left_w = wide_two_col ? std::floor((body_avail.x - gap) * 0.68f) : 0.0f;
    const float right_w = wide_two_col ? std::max(180.0f * scale, body_avail.x - gap - left_w) : 0.0f;
    const float pane_h = std::max(40.0f, body_avail.y);
    const ImVec2 split_origin = ImGui::GetCursorScreenPos();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M6BlueprintPane", ImVec2(left_w, pane_h), ImGuiChildFlags_Borders)) {
        const float avail_x = ImGui::GetContentRegionAvail().x;
        const float card_w = 92.0f * scale;
        const float card_h = 88.0f * scale;
        const float card_gap = 6.0f * scale;
        const int cols = std::max(1, static_cast<int>(std::floor((avail_x + card_gap) / (card_w + card_gap))));
        int shown = 0;

        for (const auto& entry : kBlueprintCatalog) {
            if (!searching_all && entry.category != static_cast<uint8_t>(bp_category_)) {
                continue;
            }
            if (!matchesBlueprintEntry(entry, query, i18n, eff_mode)) {
                continue;
            }
            if (shown % cols != 0) {
                ImGui::SameLine(0.0f, card_gap);
            }
            const bool active = (active_blueprint_.kind == entry.kind &&
                                 active_blueprint_.subtype == entry.subtype &&
                                 active_blueprint_.custom_type == -1);
            const char* bp_btn_lbl = uiText(en, entry.zh_name, entry.en_name);

            char corner_buf[24];
            if (entry.resizable) {
                std::snprintf(corner_buf, sizeof(corner_buf), "%s", uiText(en, "拖", "Drag"));
            } else {
                std::snprintf(corner_buf, sizeof(corner_buf), "%d×%d",
                              static_cast<int>(entry.default_w),
                              static_cast<int>(entry.default_h));
            }

            VisualCardSpec spec{};
            spec.label = bp_btn_lbl;
            spec.corner_badge = corner_buf;
            spec.building_sprite = buildingSpriteForBlueprint(entry.kind, entry.subtype);
            spec.active = active;
            spec.has_status_dot = true;
            spec.status_dot_col = blueprintStatusDotColor(entry.kind, entry.subtype, palette);
            spec.size = ImVec2(card_w, card_h);

            if (visualCardTile(bp_btn_lbl, spec, icons, fonts, palette, scale)) {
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
                    active_blueprint_label_ = bp_btn_lbl;
                    closeMaterialPicker();
                    recordRecentBlueprint(active_blueprint_, active_blueprint_label_);
                }
            }
            ImGui::LogText("%s\n", bp_btn_lbl);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                if (en) {
                    ImGui::TextColored(palette.accent_primary, "%s", entry.en_name);
                } else {
                    ImGui::TextColored(palette.accent_primary, "%s (%s)", entry.zh_name, entry.en_name);
                }
                ImGui::TextColored(palette.text_primary, "%s", uiText(en, entry.desc, entry.en_desc));
                ImGui::TextColored(palette.text_secondary,
                                   uiText(en, "占地: %d×%d%s · %s", "Footprint: %d×%d%s · %s"),
                                   static_cast<int>(entry.default_w),
                                   static_cast<int>(entry.default_h),
                                   entry.resizable ? uiText(en, " (支持地图拖拽定尺寸)", " (drag on map to resize)") : "",
                                   isMagmaBlueprint(entry.kind, entry.subtype)
                                       ? uiText(en, "需岩浆与建材", "Magma & material required")
                                       : (blueprintRequiresMaterial(entry.kind)
                                              ? uiText(en, "需选建材", "Material required")
                                              : uiText(en, "无需建材", "No material required")));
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
                                       eff_mode));
                if (!query.empty() &&
                    !matchesTextOrPinyin(translated, query) &&
                    !matchesTextOrPinyin(cb.raw_name, query) &&
                    !matchesTextOrPinyin(cb.code, query)) {
                    continue;
                }
                if (shown % cols != 0) {
                    ImGui::SameLine(0.0f, card_gap);
                }
                const BlueprintKind kind = cb.is_furnace ? BlueprintKind::Furnace : BlueprintKind::Workshop;
                const int32_t subtype = cb.is_furnace ? 7 : 23; // furnace_type::Custom=7, workshop_type::Custom=23
                const bool active = (active_blueprint_.kind == kind &&
                                     active_blueprint_.subtype == subtype &&
                                     active_blueprint_.custom_type == cb.custom_type);

                char corner_buf[24];
                std::snprintf(corner_buf, sizeof(corner_buf), "%d×%d",
                              static_cast<int>(std::max<int32_t>(1, cb.dim_x)),
                              static_cast<int>(std::max<int32_t>(1, cb.dim_y)));

                VisualCardSpec spec{};
                spec.label = translated.c_str();
                spec.corner_badge = corner_buf;
                spec.building_sprite = buildingSpriteForBlueprint(kind, subtype);
                spec.active = active;
                spec.has_status_dot = true;
                spec.status_dot_col = palette.col_warning;
                spec.size = ImVec2(card_w, card_h);

                ImGui::PushID(10000 + cb.custom_type);
                if (visualCardTile(translated.c_str(), spec, icons, fonts, palette, scale)) {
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
                        recordRecentBlueprint(active_blueprint_, active_blueprint_label_);
                    }
                }
                ImGui::LogText("%s\n", translated.c_str());
                ImGui::PopID();
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip(uiText(en, "%s (%s · 自定义)\n占地: %d×%d",
                                                 "%s (%s · Custom)\nFootprint: %d×%d"),
                                      translated.c_str(), cb.raw_name.c_str(),
                                      static_cast<int>(cb.dim_x), static_cast<int>(cb.dim_y));
                }
                ++shown;
            }
        }

        if (shown == 0) {
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "未找到匹配「%s」的蓝图", "No blueprints matching \"%s\""),
                               bp_search_.data());
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (wide_two_col) {
        const ImVec2 card_p0(split_origin.x + left_w + gap, split_origin.y);
        const ImVec2 card_p1(card_p0.x + right_w, card_p0.y + pane_h);
        ImGui::SetCursorScreenPos(card_p0);
        ImGui::BeginGroup();
        renderBlueprintPreviewCard(card_p0, card_p1, scale, en, snapshot, hovered_tile, i18n, eff_mode, fonts, palette, icons);
        ImGui::SetCursorScreenPos(ImVec2(card_p0.x, card_p1.y));
        ImGui::Dummy(ImVec2(right_w, 0.0f));
        ImGui::EndGroup();
    }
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
                                              ImVec2* out_size,
                                              const IconAtlas* icons) {
    if (!material_picker_open_) {
        return false;
    }

    const IconAtlas* eff_icons = (icons != nullptr) ? icons : last_icons_;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const float picker_w = std::min(560.0f * scale, std::max(300.0f, display_size.x - 24.0f * scale));
    const float max_h = std::max(180.0f * scale, display_size.y - top_bar_h - bottom_reserve - 28.0f * scale);
    const float picker_h = std::min(380.0f * scale, max_h);
    const float center_y = top_bar_h + (display_size.y - top_bar_h - bottom_reserve) * 0.44f;

    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, center_y), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(picker_w, picker_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiMaterialPicker", nullptr, kM6WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        const std::string bp_name = activeBlueprintDisplayName(snapshot.construction, en);
        ImGui::TextColored(palette.text_primary,
                           uiText(en, "选择建造材料 · %s", "Select Build Material · %s"),
                           bp_name.c_str());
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
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "锚点坐标: (%d, %d, Z:%d) · 尺寸 %d×%d",
                                          "Anchor: (%d, %d, Z:%d) · Size %d×%d"),
                               static_cast<int>(locked_anchor_.x),
                               static_cast<int>(locked_anchor_.y),
                               static_cast<int>(locked_anchor_.z),
                               static_cast<int>(pending_blueprint_.width),
                               static_cast<int>(pending_blueprint_.height));
        }
        ImGui::Separator();

        // 搜索框与排序切换
        ImGui::SetNextItemWidth(std::max(140.0f * scale, picker_w * 0.48f));
        ImGui::InputTextWithHint("##M6MaterialSearch",
                                 uiText(en, "搜索材料(中/英/拼音)...", "Search materials..."),
                                 material_search_.data(), material_search_.size());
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
            if (ImGui::SmallButton(uiText(en, "最近距离", "Nearest"))) material_sort_ = MaterialSortMode::Nearest;
            if (p1 > 0) ImGui::PopStyleColor(p1);
            ImGui::SameLine(0.0f, 4.0f * scale);
            int p2 = 0;
            drawPillButtonColor(material_sort_ == MaterialSortMode::StockDesc, palette, p2);
            if (ImGui::SmallButton(uiText(en, "库存优先", "Most Stock"))) material_sort_ = MaterialSortMode::StockDesc;
            if (p2 > 0) ImGui::PopStyleColor(p2);
        }

        ImGui::Spacing();
        // 置顶主操作按钮：任意可用材料（就近自动挑拣），带图标突出样式
        const char* auto_lbl = uiText(en, "任意可用材料（就近自动挑拣）", "Any Available Material (Auto Closest)");
        bool clicked_auto = false;
        if (eff_icons != nullptr) {
            const float btn_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
            clicked_auto = iconActionButton(auto_lbl,
                                            IconId::Stocks,
                                            auto_lbl,
                                            true,
                                            palette.col_healthy,
                                            *eff_icons,
                                            fonts,
                                            palette,
                                            scale,
                                            ImVec2(btn_w, 32.0f * scale));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            clicked_auto = ImGui::Button(auto_lbl, ImVec2(-1.0f, 32.0f * scale));
            ImGui::PopStyleColor(2);
        }
        if (clicked_auto) {
            MaterialChoice auto_mat{};
            auto_mat.auto_closest = true;
            emitPlaceBlueprint(pending_blueprint_, locked_anchor_, auto_mat, out_commands);
            closeMaterialPicker();
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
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
                ImGui::TextColored(palette.warning, "%s",
                                   uiText(en, "暂无可用候选建材（或正在等待快照刷新）",
                                              "No suitable materials available (or awaiting snapshot)"));
            } else {
                const std::string_view query(material_search_.data());
                std::vector<const MaterialCandidateGroup*> items;
                items.reserve(snapshot.construction->material_groups.size());
                for (const auto& g : snapshot.construction->material_groups) {
                    const std::string disp = resolveMaterialGroupDisplayName(g, i18n, eff_mode);
                    const char* type_lbl = itemTypeKeyLabel(g.item_type_key, en);
                    if (!query.empty() &&
                        !matchesTextOrPinyin(disp, query) &&
                        !matchesTextOrPinyin(g.raw_name, query) &&
                        !matchesTextOrPinyin(g.item_type_key, query) &&
                        !matchesTextOrPinyin(type_lbl, query)) {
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
                    ImGui::TextColored(palette.text_secondary,
                                       uiText(en, "未找到匹配「%s」的材料", "No materials matching \"%s\""),
                                       material_search_.data());
                } else {
                    ImFont* body_font = resolveFont(fonts.bodyFont());
                    ImFont* cap_font = resolveFont(fonts.captionFont());
                    const float body_sz = (body_font != nullptr) ? body_font->FontSize : (14.5f * scale);
                    const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (11.5f * scale);
                    const float row_h = 34.0f * scale;
                    const float icon_sz = 20.0f * scale;
                    const float slot_sz = 24.0f * scale;
                    ImDrawList* dl = ImGui::GetWindowDrawList();

                    for (size_t i = 0; i < items.size(); ++i) {
                        const MaterialCandidateGroup& g = *items[i];
                        const std::string disp = resolveMaterialGroupDisplayName(g, i18n, eff_mode);
                        const char* type_lbl = itemTypeKeyLabel(g.item_type_key, en);

                        // 保持严格兼容既有测试定位的 widget_id 字符串
                        char row_id[256];
                        if (g.economic_warning) {
                            std::snprintf(row_id, sizeof(row_id),
                                          uiText(en, "%s%s%s  [库存 %d · 距 %d 格] [经济矿石]##MatRow%zu",
                                                     "%s%s%s  [Stock %d · Dist %d] [Economic]##MatRow%zu"),
                                          disp.c_str(),
                                          type_lbl[0] != '\0' ? " · " : "",
                                          type_lbl,
                                          static_cast<int>(g.available_count),
                                          static_cast<int>(g.nearest_distance),
                                          i);
                        } else {
                            std::snprintf(row_id, sizeof(row_id),
                                          uiText(en, "%s%s%s  [库存 %d · 距 %d 格]##MatRow%zu",
                                                     "%s%s%s  [Stock %d · Dist %d]##MatRow%zu"),
                                          disp.c_str(),
                                          type_lbl[0] != '\0' ? " · " : "",
                                          type_lbl,
                                          static_cast<int>(g.available_count),
                                          static_cast<int>(g.nearest_distance),
                                          i);
                        }

                        const float row_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
                        const bool clicked = ImGui::InvisibleButton(row_id, ImVec2(row_w, row_h));
                        const bool hovered = ImGui::IsItemHovered();
                        const bool held = ImGui::IsItemActive();
                        const ImVec2 p0 = ImGui::GetItemRectMin();
                        const ImVec2 p1 = ImGui::GetItemRectMax();

                        // 图文行底板 + 经济矿石左侧警示条
                        const ImU32 bg = held ? palette.col_accent_container
                                              : (hovered ? palette.col_surface_high : palette.col_surface);
                        const ImU32 rim = g.economic_warning
                            ? (hovered ? palette.col_crisis : palette.col_warning)
                            : (hovered ? palette.col_outline_strong : palette.col_outline_subtle);
                        dl->AddRectFilled(p0, p1, bg, palette.radius_control);
                        if (g.economic_warning) {
                            dl->AddRectFilled(p0,
                                              ImVec2(p0.x + 3.0f * scale, p1.y),
                                              palette.col_crisis,
                                              palette.radius_control,
                                              ImDrawFlags_RoundCornersLeft);
                        }
                        dl->AddRect(p0, p1, rim, palette.radius_control, 0, (g.economic_warning || hovered) ? 1.25f : 1.0f);

                        // 左侧 20×20*scale 材质图集图标
                        const float slot_x = p0.x + (g.economic_warning ? 7.0f : 6.0f) * scale;
                        const float slot_y = p0.y + (row_h - slot_sz) * 0.5f;
                        const ImVec2 sp0(slot_x, slot_y);
                        const ImVec2 sp1(slot_x + slot_sz, slot_y + slot_sz);
                        dl->AddRectFilled(sp0, sp1, palette.col_surface_low, 2.0f * scale);
                        dl->AddRect(sp0, sp1, g.economic_warning ? palette.col_warning : palette.col_outline_subtle, 2.0f * scale, 0, 1.0f);
                        if (eff_icons != nullptr) {
                            const float ip = (slot_sz - icon_sz) * 0.5f;
                            eff_icons->drawItemZoneIcon(dl,
                                                        materialSpriteForGroup(g),
                                                        ImVec2(sp0.x + ip, sp0.y + ip),
                                                        ImVec2(sp0.x + ip + icon_sz, sp0.y + ip + icon_sz),
                                                        IM_COL32_WHITE);
                        }

                        // 右侧对齐徽标：经济矿石 -> 距离标签 -> 库存胶囊
                        float right_cursor = p1.x - 8.0f * scale;
                        const float mid_y = (p0.y + p1.y) * 0.5f;

                        if (g.economic_warning && cap_font != nullptr) {
                            const char* eco_txt = uiText(en, "经济矿石", "Economic");
                            const ImVec2 esz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, eco_txt);
                            const float epx = 6.0f * scale;
                            const float epy = 2.5f * scale;
                            const float ew = esz.x + epx * 2.0f;
                            const float eh = esz.y + epy * 2.0f;
                            const ImVec2 ep0(right_cursor - ew, mid_y - eh * 0.5f);
                            const ImVec2 ep1(right_cursor, mid_y + eh * 0.5f);
                            dl->AddRectFilled(ep0, ep1, withAlpha(palette.crisis_container, 0.96f), palette.radius_chip);
                            dl->AddRect(ep0, ep1, palette.col_crisis, palette.radius_chip, 0, 1.2f);
                            dl->AddText(cap_font, cap_sz, ImVec2(ep0.x + epx, ep0.y + epy), palette.col_crisis, eco_txt);
                            right_cursor = ep0.x - 6.0f * scale;
                        }

                        if (cap_font != nullptr) {
                            char dist_buf[32];
                            std::snprintf(dist_buf, sizeof(dist_buf),
                                          uiText(en, "距 %d 格", "Dist %d"),
                                          static_cast<int>(g.nearest_distance));
                            const ImVec2 dsz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, dist_buf);
                            right_cursor -= dsz.x;
                            dl->AddText(cap_font, cap_sz,
                                        ImVec2(right_cursor, mid_y - dsz.y * 0.5f),
                                        palette.col_text_secondary, dist_buf);
                            right_cursor -= 8.0f * scale;

                            char stk_buf[32];
                            std::snprintf(stk_buf, sizeof(stk_buf),
                                          uiText(en, "库存 %d", "Stock %d"),
                                          static_cast<int>(g.available_count));
                            const ImVec2 ssz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, stk_buf);
                            const float spx = 6.0f * scale;
                            const float spy = 2.5f * scale;
                            const float sw = ssz.x + spx * 2.0f;
                            const float sh = ssz.y + spy * 2.0f;
                            const ImVec2 kp0(right_cursor - sw, mid_y - sh * 0.5f);
                            const ImVec2 kp1(right_cursor, mid_y + sh * 0.5f);
                            dl->AddRectFilled(kp0, kp1, palette.col_surface_low, palette.radius_chip);
                            dl->AddRect(kp0, kp1, palette.col_brass_rim, palette.radius_chip, 0, 1.0f);
                            dl->AddText(cap_font, cap_sz, ImVec2(kp0.x + spx, kp0.y + spy), palette.col_text_primary, stk_buf);
                            right_cursor = kp0.x - 8.0f * scale;
                        }

                        // 中左部：材质名称 + 类型副标
                        const float text_x0 = sp1.x + 8.0f * scale;
                        const float text_max_w = std::max(24.0f, right_cursor - text_x0);
                        if (body_font != nullptr) {
                            const std::string name_ell = ellipsizeText(body_font, body_sz, disp, text_max_w);
                            const ImVec2 nsz = body_font->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, name_ell.c_str());
                            dl->AddText(body_font, body_sz,
                                        ImVec2(text_x0, mid_y - nsz.y * 0.5f),
                                        palette.col_text_primary, name_ell.c_str());
                            if (type_lbl[0] != '\0' && cap_font != nullptr) {
                                const float sub_x = text_x0 + nsz.x + 5.0f * scale;
                                const float sub_avail = right_cursor - sub_x;
                                if (sub_avail > 20.0f * scale) {
                                    char sub_buf[64];
                                    std::snprintf(sub_buf, sizeof(sub_buf), "· %s", type_lbl);
                                    const std::string sub_ell = ellipsizeText(cap_font, cap_sz, sub_buf, sub_avail);
                                    const ImVec2 ssz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, sub_ell.c_str());
                                    dl->AddText(cap_font, cap_sz,
                                                ImVec2(sub_x, mid_y - ssz.y * 0.5f),
                                                palette.col_text_secondary, sub_ell.c_str());
                                }
                            }
                        }

                        if (clicked) {
                            MaterialChoice choice{};
                            choice.auto_closest = false;
                            choice.item_type = g.item_type;
                            choice.item_subtype = g.item_subtype;
                            choice.mat_type = g.mat_type;
                            choice.mat_index = g.mat_index;
                            emitPlaceBlueprint(pending_blueprint_, locked_anchor_, choice, out_commands);
                            closeMaterialPicker();
                        }
                        ImGui::LogText("%s\n", disp.c_str());
                        if (hovered && g.economic_warning) {
                            ImGui::SetTooltip("%s", uiText(en, "经济矿石/金属警告：该材料可用于冶炼金属，谨慎用于普通建筑",
                                                               "Economic ore/metal warning: used for smelting; avoid spending on ordinary construction"));
                        }
                    }
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

void M6ConstructionDock::renderMechanismsTab(float scale,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ModConfig& config,
                                             const I18nManager& i18n,
                                             const ThemePalette& palette,
                                             const IconAtlas& icons,
                                             std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const float thumb_sz = 18.0f * scale;

    auto drawInlineBuildingThumb = [&](BuildingSpriteId spr, float sz) {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float line_h = ImGui::GetFrameHeight();
        const float y_off = std::max(0.0f, (line_h - sz) * 0.5f);
        ImGui::Dummy(ImVec2(sz, std::max(sz, line_h)));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 ip0(p0.x, p0.y + y_off);
        const ImVec2 ip1(p0.x + sz, p0.y + y_off + sz);
        dl->AddRectFilled(ip0, ip1, palette.col_surface, 2.0f * scale);
        icons.drawBuildingIcon(dl, spr, ip0, ip1, IM_COL32_WHITE);
        dl->AddRect(ip0, ip1, palette.col_outline_subtle, 2.0f * scale, 0, 1.0f);
    };

    // 子栏切换：机关连线工作台 / 矿车货运路线（顶部工具行自动流式换行，防止窄屏越界）
    const float row_min_x = ImGui::GetCursorScreenPos().x;
    const float row_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    FlowRow flow(row_min_x, row_max_x);
    {
        const char* mech_lbl = uiText(en, "机关连线工作台", "Mechanism Linking");
        flow.place(calcFilterChipWidth(mech_lbl, scale, true), 6.0f * scale);
        if (filterChip(mech_lbl, mech_lbl, mech_subtab_ == M6MechSubTab::Mechanisms, palette, scale, IconId::Mechanism, &icons)) {
            mech_subtab_ = M6MechSubTab::Mechanisms;
        }
        const char* haul_lbl = uiText(en, "矿车货运路线", "Hauling Routes");
        flow.place(calcFilterChipWidth(haul_lbl, scale, true), 6.0f * scale);
        if (filterChip(haul_lbl, haul_lbl, mech_subtab_ == M6MechSubTab::Hauling, palette, scale, IconId::CatMechanical, &icons)) {
            mech_subtab_ = M6MechSubTab::Hauling;
        }
    }

    if (mech_subtab_ == M6MechSubTab::Hauling) {
        renderHaulingSubTab(scale, en, snapshot, hovered_tile, palette, out_commands);
        return;
    }

    const int32_t free_mech = (snapshot.construction != nullptr) ? snapshot.construction->free_mechanism_count : 0;
    char free_mech_buf[96];
    std::snprintf(free_mech_buf, sizeof(free_mech_buf),
                  uiText(en, "空闲机关: %d 个 (连线需 2 个)", "Free Mechanisms: %d (2 per link)"),
                  static_cast<int>(free_mech));
    flow.place(calcTextWidth(free_mech_buf), 14.0f * scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(free_mech >= 2 ? palette.healthy : palette.warning, "%s", free_mech_buf);

    // 若当前选中建筑为轨道站，提供快捷摩擦与倾倒方向配置条（带轨道站缩略小图，自动换行）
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
        char fr_lbl[64];
        std::snprintf(fr_lbl, sizeof(fr_lbl),
                      uiText(en, "轨道站摩擦:%d##CfgFric", "Stop Friction: %d##CfgFric"),
                      static_cast<int>(track_stop_edit_friction_));
        flow.place(thumb_sz + 4.0f * scale + calcSmallButtonWidth(fr_lbl), 10.0f * scale);
        drawInlineBuildingThumb(BuildingSpriteId::TrapTrackStop, thumb_sz);
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton(fr_lbl)) {
            static constexpr int32_t kFrics[] = {10, 50, 500, 10000, 50000};
            size_t cur = 4;
            for (size_t i = 0; i < std::size(kFrics); ++i) {
                if (track_stop_edit_friction_ == kFrics[i]) { cur = i; break; }
            }
            track_stop_edit_friction_ = kFrics[(cur + 1) % std::size(kFrics)];
        }
        char dp_lbl[48];
        std::snprintf(dp_lbl, sizeof(dp_lbl), "%s##CfgDump", trackDumpDirLabel(track_stop_edit_dump_, en));
        flow.place(calcSmallButtonWidth(dp_lbl), 4.0f * scale);
        if (ImGui::SmallButton(dp_lbl)) {
            track_stop_edit_dump_ = static_cast<TrackDumpDir>((static_cast<uint8_t>(track_stop_edit_dump_) + 1u) % 5u);
        }
        const char* apply_lbl = uiText(en, "应用轨道站配置", "Apply Track Stop");
        flow.place(calcSmallButtonWidth(apply_lbl), 4.0f * scale);
        if (ImGui::SmallButton(apply_lbl)) {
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

    // 左列：拉杆 / 压力板列表（带 18×18*scale 触发器与受控建筑缩略小图）
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M6MechLeft", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.text_primary, "%s",
                           uiText(en, "触发器（拉杆 / 压力板）", "Triggers (Levers / Pressure Plates)"));
        ImGui::Separator();
        if (snapshot.construction == nullptr || snapshot.construction->triggers.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "当前要塞尚无已建成的拉杆或压力板",
                                          "No constructed levers or pressure plates in fortress"));
        } else {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            for (const auto& trig : snapshot.construction->triggers) {
                ImGui::PushID(trig.building_id);
                const bool selected = (selected_trigger_building_id_ == trig.building_id);
                const std::string t_name = trig.display_name.empty()
                    ? std::string(trig.is_pressure_plate
                                      ? uiText(en, "压力板", "Pressure Plate")
                                      : uiText(en, "拉杆", "Lever"))
                    : svToStr(i18n.translateTerm(trig.display_name, eff_mode));
                const char* built_str = trig.constructed ? uiText(en, "完工", "Built") : uiText(en, "施工中", "Building");
                const char* active_str = trig.pulled_or_active ? uiText(en, "已触发", "Active") : uiText(en, "待机", "Idle");
                char hdr[160];
                std::snprintf(hdr, sizeof(hdr), "%s #%d [%s · %s]##TrigSel",
                              t_name.c_str(),
                              static_cast<int>(trig.building_id),
                              built_str,
                              active_str);

                const float row_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
                const float row_h = 26.0f * scale;
                const bool clicked = ImGui::InvisibleButton(hdr, ImVec2(row_w, row_h));
                const bool hovered = ImGui::IsItemHovered();
                const ImVec2 p0 = ImGui::GetItemRectMin();
                const ImVec2 p1 = ImGui::GetItemRectMax();

                const ImU32 bg = selected ? palette.col_accent_container
                                          : (hovered ? palette.col_surface_high : palette.col_surface);
                const ImU32 rim = selected ? palette.col_accent_primary : palette.col_outline_subtle;
                dl->AddRectFilled(p0, p1, bg, palette.radius_control);
                if (selected) {
                    dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f * scale, p1.y),
                                      palette.col_accent_primary, palette.radius_control, ImDrawFlags_RoundCornersLeft);
                }
                dl->AddRect(p0, p1, rim, palette.radius_control, 0, selected ? 1.4f : 1.0f);

                // 左侧 18×18*scale 触发器缩略图
                const float ix = p0.x + (selected ? 7.0f : 5.0f) * scale;
                const float iy = p0.y + (row_h - thumb_sz) * 0.5f;
                const BuildingSpriteId trig_spr = trig.is_pressure_plate
                    ? BuildingSpriteId::TrapPressurePlate
                    : BuildingSpriteId::TrapLever;
                icons.drawBuildingIcon(dl, trig_spr, ImVec2(ix, iy), ImVec2(ix + thumb_sz, iy + thumb_sz), IM_COL32_WHITE);

                // 右侧状态徽标
                char status_buf[64];
                std::snprintf(status_buf, sizeof(status_buf), "%s · %s", built_str, active_str);
                const ImVec2 st_sz = ImGui::CalcTextSize(status_buf);
                const float st_x = p1.x - st_sz.x - 8.0f * scale;
                const float mid_y = (p0.y + p1.y) * 0.5f;
                const ImU32 st_col = trig.pulled_or_active ? palette.col_healthy : palette.col_text_secondary;
                if (st_x > ix + thumb_sz + 40.0f * scale) {
                    dl->AddText(ImVec2(st_x, mid_y - st_sz.y * 0.5f), st_col, status_buf);
                }

                // 中间主名称 + #id
                char title_buf[128];
                std::snprintf(title_buf, sizeof(title_buf), "%s #%d", t_name.c_str(), static_cast<int>(trig.building_id));
                const float tx = ix + thumb_sz + 6.0f * scale;
                const float tmax_w = std::max(24.0f, st_x - tx - 6.0f * scale);
                ImFont* cur_font = ImGui::GetFont();
                const std::string title_ell = ellipsizeText(cur_font, cur_font->FontSize, title_buf, tmax_w);
                const ImVec2 tsz = ImGui::CalcTextSize(title_ell.c_str());
                dl->AddText(ImVec2(tx, mid_y - tsz.y * 0.5f),
                            selected ? palette.col_on_accent_container : palette.col_text_primary,
                            title_ell.c_str());

                if (clicked) {
                    selected_trigger_building_id_ = trig.building_id;
                }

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
                    if (ImGui::SmallButton(uiText(en, "拉动拉杆", "Pull"))) emitPull(false, false, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "紧急拉动", "High Prio"))) emitPull(true, false, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "循环拉动", "Repeat"))) emitPull(false, true, false);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "取消拉动", "Cancel"))) emitPull(false, false, true);
                }

                if (trig.pull_job_pending) {
                    ImGui::TextColored(palette.info,
                                       uiText(en, "  挂起拉动任务%s", "  Pending pull job%s"),
                                       trig.pull_job_repeat ? uiText(en, "（循环）", " (repeat)") : "");
                }
                for (const auto& lk : trig.links) {
                    const std::string lk_name = svToStr(i18n.translateTerm(lk.target_name, eff_mode));
                    ImGui::Indent(10.0f * scale);
                    drawInlineBuildingThumb(buildingSpriteForLinkTarget(lk.target_type_key), 14.0f * scale);
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(lk.pending_job ? palette.warning : palette.healthy,
                                       "-> %s (%s)%s",
                                       lk_name.c_str(),
                                       linkTargetTypeLabel(lk.target_type_key, en),
                                       lk.pending_job ? uiText(en, " [施工中]", " [Pending]") : "");
                    ImGui::Unindent(10.0f * scale);
                }
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右列：可连线受控目标（每行左侧带 18×18*scale 对应建筑缩略小图）
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M6MechRight", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "可连线受控目标", "Linkable Targets"));
        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::SetNextItemWidth(std::max(110.0f * scale, ImGui::GetContentRegionAvail().x - 26.0f * scale));
        ImGui::InputTextWithHint("##M6TargetSearch",
                                 uiText(en, "搜索目标(中/英/拼音)...", "Search targets..."),
                                 target_search_.data(), target_search_.size());
        if (target_search_[0] != '\0') {
            ImGui::SameLine(0.0f, 2.0f * scale);
            if (ImGui::SmallButton("×##M6TgtClear")) target_search_[0] = '\0';
        }

        struct TargetFilterDef {
            TargetTypeFilter filter;
            const char* zh;
            const char* en;
        };
        static constexpr TargetFilterDef kFilters[] = {
            {TargetTypeFilter::All,              "全部",     "All"},
            {TargetTypeFilter::Bridge,           "吊桥",     "Bridges"},
            {TargetTypeFilter::DoorFloodgate,    "门闸",     "Doors & Gates"},
            {TargetTypeFilter::GrateBars,        "格栅栏杆", "Grates & Bars"},
            {TargetTypeFilter::CageChainSupport, "笼链柱",   "Cages & Supports"},
            {TargetTypeFilter::MechanicalWeapon, "机械尖刺", "Gears & Spikes"},
        };
        for (size_t i = 0; i < std::size(kFilters); ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
            const char* flbl = uiText(en, kFilters[i].zh, kFilters[i].en);
            if (filterChip(flbl, flbl, target_filter_ == kFilters[i].filter, palette, scale)) {
                target_filter_ = kFilters[i].filter;
            }
        }
        ImGui::Separator();

        if (snapshot.construction == nullptr || snapshot.construction->linkable_targets.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "暂无可连线的受控目标建筑", "No linkable buildings available"));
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

                const char* type_lbl = linkTargetTypeLabel(tk, en);
                const std::string disp = !tgt.display_name.empty()
                    ? svToStr(i18n.translateTerm(tgt.display_name, eff_mode))
                    : svToStr(i18n.translateTerm(tk, eff_mode));
                if (!q.empty() &&
                    !matchesTextOrPinyin(disp, q) &&
                    !matchesTextOrPinyin(type_lbl, q) &&
                    !matchesTextOrPinyin(tk, q)) {
                    continue;
                }

                ImGui::PushID(tgt.building_id);
                drawInlineBuildingThumb(buildingSpriteForLinkTarget(tk), thumb_sz);
                ImGui::SameLine(0.0f, 6.0f * scale);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_primary,
                                   uiText(en, "%s [%s] · 距 %d 格", "%s [%s] · Dist %d"),
                                   disp.c_str(), type_lbl, static_cast<int>(tgt.distance_to_trigger));
                ImGui::SameLine();
                const float right_x = ImGui::GetWindowContentRegionMax().x - 76.0f * scale;
                if (right_x > ImGui::GetCursorPosX()) {
                    ImGui::SetCursorPosX(right_x);
                }
                if (tgt.already_linked_to_selected) {
                    ImGui::TextColored(palette.healthy, "%s", uiText(en, "已连线", "Linked"));
                } else {
                    ImGui::BeginDisabled(selected_trigger_building_id_ < 0);
                    if (ImGui::SmallButton(uiText(en, "连线绑定", "Link"))) {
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
    ImGui::PopStyleColor();
}

void M6ConstructionDock::renderHaulingSubTab(float scale,
                                             bool en,
                                             const FortressSnapshot& snapshot,
                                             const WorldCoord& hovered_tile,
                                             const ThemePalette& palette,
                                             std::vector<UiCommand>& out_commands) {
    const float row_min_x = ImGui::GetCursorScreenPos().x;
    const float row_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const int32_t free_carts = (snapshot.construction != nullptr) ? snapshot.construction->free_minecart_count : 0;
    char free_carts_buf[64];
    std::snprintf(free_carts_buf, sizeof(free_carts_buf),
                  uiText(en, "空闲矿车: %d 辆", "Free Minecarts: %d"),
                  static_cast<int>(free_carts));
    {
        FlowRow top_flow(row_min_x, row_max_x, true);
        top_flow.place(calcTextWidth(free_carts_buf), 14.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(free_carts > 0 ? palette.healthy : palette.warning, "%s", free_carts_buf);
    }

    ImGui::Spacing();
    FlowRow flow(row_min_x, row_max_x);
    const float route_w = std::min(160.0f * scale, std::max(80.0f * scale, row_max_x - row_min_x));
    flow.place(route_w, 0.0f);
    ImGui::SetNextItemWidth(route_w);
    ImGui::InputTextWithHint("##M6NewRouteName",
                             uiText(en, "新货运路线名称...", "New route name..."),
                             new_route_name_.data(), new_route_name_.size());
    const char* assign_lbl = uiText(en, "自动分配矿车", "Auto-Assign Minecart");
    flow.place(calcCheckboxWidth(assign_lbl), 6.0f * scale);
    ImGui::Checkbox(assign_lbl, &new_route_assign_minecart_);
    const char* new_route_lbl = uiText(en, "新建路线", "New Route");
    flow.place(calcSmallButtonWidth(new_route_lbl), 6.0f * scale);
    if (ImGui::SmallButton(new_route_lbl)) {
        UiCommand cmd{};
        cmd.type = CommandType::CreateHaulingRoute;
        cmd.phase7.route_or_stop_name = (new_route_name_[0] != '\0') ? std::string(new_route_name_.data()) : std::string();
        cmd.phase7.assign_free_minecart = new_route_assign_minecart_;
        out_commands.push_back(std::move(cmd));
        new_route_name_[0] = '\0';
    }

    const float stop_w = std::min(130.0f * scale, std::max(80.0f * scale, row_max_x - row_min_x));
    flow.place(stop_w, 12.0f * scale);
    ImGui::SetNextItemWidth(stop_w);
    ImGui::InputTextWithHint("##M6NewStopName",
                             uiText(en, "新站点名称(可选)...", "New stop name (optional)..."),
                             new_stop_name_.data(), new_stop_name_.size());

    const WorldCoord stop_coord = snapshot.selected_map_coord.valid()
        ? snapshot.selected_map_coord
        : (hovered_tile.valid()
               ? hovered_tile
               : WorldCoord{
                     snapshot.viewport.window_x + snapshot.viewport.map_dim_x / 2,
                     snapshot.viewport.window_y + snapshot.viewport.map_dim_y / 2,
                     snapshot.viewport.window_z});

    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M6HaulingList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        if (snapshot.construction == nullptr || snapshot.construction->hauling_routes.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "尚无矿车货运路线，可在上方输入名称创建",
                                          "No hauling routes yet. Enter a name above to create one."));
        } else {
            for (const auto& route : snapshot.construction->hauling_routes) {
                ImGui::PushID(route.route_id);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_primary,
                                   uiText(en, "%s (#%d) · 已配矿车 %d · 站点 %zu",
                                              "%s (#%d) · Minecarts %d · Stops %zu"),
                                   route.name.empty() ? uiText(en, "未命名路线", "Unnamed Route") : route.name.c_str(),
                                   static_cast<int>(route.route_id),
                                   static_cast<int>(route.assigned_minecarts),
                                   route.stops.size());
                ImGui::SameLine(0.0f, 8.0f * scale);
                if (ImGui::SmallButton(uiText(en, "添加当前格站点", "Add Stop Here"))) {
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
                if (ImGui::SmallButton(uiText(en, "删除路线", "Delete Route"))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::DeleteHaulingRoute;
                    cmd.phase7.route_id = route.route_id;
                    out_commands.push_back(std::move(cmd));
                }

                for (const auto& stop : route.stops) {
                    ImGui::PushID(100000 + stop.stop_id);
                    ImGui::Indent(14.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(palette.text_primary,
                                       uiText(en, "• %s (%d,%d,Z:%d) · 关联储藏区 %d",
                                                  "• %s (%d,%d,Z:%d) · Linked Stockpiles %d"),
                                       stop.name.empty() ? uiText(en, "站点", "Stop") : stop.name.c_str(),
                                       static_cast<int>(stop.x), static_cast<int>(stop.y), static_cast<int>(stop.z),
                                       static_cast<int>(stop.linked_stockpiles));
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                        UiCommand fcmd{};
                        fcmd.type = CommandType::FocusCoord;
                        fcmd.target_coord = WorldCoord{stop.x, stop.y, stop.z};
                        out_commands.push_back(std::move(fcmd));
                    }
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "移除站点", "Remove Stop"))) {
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
    ImGui::PopStyleColor();
}

} // namespace modern_ui
