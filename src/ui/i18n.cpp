#include "i18n.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <utility>
#include <vector>

namespace modern_ui {

namespace fs = std::filesystem;

namespace {

inline char asciiToLower(char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c;
}

std::string toAsciiLowerString(std::string_view sv) {
    std::string out;
    out.resize(sv.size());
    for (size_t i = 0; i < sv.size(); ++i) {
        out[i] = asciiToLower(sv[i]);
    }
    return out;
}

bool hasInternalDomain(std::string_view source) noexcept {
    for (const auto prefix : {"DFHack ", "Announcement combat ", "Preference reason:",
                              "Vanilla mod description:", "Book title phrase:"}) {
        if (source.starts_with(prefix)) return true;
    }
    return false;
}

bool hasChinese(std::string_view text) noexcept {
    for (size_t i = 0; i + 2 < text.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[i]);
        const auto b = static_cast<unsigned char>(text[i + 1]);
        const auto c = static_cast<unsigned char>(text[i + 2]);
        if ((a & 0xF0) != 0xE0 || (b & 0xC0) != 0x80 || (c & 0xC0) != 0x80) continue;
        const auto cp = ((a & 15u) << 12) | ((b & 63u) << 6) | (c & 63u);
        if (cp >= 0x3400u && cp <= 0x9FFFu) return true;
    }
    return false;
}

bool isInteger(std::string_view text) noexcept {
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) text.remove_prefix(1);
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool asciiEqual(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](char x, char y) { return asciiToLower(x) == asciiToLower(y); });
}

bool isRegularFileSafe(const fs::path& p) noexcept {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

bool isDirectorySafe(const fs::path& p) noexcept {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

void appendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool parseHex4(std::string_view src, size_t pos, uint32_t& out) noexcept {
    if (pos + 4 > src.size()) {
        return false;
    }
    uint32_t val = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = src[pos + i];
        uint32_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<uint32_t>(c - 'A' + 10);
        } else {
            return false;
        }
        val = (val << 4) | digit;
    }
    out = val;
    return true;
}

void skipJsonWhitespace(std::string_view src, size_t& pos) noexcept {
    while (pos < src.size()) {
        unsigned char c = static_cast<unsigned char>(src[pos]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++pos;
        } else {
            break;
        }
    }
}

