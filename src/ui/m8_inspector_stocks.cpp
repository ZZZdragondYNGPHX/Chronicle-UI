#include "m8_inspector_stocks.h"

#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kM8WindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

const IconAtlas& effectiveAtlas(const IconAtlas* icons) noexcept {
    static const IconAtlas kFallbackAtlas{};
    return (icons != nullptr) ? *icons : kFallbackAtlas;
}

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

bool containsIcase(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > haystack.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                ok = false;
                break;
            }
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

bool containsAnyIcase(std::string_view text, std::initializer_list<std::string_view> needles) noexcept {
    for (std::string_view n : needles) {
        if (containsIcase(text, n)) {
            return true;
        }
    }
    return false;
}

bool isAsciiAlpha(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool containsWordMatchIcase(std::string_view haystack,
                            std::string_view needle,
                            bool require_end_boundary) noexcept {
    if (needle.empty() || needle.size() > haystack.size()) {
        return false;
    }
    const bool needle_starts_alpha = isAsciiAlpha(static_cast<unsigned char>(needle.front()));
    const bool needle_ends_alpha = require_end_boundary &&
                                   isAsciiAlpha(static_cast<unsigned char>(needle.back()));
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (needle_starts_alpha && i > 0 && isAsciiAlpha(static_cast<unsigned char>(haystack[i - 1]))) {
            continue;
        }
        if (needle_ends_alpha && i + needle.size() < haystack.size() &&
            isAsciiAlpha(static_cast<unsigned char>(haystack[i + needle.size()]))) {
            continue;
        }
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                ok = false;
                break;
            }
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

bool containsAnyWordIcase(std::string_view text, std::initializer_list<std::string_view> needles) noexcept {
    for (std::string_view n : needles) {
        if (containsWordMatchIcase(text, n, true)) {
            return true;
        }
    }
    return false;
}

bool containsAnyWordPrefixIcase(std::string_view text, std::initializer_list<std::string_view> needles) noexcept {
    for (std::string_view n : needles) {
        if (containsWordMatchIcase(text, n, false)) {
            return true;
        }
    }
    return false;
}

constexpr uint8_t bodyRegionBit(BodyRegion r) noexcept {
    return static_cast<uint8_t>(1u << static_cast<uint8_t>(r));
}

void copyStrToBuf(const std::string& src, char* dst, size_t dst_size) noexcept {
    if (dst == nullptr || dst_size == 0) {
        return;
    }
    const size_t n = std::min(src.size(), dst_size - 1);
    if (n > 0) {
        std::memcpy(dst, src.data(), n);
    }
    dst[n] = '\0';
}

void emitFocus(int32_t x, int32_t y, int32_t z, std::vector<UiCommand>& out_commands) {
    WorldCoord c{x, y, z};
    if (!c.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = c;
    out_commands.push_back(std::move(cmd));
}

ImU32 withAlphaCol(const ImVec4& c, float a) noexcept {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(a, 0.0f, 1.0f)));
}

ImU32 unitStressTierColor(uint8_t tier, const ThemePalette& pal) noexcept {
    switch (tier) {
        case 0: return pal.col_healthy;
        case 1: return pal.col_info;
        case 2: return pal.col_warning;
        case 3: return pal.col_crisis;
        default: return pal.col_info;
    }
}

const char* unitStressTierLabel(uint8_t tier, bool en) noexcept {
    switch (tier) {
        case 0: return uiText(en, "愉悦振奋", "Elated");
        case 1: return uiText(en, "情绪平稳", "Calm");
        case 2: return uiText(en, "高压紧绷", "Stressed");
        case 3: return uiText(en, "濒临崩溃", "Critical");
        default: return uiText(en, "情绪平稳", "Calm");
    }
}

IconId unitStressTierIcon(uint8_t tier) noexcept {
    switch (tier) {
        case 0: return IconId::MoodHappy;
        case 1: return IconId::MoodNeutral;
        case 2: return IconId::MoodStressed;
        case 3: return IconId::MoodCrisis;
        default: return IconId::MoodNeutral;
    }
}

ImU32 qualityColorU32(int32_t q, const ThemePalette& pal) noexcept {
    switch (std::clamp(q, 0, 6)) {
        case 0: return pal.col_text_secondary;
        case 1: return IM_COL32(0x3B, 0x6E, 0x45, 0xFF);
        case 2: return IM_COL32(0x26, 0x4E, 0x73, 0xFF);
        case 3: return IM_COL32(0x6C, 0x38, 0x7A, 0xFF);
        case 4: return IM_COL32(0xB8, 0x67, 0x16, 0xFF);
        case 5: return IM_COL32(0xC2, 0x8A, 0x14, 0xFF);
        case 6: return pal.col_accent_primary;
        default: return pal.col_text_secondary;
    }
}

ImU32 skillTierColorU32(int32_t rating, const ThemePalette& pal) noexcept {
    if (rating >= 15) return IM_COL32(0xC2, 0x8A, 0x14, 0xFF); // 传奇鎏金
    if (rating >= 10) return IM_COL32(0xB8, 0x5D, 0x18, 0xFF); // 大师暖赭
    if (rating >= 5)  return IM_COL32(0x24, 0x62, 0x4E, 0xFF); // 熟练松青
    if (rating >= 1)  return IM_COL32(0x6C, 0x7A, 0x32, 0xFF); // 入门橄榄
    return pal.col_outline_subtle;                             // 初涉
}

const char* skillTierName(int32_t rating, bool en) noexcept {
    if (rating >= 15) return uiText(en, "传奇", "Legendary");
    if (rating >= 10) return uiText(en, "大师", "Master");
    if (rating >= 5)  return uiText(en, "熟练", "Proficient");
    if (rating >= 1)  return uiText(en, "入门", "Novice");
    return uiText(en, "初涉", "Dabbling");
}

// 情绪倾向判定：+1 正向，-1 负向，0 中性（负向优先 + 词边界，避免 HOPELESSNESS 命中 hope）
int classifyEmotionSentiment(std::string_view key, int32_t severity) noexcept {
    if (containsAnyWordPrefixIcase(key, {"hopeless", "despair", "unhapp", "discontent", "grief", "anguish",
                                         "dread", "terror", "rage", "anger", "wrath", "horror", "horrif",
                                         "fear", "miser", "depress", "gloom", "sad", "agony", "torment",
                                         "disgust", "loath", "revuls", "shame", "guilt", "humiliat",
                                         "annoy", "irritat", "frustrat", "fury", "resent", "bitter",
                                         "nervous", "anxiet", "uneas", "panic", "shock", "trauma",
                                         "mortif", "regret", "lonel", "homesick", "grump", "outrag",
                                         "hatred", "venge", "distress", "suffer", "worry", "apprehen",
                                         "nausea", "disappoint", "embarrass", "envy", "jealous",
                                         "suspici", "grouch", "alarm", "fright", "remorse", "dismay",
                                         "scorn", "contempt"})) {
        return -1;
    }
    if (containsAnyWordIcase(key, {"hope", "joy", "awe", "love", "glee", "bliss", "pride"}) ||
        containsAnyWordPrefixIcase(key, {"euphor", "elat", "excit", "satisf", "content", "relief",
                                         "gratit", "affect", "triumph", "amuse", "wonder", "admir",
                                         "fond", "hopeful", "caring", "tender", "pleas", "delight",
                                         "cheer", "enthus", "exhilar", "fervor", "jubila", "raptur",
                                         "seren", "enjoy", "happ"})) {
        return +1;
    }
    if (severity < 0) return -1;
    if (severity > 0) return +1;
    return 0;
}

uint8_t classifyBodyRegionsMask(std::string_view summary) noexcept {
    uint8_t mask = 0;

    auto classifySegment = [&](std::string_view seg) noexcept {
        while (!seg.empty() && std::isspace(static_cast<unsigned char>(seg.front()))) {
            seg.remove_prefix(1);
        }
        while (!seg.empty() && std::isspace(static_cast<unsigned char>(seg.back()))) {
            seg.remove_suffix(1);
        }
        if (seg.empty()) {
            return;
        }

        if (containsAnyWordIcase(seg, {"heart", "lung", "lungs", "liver", "stomach", "gut", "guts",
                                       "spleen", "kidney", "kidneys", "pancreas", "chest", "rib", "ribs",
                                       "spine", "torso", "body", "abdomen", "pelvis", "groin", "back",
                                       "心", "肺", "肝", "胃", "肠", "脾", "肾", "胸", "肋", "脊", "躯", "腹", "盆", "背"})) {
            mask |= bodyRegionBit(BodyRegion::Torso);
        }

        if (containsAnyWordIcase(seg, {"head", "skull", "brain", "neck", "throat", "face", "jaw",
                                       "eye", "eyes", "ear", "ears", "nose", "mouth", "cheek", "cheeks",
                                       "tooth", "teeth", "lip", "lips", "tongue",
                                       "头", "颅", "脑", "脸", "眼", "耳", "鼻", "颌", "口", "牙", "颈", "喉", "唇", "舌"})) {
            mask |= bodyRegionBit(BodyRegion::Head);
        }

        const bool is_left = containsAnyWordIcase(seg, {"left", "左"});
        const bool is_right = containsAnyWordIcase(seg, {"right", "右"});

        if (containsAnyWordIcase(seg, {"arm", "arms", "hand", "hands", "finger", "fingers",
                                       "thumb", "thumbs", "shoulder", "shoulders", "wrist", "wrists",
                                       "elbow", "elbows", "forearm", "forearms",
                                       "臂", "手", "指", "腕", "肘", "肩"})) {
            if (is_left && !is_right) {
                mask |= bodyRegionBit(BodyRegion::LeftArm);
            } else if (is_right && !is_left) {
                mask |= bodyRegionBit(BodyRegion::RightArm);
            } else {
                mask |= bodyRegionBit(BodyRegion::LeftArm) | bodyRegionBit(BodyRegion::RightArm);
            }
        }

        if (containsAnyWordIcase(seg, {"leg", "legs", "foot", "feet", "toe", "toes",
                                       "hip", "hips", "knee", "knees", "ankle", "ankles",
                                       "thigh", "thighs", "calf", "calves", "shin", "shins",
                                       "腿", "脚", "足", "趾", "踝", "膝", "胯"})) {
            if (is_left && !is_right) {
                mask |= bodyRegionBit(BodyRegion::LeftLeg);
            } else if (is_right && !is_left) {
                mask |= bodyRegionBit(BodyRegion::RightLeg);
            } else {
                mask |= bodyRegionBit(BodyRegion::LeftLeg) | bodyRegionBit(BodyRegion::RightLeg);
            }
        }
    };

    size_t start = 0;
    while (start <= summary.size()) {
        size_t sep = summary.find_first_of(",;/", start);
        if (sep == std::string_view::npos) {
            classifySegment(summary.substr(start));
            break;
        }
        classifySegment(summary.substr(start, sep - start));
        start = sep + 1;
    }

    if (mask == 0) {
        mask = bodyRegionBit(BodyRegion::Torso);
    }
    return mask;
}

const char* bodyRegionLabel(BodyRegion r, bool en) noexcept {
    switch (r) {
        case BodyRegion::Head:     return uiText(en, "头部", "Head");
        case BodyRegion::Torso:    return uiText(en, "躯干", "Torso");
        case BodyRegion::LeftArm:  return uiText(en, "左臂", "Left Arm");
        case BodyRegion::RightArm: return uiText(en, "右臂", "Right Arm");
        case BodyRegion::LeftLeg:  return uiText(en, "左腿", "Left Leg");
        case BodyRegion::RightLeg: return uiText(en, "右腿", "Right Leg");
        default:                   return uiText(en, "全身", "All");
    }
}

const char* bodySeverityLabel(BodyRegionSeverity sev, bool en) noexcept {
    switch (sev) {
        case BodyRegionSeverity::Healthy:  return uiText(en, "健康", "Healthy");
        case BodyRegionSeverity::Treated:  return uiText(en, "已处置", "Treated");
        case BodyRegionSeverity::Wounded:  return uiText(en, "轻伤", "Wounded");
        case BodyRegionSeverity::Critical: return uiText(en, "重伤危急", "Critical");
    }
    return uiText(en, "健康", "Healthy");
}

// 将随身装备智能匹配到 10 个 RPG 纸娃娃槽位（0..9 对齐 EquipSlotKind / itemZoneSpriteForEquipSlot）
int matchEquipSlotIndex(const UnitInventoryEntry& it) noexcept {
    const bool equippable_mode =
        (it.mode_key == "Worn" || it.mode_key == "Weapon" || it.mode_key == "Strapped");
    const std::string_view name = it.display_name;
    const std::string_view bp = it.body_part_name;

    if (it.mode_key == "Weapon") {
        if (containsAnyIcase(name, {"shield", "buckler", "盾"})) {
            return 1;
        }
        return 0;
    }
    if (!equippable_mode) {
        return -1;
    }
    if (containsAnyIcase(name, {"shield", "buckler", "盾"})) return 1;
    if (containsAnyIcase(name, {"quiver", "箭袋", "矢筒"})) return 7;
    if (containsAnyIcase(name, {"backpack", "pack", "背包", "行囊"})) return 8;
    if (containsAnyIcase(name, {"flask", "waterskin", "canteen", "水壶", "水袋"})) return 9;
    if (containsAnyWordIcase(name, {"helm", "helms", "helmet", "helmets", "cap", "caps", "hood", "hoods",
                                    "crown", "crowns", "hat", "hats", "veil", "veils", "headscarf",
                                    "headscarves", "mask", "masks",
                                    "头盔", "帽", "冠", "兜帽", "面罩"}) ||
        containsAnyWordIcase(bp, {"head", "skull", "头"})) {
        return 2;
    }
    if (containsAnyIcase(name, {"gauntlet", "glove", "mitten", "手甲", "手套"}) ||
        containsAnyIcase(bp, {"hand", "手"})) {
        return 5;
    }
    if (containsAnyIcase(name, {"boot", "shoe", "sock", "sandal", "靴", "鞋", "袜"}) ||
        containsAnyIcase(bp, {"foot", "feet", "脚", "足"})) {
        return 6;
    }
    if (containsAnyIcase(name, {"greave", "legging", "trouser", "pants", "braies", "loincloth", "skirt", "kilt",
                                "护腿", "裤", "裙"}) ||
        containsAnyIcase(bp, {"leg", "腿"})) {
        return 4;
    }
    if (containsAnyIcase(name, {"breastplate", "mail", "chain", "armor", "armour", "plate", "coat", "cloak",
                                "robe", "tunic", "vest", "shirt", "dress", "cape", "shawl",
                                "胸甲", "锁甲", "护甲", "袍", "衣", "披风", "斗篷", "外套"}) ||
        containsAnyIcase(bp, {"body", "torso", "upper", "胸", "躯"})) {
        return 3;
    }
    if (containsAnyIcase(name, {"axe", "sword", "mace", "hammer", "spear", "pick", "crossbow", "bow",
                                "dagger", "whip", "halberd", "pike", "maul", "scourge", "morningstar", "flail",
                                "斧", "剑", "锤", "矛", "镐", "弩", "弓", "匕首"})) {
        return 0;
    }
    return -1;
}

const char* equipSlotLabel(size_t idx, bool en) noexcept {
    static constexpr const char* kZh[10] = {
        "主手武器", "副手盾牌", "头盔", "胸甲", "护腿", "护手", "战靴", "箭袋", "背包", "水壶"
    };
    static constexpr const char* kEn[10] = {
        "Weapon", "Shield", "Helm", "Armor", "Legs", "Gloves", "Boots", "Quiver", "Backpack", "Flask"
    };
    return (idx < 10) ? uiText(en, kZh[idx], kEn[idx]) : "";
}

ItemZoneSpriteId inferUnitItemSprite(const UnitInventoryEntry& it) noexcept {
    const int slot = matchEquipSlotIndex(it);
    if (slot == 0) return ItemZoneSpriteId::ItemWeapon;
    if (slot == 1) return ItemZoneSpriteId::ItemShield;
    if (slot >= 2 && slot <= 6) return ItemZoneSpriteId::ItemArmor;
    if (slot == 7) return ItemZoneSpriteId::SlotQuiver;
    if (slot == 8) return ItemZoneSpriteId::SlotPack;
    if (slot == 9) return ItemZoneSpriteId::SlotFlask;

    const std::string_view n = it.display_name;
    if (containsAnyIcase(n, {"bolt", "arrow", "ammo", "箭", "矢"})) return ItemZoneSpriteId::ItemAmmo;
    if (containsAnyIcase(n, {"wine", "ale", "beer", "rum", "mead", "cider", "drink", "酒", "饮"})) return ItemZoneSpriteId::ItemDrinkBarrel;
    if (containsAnyIcase(n, {"meal", "roast", "stew", "biscuit", "food", "熟食", "菜", "饼"})) return ItemZoneSpriteId::ItemFoodMeal;
    if (containsAnyIcase(n, {"meat", "fish", "肉", "鱼"})) return ItemZoneSpriteId::ItemMeatFish;
    if (containsAnyIcase(n, {"cheese", "egg", "奶酪", "蛋"})) return ItemZoneSpriteId::ItemCheeseEgg;
    if (containsAnyIcase(n, {"seed", "spawn", "种子", "菌种"})) return ItemZoneSpriteId::ItemSeeds;
    if (containsAnyIcase(n, {"gem", "diamond", "ruby", "emerald", "宝石"})) return ItemZoneSpriteId::ItemGem;
    if (containsAnyIcase(n, {"coin", "币"})) return ItemZoneSpriteId::ItemCoins;
    if (containsAnyIcase(n, {"log", "wood", "原木", "木"})) return ItemZoneSpriteId::ItemWood;
    if (containsAnyIcase(n, {"bar", "ingot", "锭"})) return ItemZoneSpriteId::ItemBar;
    if (containsAnyIcase(n, {"block", "砖"})) return ItemZoneSpriteId::ItemBlocks;
    if (containsAnyIcase(n, {"boulder", "stone", "rock", "石"})) return ItemZoneSpriteId::ItemBoulder;
    if (containsAnyIcase(n, {"crutch", "拐杖"})) return ItemZoneSpriteId::ItemCrutch;
    if (containsAnyIcase(n, {"splint", "夹板"})) return ItemZoneSpriteId::ItemSplint;
    if (containsAnyIcase(n, {"barrel", "bin", "bag", "pot", "bucket", "桶", "箱", "袋", "罐"})) return ItemZoneSpriteId::ItemContainer;
    if (containsAnyIcase(n, {"leather", "皮"})) return ItemZoneSpriteId::ItemLeather;
    if (containsAnyIcase(n, {"cloth", "silk", "yarn", "布", "绸"})) return ItemZoneSpriteId::ItemCloth;
    return ItemZoneSpriteId::ItemCrafts;
}

ItemZoneSpriteId relationSprite(std::string_view key) noexcept {
    if (key == "Spouse") return ItemZoneSpriteId::RelSpouse;
    if (key == "Mother" || key == "Father" || key == "Child") return ItemZoneSpriteId::RelFamily;
    if (key == "Lover") return ItemZoneSpriteId::RelLover;
    if (key == "Deity") return ItemZoneSpriteId::RelDeity;
    if (key == "Grudge") return ItemZoneSpriteId::RelGrudge;
    return ItemZoneSpriteId::RelFriend;
}

CivzoneKind civzoneKindFromKey(std::string_view key) noexcept {
    if (containsIcase(key, "bedroom")) return CivzoneKind::Bedroom;
    if (containsIcase(key, "dining")) return CivzoneKind::DiningHall;
    if (containsIcase(key, "dormitor")) return CivzoneKind::Dormitory;
    if (containsIcase(key, "office") || containsIcase(key, "study")) return CivzoneKind::Office;
    if (containsIcase(key, "tomb") || containsIcase(key, "burial")) return CivzoneKind::Tomb;
    if (containsIcase(key, "hospital")) return CivzoneKind::Hospital;
    if (containsIcase(key, "temple")) return CivzoneKind::Temple;
    if (containsIcase(key, "tavern") || containsIcase(key, "inn")) return CivzoneKind::InnTavern;
    if (containsIcase(key, "library")) return CivzoneKind::Library;
    if (containsIcase(key, "guild")) return CivzoneKind::Guildhall;
    if (containsIcase(key, "barrack")) return CivzoneKind::Barracks;
    if (containsIcase(key, "archery")) return CivzoneKind::ArcheryRange;
    if (containsIcase(key, "dungeon") || containsIcase(key, "jail")) return CivzoneKind::Dungeon;
    if (containsIcase(key, "pen") || containsIcase(key, "pasture")) return CivzoneKind::PenPasture;
    if (containsIcase(key, "pond") || containsIcase(key, "pit")) return CivzoneKind::PitPond;
    if (containsIcase(key, "animal")) return CivzoneKind::AnimalTraining;
    if (containsIcase(key, "water")) return CivzoneKind::WaterSource;
    if (containsIcase(key, "gather") || containsIcase(key, "fruit")) return CivzoneKind::PlantGathering;
    if (containsIcase(key, "sand")) return CivzoneKind::SandCollection;
    if (containsIcase(key, "clay")) return CivzoneKind::ClayCollection;
    if (containsIcase(key, "fish")) return CivzoneKind::FishingArea;
    if (containsIcase(key, "dump")) return CivzoneKind::Dump;
    return CivzoneKind::MeetingHall;
}

// 紧凑图文动作按钮（支持 items_zones_atlas 彩色精灵，保留与 SmallButton 完全一致的 widget_id）
bool spriteActionButton(const char* widget_id,
                        ItemZoneSpriteId sprite,
                        const char* label,
                        bool active,
                        bool danger_outline,
                        const IconAtlas& icons,
                        const FontManager& fonts,
                        const ThemePalette& pal,
                        float scale,
                        ImVec2 size = ImVec2(0.0f, 0.0f)) {
    ImFont* font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.5f * scale);
    const bool has_spr = (sprite != ItemZoneSpriteId::Count);
    const bool has_lbl = (label != nullptr && label[0] != '\0');
    const ImVec2 txt_sz = (has_lbl && font != nullptr)
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label)
        : ImVec2(0.0f, 0.0f);

    const float pad_x = 7.0f * scale;
    const float icon_sz = 14.0f * scale;
    const float gap = (has_spr && has_lbl) ? (4.0f * scale) : 0.0f;
    const float auto_w = pad_x * 2.0f + (has_spr ? icon_sz : 0.0f) + gap + txt_sz.x;
    const float auto_h = std::max(22.0f * scale, std::max(icon_sz, txt_sz.y) + 6.0f * scale);
    const ImVec2 btn_sz(size.x > 0.0f ? size.x : auto_w, size.y > 0.0f ? size.y : auto_h);

    const bool clicked = ImGui::InvisibleButton(widget_id, btn_sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float r = pal.radius_control;

    ImU32 bg = pal.col_surface_high;
    ImU32 rim = danger_outline ? pal.col_crisis : pal.col_outline_strong;
    ImU32 fg = danger_outline ? pal.col_crisis : pal.col_text_primary;
    if (active) {
        bg = pal.col_accent_container;
        rim = pal.col_accent_primary;
        fg = pal.col_on_accent_container;
    } else if (held) {
        bg = pal.col_surface_highest;
    } else if (hovered) {
        bg = danger_outline ? withAlphaCol(pal.crisis_container, 0.92f) : pal.col_surface_highest;
    } else if (danger_outline) {
        bg = withAlphaCol(pal.surface_container, 0.95f);
        rim = withAlphaCol(pal.crisis, 0.72f);
    }

    dl->AddRectFilled(p0, p1, bg, r);
    dl->AddRect(p0, p1, rim, r, 0, active ? 1.4f : 1.0f);

    const float content_w = (has_spr ? icon_sz : 0.0f) + gap + txt_sz.x;
    float cx = (p0.x + p1.x - content_w) * 0.5f;
    const float cy = (p0.y + p1.y) * 0.5f;
    if (has_spr) {
        icons.drawItemZoneIcon(dl, sprite,
                               ImVec2(cx, cy - icon_sz * 0.5f),
                               ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                               IM_COL32_WHITE);
        cx += icon_sz + gap;
    }
    if (has_lbl && font != nullptr) {
        dl->AddText(font, font_sz, ImVec2(cx, cy - txt_sz.y * 0.5f), fg, label);
    }
    return clicked;
}

ImVec2 drawItemZonePill(ImDrawList* dl,
                        ImVec2 pos,
                        ItemZoneSpriteId sprite,
                        const char* text,
                        ImU32 accent_col,
                        const IconAtlas& icons,
                        const FontManager& fonts,
                        const ThemePalette& pal,
                        float scale) {
    ImFont* font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.0f * scale);
    const char* lbl = (text != nullptr) ? text : "";
    const ImVec2 txt_sz = (font != nullptr && lbl[0] != '\0')
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, lbl)
        : ImVec2(0.0f, font_sz);
    const bool has_spr = (sprite != ItemZoneSpriteId::Count);
    const float icon_sz = 14.0f * scale;
    const float gap = (has_spr && lbl[0] != '\0') ? (4.0f * scale) : 0.0f;
    const float px = 7.0f * scale;
    const float py = 3.5f * scale;
    const float w = px * 2.0f + (has_spr ? icon_sz : 0.0f) + gap + txt_sz.x;
    const float h = std::max(icon_sz, txt_sz.y) + py * 2.0f;

    const ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    const ImVec2 p1(std::ceil(pos.x + w), std::ceil(pos.y + h));
    const ImVec4 ac = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 bg = ImGui::ColorConvertFloat4ToU32(
        ImVec4(pal.surface_container.x * 0.80f + ac.x * 0.20f,
               pal.surface_container.y * 0.80f + ac.y * 0.20f,
               pal.surface_container.z * 0.80f + ac.z * 0.20f,
               0.98f));
    dl->AddRectFilled(p0, p1, bg, pal.radius_chip);
    dl->AddRect(p0, p1, accent_col, pal.radius_chip, 0, 1.0f);

    float cx = p0.x + px;
    const float cy = (p0.y + p1.y) * 0.5f;
    if (has_spr) {
        icons.drawItemZoneIcon(dl, sprite,
                               ImVec2(cx, cy - icon_sz * 0.5f),
                               ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                               IM_COL32_WHITE);
        cx += icon_sz + gap;
    }
    if (font != nullptr && lbl[0] != '\0') {
        dl->AddText(font, font_sz, ImVec2(cx, cy - txt_sz.y * 0.5f), pal.col_text_primary, lbl);
    }
    return ImVec2(p1.x - p0.x, p1.y - p0.y);
}

const char* sexLabel(int8_t sex, bool en) noexcept {
    if (sex == 0) return uiText(en, "雌", "Female");
    if (sex == 1) return uiText(en, "雄", "Male");
    return uiText(en, "无", "None");
}

const char* invModeLabel(std::string_view key, bool en) noexcept {
    if (key == "Worn")     return uiText(en, "穿戴", "Worn");
    if (key == "Weapon")   return uiText(en, "武器", "Weapon");
    if (key == "Hauled")   return uiText(en, "搬运", "Hauled");
    if (key == "Strapped") return uiText(en, "背负", "Strapped");
    if (key == "StuckIn")  return uiText(en, "刺入", "Stuck In");
    return uiText(en, "携带", "Carried");
}

const char* qualityLabel(int32_t q, bool en) noexcept {
    static constexpr const char* kLabelsZh[7] = {
        "普通", "精良", "上乘", "卓越", "杰出", "大师", "神器"
    };
    static constexpr const char* kLabelsEn[7] = {
        "Ordinary", "Well-Crafted", "Finely-Crafted", "Superior", "Exceptional", "Masterwork", "Artifact"
    };
    const int32_t idx = std::clamp(q, 0, 6);
    return uiText(en, kLabelsZh[idx], kLabelsEn[idx]);
}

const char* wearLabel(int32_t wear, bool en) noexcept {
    switch (wear) {
        case 0: return uiText(en, "完好",     "Intact");
        case 1: return uiText(en, "轻微磨损", "Worn");
        case 2: return uiText(en, "破旧",     "Threadbare");
        default: return uiText(en, "残破",    "Tattered");
    }
}

const char* relationLabel(std::string_view key, bool en) noexcept {
    if (key == "Spouse")   return uiText(en, "配偶",     "Spouse");
    if (key == "Mother")   return uiText(en, "母亲",     "Mother");
    if (key == "Father")   return uiText(en, "父亲",     "Father");
    if (key == "Child")    return uiText(en, "子女",     "Child");
    if (key == "Lover")    return uiText(en, "爱人",     "Lover");
    if (key == "Deity")    return uiText(en, "信仰神明", "Deity");
    if (key == "Friend")   return uiText(en, "挚友",     "Friend");
    if (key == "Grudge")   return uiText(en, "宿怨",     "Grudge");
    if (key == "PetOwner") return uiText(en, "宠物主人", "Pet Owner");
    return uiText(en, "关系", "Relation");
}

struct StockCategoryFilterDef {
    const char* key;
    const char* label;
    const char* en_label;
};

constexpr StockCategoryFilterDef kStockCatFilters[] = {
    {"",          "全部",   "All"},
    {"BAR",       "金属锭", "Bars"},
    {"BOULDER",   "原石",   "Boulders"},
    {"BLOCKS",    "砖块",   "Blocks"},
    {"WOOD",      "原木",   "Wood"},
    {"FOOD",      "食物",   "Food"},
    {"DRINK",     "酒水",   "Drink"},
    {"SEEDS",     "种子",   "Seeds"},
    {"PLANT",     "植物",   "Plants"},
    {"WEAPON",    "武器",   "Weapons"},
    {"ARMOR",     "护甲",   "Armor"},
    {"FURNITURE", "家具",   "Furniture"},
    {"CRAFTS",    "工艺",   "Crafts"},
    {"OTHER",     "其他",   "Other"},
};

const char* stockCategoryLabel(std::string_view key, bool en) noexcept {
    for (const auto& def : kStockCatFilters) {
        if (def.key[0] != '\0' && key == def.key) {
            return uiText(en, def.label, def.en_label);
        }
    }
    return uiText(en, "其他", "Other");
}

std::string translateCommaSeparated(std::string_view raw,
                                    const I18nManager& i18n,
                                    GlossaryMode mode) {
    if (raw.empty() || mode == GlossaryMode::Original) {
        return svToStr(raw);
    }
    std::string out;
    size_t start = 0;
    while (start <= raw.size()) {
        const size_t sep = raw.find(", ", start);
        const std::string_view token = (sep == std::string_view::npos)
            ? raw.substr(start)
            : raw.substr(start, sep - start);
        if (!out.empty()) {
            out += ", ";
        }
        const std::string_view tr = i18n.translateTerm(token, mode);
        out.append(tr.data(), tr.size());
        if (sep == std::string_view::npos) {
            break;
        }
        start = sep + 2;
    }
    return out;
}

std::string resolveTermText(const std::string& display_name,
                            const std::string& raw_name,
                            const I18nManager& i18n,
                            GlossaryMode mode) {
    if (mode == GlossaryMode::Original) {
        return !raw_name.empty() ? raw_name : display_name;
    }
    if (!raw_name.empty()) {
        const std::string_view tr = i18n.translateTerm(raw_name, mode);
        if (!tr.empty() && tr != raw_name) {
            return svToStr(tr);
        }
    }
    if (!display_name.empty()) {
        const std::string_view tr = i18n.translateTerm(display_name, mode);
        if (!tr.empty()) {
            return svToStr(tr);
        }
        return display_name;
    }
    return raw_name;
}

BuildingSpriteId matchBuildingName(std::string_view text) noexcept {
    if (text.empty()) {
        return BuildingSpriteId::Count;
    }
    // 熔炉（岩浆优先）
    if (containsAnyIcase(text, {"magma smelter", "magmasmelter", "岩浆冶炼"})) return BuildingSpriteId::FurMagmaSmelter;
    if (containsAnyIcase(text, {"magma glass", "magmaglass", "岩浆玻璃"})) return BuildingSpriteId::FurMagmaGlass;
    if (containsAnyIcase(text, {"magma kiln", "magmakiln", "岩浆窑"})) return BuildingSpriteId::FurMagmaKiln;
    if (containsAnyIcase(text, {"wood furnace", "woodfurnace", "炭炉", "木炭炉"})) return BuildingSpriteId::FurWood;
    if (containsAnyIcase(text, {"smelter", "冶炼炉"})) return BuildingSpriteId::FurSmelter;
    if (containsAnyIcase(text, {"glass furnace", "glassfurnace", "玻璃窑", "玻璃炉"})) return BuildingSpriteId::FurGlass;
    if (containsAnyIcase(text, {"kiln", "陶窑", "窑炉"})) return BuildingSpriteId::FurKiln;

    // 生产车间
    if (containsAnyIcase(text, {"magma forge", "magmaforge", "岩浆铁匠", "岩浆锻"})) return BuildingSpriteId::WsMagmaForge;
    if (containsAnyIcase(text, {"metalsmith", "forge", "铁匠", "锻造"})) return BuildingSpriteId::WsMetalsmith;
    if (containsAnyIcase(text, {"carpenter", "木工"})) return BuildingSpriteId::WsCarpenter;
    if (containsAnyIcase(text, {"farmer", "农作", "农夫工坊"})) return BuildingSpriteId::WsFarmer;
    if (containsAnyIcase(text, {"mason", "石匠"})) return BuildingSpriteId::WsMason;
    if (containsAnyIcase(text, {"craftsdwarf", "工艺"})) return BuildingSpriteId::WsCraftsdwarf;
    if (containsAnyIcase(text, {"jeweler", "jeweller", "珠宝"})) return BuildingSpriteId::WsJeweler;
    if (containsAnyIcase(text, {"bowyer", "制弓"})) return BuildingSpriteId::WsBowyer;
    if (containsAnyIcase(text, {"mechanic", "机械工坊", "机关工坊"})) return BuildingSpriteId::WsMechanic;
    if (containsAnyIcase(text, {"siege workshop", "siegeworkshop", "攻城工坊"})) return BuildingSpriteId::WsSiege;
    if (containsAnyIcase(text, {"butcher", "屠宰"})) return BuildingSpriteId::WsButcher;
    if (containsAnyIcase(text, {"leather", "皮革"})) return BuildingSpriteId::WsLeatherworks;
    if (containsAnyIcase(text, {"tanner", "制革"})) return BuildingSpriteId::WsTanner;
    if (containsAnyIcase(text, {"clothier", "裁缝"})) return BuildingSpriteId::WsClothier;
    if (containsAnyIcase(text, {"fishery", "渔业"})) return BuildingSpriteId::WsFishery;
    if (containsAnyIcase(text, {"still", "酿酒"})) return BuildingSpriteId::WsStill;
    if (containsAnyIcase(text, {"loom", "织布"})) return BuildingSpriteId::WsLoom;
    if (containsAnyIcase(text, {"quern", "手磨"})) return BuildingSpriteId::WsQuern;
    if (containsAnyIcase(text, {"kennel", "驯兽"})) return BuildingSpriteId::WsKennels;
    if (containsAnyIcase(text, {"kitchen", "厨房"})) return BuildingSpriteId::WsKitchen;
    if (containsAnyIcase(text, {"ashery", "制灰"})) return BuildingSpriteId::WsAshery;
    if (containsAnyIcase(text, {"dyer", "染坊"})) return BuildingSpriteId::WsDyer;
    if (containsAnyIcase(text, {"millstone", "石磨"})) return BuildingSpriteId::WsMillstone;

    // 农田、道路、桥梁与贸易站
    if (containsAnyIcase(text, {"tradedepot", "trade depot", "贸易站"})) return BuildingSpriteId::FurnTradeDepot;
    if (containsAnyIcase(text, {"farmplot", "farm plot", "farm", "农田"})) return BuildingSpriteId::FarmPlot;
    if (containsAnyIcase(text, {"roadpaved", "paved road", "铺石路"})) return BuildingSpriteId::RoadPaved;
    if (containsAnyIcase(text, {"roaddirt", "dirt road", "土路"})) return BuildingSpriteId::RoadDirt;
    if (containsAnyIcase(text, {"bridge", "桥"})) return BuildingSpriteId::Bridge;

    // 陷阱、机关与攻城器械
    if (containsAnyIcase(text, {"trackstop", "track stop", "轨道站"})) return BuildingSpriteId::TrapTrackStop;
    if (containsAnyIcase(text, {"pressureplate", "pressure plate", "压力板"})) return BuildingSpriteId::TrapPressurePlate;
    if (containsAnyIcase(text, {"lever", "拉杆"})) return BuildingSpriteId::TrapLever;
    if (containsAnyIcase(text, {"cagetrap", "cage trap", "捕兽笼"})) return BuildingSpriteId::TrapCage;
    if (containsAnyIcase(text, {"stonefall", "stone-fall", "落石"})) return BuildingSpriteId::TrapStoneFall;
    if (containsAnyIcase(text, {"weapontrap", "weapon trap", "武器陷阱"})) return BuildingSpriteId::TrapWeapon;
    if (containsAnyIcase(text, {"catapult", "投石"})) return BuildingSpriteId::SiegeCatapult;
    if (containsAnyIcase(text, {"ballista", "弩炮"})) return BuildingSpriteId::SiegeBallista;
    if (containsAnyIcase(text, {"boltthrower", "bolt thrower", "连弩"})) return BuildingSpriteId::SiegeBoltThrower;
    if (containsAnyIcase(text, {"siege"})) return BuildingSpriteId::SiegeCatapult;

    // 机械动力
    if (containsAnyIcase(text, {"gearassembly", "gear", "齿轮"})) return BuildingSpriteId::MechGear;
    if (containsAnyIcase(text, {"axlehorizontal", "horizontal axle", "横轴"})) return BuildingSpriteId::MechHorizAxle;
    if (containsAnyIcase(text, {"axlevertical", "vertical axle", "竖轴"})) return BuildingSpriteId::MechVertAxle;
    if (containsAnyIcase(text, {"waterwheel", "water wheel", "水车"})) return BuildingSpriteId::MechWaterWheel;
    if (containsAnyIcase(text, {"windmill", "风车"})) return BuildingSpriteId::MechWindmill;
    if (containsAnyIcase(text, {"screwpump", "screw pump", "水泵"})) return BuildingSpriteId::MechScrewPump;
    if (containsAnyIcase(text, {"roller", "滚轮"})) return BuildingSpriteId::MechRollers;

    // 门窗格栅
    if (containsAnyIcase(text, {"floodgate", "水闸"})) return BuildingSpriteId::DoorFloodgate;
    if (containsAnyIcase(text, {"hatch", "活板门", "舱口"})) return BuildingSpriteId::DoorHatch;
    if (containsAnyIcase(text, {"gratefloor", "floor grate", "地格栅"})) return BuildingSpriteId::DoorFloorGrate;
    if (containsAnyIcase(text, {"gratewall", "wall grate", "grate", "墙格栅", "格栅"})) return BuildingSpriteId::DoorWallGrate;
    if (containsAnyIcase(text, {"barsfloor", "floor bars", "地栅栏"})) return BuildingSpriteId::DoorFloorBars;
    if (containsAnyIcase(text, {"barsvertical", "vertical bars", "bars", "铁栏"})) return BuildingSpriteId::DoorVertBars;
    if (containsAnyIcase(text, {"windowgem", "gem window", "宝石窗"})) return BuildingSpriteId::DoorGemWindow;
    if (containsAnyIcase(text, {"windowglass", "glass window", "window", "玻璃窗"})) return BuildingSpriteId::DoorGlassWindow;
    if (containsAnyIcase(text, {"support", "支撑柱"})) return BuildingSpriteId::DoorSupport;
    if (containsAnyIcase(text, {"chain", "restraint", "锁链"})) return BuildingSpriteId::DoorChain;
    if (containsAnyIcase(text, {"cage", "兽笼", "笼"})) return BuildingSpriteId::DoorCage;
    if (containsAnyIcase(text, {"door", "门"})) return BuildingSpriteId::DoorDoor;

    // 生活家具
    if (containsAnyIcase(text, {"bed", "床"})) return BuildingSpriteId::FurnBed;
    if (containsAnyIcase(text, {"table", "桌"})) return BuildingSpriteId::FurnTable;
    if (containsAnyIcase(text, {"chair", "throne", "椅", "王座"})) return BuildingSpriteId::FurnChair;
    if (containsAnyIcase(text, {"cabinet", "衣柜", "柜"})) return BuildingSpriteId::FurnCabinet;
    if (containsAnyIcase(text, {"nestbox", "nest box", "nest", "巢箱"})) return BuildingSpriteId::FurnNestBox;
    if (containsAnyIcase(text, {"hive", "蜂箱"})) return BuildingSpriteId::FurnHive;
    if (containsAnyIcase(text, {"box", "chest", "coffer", "箱"})) return BuildingSpriteId::FurnBox;
    if (containsAnyIcase(text, {"coffin", "tomb", "棺"})) return BuildingSpriteId::FurnCoffin;
    if (containsAnyIcase(text, {"armorstand", "armor stand", "甲架"})) return BuildingSpriteId::FurnArmorStand;
    if (containsAnyIcase(text, {"weaponrack", "weapon rack", "兵器架"})) return BuildingSpriteId::FurnWeaponRack;
    if (containsAnyIcase(text, {"statue", "雕像"})) return BuildingSpriteId::FurnStatue;
    if (containsAnyIcase(text, {"well", "水井"})) return BuildingSpriteId::FurnWell;
    if (containsAnyIcase(text, {"archerytarget", "archery target", "箭靶"})) return BuildingSpriteId::FurnArcheryTarget;
    if (containsAnyIcase(text, {"tractionbench", "traction bench", "牵引床"})) return BuildingSpriteId::FurnTractionBench;
    if (containsAnyIcase(text, {"bookcase", "displayfurniture", "pedestal", "书架", "展示"})) return BuildingSpriteId::FurnBookcase;
    if (containsAnyIcase(text, {"slab", "纪念碑", "石碑"})) return BuildingSpriteId::FurnSlab;

    // 兜底类别关键字
    if (containsAnyIcase(text, {"furnace", "熔炉"})) return BuildingSpriteId::FurSmelter;
    if (containsAnyIcase(text, {"trap", "陷阱"})) return BuildingSpriteId::TrapStoneFall;
    if (containsAnyIcase(text, {"construction", "wall", "墙"})) return BuildingSpriteId::ConsWall;
    return BuildingSpriteId::Count;
}

} // namespace

BuildingSpriteId buildingSpriteForRawTypeName(std::string_view raw_type_name,
                                              std::string_view display_or_raw_name) noexcept {
    // 优先匹配具体建筑名（如 "Mason's Workshop" / "Magma Smelter" / "Lever"），避免被通用 "Workshop"/"Furnace"/"Trap" 提前截胡
    if (!display_or_raw_name.empty()) {
        const BuildingSpriteId by_name = matchBuildingName(display_or_raw_name);
        if (by_name != BuildingSpriteId::Count) {
            return by_name;
        }
    }
    const BuildingSpriteId by_type = matchBuildingName(raw_type_name);
    if (by_type != BuildingSpriteId::Count) {
        return by_type;
    }
    return BuildingSpriteId::WsCraftsdwarf;
}

void M8InspectorStocks::openUnitInspector(int32_t unit_id) noexcept {
    if (unit_id < 0) {
        return;
    }
    if (inspected_unit_id_ != unit_id) {
        unit_rename_open_ = false;
        unit_selected_body_region_ = BodyRegion::Count;
        unit_selected_doll_slot_ = -1;
    }
    unit_open_ = true;
    unit_focus_requested_ = true;
    inspected_unit_id_ = unit_id;
    unit_draft_synced_ = false;
    unit_draft_dirty_ = false;
}

void M8InspectorStocks::closeUnitInspector() noexcept {
    unit_open_ = false;
    unit_focus_requested_ = false;
    inspected_unit_id_ = -1;
    unit_draft_synced_ = false;
    unit_draft_dirty_ = false;
    unit_rename_open_ = false;
    unit_selected_body_region_ = BodyRegion::Count;
    unit_selected_doll_slot_ = -1;
}

void M8InspectorStocks::openBuildingInspector(int32_t building_id) noexcept {
    if (building_id < 0) {
        return;
    }
    bld_open_ = true;
    inspected_building_id_ = building_id;
    bld_draft_synced_ = false;
    bld_draft_dirty_ = false;
}

void M8InspectorStocks::closeBuildingInspector() noexcept {
    bld_open_ = false;
    inspected_building_id_ = -1;
    bld_draft_synced_ = false;
    bld_draft_dirty_ = false;
}

void M8InspectorStocks::closeInspectors() noexcept {
    closeUnitInspector();
    closeBuildingInspector();
}

void M8InspectorStocks::setStocksOpen(bool open) noexcept {
    stocks_open_ = open;
}

void M8InspectorStocks::closeAll() noexcept {
    closeInspectors();
    stocks_open_ = false;
}

void M8InspectorStocks::resetSessionState() noexcept {
    closeAll();
    unit_tab_ = M8UnitTab::EmotionsNeeds;
    unit_show_all_skills_ = false;
    synced_unit_id_ = -1;
    synced_unit_gen_ = 0;
    unit_nick_buf_.fill('\0');

    synced_bld_id_ = -1;
    synced_bld_gen_ = 0;
    recipe_search_.fill('\0');
    ws_worker_search_.fill('\0');
    room_owner_search_.fill('\0');
    ws_draft_workers_.clear();

    stocks_tab_ = M8StocksTab::Stocks;
    stock_search_.fill('\0');
    stock_cat_filter_.clear();
    kitchen_search_.fill('\0');
    stone_search_.fill('\0');
}

void M8InspectorStocks::appendDemandState(FrontendDemandState& state) const noexcept {
    if (unit_open_ && inspected_unit_id_ >= 0) {
        state.flags |= kDemandPhase8UnitInspector;
        state.inspected_unit_id = inspected_unit_id_;
    }
    if (bld_open_ && inspected_building_id_ >= 0) {
        state.flags |= kDemandPhase8BldInspector;
        state.inspected_building_id = inspected_building_id_;
    }
    if (stocks_open_) {
        state.flags |= kDemandPhase8StocksKitchen;
    }
}

void M8InspectorStocks::syncUnitDraft(const Phase8UnitInspectorSnapshot& u) {
    if (!unit_draft_synced_ || synced_unit_id_ != u.unit_id) {
        unit_draft_synced_ = true;
        unit_draft_dirty_ = false;
        synced_unit_id_ = u.unit_id;
        synced_unit_gen_ = u.generation;
    } else if (unit_draft_dirty_ || synced_unit_gen_ == u.generation) {
        return;
    } else {
        synced_unit_gen_ = u.generation;
    }
    copyStrToBuf(u.nickname, unit_nick_buf_.data(), unit_nick_buf_.size());
}

void M8InspectorStocks::syncBuildingDraft(const Phase8BuildingInspectorSnapshot& b) {
    if (!bld_draft_synced_ || synced_bld_id_ != b.building_id) {
        bld_draft_synced_ = true;
        bld_draft_dirty_ = false;
        synced_bld_id_ = b.building_id;
        synced_bld_gen_ = b.generation;
    } else if (bld_draft_dirty_ || synced_bld_gen_ == b.generation) {
        return;
    } else {
        synced_bld_gen_ = b.generation;
    }

    ws_draft_min_skill_ = std::clamp(b.min_skill_level, 0, 15);
    ws_draft_max_unlimited_ = (b.max_skill_level >= 3000);
    ws_draft_max_skill_ = ws_draft_max_unlimited_ ? 15 : std::clamp(b.max_skill_level, 0, 15);
    if (!ws_draft_max_unlimited_ && ws_draft_max_skill_ < ws_draft_min_skill_) {
        ws_draft_max_skill_ = ws_draft_min_skill_;
    }
    ws_draft_max_orders_ = std::clamp(b.max_general_orders, 0, 10);
    ws_draft_block_orders_ = b.block_general_orders;
    ws_draft_workers_.clear();
    for (int32_t uid : b.permitted_worker_ids) {
        ws_draft_workers_.insert(uid);
    }

    farm_draft_plants_ = b.season_plant_ids;
    farm_draft_fertilize_ = b.seasonal_fertilize;
}