bool parseJsonString(std::string_view src, size_t& pos, std::string& out) {
    if (pos >= src.size() || src[pos] != '"') {
        return false;
    }
    ++pos;
    out.clear();
    while (pos < src.size()) {
        char c = src[pos++];
        if (c == '"') {
            return true;
        }
        if (c == '\\') {
            if (pos >= src.size()) {
                return false;
            }
            char esc = src[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parseHex4(src, pos, cp)) {
                        return false;
                    }
                    pos += 4;
                    if (cp >= 0xD800u && cp <= 0xDBFFu &&
                        pos + 6 <= src.size() && src[pos] == '\\' && src[pos + 1] == 'u') {
                        uint32_t low = 0;
                        if (parseHex4(src, pos + 2, low) && low >= 0xDC00u && low <= 0xDFFFu) {
                            pos += 6;
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        }
                    }
                    appendUtf8Codepoint(out, cp);
                    break;
                }
                default:
                    return false;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

} // namespace

void I18nManager::GlossaryLayer::insert(std::string_view key, std::string_view val, bool overwrite) {
    if (key.empty() || val.empty()) {
        return;
    }
    std::string lower_key = toAsciiLowerString(key);
    if (overwrite) {
        exact[std::string(key)] = std::string(val);
        lower[std::move(lower_key)] = std::string(val);
    } else {
        exact.try_emplace(std::string(key), std::string(val));
        lower.try_emplace(std::move(lower_key), std::string(val));
    }
}

bool I18nManager::GlossaryLayer::find(std::string_view key, std::string_view& out) const noexcept {
    if (exact.empty()) {
        return false;
    }
    if (auto it = exact.find(key); it != exact.end()) {
        out = it->second;
        return true;
    }

    // ASCII 小写折叠：<= 512 字节走栈缓冲，完全零堆分配
    if (key.size() <= 512) {
        std::array<char, 512> buf{};
        bool has_upper = false;
        for (size_t i = 0; i < key.size(); ++i) {
            char c = key[i];
            char lc = asciiToLower(c);
            buf[i] = lc;
            if (lc != c) {
                has_upper = true;
            }
        }
        std::string_view lsv = has_upper ? std::string_view(buf.data(), key.size()) : key;
        if (auto it = lower.find(lsv); it != lower.end()) {
            out = it->second;
            return true;
        }
        return false;
    }

    // 超长字符串不频繁出现，安全回退
    std::string lower_key = toAsciiLowerString(key);
    if (auto it = lower.find(lower_key); it != lower.end()) {
        out = it->second;
        return true;
    }
    return false;
}

void I18nManager::loadEmbeddedFallback() {
    static constexpr std::pair<std::string_view, std::string_view> kFallbackTerms[] = {
        {"spring", "春季"}, {"summer", "夏季"}, {"autumn", "秋季"}, {"winter", "冬季"},
        {"Miner", "矿工"}, {"Woodcutter", "樵夫"}, {"Carpenter", "木匠"}, {"Mason", "石匠"},
        {"Stoneworker", "石工"}, {"Brewer", "酿酒师"}, {"Cook", "厨师"}, {"Planter", "种植工"},
        {"Herbalist", "采药人"}, {"Weaponsmith", "武器匠"}, {"Armorsmith", "护甲匠"},
        {"Metalsmith", "铁匠"}, {"Craftsdwarf", "工匠"}, {"Doctor", "医师"}, {"Mechanic", "机械师"},
        {"Peasant", "平民"}, {"Child", "孩童"}, {"Baby", "婴儿"}, {"Broker", "交易员"},
        {"Bookkeeper", "记账员"}, {"Manager", "总管"}, {"Expedition Leader", "远征队长"},
        {"Mayor", "市长"}, {"Farmer", "农夫"}, {"Butcher", "屠夫"}, {"Tanner", "鞣革工"},
        {"Weaver", "织布工"}, {"Clothier", "裁缝"}, {"Jeweler", "珠宝匠"}, {"Fisherman", "渔夫"},
        {"MINING", "采矿"}, {"WOODCUTTING", "伐木"}, {"CARPENTRY", "木工"}, {"MASONRY", "石工"},
        {"BREWING", "酿酒"}, {"COOKING", "烹饪"}, {"WEAPONSMITHING", "武器锻造"},
        {"FORGE_WEAPON", "武器锻造"}, {"FORGE_ARMOR", "护甲锻造"}, {"PLANT", "种植"},
        // M2 内置劳动组与核心工种/分类回退词表
        {"Miners", "矿工"}, {"Woodcutters", "樵夫"}, {"Hunters", "猎人"},
        {"Planters", "种植工"}, {"Fishermen", "渔夫"}, {"Stonecutters", "切石工"},
        {"Engravers", "雕刻师"}, {"Plant Gatherers", "采集工"}, {"Haulers", "搬运工"},
        {"Orderlies", "医护勤务"}, {"Siege Operators", "攻城操作"},
        {"Mining", "采矿"}, {"Wood Cutting", "伐木"}, {"Carpentry", "木工"},
        {"Stone Cutting", "切石"}, {"Stone Carving", "石雕"}, {"Stone Engraving", "石刻"},
        {"Masonry", "石工"}, {"Farming (Fields)", "农田种植"}, {"Plant Gathering", "植物采集"},
        {"Brewing", "酿酒"}, {"Cooking", "烹饪"}, {"Fishing", "捕鱼"}, {"Hunting", "狩猎"},
        {"Furnace Operating", "熔炉冶炼"}, {"Weaponsmithing", "武器锻造"}, {"Armoring", "护甲锻造"},
        {"Blacksmithing", "铁艺锻造"}, {"Metalcrafting", "金属工艺"}, {"Gem Cutting", "宝石切割"},
        {"Gem Setting", "宝石镶嵌"}, {"Mechanics", "机械制造"}, {"Stone Hauling", "搬运石材"},
        {"Wood Hauling", "搬运木材"}, {"Food Hauling", "搬运食物"}, {"Item Hauling", "搬运物品"},
        {"Furniture Hauling", "搬运家具"}, {"Refuse Hauling", "清理垃圾"}, {"Burial", "遗体安葬"},
        {"Cleaning", "清扫"}, {"Diagnosis", "伤病诊断"}, {"Surgery", "外科手术"},
        {"Setting Bones", "正骨接骨"}, {"Suturing", "伤口缝合"}, {"Dressing Wounds", "伤口包扎"},
        {"Recovering Wounded", "救护伤员"}, {"Wall/Floor Construction", "建筑施工"},
        {"Stoneworking", "石工"}, {"Woodworking", "木工"}, {"Farming", "农牧"},
        {"Healthcare", "医疗"}, {"Metalsmithing", "冶金锻造"}, {"Jewelry", "珠宝"},
        {"Crafts", "工艺"}, {"Engineering", "工程器械"}, {"Hauling", "搬运"}, {"Other", "杂务"},
        {"Stockpile", "物资堆"}, {"Workshop", "工坊"}, {"Bed", "床铺"}, {"Tavern", "酒馆"},
        {"Hospital", "医院"}, {"Trade Depot", "贸易站"}, {"Farm Plot", "农田"},
        {"No Job", "空闲待命"}, {"Idle", "空闲"}, {"On Break", "休息中"},
        {"Mine", "挖掘矿石"}, {"Drink", "饮酒"}, {"Eat", "进食"}, {"Sleep", "睡眠"},
        // Phase 3: 12 矮人历月名
        {"Granite", "花岗月"}, {"Slate", "板岩月"}, {"Felsite", "长英月"},
        {"Hematite", "赤铁月"}, {"Malachite", "孔雀石月"}, {"Galena", "方铅月"},
        {"Limestone", "灰岩月"}, {"Sandstone", "砂岩月"}, {"Timber", "林木月"},
        {"Moonstone", "月长月"}, {"Opal", "蛋白石月"}, {"Obsidian", "黑曜月"},
        // Phase 3: 军团默认班次名与命令
        {"Off duty", "休整待命"}, {"Staggered training", "轮换训练"},
        {"Constant training", "持续训练"}, {"Ready", "战备执勤"},
        {"Active/Training", "战备训练"}, {"Inactive", "未激活"},
        {"Defend", "驻守防区"}, {"Patrol", "路线巡逻"}, {"Station", "定点驻守"},
        // Phase 3: 常见工单反应名与任务键
        {"BREW_DRINK_FROM_PLANT", "植物酿酒"}, {"BREW_DRINK_FROM_PLANT_GROWTH", "果叶酿酒"},
        {"Brew Drink from Plant", "用植物酿酒"}, {"PrepareMeal", "烹制熟食"},
        {"Prepare Lavish Meal", "烹制丰盛熟食"}, {"Prepare Fine Meal", "烹制精细熟食"},
        {"Prepare Easy Meal", "烹制简易熟食"}, {"MakeCharcoal", "烧制木炭"},
        {"Make Charcoal", "烧制木炭"}, {"ConstructBed", "制作木床"},
        {"ConstructBin", "制作储物箱"}, {"MakeBarrel", "制作木桶"},
        {"ConstructBlocks", "切制砖块"}, {"Make Rock Blocks", "切制石砖"},
        {"SmeltOre", "熔炼矿石"}, {"ForgeWeapon", "锻造武器"}, {"ForgeArmor", "锻造护甲"},
        {"MakeShield", "制作盾牌"}, {"MakeHelm", "制作头盔"}, {"MakePants", "制作护腿"},
        {"MakeGloves", "制作护手"}, {"MakeShoes", "制作战靴"}, {"MakeAmmo", "制造弹药"},
        {"MakeQuiver", "制作箭袋"}, {"MakeBackpack", "制作背包"}, {"MakeFlask", "制作水壶"},
        {"TAN_A_HIDE", "鞣制兽皮"}, {"RENDER_FAT", "炼制油脂"},
        {"MAKE_SOAP_FROM_TALLOW", "用油脂制皂"}, {"MAKE_SOAP_FROM_OIL", "用植物油制皂"},
        {"PIG_IRON_MAKING", "冶炼生铁"}, {"STEEL_MAKING", "冶炼精钢"},
        {"BRONZE_MAKING", "冶炼青铜"}, {"BISMUTH_BRONZE_MAKING", "冶炼铋青铜"},
        {"BITUMINOUS_COAL_TO_COKE", "烟煤炼焦"}, {"LIGNITE_TO_COKE", "褐煤炼焦"},
        {"MAKE_METAL_BOLTS", "锻造金属弩矢"}, {"MAKE_WOODEN_BOLTS", "削制木弩矢"},
        {"MAKE_BONE_BOLTS", "制作骨制弩矢"},
        // Phase 3: 常见车间类型键与名称
        {"Carpenters", "木匠工坊"}, {"Masons", "石匠工坊"}, {"Craftsdwarfs", "工艺工坊"},
        {"MetalsmithsForge", "铁匠熔炉"}, {"MagmaForge", "岩浆锻炉"}, {"Still", "酿酒坊"},
        {"Kitchen", "厨房"}, {"WoodFurnace", "烧炭炉"}, {"Smelter", "熔炼炉"},
        {"MagmaSmelter", "岩浆熔炼炉"}, {"Kiln", "窑炉"}, {"MagmaKiln", "岩浆窑炉"},
        {"GlassFurnace", "玻璃熔炉"}, {"MagmaGlassFurnace", "岩浆玻璃炉"},
        {"Butchers", "屠宰坊"}, {"Tanners", "鞣革坊"}, {"Loom", "织布机"},
        {"Clothiers", "裁缝铺"}, {"Leatherworks", "制革工坊"}, {"Jewelers", "珠宝工坊"},
        {"Mechanics", "机械工坊"}, {"Siege", "攻城工坊"}, {"Farmers", "农事工坊"},
        {"Fishery", "渔业工坊"}, {"Ashery", "制碱工坊"}, {"Dyers", "染坊"},
        {"Bowyers", "制弓工坊"}, {"SoapMaker", "制皂工坊"}, {"ScrewPress", "螺旋榨油机"},
        {"Quern", "手推磨"}, {"Millstone", "磨盘"},
        {"Carpenter's Workshop", "木匠工坊"}, {"Mason's Workshop", "石匠工坊"},
        {"Stoneworker's Workshop", "石工工坊"}, {"Craftsdwarf's Workshop", "工艺工坊"},
        {"Metalsmith's Forge", "铁匠熔炉"}, {"Magma Forge", "岩浆锻炉"},
        {"Wood Furnace", "烧炭炉"},
        // Phase 3: 物品条件键、常见武器护甲与材质
        {"DRINK", "酒水"}, {"FOOD", "食物"}, {"WOOD", "原木"}, {"LOG", "原木"},
        {"BAR", "金属锭"}, {"COAL", "燃料炭"}, {"CHARCOAL", "木炭"}, {"COKE", "焦炭"},
        {"BARREL", "木桶"}, {"BIN", "储物箱"}, {"BLOCKS", "砖块"}, {"BOULDER", "原石"},
        {"STONE", "石材"}, {"SKIN_TANNED", "皮革"}, {"LEATHER", "皮革"},
        {"THREAD", "纱线"}, {"CLOTH", "布匹"}, {"BONE", "骨头"}, {"INORGANIC", "无机石材"},
        {"METAL", "金属"}, {"WEAPON", "武器"}, {"HELM", "头盔"}, {"PANTS", "护腿"},
        {"GLOVES", "护手"}, {"SHOES", "战靴"}, {"AMMO", "弹药"}, {"QUIVER", "箭袋"},
        {"BACKPACK", "背包"}, {"FLASK", "水壶"},
        {"Battle Axe", "战斧"}, {"Short Sword", "短剑"}, {"War Hammer", "战锤"},
        {"Mace", "钉头锤"}, {"Spear", "长矛"}, {"Crossbow", "十字弩"},
        {"Pick", "矿镐"}, {"Bolts", "弩矢"}, {"Breastplate", "胸甲"},
        {"Mail Shirt", "锁子甲"}, {"Helm", "头盔"}, {"Cap", "铁帽"},
        {"Greaves", "胫甲"}, {"Gauntlets", "铁护手"}, {"High Boots", "高筒战靴"},
        {"Low Boots", "短靴"}, {"Shield", "圆盾"}, {"Buckler", "小圆盾"},
        {"Quiver", "箭袋"}, {"Backpack", "背包"}, {"Flask", "金属水壶"},
        {"Waterskin", "皮水袋"},
        {"Copper", "铜"}, {"Bronze", "青铜"}, {"Bismuth Bronze", "铋青铜"},
        {"Iron", "铁"}, {"Steel", "精钢"}, {"Silver", "银"}, {"Gold", "金"},
        {"Adamantine", "精金"}, {"Brass", "黄铜"}, {"Pig Iron", "生铁"},
        {"Leather", "皮革"}, {"Wood", "木制"}, {"Bone", "骨制"}, {"Cloth", "布制"},
        {"Silk", "丝绸"}, {"Metal", "金属"},
        // Phase 4: M5 储藏区类别与活动区/场所类型回退词表
        {"animals", "动物"}, {"food", "食物"}, {"furniture", "家具"}, {"corpses", "遗体"},
        {"refuse", "垃圾废料"}, {"stone", "石材"}, {"ammo", "弹药"}, {"coins", "钱币"},
        {"bars_blocks", "锭块砖石"}, {"gems", "宝石"}, {"finished_goods", "成品杂货"},
        {"leather", "皮革"}, {"cloth", "布匹"}, {"wood", "木材"}, {"weapons", "武器"},
        {"armor", "护甲"}, {"sheet", "纸张卷轴"}, {"mixed", "综合杂项"}, {"empty", "空置未设"},
        {"Dormitory", "集体宿舍"}, {"DiningHall", "餐厅"}, {"Shrine", "神龛"},
        {"WaterSource", "取水区"}, {"Dump", "垃圾倾倒区"}, {"SandCollection", "采砂区"},
        {"FishingArea", "垂钓区"}, {"Pond", "坑塘"}, {"MeetingHall", "集会大厅"},
        {"Pen", "牧场围栏"}, {"ClayCollection", "采陶土区"}, {"AnimalTraining", "驯兽区"},
        {"PlantGathering", "采集区"}, {"ArcheryRange", "靶场"}, {"MeadHall", "蜜酒大厅"},
        {"ThroneRoom", "王座厅"},
        {"HOSPITAL", "医院"}, {"INN_TAVERN", "旅店酒馆"}, {"TEMPLE", "神殿"},
        {"LIBRARY", "图书馆"}, {"GUILDHALL", "公会大厅"}, {"MEAD_HALL", "蜜酒大厅"},
        {"KEEP", "要塞主堡"}, {"MARKET", "集市"}, {"TOMB", "陵墓"},
        {"DUNGEON", "地牢"}, {"COUNTING_HOUSE", "账房"}, {"TOWER", "高塔"},
        // Phase 6: 常见地图地形与地块摘要回退词表
        {"Rough-hewn Rock Wall", "粗糙岩壁"}, {"Smooth Rock Wall", "打磨岩壁"},
        {"Stone Wall", "石墙"}, {"Constructed Wall", "砌筑墙体"},
        {"Fortification", "射击孔墙"}, {"Stone Floor", "石质地面"},
        {"Smooth Stone Floor", "打磨石地"}, {"Constructed Floor", "铺砌地面"},
        {"Soil Floor", "泥土地面"}, {"Soil Wall", "土壁"},
        {"Muddy Floor", "泥泞地面"}, {"Grass", "草地"},
        {"Dry Grass", "枯草地"}, {"Dead Grass", "焦枯草地"},
        {"Shrub", "灌木丛"}, {"Sapling", "树苗"}, {"Tree", "树木"},
        {"Tree Trunk", "树干"}, {"Tree Branches", "树枝"},
        {"Open Space", "露天空间"}, {"Upward Stairway", "上行阶梯"},
        {"Downward Stairway", "下行阶梯"}, {"Up/Down Stairway", "双向阶梯"},
        {"Upward Slope", "上行斜坡"}, {"Downward Slope", "下行斜坡"},
        {"Ramp", "斜坡"}, {"Ramp Top", "斜坡顶空"},
        {"Pebbles", "碎石地面"}, {"Boulder", "巨石"},
        {"Water", "水域"}, {"River", "河流"}, {"Brook", "溪流"},
        {"Magma", "岩浆"}, {"Ice", "冰面"}, {"Ice Wall", "冰壁"},
        {"Ice Floor", "冰质地面"}, {"Chasm", "深渊"},
        {"Mineral Vein", "矿脉"}, {"Rough-hewn Mineral Wall", "粗糙矿脉壁"},
        {"Furrowed Soil", "耕作泥土"}, {"Track", "矿车轨道"}, {"Pillar", "石柱"},
        {"unexplored", "未探索岩层"},
        // Phase 7: M6 建造蓝图、陷阱攻城、机械动力与常用建材回退词表
        {"Wall", "砌筑墙体"}, {"Floor", "铺砌地板"}, {"UpStair", "上行阶梯"},
        {"DownStair", "下行阶梯"}, {"UpDownStair", "双向阶梯"},
        {"TrackNS", "南北轨道"}, {"TrackEW", "东西轨道"}, {"TrackNSEW", "十字轨道"},
        {"TrackNE", "东北弯道轨道"}, {"TrackNW", "西北弯道轨道"},
        {"TrackSE", "东南弯道轨道"}, {"TrackSW", "西南弯道轨道"},
        {"TrackRampNS", "南北坡道轨道"}, {"TrackRampEW", "东西坡道轨道"},
        {"SOAP_MAKER", "肥皂坊"}, {"SCREW_PRESS", "螺旋压榨机"}, {"Screw Press", "螺旋压榨机"},
        {"Traction Bench", "牵引床"}, {"TractionBench", "牵引床"},
        {"Nest Box", "巢箱"}, {"NestBox", "巢箱"}, {"Hive", "蜂箱"},
        {"Bookcase", "书架"}, {"Slab", "纪念碑"}, {"Hatch", "舱口盖"},
        {"Wall Grate", "墙格栅"}, {"GrateWall", "墙格栅"},
        {"Floor Grate", "地格栅"}, {"GrateFloor", "地格栅"},
        {"Vertical Bars", "竖栏杆"}, {"BarsVertical", "竖栏杆"},
        {"Floor Bars", "地栏杆"}, {"BarsFloor", "地栏杆"},
        {"Support", "支柱"}, {"Glass Window", "玻璃窗"}, {"WindowGlass", "玻璃窗"},
        {"Gem Window", "宝石窗"}, {"WindowGem", "宝石窗"},
        {"Dirt Road", "土路"}, {"RoadDirt", "土路"},
        {"Paved Road", "铺石路"}, {"RoadPaved", "铺石路"},
        {"Pressure Plate", "压力板"}, {"PressurePlate", "压力板"},
        {"Cage Trap", "笼陷阱"}, {"CageTrap", "笼陷阱"},
        {"Stone-Fall Trap", "落石陷阱"}, {"StoneFallTrap", "落石陷阱"},
        {"Weapon Trap", "武器陷阱"}, {"WeaponTrap", "武器陷阱"},
        {"Track Stop", "轨道站"}, {"TrackStop", "轨道站"},
        {"Catapult", "投石机"}, {"Ballista", "弩炮"},
        {"Bolt Thrower", "射箭机"}, {"BoltThrower", "射箭机"},
        {"Gear Assembly", "齿轮组"}, {"GearAssembly", "齿轮组"},
        {"Horizontal Axle", "水平传动轴"}, {"AxleHorizontal", "水平传动轴"},
        {"Vertical Axle", "垂直传动轴"}, {"AxleVertical", "垂直传动轴"},
        {"Rollers", "滚筒输送带"}, {"WaterWheel", "水车"}, {"ScrewPump", "螺旋水泵"},
        {"TRAPPARTS", "机关"}, {"HATCH_COVER", "舱口盖"}, {"GRATE", "格栅"}, {"SLAB", "石碑"},
        {"granite boulder", "花岗岩原石"}, {"granite", "花岗岩"}, {"gabbro", "辉长岩"},
        {"diorite", "闪长岩"}, {"basalt", "玄武岩"}, {"dolomite", "白云岩"},
        {"marble", "大理岩"}, {"chalk", "白垩岩"}, {"shale", "页岩"},
        {"hematite", "赤铁矿"}, {"magnetite", "磁铁矿"}, {"limonite", "褐铁矿"},
        {"oak logs", "橡木原木"}, {"iron bars", "铁锭"},
        // Phase 8: 区域/作物/情绪/需求/属性/经济石材回退词表
        {"PenPasture", "牧场围栏"}, {"PitPond", "陷坑水塘"}, {"InnTavern", "酒馆旅店"},
        {"Plump Helmet", "肥满菇"}, {"Pig Tail", "猪尾草"}, {"Cave Wheat", "洞穴小麦"},
        {"Sweet Pod", "甜荚草"}, {"Quarry Bush", "采石灌木"}, {"Dimple Cup", "凹杯菇"},
        {"Calcite", "方解石"}, {"Native Copper", "自然铜"}, {"Tetrahedrite", "黝铜矿"},
        {"Cassiterite", "锡石"}, {"Sphalerite", "闪锌矿"}, {"Garnierite", "硅镁镍矿"},
        {"Bituminous Coal", "烟煤"}, {"Lignite", "褐煤"},
        {"Joy", "喜悦"}, {"Anger", "愤怒"}, {"Fear", "恐惧"}, {"Sadness", "悲伤"},
        {"DrinkAlcohol", "饮酒"}, {"PrayOrMeditate", "祈祷冥想"}, {"CraftObject", "制作器物"},
        {"STRENGTH", "力量"}, {"AGILITY", "敏捷"}, {"TOUGHNESS", "体魄"},
        {"ENDURANCE", "耐力"}, {"RECUPERATION", "自愈"}, {"DISEASE_RESISTANCE", "抗病"},
        {"ANALYTICAL_ABILITY", "分析力"}, {"FOCUS", "专注力"}, {"WILLPOWER", "意志力"},
        {"CREATIVITY", "创造力"}, {"INTUITION", "直觉"}, {"PATIENCE", "耐心"},
        {"MEMORY", "记忆力"}, {"LINGUISTIC_ABILITY", "语言力"}, {"SPATIAL_SENSE", "空间感"},
        {"MUSICALITY", "乐感"}, {"KINESTHETIC_SENSE", "动觉"}, {"EMPATHY", "共情"},
        {"SOCIAL_AWARENESS", "社交意识"},
        {"Dwarf", "矮人"}, {"Dog", "狗"}, {"Cat", "猫"}, {"Yak", "牦牛"},
        // Phase 9: 贵族职位、罪名、外交商品与世界据点回退词表
        {"EXPEDITION_LEADER", "远征队长"}, {"MAYOR", "市长"}, {"MANAGER", "工单总管"},
        {"BOOKKEEPER", "账房总管"}, {"BROKER", "贸易总管"}, {"CHIEF_MEDICAL_DWARF", "首席医师"},
        {"SHERIFF", "治安官"}, {"CAPTAIN_OF_THE_GUARD", "卫队长"}, {"HAMMERER", "行刑官"},
        {"MILITIA_COMMANDER", "民兵司令"}, {"BARON", "男爵"}, {"COUNT", "伯爵"},
        {"DUKE", "公爵"}, {"MONARCH", "君主"}, {"OUTPOST_LIAISON", "前哨联络官"},
        {"ProductionOrderViolation", "违抗生产政令"}, {"ExportViolation", "违抗出口禁令"},
        {"Murder", "谋杀"}, {"Theft", "盗窃"}, {"Vandalism", "蓄意破坏"},
        {"DisorderlyBehavior", "扰乱秩序"}, {"Treason", "叛国罪"}, {"Espionage", "间谍罪"},
        {"DarkFortress", "黑暗要塞"}, {"DarkPits", "黑暗深坑"}, {"MountainHalls", "群山大厅"},
        {"ForestRetreat", "森林隐居地"}, {"Town", "城镇"}, {"Hamlet", "村落"},
        {"Human", "人类"}, {"Elf", "精灵"}, {"Goblin", "哥布林"}, {"Kobold", "狗头人"},
    };
    for (const auto& [k, v] : kFallbackTerms) {
        builtin_.insert(k, v, false);
    }
}

bool I18nManager::loadJsonFileIntoLayer(const std::string& path, GlossaryLayer& layer, bool overwrite) {
    if (path.empty() || !isRegularFileSafe(path)) {
        return false;
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }

    ifs.seekg(0, std::ios::end);
    const std::streamoff sz = ifs.tellg();
    if (sz <= 0 || sz > 32 * 1024 * 1024) {
        return false;
    }
    ifs.seekg(0, std::ios::beg);

    std::string content(static_cast<size_t>(sz), '\0');
    if (!ifs.read(content.data(), sz)) {
        return false;
    }

    std::string_view sv(content);
    size_t pos = 0;
    // 跳过可选 UTF-8 BOM
    if (sv.size() >= 3 &&
        static_cast<unsigned char>(sv[0]) == 0xEFu &&
        static_cast<unsigned char>(sv[1]) == 0xBBu &&
        static_cast<unsigned char>(sv[2]) == 0xBFu) {
        pos = 3;
    }

    skipJsonWhitespace(sv, pos);
    if (pos >= sv.size() || sv[pos] != '{') {
        return false;
    }
    ++pos;

    std::string key;
    std::string val;
    bool loaded_any = false;

    while (pos < sv.size()) {
        skipJsonWhitespace(sv, pos);
        if (pos >= sv.size()) {
            break;
        }
        if (sv[pos] == '}') {
            return true;
        }
        if (!parseJsonString(sv, pos, key)) {
            return loaded_any;
        }
        skipJsonWhitespace(sv, pos);
        if (pos >= sv.size() || sv[pos] != ':') {
            return loaded_any;
        }
        ++pos;
        skipJsonWhitespace(sv, pos);
        if (!parseJsonString(sv, pos, val)) {
            return loaded_any;
        }
        if (!key.empty() && !val.empty()) {
            layer.insert(key, val, overwrite);
            loaded_any = true;
        }
        skipJsonWhitespace(sv, pos);
        if (pos < sv.size() && sv[pos] == ',') {
            ++pos;
        } else if (pos < sv.size() && sv[pos] == '}') {
            return true;
        } else {
            return loaded_any;
        }
    }
    return loaded_any;
}

void I18nManager::addTemplate(std::string_view source, std::string_view replacement) {
    TemplateRule rule;
    size_t start = 0;
    while (start < source.size()) {
        const auto open = source.find_first_of("{}", start);
        if (open == std::string_view::npos) break;
        if (source[open] != '{' || open + 2 >= source.size() || source[open + 2] != '}' ||
            std::string_view("dsepnk").find(source[open + 1]) == std::string_view::npos) return;
        rule.literals.emplace_back(source.substr(start, open - start));
        rule.captures.push_back(source[open + 1]);
        start = open + 3;
    }
    rule.literals.emplace_back(source.substr(start));
    if (rule.captures.empty()) return;
    size_t total = 0, longest = 0;
    std::string bucket;
    for (const auto& literal : rule.literals) {
        total += literal.size();
        longest = std::max(longest, literal.size());
        if (bucket.empty() && !literal.empty()) bucket = toAsciiLowerString(std::string_view(literal).substr(0, 4));
    }
    if (total < 6 || longest < 4) return;

    std::array<size_t, 256> sequential{};
    start = 0;
    while (start < replacement.size()) {
        const auto open = replacement.find_first_of("{}", start);
        if (open == std::string_view::npos) break;
        const auto close = replacement.find('}', open + 1);
        if (replacement[open] != '{' || close == std::string_view::npos) return;
        const auto token = replacement.substr(open + 1, close - open - 1);
        if (token.empty() || std::string_view("dsepnk").find(token.front()) == std::string_view::npos) return;
        size_t occurrence = 0;
        if (token.size() == 1) occurrence = ++sequential[static_cast<unsigned char>(token.front())];
        else {
            for (char c : token.substr(1)) {
                if (c < '0' || c > '9' || occurrence > rule.captures.size()) return;
                occurrence = occurrence * 10 + static_cast<size_t>(c - '0');
            }
            if (!occurrence) return;
        }
        size_t capture = 0, count = 0;
        for (; capture < rule.captures.size(); ++capture) {
            if (rule.captures[capture] == token.front() && ++count == occurrence) break;
        }
        if (capture == rule.captures.size()) return;
        rule.output.push_back({std::string(replacement.substr(start, open - start)), capture});
        start = close + 1;
    }
    rule.output.push_back({std::string(replacement.substr(start)), std::string_view::npos});
    template_buckets_[bucket].push_back(templates_.size());
    templates_.push_back(std::move(rule));
}

void I18nManager::parseDfcnTranslationsTsv(const std::string& path) {
    if (!isRegularFileSafe(path)) return;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        std::fprintf(stderr, "chronicle-ui: cannot open optional DFCN TSV, skipping: %s\n", path.c_str());
        return;
    }
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::string_view sv(line);
        const auto tab1 = sv.find('\t');
        if (tab1 == std::string_view::npos) continue;
        const auto source = sv.substr(0, tab1);
        if (source.empty() || source.size() > 512 || hasInternalDomain(source)) continue;
        const auto tab2 = sv.find('\t', tab1 + 1);
        const auto replacement = sv.substr(tab1 + 1, tab2 == std::string_view::npos ? tab2 : tab2 - tab1 - 1);
        const auto flags = tab2 == std::string_view::npos ? std::string_view{} : sv.substr(tab2 + 1, sv.find('\t', tab2 + 1) - tab2 - 1);
        if (replacement.empty() || flags.find_first_of("qabuvD") != std::string_view::npos) continue;
        const bool full_ui = flags.find('P') != std::string_view::npos;
        const bool scoped = flags.find('h') != std::string_view::npos;
        const bool templated = flags.find('t') != std::string_view::npos;
        if (source.find_first_of("{}") != std::string_view::npos) {
            if (templated && (full_ui || !scoped)) addTemplate(source, replacement);
        } else if (!templated && (!scoped || full_ui) && replacement.find_first_of("{}") == std::string_view::npos) {
            dfcn_.insert(source, replacement, false);
        }
    }
    if (ifs.bad()) {
        std::fprintf(stderr, "chronicle-ui: optional DFCN TSV read failed, skipping remainder: %s\n", path.c_str());
    }
}

void I18nManager::parseDfcnProceduralTsv(const std::string& path) {
    if (!isRegularFileSafe(path)) {
        return;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        std::fprintf(stderr, "chronicle-ui: cannot open optional DFCN TSV, skipping: %s\n", path.c_str());
        return;
    }

    std::vector<char> io_buf(32 * 1024);
    ifs.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));

    std::string line;
    line.reserve(128);

    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }

        std::string_view sv(line);
        const size_t tab1 = sv.find('\t');
        if (tab1 == std::string_view::npos) {
            continue;
        }
        std::string_view source = sv.substr(0, tab1);
        if (source.empty() || source.size() > 512 || source.find('{') != std::string_view::npos) {
            continue;
        }

        const size_t tab2 = sv.find('\t', tab1 + 1);
        std::string_view replacement = (tab2 == std::string_view::npos)
            ? sv.substr(tab1 + 1)
            : sv.substr(tab1 + 1, tab2 - tab1 - 1);
        if (tab2 != std::string_view::npos) {
            const auto tab3 = sv.find('\t', tab2 + 1);
            if (fs::path(path).filename() == "instrument-translations.tsv") {
                source = replacement;
                replacement = sv.substr(tab2 + 1, tab3 == std::string_view::npos ? tab3 : tab3 - tab2 - 1);
            } else if (replacement == "HEAD" || replacement == "ADJ" || replacement == "OF") {
                replacement = sv.substr(tab2 + 1, tab3 == std::string_view::npos ? tab3 : tab3 - tab2 - 1);
            }
        }
        if (source.empty() || source.size() > 512 || source.find_first_of("{}") != std::string_view::npos ||
            hasInternalDomain(source) || replacement.empty() || replacement.find_first_of("{}") != std::string_view::npos) {
            continue;
        }

        // 不覆盖 translations.tsv 中已收录的条目
        dfcn_.insert(source, replacement, false);
    }
    if (ifs.bad()) {
        std::fprintf(stderr, "chronicle-ui: optional DFCN TSV read failed, skipping remainder: %s\n", path.c_str());
    }
}

void I18nManager::discoverAndLoadDfcn(const std::string& game_root_path) {
    dfcn_.clear();
    templates_.clear();
    template_buckets_.clear();
    status_.dfcn_templates = 0;
    status_.dfcn_detected = false;
    status_.dfcn_runtime_dir.clear();
    status_.dfcn_entries = 0;

    std::vector<fs::path> candidates;
    if (!game_root_path.empty()) {
        fs::path root(game_root_path);
        candidates.push_back(root / "dfcn" / "data" / "runtime");
        candidates.push_back(root / ".." / ".." / "workshop" / "content" / "975370" / "3811193379" / "DFCN" / "dfcn" / "data" / "runtime");
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        candidates.push_back(fs::path(home) / ".local" / "share" / "Steam" / "steamapps" /
                             "workshop" / "content" / "975370" / "3811193379" / "DFCN" / "dfcn" / "data" / "runtime");
    }

    fs::path found_dir;
    for (const auto& candidate : candidates) {
        if (!isDirectorySafe(candidate)) {
            continue;
        }
        if (isRegularFileSafe(candidate / "translations.tsv") ||
            isRegularFileSafe(candidate / "procedural-terms.tsv") ||
            isRegularFileSafe(candidate / "instrument-translations.tsv") ||
            isRegularFileSafe(candidate / "font.otf")) {
            std::error_code ec;
            fs::path norm = fs::weakly_canonical(candidate, ec);
            found_dir = ec ? candidate.lexically_normal() : norm;
            break;
        }
    }

    if (found_dir.empty()) {
        return;
    }

    status_.dfcn_detected = true;
    status_.dfcn_runtime_dir = found_dir.string();

    dfcn_.reserve(40000);
    parseDfcnTranslationsTsv((found_dir / "translations.tsv").string());
    for (const auto name : {"procedural-terms.tsv", "instrument-translations.tsv"}) {
        parseDfcnProceduralTsv((found_dir / name).string());
    }
    status_.dfcn_templates = templates_.size();
    status_.dfcn_entries = dfcn_.exact.size();
}

void I18nManager::loadAll(const std::string& game_root_path,
                          const std::string& hack_root_path,
                          const std::string& custom_glossary_path) {
    dynamic_cache_.clear();
    builtin_.clear();
    builtin_.reserve(512);
    loadEmbeddedFallback();

    std::vector<fs::path> builtin_candidates;
    if (!hack_root_path.empty()) {
        builtin_candidates.push_back(fs::path(hack_root_path) / "data" / "chronicle-ui" / "i18n" / "zh_CN_glossary.json");
    }
    if (!game_root_path.empty()) {
        builtin_candidates.push_back(fs::path(game_root_path) / "data" / "chronicle-ui" / "i18n" / "zh_CN_glossary.json");
        builtin_candidates.push_back(fs::path(game_root_path) / "data" / "i18n" / "zh_CN_glossary.json");
    }
    builtin_candidates.push_back(fs::path("data") / "chronicle-ui" / "i18n" / "zh_CN_glossary.json");
    builtin_candidates.push_back(fs::path("data") / "i18n" / "zh_CN_glossary.json");

    for (const auto& p : builtin_candidates) {
        if (loadJsonFileIntoLayer(p.string(), builtin_, true)) {
            break;
        }
    }
    status_.builtin_entries = builtin_.exact.size();

    discoverAndLoadDfcn(game_root_path);
    setUiLanguage(configured_ui_language_);
    reloadUserGlossary(game_root_path, custom_glossary_path);
}

void I18nManager::reloadUserGlossary(const std::string& game_root_path,
                                     const std::string& custom_glossary_path) {
    dynamic_cache_.clear();
    user_.clear();
    status_.user_entries = 0;

    if (!custom_glossary_path.empty()) {
        loadJsonFileIntoLayer(custom_glossary_path, user_, true);
    } else if (!game_root_path.empty()) {
        fs::path default_user_path = fs::path(game_root_path) / "dfhack-config" / "chronicle-ui-glossary.json";
        if (isRegularFileSafe(default_user_path)) {
            loadJsonFileIntoLayer(default_user_path.string(), user_, true);
        }
    }
    status_.user_entries = user_.exact.size();
}

bool I18nManager::detectSystemPrefersChinese() noexcept {
#if defined(_WIN32)
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
#else
    for (const auto name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (value && value[0] != '\0') return std::string_view(value).starts_with("zh");
    }
    return false;
#endif
}