bool M8InspectorStocks::renderUnitInspector(const ImVec2& display_size,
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
    if (!unit_open_) {
        return false;
    }

    const IconAtlas& atlas = effectiveAtlas(icons);
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const float pad = 10.0f * scale;
    const float avail_w = std::max(320.0f, display_size.x - pad * 2.0f);
    const float avail_h = std::max(240.0f, display_size.y - top_bar_h - bottom_reserve - pad * 2.0f);
    const float win_w = std::min(740.0f * scale, avail_w);
    const float win_h = std::min(600.0f * scale, avail_h);

    const float pos_x = std::max(pad, display_size.x - win_w - pad);
    const float pos_y = top_bar_h + pad;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    if (unit_focus_requested_) {
        ImGui::SetNextWindowFocus();
        unit_focus_requested_ = false;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiUnitInspector", nullptr, kM8WindowFlags)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        {
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        const auto uptr = snapshot.unit_inspector;
        const bool ready = (uptr != nullptr && uptr->valid && uptr->unit_id == inspected_unit_id_);

        // 顶部极简栏：图标 + 窗口标题 + 关闭按钮
        {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float h_ic = 16.0f * scale;
            atlas.drawIcon(dl, IconId::Population,
                           ImVec2(hp.x, hp.y + 2.0f * scale),
                           ImVec2(hp.x + h_ic, hp.y + 2.0f * scale + h_ic),
                           palette.col_accent_primary);
            ImGui::Dummy(ImVec2(h_ic, h_ic + 2.0f * scale));
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "单位深度档案", "Unit Inspector"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::SameLine();
            const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
            if (close_x > ImGui::GetCursorPosX()) {
                ImGui::SetCursorPosX(close_x);
            }
            if (ImGui::SmallButton("×##CloseM8Unit")) {
                closeUnitInspector();
            }
        }

        if (!ready) {
            ImGui::Separator();
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "正在读取单位 #%d 的详细档案…", "Loading profile for unit #%d..."),
                               static_cast<int>(inspected_unit_id_));
        } else {
            const auto& u = *uptr;
            syncUnitDraft(u);

            const std::string race_tr = svToStr(i18n.translateTerm(u.race_name, eff_mode));
            const std::string prof_tr = svToStr(i18n.translateTerm(u.raw_profession, eff_mode));
            const std::string job_tr = svToStr(i18n.translateTerm(
                u.current_job.empty() ? std::string_view("No Job") : std::string_view(u.current_job),
                eff_mode));

            const std::string full_name = u.nickname.empty()
                ? u.display_name
                : (u.display_name + (en ? (" \"" + u.nickname + "\"") : (" 「" + u.nickname + "」")));
            char sub_buf[256];
            std::snprintf(sub_buf, sizeof(sub_buf),
                          uiText(en, "%s · %s · %d岁 · %s · 当前: %s",
                                     "%s · %s · Age %d · %s · Job: %s"),
                          race_tr.c_str(),
                          sexLabel(u.sex, en),
                          static_cast<int>(u.age_years),
                          prof_tr.c_str(),
                          job_tr.c_str());

            const ImU32 st_col = unitStressTierColor(u.stress_tier, palette);

            // ==============================================================
            // 顶部固定 Hero 名片区（肖像 + 情绪色环 + 身份徽章 + 主操作）
            // ==============================================================
            EntityHeroSpec hero_spec{};
            hero_spec.title = full_name.c_str();
            hero_spec.subtitle = sub_buf;
            hero_spec.portrait = portraitForUnit(u.race_name, u.raw_profession, u.sex, u.is_animal, u.age_years);
            hero_spec.status_ring_col = st_col;
            hero_spec.action_area_width = 164.0f * scale;

            int bidx = 0;
            auto pushHeroBadge = [&](const char* txt, ImU32 col) {
                if (bidx >= 3 || txt == nullptr || txt[0] == '\0') return;
                hero_spec.badges[static_cast<size_t>(bidx++)] = HeroBadgeSpec{txt, col};
            };
            pushHeroBadge(unitStressTierLabel(u.stress_tier, en), st_col);
            if (u.needs_healthcare || !u.wounds.empty()) {
                pushHeroBadge(u.needs_healthcare
                                  ? uiText(en, "急需医护", "Needs Care")
                                  : uiText(en, "有外伤", "Wounded"),
                              palette.col_crisis);
            }
            if (u.is_animal) {
                if (u.marked_for_slaughter) {
                    pushHeroBadge(uiText(en, "已标记屠宰", "Marked Butcher"), palette.col_crisis);
                }
                if (u.is_gelded) {
                    pushHeroBadge(uiText(en, "已阉割", "Gelded"), palette.col_info);
                } else if (u.marked_for_gelding) {
                    pushHeroBadge(uiText(en, "已标记阉割", "Marked Geld"), palette.col_warning);
                } else if (u.is_pet) {
                    pushHeroBadge(uiText(en, "宠物", "Pet"), palette.col_info);
                }
            } else if (u.is_visitor) {
                pushHeroBadge(uiText(en, "访客", "Visitor"), palette.col_info);
            } else if (u.is_citizen) {
                pushHeroBadge(uiText(en, "要塞市民", "Citizen"), palette.col_brass_rim);
            }
            hero_spec.badge_count = bidx;

            const float content_w = ImGui::GetContentRegionAvail().x;
            const EntityHeroLayout hero = drawEntityHeroHeader(hero_spec, atlas, fonts, palette, scale, content_w);
            const ImVec2 after_hero_pos = ImGui::GetCursorScreenPos();

            // 右侧常驻主操作区：定位 + 改名开关（平时收起昵称输入条）
            {
                const float act_w = std::max(0.0f, hero.action_max.x - hero.action_min.x);
                const float btn_h = 26.0f * scale;
                const float btn_gap = 6.0f * scale;
                const float btn_w = std::max(54.0f * scale, (act_w - btn_gap) * 0.5f);
                const float row_y = hero.action_min.y + std::max(0.0f, (hero.action_max.y - hero.action_min.y - btn_h) * 0.5f);

                ImGui::SetCursorScreenPos(ImVec2(hero.action_min.x, row_y));
                if (spriteActionButton(uiText(en, "定位##UnitFocus", "Focus##UnitFocus"),
                                       ItemZoneSpriteId::ActFocus,
                                       uiText(en, "定位", "Focus"),
                                       false, false, atlas, fonts, palette, scale,
                                       ImVec2(btn_w, btn_h))) {
                    emitFocus(u.x, u.y, u.z, out_commands);
                }
                ImGui::SetCursorScreenPos(ImVec2(hero.action_min.x + btn_w + btn_gap, row_y));
                if (spriteActionButton(uiText(en, "改名##UnitRename", "Rename##UnitRename"),
                                       ItemZoneSpriteId::ActRename,
                                       uiText(en, "改名", "Rename"),
                                       unit_rename_open_, false, atlas, fonts, palette, scale,
                                       ImVec2(btn_w, btn_h))) {
                    unit_rename_open_ = !unit_rename_open_;
                }
            }
            ImGui::SetCursorScreenPos(after_hero_pos);

            // 点击「改名」后才展开的紧凑内联昵称编辑条
            if (unit_rename_open_) {
                ImGui::Spacing();
                const ImVec2 rb_p0 = ImGui::GetCursorScreenPos();
                const float rb_h = 32.0f * scale;
                const ImVec2 rb_p1(rb_p0.x + content_w, rb_p0.y + rb_h);
                drawCardSection(dl, rb_p0, rb_p1, palette, scale, false);

                ImGui::SetCursorScreenPos(ImVec2(rb_p0.x + 8.0f * scale, rb_p0.y + 5.0f * scale));
                ImGui::SetNextItemWidth(std::max(120.0f * scale, content_w - 176.0f * scale));
                if (ImGui::InputTextWithHint("##M8UnitNickname",
                                             uiText(en, "输入昵称...", "Nickname..."),
                                             unit_nick_buf_.data(), unit_nick_buf_.size())) {
                    unit_draft_dirty_ = true;
                }
                ImGui::SameLine(0.0f, 6.0f * scale);
                if (ImGui::SmallButton(uiText(en, "保存昵称", "Save Nickname"))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetUnitNickname;
                    cmd.phase8.unit_id = u.unit_id;
                    cmd.phase8.custom_name = unit_nick_buf_.data();
                    out_commands.push_back(std::move(cmd));
                    unit_draft_dirty_ = false;
                    synced_unit_gen_ = u.generation;
                    unit_rename_open_ = false;
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton(uiText(en, "收起##CloseRename", "Hide##CloseRename"))) {
                    unit_rename_open_ = false;
                }
                ImGui::SetCursorScreenPos(ImVec2(rb_p0.x, rb_p1.y + 2.0f * scale));
                ImGui::Dummy(ImVec2(content_w, 0.0f));
            }

            ImGui::Spacing();

            // ==============================================================
            // 5 个带图标的分段导航栏（filterChip + 数量微标）
            // ==============================================================
            {
                char lbl_health[64];
                if (!u.wounds.empty()) {
                    std::snprintf(lbl_health, sizeof(lbl_health),
                                  uiText(en, "伤情与医疗 (%zu)", "Health (%zu)"), u.wounds.size());
                } else {
                    std::snprintf(lbl_health, sizeof(lbl_health), "%s",
                                  uiText(en, "伤情与医疗", "Health & Wounds"));
                }

                char lbl_inv[64];
                if (!u.inventory.empty()) {
                    std::snprintf(lbl_inv, sizeof(lbl_inv),
                                  uiText(en, "随身与装备 (%zu)", "Gear (%zu)"), u.inventory.size());
                } else {
                    std::snprintf(lbl_inv, sizeof(lbl_inv), "%s",
                                  uiText(en, "随身与装备", "Inventory & Gear"));
                }

                struct UnitTabChipDef {
                    M8UnitTab tab;
                    const char* id;
                    const char* label;
                    IconId icon;
                };
                const UnitTabChipDef tabs[] = {
                    {M8UnitTab::EmotionsNeeds,  "##UTabMood",   uiText(en, "情绪与需求",     "Mood & Needs"), IconId::MoodHappy},
                    {M8UnitTab::HealthWounds,   "##UTabHealth", lbl_health,                                   IconId::Wounded},
                    {M8UnitTab::Inventory,      "##UTabInv",    lbl_inv,                                      IconId::Stocks},
                    {M8UnitTab::RelationsRooms, "##UTabRel",    uiText(en, "亲友信仰与房间", "Relations"),    IconId::Nobles},
                    {M8UnitTab::SkillsAttrs,    "##UTabSkills", uiText(en, "技能与属性",     "Skills"),       IconId::Labor},
                };

                const float line_start_x = ImGui::GetCursorScreenPos().x;
                const float max_x = line_start_x + content_w;
                for (size_t i = 0; i < std::size(tabs); ++i) {
                    const float est_w = ImGui::CalcTextSize(tabs[i].label).x + 38.0f * scale;
                    if (i > 0) {
                        const float next_x = ImGui::GetItemRectMax().x + 5.0f * scale;
                        if (next_x + est_w <= max_x) {
                            ImGui::SameLine(0.0f, 5.0f * scale);
                        }
                    }
                    if (filterChip(tabs[i].id, tabs[i].label, unit_tab_ == tabs[i].tab,
                                   palette, scale, tabs[i].icon, &atlas)) {
                        unit_tab_ = tabs[i].tab;
                    }
                }
            }

            ImGui::Spacing();

            // ==============================================================
            // 分页主内容区（底部预留紧凑处置条，优先保障底栏完整可见可点）
            // ==============================================================
            const float footer_bar_h = 28.0f * scale;
            const float footer_reserve = footer_bar_h + ImGui::GetStyle().ItemSpacing.y + 4.0f * scale;
            const float min_body_h = 180.0f * scale;
            const float avail_body_h = ImGui::GetContentRegionAvail().y - footer_reserve;
            const float body_h = (avail_body_h >= min_body_h) ? avail_body_h : min_body_h;

            if (ImGui::BeginChild("##M8UnitTabBody", ImVec2(0.0f, body_h), ImGuiChildFlags_Borders)) {
                ImDrawList* bdl = ImGui::GetWindowDrawList();
                const float body_w = ImGui::GetContentRegionAvail().x;
                ImFont* body_font = (fonts.bodyFont() != nullptr) ? fonts.bodyFont() : ImGui::GetFont();
                ImFont* cap_font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : body_font;
                const float body_sz = (body_font != nullptr) ? body_font->FontSize : (14.0f * scale);
                const float cap_sz = (cap_font != nullptr) ? cap_font->FontSize : (12.0f * scale);

                switch (unit_tab_) {
                    // --------------------------------------------------------
                    // Tab 1：情绪与需求（顶部双仪表卡 + 下方双栏卡片流）
                    // --------------------------------------------------------
                    case M8UnitTab::EmotionsNeeds: {
                        const float card_gap = 8.0f * scale;
                        const bool two_col_top = (body_w >= 380.0f * scale);
                        const float top_card_w = two_col_top ? ((body_w - card_gap) * 0.5f) : body_w;
                        const float top_card_h = 68.0f * scale;

                        // 左：心境压力仪表卡
                        {
                            const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                            const ImVec2 cp1(cp0.x + top_card_w, cp0.y + top_card_h);
                            drawCardSection(bdl, cp0, cp1, palette, scale, true);

                            const float pad_x = 10.0f * scale;
                            const float ic_sz = 18.0f * scale;
                            atlas.drawIcon(bdl, unitStressTierIcon(u.stress_tier),
                                           ImVec2(cp0.x + pad_x, cp0.y + 8.0f * scale),
                                           ImVec2(cp0.x + pad_x + ic_sz, cp0.y + 8.0f * scale + ic_sz),
                                           st_col);
                            bdl->AddText(body_font, body_sz,
                                         ImVec2(cp0.x + pad_x + ic_sz + 6.0f * scale, cp0.y + 8.0f * scale),
                                         palette.col_text_primary,
                                         uiText(en, "心境压力", "Stress Gauge"));
                            const char* tier_lbl = unitStressTierLabel(u.stress_tier, en);
                            const float pill_w = ImGui::CalcTextSize(tier_lbl).x + 14.0f * scale;
                            drawStatusPill(bdl, ImVec2(cp1.x - pad_x - pill_w, cp0.y + 7.0f * scale),
                                           tier_lbl, st_col, palette, scale);

                            const float stress_frac = std::clamp(
                                (static_cast<float>(u.stress) + 50000.0f) / 100000.0f, 0.0f, 1.0f);
                            drawProgressGauge(bdl,
                                              ImVec2(cp0.x + pad_x, cp0.y + 33.0f * scale),
                                              ImVec2(cp1.x - pad_x, cp0.y + 42.0f * scale),
                                              stress_frac, st_col, palette, scale);

                            char st_sub[96];
                            std::snprintf(st_sub, sizeof(st_sub),
                                          uiText(en, "当前: %d · 长期压力: %d", "Current: %d · Long-term: %d"),
                                          static_cast<int>(u.stress), static_cast<int>(u.longterm_stress));
                            bdl->AddText(cap_font, cap_sz,
                                         ImVec2(cp0.x + pad_x, cp0.y + 47.0f * scale),
                                         palette.col_text_secondary, st_sub);
                            ImGui::Dummy(ImVec2(top_card_w, top_card_h));
                        }

                        if (two_col_top) {
                            ImGui::SameLine(0.0f, card_gap);
                        }

                        // 右：专注度仪表卡
                        {
                            const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                            const ImVec2 cp1(cp0.x + top_card_w, cp0.y + top_card_h);
                            drawCardSection(bdl, cp0, cp1, palette, scale, true);

                            const int32_t denom = std::max<int32_t>(1, u.undistracted_focus);
                            const float focus_frac = std::clamp(
                                static_cast<float>(u.current_focus) / static_cast<float>(denom), 0.0f, 1.0f);
                            const ImU32 foc_col = (focus_frac >= 0.60f) ? palette.col_healthy
                                                : (focus_frac >= 0.30f) ? palette.col_warning
                                                                        : palette.col_crisis;
                            const float pad_x = 10.0f * scale;
                            const float ic_sz = 18.0f * scale;
                            atlas.drawIcon(bdl, IconId::Orders,
                                           ImVec2(cp0.x + pad_x, cp0.y + 8.0f * scale),
                                           ImVec2(cp0.x + pad_x + ic_sz, cp0.y + 8.0f * scale + ic_sz),
                                           foc_col);
                            bdl->AddText(body_font, body_sz,
                                         ImVec2(cp0.x + pad_x + ic_sz + 6.0f * scale, cp0.y + 8.0f * scale),
                                         palette.col_text_primary,
                                         uiText(en, "心神专注", "Focus Gauge"));

                            char foc_badge[48];
                            std::snprintf(foc_badge, sizeof(foc_badge), "%d / %d",
                                          static_cast<int>(u.current_focus),
                                          static_cast<int>(u.undistracted_focus));
                            const float pill_w = ImGui::CalcTextSize(foc_badge).x + 14.0f * scale;
                            drawStatusPill(bdl, ImVec2(cp1.x - pad_x - pill_w, cp0.y + 7.0f * scale),
                                           foc_badge, foc_col, palette, scale);

                            drawProgressGauge(bdl,
                                              ImVec2(cp0.x + pad_x, cp0.y + 33.0f * scale),
                                              ImVec2(cp1.x - pad_x, cp0.y + 42.0f * scale),
                                              focus_frac, foc_col, palette, scale);

                            const char* foc_hint = (focus_frac >= 0.60f)
                                ? uiText(en, "心境清明，工作效率正常", "Focused and productive")
                                : (focus_frac >= 0.30f
                                       ? uiText(en, "存在未满足需求，略有分心", "Distracted by unmet needs")
                                       : uiText(en, "严重分心，急需满足核心需求", "Severely distracted"));
                            bdl->AddText(cap_font, cap_sz,
                                         ImVec2(cp0.x + pad_x, cp0.y + 47.0f * scale),
                                         palette.col_text_secondary, foc_hint);
                            ImGui::Dummy(ImVec2(top_card_w, top_card_h));
                        }

                        ImGui::Spacing();

                        // 下方双栏（窄屏自动上下叠放）
                        const bool two_col_body = (body_w >= 460.0f * scale);
                        const float left_w = two_col_body ? (body_w * 0.56f - card_gap * 0.5f) : body_w;
                        const float right_w = two_col_body ? (body_w - left_w - card_gap) : body_w;

                        auto renderThoughtsCol = [&](float col_w) {
                            ImGui::BeginGroup();
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "近期思绪卡片流 (%zu)", "Recent Thoughts (%zu)"),
                                               u.emotions.size());
                            if (u.emotions.empty()) {
                                ImGui::TextColored(palette.text_secondary, "%s",
                                                   uiText(en, "暂无近期思绪记录", "No recent thoughts"));
                            } else {
                                for (const auto& em : u.emotions) {
                                    const std::string emo_tr = svToStr(i18n.translateTerm(em.emotion_key, eff_mode));
                                    const std::string th_tr = svToStr(i18n.translateTerm(em.thought_caption, eff_mode));
                                    const int sent = classifyEmotionSentiment(em.emotion_key, em.severity);
                                    const ImU32 bar_col = (sent > 0) ? palette.col_healthy
                                                        : (sent < 0) ? palette.col_crisis
                                                                     : palette.col_info;
                                    const IconId emo_ic = (sent > 0) ? IconId::MoodHappy
                                                        : (sent < 0) ? IconId::MoodStressed
                                                                     : IconId::MoodNeutral;

                                    char meta_buf[48];
                                    std::snprintf(meta_buf, sizeof(meta_buf),
                                                  uiText(en, "强度%d · %d年", "Str %d · Y%d"),
                                                  static_cast<int>(em.strength), static_cast<int>(em.year));
                                    const ImVec2 meta_sz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, meta_buf);

                                    const float stripe_w = 3.5f * scale;
                                    const float pad_x = 8.0f * scale;
                                    const float pad_y = 6.0f * scale;
                                    const float text_x0 = stripe_w + pad_x + 18.0f * scale;
                                    const float wrap_w = std::max(80.0f * scale, col_w - text_x0 - pad_x);
                                    const ImVec2 th_sz = body_font->CalcTextSizeA(body_sz, FLT_MAX, wrap_w, th_tr.c_str());
                                    const float card_h = pad_y * 2.0f + cap_sz + 3.0f * scale + std::max(body_sz, th_sz.y);

                                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                    const ImVec2 p1(p0.x + col_w, p0.y + card_h);
                                    drawCardSection(bdl, p0, p1, palette, scale, false);
                                    bdl->AddRectFilled(p0, ImVec2(p0.x + stripe_w, p1.y),
                                                       bar_col, palette.radius_card, ImDrawFlags_RoundCornersLeft);

                                    const float ic_sz = 14.0f * scale;
                                    atlas.drawIcon(bdl, emo_ic,
                                                   ImVec2(p0.x + stripe_w + 5.0f * scale, p0.y + pad_y),
                                                   ImVec2(p0.x + stripe_w + 5.0f * scale + ic_sz, p0.y + pad_y + ic_sz),
                                                   bar_col);

                                    bdl->AddText(cap_font, cap_sz,
                                                 ImVec2(p0.x + text_x0, p0.y + pad_y),
                                                 bar_col, emo_tr.c_str());
                                    bdl->AddText(cap_font, cap_sz,
                                                 ImVec2(p1.x - pad_x - meta_sz.x, p0.y + pad_y),
                                                 palette.col_text_secondary, meta_buf);
                                    bdl->AddText(body_font, body_sz,
                                                 ImVec2(p0.x + text_x0, p0.y + pad_y + cap_sz + 3.0f * scale),
                                                 palette.col_text_primary,
                                                 th_tr.c_str(), nullptr, wrap_w);

                                    ImGui::Dummy(ImVec2(col_w, card_h + 4.0f * scale));
                                }
                            }
                            ImGui::EndGroup();
                        };

                        auto renderNeedsPrefsCol = [&](float col_w) {
                            ImGui::BeginGroup();
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "未满足需求 (%zu)", "Unmet Needs (%zu)"),
                                               u.unmet_needs.size());
                            if (u.unmet_needs.empty()) {
                                ImGui::TextColored(palette.healthy, "%s",
                                                   uiText(en, "核心精神需求均已满足", "All core needs satisfied"));
                            } else {
                                for (const auto& nd : u.unmet_needs) {
                                    std::string nd_tr = svToStr(i18n.translateTerm(nd.need_key, eff_mode));
                                    if (eff_mode == GlossaryMode::Original) {
                                        // Need keys are CamelCase enums, not player-facing English labels.
                                        for (size_t i = 1; i < nd_tr.size(); ++i) {
                                            if (nd_tr[i] >= 'A' && nd_tr[i] <= 'Z' &&
                                                nd_tr[i - 1] >= 'a' && nd_tr[i - 1] <= 'z') {
                                                nd_tr.insert(i++, 1, ' ');
                                            }
                                        }
                                    }
                                    const bool has_deity = !nd.deity_name.empty();
                                    const float pad_x = 8.0f * scale;
                                    const float pad_y = 5.0f * scale;
                                    const float card_h = pad_y * 2.0f + cap_sz + 5.0f * scale + 7.0f * scale;
                                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                    const ImVec2 p1(p0.x + col_w, p0.y + card_h);
                                    drawCardSection(bdl, p0, p1, palette, scale, false);

                                    // focus_level 通常范围为 [-50000, +400]；映射为 [0.05, 1.0]
                                    const float sat_frac = (nd.focus_level >= 0)
                                        ? std::clamp(0.65f + static_cast<float>(nd.focus_level) / 1200.0f, 0.65f, 1.0f)
                                        : std::clamp(0.60f + static_cast<float>(nd.focus_level) / 25000.0f, 0.05f, 0.60f);
                                    const ImU32 nd_col = (nd.focus_level < -10000) ? palette.col_crisis
                                                       : (nd.focus_level < 0)      ? palette.col_warning
                                                                                   : palette.col_healthy;

                                    std::string title_line = nd_tr;
                                    if (has_deity) {
                                        title_line += " · " + nd.deity_name;
                                    }
                                    char val_buf[64];
                                    std::snprintf(val_buf, sizeof(val_buf),
                                                  uiText(en, "专注 %d · 需求 %d", "Focus %d · Need %d"),
                                                  static_cast<int>(nd.focus_level),
                                                  static_cast<int>(nd.need_level));
                                    const ImVec2 val_sz = cap_font->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, val_buf);

                                    bdl->AddText(cap_font, cap_sz,
                                                 ImVec2(p0.x + pad_x, p0.y + pad_y),
                                                 palette.col_text_primary, title_line.c_str());
                                    bdl->AddText(cap_font, cap_sz,
                                                 ImVec2(p1.x - pad_x - val_sz.x, p0.y + pad_y),
                                                 nd_col, val_buf);
                                    drawProgressGauge(bdl,
                                                      ImVec2(p0.x + pad_x, p0.y + pad_y + cap_sz + 4.0f * scale),
                                                      ImVec2(p1.x - pad_x, p0.y + pad_y + cap_sz + 11.0f * scale),
                                                      sat_frac, nd_col, palette, scale);
                                    ImGui::Dummy(ImVec2(col_w, card_h + 4.0f * scale));
                                }
                            }

                            if (!u.personality_facets.empty() || !u.preferences.empty()) {
                                ImGui::Spacing();
                                ImGui::TextColored(palette.accent_primary, "%s",
                                                   uiText(en, "性格与偏好云", "Personality & Preferences"));
                                ImVec2 cur = ImGui::GetCursorScreenPos();
                                const float start_x = cur.x;
                                const float max_x = start_x + col_w;
                                float row_h = 0.0f;
                                float total_h = 0.0f;

                                auto drawCloudPill = [&](const std::string& txt, ImU32 col) {
                                    if (txt.empty()) return;
                                    const float est_w = ImGui::CalcTextSize(txt.c_str()).x + 14.0f * scale;
                                    if (cur.x > start_x && cur.x + est_w > max_x) {
                                        cur.x = start_x;
                                        cur.y += row_h + 4.0f * scale;
                                        total_h += row_h + 4.0f * scale;
                                        row_h = 0.0f;
                                    }
                                    ImVec2 psz{};
                                    drawStatusPill(bdl, cur, txt.c_str(), col, palette, scale, &psz);
                                    cur.x += psz.x + 5.0f * scale;
                                    row_h = std::max(row_h, psz.y);
                                };

                                for (const auto& pf : u.personality_facets) {
                                    drawCloudPill(svToStr(i18n.translateTerm(pf, eff_mode)), palette.col_info);
                                }
                                for (const auto& pref : u.preferences) {
                                    drawCloudPill(svToStr(i18n.translateTerm(pref, eff_mode)), palette.col_brass_rim);
                                }
                                total_h += row_h;
                                ImGui::Dummy(ImVec2(col_w, total_h + 4.0f * scale));
                            }
                            ImGui::EndGroup();
                        };

                        renderThoughtsCol(left_w);
                        if (two_col_body) {
                            ImGui::SameLine(0.0f, card_gap);
                        } else {
                            ImGui::Separator();
                        }
                        renderNeedsPrefsCol(right_w);
                        break;
                    }

                    // --------------------------------------------------------
                    // Tab 2：伤情与医疗（诊断条 + 6 枚医疗图章 + 左人体热力图 + 右伤口卡）
                    // --------------------------------------------------------
                    case M8UnitTab::HealthWounds: {
                        if (u.needs_healthcare) {
                            const std::string banner_msg = u.medical_summary.empty()
                                ? std::string(uiText(en, "该单位当前急需医院诊断与救护处理",
                                                         "Unit requires medical attention at a hospital"))
                                : translateCommaSeparated(u.medical_summary, i18n, eff_mode);
                            calloutBanner("##M8HealthCallout", AlertSeverity::Crisis, IconId::Wounded,
                                          banner_msg.c_str(), atlas, fonts, palette, scale, nullptr, false, body_w);

                            // 6 枚带 ItemZoneSpriteId 图标的医疗需求徽章
                            struct MedBadgeDef {
                                bool active;
                                ItemZoneSpriteId sprite;
                                const char* zh;
                                const char* en_lbl;
                                ImU32 col;
                            };
                            const MedBadgeDef med_badges[] = {
                                {u.needs_diagnosis,  ItemZoneSpriteId::MedDiagnose,   "待诊断",     "Diagnosis",  palette.col_warning},
                                {u.needs_recovery,   ItemZoneSpriteId::MedRecovery,   "需救护",     "Recovery",   palette.col_crisis},
                                {u.needs_immobilize, ItemZoneSpriteId::MedImmobilize, "需固定骨折", "Immobilize", palette.col_crisis},
                                {u.needs_dressing,   ItemZoneSpriteId::MedDressing,   "需包扎",     "Dressing",   palette.col_warning},
                                {u.needs_suture,     ItemZoneSpriteId::MedSuture,     "需缝合",     "Suture",     palette.col_crisis},
                                {u.needs_crutch,     ItemZoneSpriteId::MedCrutch,     "需拐杖",     "Crutch",     palette.col_info},
                            };
                            ImVec2 mp = ImGui::GetCursorScreenPos();
                            const float mx0 = mp.x;
                            const float mx_max = mx0 + body_w;
                            float mrow_h = 0.0f;
                            float mtotal_h = 0.0f;
                            bool any_med = false;
                            for (const auto& mb : med_badges) {
                                if (!mb.active) continue;
                                any_med = true;
                                const char* lbl = uiText(en, mb.zh, mb.en_lbl);
                                const float est_w = ImGui::CalcTextSize(lbl).x + 34.0f * scale;
                                if (mp.x > mx0 && mp.x + est_w > mx_max) {
                                    mp.x = mx0;
                                    mp.y += mrow_h + 4.0f * scale;
                                    mtotal_h += mrow_h + 4.0f * scale;
                                    mrow_h = 0.0f;
                                }
                                const ImVec2 sz = drawItemZonePill(bdl, mp, mb.sprite, lbl, mb.col,
                                                                   atlas, fonts, palette, scale);
                                mp.x += sz.x + 6.0f * scale;
                                mrow_h = std::max(mrow_h, sz.y);
                            }
                            if (any_med) {
                                mtotal_h += mrow_h;
                                ImGui::Dummy(ImVec2(body_w, mtotal_h + 4.0f * scale));
                            }
                        } else {
                            // 柔和松绿健康卡片
                            const float hc_h = 38.0f * scale;
                            const ImVec2 hp0 = ImGui::GetCursorScreenPos();
                            const ImVec2 hp1(hp0.x + body_w, hp0.y + hc_h);
                            bdl->AddRectFilled(hp0, hp1, ImGui::ColorConvertFloat4ToU32(palette.healthy_container), palette.radius_card);
                            bdl->AddRectFilled(hp0, ImVec2(hp0.x + 4.0f * scale, hp1.y),
                                               palette.col_healthy, palette.radius_card, ImDrawFlags_RoundCornersLeft);
                            bdl->AddRect(hp0, hp1, withAlphaCol(palette.healthy, 0.55f), palette.radius_card, 0, 1.0f);
                            const float ic_sz = 18.0f * scale;
                            atlas.drawIcon(bdl, IconId::MoodHappy,
                                           ImVec2(hp0.x + 12.0f * scale, hp0.y + (hc_h - ic_sz) * 0.5f),
                                           ImVec2(hp0.x + 12.0f * scale + ic_sz, hp0.y + (hc_h + ic_sz) * 0.5f),
                                           palette.col_healthy);
                            bdl->AddText(body_font, body_sz,
                                         ImVec2(hp0.x + 38.0f * scale, hp0.y + (hc_h - body_sz) * 0.5f),
                                         palette.col_text_primary,
                                         uiText(en, "健康状况良好 · 暂无急需医护项目",
                                                    "Healthy · No immediate medical care required"));
                            ImGui::Dummy(ImVec2(body_w, hc_h + 4.0f * scale));
                        }

                        ImGui::Spacing();

                        // 计算 6 分区最高伤情严重度
                        std::array<BodyRegionSeverity, static_cast<size_t>(BodyRegion::Count)> severities{};
                        std::array<int, static_cast<size_t>(BodyRegion::Count)> region_counts{};
                        severities.fill(BodyRegionSeverity::Healthy);
                        region_counts.fill(0);

                        auto woundSeverity = [](const UnitWoundEntry& w) noexcept -> BodyRegionSeverity {
                            if (w.artery_torn || w.bleeding > 0 || w.broken || w.infected) {
                                return BodyRegionSeverity::Critical;
                            }
                            if (w.sutured || w.splinted) {
                                return BodyRegionSeverity::Treated;
                            }
                            return BodyRegionSeverity::Wounded;
                        };

                        for (const auto& w : u.wounds) {
                            const uint8_t mask = classifyBodyRegionsMask(w.body_part_summary);
                            const BodyRegionSeverity ws_sev = woundSeverity(w);
                            for (size_t ri = 0; ri < static_cast<size_t>(BodyRegion::Count); ++ri) {
                                if ((mask & static_cast<uint8_t>(1u << ri)) == 0) {
                                    continue;
                                }
                                ++region_counts[ri];
                                if (static_cast<uint8_t>(ws_sev) > static_cast<uint8_t>(severities[ri])) {
                                    severities[ri] = ws_sev;
                                }
                            }
                        }

                        const float diag_col_w = 148.0f * scale;
                        const float col_gap = 10.0f * scale;
                        const bool split_health = (body_w >= diag_col_w + 220.0f * scale);
                        const float wounds_w = split_health ? (body_w - diag_col_w - col_gap) : body_w;

                        // 左栏：矮人 6 分区伤情热力图
                        ImGui::BeginGroup();
                        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "身体热力图", "Body Map"));
                        BodyRegion hovered_reg = BodyRegion::Count;
                        drawBodySilhouetteDiagram("##M8UnitBodyMap", severities, &unit_selected_body_region_,
                                                  palette, scale, ImVec2(diag_col_w, 168.0f * scale), &hovered_reg);
                        if (hovered_reg != BodyRegion::Count) {
                            const size_t hi = static_cast<size_t>(hovered_reg);
                            ImGui::SetTooltip(uiText(en, "%s · %s (%d 处伤情)\n点击切换部位筛选",
                                                         "%s · %s (%d wounds)\nClick to filter"),
                                              bodyRegionLabel(hovered_reg, en),
                                              bodySeverityLabel(severities[hi], en),
                                              region_counts[hi]);
                        }
                        // 图例小点
                        {
                            const ImVec2 lp = ImGui::GetCursorScreenPos();
                            const std::array<std::pair<ImU32, const char*>, 4> kLegend = {{
                                {palette.col_healthy, uiText(en, "健康", "OK")},
                                {palette.col_info,    uiText(en, "已治", "Tx")},
                                {palette.col_warning, uiText(en, "轻伤", "Wnd")},
                                {palette.col_crisis,  uiText(en, "危重", "Crit")},
                            }};
                            float lx = lp.x;
                            float ly = lp.y + 3.0f * scale;
                            for (size_t li = 0; li < kLegend.size(); ++li) {
                                if (li == 2) {
                                    lx = lp.x;
                                    ly += cap_sz + 4.0f * scale;
                                }
                                bdl->AddCircleFilled(ImVec2(lx + 4.0f * scale, ly + cap_sz * 0.5f),
                                                     3.2f * scale, kLegend[li].first, 10);
                                bdl->AddText(cap_font, cap_sz, ImVec2(lx + 10.0f * scale, ly),
                                             palette.col_text_secondary, kLegend[li].second);
                                lx += diag_col_w * 0.5f;
                            }
                            ImGui::Dummy(ImVec2(diag_col_w, (cap_sz + 4.0f * scale) * 2.0f + 4.0f * scale));
                        }
                        if (unit_selected_body_region_ != BodyRegion::Count) {
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "筛选: %s", "Filter: %s"),
                                               bodyRegionLabel(unit_selected_body_region_, en));
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton(uiText(en, "清除##ClrBodyFilter", "Clear##ClrBodyFilter"))) {
                                unit_selected_body_region_ = BodyRegion::Count;
                            }
                        }
                        ImGui::EndGroup();

                        if (split_health) {
                            ImGui::SameLine(0.0f, col_gap);
                        } else {
                            ImGui::Separator();
                        }

                        // 右栏：伤情视觉卡片列表
                        ImGui::BeginGroup();
                        if (unit_selected_body_region_ != BodyRegion::Count) {
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "伤情详情 · 当前筛选：%s", "Wounds · Filtered: %s"),
                                               bodyRegionLabel(unit_selected_body_region_, en));
                        } else {
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "身体部位伤情 (%zu)", "Body Wounds (%zu)"),
                                               u.wounds.size());
                        }

                        int shown_wounds = 0;
                        for (const auto& w : u.wounds) {
                            const uint8_t mask = classifyBodyRegionsMask(w.body_part_summary);
                            if (unit_selected_body_region_ != BodyRegion::Count &&
                                (mask & bodyRegionBit(unit_selected_body_region_)) == 0) {
                                continue;
                            }
                            ++shown_wounds;
                            const BodyRegionSeverity sev = woundSeverity(w);
                            const ImU32 accent = (sev == BodyRegionSeverity::Critical) ? palette.col_crisis
                                               : (sev == BodyRegionSeverity::Wounded)  ? palette.col_warning
                                               : (sev == BodyRegionSeverity::Treated)  ? palette.col_info
                                                                                       : palette.col_healthy;
                            const std::string bp_tr = translateCommaSeparated(w.body_part_summary, i18n, eff_mode);

                            const float stripe_w = 3.5f * scale;
                            const float pad_x = 8.0f * scale;
                            const float pad_y = 6.0f * scale;
                            const float card_h = pad_y * 2.0f + body_sz + 6.0f * scale + (cap_sz + 6.0f * scale);
                            const ImVec2 p0 = ImGui::GetCursorScreenPos();
                            const ImVec2 p1(p0.x + wounds_w, p0.y + card_h);
                            drawCardSection(bdl, p0, p1, palette, scale, false);
                            bdl->AddRectFilled(p0, ImVec2(p0.x + stripe_w, p1.y),
                                               accent, palette.radius_card, ImDrawFlags_RoundCornersLeft);

                            // 上排：部位标题 + 出血/疼痛红琥珀胶囊
                            bdl->AddText(body_font, body_sz,
                                         ImVec2(p0.x + stripe_w + pad_x, p0.y + pad_y),
                                         palette.col_text_primary, bp_tr.c_str());

                            float rx = p1.x - pad_x;
                            if (w.pain > 0) {
                                char pbuf[32];
                                std::snprintf(pbuf, sizeof(pbuf), uiText(en, "疼痛 %d", "Pain %d"), static_cast<int>(w.pain));
                                const float pw = ImGui::CalcTextSize(pbuf).x + 14.0f * scale;
                                rx -= pw;
                                drawStatusPill(bdl, ImVec2(rx, p0.y + pad_y - 1.0f * scale),
                                               pbuf, palette.col_warning, palette, scale);
                                rx -= 5.0f * scale;
                            }
                            if (w.bleeding > 0) {
                                char bbuf[32];
                                std::snprintf(bbuf, sizeof(bbuf), uiText(en, "出血 %d", "Bleed %d"), static_cast<int>(w.bleeding));
                                const float bw = ImGui::CalcTextSize(bbuf).x + 14.0f * scale;
                                rx -= bw;
                                drawStatusPill(bdl, ImVec2(rx, p0.y + pad_y - 1.0f * scale),
                                               bbuf, palette.col_crisis, palette, scale);
                            }

                            // 下排：动脉破裂 / 骨折 / 感染 / 已缝合 / 已夹板 彩色徽章
                            ImVec2 tag_p(p0.x + stripe_w + pad_x, p0.y + pad_y + body_sz + 5.0f * scale);
                            bool has_tag = false;
                            auto addWoundBadge = [&](bool cond, const char* txt, ImU32 col) {
                                if (!cond) return;
                                has_tag = true;
                                ImVec2 psz{};
                                drawStatusPill(bdl, tag_p, txt, col, palette, scale, &psz);
                                tag_p.x += psz.x + 5.0f * scale;
                            };
                            addWoundBadge(w.artery_torn, uiText(en, "动脉破裂", "Artery Torn"), palette.col_crisis);
                            addWoundBadge(w.broken,      uiText(en, "骨折",     "Broken"),      palette.col_crisis);
                            addWoundBadge(w.infected,    uiText(en, "感染",     "Infected"),    palette.col_crisis);
                            addWoundBadge(w.sutured,     uiText(en, "已缝合",   "Sutured"),     palette.col_info);
                            addWoundBadge(w.splinted,    uiText(en, "已夹板",   "Splinted"),    palette.col_info);
                            if (!has_tag) {
                                addWoundBadge(true, uiText(en, "外伤", "Wound"), palette.col_warning);
                            }

                            ImGui::Dummy(ImVec2(wounds_w, card_h + 5.0f * scale));
                        }
                        if (shown_wounds == 0) {
                            ImGui::TextColored(palette.healthy, "%s",
                                               (unit_selected_body_region_ != BodyRegion::Count)
                                                   ? uiText(en, "该部位无外伤记录", "No wounds in selected region")
                                                   : uiText(en, "无可见外伤", "No visible wounds"));
                        }
                        ImGui::EndGroup();
                        break;
                    }

                    // --------------------------------------------------------
                    // Tab 3：随身与装备（左 RPG 10 槽纸娃娃 + 右随身物品卡片列表）
                    // --------------------------------------------------------
                    case M8UnitTab::Inventory: {
                        // 将 u.inventory 智能匹配到 10 个纸娃娃槽位
                        struct DollSlotBinding {
                            const UnitInventoryEntry* primary = nullptr;
                            int count = 0;
                        };
                        std::array<DollSlotBinding, 10> slots{};
                        for (const auto& it : u.inventory) {
                            const int sidx = matchEquipSlotIndex(it);
                            if (sidx >= 0 && sidx < 10) {
                                auto& b = slots[static_cast<size_t>(sidx)];
                                ++b.count;
                                if (b.primary == nullptr || it.quality > b.primary->quality) {
                                    b.primary = &it;
                                }
                            }
                        }

                        const float doll_col_w = 222.0f * scale;
                        const float col_gap = 10.0f * scale;
                        const bool split_inv = (body_w >= doll_col_w + 220.0f * scale);
                        const float list_w = split_inv ? (body_w - doll_col_w - col_gap) : body_w;

                        // 左栏：RPG 10 槽纸娃娃
                        ImGui::BeginGroup();
                        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "装备纸娃娃", "Equipment Paper Doll"));
                        const ImVec2 dp0 = ImGui::GetCursorScreenPos();
                        const float slot_sz = 40.0f * scale;
                        const float cell_w = 64.0f * scale;
                        const float cell_h = slot_sz + cap_sz + 8.0f * scale;
                        const float doll_pad_x = std::max(6.0f * scale, (doll_col_w - cell_w * 3.0f) * 0.5f);
                        const float doll_pad_y = 8.0f * scale;
                        const float doll_card_h = doll_pad_y * 2.0f + cell_h * 4.0f + 6.0f * scale;
                        const ImVec2 dp1(dp0.x + doll_col_w, dp0.y + doll_card_h);
                        drawCardSection(bdl, dp0, dp1, palette, scale, false);

                        // 4 行 × 3 列对称人形排布（-1 表示留空）
                        static constexpr int kDollGrid[4][3] = {
                            {-1,  2, -1}, //     头盔
                            { 0,  3,  1}, // 武器 胸甲 盾牌
                            { 5,  4,  7}, // 护手 护腿 箭袋
                            { 8,  6,  9}, // 背包 战靴 水壶
                        };

                        for (int r = 0; r < 4; ++r) {
                            for (int c = 0; c < 3; ++c) {
                                const int sidx = kDollGrid[r][c];
                                if (sidx < 0) continue;
                                const float cx = dp0.x + doll_pad_x + c * cell_w + (cell_w - slot_sz) * 0.5f;
                                const float cy = dp0.y + doll_pad_y + r * cell_h;

                                const auto& bind = slots[static_cast<size_t>(sidx)];
                                PaperDollSlotSpec ps{};
                                ps.slot_silhouette = itemZoneSpriteForEquipSlot(static_cast<size_t>(sidx));
                                ps.equipped = (bind.primary != nullptr);
                                ps.selected = (unit_selected_doll_slot_ == sidx);
                                char cnt_buf[16]{};
                                if (bind.primary != nullptr) {
                                    ps.item_icon = inferUnitItemSprite(*bind.primary);
                                    ps.quality = bind.primary->quality;
                                    ps.wear = bind.primary->wear;
                                    if (bind.count > 1) {
                                        std::snprintf(cnt_buf, sizeof(cnt_buf), "+%d", bind.count - 1);
                                        ps.badge_text = cnt_buf;
                                    }
                                }

                                char sid[32];
                                std::snprintf(sid, sizeof(sid), "##M8DollSlot_%d", sidx);
                                ImGui::SetCursorScreenPos(ImVec2(cx, cy));
                                if (paperDollSlot(sid, ps, atlas, fonts, palette, scale)) {
                                    unit_selected_doll_slot_ = (unit_selected_doll_slot_ == sidx) ? -1 : sidx;
                                }
                                if (ImGui::IsItemHovered()) {
                                    const char* slbl = equipSlotLabel(static_cast<size_t>(sidx), en);
                                    if (bind.primary != nullptr) {
                                        const std::string iname = svToStr(i18n.translateTerm(bind.primary->display_name, eff_mode));
                                        const std::string bpart = svToStr(i18n.translateTerm(bind.primary->body_part_name, eff_mode));
                                        ImGui::SetTooltip(uiText(en, "%s\n%s\n品质: %s · 磨损: %s%s%s",
                                                                     "%s\n%s\nQuality: %s · Wear: %s%s%s"),
                                                          slbl,
                                                          iname.c_str(),
                                                          qualityLabel(bind.primary->quality, en),
                                                          wearLabel(bind.primary->wear, en),
                                                          bpart.empty() ? "" : uiText(en, "\n部位: ", "\nPart: "),
                                                          bpart.c_str());
                                    } else {
                                        ImGui::SetTooltip(uiText(en, "%s\n未装备", "%s\nEmpty slot"), slbl);
                                    }
                                }

                                // 槽位名称居中微标
                                const char* slbl = equipSlotLabel(static_cast<size_t>(sidx), en);
                                const ImVec2 lsz = cap_font->CalcTextSizeA(cap_sz * 0.88f, FLT_MAX, 0.0f, slbl);
                                bdl->AddText(cap_font, cap_sz * 0.88f,
                                             ImVec2(cx + (slot_sz - lsz.x) * 0.5f, cy + slot_sz + 2.0f * scale),
                                             ps.selected ? palette.col_accent_primary : palette.col_text_secondary,
                                             slbl);
                            }
                        }

                        ImGui::SetCursorScreenPos(ImVec2(dp0.x, dp1.y + 4.0f * scale));
                        ImGui::Dummy(ImVec2(doll_col_w, 0.0f));
                        if (unit_selected_doll_slot_ >= 0) {
                            ImGui::TextColored(palette.accent_primary,
                                               uiText(en, "已选槽位: %s", "Slot: %s"),
                                               equipSlotLabel(static_cast<size_t>(unit_selected_doll_slot_), en));
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton(uiText(en, "全部##ClrSlot", "All##ClrSlot"))) {
                                unit_selected_doll_slot_ = -1;
                            }
                        }
                        ImGui::EndGroup();

                        if (split_inv) {
                            ImGui::SameLine(0.0f, col_gap);
                        } else {
                            ImGui::Separator();
                        }

                        // 右栏：随身、搬运与刺入物品卡片列表
                        ImGui::BeginGroup();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "随身与搬运物品 (%zu)", "Carried & Equipped Items (%zu)"),
                                           u.inventory.size());
                        if (u.inventory.empty()) {
                            ImGui::TextColored(palette.text_secondary, "%s",
                                               uiText(en, "未携带任何物品", "Carrying no items"));
                        } else {
                            for (size_t i = 0; i < u.inventory.size(); ++i) {
                                const auto& it = u.inventory[i];
                                const int sidx = matchEquipSlotIndex(it);
                                if (unit_selected_doll_slot_ >= 0 && sidx != unit_selected_doll_slot_) {
                                    continue;
                                }
                                const std::string iname = svToStr(i18n.translateTerm(it.display_name, eff_mode));
                                const ItemZoneSpriteId ispr = inferUnitItemSprite(it);
                                const ImU32 qcol = qualityColorU32(it.quality, palette);
                                const bool is_stuck = (it.mode_key == "StuckIn");
                                const ImU32 role_col = is_stuck ? palette.col_crisis
                                                     : (it.mode_key == "Weapon" ? palette.col_accent_primary
                                                     : (it.mode_key == "Worn"   ? palette.col_healthy
                                                                                : palette.col_info));
                                const ImU32 wear_col = (it.wear >= 3) ? palette.col_crisis
                                                     : (it.wear == 2) ? palette.col_warning
                                                                      : palette.col_text_secondary;

                                const float pad_x = 8.0f * scale;
                                const float pad_y = 6.0f * scale;
                                const float ic_sz = 24.0f * scale;
                                const float card_h = std::max(ic_sz + pad_y * 2.0f,
                                                              pad_y * 2.0f + body_sz + 4.0f * scale + (cap_sz + 5.0f * scale));
                                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                const ImVec2 p1(p0.x + list_w, p0.y + card_h);
                                drawCardSection(bdl, p0, p1, palette, scale, false);
                                if (is_stuck) {
                                    bdl->AddRect(p0, p1, palette.col_crisis, palette.radius_card, 0, 1.5f);
                                }

                                // 左侧物品图标框
                                const ImVec2 ib0(p0.x + pad_x, p0.y + (card_h - ic_sz) * 0.5f);
                                const ImVec2 ib1(ib0.x + ic_sz, ib0.y + ic_sz);
                                bdl->AddRectFilled(ib0, ib1, palette.col_surface, palette.radius_control);
                                atlas.drawItemZoneIcon(bdl, ispr,
                                                       ImVec2(ib0.x + 2.0f, ib0.y + 2.0f),
                                                       ImVec2(ib1.x - 2.0f, ib1.y - 2.0f),
                                                       IM_COL32_WHITE);
                                bdl->AddRect(ib0, ib1, qcol, palette.radius_control, 0, it.quality >= 4 ? 1.5f : 1.0f);

                                const float tx = ib1.x + 8.0f * scale;
                                bdl->AddText(body_font, body_sz,
                                             ImVec2(tx, p0.y + pad_y),
                                             palette.col_text_primary, iname.c_str());

                                // 下排徽章：佩戴方式 + 品质 + 磨损
                                ImVec2 bp(tx, p0.y + pad_y + body_sz + 3.0f * scale);
                                ImVec2 psz{};
                                drawStatusPill(bdl, bp, invModeLabel(it.mode_key, en), role_col, palette, scale, &psz);
                                bp.x += psz.x + 5.0f * scale;
                                drawStatusPill(bdl, bp, qualityLabel(it.quality, en), qcol, palette, scale, &psz);
                                bp.x += psz.x + 5.0f * scale;
                                drawStatusPill(bdl, bp, wearLabel(it.wear, en), wear_col, palette, scale, &psz);

                                ImGui::Dummy(ImVec2(list_w, card_h + 4.0f * scale));
                            }
                        }
                        ImGui::EndGroup();
                        break;
                    }

                    // --------------------------------------------------------
                    // Tab 4：亲友信仰与房间（双视觉卡片分区）
                    // --------------------------------------------------------
                    case M8UnitTab::RelationsRooms: {
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "亲友与神明信仰 (%zu)", "Relations & Worship (%zu)"),
                                           u.relations.size());
                        if (u.relations.empty()) {
                            ImGui::TextColored(palette.text_secondary, "%s",
                                               uiText(en, "暂无亲友或神明记录", "No recorded relations or deities"));
                        } else {
                            for (size_t i = 0; i < u.relations.size(); ++i) {
                                const auto& rel = u.relations[i];
                                ImGui::PushID(static_cast<int>(i) + 1000);

                                const float pad_x = 8.0f * scale;
                                const float pad_y = 6.0f * scale;
                                const float ic_sz = 24.0f * scale;
                                const float card_h = std::max(44.0f * scale, pad_y * 2.0f + body_sz + 6.0f * scale + cap_sz);
                                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                const ImVec2 p1(p0.x + body_w, p0.y + card_h);
                                drawCardSection(bdl, p0, p1, palette, scale, false);

                                const ImU32 rel_col = (rel.relation_key == "Grudge") ? palette.col_crisis
                                                    : (rel.relation_key == "Deity")  ? palette.col_brass_rim
                                                    : (rel.relation_key == "Spouse" || rel.relation_key == "Lover")
                                                                                     ? palette.col_accent_primary
                                                                                     : palette.col_healthy;
                                const ImVec2 ib0(p0.x + pad_x, p0.y + (card_h - ic_sz) * 0.5f);
                                atlas.drawItemZoneIcon(bdl, relationSprite(rel.relation_key),
                                                       ib0, ImVec2(ib0.x + ic_sz, ib0.y + ic_sz), IM_COL32_WHITE);

                                const float tx = ib0.x + ic_sz + 8.0f * scale;
                                bdl->AddText(body_font, body_sz,
                                             ImVec2(tx, p0.y + pad_y),
                                             palette.col_text_primary, rel.target_name.c_str());

                                // 关系胶囊 + 亲密度微条
                                const char* rlbl = relationLabel(rel.relation_key, en);
                                ImVec2 psz{};
                                drawStatusPill(bdl, ImVec2(tx, p0.y + pad_y + body_sz + 3.0f * scale),
                                               rlbl, rel_col, palette, scale, &psz);
                                const float gx0 = tx + psz.x + 8.0f * scale;
                                const float gw = 76.0f * scale;
                                const float gy = p0.y + pad_y + body_sz + 3.0f * scale + (psz.y - 6.0f * scale) * 0.5f;
                                const float gfrac = std::clamp(static_cast<float>(rel.strength) / 100.0f, 0.0f, 1.0f);
                                drawProgressGauge(bdl, ImVec2(gx0, gy), ImVec2(gx0 + gw, gy + 6.0f * scale),
                                                  gfrac, rel_col, palette, scale);
                                char sbuf[32];
                                std::snprintf(sbuf, sizeof(sbuf), "%d", static_cast<int>(rel.strength));
                                bdl->AddText(cap_font, cap_sz,
                                             ImVec2(gx0 + gw + 5.0f * scale, p0.y + pad_y + body_sz + 3.0f * scale),
                                             palette.col_text_secondary, sbuf);

                                // 右侧操作按钮
                                const float btn_h = 22.0f * scale;
                                const float by = p0.y + (card_h - btn_h) * 0.5f;
                                float bx = p1.x - pad_x;
                                if (rel.target_unit_id >= 0) {
                                    const float bw = 58.0f * scale;
                                    bx -= bw;
                                    ImGui::SetCursorScreenPos(ImVec2(bx, by));
                                    if (spriteActionButton(uiText(en, "检视", "Inspect"),
                                                           ItemZoneSpriteId::Count,
                                                           uiText(en, "检视", "Inspect"),
                                                           false, false, atlas, fonts, palette, scale,
                                                           ImVec2(bw, btn_h))) {
                                        openUnitInspector(rel.target_unit_id);
                                    }
                                    bx -= 5.0f * scale;
                                }
                                if (rel.x > -30000) {
                                    const float bw = 62.0f * scale;
                                    bx -= bw;
                                    ImGui::SetCursorScreenPos(ImVec2(bx, by));
                                    if (spriteActionButton(uiText(en, "定位", "Focus"),
                                                           ItemZoneSpriteId::ActFocus,
                                                           uiText(en, "定位", "Focus"),
                                                           false, false, atlas, fonts, palette, scale,
                                                           ImVec2(bw, btn_h))) {
                                        emitFocus(rel.x, rel.y, rel.z, out_commands);
                                    }
                                }

                                ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 4.0f * scale));
                                ImGui::Dummy(ImVec2(body_w, 0.0f));
                                ImGui::PopID();
                            }
                        }

                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::Spacing();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "名下房间 (%zu)", "Owned Rooms (%zu)"),
                                           u.owned_rooms.size());
                        if (u.owned_rooms.empty()) {
                            ImGui::TextColored(palette.text_secondary, "%s",
                                               uiText(en, "名下暂无分配房间", "No assigned rooms"));
                        } else {
                            for (const auto& rm : u.owned_rooms) {
                                ImGui::PushID(rm.building_id + 5000);
                                const std::string rtype = svToStr(i18n.translateTerm(rm.zone_type_key, eff_mode));
                                const std::string rname = svToStr(i18n.translateTerm(rm.display_name, eff_mode));

                                const float pad_x = 8.0f * scale;
                                const float pad_y = 6.0f * scale;
                                const float ic_sz = 24.0f * scale;
                                const float card_h = std::max(44.0f * scale, pad_y * 2.0f + body_sz + 6.0f * scale + cap_sz);
                                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                const ImVec2 p1(p0.x + body_w, p0.y + card_h);
                                drawCardSection(bdl, p0, p1, palette, scale, false);

                                const ImVec2 ib0(p0.x + pad_x, p0.y + (card_h - ic_sz) * 0.5f);
                                atlas.drawItemZoneIcon(bdl,
                                                       itemZoneSpriteForCivzone(civzoneKindFromKey(rm.zone_type_key)),
                                                       ib0, ImVec2(ib0.x + ic_sz, ib0.y + ic_sz), IM_COL32_WHITE);

                                const float tx = ib0.x + ic_sz + 8.0f * scale;
                                bdl->AddText(body_font, body_sz,
                                             ImVec2(tx, p0.y + pad_y),
                                             palette.col_text_primary, rname.c_str());

                                ImVec2 bp(tx, p0.y + pad_y + body_sz + 3.0f * scale);
                                ImVec2 psz{};
                                drawStatusPill(bdl, bp, rtype.c_str(), palette.col_brass_rim, palette, scale, &psz);
                                bp.x += psz.x + 5.0f * scale;
                                char fbuf[32];
                                std::snprintf(fbuf, sizeof(fbuf), uiText(en, "家具 %d", "%d furn."),
                                              static_cast<int>(rm.furniture_count));
                                drawStatusPill(bdl, bp, fbuf, palette.col_info, palette, scale, &psz);

                                const float btn_h = 22.0f * scale;
                                const float by = p0.y + (card_h - btn_h) * 0.5f;
                                float bx = p1.x - pad_x;
                                {
                                    const float bw = 72.0f * scale;
                                    bx -= bw;
                                    ImGui::SetCursorScreenPos(ImVec2(bx, by));
                                    if (spriteActionButton(uiText(en, "设施管理", "Manage"),
                                                           ItemZoneSpriteId::Count,
                                                           uiText(en, "设施管理", "Manage"),
                                                           false, false, atlas, fonts, palette, scale,
                                                           ImVec2(bw, btn_h))) {
                                        openBuildingInspector(rm.building_id);
                                    }
                                    bx -= 5.0f * scale;
                                }
                                {
                                    const float bw = 62.0f * scale;
                                    bx -= bw;
                                    ImGui::SetCursorScreenPos(ImVec2(bx, by));
                                    if (spriteActionButton(uiText(en, "定位", "Focus"),
                                                           ItemZoneSpriteId::ActFocus,
                                                           uiText(en, "定位", "Focus"),
                                                           false, false, atlas, fonts, palette, scale,
                                                           ImVec2(bw, btn_h))) {
                                        emitFocus(rm.x, rm.y, rm.z, out_commands);
                                    }
                                }

                                ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 4.0f * scale));
                                ImGui::Dummy(ImVec2(body_w, 0.0f));
                                ImGui::PopID();
                            }
                        }
                        break;
                    }

                    // --------------------------------------------------------
                    // Tab 5：技能与属性（核心专长网格 + 双栏双向属性条）
                    // --------------------------------------------------------
                    case M8UnitTab::SkillsAttrs: {
                        // 筛选并按等级降序排列技能
                        std::vector<size_t> skill_order;
                        skill_order.reserve(u.skills.size());
                        size_t learned_count = 0;
                        for (size_t i = 0; i < u.skills.size(); ++i) {
                            const bool learned = (u.skills[i].rating > 0 || u.skills[i].experience > 0);
                            if (learned) ++learned_count;
                            if (unit_show_all_skills_ || learned) {
                                skill_order.push_back(i);
                            }
                        }
                        std::sort(skill_order.begin(), skill_order.end(), [&](size_t a, size_t b) {
                            if (u.skills[a].rating != u.skills[b].rating) {
                                return u.skills[a].rating > u.skills[b].rating;
                            }
                            return u.skills[a].experience > u.skills[b].experience;
                        });

                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "技能专长 (%zu / %zu)", "Skills (%zu / %zu)"),
                                           learned_count, u.skills.size());
                        ImGui::SameLine(0.0f, 12.0f * scale);
                        ImGui::Checkbox(uiText(en, "显示全部技能##ShowAllSkills", "Show All##ShowAllSkills"),
                                        &unit_show_all_skills_);

                        if (skill_order.empty()) {
                            ImGui::PushStyleColor(ImGuiCol_Text, palette.text_secondary);
                            if (!unit_show_all_skills_ && !u.skills.empty()) {
                                ImGui::TextWrapped(
                                    "%s",
                                    uiText(en,
                                           "暂无已习得技能（勾选上方「显示全部技能」查看全部）",
                                           "No learned skills (check \"Show All\" above to view all)"));
                            } else {
                                ImGui::TextUnformatted(uiText(en, "暂无已习得技能", "No learned skills"));
                            }
                            ImGui::PopStyleColor();
                        } else {
                            const float gap = 6.0f * scale;
                            const int cols = (body_w >= 540.0f * scale) ? 3 : ((body_w >= 340.0f * scale) ? 2 : 1);
                            const float tile_w = (body_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
                            const float tile_h = 46.0f * scale;

                            for (size_t idx = 0; idx < skill_order.size(); ++idx) {
                                const auto& sk = u.skills[skill_order[idx]];
                                if (idx % static_cast<size_t>(cols) != 0) {
                                    ImGui::SameLine(0.0f, gap);
                                }
                                const std::string sname = resolveTermText(sk.skill_caption, sk.skill_key, i18n, eff_mode);
                                const ImU32 tcol = skillTierColorU32(sk.rating, palette);
                                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                                const ImVec2 p1(p0.x + tile_w, p0.y + tile_h);

                                drawCardSection(bdl, p0, p1, palette, scale, sk.rating >= 10);
                                const float stripe_w = 3.5f * scale;
                                bdl->AddRectFilled(p0, ImVec2(p0.x + stripe_w, p1.y),
                                                   tcol, palette.radius_card, ImDrawFlags_RoundCornersLeft);

                                char lv_buf[24];
                                std::snprintf(lv_buf, sizeof(lv_buf), "Lv.%d", static_cast<int>(sk.rating));
                                const float lv_w = ImGui::CalcTextSize(lv_buf).x + 12.0f * scale;
                                drawStatusPill(bdl, ImVec2(p1.x - 6.0f * scale - lv_w, p0.y + 5.0f * scale),
                                               lv_buf, tcol, palette, scale);

                                const float text_x = p0.x + stripe_w + 7.0f * scale;
                                bdl->PushClipRect(ImVec2(text_x, p0.y + 4.0f * scale),
                                                  ImVec2(p1.x - 10.0f * scale - lv_w, p0.y + 24.0f * scale), true);
                                bdl->AddText(body_font, body_sz, ImVec2(text_x, p0.y + 6.0f * scale),
                                             palette.col_text_primary, sname.c_str());
                                bdl->PopClipRect();

                                // 阶位标签 + 经验进度微条
                                const char* tlbl = skillTierName(sk.rating, en);
                                bdl->AddText(cap_font, cap_sz * 0.90f,
                                             ImVec2(text_x, p0.y + 25.0f * scale),
                                             tcol, tlbl);
                                const float xp_denom = static_cast<float>(500 + std::max<int32_t>(0, sk.rating) * 100);
                                const float xp_frac = std::clamp(static_cast<float>(sk.experience) / xp_denom, 0.0f, 1.0f);
                                const float bar_x0 = text_x + 36.0f * scale;
                                const float bar_x1 = p1.x - 8.0f * scale;
                                if (bar_x1 > bar_x0 + 14.0f * scale) {
                                    drawProgressGauge(bdl,
                                                      ImVec2(bar_x0, p0.y + 30.0f * scale),
                                                      ImVec2(bar_x1, p0.y + 36.0f * scale),
                                                      xp_frac, tcol, palette, scale);
                                }
                                ImGui::Dummy(ImVec2(tile_w, tile_h + 2.0f * scale));
                            }
                        }

                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::Spacing();

                        // 下半区：体格与精神属性双栏双向属性条
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "体格与精神属性 (%zu)", "Physical & Mental Attributes (%zu)"),
                                           u.attributes.size());

                        const float attr_gap = 14.0f * scale;
                        const bool split_attr = (body_w >= 440.0f * scale);
                        const float col_w = split_attr ? ((body_w - attr_gap) * 0.5f) : body_w;

                        auto renderAttrColumn = [&](bool mental, const char* title) {
                            ImGui::BeginGroup();
                            ImGui::TextColored(palette.text_secondary, "%s", title);
                            int count = 0;
                            for (const auto& at : u.attributes) {
                                if (at.is_mental != mental) continue;
                                ++count;
                                const std::string aname = svToStr(i18n.translateTerm(at.attr_key, eff_mode));
                                const int32_t median = (at.max_value >= 1200)
                                    ? 1000
                                    : std::max<int32_t>(1, at.max_value / 2);
                                const int32_t max_v = std::max<int32_t>(
                                    at.max_value, std::max<int32_t>(at.value, median * 2));
                                drawBipolarAttributeBar(aname.c_str(), at.value, median, 0, max_v,
                                                        fonts, palette, scale, col_w);
                            }
                            if (count == 0) {
                                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "无数据", "No data"));
                            }
                            ImGui::EndGroup();
                        };

                        renderAttrColumn(false, uiText(en, "体格属性", "Physical Attributes"));
                        if (split_attr) {
                            ImGui::SameLine(0.0f, attr_gap);
                        } else {
                            ImGui::Spacing();
                        }
                        renderAttrColumn(true, uiText(en, "精神属性", "Mental Attributes"));
                        break;
                    }
                }
            }
            ImGui::EndChild();

            // ==============================================================
            // 底部视觉降级的紧凑处置条（隔离危险操作，同时保持既有回归测试 100% 兼容）
            // ==============================================================
            {
                const ImVec2 fp0 = ImGui::GetCursorScreenPos();
                const float bar_h = footer_bar_h;
                const ImVec2 fp1(fp0.x + content_w, fp0.y + bar_h);
                dl->AddRectFilled(fp0, fp1, withAlphaCol(palette.surface_container_low, 0.90f), palette.radius_control);
                dl->AddRect(fp0, fp1, palette.col_outline_subtle, palette.radius_control, 0, 1.0f);

                const float ic_sz = 14.0f * scale;
                atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ActExpel,
                                       ImVec2(fp0.x + 8.0f * scale, fp0.y + (bar_h - ic_sz) * 0.5f),
                                       ImVec2(fp0.x + 8.0f * scale + ic_sz, fp0.y + (bar_h + ic_sz) * 0.5f),
                                       IM_COL32_WHITE);
                ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
                const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (12.0f * scale);
                dl->AddText(cap_f, cap_sz,
                            ImVec2(fp0.x + 26.0f * scale, fp0.y + (bar_h - cap_sz) * 0.5f),
                            palette.col_text_secondary,
                            uiText(en, "危险处置", "Unit Disposal"));

                // 右侧依次摆放降级危险按钮
                const float btn_h = 22.0f * scale;
                const float by = fp0.y + (bar_h - btn_h) * 0.5f;
                float rx = fp1.x - 6.0f * scale;

                // 1) 驱逐离境（最右侧）
                {
                    const char* expel_lbl = uiText(en, "驱逐离境", "Expel");
                    const float ew = std::max(68.0f * scale, ImGui::CalcTextSize(expel_lbl).x + 18.0f * scale);
                    rx -= ew;
                    ImGui::SetCursorScreenPos(ImVec2(rx, by));
                    ImGui::BeginDisabled(!u.can_expel);
                    if (spriteActionButton(expel_lbl, ItemZoneSpriteId::Count, expel_lbl,
                                           false, true, atlas, fonts, palette, scale, ImVec2(ew, btn_h))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::ExpelUnit;
                        cmd.phase8.unit_id = u.unit_id;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !u.can_expel) {
                        const std::string expel_tip = u.cannot_expel_reason.empty()
                            ? std::string(uiText(en, "当前单位无法驱逐", "This unit cannot be expelled"))
                            : svToStr(i18n.translateTerm(u.cannot_expel_reason, eff_mode));
                        ImGui::SetTooltip("%s", expel_tip.c_str());
                    }
                    rx -= 6.0f * scale;
                }

                // 2) 动物：阉割 & 屠宰
                if (u.is_animal) {
                    if (u.is_gelded) {
                        const char* glbl = uiText(en, "已阉割", "Gelded");
                        const float gw = std::max(60.0f * scale, ImGui::CalcTextSize(glbl).x + 16.0f * scale);
                        rx -= gw;
                        ImGui::SetCursorScreenPos(ImVec2(rx, by));
                        ImGui::BeginDisabled(true);
                        spriteActionButton(glbl, ItemZoneSpriteId::Count, glbl,
                                           false, false, atlas, fonts, palette, scale, ImVec2(gw, btn_h));
                        ImGui::EndDisabled();
                        rx -= 6.0f * scale;
                    } else {
                        const char* glbl = u.marked_for_gelding
                            ? uiText(en, "取消阉割", "Cancel Geld")
                            : uiText(en, "标记阉割", "Geld");
                        const float gw = std::max(68.0f * scale, ImGui::CalcTextSize(glbl).x + 16.0f * scale);
                        rx -= gw;
                        ImGui::SetCursorScreenPos(ImVec2(rx, by));
                        ImGui::BeginDisabled(!u.is_geldable);
                        if (spriteActionButton(glbl, ItemZoneSpriteId::Count, glbl,
                                               u.marked_for_gelding, !u.marked_for_gelding,
                                               atlas, fonts, palette, scale, ImVec2(gw, btn_h))) {
                            UiCommand cmd{};
                            cmd.type = CommandType::SetAnimalGelding;
                            cmd.phase8.unit_id = u.unit_id;
                            cmd.phase8.enable_flag = !u.marked_for_gelding;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !u.is_geldable) {
                            ImGui::SetTooltip("%s", uiText(en, "该动物不可阉割", "This animal cannot be gelded"));
                        }
                        rx -= 6.0f * scale;
                    }

                    const bool disable_slaughter = u.is_pet || !u.can_slaughter;
                    const char* slbl = u.marked_for_slaughter
                        ? uiText(en, "取消屠宰", "Cancel Butcher")
                        : uiText(en, "标记屠宰", "Butcher");
                    const float sw = std::max(68.0f * scale, ImGui::CalcTextSize(slbl).x + 16.0f * scale);
                    rx -= sw;
                    ImGui::SetCursorScreenPos(ImVec2(rx, by));
                    ImGui::BeginDisabled(disable_slaughter);
                    if (spriteActionButton(slbl, ItemZoneSpriteId::Count, slbl,
                                           u.marked_for_slaughter, !u.marked_for_slaughter,
                                           atlas, fonts, palette, scale, ImVec2(sw, btn_h))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetAnimalSlaughter;
                        cmd.phase8.unit_id = u.unit_id;
                        cmd.phase8.enable_flag = !u.marked_for_slaughter;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && disable_slaughter) {
                        ImGui::SetTooltip("%s", u.is_pet
                                                    ? uiText(en, "宠物不可屠宰", "Pets cannot be butchered")
                                                    : uiText(en, "当前动物无法标记屠宰", "This animal cannot be butchered"));
                    }
                }

                ImGui::SetCursorScreenPos(ImVec2(fp0.x, fp1.y));
                ImGui::Dummy(ImVec2(content_w, 0.0f));
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