UiLanguage I18nManager::resolveUiLanguage(UiLanguage configured, bool dfcn_detected, bool system_prefers_zh) noexcept {
    if (configured == UiLanguage::ZhCn || configured == UiLanguage::EnUs) return configured;
    return dfcn_detected || system_prefers_zh ? UiLanguage::ZhCn : UiLanguage::EnUs;
}

void I18nManager::setUiLanguage(UiLanguage configured) noexcept {
    configured_ui_language_ = configured;
    status_.resolved_ui_language = resolveUiLanguage(configured, status_.dfcn_detected, detectSystemPrefersChinese());
}

void I18nManager::trimDynamicCacheIfNeeded() const noexcept {
    if (dynamic_cache_.size() >= kDynamicCacheLimit) dynamic_cache_.clear();
}

bool I18nManager::findTerm(std::string_view raw, std::string_view& hit) const noexcept {
    return user_.find(raw, hit) || dfcn_.find(raw, hit) || builtin_.find(raw, hit);
}

bool I18nManager::findInflectedTerm(std::string_view raw, std::string_view& hit) const noexcept {
    if (findTerm(raw, hit)) return hasChinese(hit);
    // 优先去 s，保留 axes -> axe、boulders -> boulder；再尝试 boxes -> box。
    if (raw.size() > 2 && raw.ends_with('s') && findTerm(raw.substr(0, raw.size() - 1), hit)) return hasChinese(hit);
    if (raw.size() > 3 && raw.ends_with("es") && findTerm(raw.substr(0, raw.size() - 2), hit)) return hasChinese(hit);
    return false;
}

std::string I18nManager::translateNested(std::string_view raw, unsigned depth) const {
    std::string_view hit;
    if (findTerm(raw, hit)) return std::string(hit);
    return depth <= 2 ? translateDynamic(raw, depth) : std::string{};
}