namespace {

thread_local const IconAtlas* tl_m8_stocks_icons = nullptr;
thread_local const FontManager* tl_m8_stocks_fonts = nullptr;

struct ScopedM8StocksRenderCtx {
    const IconAtlas* prev_icons = nullptr;
    const FontManager* prev_fonts = nullptr;
    ScopedM8StocksRenderCtx(const IconAtlas* icons, const FontManager* fonts) noexcept
        : prev_icons(tl_m8_stocks_icons), prev_fonts(tl_m8_stocks_fonts) {
        tl_m8_stocks_icons = icons;
        tl_m8_stocks_fonts = fonts;
    }
    ~ScopedM8StocksRenderCtx() noexcept {
        tl_m8_stocks_icons = prev_icons;
        tl_m8_stocks_fonts = prev_fonts;
    }
};

void m8FlowSameLineIfFits(float item_w, float gap_x, float max_screen_x) {
    const float next_x = ImGui::GetItemRectMax().x + gap_x;
    if (next_x + item_w <= max_screen_x) {
        ImGui::SameLine(0.0f, gap_x);
    }
}

bool m8SpriteFilterChip(const char* widget_id,
                        ItemZoneSpriteId sprite,
                        const char* label,
                        bool selected,
                        const IconAtlas& icons,
                        const FontManager* fonts,
                        const ThemePalette& pal,
                        float scale) {
    ImFont* font = (fonts != nullptr && fonts->captionFont() != nullptr) ? fonts->captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.0f * scale);
    const char* text = (label != nullptr) ? label : "";
    const bool has_spr = (sprite != ItemZoneSpriteId::Count);
    const float icon_sz = 14.0f * scale;
    const float gap = (has_spr && text[0] != '\0') ? (4.0f * scale) : 0.0f;
    const float pad_x = 8.0f * scale;
    const ImVec2 txt_sz = (font != nullptr && text[0] != '\0')
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text)
        : ImVec2(0.0f, font_sz);
    const float chip_w = pad_x * 2.0f + (has_spr ? icon_sz : 0.0f) + gap + txt_sz.x;
    const float chip_h = 24.0f * scale;

    const bool clicked = ImGui::InvisibleButton(widget_id, ImVec2(chip_w, chip_h));
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float r = std::min(pal.radius_chip, chip_h * 0.25f);

    ImU32 bg = pal.col_surface_high;
    ImU32 rim = pal.col_outline_subtle;
    ImU32 fg = pal.col_text_secondary;
    if (selected) {
        bg = pal.col_accent_container;
        rim = pal.col_accent_primary;
        fg = pal.col_on_accent_container;
    } else if (held || hovered) {
        bg = pal.col_surface_highest;
        rim = pal.col_outline_strong;
        fg = pal.col_text_primary;
    }
    dl->AddRectFilled(p0, p1, bg, r);
    dl->AddRect(p0, p1, rim, r, 0, selected ? 1.35f : 1.0f);
    if (selected) {
        dl->AddRectFilled(ImVec2(p0.x + 1.5f, p1.y - 2.5f * scale),
                          ImVec2(p1.x - 1.5f, p1.y - 0.5f),
                          pal.col_accent_primary, 0.0f);
    }

    float cx = p0.x + pad_x;
    const float cy = (p0.y + p1.y) * 0.5f;
    if (has_spr) {
        icons.drawItemZoneIcon(dl, sprite,
                               ImVec2(cx, cy - icon_sz * 0.5f),
                               ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                               IM_COL32_WHITE);
        cx += icon_sz + gap;
    }
    if (font != nullptr && text[0] != '\0') {
        dl->AddText(font, font_sz, ImVec2(cx, cy - txt_sz.y * 0.5f), fg, text);
    }
    return clicked;
}

bool m8KitchenPillToggle(const char* widget_id,
                         bool enabled,
                         const char* on_lbl,
                         const char* off_lbl,
                         bool available,
                         const char* na_lbl,
                         const FontManager* fonts,
                         const ThemePalette& pal,
                         float scale,
                         float width) {
    ImFont* font = (fonts != nullptr && fonts->captionFont() != nullptr) ? fonts->captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.0f * scale);
    const float h = 21.0f * scale;

    ImGui::BeginDisabled(!available);
    const bool clicked = ImGui::InvisibleButton(widget_id, ImVec2(width, h));
    const bool hovered = available && ImGui::IsItemHovered();
    ImGui::EndDisabled();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float r = pal.radius_chip;

    ImU32 bg = withAlphaCol(pal.surface_container_low, 0.85f);
    ImU32 rim = pal.col_outline_subtle;
    ImU32 fg = pal.col_text_tertiary;
    const char* txt = na_lbl;
    if (available) {
        if (enabled) {
            bg = hovered ? withAlphaCol(pal.healthy_container, 1.0f) : withAlphaCol(pal.healthy_container, 0.88f);
            rim = pal.col_healthy;
            fg = pal.col_healthy;
            txt = on_lbl;
        } else {
            bg = hovered ? withAlphaCol(pal.crisis_container, 1.0f) : withAlphaCol(pal.crisis_container, 0.88f);
            rim = pal.col_crisis;
            fg = pal.col_crisis;
            txt = off_lbl;
        }
    }

    dl->AddRectFilled(p0, p1, bg, r);
    dl->AddRect(p0, p1, rim, r, 0, available ? 1.15f : 0.8f);

    if (font != nullptr && txt != nullptr && txt[0] != '\0') {
        const ImVec2 tsz = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, txt);
        const float dot_r = available ? (2.8f * scale) : 0.0f;
        const float dot_gap = available ? (5.0f * scale) : 0.0f;
        const float total_w = (available ? (dot_r * 2.0f + dot_gap) : 0.0f) + tsz.x;
        float cx = (p0.x + p1.x - total_w) * 0.5f;
        const float cy = (p0.y + p1.y) * 0.5f;
        if (available) {
            dl->AddCircleFilled(ImVec2(cx + dot_r, cy), dot_r, rim, 10);
            cx += dot_r * 2.0f + dot_gap;
        }
        dl->AddText(font, font_sz, ImVec2(cx, cy - tsz.y * 0.5f), fg, txt);
    }
    return available && clicked;
}