std::string I18nManager::matchTemplates(std::string_view raw, unsigned depth) const {
    const auto lower = toAsciiLowerString(raw);
    std::vector<size_t> candidates;
    // 首字面段可能位于捕获之后；只探测 1..4 字节桶，不遍历全部规则。
    for (size_t pos = 0; pos < lower.size(); ++pos) {
        for (size_t len = 1; len <= 4 && pos + len <= lower.size(); ++len) {
            const auto it = template_buckets_.find(std::string_view(lower).substr(pos, len));
            if (it != template_buckets_.end()) candidates.insert(candidates.end(), it->second.begin(), it->second.end());
        }
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    for (const auto index : candidates) {
        const auto& rule = templates_[index];
        if (raw.size() < rule.literals.front().size() ||
            !asciiEqual(raw.substr(0, rule.literals.front().size()), rule.literals.front())) continue;
        std::vector<std::string_view> captures(rule.captures.size());
        size_t budget = 4096; // 有界回溯，避免连续占位符在渲染线程上组合爆炸。
        const auto match = [&](const auto& self, size_t slot, size_t pos) -> bool {
            if (!budget) return false;
            --budget;
            if (slot == rule.captures.size()) return pos == raw.size();
            const auto& next = rule.literals[slot + 1];
            for (size_t end = pos + 1; end + next.size() <= raw.size(); ++end) {
                const auto capture = raw.substr(pos, end - pos);
                if (rule.captures[slot] == 'd' && !isInteger(capture)) continue;
                if (!asciiEqual(raw.substr(end, next.size()), next)) continue;
                captures[slot] = capture;
                if (self(self, slot + 1, end + next.size())) return true;
                if (!budget) return false;
            }
            return false;
        };
        if (!match(match, 0, rule.literals.front().size())) continue;
        std::string result;
        for (const auto& part : rule.output) {
            result += part.literal;
            if (part.capture == std::string_view::npos) continue;
            const auto capture = captures[part.capture];
            const auto type = rule.captures[part.capture];
            if (type == 's') {
                const auto translated = translateNested(capture, depth + 1);
                result += hasChinese(translated) ? translated : std::string(capture);
            } else if (type == 'e' || type == 'p' || type == 'n') {
                std::string_view hit;
                result += findTerm(capture, hit) ? hit : capture;
            } else result += capture;
        }
        if (hasChinese(result)) return result;
    }
    return {};
}

std::string I18nManager::translateDynamic(std::string_view raw, unsigned depth) const {
    if (raw.empty() || raw.size() > 512) return {};
    auto core = raw;
    bool stripped = true;
    while (stripped && !core.empty()) {
        stripped = false;
        // 数量后缀先剥离，随后剥离核心两侧的品质标记。
        size_t digits = core.size();
        while (digits && core[digits - 1] >= '0' && core[digits - 1] <= '9') --digits;
        if (digits < core.size() && digits && core[digits - 1] == 'x') {
            core = core.substr(0, digits - 1);
            stripped = true;
        } else if (core.ends_with(']')) {
            const auto open = core.rfind('[');
            if (open != std::string_view::npos && open && isInteger(core.substr(open + 1, core.size() - open - 2))) {
                core = core.substr(0, open);
                stripped = true;
            }
        }
        size_t leading = 0;
        while (leading < core.size() && core[leading] >= '0' && core[leading] <= '9') ++leading;
        if (leading && leading < core.size() && core[leading] == ' ') {
            core.remove_prefix(leading + 1);
            stripped = true;
        }
        for (const auto& [left, right] : {std::pair<std::string_view, std::string_view>{"-", "-"},
                                        {"+", "+"}, {"*", "*"}, {"≡", "≡"}, {"☼", "☼"},
                                        {"«", "»"}, {"(", ")"}, {"[", "]"}}) {
            if (core.size() > left.size() + right.size() && core.starts_with(left) && core.ends_with(right)) {
                core.remove_prefix(left.size());
                core.remove_suffix(right.size());
                stripped = true;
                break;
            }
        }
        while (!core.empty() && core.front() == ' ') { core.remove_prefix(1); stripped = true; }
        while (!core.empty() && core.back() == ' ') { core.remove_suffix(1); stripped = true; }
    }
    if (core.size() != raw.size() && !core.empty()) {
        const auto translated = translateNested(core, depth + 1);
        if (hasChinese(translated)) {
            const auto offset = static_cast<size_t>(core.data() - raw.data());
            return std::string(raw.substr(0, offset)) + translated + std::string(raw.substr(offset + core.size()));
        }
    }
    if (auto translated = matchTemplates(raw, depth); !translated.empty()) return translated;

    for (const auto& [prefix, verb] : {std::pair<std::string_view, std::string_view>{"Make ", "制作"},
                                     {"Construct ", "建造"}, {"Forge ", "锻造"}, {"Smelt ", "熔炼"},
                                     {"Brew ", "酿造"}, {"Prepare ", "制备"}}) {
        if (raw.size() <= prefix.size() || !asciiEqual(raw.substr(0, prefix.size()), prefix)) continue;
        const auto object = raw.substr(prefix.size());
        std::string_view hit;
        if (findInflectedTerm(object, hit)) return std::string(verb) + std::string(hit);
        if (depth < 2) {
            auto translated = translateDynamic(object, depth + 1);
            if (hasChinese(translated)) return std::string(verb) + translated;
        }
    }
    for (const auto& [prefix, verb] : {std::pair<std::string_view, std::string_view>{"Encrust ", "镶嵌"}, {"Decorate ", "装饰"}}) {
        if (raw.size() <= prefix.size() || !asciiEqual(raw.substr(0, prefix.size()), prefix)) continue;
        const auto lower = toAsciiLowerString(raw);
        const auto with = lower.find(" with ", prefix.size());
        if (with == std::string::npos) continue;
        const auto object = translateNested(raw.substr(prefix.size(), with - prefix.size()), depth + 1);
        const auto material = translateNested(raw.substr(with + 6), depth + 1);
        if (hasChinese(object) && hasChinese(material)) return "用" + material + std::string(verb) + object;
    }

    // 整个短语的单复数变体仍属于词表命中，无需拆成多个词组。
    std::string_view inflected;
    if (findInflectedTerm(raw, inflected)) return std::string(inflected);

    // 短复合名词：最长词组优先，所有实词都必须命中，拒绝未知人名与地名。
    std::array<std::string_view, 6> words{};
    size_t count = 0, start = 0;
    while (start < raw.size()) {
        if (count == words.size()) return {};
        const auto space = raw.find(' ', start);
        const auto end = space == std::string_view::npos ? raw.size() : space;
        if (end == start) return {};
        words[count++] = raw.substr(start, end - start);
        start = end + 1;
    }
    if (count < 2) return {};
    std::string result;
    size_t hits = 0;
    for (size_t i = 0; i < count;) {
        bool found = false;
        for (size_t end = count; end > i; --end) {
            const auto phrase = raw.substr(static_cast<size_t>(words[i].data() - raw.data()),
                static_cast<size_t>(words[end - 1].data() + words[end - 1].size() - words[i].data()));
            std::string_view hit;
            bool matched = findInflectedTerm(phrase, hit);
            // DFCN 的形容词前缀有时把分隔空格保存在原文中（如 "Rough-hewn "）。
            if (!matched && end < count) {
                const auto with_space = raw.substr(static_cast<size_t>(phrase.data() - raw.data()), phrase.size() + 1);
                matched = findTerm(with_space, hit) && hasChinese(hit);
            }
            if (!matched) continue;
            result += hit;
            ++hits;
            i = end;
            found = true;
            break;
        }
        if (found) continue;
        if (i && i + 1 < count) {
            const auto word = words[i];
            if (asciiEqual(word, "of") || asciiEqual(word, "with") || asciiEqual(word, "from")) {
                result += asciiEqual(word, "of") ? "的" : asciiEqual(word, "with") ? "配" : "来自";
                ++i;
                continue;
            }
        }
        return {};
    }
    return hits >= 2 ? result : std::string{};
}

std::string_view I18nManager::translateTerm(std::string_view raw, GlossaryMode mode) const noexcept {
    if (mode == GlossaryMode::Original || raw.empty()) return raw;
    std::string_view hit;
    if (findTerm(raw, hit)) return hit;
    if (const auto it = dynamic_cache_.find(raw); it != dynamic_cache_.end()) return it->second;
    // 达到上限后停止新增；已有 string_view 在同一帧内持续有效。
    if (dynamic_cache_.size() >= kDynamicCacheLimit) return raw;
    auto translated = translateDynamic(raw, 0);
    if (!hasChinese(translated)) return raw;
    return dynamic_cache_.try_emplace(std::string(raw), std::move(translated)).first->second;
}

namespace {

struct HanziPinyinEntry {
    uint16_t cp;
    const char* py;
};

constexpr std::array<HanziPinyinEntry, 1523> kHanziPinyinTable = {{
    {0x4E00u, "yi"}, {0x4E03u, "qi"}, {0x4E09u, "san"}, {0x4E0Au, "shang"}, {0x4E0Bu, "xia"}, {0x4E0Du, "bu"},
    {0x4E0Eu, "yu"}, {0x4E13u, "zhuan"}, {0x4E14u, "qie"}, {0x4E16u, "shi"}, {0x4E18u, "qiu"}, {0x4E1Au, "ye"},
    {0x4E1Bu, "cong"}, {0x4E1Cu, "dong"}, {0x4E1Du, "si"}, {0x4E22u, "diu"}, {0x4E25u, "yan"}, {0x4E27u, "sang"},
    {0x4E2Au, "ge"}, {0x4E2Du, "zhong"}, {0x4E30u, "feng"}, {0x4E32u, "chuan"}, {0x4E34u, "lin"}, {0x4E38u, "wan"},
    {0x4E3Au, "wei"}, {0x4E3Bu, "zhu"}, {0x4E3Du, "li"}, {0x4E3Eu, "ju"}, {0x4E45u, "jiu"}, {0x4E49u, "yi"}, {0x4E4Bu, "zhi"},
    {0x4E4Fu, "fa"}, {0x4E50u, "le"}, {0x4E58u, "cheng"}, {0x4E60u, "xi"}, {0x4E66u, "shu"}, {0x4E71u, "luan"},
    {0x4E73u, "ru"}, {0x4E86u, "le"}, {0x4E88u, "yu"}, {0x4E89u, "zheng"}, {0x4E8Bu, "shi"}, {0x4E8Cu, "er"},
    {0x4E8Eu, "yu"}, {0x4E91u, "yun"}, {0x4E92u, "hu"}, {0x4E94u, "wu"}, {0x4E95u, "jing"}, {0x4EA1u, "wang"},
    {0x4EA4u, "jiao"}, {0x4EA7u, "chan"}, {0x4EABu, "xiang"}, {0x4EAEu, "liang"}, {0x4EB2u, "qin"}, {0x4EBAu, "ren"},
    {0x4EC1u, "ren"}, {0x4EC5u, "jin"}, {0x4ECDu, "reng"}, {0x4ECEu, "cong"}, {0x4ED6u, "ta"}, {0x4EE3u, "dai"},
    {0x4EE4u, "ling"}, {0x4EE5u, "yi"}, {0x4EF0u, "yang"}, {0x4EF2u, "zhong"}, {0x4EF6u, "jian"}, {0x4EF7u, "jia"},
    {0x4EFBu, "ren"}, {0x4EFDu, "fen"}, {0x4F0Du, "wu"}, {0x4F10u, "fa"}, {0x4F11u, "xiu"}, {0x4F18u, "you"},
    {0x4F1Au, "hui"}, {0x4F1Fu, "wei"}, {0x4F20u, "chuan"}, {0x4F24u, "shang"}, {0x4F26u, "lun"}, {0x4F2Fu, "bo"},
    {0x4F30u, "gu"}, {0x4F34u, "ban"}, {0x4F38u, "shen"}, {0x4F46u, "dan"}, {0x4F4Du, "wei"}, {0x4F4Eu, "di"},
    {0x4F4Fu, "zhu"}, {0x4F53u, "ti"}, {0x4F55u, "he"}, {0x4F59u, "yu"}, {0x4F5Cu, "zuo"}, {0x4F60u, "ni"},
    {0x4F63u, "yong"}, {0x4F73u, "jia"}, {0x4F7Fu, "shi"}, {0x4F8Bu, "li"}, {0x4F9Bu, "gong"}, {0x4F9Du, "yi"},
    {0x4FA0u, "xia"}, {0x4FA6u, "zhen"}, {0x4FA7u, "ce"}, {0x4FB5u, "qin"}, {0x4FBFu, "bian"}, {0x4FDDu, "bao"},
    {0x4FE1u, "xin"}, {0x4FEEu, "xiu"}, {0x500Du, "bei"}, {0x5012u, "dao"}, {0x5019u, "hou"}, {0x501Fu, "jie"},
    {0x5026u, "juan"}, {0x503Cu, "zhi"}, {0x503Eu, "qing"}, {0x504Fu, "pian"}, {0x505Au, "zuo"}, {0x505Cu, "ting"},
    {0x5065u, "jian"}, {0x5076u, "ou"}, {0x507Fu, "chang"}, {0x50A8u, "chu"}, {0x50CFu, "xiang"}, {0x513Fu, "er"},
    {0x5141u, "yun"}, {0x5143u, "yuan"}, {0x5145u, "chong"}, {0x5148u, "xian"}, {0x5149u, "guang"}, {0x514Du, "mian"},
    {0x515Cu, "dou"}, {0x5165u, "ru"}, {0x5168u, "quan"}, {0x516Cu, "gong"}, {0x5171u, "gong"}, {0x5173u, "guan"},
    {0x5174u, "xing"}, {0x5175u, "bing"}, {0x5176u, "qi"}, {0x5177u, "ju"}, {0x517Bu, "yang"}, {0x517Cu, "jian"},
    {0x517Du, "shou"}, {0x5185u, "nei"}, {0x518Cu, "ce"}, {0x518Du, "zai"}, {0x5192u, "mao"}, {0x5199u, "xie"},
    {0x519Bu, "jun"}, {0x519Cu, "nong"}, {0x51A0u, "guan"}, {0x51A5u, "ming"}, {0x51ACu, "dong"}, {0x51B0u, "bing"},
    {0x51B2u, "chong"}, {0x51B3u, "jue"}, {0x51B6u, "ye"}, {0x51BBu, "dong"}, {0x51C0u, "jing"}, {0x51C6u, "zhun"},
    {0x51CFu, "jian"}, {0x51D1u, "cou"}, {0x51F9u, "ao"}, {0x51FAu, "chu"}, {0x51FBu, "ji"}, {0x51FFu, "zao"},
    {0x5200u, "dao"}, {0x5206u, "fen"}, {0x5207u, "qie"}, {0x5211u, "xing"}, {0x5212u, "hua"}, {0x5217u, "lie"},
    {0x5219u, "ze"}, {0x521Bu, "chuang"}, {0x521Du, "chu"}, {0x5220u, "shan"}, {0x5224u, "pan"}, {0x5229u, "li"},
    {0x522Bu, "bie"}, {0x5230u, "dao"}, {0x5236u, "zhi"}, {0x5237u, "shua"}, {0x523Au, "ci"}, {0x523Bu, "ke"},
    {0x5242u, "ji"}, {0x524Au, "xue"}, {0x524Du, "qian"}, {0x5251u, "jian"}, {0x5256u, "pou"}, {0x5269u, "sheng"},
    {0x526Au, "jian"}, {0x526Fu, "fu"}, {0x5272u, "ge"}, {0x529Bu, "li"}, {0x529Eu, "ban"}, {0x529Fu, "gong"},
    {0x52A0u, "jia"}, {0x52A1u, "wu"}, {0x52A8u, "dong"}, {0x52A9u, "zhu"}, {0x52ABu, "jie"}, {0x52B3u, "lao"},
    {0x52BFu, "shi"}, {0x52C7u, "yong"}, {0x52D2u, "le"}, {0x52E4u, "qin"}, {0x52FEu, "gou"}, {0x5305u, "bao"},
    {0x5315u, "bi"}, {0x5316u, "hua"}, {0x5317u, "bei"}, {0x5320u, "jiang"}, {0x5339u, "pi"}, {0x533Au, "qu"},
    {0x533Bu, "yi"}, {0x5341u, "shi"}, {0x5347u, "sheng"}, {0x534Eu, "hua"}, {0x534Fu, "xie"}, {0x5353u, "zhuo"},
    {0x5355u, "dan"}, {0x5357u, "nan"}, {0x535Au, "bo"}, {0x5360u, "zhan"}, {0x5361u, "ka"}, {0x5367u, "wo"},
    {0x536Bu, "wei"}, {0x5371u, "wei"}, {0x5373u, "ji"}, {0x5377u, "juan"}, {0x5378u, "xie"}, {0x5385u, "ting"},
    {0x5386u, "li"}, {0x538Bu, "ya"}, {0x538Cu, "yan"}, {0x539Fu, "yuan"}, {0x53A8u, "chu"}, {0x53BBu, "qu"},
    {0x53C2u, "can"}, {0x53C9u, "cha"}, {0x53CAu, "ji"}, {0x53CBu, "you"}, {0x53CCu, "shuang"}, {0x53CDu, "fan"},
    {0x53D1u, "fa"}, {0x53D6u, "qu"}, {0x53D7u, "shou"}, {0x53D8u, "bian"}, {0x53DBu, "pan"}, {0x53E0u, "die"},
    {0x53E3u, "kou"}, {0x53E4u, "gu"}, {0x53E6u, "ling"}, {0x53EAu, "zhi"}, {0x53ECu, "zhao"}, {0x53EFu, "ke"}, {0x53F0u, "tai"},
    {0x53F2u, "shi"}, {0x53F3u, "you"}, {0x53F6u, "ye"}, {0x53F7u, "hao"}, {0x53F8u, "si"}, {0x5404u, "ge"},
    {0x5408u, "he"}, {0x540Au, "diao"}, {0x540Cu, "tong"}, {0x540Du, "ming"}, {0x540Eu, "hou"}, {0x5411u, "xiang"},
    {0x541Bu, "jun"}, {0x541Fu, "yin"}, {0x5426u, "fou"}, {0x542Bu, "han"}, {0x542Cu, "ting"}, {0x542Fu, "qi"},
    {0x5438u, "xi"}, {0x5448u, "cheng"}, {0x544Au, "gao"}, {0x5458u, "yuan"}, {0x5468u, "zhou"}, {0x547Du, "ming"},
    {0x548Cu, "he"}, {0x54C0u, "ai"}, {0x54C1u, "pin"}, {0x54CDu, "xiang"}, {0x54E5u, "ge"}, {0x54E8u, "shao"},
    {0x54F2u, "zhe"}, {0x5524u, "huan"}, {0x552Eu, "shou"}, {0x5546u, "shang"}, {0x5582u, "wei"}, {0x559Cu, "xi"}, {0x5668u, "qi"},
    {0x56CAu, "nang"}, {0x56DAu, "qiu"}, {0x56DBu, "si"}, {0x56DEu, "hui"}, {0x56E0u, "yin"}, {0x56E2u, "tuan"},
    {0x56F0u, "kun"}, {0x56F4u, "wei"}, {0x56FAu, "gu"}, {0x56FDu, "guo"}, {0x56FEu, "tu"}, {0x5706u, "yuan"},
    {0x571Fu, "tu"}, {0x5728u, "zai"}, {0x5730u, "di"}, {0x573Au, "chang"}, {0x573Eu, "ji"}, {0x5740u, "zhi"},
    {0x5747u, "jun"}, {0x574Au, "fang"}, {0x574Fu, "huai"}, {0x5750u, "zuo"}, {0x5751u, "keng"}, {0x5757u, "kuai"},
    {0x575Eu, "wu"}, {0x5761u, "po"}, {0x576Fu, "pi"}, {0x5782u, "chui"}, {0x5783u, "la"}, {0x578Bu, "xing"},
    {0x579Bu, "duo"}, {0x57A6u, "ken"}, {0x57A9u, "e"}, {0x57CEu, "cheng"}, {0x57DFu, "yu"}, {0x57FAu, "ji"},
    {0x5806u, "dui"}, {0x5821u, "bao"}, {0x584Cu, "ta"}, {0x5854u, "ta"}, {0x5858u, "tang"}, {0x585Eu, "se"},
    {0x586Bu, "tian"}, {0x5883u, "jing"}, {0x5893u, "mu"}, {0x5899u, "qiang"}, {0x589Eu, "zeng"}, {0x58C1u, "bi"},
    {0x58EBu, "shi"}, {0x58F3u, "ke"}, {0x58F6u, "hu"}, {0x5904u, "chu"}, {0x5907u, "bei"}, {0x590Du, "fu"},
    {0x590Fu, "xia"}, {0x5916u, "wai"}, {0x591Au, "duo"}, {0x5927u, "da"}, {0x5929u, "tian"}, {0x592Au, "tai"},
    {0x592Bu, "fu"}, {0x5931u, "shi"}, {0x5934u, "tou"}, {0x5939u, "jia"}, {0x5947u, "qi"}, {0x5949u, "feng"},
    {0x594Bu, "fen"}, {0x5951u, "qi"}, {0x5957u, "tao"}, {0x5962u, "she"}, {0x5973u, "nv"}, {0x5976u, "nai"},
    {0x597Du, "hao"}, {0x5982u, "ru"}, {0x59CBu, "shi"}, {0x59D3u, "xing"}, {0x5A74u, "ying"}, {0x5ACCu, "xian"},
    {0x5B50u, "zi"}, {0x5B54u, "kong"}, {0x5B57u, "zi"}, {0x5B58u, "cun"}, {0x5B63u, "ji"}, {0x5B64u, "gu"},
    {0x5B66u, "xue"}, {0x5B69u, "hai"}, {0x5B75u, "fu"}, {0x5B83u, "ta"}, {0x5B88u, "shou"}, {0x5B89u, "an"},
    {0x5B8Cu, "wan"}, {0x5B8Fu, "hong"}, {0x5B97u, "zong"}, {0x5B98u, "guan"}, {0x5B9Au, "ding"}, {0x5B9Du, "bao"},
    {0x5B9Eu, "shi"}, {0x5BA0u, "chong"}, {0x5BA1u, "shen"}, {0x5BA2u, "ke"}, {0x5BA3u, "xuan"}, {0x5BA4u, "shi"},
    {0x5BB0u, "zai"}, {0x5BB3u, "hai"}, {0x5BB4u, "yan"}, {0x5BB6u, "jia"}, {0x5BB9u, "rong"}, {0x5BBDu, "kuan"},
    {0x5BBFu, "su"}, {0x5BC6u, "mi"}, {0x5BDFu, "cha"}, {0x5BE8u, "zhai"}, {0x5BF8u, "cun"}, {0x5BF9u, "dui"},
    {0x5BFBu, "xun"}, {0x5BFCu, "dao"}, {0x5C01u, "feng"}, {0x5C04u, "she"}, {0x5C06u, "jiang"}, {0x5C09u, "wei"},
    {0x5C0Fu, "xiao"}, {0x5C11u, "shao"}, {0x5C14u, "er"}, {0x5C16u, "jian"}, {0x5C1Au, "shang"}, {0x5C1Du, "chang"},
    {0x5C31u, "jiu"}, {0x5C38u, "shi"}, {0x5C3Au, "chi"}, {0x5C3Du, "jin"}, {0x5C3Eu, "wei"}, {0x5C40u, "ju"},
    {0x5C42u, "ceng"}, {0x5C45u, "ju"}, {0x5C49u, "ti"}, {0x5C4Au, "jie"}, {0x5C4Fu, "ping"}, {0x5C55u, "zhan"},
    {0x5C5Eu, "shu"}, {0x5C60u, "tu"}, {0x5C71u, "shan"}, {0x5C81u, "sui"}, {0x5C97u, "gang"}, {0x5CA9u, "yan"},
    {0x5D29u, "beng"}, {0x5D3Du, "zai"}, {0x5D4Cu, "qian"}, {0x5DE1u, "xun"}, {0x5DE2u, "chao"}, {0x5DE5u, "gong"},
    {0x5DE6u, "zuo"}, {0x5DE8u, "ju"}, {0x5DEEu, "cha"}, {0x5DF2u, "yi"}, {0x5E01u, "bi"}, {0x5E02u, "shi"},
    {0x5E03u, "bu"}, {0x5E08u, "shi"}, {0x5E26u, "dai"}, {0x5E27u, "zhen"}, {0x5E2Du, "xi"}, {0x5E38u, "chang"},
    {0x5E3Du, "mao"}, {0x5E45u, "fu"}, {0x5E55u, "mu"}, {0x5E72u, "gan"}, {0x5E73u, "ping"}, {0x5E74u, "nian"},
    {0x5E76u, "bing"}, {0x5E7Bu, "huan"}, {0x5E7Cu, "you"}, {0x5E7Du, "you"}, {0x5E84u, "zhuang"}, {0x5E8Au, "chuang"},
    {0x5E8Fu, "xu"}, {0x5E93u, "ku"}, {0x5E94u, "ying"}, {0x5E95u, "di"}, {0x5E97u, "dian"}, {0x5E9Cu, "fu"}, {0x5E9Fu, "fei"},
    {0x5EA6u, "du"}, {0x5EA7u, "zuo"}, {0x5EB7u, "kang"}, {0x5ED3u, "kuo"}, {0x5EF6u, "yan"}, {0x5EFAu, "jian"},
    {0x5F00u, "kai"}, {0x5F02u, "yi"}, {0x5F0Fu, "shi"}, {0x5F13u, "gong"}, {0x5F15u, "yin"}, {0x5F20u, "zhang"},
    {0x5F29u, "nu"}, {0x5F2Fu, "wan"}, {0x5F39u, "dan"}, {0x5F3Au, "qiang"}, {0x5F52u, "gui"}, {0x5F53u, "dang"},
    {0x5F55u, "lu"}, {0x5F62u, "xing"}, {0x5F69u, "cai"}, {0x5F71u, "ying"}, {0x5F79u, "yi"}, {0x5F80u, "wang"},
    {0x5F81u, "zheng"}, {0x5F84u, "jing"}, {0x5F85u, "dai"}, {0x5F8Bu, "lv"}, {0x5F92u, "tu"}, {0x5F97u, "de"},
    {0x5FA1u, "yu"}, {0x5FAAu, "xun"}, {0x5FAEu, "wei"}, {0x5FBDu, "hui"}, {0x5FC3u, "xin"}, {0x5FC5u, "bi"},
    {0x5FC6u, "yi"}, {0x5FCCu, "ji"}, {0x5FD7u, "zhi"}, {0x5FEBu, "kuai"}, {0x5FF5u, "nian"}, {0x5FFDu, "hu"},
    {0x6001u, "tai"}, {0x6012u, "nu"}, {0x601Du, "si"}, {0x6020u, "dai"}, {0x6025u, "ji"}, {0x6027u, "xing"},
    {0x6028u, "yuan"}, {0x603Bu, "zong"}, {0x6050u, "kong"}, {0x6062u, "hui"}, {0x606Fu, "xi"}, {0x6070u, "qia"},
    {0x6076u, "e"}, {0x60A3u, "huan"}, {0x60A6u, "yue"}, {0x60ACu, "xuan"}, {0x60B2u, "bei"}, {0x60BCu, "dao"},
    {0x60C5u, "qing"}, {0x60CAu, "jing"}, {0x60E7u, "ju"}, {0x60F3u, "xiang"}, {0x6108u, "yu"}, {0x6109u, "yu"},
    {0x610Fu, "yi"}, {0x611Fu, "gan"}, {0x6124u, "fen"}, {0x613Fu, "yuan"}, {0x614Eu, "shen"}, {0x6170u, "wei"},
    {0x61A9u, "qi"}, {0x620Fu, "xi"}, {0x6210u, "cheng"}, {0x6212u, "jie"}, {0x6216u, "huo"}, {0x6218u, "zhan"},
    {0x621Fu, "ji"}, {0x622Au, "jie"}, {0x6234u, "dai"}, {0x6237u, "hu"}, {0x623Fu, "fang"}, {0x6240u, "suo"},
    {0x624Bu, "shou"}, {0x624Du, "cai"}, {0x624Eu, "za"}, {0x6253u, "da"}, {0x6258u, "tuo"}, {0x6263u, "kou"},
    {0x6267u, "zhi"}, {0x6269u, "kuo"}, {0x626Bu, "sao"}, {0x626Eu, "ban"}, {0x6270u, "rao"}, {0x6279u, "pi"},
    {0x627Eu, "zhao"}, {0x627Fu, "cheng"}, {0x6280u, "ji"}, {0x6284u, "chao"}, {0x6293u, "zhua"}, {0x6295u, "tou"},
    {0x6297u, "kang"}, {0x6298u, "zhe"}, {0x629Au, "fu"}, {0x629Bu, "pao"}, {0x62A2u, "qiang"}, {0x62A4u, "hu"},
    {0x62A5u, "bao"}, {0x62ABu, "pi"}, {0x62ACu, "tai"}, {0x62B5u, "di"}, {0x62BCu, "ya"}, {0x62BDu, "chou"},
    {0x62C4u, "zhu"}, {0x62C5u, "dan"}, {0x62C6u, "chai"}, {0x62C9u, "la"}, {0x62D0u, "guai"}, {0x62D2u, "ju"},
    {0x62D4u, "ba"}, {0x62D6u, "tuo"}, {0x62DFu, "ni"}, {0x62E3u, "jian"}, {0x62E5u, "yong"}, {0x62E6u, "lan"}, {0x62E9u, "ze"},
    {0x62F4u, "shuan"}, {0x62FCu, "pin"}, {0x62FDu, "zhuai"}, {0x62FEu, "shi"}, {0x6301u, "chi"}, {0x6302u, "gua"},
    {0x6307u, "zhi"}, {0x6309u, "an"}, {0x6311u, "tiao"}, {0x6316u, "wa"}, {0x631Au, "zhi"}, {0x6321u, "dang"},
    {0x6324u, "ji"}, {0x6325u, "hui"}, {0x632Au, "nuo"}, {0x632Fu, "zhen"}, {0x6355u, "bu"}, {0x635Fu, "sun"}, {0x6362u, "huan"},
    {0x636Eu, "ju"}, {0x6377u, "jie"}, {0x6392u, "pai"}, {0x6398u, "jue"}, {0x63A0u, "lve"}, {0x63A2u, "tan"},
    {0x63A5u, "jie"}, {0x63A7u, "kong"}, {0x63A8u, "tui"}, {0x63A9u, "yan"}, {0x63CFu, "miao"}, {0x63D0u, "ti"},
    {0x63D2u, "cha"}, {0x640Fu, "bo"}, {0x641Cu, "sou"}, {0x642Cu, "ban"}, {0x643Au, "xie"}, {0x6454u, "shuai"},
    {0x6458u, "zhai"}, {0x6469u, "mo"}, {0x6491u, "cheng"}, {0x64ADu, "bo"}, {0x64CDu, "cao"}, {0x64CEu, "qing"},
    {0x64D2u, "qin"}, {0x64E6u, "ca"}, {0x6500u, "pan"}, {0x652Fu, "zhi"}, {0x6536u, "shou"}, {0x6539u, "gai"},
    {0x653Bu, "gong"}, {0x653Eu, "fang"}, {0x653Fu, "zheng"}, {0x6548u, "xiao"}, {0x654Cu, "di"}, {0x654Fu, "min"},
    {0x6551u, "jiu"}, {0x6559u, "jiao"}, {0x656Cu, "jing"}, {0x6570u, "shu"}, {0x6572u, "qiao"}, {0x6574u, "zheng"},
    {0x6587u, "wen"}, {0x6597u, "dou"}, {0x6599u, "liao"}, {0x659Cu, "xie"}, {0x65A7u, "fu"}, {0x65ADu, "duan"},
    {0x65B0u, "xin"}, {0x65B9u, "fang"}, {0x65BDu, "shi"}, {0x65C5u, "lv"}, {0x65CBu, "xuan"}, {0x65CFu, "zu"},
    {0x65E0u, "wu"}, {0x65E2u, "ji"}, {0x65E5u, "ri"}, {0x65E7u, "jiu"}, {0x65F6u, "shi"}, {0x660Eu, "ming"},
    {0x6613u, "yi"}, {0x661Fu, "xing"}, {0x6620u, "ying"}, {0x6625u, "chun"}, {0x662Fu, "shi"}, {0x6635u, "ni"},
    {0x663Eu, "xian"}, {0x666Eu, "pu"}, {0x666Fu, "jing"}, {0x6670u, "xi"}, {0x6676u, "jing"}, {0x6682u, "zan"},
    {0x6696u, "nuan"}, {0x6697u, "an"}, {0x66DCu, "yao"}, {0x66F2u, "qu"}, {0x66F4u, "geng"}, {0x66FFu, "ti"}, {0x6700u, "zui"},
    {0x6708u, "yue"}, {0x6709u, "you"}, {0x670Du, "fu"}, {0x671Bu, "wang"}, {0x671Du, "chao"}, {0x671Fu, "qi"},
    {0x6728u, "mu"}, {0x672Au, "wei"}, {0x672Bu, "mo"}, {0x672Cu, "ben"}, {0x672Fu, "shu"}, {0x673Au, "ji"},
    {0x6740u, "sha"}, {0x6742u, "za"}, {0x6743u, "quan"}, {0x6746u, "gan"}, {0x6750u, "cai"}, {0x6751u, "cun"},
    {0x6756u, "zhang"}, {0x675Fu, "shu"}, {0x6761u, "tiao"}, {0x6765u, "lai"}, {0x676Fu, "bei"}, {0x6770u, "jie"},
    {0x677Eu, "song"}, {0x677Fu, "ban"}, {0x6781u, "ji"}, {0x6784u, "gou"}, {0x6790u, "xi"}, {0x6797u, "lin"},
    {0x679Cu, "guo"}, {0x679Du, "zhi"}, {0x67A2u, "shu"}, {0x67AAu, "qiang"}, {0x67ABu, "feng"}, {0x67AFu, "ku"},
    {0x67B6u, "jia"}, {0x67B7u, "jia"}, {0x67D3u, "ran"}, {0x67D4u, "rou"}, {0x67DCu, "gui"}, {0x67E5u, "cha"},
    {0x67F1u, "zhu"}, {0x6805u, "zha"}, {0x6807u, "biao"}, {0x6808u, "zhan"}, {0x680Fu, "lan"}, {0x6811u, "shu"},
    {0x6821u, "jiao"}, {0x6837u, "yang"}, {0x6838u, "he"}, {0x6839u, "gen"}, {0x683Cu, "ge"}, {0x6846u, "kuang"},
    {0x6848u, "an"}, {0x684Cu, "zhuo"}, {0x6863u, "dang"}, {0x6865u, "qiao"}, {0x6876u, "tong"}, {0x6881u, "liang"},
    {0x68AFu, "ti"}, {0x68B0u, "xie"}, {0x68C0u, "jian"}, {0x68EEu, "sen"}, {0x68FAu, "guan"}, {0x6901u, "guo"},
    {0x6905u, "yi"}, {0x690Du, "zhi"}, {0x6982u, "gai"}, {0x6984u, "lan"}, {0x69A8u, "zha"}, {0x69DBu, "kan"},
    {0x69FDu, "cao"}, {0x6A21u, "mo"}, {0x6A2Au, "heng"}, {0x6A35u, "qiao"}, {0x6A44u, "gan"}, {0x6A61u, "xiang"},
    {0x6B21u, "ci"}, {0x6B22u, "huan"}, {0x6B23u, "xin"}, {0x6B3Eu, "kuan"}, {0x6B62u, "zhi"}, {0x6B63u, "zheng"},
    {0x6B64u, "ci"}, {0x6B65u, "bu"}, {0x6B66u, "wu"}, {0x6B7Bu, "si"}, {0x6B7Cu, "jian"}, {0x6B8Au, "shu"},
    {0x6B8Bu, "can"}, {0x6B96u, "zhi"}, {0x6BB5u, "duan"}, {0x6BBFu, "dian"}, {0x6BCDu, "mu"}, {0x6BCFu, "mei"},
    {0x6BD4u, "bi"}, {0x6BDBu, "mao"}, {0x6C11u, "min"}, {0x6C14u, "qi"}, {0x6C34u, "shui"}, {0x6C41u, "zhi"},
    {0x6C42u, "qiu"}, {0x6C47u, "hui"}, {0x6C49u, "han"}, {0x6C61u, "wu"}, {0x6C99u, "sha"}, {0x6C9Bu, "pei"},
    {0x6C9Fu, "gou"}, {0x6CA1u, "mei"}, {0x6CAEu, "ju"}, {0x6CB3u, "he"}, {0x6CB9u, "you"}, {0x6CBBu, "zhi"},
    {0x6CBFu, "yan"}, {0x6CCAu, "bo"}, {0x6CD5u, "fa"}, {0x6CDBu, "fan"}, {0x6CDEu, "ning"}, {0x6CE1u, "pao"},
    {0x6CE5u, "ni"}, {0x6CE8u, "zhu"}, {0x6CF3u, "yong"}, {0x6CF5u, "beng"}, {0x6CFDu, "ze"}, {0x6D01u, "jie"},
    {0x6D0Bu, "yang"}, {0x6D17u, "xi"}, {0x6D1Eu, "dong"}, {0x6D3Bu, "huo"}, {0x6D3Du, "qia"}, {0x6D3Eu, "pai"},
    {0x6D41u, "liu"}, {0x6D46u, "jiang"}, {0x6D4Bu, "ce"}, {0x6D4Eu, "ji"}, {0x6D6Au, "lang"}, {0x6D6Eu, "fu"},
    {0x6D77u, "hai"}, {0x6D82u, "tu"}, {0x6D88u, "xiao"}, {0x6D89u, "she"}, {0x6DA6u, "run"}, {0x6DB2u, "ye"},
    {0x6DF1u, "shen"}, {0x6DFBu, "tian"}, {0x6E05u, "qing"}, {0x6E0Au, "yuan"}, {0x6E14u, "yu"}, {0x6E20u, "qu"},
    {0x6E29u, "wen"}, {0x6E32u, "xuan"}, {0x6E34u, "ke"}, {0x6E38u, "you"}, {0x6E83u, "kui"}, {0x6E90u, "yuan"},
    {0x6EA2u, "yi"}, {0x6EAAu, "xi"}, {0x6ECBu, "zi"}, {0x6ED1u, "hua"}, {0x6EDAu, "gun"}, {0x6EDEu, "zhi"}, {0x6EE1u, "man"},
    {0x6EE4u, "lv"}, {0x6F0Fu, "lou"}, {0x6F14u, "yan"}, {0x6F2Bu, "man"}, {0x6F5Cu, "qian"}, {0x6FC0u, "ji"},
    {0x6FD2u, "bin"}, {0x704Cu, "guan"}, {0x706Bu, "huo"}, {0x7070u, "hui"}, {0x7075u, "ling"}, {0x7089u, "lu"},
    {0x70ADu, "tan"}, {0x70AEu, "pao"}, {0x70B9u, "dian"}, {0x70BCu, "lian"}, {0x70BDu, "chi"}, {0x70DFu, "yan"},
    {0x70E6u, "fan"}, {0x70E7u, "shao"}, {0x70ECu, "jin"}, {0x70EDu, "re"}, {0x70F9u, "peng"}, {0x7126u, "jiao"}, {0x7136u, "ran"},
    {0x7164u, "mei"}, {0x7167u, "zhao"}, {0x7194u, "rong"}, {0x719Fu, "shu"}, {0x71C3u, "ran"}, {0x722Cu, "pa"},
    {0x7231u, "ai"}, {0x7235u, "jue"}, {0x7236u, "fu"}, {0x7247u, "pian"}, {0x7248u, "ban"}, {0x724Cu, "pai"},
    {0x7259u, "ya"}, {0x725Bu, "niu"}, {0x7262u, "lao"}, {0x7266u, "mao"}, {0x7267u, "mu"}, {0x7269u, "wu"},
    {0x7272u, "sheng"}, {0x7275u, "qian"}, {0x7279u, "te"}, {0x72ACu, "quan"}, {0x72AFu, "fan"}, {0x72B6u, "zhuang"},
    {0x72C2u, "kuang"}, {0x72D7u, "gou"}, {0x72E9u, "shou"}, {0x72ECu, "du"}, {0x730Eu, "lie"}, {0x731Bu, "meng"},
    {0x732Au, "zhu"}, {0x732Bu, "mao"}, {0x7384u, "xuan"}, {0x7387u, "lv"}, {0x7389u, "yu"}, {0x738Bu, "wang"},
    {0x73A9u, "wan"}, {0x73AFu, "huan"}, {0x73B0u, "xian"}, {0x73BBu, "bo"}, {0x73C0u, "po"}, {0x73CDu, "zhen"},
    {0x73E0u, "zhu"}, {0x73EDu, "ban"}, {0x7406u, "li"}, {0x7422u, "zhuo"}, {0x7425u, "hu"}, {0x7483u, "li"},
    {0x74E6u, "wa"}, {0x74F6u, "ping"}, {0x74F7u, "ci"}, {0x751Cu, "tian"}, {0x751Fu, "sheng"}, {0x7528u, "yong"}, {0x7530u, "tian"},
    {0x7531u, "you"}, {0x7532u, "jia"}, {0x7533u, "shen"}, {0x7537u, "nan"}, {0x753Bu, "hua"}, {0x7545u, "chang"},
    {0x754Cu, "jie"}, {0x754Fu, "wei"}, {0x7559u, "liu"}, {0x755Cu, "chu"}, {0x7565u, "lve"}, {0x7591u, "yi"},
    {0x7597u, "liao"}, {0x75BCu, "teng"}, {0x75C5u, "bing"}, {0x75C7u, "zheng"}, {0x75DBu, "tong"}, {0x767Du, "bai"}, {0x7682u, "zao"},
    {0x7684u, "de"}, {0x76AEu, "pi"}, {0x76BFu, "min"}, {0x76D0u, "yan"}, {0x76D1u, "jian"}, {0x76D4u, "kui"},
    {0x76D6u, "gai"}, {0x76D7u, "dao"}, {0x76D8u, "pan"}, {0x76DBu, "sheng"}, {0x76DFu, "meng"}, {0x76EEu, "mu"},
    {0x76F4u, "zhi"}, {0x76F8u, "xiang"}, {0x76FEu, "dun"}, {0x7701u, "sheng"}, {0x770Bu, "kan"}, {0x771Fu, "zhen"},
    {0x7720u, "mian"}, {0x7740u, "zhe"}, {0x7761u, "shui"}, {0x7779u, "du"}, {0x77DBu, "mao"}, {0x77E2u, "shi"},
    {0x77E5u, "zhi"}, {0x77E9u, "ju"}, {0x77EDu, "duan"}, {0x77EEu, "ai"}, {0x77F3u, "shi"}, {0x77FFu, "kuang"},
    {0x7801u, "ma"}, {0x7802u, "sha"}, {0x780Cu, "qi"}, {0x780Du, "kan"}, {0x7814u, "yan"}, {0x7816u, "zhuan"},
    {0x7827u, "zhen"}, {0x7834u, "po"}, {0x7838u, "za"}, {0x7840u, "chu"}, {0x7845u, "gui"}, {0x786Eu, "que"},
    {0x788Du, "ai"}, {0x788Eu, "sui"}, {0x7891u, "bei"}, {0x78B1u, "jian"}, {0x78C1u, "ci"}, {0x78E8u, "mo"},
    {0x793Au, "shi"}, {0x793Cu, "li"}, {0x793Eu, "she"}, {0x7948u, "qi"}, {0x795Eu, "shen"}, {0x7977u, "dao"},
    {0x7981u, "jin"}, {0x79BBu, "li"}, {0x79BDu, "qin"}, {0x79C1u, "si"}, {0x79CBu, "qiu"}, {0x79CDu, "zhong"}, {0x79D1u, "ke"},
    {0x79D8u, "mi"}, {0x79E9u, "zhi"}, {0x79EFu, "ji"}, {0x79F0u, "cheng"}, {0x79FBu, "yi"}, {0x7A0Bu, "cheng"},
    {0x7A0Du, "shao"}, {0x7A0Eu, "shui"}, {0x7A33u, "wen"}, {0x7A3Fu, "gao"}, {0x7A74u, "xue"}, {0x7A7Au, "kong"},
    {0x7A7Fu, "chuan"}, {0x7A81u, "tu"}, {0x7A83u, "qie"}, {0x7A84u, "zhai"}, {0x7A91u, "yao"}, {0x7A97u, "chuang"},
    {0x7ACBu, "li"}, {0x7AD6u, "shu"}, {0x7AD9u, "zhan"}, {0x7AE0u, "zhang"}, {0x7AE5u, "tong"}, {0x7AEFu, "duan"},
    {0x7B14u, "bi"}, {0x7B26u, "fu"}, {0x7B2Cu, "di"}, {0x7B3Cu, "long"}, {0x7B49u, "deng"}, {0x7B51u, "zhu"},
    {0x7B52u, "tong"}, {0x7B56u, "ce"}, {0x7B5Bu, "shai"}, {0x7B79u, "chou"}, {0x7B7Eu, "qian"}, {0x7B80u, "jian"},
    {0x7B97u, "suan"}, {0x7BA1u, "guan"}, {0x7BADu, "jian"}, {0x7BB1u, "xiang"}, {0x7BF7u, "peng"}, {0x7C3Fu, "bu"}, {0x7C4Du, "ji"},
    {0x7C7Bu, "lei"}, {0x7C89u, "fen"}, {0x7C92u, "li"}, {0x7C97u, "cu"}, {0x7CAEu, "liang"}, {0x7CBEu, "jing"},
    {0x7CCAu, "hu"}, {0x7CD9u, "cao"}, {0x7CFBu, "xi"}, {0x7D20u, "su"}, {0x7D22u, "suo"}, {0x7D27u, "jin"},
    {0x7D2Bu, "zi"}, {0x7D2Fu, "lei"}, {0x7E41u, "fan"}, {0x7EA2u, "hong"}, {0x7EA4u, "xian"}, {0x7EA6u, "yue"},
    {0x7EA7u, "ji"}, {0x7EAAu, "ji"}, {0x7EAFu, "chun"}, {0x7EB1u, "sha"}, {0x7EB3u, "na"}, {0x7EB5u, "zong"},
    {0x7EB8u, "zhi"}, {0x7EB9u, "wen"}, {0x7EBAu, "fang"}, {0x7EBDu, "niu"}, {0x7EBFu, "xian"}, {0x7EC3u, "lian"},
    {0x7EC4u, "zu"}, {0x7EC6u, "xi"}, {0x7EC7u, "zhi"}, {0x7EC8u, "zhong"}, {0x7ECFu, "jing"}, {0x7ED1u, "bang"},
    {0x7ED3u, "jie"}, {0x7ED5u, "rao"}, {0x7ED8u, "hui"}, {0x7ED9u, "gei"}, {0x7EDCu, "luo"}, {0x7EDDu, "jue"},
    {0x7EDFu, "tong"}, {0x7EE7u, "ji"}, {0x7EEAu, "xu"}, {0x7EEDu, "xu"}, {0x7EEFu, "fei"}, {0x7EF3u, "sheng"},
    {0x7EF4u, "wei"}, {0x7EF5u, "mian"}, {0x7EF7u, "beng"}, {0x7EF8u, "chou"}, {0x7EFCu, "zong"}, {0x7EFFu, "lv"},
    {0x7F13u, "huan"}, {0x7F16u, "bian"}, {0x7F18u, "yuan"}, {0x7F1Au, "fu"}, {0x7F1Du, "feng"}, {0x7F29u, "suo"},
    {0x7F3Au, "que"}, {0x7F50u, "guan"}, {0x7F51u, "wang"}, {0x7F5Au, "fa"}, {0x7F69u, "zhao"}, {0x7F6Au, "zui"},
    {0x7F6Eu, "zhi"}, {0x7F8Au, "yang"}, {0x7F8Eu, "mei"}, {0x7FA4u, "qun"}, {0x7FE0u, "cui"}, {0x8001u, "lao"},
    {0x8005u, "zhe"}, {0x8010u, "nai"}, {0x8015u, "geng"}, {0x8017u, "hao"}, {0x8046u, "ling"}, {0x804Au, "liao"},
    {0x804Cu, "zhi"}, {0x8054u, "lian"}, {0x805Au, "ju"}, {0x8089u, "rou"}, {0x80A5u, "fei"}, {0x80B4u, "yao"},
    {0x80CCu, "bei"}, {0x80EBu, "jing"}, {0x80F6u, "jiao"}, {0x80F8u, "xiong"}, {0x80FDu, "neng"}, {0x8102u, "zhi"},
    {0x8109u, "mai"}, {0x810Au, "ji"}, {0x8131u, "tuo"}, {0x8150u, "fu"}, {0x817Fu, "tui"}, {0x818Fu, "gao"},
    {0x81EAu, "zi"}, {0x81F3u, "zhi"}, {0x81F4u, "zhi"}, {0x820Du, "she"}, {0x821Eu, "wu"}, {0x8231u, "cang"},
    {0x826Fu, "liang"}, {0x8272u, "se"}, {0x827Au, "yi"}, {0x8282u, "jie"}, {0x82B1u, "hua"}, {0x82C7u, "wei"},
    {0x82CFu, "su"}, {0x82D7u, "miao"}, {0x82E5u, "ruo"}, {0x82F1u, "ying"}, {0x8303u, "fan"}, {0x8349u, "cao"}, {0x8350u, "jian"},
    {0x835Au, "jia"}, {0x836Fu, "yao"}, {0x8393u, "mei"}, {0x83B7u, "huo"}, {0x83C7u, "gu"}, {0x83DCu, "cai"},
    {0x83F1u, "ling"}, {0x8403u, "cui"}, {0x8425u, "ying"}, {0x843Du, "luo"}, {0x846Cu, "zang"}, {0x84C4u, "xu"},
    {0x84DDu, "lan"}, {0x852Cu, "shu"}, {0x85CFu, "cang"}, {0x85E4u, "teng"}, {0x865Au, "xu"}, {0x866Bu, "chong"},
    {0x86CBu, "dan"}, {0x86DBu, "zhu"}, {0x8702u, "feng"}, {0x871Cu, "mi"}, {0x8721u, "la"}, {0x87BAu, "luo"},
    {0x8840u, "xue"}, {0x884Cu, "xing"}, {0x8854u, "xian"}, {0x8861u, "heng"}, {0x8863u, "yi"}, {0x8865u, "bu"},
    {0x8868u, "biao"}, {0x8870u, "shuai"}, {0x888Bu, "dai"}, {0x888Du, "pao"}, {0x889Cu, "wa"}, {0x88ABu, "bei"},
    {0x88ADu, "xi"}, {0x88C1u, "cai"}, {0x88C2u, "lie"}, {0x88C5u, "zhuang"}, {0x88E4u, "ku"}, {0x8910u, "he"},
    {0x897Fu, "xi"}, {0x8981u, "yao"}, {0x8986u, "fu"}, {0x89C1u, "jian"}, {0x89C2u, "guan"}, {0x89C4u, "gui"},
    {0x89C6u, "shi"}, {0x89C8u, "lan"}, {0x89C9u, "jue"}, {0x89D2u, "jiao"}, {0x89E3u, "jie"}, {0x89E6u, "chu"},
    {0x8A00u, "yan"}, {0x8B66u, "jing"}, {0x8BA1u, "ji"}, {0x8BA2u, "ding"}, {0x8BA4u, "ren"}, {0x8BA9u, "rang"},
    {0x8BADu, "xun"}, {0x8BAEu, "yi"}, {0x8BAFu, "xun"}, {0x8BB0u, "ji"}, {0x8BB8u, "xu"}, {0x8BBEu, "she"},
    {0x8BBFu, "fang"}, {0x8BC1u, "zheng"}, {0x8BC6u, "shi"}, {0x8BC9u, "su"}, {0x8BCAu, "zhen"}, {0x8BCDu, "ci"},
    {0x8BD1u, "yi"}, {0x8BD5u, "shi"}, {0x8BD7u, "shi"}, {0x8BDEu, "dan"}, {0x8BE2u, "xun"}, {0x8BE5u, "gai"},
    {0x8BE6u, "xiang"}, {0x8BEDu, "yu"}, {0x8BEFu, "wu"}, {0x8BF1u, "you"}, {0x8BF4u, "shuo"}, {0x8BF7u, "qing"},
    {0x8BFBu, "du"}, {0x8C03u, "diao"}, {0x8C08u, "tan"}, {0x8C0Bu, "mou"}, {0x8C0Du, "die"}, {0x8C28u, "jin"},
    {0x8C31u, "pu"}, {0x8C37u, "gu"}, {0x8C61u, "xiang"}, {0x8C6Au, "hao"}, {0x8D1Du, "bei"}, {0x8D1Fu, "fu"},
    {0x8D21u, "gong"}, {0x8D23u, "ze"}, {0x8D25u, "bai"}, {0x8D26u, "zhang"}, {0x8D27u, "huo"}, {0x8D28u, "zhi"},
    {0x8D2Au, "tan"}, {0x8D2Du, "gou"}, {0x8D2Fu, "guan"}, {0x8D34u, "tie"}, {0x8D35u, "gui"}, {0x8D38u, "mao"},
    {0x8D3Fu, "hui"}, {0x8D42u, "lu"}, {0x8D44u, "zi"}, {0x8D4Fu, "shang"}, {0x8D56u, "lai"}, {0x8D60u, "zeng"},
    {0x8D64u, "chi"}, {0x8D70u, "zou"}, {0x8D77u, "qi"}, {0x8D85u, "chao"}, {0x8D8Au, "yue"}, {0x8DB3u, "zu"},
    {0x8DC3u, "yue"}, {0x8DDDu, "ju"}, {0x8DDFu, "gen"}, {0x8DE4u, "jiao"}, {0x8DE8u, "kua"}, {0x8DEFu, "lu"},
    {0x8DF3u, "tiao"}, {0x8E0Fu, "ta"}, {0x8E29u, "cai"}, {0x8E2Au, "zong"}, {0x8E81u, "zao"}, {0x8EABu, "shen"},
    {0x8F66u, "che"}, {0x8F68u, "gui"}, {0x8F6Cu, "zhuan"}, {0x8F6Eu, "lun"}, {0x8F70u, "hong"}, {0x8F74u, "zhou"},
    {0x8F7Bu, "qing"}, {0x8F7Du, "zai"}, {0x8F85u, "fu"}, {0x8F86u, "liang"}, {0x8F89u, "hui"}, {0x8F91u, "ji"},
    {0x8F93u, "shu"}, {0x8FA8u, "bian"}, {0x8FA9u, "bian"}, {0x8FB9u, "bian"}, {0x8FBEu, "da"}, {0x8FC7u, "guo"},
    {0x8FD0u, "yun"}, {0x8FD1u, "jin"}, {0x8FD4u, "fan"}, {0x8FDBu, "jin"}, {0x8FDCu, "yuan"}, {0x8FDDu, "wei"},
    {0x8FDEu, "lian"}, {0x8FF0u, "shu"}, {0x8FF7u, "mi"}, {0x8FF9u, "ji"}, {0x8FFDu, "zhui"}, {0x9000u, "tui"},
    {0x9001u, "song"}, {0x9006u, "ni"}, {0x9009u, "xuan"}, {0x900Fu, "tou"}, {0x9010u, "zhu"}, {0x9012u, "di"},
    {0x9014u, "tu"}, {0x901Au, "tong"}, {0x901Du, "shi"}, {0x901Fu, "su"}, {0x9020u, "zao"}, {0x903Bu, "luo"},
    {0x9042u, "sui"}, {0x904Du, "bian"}, {0x9053u, "dao"}, {0x9057u, "yi"}, {0x9063u, "qian"}, {0x9065u, "yao"},
    {0x906Du, "zao"}, {0x906Eu, "zhe"}, {0x9075u, "zun"}, {0x907Fu, "bi"}, {0x90AAu, "xie"}, {0x90BBu, "lin"},
    {0x90E8u, "bu"}, {0x90FDu, "du"}, {0x914Du, "pei"}, {0x9152u, "jiu"}, {0x916Au, "lao"}, {0x917Fu, "niang"},
    {0x9192u, "xing"}, {0x91C7u, "cai"}, {0x91C9u, "you"}, {0x91CAu, "shi"}, {0x91CDu, "chong"}, {0x91CEu, "ye"},
    {0x91CFu, "liang"}, {0x91D1u, "jin"}, {0x938Fu, "liu"}, {0x9488u, "zhen"}, {0x9489u, "ding"}, {0x9493u, "diao"},
    {0x94A2u, "gang"}, {0x94AEu, "niu"}, {0x94B1u, "qian"}, {0x94B3u, "qian"}, {0x94BEu, "jia"}, {0x94C1u, "tie"},
    {0x94C2u, "bo"}, {0x94C5u, "qian"}, {0x94CBu, "bi"}, {0x94DCu, "tong"}, {0x94F6u, "yin"}, {0x94FAu, "pu"},
    {0x94FEu, "lian"}, {0x9500u, "xiao"}, {0x9501u, "suo"}, {0x950Bu, "feng"}, {0x950Cu, "xin"}, {0x9510u, "rui"},
    {0x9519u, "cuo"}, {0x951Au, "mao"}, {0x9521u, "xi"}, {0x9524u, "chui"}, {0x952Du, "ding"}, {0x952Eu, "jian"},
    {0x953Bu, "duan"}, {0x9541u, "mei"}, {0x9547u, "zhen"}, {0x954Du, "nie"}, {0x9550u, "gao"}, {0x955Cu, "jing"},
    {0x9576u, "xiang"}, {0x957Fu, "chang"}, {0x95E8u, "men"}, {0x95EAu, "shan"}, {0x95EDu, "bi"}, {0x95F2u, "xian"},
    {0x95F4u, "jian"}, {0x95F8u, "zha"}, {0x9605u, "yue"}, {0x9608u, "yu"}, {0x9609u, "yan"}, {0x9614u, "kuo"},
    {0x961Fu, "dui"}, {0x9631u, "jing"}, {0x9632u, "fang"}, {0x9633u, "yang"}, {0x9634u, "yin"}, {0x9635u, "zhen"},
    {0x9636u, "jie"}, {0x963Bu, "zu"}, {0x9644u, "fu"}, {0x9646u, "lu"}, {0x9648u, "chen"}, {0x964Du, "jiang"},
    {0x9650u, "xian"}, {0x9662u, "yuan"}, {0x9664u, "chu"}, {0x9669u, "xian"}, {0x966Au, "pei"}, {0x9675u, "ling"},
    {0x9676u, "tao"}, {0x9677u, "xian"}, {0x968Fu, "sui"}, {0x9690u, "yin"}, {0x9694u, "ge"}, {0x9699u, "xi"},
    {0x969Cu, "zhang"}, {0x96BEu, "nan"}, {0x96C0u, "que"}, {0x96C4u, "xiong"}, {0x96C6u, "ji"}, {0x96C7u, "gu"},
    {0x96CCu, "ci"}, {0x96D5u, "diao"}, {0x96F6u, "ling"}, {0x9700u, "xu"}, {0x971Cu, "shuang"}, {0x9732u, "lu"},
    {0x9752u, "qing"}, {0x9759u, "jing"}, {0x975Eu, "fei"}, {0x9760u, "kao"}, {0x9762u, "mian"}, {0x9769u, "ge"},
    {0x9774u, "xue"}, {0x9776u, "ba"}, {0x978Bu, "xie"}, {0x97A3u, "rou"}, {0x97ADu, "bian"}, {0x97F3u, "yin"},
    {0x9875u, "ye"}, {0x9876u, "ding"}, {0x9879u, "xiang"}, {0x987Au, "shun"}, {0x987Bu, "xu"}, {0x9881u, "ban"},
    {0x9884u, "yu"}, {0x9886u, "ling"}, {0x9891u, "pin"}, {0x9898u, "ti"}, {0x989Du, "e"}, {0x98CEu, "feng"},
    {0x98DEu, "fei"}, {0x98DFu, "shi"}, {0x9910u, "can"}, {0x9965u, "ji"}, {0x996Au, "ren"}, {0x996Eu, "yin"}, {0x9970u, "shi"},
    {0x997Fu, "e"}, {0x9986u, "guan"}, {0x9988u, "kui"}, {0x9996u, "shou"}, {0x9A6Cu, "ma"}, {0x9A6Fu, "xun"},
    {0x9A71u, "qu"}, {0x9A73u, "bo"}, {0x9A74u, "lv"}, {0x9A7Bu, "zhu"}, {0x9A7Cu, "tuo"}, {0x9A8Cu, "yan"},
    {0x9AA8u, "gu"}, {0x9AB8u, "hai"}, {0x9AD8u, "gao"}, {0x9B42u, "hun"}, {0x9B44u, "po"}, {0x9B54u, "mo"},
    {0x9C7Cu, "yu"}, {0x9E21u, "ji"}, {0x9E2Du, "ya"}, {0x9EA6u, "mai"}, {0x9EBBu, "ma"}, {0x9EC4u, "huang"},
    {0x9ECFu, "nian"}, {0x9ED1u, "hei"}, {0x9ED8u, "mo"}, {0x9EDDu, "you"}, {0x9F20u, "shu"}, {0x9F50u, "qi"},
    {0x9F7Fu, "chi"}, {0x9F9Bu, "kan"},
}};

consteval bool isHanziPinyinTableSorted() {
    for (size_t i = 1; i < kHanziPinyinTable.size(); ++i) {
        if (kHanziPinyinTable[i - 1].cp >= kHanziPinyinTable[i].cp) {
            return false;
        }
    }
    return true;
}
static_assert(isHanziPinyinTableSorted(), "kHanziPinyinTable must be strictly sorted by codepoint");

const char* lookupHanziPinyin(uint32_t cp) noexcept {
    if (cp < 0x4E00u || cp > 0x9FFFu) {
        return nullptr;
    }
    const uint16_t key = static_cast<uint16_t>(cp);
    const auto it = std::lower_bound(
        kHanziPinyinTable.begin(),
        kHanziPinyinTable.end(),
        key,
        [](const HanziPinyinEntry& entry, uint16_t val) noexcept {
            return entry.cp < val;
        });
    if (it != kHanziPinyinTable.end() && it->cp == key) {
        return it->py;
    }
    return nullptr;
}

bool containsCaseInsensitiveAscii(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (haystack.size() < needle.size()) {
        return false;
    }
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needle.size() && asciiToLower(haystack[i + j]) == asciiToLower(needle[j])) {
            ++j;
        }
        if (j == needle.size()) {
            return true;
        }
    }
    return false;
}

} // namespace