ItemZoneSpriteId inferRecipeOrJobSprite(std::string_view name,
                                        std::string_view key_or_code,
                                        std::string_view workshop_type) noexcept {
    auto hasAny = [&](std::initializer_list<std::string_view> needles) noexcept {
        return containsAnyIcase(name, needles) || containsAnyIcase(key_or_code, needles);
    };

    if (hasAny({"bolt", "arrow", "ammo", "弩矢", "弹药", "箭"})) return ItemZoneSpriteId::ItemAmmo;
    if (hasAny({"shield", "buckler", "盾"})) return ItemZoneSpriteId::ItemShield;
    if (hasAny({"sword", "axe", "mace", "hammer", "spear", "pick", "crossbow", "bow", "weapon",
                "halberd", "pike", "dagger", "maul", "scourge", "whip", "剑", "斧", "锤", "矛", "镐", "弩", "弓", "武器"})) {
        return ItemZoneSpriteId::ItemWeapon;
    }
    if (hasAny({"breastplate", "mail", "helm", "greave", "gauntlet", "armor", "armour", "plate", "chain",
                "护甲", "胸甲", "头盔", "护腿", "手甲", "锁甲"})) {
        return ItemZoneSpriteId::ItemArmor;
    }
    if (hasAny({"splint", "夹板"})) return ItemZoneSpriteId::ItemSplint;
    if (hasAny({"crutch", "拐杖"})) return ItemZoneSpriteId::ItemCrutch;
    if (hasAny({"soap", "肥皂", "皂"})) return ItemZoneSpriteId::ItemSoap;
    if (hasAny({"plaster", "gypsum", "石膏"})) return ItemZoneSpriteId::ItemPlaster;
    if (hasAny({"thread", "yarn", "spin", "丝线", "纺线", "缝合线"})) return ItemZoneSpriteId::ItemThread;
    if (hasAny({"cloth", "weave", "loom", "silk", "robe", "cloak", "tunic", "trouser", "shirt", "sock", "hood", "dress", "dye",
                "织布", "布", "绸", "染", "衣", "袍", "斗篷"})) {
        return ItemZoneSpriteId::ItemCloth;
    }
    if (hasAny({"leather", "tan", "hide", "skin", "waterskin", "quiver", "backpack", "boot", "shoe", "glove",
                "皮革", "制革", "皮", "靴", "水袋", "箭袋", "背包"})) {
        return ItemZoneSpriteId::ItemLeather;
    }
    if (hasAny({"charcoal", "coke", "ash", "potash", "pearlash", "fuel", "木炭", "焦炭", "草木灰", "碱灰"})) {
        return ItemZoneSpriteId::ItemCharcoal;
    }
    if (hasAny({"smelt", "bar", "ingot", "pig iron", "steel", "bronze", "brass", "melt",
                "冶炼", "锭", "炼钢", "熔炼"})) {
        return ItemZoneSpriteId::ItemBar;
    }
    if (hasAny({"block", "brick", "砖"})) return ItemZoneSpriteId::ItemBlocks;
    if (hasAny({"brew", "drink", "wine", "ale", "beer", "mead", "酿酒", "酒"})) return ItemZoneSpriteId::ItemDrinkBarrel;
    if (hasAny({"meal", "roast", "biscuit", "stew", "cook", "prepare", "熟食", "烹饪", "烤", "炖"})) {
        return ItemZoneSpriteId::ItemFoodMeal;
    }
    if (hasAny({"cheese", "milk", "egg", "奶酪", "挤奶", "蛋"})) return ItemZoneSpriteId::ItemCheeseEgg;
    if (hasAny({"butcher", "meat", "fish", "tallow", "fat", "屠宰", "肉", "鱼", "炼油"})) return ItemZoneSpriteId::ItemMeatFish;
    if (hasAny({"plant", "flour", "sugar", "mill", "thresh", "extract", "syrup", "seed", "植物", "磨粉", "面粉", "糖", "种子"})) {
        return ItemZoneSpriteId::ItemPlant;
    }
    if (hasAny({"barrel", "bin", "bucket", "bag", "pot", "jug", "flask", "cage", "wheelbarrow", "minecart", "pottery",
                "桶", "箱", "袋", "罐", "壶", "笼", "独轮车", "矿车"})) {
        return ItemZoneSpriteId::ItemContainer;
    }
    if (hasAny({"bed", "table", "chair", "throne", "cabinet", "coffer", "chest", "coffin", "casket", "door", "hatch",
                "grate", "statue", "slab", "stand", "rack", "bookcase", "pedestal", "nest", "hive", "bench", "millstone", "quern",
                "床", "桌", "椅", "柜", "棺", "门", "格栅", "雕像", "石碑", "书架"})) {
        return ItemZoneSpriteId::ItemFurniture;
    }
    if (hasAny({"gem", "encrust", "cut", "glass", "crystal", "window", "宝石", "镶嵌", "切割", "玻璃"})) {
        return ItemZoneSpriteId::ItemGem;
    }
    if (hasAny({"coin", "mint", "钱币", "铸币"})) return ItemZoneSpriteId::ItemCoins;
    if (hasAny({"paper", "sheet", "parchment", "scroll", "quire", "book", "bind", "纸", "羊皮纸", "卷轴", "书"})) {
        return ItemZoneSpriteId::ItemSheet;
    }
    if (hasAny({"animal", "train", "tame", "kennel", "shear", "驯", "剪毛", "动物"})) return ItemZoneSpriteId::ItemAnimals;
    if (hasAny({"wood", "log", "wooden", "木"})) return ItemZoneSpriteId::ItemWood;
    if (hasAny({"stone", "rock", "boulder", "石"})) return ItemZoneSpriteId::ItemBoulder;

    // 回退至所属车间语义
    if (containsAnyIcase(workshop_type, {"smelter", "forge", "metalsmith"})) return ItemZoneSpriteId::ItemBar;
    if (containsAnyIcase(workshop_type, {"woodfurnace", "wood furnace", "ashery"})) return ItemZoneSpriteId::ItemCharcoal;
    if (containsAnyIcase(workshop_type, {"still"})) return ItemZoneSpriteId::ItemDrinkBarrel;
    if (containsAnyIcase(workshop_type, {"kitchen"})) return ItemZoneSpriteId::ItemFoodMeal;
    if (containsAnyIcase(workshop_type, {"butcher", "fishery"})) return ItemZoneSpriteId::ItemMeatFish;
    if (containsAnyIcase(workshop_type, {"farmer", "quern", "millstone"})) return ItemZoneSpriteId::ItemPlant;
    if (containsAnyIcase(workshop_type, {"jeweler", "glass"})) return ItemZoneSpriteId::ItemGem;
    if (containsAnyIcase(workshop_type, {"leather", "tanner"})) return ItemZoneSpriteId::ItemLeather;
    if (containsAnyIcase(workshop_type, {"clothier", "loom", "dyer"})) return ItemZoneSpriteId::ItemCloth;
    if (containsAnyIcase(workshop_type, {"mason", "carpenter"})) return ItemZoneSpriteId::ItemFurniture;
    if (containsAnyIcase(workshop_type, {"bowyer"})) return ItemZoneSpriteId::ItemWeapon;
    return ItemZoneSpriteId::ItemCrafts;
}

ItemZoneSpriteId inferKitchenItemSprite(const KitchenItemEntry& k) noexcept {
    auto hasAny = [&](std::initializer_list<std::string_view> needles) noexcept {
        return containsAnyIcase(k.raw_name, needles) || containsAnyIcase(k.display_name, needles);
    };

    if (hasAny({"wine", "ale", "beer", "rum", "mead", "cider", "booze", "liquor", "alcohol", "drink", "whiskey", "grog",
                "酒", "麦酒", "果酒", "饮品"})) {
        return ItemZoneSpriteId::ItemDrinkBarrel;
    }
    if (hasAny({"meat", "fish", "tallow", "fat", "tripe", "liver", "heart", "lung", "brain", "tongue",
                "spleen", "kidney", "sweetbread", "shellfish", "oyster", "mussel", "clam", "fin", "muscle",
                "肉", "鱼", "脂", "肝", "心", "肺", "肠", "贝"})) {
        return ItemZoneSpriteId::ItemMeatFish;
    }
    if (hasAny({"cheese", "egg", "milk", "cream", "奶酪", "乳", "蛋"})) {
        return ItemZoneSpriteId::ItemCheeseEgg;
    }
    if (!k.is_plant_seed_group && hasAny({"seed", "spawn", "nut", "pit", "种子", "菌种", "核"})) {
        return ItemZoneSpriteId::ItemSeeds;
    }
    if (hasAny({"meal", "roast", "stew", "biscuit", "flour", "sugar", "syrup", "honey", "oil", "powder", "paste",
                "熟食", "面粉", "糖", "蜜", "浆", "油"})) {
        return ItemZoneSpriteId::ItemFoodMeal;
    }
    if (k.is_plant_seed_group || k.can_brew ||
        hasAny({"plant", "mushroom", "helmet", "tail", "blade", "berry", "fruit", "root", "leaf", "flower",
                "grass", "reed", "wheat", "barley", "oat", "rye", "pod", "vine", "herb",
                "菇", "草", "果", "麦", "叶", "根", "茎", "豆", "花"})) {
        return ItemZoneSpriteId::ItemPlant;
    }
    return ItemZoneSpriteId::ItemFoodMeal;
}

void drawM8SectionBanner(ImDrawList* dl,
                         IconId icon,
                         const char* title,
                         const char* right_badge,
                         ImU32 badge_col,
                         const IconAtlas& icons,
                         const FontManager& fonts,
                         const ThemePalette& pal,
                         float scale,
                         float width) {
    const float h = 28.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + width, p0.y + h);
    drawCardSection(dl, p0, p1, pal, scale, true);
    dl->AddRectFilled(p0, ImVec2(p0.x + 3.5f * scale, p1.y),
                      pal.col_accent_primary, pal.radius_card, ImDrawFlags_RoundCornersLeft);

    const float ic_sz = 15.0f * scale;
    const float ix = p0.x + 9.0f * scale;
    const float iy = p0.y + (h - ic_sz) * 0.5f;
    icons.drawIcon(dl, icon, ImVec2(ix, iy), ImVec2(ix + ic_sz, iy + ic_sz), pal.col_accent_primary);

    ImFont* f = (fonts.bodyFont() != nullptr) ? fonts.bodyFont() : ImGui::GetFont();
    const float fsz = (f != nullptr) ? f->FontSize : (14.0f * scale);
    if (f != nullptr && title != nullptr && title[0] != '\0') {
        const ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, title);
        dl->AddText(f, fsz, ImVec2(ix + ic_sz + 6.0f * scale, p0.y + (h - tsz.y) * 0.5f),
                    pal.col_text_primary, title);
    }

    if (right_badge != nullptr && right_badge[0] != '\0') {
        const float pw = ImGui::CalcTextSize(right_badge).x + 14.0f * scale;
        const float ph = ImGui::GetTextLineHeight() + 4.0f * scale;
        drawStatusPill(dl, ImVec2(p1.x - 8.0f * scale - pw, p0.y + (h - ph) * 0.5f),
                       right_badge, badge_col != 0 ? badge_col : pal.col_brass_rim, pal, scale);
    }

    ImGui::Dummy(ImVec2(width, h + 3.0f * scale));
}

void drawM8QuantityCapsule(ImDrawList* dl,
                           int32_t value,
                           ImU32 accent_col,
                           const FontManager* fonts,
                           const ThemePalette& pal,
                           float scale) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(value));
    ImFont* f = (fonts != nullptr && fonts->bodyFont() != nullptr) ? fonts->bodyFont() : ImGui::GetFont();
    const float fsz = (f != nullptr) ? f->FontSize : (14.0f * scale);
    const ImVec2 tsz = (f != nullptr) ? f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, buf) : ImGui::CalcTextSize(buf);
    const float px = 7.0f * scale;
    const float py = 2.0f * scale;
    const float w = std::max(34.0f * scale, tsz.x + px * 2.0f);
    const float h = tsz.y + py * 2.0f;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    const ImVec4 ac = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 bg = ImGui::ColorConvertFloat4ToU32(
        ImVec4(pal.surface_container.x * 0.82f + ac.x * 0.18f,
               pal.surface_container.y * 0.82f + ac.y * 0.18f,
               pal.surface_container.z * 0.82f + ac.z * 0.18f,
               0.98f));
    dl->AddRectFilled(p0, p1, bg, pal.radius_chip);
    dl->AddRect(p0, p1, accent_col, pal.radius_chip, 0, 1.0f);
    if (f != nullptr) {
        dl->AddText(f, fsz, ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + py),
                    value > 0 ? pal.col_text_primary : pal.col_text_tertiary, buf);
    }
    ImGui::Dummy(ImVec2(w, h));
}

} // namespace

bool M8InspectorStocks::renderBuildingInspector(const ImVec2& display_size,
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
                                                int32_t* out_open_zone_drawer_id,
                                                const IconAtlas* icons) {
    if (!bld_open_) {
        return false;
    }

    const IconAtlas& atlas = effectiveAtlas(icons);
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const float pad = 10.0f * scale;
    const float avail_w = std::max(300.0f, display_size.x - pad * 2.0f);
    const float avail_h = std::max(200.0f, display_size.y - top_bar_h - bottom_reserve - pad * 2.0f);
    const float win_w = std::min(660.0f * scale, avail_w);
    const float win_h = std::min(560.0f * scale, avail_h);

    const float pos_x = unit_open_
        ? pad
        : std::max(pad, display_size.x - win_w - pad);
    const float pos_y = top_bar_h + pad;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiBuildingInspector", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        {
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        const auto bptr = snapshot.building_inspector;
        const bool ready = (bptr != nullptr && bptr->valid && bptr->building_id == inspected_building_id_);

        {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float h_ic = 16.0f * scale;
            atlas.drawIcon(dl, IconId::Build,
                           ImVec2(hp.x, hp.y + 2.0f * scale),
                           ImVec2(hp.x + h_ic, hp.y + 2.0f * scale + h_ic),
                           palette.col_accent_primary);
            ImGui::Dummy(ImVec2(h_ic, h_ic + 2.0f * scale));
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "建筑与设施管理", "Building Inspector"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::SameLine();
            const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
            if (close_x > ImGui::GetCursorPosX()) {
                ImGui::SetCursorPosX(close_x);
            }
            if (ImGui::SmallButton("×##CloseM8Bld")) {
                closeBuildingInspector();
            }
        }

        if (!ready) {
            ImGui::Separator();
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "正在读取建筑 #%d 的详细信息…", "Loading details for building #%d..."),
                               static_cast<int>(inspected_building_id_));
        } else {
            const auto& b = *bptr;
            syncBuildingDraft(b);

            const std::string bname = resolveTermText(b.display_name, b.raw_type_name, i18n, eff_mode);
            const std::string btype_tr = svToStr(i18n.translateTerm(b.raw_type_name, eff_mode));
            const char* stage = b.is_constructed
                ? uiText(en, "已完工", "Built")
                : (b.is_actual ? uiText(en, "施工中", "Building") : uiText(en, "计划中", "Planned"));

            char sub_buf[192];
            if (WorldCoord{b.x, b.y, b.z}.valid()) {
                std::snprintf(sub_buf, sizeof(sub_buf),
                              uiText(en, "类型: %s · 坐标 (%d, %d, Z:%d)", "Type: %s · (%d, %d, Z:%d)"),
                              btype_tr.c_str(),
                              static_cast<int>(b.x), static_cast<int>(b.y), static_cast<int>(b.z));
            } else {
                std::snprintf(sub_buf, sizeof(sub_buf),
                              uiText(en, "类型: %s", "Type: %s"), btype_tr.c_str());
            }

            char size_badge[32];
            std::snprintf(size_badge, sizeof(size_badge), "%d×%d",
                          static_cast<int>(b.width), static_cast<int>(b.height));
            char queue_badge[48]{};

            const ImU32 ring_col = b.marked_for_removal ? palette.col_crisis
                                 : (b.is_suspended      ? palette.col_warning
                                 : (b.is_constructed    ? palette.col_healthy
                                                        : palette.col_info));

            EntityHeroSpec bhero{};
            bhero.title = bname.c_str();
            bhero.subtitle = sub_buf;
            bhero.building = buildingSpriteForRawTypeName(b.raw_type_name, b.display_name);
            bhero.status_ring_col = ring_col;
            bhero.action_area_width = 204.0f * scale;

            int bb = 0;
            bhero.badges[static_cast<size_t>(bb++)] = HeroBadgeSpec{stage, b.is_constructed ? palette.col_healthy : palette.col_info};
            bhero.badges[static_cast<size_t>(bb++)] = HeroBadgeSpec{size_badge, palette.col_brass_rim};
            if (b.marked_for_removal) {
                bhero.badges[static_cast<size_t>(bb++)] = HeroBadgeSpec{uiText(en, "等待拆除", "Removing"), palette.col_crisis};
            } else if (b.is_suspended) {
                bhero.badges[static_cast<size_t>(bb++)] = HeroBadgeSpec{uiText(en, "已挂起", "Suspended"), palette.col_warning};
            } else if (b.is_workshop_or_furnace) {
                std::snprintf(queue_badge, sizeof(queue_badge), uiText(en, "队列 %zu", "Queue %zu"), b.jobs.size());
                bhero.badges[static_cast<size_t>(bb++)] = HeroBadgeSpec{queue_badge, palette.col_info};
            }
            bhero.badge_count = bb;

            const float content_w = ImGui::GetContentRegionAvail().x;
            const EntityHeroLayout hero = drawEntityHeroHeader(bhero, atlas, fonts, palette, scale, content_w);
            const ImVec2 after_hero = ImGui::GetCursorScreenPos();

            // 右侧主次分级操作区：上排 定位 + 挂起/恢复；下排 降级拆除按钮
            {
                const float act_w = std::max(0.0f, hero.action_max.x - hero.action_min.x);
                const float btn_h = 24.0f * scale;
                const float gap_x = 6.0f * scale;
                const float gap_y = 6.0f * scale;
                const float half_w = std::max(60.0f * scale, (act_w - gap_x) * 0.5f);
                const float top_y = hero.action_min.y + std::max(0.0f, (hero.action_max.y - hero.action_min.y - (btn_h * 2.0f + gap_y)) * 0.5f);

                ImGui::SetCursorScreenPos(ImVec2(hero.action_min.x, top_y));
                if (spriteActionButton(uiText(en, "定位##BldFocus", "Focus##BldFocus"),
                                       ItemZoneSpriteId::ActFocus,
                                       uiText(en, "定位", "Focus"),
                                       false, false, atlas, fonts, palette, scale,
                                       ImVec2(half_w, btn_h))) {
                    emitFocus(b.x, b.y, b.z, out_commands);
                }

                const bool can_toggle_suspend = !b.is_constructed || b.marked_for_removal || !b.jobs.empty() || b.is_suspended;
                const char* susp_lbl = b.is_suspended
                    ? uiText(en, "恢复运作", "Resume")
                    : uiText(en, "挂起设施", "Suspend");
                ImGui::SetCursorScreenPos(ImVec2(hero.action_min.x + half_w + gap_x, top_y));
                ImGui::BeginDisabled(!can_toggle_suspend);
                if (spriteActionButton(susp_lbl, ItemZoneSpriteId::ActSuspend, susp_lbl,
                                       b.is_suspended, false, atlas, fonts, palette, scale,
                                       ImVec2(half_w, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetBuildingSuspended;
                    cmd.phase8.building_id = b.building_id;
                    cmd.phase8.enable_flag = !b.is_suspended;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::EndDisabled();
                if (!can_toggle_suspend && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", uiText(en, "当前无排队任务", "No queued jobs"));
                }

                const float bot_y = top_y + btn_h + gap_y;
                ImGui::SetCursorScreenPos(ImVec2(hero.action_min.x, bot_y));
                if (b.marked_for_removal) {
                    const char* rem_lbl = uiText(en, "等待拆除中", "Removing...");
                    ImGui::BeginDisabled(true);
                    spriteActionButton(rem_lbl, ItemZoneSpriteId::ActDeconstruct, rem_lbl,
                                       false, true, atlas, fonts, palette, scale, ImVec2(act_w, btn_h));
                    ImGui::EndDisabled();
                } else {
                    const char* decon_lbl = uiText(en, "拆除设施", "Deconstruct");
                    ImGui::BeginDisabled(!b.can_deconstruct);
                    if (spriteActionButton(decon_lbl, ItemZoneSpriteId::ActDeconstruct, decon_lbl,
                                           false, true, atlas, fonts, palette, scale, ImVec2(act_w, btn_h))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::DeconstructBuilding;
                        cmd.phase8.building_id = b.building_id;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                }
            }
            ImGui::SetCursorScreenPos(after_hero);

            ImGui::Spacing();
            if (ImGui::BeginChild("##M8BldBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
                ImDrawList* bdl = ImGui::GetWindowDrawList();
                const float body_w = ImGui::GetContentRegionAvail().x;
                const float body_max_x = ImGui::GetCursorScreenPos().x + body_w;

                // 1) 车间 / 熔炉分区：3 张古籍账簿分组卡片区
                if (b.is_workshop_or_furnace) {
                    // --------------------------------------------------------
                    // 卡片 A：快速添加配方（Dubs Mint 风格图文条目）
                    // --------------------------------------------------------
                    {
                        char rec_badge[32];
                        std::snprintf(rec_badge, sizeof(rec_badge), uiText(en, "%zu 项", "%zu"), b.available_recipes.size());
                        drawM8SectionBanner(bdl, IconId::Orders,
                                            uiText(en, "快速添加配方", "Quick Add Recipes"),
                                            rec_badge, palette.col_brass_rim,
                                            atlas, fonts, palette, scale, body_w);

                        const float search_w = std::min(260.0f * scale, body_w - 30.0f * scale);
                        ImGui::SetNextItemWidth(search_w);
                        ImGui::InputTextWithHint("##M8RecipeSearch",
                                                 uiText(en, "搜索配方(中/英/拼音)...", "Search recipes..."),
                                                 recipe_search_.data(), recipe_search_.size());
                        if (recipe_search_[0] != '\0') {
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton("×##M8RecipeClear")) {
                                recipe_search_[0] = '\0';
                            }
                        }
                        const std::string_view rq(recipe_search_.data());

                        if (ImGui::BeginChild("##M8RecipeList", ImVec2(0.0f, 146.0f * scale), ImGuiChildFlags_Borders)) {
                            ImDrawList* rdl = ImGui::GetWindowDrawList();
                            const float list_w = ImGui::GetContentRegionAvail().x;
                            const char* add_lbl = uiText(en, "添加任务", "Add Job");
                            const float add_btn_w = std::max(84.0f * scale, ImGui::CalcTextSize(add_lbl).x + 34.0f * scale);
                            const float row_h = 26.0f * scale;
                            const float icon_sz = 20.0f * scale;

                            int shown_recipes = 0;
                            for (const auto& rec : b.available_recipes) {
                                const std::string rname = resolveTermText(rec.display_name, rec.raw_name, i18n, eff_mode);
                                if (!rq.empty() &&
                                    !matchesTextOrPinyin(rname, rq) &&
                                    !matchesTextOrPinyin(rec.display_name, rq) &&
                                    !matchesTextOrPinyin(rec.raw_name, rq) &&
                                    !matchesTextOrPinyin(rec.reaction_code, rq)) {
                                    continue;
                                }
                                ImGui::PushID(rec.recipe_id);
                                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                                const ImVec2 rp1(rp0.x + list_w, rp0.y + row_h);
                                if ((shown_recipes & 1) == 1) {
                                    rdl->AddRectFilled(rp0, rp1, withAlphaCol(palette.surface_container_low, 0.55f), palette.radius_control);
                                }
                                if (ImGui::IsMouseHoveringRect(rp0, rp1)) {
                                    rdl->AddRectFilled(rp0, rp1, withAlphaCol(palette.accent_container, 0.30f), palette.radius_control);
                                }

                                // 左侧 20x20 产物/原料类别图标
                                const ItemZoneSpriteId rec_spr = inferRecipeOrJobSprite(
                                    rname,
                                    rec.reaction_code.empty() ? std::string_view(rec.raw_name) : std::string_view(rec.reaction_code),
                                    b.raw_type_name);
                                const float iy = rp0.y + (row_h - icon_sz) * 0.5f;
                                atlas.drawItemZoneIcon(rdl, rec_spr,
                                                       ImVec2(rp0.x + 4.0f * scale, iy),
                                                       ImVec2(rp0.x + 4.0f * scale + icon_sz, iy + icon_sz),
                                                       IM_COL32_WHITE);

                                // 中部配方名（使用 TextUnformatted 保持回归测试文本日志可检索）
                                const float txt_x = rp0.x + 4.0f * scale + icon_sz + 7.0f * scale;
                                const float btn_x = std::max(txt_x + 40.0f * scale, rp1.x - add_btn_w - 3.0f * scale);
                                ImGui::SetCursorScreenPos(ImVec2(txt_x, rp0.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f));
                                rdl->PushClipRect(ImVec2(txt_x, rp0.y), ImVec2(btn_x - 6.0f * scale, rp1.y), true);
                                ImGui::TextUnformatted(rname.c_str());
                                rdl->PopClipRect();

                                // 右侧紧凑「添加任务」图标按钮
                                ImGui::SetCursorScreenPos(ImVec2(btn_x, rp0.y + (row_h - 22.0f * scale) * 0.5f));
                                if (iconActionButton(add_lbl, IconId::Orders, add_lbl,
                                                     false, palette.col_accent_primary,
                                                     atlas, fonts, palette, scale,
                                                     ImVec2(add_btn_w, 22.0f * scale))) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::AddWorkshopJob;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.recipe_id = rec.recipe_id;
                                    out_commands.push_back(std::move(cmd));
                                }

                                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp1.y + 2.0f * scale));
                                ImGui::Dummy(ImVec2(list_w, 0.0f));
                                ImGui::PopID();
                                ++shown_recipes;
                            }
                            if (shown_recipes == 0) {
                                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "未找到匹配配方", "No matching recipes"));
                            }
                        }
                        ImGui::EndChild();
                    }

                    ImGui::Spacing();

                    // --------------------------------------------------------
                    // 卡片 B：当前任务队列（任务图标 + 工人微头像/待接单胶囊 + 挂起/循环标）
                    // --------------------------------------------------------
                    {
                        char q_badge[32];
                        std::snprintf(q_badge, sizeof(q_badge), uiText(en, "%zu 项", "%zu"), b.jobs.size());
                        drawM8SectionBanner(bdl, IconId::Labor,
                                            uiText(en, "当前任务队列", "Current Job Queue"),
                                            q_badge, b.jobs.empty() ? palette.col_outline_subtle : palette.col_info,
                                            atlas, fonts, palette, scale, body_w);

                        if (b.jobs.empty()) {
                            const ImVec2 ep0 = ImGui::GetCursorScreenPos();
                            const float eh = 30.0f * scale;
                            const ImVec2 ep1(ep0.x + body_w, ep0.y + eh);
                            drawCardSection(bdl, ep0, ep1, palette, scale, false);
                            ImGui::SetCursorScreenPos(ImVec2(ep0.x + 10.0f * scale, ep0.y + (eh - ImGui::GetTextLineHeight()) * 0.5f));
                            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "当前无排队任务", "No queued jobs"));
                            ImGui::SetCursorScreenPos(ImVec2(ep0.x, ep1.y + 3.0f * scale));
                            ImGui::Dummy(ImVec2(body_w, 0.0f));
                        } else if (ImGui::BeginTable("##M8WsJobs", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn(uiText(en, "任务", "Job"), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn(uiText(en, "工人", "Worker"), ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "控制", "Control"), ImGuiTableColumnFlags_WidthFixed, 128.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "排序与取消", "Order / Cancel"), ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
                            ImGui::TableHeadersRow();
                            for (size_t i = 0; i < b.jobs.size(); ++i) {
                                const auto& job = b.jobs[i];
                                ImGui::PushID(job.job_id);
                                ImGui::TableNextRow(ImGuiTableRowFlags_None, 26.0f * scale);

                                // Col 0: 任务图标 + 名称 + 挂起/循环清晰状态标
                                ImGui::TableSetColumnIndex(0);
                                {
                                    const auto& title = job.title.empty() ? job.raw_job_key : job.title;
                                    const std::string resolved_title = resolveTermText(title, title, i18n, eff_mode);
                                    const float ic_sz = 18.0f * scale;
                                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                                    const float iy = ip.y + std::max(0.0f, (ImGui::GetFrameHeight() - ic_sz) * 0.5f);
                                    atlas.drawItemZoneIcon(bdl,
                                                           inferRecipeOrJobSprite(resolved_title, job.raw_job_key, b.raw_type_name),
                                                           ImVec2(ip.x, iy),
                                                           ImVec2(ip.x + ic_sz, iy + ic_sz),
                                                           job.suspended ? IM_COL32(255, 255, 255, 145) : IM_COL32_WHITE);
                                    ImGui::Dummy(ImVec2(ic_sz, ImGui::GetFrameHeight()));
                                    ImGui::SameLine(0.0f, 5.0f * scale);
                                    ImGui::AlignTextToFramePadding();
                                    ImGui::TextUnformatted(resolved_title.c_str());

                                    if (job.repeat) {
                                        ImGui::SameLine(0.0f, 5.0f * scale);
                                        const ImVec2 pp = ImGui::GetCursorScreenPos();
                                        ImVec2 psz{};
                                        drawStatusPill(bdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                                       uiText(en, "循环", "Loop"),
                                                       palette.col_healthy, palette, scale, &psz);
                                        ImGui::Dummy(psz);
                                    }
                                    if (job.suspended) {
                                        ImGui::SameLine(0.0f, 4.0f * scale);
                                        const ImVec2 pp = ImGui::GetCursorScreenPos();
                                        ImVec2 psz{};
                                        drawStatusPill(bdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                                       uiText(en, "挂起", "Paused"),
                                                       palette.col_warning, palette, scale, &psz);
                                        ImGui::Dummy(psz);
                                    }
                                }

                                // Col 1: 工人微头像或「待接单」灰胶囊
                                ImGui::TableSetColumnIndex(1);
                                if (!job.worker_name.empty()) {
                                    const float psz = 18.0f * scale;
                                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                                    const float py = pp.y + std::max(0.0f, (ImGui::GetFrameHeight() - psz) * 0.5f);
                                    atlas.drawPortrait(bdl,
                                                       portraitForUnit("Dwarf", b.raw_type_name, (job.job_id & 1) ? 1 : 0, false, 30),
                                                       ImVec2(pp.x, py),
                                                       ImVec2(pp.x + psz, py + psz),
                                                       IM_COL32_WHITE);
                                    ImGui::Dummy(ImVec2(psz, ImGui::GetFrameHeight()));
                                    ImGui::SameLine(0.0f, 4.0f * scale);
                                    ImGui::AlignTextToFramePadding();
                                    ImGui::TextUnformatted(job.worker_name.c_str());
                                } else {
                                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                                    ImVec2 sz{};
                                    drawStatusPill(bdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                                   uiText(en, "待接单", "Unassigned"),
                                                   palette.col_text_tertiary, palette, scale, &sz);
                                    ImGui::Dummy(sz);
                                }

                                // Col 2: 循环 / 挂起控制
                                ImGui::TableSetColumnIndex(2);
                                bool rep = job.repeat;
                                if (ImGui::Checkbox(uiText(en, "循环", "Repeat"), &rep)) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::SetWorkshopJobRepeat;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.job_id = job.job_id;
                                    cmd.phase8.enable_flag = rep;
                                    out_commands.push_back(std::move(cmd));
                                }
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                bool susp = job.suspended;
                                if (ImGui::Checkbox(uiText(en, "挂起", "Suspend"), &susp)) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::SetWorkshopJobSuspended;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.job_id = job.job_id;
                                    cmd.phase8.enable_flag = susp;
                                    out_commands.push_back(std::move(cmd));
                                }

                                // Col 3: 排序与取消
                                ImGui::TableSetColumnIndex(3);
                                ImGui::BeginDisabled(i == 0);
                                if (ImGui::SmallButton("↑")) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::ReorderWorkshopJob;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.job_id = job.job_id;
                                    cmd.phase8.target_index = std::max<int32_t>(0, job.queue_index - 1);
                                    out_commands.push_back(std::move(cmd));
                                }
                                ImGui::EndDisabled();
                                ImGui::SameLine(0.0f, 2.0f * scale);
                                ImGui::BeginDisabled(i + 1 >= b.jobs.size());
                                if (ImGui::SmallButton("↓")) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::ReorderWorkshopJob;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.job_id = job.job_id;
                                    cmd.phase8.target_index = job.queue_index + 1;
                                    out_commands.push_back(std::move(cmd));
                                }
                                ImGui::EndDisabled();
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                if (ImGui::SmallButton(uiText(en, "取消", "Cancel"))) {
                                    UiCommand cmd{};
                                    cmd.type = CommandType::RemoveWorkshopJob;
                                    cmd.phase8.building_id = b.building_id;
                                    cmd.phase8.job_id = job.job_id;
                                    out_commands.push_back(std::move(cmd));
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndTable();
                        }
                    }

                    ImGui::Spacing();

                    // --------------------------------------------------------
                    // 卡片 C：工人与技能门槛（职业微型肖像白名单卡片）
                    // --------------------------------------------------------
                    {
                        char w_badge[48];
                        if (ws_draft_workers_.empty()) {
                            std::snprintf(w_badge, sizeof(w_badge), uiText(en, "全员可接单", "Any Worker"));
                        } else {
                            std::snprintf(w_badge, sizeof(w_badge), uiText(en, "白名单 %zu 人", "%zu Allowed"),
                                          ws_draft_workers_.size());
                        }
                        drawM8SectionBanner(bdl, IconId::Population,
                                            uiText(en, "工人与技能门槛", "Workers & Skill Restrictions"),
                                            w_badge, ws_draft_workers_.empty() ? palette.col_brass_rim : palette.col_info,
                                            atlas, fonts, palette, scale, body_w);

                        const ImVec2 card_p0 = ImGui::GetCursorScreenPos();
                        const float cpad = 8.0f * scale;
                        const float inner_w = std::max(120.0f * scale, body_w - cpad * 2.0f);
                        const float inner_max_x = card_p0.x + cpad + inner_w;

                        bdl->ChannelsSplit(2);
                        bdl->ChannelsSetCurrent(1);
                        ImGui::SetCursorScreenPos(ImVec2(card_p0.x + cpad, card_p0.y + cpad));
                        ImGui::BeginGroup();

                        const float sl_w = 104.0f * scale;
                        {
                            const char* lbl = uiText(en, "最低技能等级", "Min Skill");
                            ImGui::SetNextItemWidth(sl_w);
                            if (ImGui::SliderInt(lbl, &ws_draft_min_skill_, 0, 15)) {
                                if (!ws_draft_max_unlimited_ && ws_draft_max_skill_ < ws_draft_min_skill_) {
                                    ws_draft_max_skill_ = ws_draft_min_skill_;
                                }
                                bld_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "不限最高技能", "No Max Skill");
                            m8FlowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 10.0f * scale, inner_max_x);
                            if (ImGui::Checkbox(lbl, &ws_draft_max_unlimited_)) {
                                if (!ws_draft_max_unlimited_) {
                                    ws_draft_max_skill_ = std::max(ws_draft_max_skill_, ws_draft_min_skill_);
                                }
                                bld_draft_dirty_ = true;
                            }
                        }
                        if (!ws_draft_max_unlimited_) {
                            const char* lbl = uiText(en, "最高技能等级", "Max Skill");
                            m8FlowSameLineIfFits(sl_w + ImGui::CalcTextSize(lbl).x + 12.0f * scale, 8.0f * scale, inner_max_x);
                            ImGui::SetNextItemWidth(sl_w);
                            if (ImGui::SliderInt(lbl, &ws_draft_max_skill_, 0, 15)) {
                                if (ws_draft_min_skill_ > ws_draft_max_skill_) {
                                    ws_draft_min_skill_ = ws_draft_max_skill_;
                                }
                                bld_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "最大通用工单数", "Max General Orders");
                            ImGui::SetNextItemWidth(sl_w);
                            if (ImGui::InputInt(lbl, &ws_draft_max_orders_, 1, 5)) {
                                ws_draft_max_orders_ = std::clamp(ws_draft_max_orders_, 0, 10);
                                bld_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "拒接通用工单", "Block General Orders");
                            m8FlowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 10.0f * scale, inner_max_x);
                            if (ImGui::Checkbox(lbl, &ws_draft_block_orders_)) {
                                bld_draft_dirty_ = true;
                            }
                        }

                        ImGui::SetNextItemWidth(std::min(220.0f * scale, inner_w));
                        ImGui::InputTextWithHint("##M8WsWorkerSearch",
                                                 uiText(en, "筛选允许工人(中/英/拼音)...", "Filter allowed workers..."),
                                                 ws_worker_search_.data(), ws_worker_search_.size());
                        const std::string_view wq(ws_worker_search_.data());

                        const float wgap = 6.0f * scale;
                        const int wcols = std::max(1, static_cast<int>((inner_w + wgap) / (196.0f * scale + wgap)));
                        const float wcard_w = (inner_w - wgap * static_cast<float>(wcols - 1)) / static_cast<float>(wcols);
                        int widx = 0;
                        for (const auto& c : b.assignable_citizens) {
                            const std::string prof_tr = svToStr(i18n.translateTerm(c.raw_profession, eff_mode));
                            if (!wq.empty() &&
                                !matchesTextOrPinyin(c.display_name, wq) &&
                                !matchesTextOrPinyin(prof_tr, wq)) {
                                continue;
                            }
                            bool allowed = (ws_draft_workers_.find(c.unit_id) != ws_draft_workers_.end());
                            if (widx % wcols != 0) {
                                ImGui::SameLine(0.0f, wgap);
                            }
                            ImGui::PushID(80000 + c.unit_id);
                            const ImVec2 wp0 = ImGui::GetCursorScreenPos();
                            const float wh = ImGui::GetFrameHeight() + 4.0f * scale;
                            const ImVec2 wp1(wp0.x + wcard_w, wp0.y + wh);
                            bdl->AddRectFilled(wp0, wp1,
                                               allowed ? withAlphaCol(palette.healthy_container, 0.62f)
                                                       : withAlphaCol(palette.surface_container_low, 0.72f),
                                               palette.radius_control);
                            bdl->AddRect(wp0, wp1,
                                         allowed ? palette.col_healthy : palette.col_outline_subtle,
                                         palette.radius_control, 0, 1.0f);

                            ImGui::BeginGroup();
                            const float psz = 18.0f * scale;
                            const float px = wp0.x + 4.0f * scale;
                            const float py = wp0.y + (wh - psz) * 0.5f;
                            atlas.drawPortrait(bdl,
                                               portraitForUnit("Dwarf", c.raw_profession, (c.unit_id & 1) ? 1 : 0, false, c.is_adult ? 30 : 5),
                                               ImVec2(px, py),
                                               ImVec2(px + psz, py + psz),
                                               IM_COL32_WHITE);
                            ImGui::SetCursorScreenPos(ImVec2(px + psz + 4.0f * scale, wp0.y + 2.0f * scale));
                            char wlbl[128];
                            std::snprintf(wlbl, sizeof(wlbl), "%s (%s)##WsWkr", c.display_name.c_str(), prof_tr.c_str());
                            if (ImGui::Checkbox(wlbl, &allowed)) {
                                if (allowed) ws_draft_workers_.insert(c.unit_id);
                                else ws_draft_workers_.erase(c.unit_id);
                                bld_draft_dirty_ = true;
                            }
                            ImGui::SetCursorScreenPos(ImVec2(wp0.x, wp1.y));
                            ImGui::Dummy(ImVec2(wcard_w, 0.0f));
                            ImGui::EndGroup();
                            ImGui::PopID();
                            ++widx;
                        }

                        ImGui::Spacing();
                        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                        if (ImGui::SmallButton(uiText(en, "保存车间配置", "Save Profile"))) {
                            const int32_t min_skill = std::clamp(ws_draft_min_skill_, 0, 15);
                            const int32_t max_skill = ws_draft_max_unlimited_
                                ? 3000
                                : std::max(min_skill, std::clamp(ws_draft_max_skill_, 0, 15));
                            UiCommand cmd{};
                            cmd.type = CommandType::SetWorkshopProfile;
                            cmd.phase8.building_id = b.building_id;
                            cmd.phase8.min_skill_level = min_skill;
                            cmd.phase8.max_skill_level = max_skill;
                            cmd.phase8.max_general_orders = std::clamp(ws_draft_max_orders_, 0, 10);
                            cmd.phase8.block_general_orders = ws_draft_block_orders_;
                            cmd.phase8.worker_unit_ids.assign(ws_draft_workers_.begin(), ws_draft_workers_.end());
                            std::sort(cmd.phase8.worker_unit_ids.begin(), cmd.phase8.worker_unit_ids.end());
                            out_commands.push_back(std::move(cmd));
                            bld_draft_dirty_ = false;
                            synced_bld_gen_ = b.generation;
                        }
                        ImGui::PopStyleColor();

                        ImGui::EndGroup();
                        const ImVec2 card_p1(card_p0.x + body_w, ImGui::GetItemRectMax().y + cpad);
                        bdl->ChannelsSetCurrent(0);
                        drawCardSection(bdl, card_p0, card_p1, palette, scale, false);
                        bdl->ChannelsMerge();
                        ImGui::SetCursorScreenPos(ImVec2(card_p0.x, card_p1.y + 4.0f * scale));
                        ImGui::Dummy(ImVec2(body_w, 0.0f));
                    }
                }

                // 2) 农田四季轮作与施肥（四季图标 + 作物/种子图标 + 顶栏肥力可视化进度条）
                if (b.is_farm_plot) {
                    char fert_badge[48];
                    std::snprintf(fert_badge, sizeof(fert_badge),
                                  uiText(en, "肥力 %d / %d", "Fert. %d / %d"),
                                  static_cast<int>(b.current_fertilization),
                                  static_cast<int>(b.max_fertilization));
                    const float fert_frac = (b.max_fertilization > 0)
                        ? std::clamp(static_cast<float>(b.current_fertilization) / static_cast<float>(b.max_fertilization), 0.0f, 1.0f)
                        : 0.0f;
                    const ImU32 fert_col = (fert_frac >= 0.60f) ? palette.col_healthy
                                         : (fert_frac >= 0.25f) ? palette.col_warning
                                                                : palette.col_brass_rim;

                    drawM8SectionBanner(bdl, IconId::CatFarmRoad,
                                        uiText(en, "农田四季作物轮作", "Seasonal Crop Rotation"),
                                        fert_badge, fert_col,
                                        atlas, fonts, palette, scale, body_w);

                    const ImVec2 fcard_p0 = ImGui::GetCursorScreenPos();
                    const float fpad = 8.0f * scale;
                    const float finner_w = std::max(120.0f * scale, body_w - fpad * 2.0f);
                    const float finner_max_x = fcard_p0.x + fpad + finner_w;

                    bdl->ChannelsSplit(2);
                    bdl->ChannelsSetCurrent(1);
                    ImGui::SetCursorScreenPos(ImVec2(fcard_p0.x + fpad, fcard_p0.y + fpad));
                    ImGui::BeginGroup();

                    // 顶栏肥力可视化进度条
                    {
                        ImGui::TextColored(palette.text_secondary,
                                           uiText(en, "土壤肥力: %d / %d", "Soil Fertilization: %d / %d"),
                                           static_cast<int>(b.current_fertilization),
                                           static_cast<int>(b.max_fertilization));
                        const ImVec2 gp = ImGui::GetCursorScreenPos();
                        const float gh = 8.0f * scale;
                        drawProgressGauge(bdl, gp, ImVec2(gp.x + finner_w, gp.y + gh), fert_frac, fert_col, palette, scale);
                        ImGui::Dummy(ImVec2(finner_w, gh + 4.0f * scale));
                    }

                    static constexpr const char* kSeasonsZh[4] = {"春季作物###FarmCrop", "夏季作物###FarmCrop", "秋季作物###FarmCrop", "冬季作物###FarmCrop"};
                    static constexpr const char* kSeasonsEn[4] = {"Spring###FarmCrop", "Summer###FarmCrop", "Autumn###FarmCrop", "Winter###FarmCrop"};
                    static constexpr IconId kSeasonIcons[4] = {
                        IconId::SeasonSpring, IconId::SeasonSummer, IconId::SeasonAutumn, IconId::SeasonWinter
                    };
                    const ImU32 kSeasonCols[4] = {
                        palette.col_healthy,
                        palette.col_warning,
                        palette.col_accent_primary,
                        palette.col_info,
                    };

                    for (int s = 0; s < 4; ++s) {
                        std::string preview = uiText(en, "休耕", "Fallow");
                        bool has_crop = false;
                        int32_t seed_cnt = 0;
                        for (const auto& crop : b.available_crops) {
                            if (crop.plant_id == farm_draft_plants_[static_cast<size_t>(s)]) {
                                const std::string cname = resolveTermText(crop.display_name, crop.raw_name, i18n, eff_mode);
                                preview = cname + uiText(en, " (种子 ", " (Seeds ") + std::to_string(crop.available_seeds) + ")";
                                has_crop = true;
                                seed_cnt = crop.available_seeds;
                                break;
                            }
                        }
                        ImGui::PushID(s);

                        // 四季图标 + 作物/种子图标
                        const float ic_sz = 18.0f * scale;
                        const float row_fh = ImGui::GetFrameHeight();
                        const ImVec2 ip = ImGui::GetCursorScreenPos();
                        const float iy = ip.y + std::max(0.0f, (row_fh - ic_sz) * 0.5f);
                        atlas.drawIcon(bdl, kSeasonIcons[s],
                                       ImVec2(ip.x, iy), ImVec2(ip.x + ic_sz, iy + ic_sz), kSeasonCols[s]);
                        atlas.drawItemZoneIcon(bdl,
                                               has_crop ? ItemZoneSpriteId::ItemPlant : ItemZoneSpriteId::ItemSeeds,
                                               ImVec2(ip.x + ic_sz + 4.0f * scale, iy),
                                               ImVec2(ip.x + ic_sz * 2.0f + 4.0f * scale, iy + ic_sz),
                                               has_crop ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 165));
                        ImGui::Dummy(ImVec2(ic_sz * 2.0f + 4.0f * scale, row_fh));
                        ImGui::SameLine(0.0f, 6.0f * scale);

                        ImGui::SetNextItemWidth(std::min(260.0f * scale, finner_w * 0.56f));
                        if (ImGui::BeginCombo(uiText(en, kSeasonsZh[s], kSeasonsEn[s]), preview.c_str())) {
                            if (ImGui::Selectable(uiText(en, "休耕", "Fallow"), farm_draft_plants_[static_cast<size_t>(s)] == -1)) {
                                farm_draft_plants_[static_cast<size_t>(s)] = -1;
                                bld_draft_dirty_ = true;
                            }
                            for (const auto& crop : b.available_crops) {
                                if (!crop.season_allowed[static_cast<size_t>(s)]) continue;
                                const std::string cname = resolveTermText(crop.display_name, crop.raw_name, i18n, eff_mode);
                                char item_lbl[160];
                                std::snprintf(item_lbl, sizeof(item_lbl),
                                              uiText(en, "%s (种子 %d)##Crop%d", "%s (Seeds %d)##Crop%d"),
                                              cname.c_str(), static_cast<int>(crop.available_seeds), static_cast<int>(crop.plant_id));
                                if (ImGui::Selectable(item_lbl, farm_draft_plants_[static_cast<size_t>(s)] == crop.plant_id)) {
                                    farm_draft_plants_[static_cast<size_t>(s)] = crop.plant_id;
                                    bld_draft_dirty_ = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                        if (has_crop) {
                            char sbadge[32];
                            std::snprintf(sbadge, sizeof(sbadge), uiText(en, "种子 %d", "%d seeds"), static_cast<int>(seed_cnt));
                            m8FlowSameLineIfFits(ImGui::CalcTextSize(sbadge).x + 18.0f * scale, 6.0f * scale, finner_max_x);
                            const ImVec2 sp = ImGui::GetCursorScreenPos();
                            ImVec2 ssz{};
                            drawStatusPill(bdl, ImVec2(sp.x, sp.y + 1.0f * scale),
                                           sbadge, seed_cnt > 0 ? palette.col_healthy : palette.col_crisis,
                                           palette, scale, &ssz);
                            ImGui::Dummy(ssz);
                        }
                        ImGui::PopID();
                    }

                    ImGui::Spacing();
                    if (ImGui::Checkbox(uiText(en, "季节性施肥", "Seasonal Fertilization"), &farm_draft_fertilize_)) {
                        bld_draft_dirty_ = true;
                    }
                    {
                        const char* apply_lbl = uiText(en, "应用农田轮作", "Apply Farm Crops");
                        m8FlowSameLineIfFits(ImGui::CalcTextSize(apply_lbl).x + 16.0f * scale, 10.0f * scale, finner_max_x);
                        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                        if (ImGui::SmallButton(apply_lbl)) {
                            UiCommand cmd{};
                            cmd.type = CommandType::SetFarmPlotConfig;
                            cmd.phase8.building_id = b.building_id;
                            cmd.phase8.season_plant_ids = farm_draft_plants_;
                            cmd.phase8.seasonal_fertilize = farm_draft_fertilize_;
                            out_commands.push_back(std::move(cmd));
                            bld_draft_dirty_ = false;
                            synced_bld_gen_ = b.generation;
                        }
                        ImGui::PopStyleColor();
                    }

                    ImGui::EndGroup();
                    const ImVec2 fcard_p1(fcard_p0.x + body_w, ImGui::GetItemRectMax().y + fpad);
                    bdl->ChannelsSetCurrent(0);
                    drawCardSection(bdl, fcard_p0, fcard_p1, palette, scale, false);
                    bdl->ChannelsMerge();
                    ImGui::SetCursorScreenPos(ImVec2(fcard_p0.x, fcard_p1.y + 4.0f * scale));
                    ImGui::Dummy(ImVec2(body_w, 0.0f));
                }

                // 3) 活动区域 / 房间归属与快捷跳转
                if (b.is_civzone) {
                    drawM8SectionBanner(bdl, IconId::Zone,
                                        uiText(en, "活动区域与房间管理", "Zone & Room Management"),
                                        nullptr, palette.col_brass_rim,
                                        atlas, fonts, palette, scale, body_w);
                    if (ImGui::SmallButton(uiText(en, "在区域抽屉编辑", "Edit in Zones Drawer"))) {
                        if (out_open_zone_drawer_id != nullptr) {
                            *out_open_zone_drawer_id = b.building_id;
                        }
                    }
                    if (b.accepts_owner) {
                        ImGui::Text(uiText(en, "当前归属: %s", "Owner: %s"),
                                    b.owner_unit_id >= 0 && !b.owner_name.empty()
                                        ? b.owner_name.c_str()
                                        : uiText(en, "未指派", "Unassigned"));
                        if (b.owner_unit_id >= 0) {
                            ImGui::SameLine(0.0f, 8.0f * scale);
                            if (ImGui::SmallButton(uiText(en, "解除归属##BldUnown", "Unassign##BldUnown"))) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetRoomOwner;
                                cmd.phase8.building_id = b.building_id;
                                cmd.phase8.unit_id = -1;
                                out_commands.push_back(std::move(cmd));
                            }
                        }
                        ImGui::SetNextItemWidth(std::min(220.0f * scale, body_w));
                        ImGui::InputTextWithHint("##M8RoomOwnerSearch",
                                                 uiText(en, "搜索市民指派归属...", "Search citizens to assign..."),
                                                 room_owner_search_.data(), room_owner_search_.size());
                        const std::string_view roq(room_owner_search_.data());
                        int shown = 0;
                        for (const auto& c : b.assignable_citizens) {
                            const std::string prof_tr = svToStr(i18n.translateTerm(c.raw_profession, eff_mode));
                            if (!roq.empty() && !matchesTextOrPinyin(c.display_name, roq) && !matchesTextOrPinyin(prof_tr, roq)) {
                                continue;
                            }
                            ImGui::PushID(90000 + c.unit_id);
                            char clbl[128];
                            std::snprintf(clbl, sizeof(clbl),
                                          uiText(en, "指派: %s##BldOwn", "Assign: %s##BldOwn"),
                                          c.display_name.c_str());
                            if (shown > 0) {
                                m8FlowSameLineIfFits(ImGui::CalcTextSize(clbl, std::strstr(clbl, "##")).x + 16.0f * scale,
                                                     4.0f * scale, body_max_x);
                            }
                            if (ImGui::SmallButton(clbl)) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetRoomOwner;
                                cmd.phase8.building_id = b.building_id;
                                cmd.phase8.unit_id = c.unit_id;
                                out_commands.push_back(std::move(cmd));
                            }
                            ImGui::PopID();
                            if (++shown >= 12) break;
                        }
                    }
                    ImGui::Spacing();
                }

                // 4) 建筑或农田内物品；农田的 PERM 物品是种子，不是建材。
                {
                    char ci_badge[32];
                    std::snprintf(ci_badge, sizeof(ci_badge), "%zu", b.contained_items.size());
                    drawM8SectionBanner(bdl, IconId::Stocks,
                                        b.is_farm_plot
                                            ? uiText(en, "农田内物品", "Farm Plot Items")
                                            : uiText(en, "建筑结构与内置物品", "Building Materials & Contents"),
                                        ci_badge, palette.col_brass_rim,
                                        atlas, fonts, palette, scale, body_w);
                    if (b.contained_items.empty()) {
                        ImGui::TextColored(palette.text_secondary, "%s",
                                           b.is_farm_plot
                                               ? uiText(en, "农田内暂无物品", "No items in farm plot")
                                               : uiText(en, "无关联结构材料记录", "No recorded materials or contents"));
                    } else {
                        for (const auto& ci : b.contained_items) {
                            const std::string item_tr = svToStr(i18n.translateTerm(ci.display_name, eff_mode));
                            const float ic_sz = 16.0f * scale;
                            const ImVec2 ip = ImGui::GetCursorScreenPos();
                            const ItemZoneSpriteId ispr = b.is_farm_plot
                                ? ItemZoneSpriteId::ItemSeeds
                                : inferRecipeOrJobSprite(item_tr, ci.display_name, b.raw_type_name);
                            atlas.drawItemZoneIcon(bdl, ispr,
                                                   ImVec2(ip.x, ip.y + 1.0f * scale),
                                                   ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                                   IM_COL32_WHITE);
                            ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                            ImGui::SameLine(0.0f, 5.0f * scale);
                            ImGui::Text("[%s] %s",
                                        b.is_farm_plot
                                            ? uiText(en, "农田物品", "Farm Item")
                                            : (ci.is_architecture
                                                   ? uiText(en, "建筑材料", "Material")
                                                   : uiText(en, "内置物品", "Content")),
                                        item_tr.c_str());
                        }
                    }
                }
            }
            ImGui::EndChild();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