bool matchesTextOrPinyin(std::string_view text, std::string_view query) noexcept {
    if (query.empty()) {
        return true;
    }
    if (text.empty()) {
        return false;
    }
    if (containsCaseInsensitiveAscii(text, query)) {
        return true;
    }

    // 仅对纯 ASCII 查询串启用拼音全拼与首字母检索
    std::array<char, 128> norm_q{};
    size_t q_len = 0;
    for (char c : query) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc >= 0x80u) {
            return false;
        }
        if (uc == ' ' || uc == '\t' || uc == '_' || uc == '-') {
            continue;
        }
        if (q_len < norm_q.size()) {
            norm_q[q_len++] = asciiToLower(c);
        }
    }
    if (q_len == 0) {
        return false;
    }

    bool has_non_ascii = false;
    for (char c : text) {
        if (static_cast<unsigned char>(c) >= 0x80u) {
            has_non_ascii = true;
            break;
        }
    }
    if (!has_non_ascii) {
        return false;
    }

    std::array<char, 512> full_buf{};
    std::array<char, 128> init_buf{};
    size_t full_len = 0;
    size_t init_len = 0;

    size_t i = 0;
    while (i < text.size()) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80u) {
            if ((b0 >= 'a' && b0 <= 'z') || (b0 >= 'A' && b0 <= 'Z') || (b0 >= '0' && b0 <= '9')) {
                const char lc = asciiToLower(static_cast<char>(b0));
                if (full_len < full_buf.size()) {
                    full_buf[full_len++] = lc;
                }
                if (init_len < init_buf.size()) {
                    init_buf[init_len++] = lc;
                }
            }
            ++i;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < text.size()) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                                    (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
                                    static_cast<uint32_t>(b2 & 0x3Fu);
                if (const char* py = lookupHanziPinyin(cp); py != nullptr && py[0] != '\0') {
                    if (init_len < init_buf.size()) {
                        init_buf[init_len++] = py[0];
                    }
                    for (size_t k = 0; py[k] != '\0' && full_len < full_buf.size(); ++k) {
                        full_buf[full_len++] = py[k];
                    }
                }
                i += 3;
            } else {
                ++i;
            }
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < text.size()) {
            i += 2;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < text.size()) {
            i += 4;
        } else {
            ++i;
        }
    }

    const std::string_view q_sv(norm_q.data(), q_len);
    const std::string_view full_sv(full_buf.data(), full_len);
    const std::string_view init_sv(init_buf.data(), init_len);
    return containsCaseInsensitiveAscii(full_sv, q_sv) || containsCaseInsensitiveAscii(init_sv, q_sv);
}

std::string plainAnnouncementText(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for(size_t i=0;i<text.size();) {
        if(text.substr(i,2)=="[[" || text.substr(i,2)=="]]") {
            result.push_back(text[i]); i+=2; continue;
        }
        if(text[i]=='[') {
            const auto end=text.find(']',i+1);
            if(end!=std::string_view::npos) {
                const auto tag=text.substr(i+1,end-i-1);
                if(tag=="B") { result.append("\n\n"); i=end+1; continue; }
                if(tag.starts_with("C:") && tag.size()>2 &&
                   tag.substr(2).find_first_not_of("0123456789:")==std::string_view::npos) {
                    i=end+1; continue;
                }
            }
        }
        result.push_back(text[i++]);
    }
    return result;
}

} // namespace modern_ui