bool M8InspectorStocks::renderStocksKitchen(const ImVec2& display_size,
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
    if (!stocks_open_) {
        return false;
    }

    const IconAtlas& atlas = effectiveAtlas(icons);
    const bool en = i18n.isEnglishUi();

    const float pad_x = 12.0f * scale;
    const float pad_y = 6.0f * scale;
    const float win_x = pad_x;
    const float win_y = top_bar_h + pad_y;
    const float win_w = std::max(360.0f, display_size.x - pad_x * 2.0f);
    const float win_h = std::max(220.0f, display_size.y - win_y - std::max(0.0f, bottom_reserve));

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiStocksKitchen", nullptr, kM8WindowFlags)) {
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

        // 顶栏：标题 + 3 个带图标主 Tab（流式换行，预留右上角关闭按钮防越界）
        const ImVec2 hdr_start = ImGui::GetCursorPos();
        const float content_max_x_local = ImGui::GetWindowContentRegionMax().x;
        const float close_w = 24.0f * scale;
        const float row0_max_screen_x = wp.x + content_max_x_local - close_w - 6.0f * scale;
        const float full_max_screen_x = wp.x + content_max_x_local;
        bool on_first_line = true;

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s",
                           uiText(en, "全局库存与厨房石材中心", "Stocks, Kitchen & Stone"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        auto tabBtn = [&](const char* label, M8StocksTab tab, IconId icon) {
            const float est_w = ImGui::CalcTextSize(label).x + 38.0f * scale;
            const float limit_x = on_first_line ? row0_max_screen_x : full_max_screen_x;
            if (ImGui::GetItemRectMax().x + 6.0f * scale + est_w <= limit_x) {
                ImGui::SameLine(0.0f, 6.0f * scale);
            } else {
                on_first_line = false;
            }
            if (filterChip(label, label, stocks_tab_ == tab, palette, scale, icon, &atlas)) {
                stocks_tab_ = tab;
            }
        };
        tabBtn(uiText(en, "全局库存", "Stocks"), M8StocksTab::Stocks, IconId::Stocks);
        tabBtn(uiText(en, "厨房与酿造", "Kitchen"), M8StocksTab::Kitchen, IconId::Food);
        tabBtn(uiText(en, "经济石材", "Stone"), M8StocksTab::EconomicStones, IconId::Dig);

        if (snapshot.stocks_kitchen != nullptr) {
            char sum_buf[96];
            std::snprintf(sum_buf, sizeof(sum_buf),
                          uiText(en, "库存总件数: %d · 分组 %zu", "Total Items: %d · Groups %zu"),
                          static_cast<int>(snapshot.stocks_kitchen->total_stock_items),
                          snapshot.stocks_kitchen->stock_groups.size());
            const float limit_x = on_first_line ? row0_max_screen_x : full_max_screen_x;
            if (ImGui::GetItemRectMax().x + 12.0f * scale + ImGui::CalcTextSize(sum_buf).x <= limit_x) {
                ImGui::SameLine(0.0f, 12.0f * scale);
            } else {
                on_first_line = false;
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", sum_buf);
        }

        const ImVec2 after_hdr = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(std::max(hdr_start.x, content_max_x_local - close_w), hdr_start.y));
        if (ImGui::SmallButton("×##CloseM8Stocks")) {
            stocks_open_ = false;
        }
        ImGui::SetCursorPos(after_hdr);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        ImGui::Separator();

        if (snapshot.stocks_kitchen == nullptr) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "正在采集全局库存、厨房与经济石材快照…",
                                          "Loading stocks, kitchen & stone snapshot..."));
        } else {
            ScopedM8StocksRenderCtx render_ctx(&atlas, &fonts);
            switch (stocks_tab_) {
                case M8StocksTab::Stocks:
                    renderStocksSubTab(scale, *snapshot.stocks_kitchen, config, i18n, palette, out_commands);
                    break;
                case M8StocksTab::Kitchen:
                    renderKitchenSubTab(scale, *snapshot.stocks_kitchen, config, i18n, palette, out_commands);
                    break;
                case M8StocksTab::EconomicStones:
                    renderEconomicStonesSubTab(scale, *snapshot.stocks_kitchen, config, i18n, palette, out_commands);
                    break;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

void M8InspectorStocks::renderStocksSubTab(float scale,
                                           const Phase8StocksKitchenSnapshot& sk,
                                           const ModConfig& config,
                                           const I18nManager& i18n,
                                           const ThemePalette& palette,
                                           std::vector<UiCommand>& out_commands) {
    const IconAtlas& atlas = effectiveAtlas(tl_m8_stocks_icons);
    const FontManager* fonts = tl_m8_stocks_fonts;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const float row_max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;

    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
    ImGui::InputTextWithHint("##M8StockSearch",
                             uiText(en, "搜索物品(中/英/拼音)...", "Search items..."),
                             stock_search_.data(), stock_search_.size());
    if (stock_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M8StockClear")) {
            stock_search_[0] = '\0';
        }
    }

    // 全部 + 13 个带 itemZoneSpriteForStockCategory 图标的分类筛选胶囊（流式自动换行）
    for (size_t i = 0; i < std::size(kStockCatFilters); ++i) {
        const char* vis_lbl = uiText(en, kStockCatFilters[i].label, kStockCatFilters[i].en_label);
        const float est_w = ImGui::CalcTextSize(vis_lbl).x + 36.0f * scale;
        if (i > 0) {
            m8FlowSameLineIfFits(est_w, 4.0f * scale, row_max_x);
        }
        const bool active = (stock_cat_filter_ == kStockCatFilters[i].key);
        char clbl[48];
        std::snprintf(clbl, sizeof(clbl), "%s##StCat%zu", vis_lbl, i);
        bool clicked = false;
        if (kStockCatFilters[i].key[0] == '\0') {
            clicked = filterChip(clbl, vis_lbl, active, palette, scale, IconId::Stocks, &atlas);
        } else {
            clicked = m8SpriteFilterChip(clbl,
                                         itemZoneSpriteForStockCategory(kStockCatFilters[i].key),
                                         vis_lbl, active, atlas, fonts, palette, scale);
        }
        if (clicked) {
            stock_cat_filter_ = kStockCatFilters[i].key;
        }
    }

    const std::string_view q(stock_search_.data());
    filtered_stocks_.clear();
    filtered_stocks_.reserve(sk.stock_groups.size());
    for (const auto& g : sk.stock_groups) {
        if (!stock_cat_filter_.empty() && g.category_key != stock_cat_filter_) {
            continue;
        }
        const std::string disp = resolveTermText(g.display_name, g.raw_name, i18n, eff_mode);
        const char* cat_lbl = stockCategoryLabel(g.category_key, en);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(g.display_name, q) &&
            !matchesTextOrPinyin(g.raw_name, q) &&
            !matchesTextOrPinyin(g.item_type_key, q) &&
            !matchesTextOrPinyin(cat_lbl, q)) {
            continue;
        }
        filtered_stocks_.push_back(&g);
    }

    ImGui::Spacing();
    const ImVec2 table_avail = ImGui::GetContentRegionAvail();
    const float min_table_w = 900.0f * scale;
    const float min_table_h = 180.0f * scale;
    const float table_inner_w = (table_avail.x < min_table_w) ? min_table_w : 0.0f;
    const float table_outer_h = (table_avail.y >= min_table_h) ? 0.0f : min_table_h;
    if (ImGui::BeginTable("##M8StocksTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                          ImVec2(0.0f, table_outer_h),
                          table_inner_w)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "物品译名", "Item"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "类别", "Category"), ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "总数量", "Total"), ImGuiTableColumnFlags_WidthFixed, 74.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "件数", "Stacks"), ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "标记状态", "Flags"), ImGuiTableColumnFlags_WidthFixed, 162.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "批量操作", "Batch Actions"), ImGuiTableColumnFlags_WidthFixed, 320.0f * scale);
        ImGui::TableHeadersRow();

        const float two_line_btn_h = 2.0f * ImGui::GetTextLineHeight() +
                                     ImGui::GetStyle().ItemSpacing.y +
                                     ImGui::GetStyle().CellPadding.y * 2.0f +
                                     2.0f * scale;
        const float row_min_h = std::max(26.0f * scale, two_line_btn_h);

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stocks_.size()));
        while (clipper.Step()) {
            ImDrawList* tdl = ImGui::GetWindowDrawList();
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& g = *filtered_stocks_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, row_min_h);

                // Col 0: 20x20 类别图标 + 译名
                ImGui::TableSetColumnIndex(0);
                {
                    const float ic_sz = 20.0f * scale;
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float iy = ip.y + std::max(0.0f, (22.0f * scale - ic_sz) * 0.5f);
                    atlas.drawItemZoneIcon(tdl,
                                           itemZoneSpriteForStockCategory(g.category_key),
                                           ImVec2(ip.x, iy),
                                           ImVec2(ip.x + ic_sz, iy + ic_sz),
                                           IM_COL32_WHITE);
                    ImGui::Dummy(ImVec2(ic_sz, 22.0f * scale));
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    const std::string item_name = resolveTermText(g.display_name, g.raw_name, i18n, eff_mode);
                    ImGui::TextUnformatted(item_name.c_str());
                    if (ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();
                        ImGui::PushTextWrapPos(480.0f * scale);
                        ImGui::TextUnformatted(item_name.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::EndTooltip();
                    }
                }

                // Col 1: 类别胶囊
                ImGui::TableSetColumnIndex(1);
                {
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(tdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                   stockCategoryLabel(g.category_key, en),
                                   palette.col_brass_rim, palette, scale, &psz);
                    ImGui::Dummy(psz);
                }

                // Col 2: 数量大字胶囊
                ImGui::TableSetColumnIndex(2);
                drawM8QuantityCapsule(tdl, g.stack_total,
                                      g.stack_total > 0 ? palette.col_accent_primary : palette.col_outline_subtle,
                                      fonts, palette, scale);

                // Col 3: 件数
                ImGui::TableSetColumnIndex(3);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%d", static_cast<int>(g.item_count));

                // Col 4: 禁用/倾倒/熔炼三色计数微标
                ImGui::TableSetColumnIndex(4);
                {
                    auto drawFlagBadge = [&](const char* prefix, int32_t cnt, ImU32 active_col) {
                        char fbuf[24];
                        std::snprintf(fbuf, sizeof(fbuf), "%s%d", prefix, static_cast<int>(cnt));
                        const ImVec2 bp = ImGui::GetCursorScreenPos();
                        ImVec2 bsz{};
                        drawStatusPill(tdl, ImVec2(bp.x, bp.y + 1.0f * scale),
                                       fbuf,
                                       cnt > 0 ? active_col : palette.col_outline_subtle,
                                       palette, scale, &bsz);
                        ImGui::Dummy(bsz);
                    };
                    drawFlagBadge(uiText(en, "禁", "F:"), g.forbidden_count, palette.col_crisis);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    drawFlagBadge(uiText(en, "倾", "D:"), g.dump_count, palette.col_warning);
                    ImGui::SameLine(0.0f, 3.0f * scale);
                    drawFlagBadge(uiText(en, "熔", "M:"), g.melt_count, palette.col_info);
                }

                // Col 5: 批量操作（按列宽自动流式折行，防右侧按钮越界不可点）
                ImGui::TableSetColumnIndex(5);
                auto emitBatch = [&](StockBatchAction action) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ApplyStockGroupAction;
                    cmd.phase8.stock_action = action;
                    cmd.phase8.item_type = g.item_type;
                    cmd.phase8.item_subtype = g.item_subtype;
                    cmd.phase8.mat_type = g.mat_type;
                    cmd.phase8.mat_index = g.mat_index;
                    out_commands.push_back(std::move(cmd));
                };

                const float cell_min_x = ImGui::GetCursorScreenPos().x;
                const float cell_max_x = cell_min_x + ImGui::GetContentRegionAvail().x;
                const float btn_pad_x = ImGui::GetStyle().FramePadding.x * 2.0f;
                float line_x = cell_min_x;
                bool first_btn = true;
                auto flowActionButton = [&](const char* label, float gap_x) -> bool {
                    const float btn_w = std::ceil(ImGui::CalcTextSize(label, nullptr, true).x + btn_pad_x);
                    if (!first_btn) {
                        if (line_x + gap_x + btn_w <= cell_max_x) {
                            ImGui::SameLine(0.0f, gap_x);
                            line_x += gap_x + btn_w;
                        } else {
                            line_x = cell_min_x + btn_w;
                        }
                    } else {
                        line_x = cell_min_x + btn_w;
                    }
                    first_btn = false;
                    return ImGui::SmallButton(label);
                };

                if (flowActionButton(uiText(en, "定位", "Focus"), 0.0f)) {
                    emitFocus(g.sample_x, g.sample_y, g.sample_z, out_commands);
                }
                if (flowActionButton(uiText(en, "禁用", "Forbid"), 3.0f * scale)) {
                    emitBatch(StockBatchAction::Forbid);
                }
                if (flowActionButton(uiText(en, "解禁", "Reclaim"), 2.0f * scale)) {
                    emitBatch(StockBatchAction::Reclaim);
                }
                if (flowActionButton(uiText(en, "倾倒", "Dump"), 2.0f * scale)) {
                    emitBatch(StockBatchAction::Dump);
                }
                if (flowActionButton(uiText(en, "取消倾倒", "Undump"), 2.0f * scale)) {
                    emitBatch(StockBatchAction::Undump);
                }
                if (g.can_melt || g.melt_count > 0) {
                    if (flowActionButton(uiText(en, "熔炼", "Melt"), 2.0f * scale)) {
                        emitBatch(StockBatchAction::Melt);
                    }
                    if (flowActionButton(uiText(en, "取消熔炼", "Unmelt"), 2.0f * scale)) {
                        emitBatch(StockBatchAction::Unmelt);
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

void M8InspectorStocks::renderKitchenSubTab(float scale,
                                            const Phase8StocksKitchenSnapshot& sk,
                                            const ModConfig& config,
                                            const I18nManager& i18n,
                                            const ThemePalette& palette,
                                            std::vector<UiCommand>& out_commands) {
    const IconAtlas& atlas = effectiveAtlas(tl_m8_stocks_icons);
    const FontManager* fonts = tl_m8_stocks_fonts;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8KitchenSearch",
                             uiText(en, "搜索食材/作物(中/英/拼音)...", "Search ingredients / crops..."),
                             kitchen_search_.data(), kitchen_search_.size());
    if (kitchen_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M8KitchenClear")) {
            kitchen_search_[0] = '\0';
        }
    }
    const std::string_view q(kitchen_search_.data());

    filtered_kitchen_.clear();
    filtered_kitchen_.reserve(sk.kitchen_items.size());
    int32_t cook_allowed_cnt = 0;
    int32_t brew_allowed_cnt = 0;
    for (const auto& k : sk.kitchen_items) {
        if (k.can_cook && k.allow_cook) ++cook_allowed_cnt;
        if (k.can_brew && k.allow_brew) ++brew_allowed_cnt;
        const std::string disp = resolveTermText(k.display_name, k.raw_name, i18n, eff_mode);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(k.display_name, q) &&
            !matchesTextOrPinyin(k.raw_name, q)) {
            continue;
        }
        filtered_kitchen_.push_back(&k);
    }
    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(palette.text_secondary,
                       uiText(en, "食材 %zu 项 · 可烹饪 %d · 可酿造 %d", "Ingredients: %zu · Cookable %d · Brewable %d"),
                       filtered_kitchen_.size(),
                       static_cast<int>(cook_allowed_cnt),
                       static_cast<int>(brew_allowed_cnt));

    ImGui::Spacing();
    if (ImGui::BeginTable("##M8KitchenTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "食材译名", "Ingredient"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "库存数", "Stock"), ImGuiTableColumnFlags_WidthFixed, 74.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "种子数", "Seeds"), ImGuiTableColumnFlags_WidthFixed, 78.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许烹饪", "Cook"), ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许种子烹饪", "Cook Seeds"), ImGuiTableColumnFlags_WidthFixed, 114.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许酿酒", "Brew"), ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_kitchen_.size()));
        while (clipper.Step()) {
            ImDrawList* tdl = ImGui::GetWindowDrawList();
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& k = *filtered_kitchen_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, 26.0f * scale);

                // Col 0: 智能食材/酒水/植物/肉鱼/奶酪图标 + 译名
                ImGui::TableSetColumnIndex(0);
                {
                    const float ic_sz = 20.0f * scale;
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float iy = ip.y + std::max(0.0f, (22.0f * scale - ic_sz) * 0.5f);
                    atlas.drawItemZoneIcon(tdl,
                                           inferKitchenItemSprite(k),
                                           ImVec2(ip.x, iy),
                                           ImVec2(ip.x + ic_sz, iy + ic_sz),
                                           IM_COL32_WHITE);
                    ImGui::Dummy(ImVec2(ic_sz, 22.0f * scale));
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(resolveTermText(k.display_name, k.raw_name, i18n, eff_mode).c_str());
                }

                // Col 1: 库存数胶囊
                ImGui::TableSetColumnIndex(1);
                drawM8QuantityCapsule(tdl, k.available_amount,
                                      k.available_amount > 0 ? palette.col_healthy : palette.col_outline_subtle,
                                      fonts, palette, scale);

                // Col 2: 种子数（带种子微图标）
                ImGui::TableSetColumnIndex(2);
                if (k.seed_amount > 0 || k.is_plant_seed_group) {
                    const float sic = 14.0f * scale;
                    const ImVec2 sp = ImGui::GetCursorScreenPos();
                    const float sy = sp.y + std::max(0.0f, (22.0f * scale - sic) * 0.5f);
                    atlas.drawItemZoneIcon(tdl, ItemZoneSpriteId::ItemSeeds,
                                           ImVec2(sp.x, sy), ImVec2(sp.x + sic, sy + sic),
                                           k.seed_amount > 0 ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 110));
                    ImGui::Dummy(ImVec2(sic, 22.0f * scale));
                    ImGui::SameLine(0.0f, 4.0f * scale);
                }
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(k.seed_amount > 0 ? palette.text_primary : palette.text_secondary,
                                   "%d", static_cast<int>(k.seed_amount));

                auto emitKitchen = [&](bool toggle_brew, bool toggle_seeds, bool next_val) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetKitchenPermission;
                    cmd.phase8.is_plant_seed_group = k.is_plant_seed_group;
                    cmd.phase8.plant_id = k.plant_id;
                    cmd.phase8.item_type = k.item_type;
                    cmd.phase8.item_subtype = k.item_subtype;
                    cmd.phase8.mat_type = k.mat_type;
                    cmd.phase8.mat_index = k.mat_index;
                    cmd.phase8.kitchen_toggle_brew = toggle_brew;
                    cmd.phase8.kitchen_toggle_seeds = toggle_seeds;
                    cmd.phase8.enable_flag = next_val;
                    out_commands.push_back(std::move(cmd));
                };

                // Col 3: 可烹饪绿松/朱砂状态药丸快捷切换（保持 ##AllowCook 精确 ID 与首行左对齐）
                ImGui::TableSetColumnIndex(3);
                if (m8KitchenPillToggle("##AllowCook", k.allow_cook,
                                        uiText(en, "可烹饪", "Cook"),
                                        uiText(en, "已禁烹", "Blocked"),
                                        k.can_cook, uiText(en, "不可用", "N/A"),
                                        fonts, palette, scale, 80.0f * scale)) {
                    emitKitchen(false, false, !k.allow_cook);
                }

                // Col 4: 种子烹饪状态药丸快捷切换
                ImGui::TableSetColumnIndex(4);
                if (m8KitchenPillToggle("##AllowSeedCook", k.allow_seed_cook,
                                        uiText(en, "可烹种", "Cook Seed"),
                                        uiText(en, "禁烹种", "No Seed"),
                                        k.can_seed_cook, uiText(en, "无种子", "N/A"),
                                        fonts, palette, scale, 92.0f * scale)) {
                    emitKitchen(false, true, !k.allow_seed_cook);
                }

                // Col 5: 可酿造绿松/朱砂状态药丸快捷切换
                ImGui::TableSetColumnIndex(5);
                if (m8KitchenPillToggle("##AllowBrew", k.allow_brew,
                                        uiText(en, "可酿造", "Brew"),
                                        uiText(en, "已禁酿", "No Brew"),
                                        k.can_brew, uiText(en, "不可酿", "N/A"),
                                        fonts, palette, scale, 80.0f * scale)) {
                    emitKitchen(true, false, !k.allow_brew);
                }

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

void M8InspectorStocks::renderEconomicStonesSubTab(float scale,
                                                   const Phase8StocksKitchenSnapshot& sk,
                                                   const ModConfig& config,
                                                   const I18nManager& i18n,
                                                   const ThemePalette& palette,
                                                   std::vector<UiCommand>& out_commands) {
    const IconAtlas& atlas = effectiveAtlas(tl_m8_stocks_icons);
    const FontManager* fonts = tl_m8_stocks_fonts;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8StoneSearch",
                             uiText(en, "搜索石材/矿石(中/英/拼音)...", "Search stone / ore..."),
                             stone_search_.data(), stone_search_.size());
    if (stone_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M8StoneClear")) {
            stone_search_[0] = '\0';
        }
    }
    const std::string_view q(stone_search_.data());

    filtered_stones_.clear();
    filtered_stones_.reserve(sk.economic_stones.size());
    int32_t protected_cnt = 0;
    for (const auto& st : sk.economic_stones) {
        if (st.restricted_as_economic) ++protected_cnt;
        const std::string disp = resolveTermText(st.display_name, st.raw_name, i18n, eff_mode);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(st.display_name, q) &&
            !matchesTextOrPinyin(st.raw_name, q) &&
            !matchesTextOrPinyin(st.raw_id, q)) {
            continue;
        }
        filtered_stones_.push_back(&st);
    }
    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(palette.text_secondary,
                       uiText(en, "经济石材 %zu 种 · 已保护 %d", "Economic Stones: %zu · Protected %d"),
                       filtered_stones_.size(), static_cast<int>(protected_cnt));

    ImGui::Spacing();
    if (ImGui::BeginTable("##M8StonesTable", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "石材译名", "Stone"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "属性标签", "Tags"), ImGuiTableColumnFlags_WidthFixed, 168.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "原石库存", "Boulders"), ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "保护为经济石材", "Economic Stone"), ImGuiTableColumnFlags_WidthFixed, 168.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stones_.size()));
        while (clipper.Step()) {
            ImDrawList* tdl = ImGui::GetWindowDrawList();
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& st = *filtered_stones_[static_cast<size_t>(row)];
                ImGui::PushID(st.mat_index);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, 26.0f * scale);

                // Col 0: ItemOreEconomic（金属矿/助熔剂）或 ItemBoulder 图标 + 石材译名
                ImGui::TableSetColumnIndex(0);
                {
                    const float ic_sz = 20.0f * scale;
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float iy = ip.y + std::max(0.0f, (22.0f * scale - ic_sz) * 0.5f);
                    const ItemZoneSpriteId spr = (st.is_metal_ore || st.is_flux)
                        ? ItemZoneSpriteId::ItemOreEconomic
                        : ItemZoneSpriteId::ItemBoulder;
                    atlas.drawItemZoneIcon(tdl, spr,
                                           ImVec2(ip.x, iy),
                                           ImVec2(ip.x + ic_sz, iy + ic_sz),
                                           IM_COL32_WHITE);
                    ImGui::Dummy(ImVec2(ic_sz, 22.0f * scale));
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(resolveTermText(st.display_name, st.raw_name, i18n, eff_mode).c_str());
                }

                // Col 1: 「金属矿」「助熔剂」彩色微标
                ImGui::TableSetColumnIndex(1);
                {
                    bool drew_any = false;
                    if (st.is_metal_ore) {
                        const ImVec2 pp = ImGui::GetCursorScreenPos();
                        ImVec2 psz{};
                        drawStatusPill(tdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                       uiText(en, "金属矿", "Metal Ore"),
                                       palette.col_warning, palette, scale, &psz);
                        ImGui::Dummy(psz);
                        drew_any = true;
                    }
                    if (st.is_flux) {
                        if (drew_any) ImGui::SameLine(0.0f, 4.0f * scale);
                        const ImVec2 pp = ImGui::GetCursorScreenPos();
                        ImVec2 psz{};
                        drawStatusPill(tdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                       uiText(en, "助熔剂", "Flux"),
                                       palette.col_info, palette, scale, &psz);
                        ImGui::Dummy(psz);
                        drew_any = true;
                    }
                    if (!drew_any) {
                        const ImVec2 pp = ImGui::GetCursorScreenPos();
                        ImVec2 psz{};
                        drawStatusPill(tdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                       uiText(en, "经济石材", "Economic"),
                                       palette.col_text_secondary, palette, scale, &psz);
                        ImGui::Dummy(psz);
                    }
                }

                // Col 2: 原石库存大字胶囊
                ImGui::TableSetColumnIndex(2);
                drawM8QuantityCapsule(tdl, st.available_boulders,
                                      st.available_boulders > 0 ? palette.col_brass_rim : palette.col_outline_subtle,
                                      fonts, palette, scale);

                // Col 3: 保护开关 + 清晰状态药丸（保留 保护##EconChk 精确 ID）
                ImGui::TableSetColumnIndex(3);
                bool restricted = st.restricted_as_economic;
                if (ImGui::Checkbox(uiText(en, "保护##EconChk", "Protect##EconChk"), &restricted)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetEconomicStone;
                    cmd.phase8.mat_index = st.mat_index;
                    cmd.phase8.enable_flag = restricted;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::SameLine(0.0f, 6.0f * scale);
                {
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(tdl, ImVec2(pp.x, pp.y + 1.0f * scale),
                                   st.restricted_as_economic
                                       ? uiText(en, "已保护", "Protected")
                                       : uiText(en, "普通石材", "General"),
                                   st.restricted_as_economic ? palette.col_healthy : palette.col_outline_subtle,
                                   palette, scale, &psz);
                    ImGui::Dummy(psz);
                }

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

} // namespace modern_ui
