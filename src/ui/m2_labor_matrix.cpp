#include "m2_labor_matrix.h"

#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kMatrixWindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing;

constexpr ImGuiTableFlags kMatrixTableFlags =
    ImGuiTableFlags_Borders |
    ImGuiTableFlags_RowBg |
    ImGuiTableFlags_ScrollX |
    ImGuiTableFlags_ScrollY |
    ImGuiTableFlags_SizingFixedFit |
    ImGuiTableFlags_NoHostExtendX;

inline char asciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsCaseInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (haystack.size() < needle.size()) {
        return false;
    }
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needle.size() && asciiLower(haystack[i + j]) == asciiLower(needle[j])) {
            ++j;
        }
        if (j == needle.size()) {
            return true;
        }
    }
    return false;
}

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

ImU32 stressColorU32(uint8_t tier, const ThemePalette& palette) noexcept {
    switch (tier) {
        case 0: return palette.col_healthy;
        case 1: return palette.col_info;
        case 2: return palette.col_warning;
        case 3: return palette.col_crisis;
        default: return palette.col_info;
    }
}

const char* stressLabel(uint8_t tier, bool en) noexcept {
    switch (tier) {
        case 0: return uiText(en, "愉悦振奋", "Elated");
        case 1: return uiText(en, "情绪平稳", "Calm");
        case 2: return uiText(en, "高压紧绷", "Stressed");
        case 3: return uiText(en, "濒临崩溃", "Critical");
        default: return uiText(en, "情绪平稳", "Calm");
    }
}

const char* workDetailModeShort(WorkDetailMode mode, bool en) noexcept {
    switch (mode) {
        case WorkDetailMode::Everybody:    return uiText(en, "全员", "All");
        case WorkDetailMode::Nobody:       return uiText(en, "禁用", "None");
        case WorkDetailMode::OnlySelected: return uiText(en, "仅选", "Sel");
    }
    return uiText(en, "仅选", "Sel");
}

ImVec4 workDetailModeColor(WorkDetailMode mode, const ThemePalette& palette) noexcept {
    switch (mode) {
        case WorkDetailMode::Everybody:    return palette.healthy;
        case WorkDetailMode::Nobody:       return palette.text_secondary;
        case WorkDetailMode::OnlySelected: return palette.accent_primary;
    }
    return palette.accent_primary;
}

WorkDetailMode nextWorkDetailMode(WorkDetailMode cur, bool cannot_be_everybody) noexcept {
    switch (cur) {
        case WorkDetailMode::OnlySelected:
            return cannot_be_everybody ? WorkDetailMode::Nobody : WorkDetailMode::Everybody;
        case WorkDetailMode::Everybody:
            return WorkDetailMode::Nobody;
        case WorkDetailMode::Nobody:
            return WorkDetailMode::OnlySelected;
    }
    return WorkDetailMode::OnlySelected;
}

int32_t maxSkillForWorkDetail(const CitizenLaborRow& row, const WorkDetailSnapshot& wd) noexcept {
    int32_t best = -1;
    for (size_t l = 0; l < kUnitLaborCount; ++l) {
        if (wd.allowed_labors[l]) {
            const int32_t r = static_cast<int32_t>(row.labor_skill_ratings[l]);
            if (r > best) {
                best = r;
            }
        }
    }
    return best;
}

std::string translateWorkDetailLabel(const WorkDetailSnapshot& wd,
                                     const I18nManager& i18n,
                                     GlossaryMode mode) {
    if (wd.is_modern_ui_managed) {
        constexpr std::string_view kChroniclePrefix = "chronicle-ui:";
        constexpr std::string_view kLegacyPrefix = "modern-ui:";
        std::string_view sv(wd.display_name);
        std::string_view inner;
        bool stripped = false;
        if (sv.starts_with(kChroniclePrefix)) {
            inner = sv.substr(kChroniclePrefix.size());
            stripped = true;
        } else if (sv.starts_with(kLegacyPrefix)) {
            inner = sv.substr(kLegacyPrefix.size());
            stripped = true;
        }
        if (stripped) {
            const char* split_prefix = uiText(i18n, "细·", "Exp·");
            if (mode == GlossaryMode::GlossaryLookup) {
                return std::string(split_prefix) + svToStr(i18n.translateTerm(inner, mode));
            }
            return std::string(split_prefix) + svToStr(inner);
        }
    }
    return svToStr(i18n.translateTerm(wd.display_name, mode));
}

std::string translateLaborLabel(const LaborDefInfo& labor,
                                const I18nManager& i18n,
                                GlossaryMode mode) {
    if (mode == GlossaryMode::Original) {
        return !labor.caption.empty() ? labor.caption : labor.key;
    }
    if (!labor.caption.empty()) {
        std::string_view t = i18n.translateTerm(labor.caption, mode);
        if (t != labor.caption) {
            return svToStr(t);
        }
    }
    if (!labor.key.empty()) {
        std::string_view t = i18n.translateTerm(labor.key, mode);
        if (t != labor.key) {
            return svToStr(t);
        }
    }
    return !labor.caption.empty() ? labor.caption : labor.key;
}

struct LaborSpriteSpec {
    BuildingSpriteId building = BuildingSpriteId::Count;
    ItemZoneSpriteId item_zone = ItemZoneSpriteId::Count;
    IconId icon = IconId::Count;

    static constexpr LaborSpriteSpec fromBuilding(BuildingSpriteId id) noexcept {
        return LaborSpriteSpec{id, ItemZoneSpriteId::Count, IconId::Count};
    }
    static constexpr LaborSpriteSpec fromItemZone(ItemZoneSpriteId id) noexcept {
        return LaborSpriteSpec{BuildingSpriteId::Count, id, IconId::Count};
    }
    static constexpr LaborSpriteSpec fromIcon(IconId id) noexcept {
        return LaborSpriteSpec{BuildingSpriteId::Count, ItemZoneSpriteId::Count, id};
    }
};

bool drawLaborSprite(ImDrawList* dl,
                     const IconAtlas* icons,
                     const LaborSpriteSpec& sp,
                     ImVec2 p0,
                     ImVec2 p1,
                     ImU32 icon_tint) {
    if (dl == nullptr || icons == nullptr) {
        return false;
    }
    if (sp.building != BuildingSpriteId::Count) {
        icons->drawBuildingIcon(dl, sp.building, p0, p1, IM_COL32_WHITE);
        return true;
    }
    if (sp.item_zone != ItemZoneSpriteId::Count) {
        icons->drawItemZoneIcon(dl, sp.item_zone, p0, p1, IM_COL32_WHITE);
        return true;
    }
    if (sp.icon != IconId::Count) {
        icons->drawIcon(dl, sp.icon, p0, p1, icon_tint);
        return true;
    }
    return false;
}

IconId stressMoodIcon(uint8_t tier) noexcept {
    switch (tier) {
        case 0: return IconId::MoodHappy;
        case 1: return IconId::MoodNeutral;
        case 2: return IconId::MoodStressed;
        case 3: return IconId::MoodCrisis;
        default: return IconId::MoodNeutral;
    }
}

LaborSpriteSpec resolveToolSprite(int32_t labor_id) noexcept {
    switch (labor_id) {
        case 0:  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigMine);      // MINE
        case 10: return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigChopTrees); // CUTWOOD
        case 44: return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::SlotWeapon);     // HUNT
        default: return LaborSpriteSpec::fromIcon(IconId::Labor);
    }
}

LaborSpriteSpec resolveExpertLaborSprite(const LaborDefInfo& def) noexcept {
    if (def.labor_id == 0)  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigMine);
    if (def.labor_id == 10) return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigChopTrees);
    if (def.labor_id == 44) return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::SlotWeapon);

    const std::string_view k = def.key;
    if (k == "MINE")                                           return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigMine);
    if (k == "CUTWOOD")                                        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigChopTrees);
    if (k == "CARPENTER")                                      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCarpenter);
    if (k == "DETAIL")                                         return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigSmoothStone);
    if (k == "STONE_CARVE" || k == "ENGRAVE")                  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigEngraveStone);
    if (k == "MASON")                                          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMason);
    if (k == "ARCHITECT")                                      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::ConsWall);
    if (k == "ANIMALTRAIN" || k == "ANIMALCARE")               return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsKennels);
    if (k == "DIAGNOSE")                                       return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedDiagnose);
    if (k == "SURGERY" || k == "SUTURING")                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedSuture);
    if (k == "BONE_SETTING")                                   return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedImmobilize);
    if (k == "DRESSING_WOUNDS")                                return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedDressing);
    if (k == "FEED_WATER_CIVILIANS" || k == "RECOVER_WOUNDED") return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedRecovery);
    if (k == "BUTCHER" || k == "TRAPPER" || k == "DISSECT_VERMIN") return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsButcher);
    if (k == "LEATHER")                                        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsLeatherworks);
    if (k == "TANNER")                                         return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsTanner);
    if (k == "BREWER" || k == "BREW")                          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsStill);
    if (k == "ALCHEMIST" || k == "POTASH_MAKING" || k == "LYE_MAKING") return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsAshery);
    if (k == "SOAP_MAKER" || k == "CLEAN")                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemSoap);
    if (k == "WEAVER" || k == "SPINNER")                       return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsLoom);
    if (k == "CLOTHESMAKER")                                   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsClothier);
    if (k == "MILLER")                                         return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsQuern);
    if (k == "PROCESS_PLANT" || k == "PRESSING")               return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsFarmer);
    if (k == "MAKE_CHEESE" || k == "MILK")                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCheeseEgg);
    if (k == "SHEARER" || k == "GELD")                         return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemAnimals);
    if (k == "COOK")                                           return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsKitchen);
    if (k == "PLANT")                                          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FarmPlot);
    if (k == "HERBALIST")                                      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigGatherPlants);
    if (k == "FISH" || k == "CLEAN_FISH" || k == "DISSECT_FISH") return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsFishery);
    if (k == "HUNT")                                           return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::SlotWeapon);
    if (k == "BOWYER")                                         return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsBowyer);
    if (k == "BURN_WOOD")                                      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurWood);
    if (k == "SMELT")                                          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurSmelter);
    if (k == "FORGE_WEAPON" || k == "FORGE_ARMOR" || k == "FORGE_FURNITURE" || k == "METAL_CRAFT")
        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMetalsmith);
    if (k == "CUT_GEM" || k == "ENCRUST_GEM")                  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsJeweler);
    if (k == "WOOD_CRAFT" || k == "STONE_CRAFT" || k == "BONE_CARVE" || k == "STRAND_EXTRACTION")
        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCraftsdwarf);
    if (k == "GLASSMAKER")                                     return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurGlass);
    if (k == "POTTERY" || k == "GLAZING")                      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurKiln);
    if (k == "WAX_WORKING" || k == "BEEKEEPING")               return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurnHive);
    if (k == "PAPERMAKING" || k == "BOOKBINDING")              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurnBookcase);
    if (k == "DYER")                                           return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsDyer);
    if (k == "MECHANIC")                                       return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMechanic);
    if (k == "SIEGECRAFT" || k == "SIEGEOPERATE")              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsSiege);
    if (k == "OPERATE_PUMP")                                   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::MechScrewPump);
    if (k == "PULL_LEVER")                                     return LaborSpriteSpec::fromBuilding(BuildingSpriteId::TrapLever);
    if (k == "HAUL_STONE")                                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBoulder);
    if (k == "HAUL_WOOD")                                      return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemWood);
    if (k == "HAUL_BODY")                                      return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCorpse);
    if (k == "HAUL_FOOD")                                      return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemFoodMeal);
    if (k == "HAUL_REFUSE")                                    return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemRefuse);
    if (k == "HAUL_FURNITURE")                                 return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemFurniture);
    if (k == "HAUL_ANIMALS")                                   return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemAnimals);
    if (k == "HAUL_WATER")                                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemDrinkBarrel);
    if (k == "HAUL_TRADE")                                     return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCoins);
    if (k.starts_with("HAUL_") || k == "STORE_ITEM")           return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer);

    const std::string_view cat = def.category_key;
    if (cat == "Mining")        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigMine);
    if (cat == "Stoneworking")  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMason);
    if (cat == "Woodworking")   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCarpenter);
    if (cat == "Farming")       return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FarmPlot);
    if (cat == "Fishing")       return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsFishery);
    if (cat == "Hunting")       return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::SlotWeapon);
    if (cat == "Healthcare")    return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedRecovery);
    if (cat == "Metalsmithing") return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMetalsmith);
    if (cat == "Crafts")        return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCraftsdwarf);
    if (cat == "Jewelry")       return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsJeweler);
    if (cat == "Engineering")   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMechanic);
    return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer);
}

LaborSpriteSpec resolveWorkDetailSprite(const WorkDetailSnapshot& wd,
                                        const LaborMatrixSnapshot& labor) noexcept {
    auto matchName = [&](std::string_view sv) noexcept -> bool {
        return containsCaseInsensitive(wd.display_name, sv) || containsCaseInsensitive(wd.raw_name, sv);
    };
    if (matchName("miner") || matchName("mine"))              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigMine);
    if (matchName("woodcut") || matchName("chop"))            return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigChopTrees);
    if (matchName("hunter") || matchName("hunt"))             return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::SlotWeapon);
    if (matchName("bowyer"))                                  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsBowyer);
    if (matchName("engrav"))                                  return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigEngraveStone);
    if (matchName("mason") || matchName("stonecut"))          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMason);
    if (matchName("carpenter") || matchName("woodwork"))      return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCarpenter);
    if (matchName("metal") || matchName("smith") || matchName("forge")) return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMetalsmith);
    if (matchName("smelt") || matchName("furnace") || matchName("burn")) return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurSmelter);
    if (matchName("brew") || matchName("still"))              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsStill);
    if (matchName("cook") || matchName("kitchen"))            return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsKitchen);
    if (matchName("plant") || matchName("farm"))              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FarmPlot);
    if (matchName("herbal") || matchName("gather"))           return LaborSpriteSpec::fromBuilding(BuildingSpriteId::DesigGatherPlants);
    if (matchName("fish"))                                    return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsFishery);
    if (matchName("butcher") || matchName("trapper"))         return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsButcher);
    if (matchName("doctor") || matchName("orderl") || matchName("medic") || matchName("health"))
        return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::MedRecovery);
    if (matchName("jewel") || matchName("gem"))               return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsJeweler);
    if (matchName("craft"))                                   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsCraftsdwarf);
    if (matchName("mechan") || matchName("engin"))            return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsMechanic);
    if (matchName("cloth") || matchName("weav"))              return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsClothier);
    if (matchName("leather") || matchName("tanner"))          return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsLeatherworks);
    if (matchName("animal") || matchName("kennel"))           return LaborSpriteSpec::fromBuilding(BuildingSpriteId::WsKennels);
    if (matchName("glass"))                                   return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurGlass);
    if (matchName("potter") || matchName("kiln"))             return LaborSpriteSpec::fromBuilding(BuildingSpriteId::FurKiln);
    if (matchName("haul") || matchName("clean") || matchName("chore"))
        return LaborSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer);

    for (const auto& def : labor.valid_labors) {
        if (def.labor_id >= 0 && static_cast<size_t>(def.labor_id) < kUnitLaborCount &&
            wd.allowed_labors[static_cast<size_t>(def.labor_id)]) {
            return resolveExpertLaborSprite(def);
        }
    }
    return LaborSpriteSpec::fromIcon(IconId::Labor);
}

float calcFilterChipWidth(const char* label, bool has_icon, float scale) {
    const char* text = (label != nullptr) ? label : "";
    const float icon_sz = 13.0f * scale;
    const float gap = (has_icon && text[0] != '\0') ? (5.0f * scale) : 0.0f;
    const float pad_x = 10.0f * scale;
    return pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + ImGui::CalcTextSize(text).x;
}

void flowSameLine(float next_item_w, float spacing) {
    const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float rem = win_right - ImGui::GetItemRectMax().x;
    if (rem >= next_item_w + spacing) {
        ImGui::SameLine(0.0f, spacing);
    }
}

const char* laborToolDesc(int32_t labor_id, bool en) noexcept {
    switch (labor_id) {
        case 0:  return uiText(en, "需要装备矿镐 (Pick)", "Requires a pick");
        case 10: return uiText(en, "需要装备伐木斧 (Battle Axe)", "Requires a battle axe");
        case 44: return uiText(en, "需要装备猎弩与箭矢 (Crossbow)", "Requires a crossbow & bolts");
        default: return uiText(en, "需要专用工具", "Requires dedicated tool");
    }
}

bool isMedicalOccupationLocked(uint8_t mask, int32_t labor_id) noexcept {
    if (labor_id == 18) return (mask & 0x1u) != 0;
    if (labor_id == 19) return (mask & 0x2u) != 0;
    if (labor_id == 20) return (mask & 0x4u) != 0;
    return false;
}

// 技能等级热力图配色：未习得(-1) / 初涉(0..2) / 熟练(3..7) / 大师(8..14) / 传奇(15+)
struct HeatmapStyle {
    ImU32 fill = 0;
    ImU32 border = 0;
    ImU32 text = 0;
    float border_thickness = 1.0f;
};

HeatmapStyle computeHeatmapStyle(int32_t rating,
                                 bool active,
                                 bool muted,
                                 const ThemePalette& palette) noexcept {
    HeatmapStyle st{};
    const float alpha = muted ? 0.45f : (active ? 0.96f : 0.62f);

    if (rating < 0) {
        // 无经验：浅凹卷轴
        st.fill = ImGui::ColorConvertFloat4ToU32(
            active
                ? ImVec4(palette.surface_container_high.x,
                         palette.surface_container_high.y,
                         palette.surface_container_high.z,
                         muted ? 0.48f : 0.94f)
                : ImVec4(palette.surface_dim.x,
                         palette.surface_dim.y,
                         palette.surface_dim.z,
                         muted ? 0.34f : 0.56f));
        st.border = active ? palette.col_outline_strong : palette.col_outline_subtle;
        st.text = active ? palette.col_text_primary : palette.col_text_secondary;
    } else if (rating <= 2) {
        // 初涉/入门：淡橄榄洗色
        st.fill = ImGui::ColorConvertFloat4ToU32(
            active
                ? ImVec4(0.76f, 0.78f, 0.60f, alpha)
                : ImVec4(0.82f, 0.80f, 0.67f, alpha));
        st.border = active ? palette.col_healthy : IM_COL32(126, 128, 86, 185);
        st.text = palette.col_text_primary;
    } else if (rating <= 7) {
        // 熟练：松青洗色
        st.fill = ImGui::ColorConvertFloat4ToU32(
            active
                ? ImVec4(0.64f, 0.76f, 0.69f, alpha)
                : ImVec4(0.74f, 0.80f, 0.73f, alpha));
        st.border = active ? palette.col_healthy : IM_COL32(68, 114, 96, 195);
        st.text = palette.col_text_primary;
    } else if (rating <= 14) {
        // 大师：暖赭黄
        st.fill = ImGui::ColorConvertFloat4ToU32(
            active
                ? ImVec4(0.83f, 0.69f, 0.42f, alpha)
                : ImVec4(0.86f, 0.75f, 0.53f, alpha));
        st.border = active ? palette.col_warning : IM_COL32(158, 108, 44, 205);
        st.text = palette.col_text_primary;
    } else {
        // 传奇 (15+)：鎏金古铜 + 深铁胆墨高对比字
        st.fill = ImGui::ColorConvertFloat4ToU32(
            active
                ? ImVec4(0.79f, 0.61f, 0.27f, std::min(0.98f, alpha + 0.04f))
                : ImVec4(0.83f, 0.69f, 0.39f, alpha));
        st.border = active ? palette.col_accent_primary : IM_COL32(142, 92, 26, 225);
        st.text = palette.col_text_primary;
        st.border_thickness = 1.6f;
    }

    if (muted) {
        st.border = palette.col_outline_subtle;
        st.text = palette.col_text_secondary;
    }
    return st;
}

// 矢量对勾（完全不依赖字体字形覆盖，在所有字体/回退字体下均锐利清晰）
void drawVectorCheckmark(ImDrawList* dl, ImVec2 center, float size, ImU32 color, float thickness) {
    const ImVec2 p0(center.x - size * 0.44f, center.y + size * 0.02f);
    const ImVec2 p1(center.x - size * 0.12f, center.y + size * 0.36f);
    const ImVec2 p2(center.x + size * 0.46f, center.y - size * 0.34f);
    dl->AddLine(p0, p1, color, thickness);
    dl->AddLine(p1, p2, color, thickness);
}

void drawCompactBadge(ImDrawList* dl,
                      ImVec2& cursor,
                      const char* text,
                      ImU32 accent_col,
                      const ThemePalette& palette,
                      float scale) {
    const ImVec2 txt_sz = ImGui::CalcTextSize(text);
    const ImVec2 pad(3.0f * scale, 1.0f * scale);
    const ImVec2 max_p(cursor.x + txt_sz.x + pad.x * 2.0f, cursor.y + txt_sz.y + pad.y * 2.0f);
    const ImVec4 af = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 fill = ImGui::ColorConvertFloat4ToU32(
        ImVec4(af.x * 0.26f + palette.surface_container.x * 0.74f,
               af.y * 0.26f + palette.surface_container.y * 0.74f,
               af.z * 0.26f + palette.surface_container.z * 0.74f,
               0.95f));
    dl->AddRectFilled(cursor, max_p, fill, palette.radius_chip);
    dl->AddRect(cursor, max_p, accent_col, palette.radius_chip, 0, 1.0f);
    dl->AddText(ImVec2(cursor.x + pad.x, cursor.y + pad.y), palette.col_text_primary, text);
    cursor.x = max_p.x + 3.0f * scale;
}

bool matchExpertCategory(std::string_view cat_key, int tab_idx) noexcept {
    switch (tab_idx) {
        case 0: return true; // 全部
        case 1: return cat_key == "Mining" || cat_key == "Stoneworking";
        case 2: return cat_key == "Woodworking";
        case 3: return cat_key == "Farming" || cat_key == "Fishing" || cat_key == "Hunting";
        case 4: return cat_key == "Healthcare";
        case 5: return cat_key == "Metalsmithing";
        case 6: return cat_key == "Crafts" || cat_key == "Jewelry";
        case 7: return cat_key == "Engineering";
        case 8: return cat_key == "Hauling" || cat_key == "Other" || cat_key == "None" || cat_key.empty();
        default: return true;
    }
}

void emitFocusCoordCmd(const WorldCoord& coord, std::vector<UiCommand>& out_commands) {
    if (!coord.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = coord;
    out_commands.push_back(std::move(cmd));
}

} // namespace

void M2LaborMatrix::setOpen(bool open) {
    if (open_ == open) {
        return;
    }
    if (!open && brush_active_) {
        cancelBrush();
    }
    open_ = open;
    if (!open_) {
        open_col_menu_ = false;
    }
}

void M2LaborMatrix::resetSessionState() noexcept {
    cancelBrush();
    clearOptimisticState();
}

void M2LaborMatrix::syncOptimisticGeneration(uint64_t generation) {
    if (optimistic_gen_ != generation) {
        clearOptimisticState();
        optimistic_gen_ = generation;
    }
}

void M2LaborMatrix::clearOptimisticState() noexcept {
    pending_wd_members_.clear();
    pending_expert_labors_.clear();
    pending_wd_modes_.clear();
    pending_only_assigned_.clear();
    has_pending_children_chores_ = false;
}

bool M2LaborMatrix::effectiveWorkDetailMember(const WorkDetailSnapshot& wd, int32_t unit_id) const noexcept {
    const uint64_t key = makeCellKey(wd.index, unit_id);
    if (brush_active_ && !brush_is_expert_ && brush_visited_.find(key) != brush_visited_.end()) {
        return brush_target_val_;
    }
    if (auto it = pending_wd_members_.find(key); it != pending_wd_members_.end()) {
        return it->second;
    }
    return std::binary_search(wd.assigned_unit_ids.begin(), wd.assigned_unit_ids.end(), unit_id);
}

WorkDetailMode M2LaborMatrix::effectiveWorkDetailMode(const WorkDetailSnapshot& wd) const noexcept {
    if (auto it = pending_wd_modes_.find(wd.index); it != pending_wd_modes_.end()) {
        return it->second;
    }
    return wd.mode;
}

bool M2LaborMatrix::effectiveExpertLabor(const CitizenLaborRow& row, int32_t labor_id) const noexcept {
    if (labor_id < 0 || static_cast<size_t>(labor_id) >= kUnitLaborCount) {
        return false;
    }
    const uint64_t key = makeCellKey(labor_id, row.unit_id);
    if (brush_active_ && brush_is_expert_ && brush_visited_.find(key) != brush_visited_.end()) {
        return brush_target_val_;
    }
    if (auto it = pending_expert_labors_.find(key); it != pending_expert_labors_.end()) {
        return it->second;
    }
    return row.active_labors[static_cast<size_t>(labor_id)];
}

bool M2LaborMatrix::effectiveOnlyAssigned(const CitizenLaborRow& row) const noexcept {
    if (auto it = pending_only_assigned_.find(row.unit_id); it != pending_only_assigned_.end()) {
        return it->second;
    }
    return row.only_do_assigned_jobs;
}

bool M2LaborMatrix::effectiveChildrenDoChores(const LaborMatrixSnapshot& labor) const noexcept {
    if (has_pending_children_chores_) {
        return pending_children_chores_;
    }
    return labor.children_do_chores;
}

void M2LaborMatrix::beginBrush(bool is_expert, bool target_val, uint64_t generation) {
    brush_active_ = true;
    brush_is_expert_ = is_expert;
    brush_target_val_ = target_val;
    brush_generation_ = generation;
    brush_visited_.clear();
    brush_touched_.clear();
    brush_wd_raw_names_.clear();
}

void M2LaborMatrix::applyBrushCell(int32_t col_id,
                                   const std::string& wd_raw_name,
                                   int32_t unit_id,
                                   uint64_t generation) {
    const uint64_t key = makeCellKey(col_id, unit_id);
    if (!brush_visited_.insert(key).second) {
        return;
    }
    syncOptimisticGeneration(generation);
    brush_touched_[col_id].push_back(unit_id);
    if (brush_is_expert_) {
        pending_expert_labors_[key] = brush_target_val_;
    } else {
        brush_wd_raw_names_[col_id] = wd_raw_name;
        pending_wd_members_[key] = brush_target_val_;
    }
}

void M2LaborMatrix::commitBrush(std::vector<UiCommand>& out_commands, uint64_t current_generation) {
    if (!brush_active_) {
        return;
    }
    const uint64_t commit_gen = (current_generation != 0) ? current_generation : brush_generation_;
    syncOptimisticGeneration(commit_gen);
    for (auto& [col_id, unit_ids] : brush_touched_) {
        if (unit_ids.empty()) {
            continue;
        }
        for (int32_t uid : unit_ids) {
            const uint64_t key = makeCellKey(col_id, uid);
            if (brush_is_expert_) {
                pending_expert_labors_[key] = brush_target_val_;
            } else {
                pending_wd_members_[key] = brush_target_val_;
            }
        }
        UiCommand cmd{};
        cmd.bool_arg = brush_target_val_;
        cmd.unit_ids = std::move(unit_ids);
        if (brush_is_expert_) {
            cmd.type = CommandType::SetExpertLabor;
            cmd.labor_id = col_id;
        } else {
            cmd.type = CommandType::SetWorkDetailMembership;
            cmd.work_detail_index = col_id;
            if (auto it = brush_wd_raw_names_.find(col_id); it != brush_wd_raw_names_.end()) {
                cmd.work_detail_raw_name = it->second;
            }
        }
        out_commands.push_back(std::move(cmd));
    }
    brush_active_ = false;
    brush_visited_.clear();
    brush_touched_.clear();
    brush_wd_raw_names_.clear();
}

void M2LaborMatrix::cancelBrush() noexcept {
    if (brush_is_expert_) {
        for (uint64_t key : brush_visited_) {
            pending_expert_labors_.erase(key);
        }
    } else {
        for (uint64_t key : brush_visited_) {
            pending_wd_members_.erase(key);
        }
    }
    brush_active_ = false;
    brush_visited_.clear();
    brush_touched_.clear();
    brush_wd_raw_names_.clear();
}

void M2LaborMatrix::emitBatchTopKWorkDetail(const LaborMatrixSnapshot& labor,
                                            const WorkDetailSnapshot& wd,
                                            const std::vector<size_t>& candidate_indices,
                                            size_t top_k,
                                            std::vector<UiCommand>& out_commands) {
    syncOptimisticGeneration(labor.labor_generation);

    std::vector<size_t> ranked = candidate_indices;
    std::sort(ranked.begin(), ranked.end(), [&](size_t a, size_t b) {
        const auto& ca = labor.citizens[a];
        const auto& cb = labor.citizens[b];
        const int32_t ra = maxSkillForWorkDetail(ca, wd);
        const int32_t rb = maxSkillForWorkDetail(cb, wd);
        if (ra != rb) {
            return ra > rb;
        }
        if (ca.display_name != cb.display_name) {
            return ca.display_name < cb.display_name;
        }
        return ca.unit_id < cb.unit_id;
    });

    const size_t pick_n = std::min(top_k, ranked.size());
    std::vector<int32_t> top_ids;
    top_ids.reserve(pick_n);
    std::unordered_set<int32_t> top_set;
    top_set.reserve(pick_n * 2 + 1);
    for (size_t i = 0; i < pick_n; ++i) {
        const int32_t uid = labor.citizens[ranked[i]].unit_id;
        top_ids.push_back(uid);
        top_set.insert(uid);
    }

    // 1. 若当前组模式不是 OnlySelected，先切回 OnlySelected
    if (effectiveWorkDetailMode(wd) != WorkDetailMode::OnlySelected) {
        UiCommand mode_cmd{};
        mode_cmd.type = CommandType::SetWorkDetailMode;
        mode_cmd.work_detail_index = wd.index;
        mode_cmd.work_detail_raw_name = wd.raw_name;
        mode_cmd.work_detail_mode = WorkDetailMode::OnlySelected;
        out_commands.push_back(std::move(mode_cmd));
        pending_wd_modes_[wd.index] = WorkDetailMode::OnlySelected;
    }

    // 2. 启用前 K 名高技能市民
    if (!top_ids.empty()) {
        UiCommand add_cmd{};
        add_cmd.type = CommandType::SetWorkDetailMembership;
        add_cmd.bool_arg = true;
        add_cmd.work_detail_index = wd.index;
        add_cmd.work_detail_raw_name = wd.raw_name;
        add_cmd.unit_ids = top_ids;
        out_commands.push_back(std::move(add_cmd));
        for (int32_t uid : top_ids) {
            pending_wd_members_[makeCellKey(wd.index, uid)] = true;
        }
    }

    // 3. 移除当前已指派但不在前 K 名的市民
    std::vector<int32_t> remove_ids;
    std::unordered_set<int32_t> seen_remove;
    for (int32_t uid : wd.assigned_unit_ids) {
        if (top_set.find(uid) == top_set.end() && seen_remove.insert(uid).second) {
            remove_ids.push_back(uid);
        }
    }
    for (const auto& c : labor.citizens) {
        if (top_set.find(c.unit_id) == top_set.end() &&
            effectiveWorkDetailMember(wd, c.unit_id) &&
            seen_remove.insert(c.unit_id).second) {
            remove_ids.push_back(c.unit_id);
        }
    }
    if (!remove_ids.empty()) {
        UiCommand rem_cmd{};
        rem_cmd.type = CommandType::SetWorkDetailMembership;
        rem_cmd.bool_arg = false;
        rem_cmd.work_detail_index = wd.index;
        rem_cmd.work_detail_raw_name = wd.raw_name;
        rem_cmd.unit_ids = remove_ids;
        out_commands.push_back(std::move(rem_cmd));
        for (int32_t uid : remove_ids) {
            pending_wd_members_[makeCellKey(wd.index, uid)] = false;
        }
    }
}

void M2LaborMatrix::emitBatchTopKExpertLabor(const LaborMatrixSnapshot& labor,
                                             int32_t labor_id,
                                             const std::vector<size_t>& candidate_indices,
                                             size_t top_k,
                                             std::vector<UiCommand>& out_commands) {
    if (labor_id < 0 || static_cast<size_t>(labor_id) >= kUnitLaborCount) {
        return;
    }
    syncOptimisticGeneration(labor.labor_generation);

    std::vector<size_t> ranked;
    ranked.reserve(candidate_indices.size());
    for (size_t idx : candidate_indices) {
        const auto& c = labor.citizens[idx];
        if (isMedicalOccupationLocked(c.medical_occupation_locks, labor_id)) {
            continue;
        }
        ranked.push_back(idx);
    }

    std::sort(ranked.begin(), ranked.end(), [&](size_t a, size_t b) {
        const auto& ca = labor.citizens[a];
        const auto& cb = labor.citizens[b];
        const int32_t ra = static_cast<int32_t>(ca.labor_skill_ratings[static_cast<size_t>(labor_id)]);
        const int32_t rb = static_cast<int32_t>(cb.labor_skill_ratings[static_cast<size_t>(labor_id)]);
        if (ra != rb) {
            return ra > rb;
        }
        if (ca.display_name != cb.display_name) {
            return ca.display_name < cb.display_name;
        }
        return ca.unit_id < cb.unit_id;
    });

    const size_t pick_n = std::min(top_k, ranked.size());
    std::vector<int32_t> top_ids;
    top_ids.reserve(pick_n);
    std::unordered_set<int32_t> top_set;
    top_set.reserve(pick_n * 2 + 1);
    for (size_t i = 0; i < pick_n; ++i) {
        const int32_t uid = labor.citizens[ranked[i]].unit_id;
        top_ids.push_back(uid);
        top_set.insert(uid);
    }

    if (!top_ids.empty()) {
        UiCommand add_cmd{};
        add_cmd.type = CommandType::SetExpertLabor;
        add_cmd.bool_arg = true;
        add_cmd.labor_id = labor_id;
        add_cmd.unit_ids = top_ids;
        out_commands.push_back(std::move(add_cmd));
        for (int32_t uid : top_ids) {
            pending_expert_labors_[makeCellKey(labor_id, uid)] = true;
        }
    }

    std::vector<int32_t> remove_ids;
    for (const auto& c : labor.citizens) {
        if (isMedicalOccupationLocked(c.medical_occupation_locks, labor_id)) {
            continue;
        }
        if (top_set.find(c.unit_id) == top_set.end() && effectiveExpertLabor(c, labor_id)) {
            remove_ids.push_back(c.unit_id);
        }
    }
    if (!remove_ids.empty()) {
        UiCommand rem_cmd{};
        rem_cmd.type = CommandType::SetExpertLabor;
        rem_cmd.bool_arg = false;
        rem_cmd.labor_id = labor_id;
        rem_cmd.unit_ids = remove_ids;
        out_commands.push_back(std::move(rem_cmd));
        for (int32_t uid : remove_ids) {
            pending_expert_labors_[makeCellKey(labor_id, uid)] = false;
        }
    }
}

void M2LaborMatrix::emitBatchSetWorkDetail(const WorkDetailSnapshot& wd,
                                           const LaborMatrixSnapshot& labor,
                                           const std::vector<size_t>& target_indices,
                                           bool enable,
                                           std::vector<UiCommand>& out_commands) {
    if (target_indices.empty()) {
        return;
    }
    syncOptimisticGeneration(labor.labor_generation);

    std::vector<int32_t> ids;
    ids.reserve(target_indices.size());
    for (size_t idx : target_indices) {
        const int32_t uid = labor.citizens[idx].unit_id;
        ids.push_back(uid);
        pending_wd_members_[makeCellKey(wd.index, uid)] = enable;
    }

    UiCommand cmd{};
    cmd.type = CommandType::SetWorkDetailMembership;
    cmd.bool_arg = enable;
    cmd.work_detail_index = wd.index;
    cmd.work_detail_raw_name = wd.raw_name;
    cmd.unit_ids = std::move(ids);
    out_commands.push_back(std::move(cmd));
}

void M2LaborMatrix::emitBatchSetExpertLabor(int32_t labor_id,
                                            const LaborMatrixSnapshot& labor,
                                            const std::vector<size_t>& target_indices,
                                            bool enable,
                                            std::vector<UiCommand>& out_commands) {
    if (target_indices.empty() || labor_id < 0 || static_cast<size_t>(labor_id) >= kUnitLaborCount) {
        return;
    }
    syncOptimisticGeneration(labor.labor_generation);

    std::vector<int32_t> ids;
    ids.reserve(target_indices.size());
    for (size_t idx : target_indices) {
        const auto& c = labor.citizens[idx];
        if (isMedicalOccupationLocked(c.medical_occupation_locks, labor_id)) {
            continue;
        }
        ids.push_back(c.unit_id);
        pending_expert_labors_[makeCellKey(labor_id, c.unit_id)] = enable;
    }
    if (ids.empty()) {
        return;
    }

    UiCommand cmd{};
    cmd.type = CommandType::SetExpertLabor;
    cmd.bool_arg = enable;
    cmd.labor_id = labor_id;
    cmd.unit_ids = std::move(ids);
    out_commands.push_back(std::move(cmd));
}

bool M2LaborMatrix::render(const ImVec2& display_size,
                           float top_bar_h,
                           float bottom_reserve,
                           float scale,
                           const FortressSnapshot& snapshot,
                           const ModConfig& config,
                           const I18nManager& i18n,
                           const FontManager& fonts,
                           const ThemePalette& palette,
                           std::vector<UiCommand>& out_commands,
                           ImVec2* out_win_pos,
                           ImVec2* out_win_size,
                           const IconAtlas* icons) {
    if (!open_) {
        return false;
    }

    // 严格遵守安全边距：顶部紧贴顶栏 +6*scale，底部按 bottom_reserve 避让现代底坞或原版工具栏
    const float margin_x = std::min(14.0f * scale, std::max(0.0f, (display_size.x - 160.0f) * 0.5f));
    const float win_x = margin_x;
    const float win_y = top_bar_h + 6.0f * scale;
    const float win_w = std::max(160.0f, display_size.x - win_x * 2.0f);
    const float bottom_guard = std::max(0.0f, bottom_reserve);
    const float win_h = std::max(80.0f, display_size.y - win_y - bottom_guard);

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiLaborMatrix", nullptr, kMatrixWindowFlags)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_win_pos != nullptr) {
            *out_win_pos = wp;
        }
        if (out_win_size != nullptr) {
            *out_win_size = ws;
        }

        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        const bool en = i18n.isEnglishUi();
        const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
        const auto& labor_ptr = snapshot.labor;

        // 1) 顶部现代标题栏 + 人口摘要 + 儿童家务开关 + 关闭按钮
        const char* close_label = uiText(en, "× 关闭", "× Close");
        const float close_w = ImGui::CalcTextSize(close_label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float hdr_row_y = ImGui::GetCursorPosY();

        if (icons != nullptr) {
            const float title_icon_sz = 20.0f * scale;
            const ImVec2 ip0 = ImGui::GetCursorScreenPos();
            const float icon_y_off = std::max(0.0f, (ImGui::GetFrameHeight() - title_icon_sz) * 0.5f);
            icons->drawIcon(ImGui::GetWindowDrawList(),
                            IconId::Labor,
                            ImVec2(ip0.x, ip0.y + icon_y_off),
                            ImVec2(ip0.x + title_icon_sz, ip0.y + icon_y_off + title_icon_sz),
                            palette.col_text_primary);
            ImGui::Dummy(ImVec2(title_icon_sz, ImGui::GetFrameHeight()));
            ImGui::SameLine(0.0f, 7.0f * scale);
        }

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "矮人职责调度矩阵", "Labor Matrix"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        bool chore_rendered_top = false;
        const float header_right_limit = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - close_w - 10.0f * scale;
        auto renderChildrenChoresCheckbox = [&](const LaborMatrixSnapshot& labor_ref) {
            bool children_chores = effectiveChildrenDoChores(labor_ref);
            ImGui::BeginDisabled(labor_ref.automatic_professions_disabled);
            if (ImGui::Checkbox(uiText(en, "儿童分担家务", "Children Do Chores"), &children_chores)) {
                UiCommand cmd{};
                cmd.type = CommandType::SetChildrenDoChores;
                cmd.bool_arg = children_chores;
                out_commands.push_back(std::move(cmd));
                has_pending_children_chores_ = true;
                pending_children_chores_ = children_chores;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "控制要塞儿童是否参与搬运、清扫与收割等基础家务",
                                               "Allow children to perform hauling, cleaning, and harvesting chores"));
            }
        };

        if (labor_ptr != nullptr) {
            const LaborMatrixSnapshot& labor = *labor_ptr;
            syncOptimisticGeneration(labor.labor_generation);

            if (labor.automatic_professions_disabled && brush_active_) {
                cancelBrush();
            }

            char pop_buf[96];
            std::snprintf(pop_buf,
                          sizeof(pop_buf),
                          uiText(en, "成年劳力 %d · 儿童 %d", "Adults %d · Children %d"),
                          static_cast<int>(labor.assignable_adult_count),
                          static_cast<int>(labor.child_count));
            const float pop_w = ImGui::CalcTextSize(pop_buf).x + (icons != nullptr ? 20.0f * scale : 0.0f);
            if (ImGui::GetItemRectMax().x + 12.0f * scale + pop_w <= header_right_limit) {
                ImGui::SameLine(0.0f, 12.0f * scale);
                if (icons != nullptr) {
                    const float pisz = 14.0f * scale;
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    const float py = pp.y + (ImGui::GetFrameHeight() - pisz) * 0.5f;
                    icons->drawIcon(ImGui::GetWindowDrawList(),
                                    IconId::Population,
                                    ImVec2(pp.x, py),
                                    ImVec2(pp.x + pisz, py + pisz),
                                    palette.col_text_secondary);
                    ImGui::Dummy(ImVec2(pisz, ImGui::GetFrameHeight()));
                    ImGui::SameLine(0.0f, 4.0f * scale);
                }
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%s", pop_buf);
            }

            const char* chore_lbl = uiText(en, "儿童分担家务", "Children Do Chores");
            const float chore_w = ImGui::CalcTextSize(chore_lbl).x + ImGui::GetFrameHeight() + 10.0f * scale;
            if (ImGui::GetItemRectMax().x + 14.0f * scale + chore_w <= header_right_limit) {
                ImGui::SameLine(0.0f, 14.0f * scale);
                renderChildrenChoresCheckbox(labor);
                chore_rendered_top = true;
            }
        }

        // 右上角关闭按钮（严格留在顶行右端）
        const float close_x = ImGui::GetWindowContentRegionMax().x - close_w;
        ImGui::SetCursorPos(ImVec2(std::max(ImGui::GetCursorPosX(), close_x), hdr_row_y));
        if (ImGui::Button(close_label)) {
            setOpen(false);
        }

        if (labor_ptr != nullptr && !chore_rendered_top) {
            renderChildrenChoresCheckbox(*labor_ptr);
        }

        ImGui::Separator();

        // 快照未就绪兜底提示
        if (labor_ptr == nullptr) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "正在同步要塞市民职责快照...", "Syncing citizen labor snapshot..."));
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            return rendered;
        }

        const LaborMatrixSnapshot& labor = *labor_ptr;
        const bool read_only = labor.automatic_professions_disabled;

        // 2) Autolabor / 只读告警横幅（使用 calloutBanner 语义提示条）
        if (labor.automatic_professions_disabled || labor.autolabor_active) {
            const bool is_crisis = labor.automatic_professions_disabled;
            const char* banner_txt = is_crisis
                ? uiText(en,
                         "检测到原版自动职业已停用 (legacy autolabor 接管)，当前处于只读检视模式",
                         "Vanilla work details disabled (legacy autolabor active); matrix is read-only")
                : uiText(en,
                         "检测到 DFHack labormanager (auto: 托管组) 正在运行，手动调整可能被自动重平衡",
                         "DFHack labormanager (auto: groups) detected; manual edits may be rebalanced");

            if (icons != nullptr) {
                calloutBanner("##M2ReadOnlyBanner",
                              is_crisis ? AlertSeverity::Crisis : AlertSeverity::Warning,
                              is_crisis ? IconId::AlertCrisis : IconId::AlertWarning,
                              banner_txt,
                              *icons,
                              fonts,
                              palette,
                              scale);
            } else {
                const ImVec4 accent = is_crisis ? palette.crisis : palette.warning;
                const ImVec4 container = is_crisis ? palette.crisis_container : palette.warning_container;
                const float avail_w = std::max(80.0f, ImGui::GetContentRegionAvail().x);
                const ImVec2 txt_sz = ImGui::CalcTextSize(banner_txt, nullptr, false, avail_w - 16.0f * scale);
                const float bh = txt_sz.y + 10.0f * scale;
                const ImVec2 b0 = ImGui::GetCursorScreenPos();
                const ImVec2 b1(b0.x + avail_w, b0.y + bh);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(b0, b1, ImGui::ColorConvertFloat4ToU32(container), palette.radius_control);
                dl->AddRect(b0, b1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), palette.radius_control, 0, 1.0f);
                dl->AddText(ImGui::GetFont(),
                            ImGui::GetFontSize(),
                            ImVec2(b0.x + 10.0f * scale, b0.y + 5.0f * scale),
                            palette.col_text_primary,
                            banner_txt,
                            nullptr,
                            avail_w - 20.0f * scale);
                ImGui::Dummy(ImVec2(avail_w, bh + 2.0f * scale));
            }
        }

        // 3) 双视图切换 + 搜索框 + 市民状态过滤栏（全流式自动换行，高缩放/窄屏绝不越界）
        size_t modern_ui_group_count = 0;
        std::array<bool, kUnitLaborCount> auto_managed_labors{};
        for (const auto& wd : labor.work_details) {
            if (wd.is_modern_ui_managed) {
                ++modern_ui_group_count;
            }
            if (wd.is_autolabor_managed) {
                for (size_t l = 0; l < kUnitLaborCount; ++l) {
                    if (wd.allowed_labors[l]) {
                        auto_managed_labors[l] = true;
                    }
                }
            }
        }

        auto viewButton = [&](const char* label, ViewMode target, IconId icon, bool first) {
            const float chip_w = calcFilterChipWidth(label, icons != nullptr && icon != IconId::Count, scale);
            if (!first) {
                flowSameLine(chip_w, 5.0f * scale);
            }
            const bool active = (view_mode_ == target);
            if (filterChip(label, label, active, palette, scale, icon, icons)) {
                if (view_mode_ != target) {
                    if (brush_active_) {
                        cancelBrush();
                    }
                    view_mode_ = target;
                    if ((view_mode_ == ViewMode::WorkDetails && sort_kind_ == SortKind::ExpertLaborSkill) ||
                        (view_mode_ == ViewMode::ExpertLabors && sort_kind_ == SortKind::WorkDetailSkill)) {
                        sort_kind_ = SortKind::Name;
                        sort_col_id_ = -1;
                        sort_ascending_ = true;
                    }
                }
            }
        };

        viewButton(uiText(en, "劳动组矩阵", "Work Details"), ViewMode::WorkDetails, IconId::Labor, true);
        viewButton(uiText(en, "82项精细工种", "82 Expert Labors"), ViewMode::ExpertLabors, IconId::Mechanism, false);

        if (view_mode_ == ViewMode::WorkDetails && modern_ui_group_count > 0) {
            char detail_lbl[64];
            std::snprintf(detail_lbl,
                          sizeof(detail_lbl),
                          uiText(en, "显示细分项(%zu)", "Show Split (%zu)"),
                          modern_ui_group_count);
            const float cb_w = ImGui::CalcTextSize(detail_lbl).x + ImGui::GetFrameHeight() + 8.0f * scale;
            flowSameLine(cb_w, 10.0f * scale);
            ImGui::Checkbox(detail_lbl, &show_modern_ui_groups_);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "显示由专家矩阵自动拆分生成的 chronicle-ui: 单工种辅助劳动组",
                                               "Show chronicle-ui: single-labor helper details created by the Expert view"));
            }
        }

        const char* clear_lbl = uiText(en, "清空", "Clear");
        const float clear_btn_w = ImGui::CalcTextSize(clear_lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float search_w = std::clamp(win_w * 0.20f, 130.0f * scale, 220.0f * scale);
        flowSameLine(search_w + clear_btn_w + 4.0f * scale, 10.0f * scale);
        ImGui::SetNextItemWidth(search_w);
        ImGui::InputTextWithHint("##LaborSearchInput",
                                 uiText(en, "搜索姓名 / 职业 / 当前任务...", "Search name / profession / job..."),
                                 search_buf_,
                                 sizeof(search_buf_));
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::Button(clear_lbl)) {
            search_buf_[0] = '\0';
        }

        // 市民状态筛选胶囊按钮（每枚独立流式换行）
        auto filterPill = [&](const char* label, CitizenFilter target, IconId icon, float leading_gap) {
            const float chip_w = calcFilterChipWidth(label, icons != nullptr && icon != IconId::Count, scale);
            flowSameLine(chip_w, leading_gap);
            if (filterChip(label, label, citizen_filter_ == target, palette, scale, icon, icons)) {
                citizen_filter_ = target;
            }
        };

        filterPill(uiText(en, "全部", "All"), CitizenFilter::All, IconId::Population, 10.0f * scale);
        filterPill(uiText(en, "空闲", "Idle"), CitizenFilter::Idle, IconId::Pause, 4.0f * scale);
        filterPill(uiText(en, "仅做指派", "Only Assigned"), CitizenFilter::OnlyAssigned, IconId::Orders, 4.0f * scale);
        filterPill(uiText(en, "军役", "Military"), CitizenFilter::Military, IconId::Military, 4.0f * scale);
        filterPill(uiText(en, "受伤或高压", "Injured / Stressed"), CitizenFilter::WoundedOrStress, IconId::Wounded, 4.0f * scale);

        // 4) 专家视图分类过滤栏（带图标 + 流式换行）
        if (view_mode_ == ViewMode::ExpertLabors) {
            struct CategoryTab {
                ExpertCategory cat;
                const char* zh;
                const char* en;
                IconId icon;
            };
            static constexpr CategoryTab kCategoryTabs[] = {
                {ExpertCategory::All,           "全部",     "All",            IconId::Labor},
                {ExpertCategory::MiningStone,   "采掘石工", "Mining & Stone", IconId::Dig},
                {ExpertCategory::Woodworking,   "伐木木工", "Woodworking",    IconId::Wood},
                {ExpertCategory::FarmingHunt,   "农牧渔猎", "Farming & Hunt", IconId::CatFarmRoad},
                {ExpertCategory::Healthcare,    "医疗照护", "Healthcare",     IconId::Wounded},
                {ExpertCategory::Metalsmithing, "冶金锻造", "Metalsmithing",  IconId::CatFurnace},
                {ExpertCategory::CraftsJewelry, "工艺珠宝", "Crafts & Gems",  IconId::Artifacts},
                {ExpertCategory::Engineering,   "工程器械", "Engineering",    IconId::Mechanism},
                {ExpertCategory::HaulingOther,  "搬运杂务", "Hauling & Other",IconId::Stockpile},
            };

            for (size_t i = 0; i < sizeof(kCategoryTabs) / sizeof(kCategoryTabs[0]); ++i) {
                const auto& tab = kCategoryTabs[i];
                const char* lbl = uiText(en, tab.zh, tab.en);
                if (i > 0) {
                    const float btn_est = calcFilterChipWidth(lbl, icons != nullptr && tab.icon != IconId::Count, scale);
                    flowSameLine(btn_est, 4.0f * scale);
                }
                if (filterChip(lbl, lbl, expert_category_ == tab.cat, palette, scale, tab.icon, icons)) {
                    if (expert_category_ != tab.cat) {
                        if (brush_active_) {
                            cancelBrush();
                        }
                        expert_category_ = tab.cat;
                    }
                }
            }
        }

        // 5) 过滤与排序可见市民行索引
        const std::string_view search_sv(search_buf_);
        filtered_indices_.clear();
        filtered_indices_.reserve(labor.citizens.size());

        for (size_t i = 0; i < labor.citizens.size(); ++i) {
            const CitizenLaborRow& row = labor.citizens[i];
            switch (citizen_filter_) {
                case CitizenFilter::All:
                    break;
                case CitizenFilter::Idle:
                    if (!row.is_idle) {
                        continue;
                    }
                    break;
                case CitizenFilter::OnlyAssigned:
                    if (!effectiveOnlyAssigned(row)) {
                        continue;
                    }
                    break;
                case CitizenFilter::Military:
                    if (!row.in_military) {
                        continue;
                    }
                    break;
                case CitizenFilter::WoundedOrStress:
                    if (!row.injured && row.stress_tier < 2) {
                        continue;
                    }
                    break;
            }

            if (!search_sv.empty()) {
                const std::string_view job_raw = row.current_job.empty()
                    ? std::string_view("No Job")
                    : std::string_view(row.current_job);
                const std::string_view prof_tr = en
                    ? std::string_view(row.raw_profession)
                    : i18n.translateTerm(row.raw_profession, GlossaryMode::GlossaryLookup);
                const std::string_view job_tr = en
                    ? job_raw
                    : i18n.translateTerm(job_raw, GlossaryMode::GlossaryLookup);

                const bool matched =
                    containsCaseInsensitive(row.display_name, search_sv) ||
                    containsCaseInsensitive(row.nickname, search_sv) ||
                    containsCaseInsensitive(row.raw_profession, search_sv) ||
                    containsCaseInsensitive(prof_tr, search_sv) ||
                    containsCaseInsensitive(job_raw, search_sv) ||
                    containsCaseInsensitive(job_tr, search_sv);
                if (!matched) {
                    continue;
                }
            }

            filtered_indices_.push_back(i);
        }

        // 组装当前可见列
        visible_wds_.clear();
        visible_labors_.clear();
        const WorkDetailSnapshot* sort_wd_ptr = nullptr;

        if (view_mode_ == ViewMode::WorkDetails) {
            visible_wds_.reserve(labor.work_details.size());
            for (const auto& wd : labor.work_details) {
                if (wd.is_modern_ui_managed && !show_modern_ui_groups_) {
                    continue;
                }
                visible_wds_.push_back(&wd);
                if (sort_kind_ == SortKind::WorkDetailSkill && wd.index == sort_col_id_) {
                    sort_wd_ptr = &wd;
                }
            }
        } else {
            visible_labors_.reserve(labor.valid_labors.size());
            for (const auto& def : labor.valid_labors) {
                if (def.labor_id < 0 || static_cast<size_t>(def.labor_id) >= kUnitLaborCount) {
                    continue;
                }
                if (std::string_view(def.key).starts_with("UNUSED_")) {
                    continue;
                }
                if (!matchExpertCategory(def.category_key, static_cast<int>(expert_category_))) {
                    continue;
                }
                visible_labors_.push_back(&def);
            }
        }

        // 执行市民排序
        std::sort(filtered_indices_.begin(), filtered_indices_.end(), [&](size_t a, size_t b) {
            const CitizenLaborRow& ca = labor.citizens[a];
            const CitizenLaborRow& cb = labor.citizens[b];
            switch (sort_kind_) {
                case SortKind::Name:
                    if (ca.display_name != cb.display_name) {
                        return sort_ascending_ ? (ca.display_name < cb.display_name)
                                               : (ca.display_name > cb.display_name);
                    }
                    return ca.unit_id < cb.unit_id;

                case SortKind::Stress:
                    if (ca.stress != cb.stress) {
                        return sort_ascending_ ? (ca.stress < cb.stress) : (ca.stress > cb.stress);
                    }
                    if (ca.display_name != cb.display_name) {
                        return ca.display_name < cb.display_name;
                    }
                    return ca.unit_id < cb.unit_id;

                case SortKind::WorkDetailSkill:
                    if (sort_wd_ptr != nullptr) {
                        const int32_t ra = maxSkillForWorkDetail(ca, *sort_wd_ptr);
                        const int32_t rb = maxSkillForWorkDetail(cb, *sort_wd_ptr);
                        if (ra != rb) {
                            return sort_ascending_ ? (ra < rb) : (ra > rb);
                        }
                    }
                    if (ca.display_name != cb.display_name) {
                        return ca.display_name < cb.display_name;
                    }
                    return ca.unit_id < cb.unit_id;

                case SortKind::ExpertLaborSkill:
                    if (sort_col_id_ >= 0 && static_cast<size_t>(sort_col_id_) < kUnitLaborCount) {
                        const int32_t ra = static_cast<int32_t>(ca.labor_skill_ratings[static_cast<size_t>(sort_col_id_)]);
                        const int32_t rb = static_cast<int32_t>(cb.labor_skill_ratings[static_cast<size_t>(sort_col_id_)]);
                        if (ra != rb) {
                            return sort_ascending_ ? (ra < rb) : (ra > rb);
                        }
                    }
                    if (ca.display_name != cb.display_name) {
                        return ca.display_name < cb.display_name;
                    }
                    return ca.unit_id < cb.unit_id;
            }
            return ca.unit_id < cb.unit_id;
        });

        // 统计各动态列当前生效人数
        const size_t dyn_col_count = (view_mode_ == ViewMode::WorkDetails)
            ? visible_wds_.size()
            : visible_labors_.size();
        std::vector<int32_t> col_active_counts(dyn_col_count, 0);
        if (view_mode_ == ViewMode::WorkDetails) {
            for (size_t c = 0; c < visible_wds_.size(); ++c) {
                const WorkDetailSnapshot& wd = *visible_wds_[c];
                const WorkDetailMode mode = effectiveWorkDetailMode(wd);
                if (mode == WorkDetailMode::Nobody) {
                    col_active_counts[c] = 0;
                    continue;
                }
                int32_t cnt = 0;
                for (const auto& citizen : labor.citizens) {
                    const bool is_mem = effectiveWorkDetailMember(wd, citizen.unit_id);
                    if (mode == WorkDetailMode::OnlySelected) {
                        if (is_mem) {
                            ++cnt;
                        }
                    } else {
                        if (!effectiveOnlyAssigned(citizen) || is_mem) {
                            ++cnt;
                        }
                    }
                }
                col_active_counts[c] = cnt;
            }
        } else {
            for (size_t c = 0; c < visible_labors_.size(); ++c) {
                const int32_t lid = visible_labors_[c]->labor_id;
                int32_t cnt = 0;
                for (const auto& citizen : labor.citizens) {
                    if (effectiveExpertLabor(citizen, lid)) {
                        ++cnt;
                    }
                }
                col_active_counts[c] = cnt;
            }
        }

        // 次级状态提示行（筛选计数 + 拖拽涂刷说明）
        ImGui::TextColored(palette.text_secondary,
                           uiText(en,
                                  "显示 %zu / %zu 位市民 · %zu 项职责列 · 左键按住拖拽可涂刷批选 · 右键列头可按技能优选",
                                  "Showing %zu / %zu citizens · %zu columns · Drag to brush · Right-click header for batch"),
                           filtered_indices_.size(),
                           labor.citizens.size(),
                           dyn_col_count);

        // 6) 虚拟化冻结矩阵主表
        const int total_cols = static_cast<int>(2 + dyn_col_count);
        const float avail_y = ImGui::GetContentRegionAvail().y;
        const float table_h = std::max(220.0f * scale, avail_y - 2.0f * scale);
        const float col0_w = (icons != nullptr) ? (220.0f * scale) : (186.0f * scale);
        const float col1_w = 178.0f * scale;
        const float dyn_col_w = (view_mode_ == ViewMode::WorkDetails) ? (90.0f * scale) : (76.0f * scale);
        const float header_h = (view_mode_ == ViewMode::WorkDetails) ? (58.0f * scale) : (46.0f * scale);
        const float row_h = 30.0f * scale;

        const float table_top_y = ImGui::GetCursorScreenPos().y;
        const float win_pad_y = ImGui::GetStyle().WindowPadding.y;
        const float table_vis_h = std::max(
            0.0f,
            std::min(table_top_y + table_h, wp.y + ws.y - win_pad_y) -
                std::max(table_top_y, wp.y + win_pad_y));
        const bool freeze_header = (table_vis_h >= header_h + row_h * 2.0f);
        const float table_avail_w = ImGui::GetContentRegionAvail().x;
        const int freeze_cols = (freeze_header && table_avail_w >= col0_w + col1_w + dyn_col_w * 2.0f) ? 2 : 1;

        char table_id[64];
        std::snprintf(table_id,
                      sizeof(table_id),
                      "##LaborMatrixTbl_%u_%u_%d",
                      static_cast<unsigned>(view_mode_),
                      static_cast<unsigned>(expert_category_),
                      total_cols);

        const bool popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(3.0f * scale, 2.0f * scale));
        if (ImGui::BeginTable(table_id, total_cols, kMatrixTableFlags, ImVec2(0.0f, table_h))) {
            ImGui::TableSetupScrollFreeze(freeze_cols, freeze_header ? 1 : 0);
            ImGui::TableSetupColumn("##ColCitizen", ImGuiTableColumnFlags_WidthFixed, col0_w);
            ImGui::TableSetupColumn("##ColAssign", ImGuiTableColumnFlags_WidthFixed, col1_w);
            for (size_t c = 0; c < dyn_col_count; ++c) {
                char col_tag[32];
                std::snprintf(col_tag, sizeof(col_tag), "##ColDyn%zu", c);
                ImGui::TableSetupColumn(col_tag, ImGuiTableColumnFlags_WidthFixed, dyn_col_w);
            }

            // ---- 冻结表头行 ----
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, header_h);

            // Col 0 表头：市民（按名排序） / 压力（按压力排序）
            if (ImGui::TableSetColumnIndex(0)) {
                ImGui::AlignTextToFramePadding();
                char name_lbl[32];
                std::snprintf(name_lbl,
                              sizeof(name_lbl),
                              uiText(en, "市民%s", "Citizen%s"),
                              (sort_kind_ == SortKind::Name) ? (sort_ascending_ ? " ▲" : " ▼") : "");
                if (ImGui::SmallButton(name_lbl)) {
                    if (sort_kind_ == SortKind::Name) {
                        sort_ascending_ = !sort_ascending_;
                    } else {
                        sort_kind_ = SortKind::Name;
                        sort_col_id_ = -1;
                        sort_ascending_ = true;
                    }
                }
                ImGui::SameLine(0.0f, 6.0f * scale);
                char stress_lbl[32];
                std::snprintf(stress_lbl,
                              sizeof(stress_lbl),
                              uiText(en, "压力%s", "Stress%s"),
                              (sort_kind_ == SortKind::Stress) ? (sort_ascending_ ? " ▲" : " ▼") : "");
                if (ImGui::SmallButton(stress_lbl)) {
                    if (sort_kind_ == SortKind::Stress) {
                        sort_ascending_ = !sort_ascending_;
                    } else {
                        sort_kind_ = SortKind::Stress;
                        sort_col_id_ = -1;
                        sort_ascending_ = false;
                    }
                }
            }

            // Col 1 表头
            if (ImGui::TableSetColumnIndex(1)) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "指派策略 / 当前任务", "Assignment / Current Job"));
            }

            // 动态列表头
            for (size_t c = 0; c < dyn_col_count; ++c) {
                if (!ImGui::TableSetColumnIndex(static_cast<int>(2 + c))) {
                    continue;
                }
                ImGui::PushID(static_cast<int>(10000 + c));

                if (view_mode_ == ViewMode::WorkDetails) {
                    const WorkDetailSnapshot& wd = *visible_wds_[c];
                    const std::string title = translateWorkDetailLabel(wd, i18n, eff_mode);
                    const WorkDetailMode eff_wd_mode = effectiveWorkDetailMode(wd);
                    const bool is_sorted = (sort_kind_ == SortKind::WorkDetailSkill && sort_col_id_ == wd.index);

                    char hdr_line[128];
                    std::snprintf(hdr_line,
                                  sizeof(hdr_line),
                                  "%s(%d)%s",
                                  title.c_str(),
                                  static_cast<int>(col_active_counts[c]),
                                  is_sorted ? (sort_ascending_ ? "▲" : "▼") : "");

                    const float avail_w = std::max(10.0f, ImGui::GetContentRegionAvail().x);
                    const float title_h = std::max(ImGui::GetTextLineHeight() + 6.0f * scale, 22.0f * scale);
                    const ImVec2 tp = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("##WdHdrSort", ImVec2(avail_w, title_h));
                    const bool hdr_hovered = ImGui::IsItemHovered();
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                        if (is_sorted) {
                            sort_ascending_ = !sort_ascending_;
                        } else {
                            sort_kind_ = SortKind::WorkDetailSkill;
                            sort_col_id_ = wd.index;
                            sort_ascending_ = false;
                        }
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                        open_col_menu_ = true;
                        col_menu_is_expert_ = false;
                        col_menu_target_id_ = wd.index;
                    }

                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    if (hdr_hovered || is_sorted) {
                        dl->AddRectFilled(tp,
                                          ImVec2(tp.x + avail_w, tp.y + title_h),
                                          ImGui::ColorConvertFloat4ToU32(is_sorted ? palette.accent_container : palette.surface_container_high),
                                          4.0f * scale);
                    }
                    dl->PushClipRect(tp, ImVec2(tp.x + avail_w, tp.y + title_h), true);
                    float text_off_x = 2.0f * scale;
                    if (icons != nullptr) {
                        const float isz = 16.0f * scale;
                        const float iy = tp.y + (title_h - isz) * 0.5f;
                        const LaborSpriteSpec sp = resolveWorkDetailSprite(wd, labor);
                        if (drawLaborSprite(dl,
                                            icons,
                                            sp,
                                            ImVec2(tp.x + 2.0f * scale, iy),
                                            ImVec2(tp.x + 2.0f * scale + isz, iy + isz),
                                            is_sorted ? palette.col_on_accent_container : palette.col_text_primary)) {
                            text_off_x = isz + 5.0f * scale;
                        }
                    }
                    const float ty = tp.y + (title_h - ImGui::GetTextLineHeight()) * 0.5f;
                    dl->AddText(ImVec2(tp.x + text_off_x, ty),
                                is_sorted ? palette.col_on_accent_container : palette.col_text_primary,
                                hdr_line);
                    dl->PopClipRect();

                    if (hdr_hovered) {
                        ImGui::BeginTooltip();
                        ImGui::TextColored(palette.accent_primary, "%s", title.c_str());
                        if (title != wd.display_name) {
                            ImGui::TextColored(palette.text_secondary,
                                               uiText(en, "原名: %s", "Raw: %s"),
                                               wd.display_name.c_str());
                        }
                        ImGui::Text(uiText(en,
                                           "模式: %s · 生效人数: %d · 名单勾选: %zu",
                                           "Mode: %s · Active: %d · Selected: %zu"),
                                    workDetailModeShort(eff_wd_mode, en),
                                    static_cast<int>(col_active_counts[c]),
                                    wd.assigned_unit_ids.size());
                        if (wd.is_autolabor_managed) {
                            ImGui::TextColored(palette.warning, "%s", uiText(en, "DFHack auto: 托管组（只读）", "DFHack auto: managed group (read-only)"));
                        }
                        if (wd.cannot_be_everybody) {
                            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "此组禁止设为[全员]", "This group cannot be set to [All]"));
                        }
                        ImGui::Separator();
                        ImGui::TextDisabled("%s", uiText(en, "左键按技能排序 · 右键打开批量操作", "Left-click: sort by skill · Right-click: batch menu"));
                        ImGui::EndTooltip();
                    }

                    // 组模式切换胶囊按钮：[全员] / [仅选] / [禁用]
                    const ImVec4 mode_col = workDetailModeColor(eff_wd_mode, palette);
                    ImGui::BeginDisabled(read_only || wd.is_autolabor_managed);
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * scale, 1.5f * scale));
                    ImGui::PushStyleColor(ImGuiCol_Button,
                                          ImVec4(mode_col.x * 0.22f + palette.surface_container.x * 0.78f,
                                                 mode_col.y * 0.22f + palette.surface_container.y * 0.78f,
                                                 mode_col.z * 0.22f + palette.surface_container.z * 0.78f,
                                                 0.95f));
                    ImGui::PushStyleColor(ImGuiCol_Border, mode_col);
                    if (ImGui::Button(workDetailModeShort(eff_wd_mode, en), ImVec2(avail_w, 0.0f))) {
                        const WorkDetailMode next_mode = nextWorkDetailMode(eff_wd_mode, wd.cannot_be_everybody);
                        syncOptimisticGeneration(labor.labor_generation);
                        pending_wd_modes_[wd.index] = next_mode;
                        UiCommand cmd{};
                        cmd.type = CommandType::SetWorkDetailMode;
                        cmd.work_detail_index = wd.index;
                        cmd.work_detail_raw_name = wd.raw_name;
                        cmd.work_detail_mode = next_mode;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::PopStyleVar();
                    ImGui::EndDisabled();

                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                        open_col_menu_ = true;
                        col_menu_is_expert_ = false;
                        col_menu_target_id_ = wd.index;
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip(uiText(en,
                                                 "点击切换劳动组执行模式 (仅选 -> %s禁用)",
                                                 "Click to cycle mode (Sel -> %sNone)"),
                                          wd.cannot_be_everybody ? "" : uiText(en, "全员 -> ", "All -> "));
                    }
                } else {
                    const LaborDefInfo& def = *visible_labors_[c];
                    const std::string title = translateLaborLabel(def, i18n, eff_mode);
                    const bool is_sorted = (sort_kind_ == SortKind::ExpertLaborSkill && sort_col_id_ == def.labor_id);

                    const float avail_w = std::max(10.0f, ImGui::GetContentRegionAvail().x);
                    const float btn_h = std::max(24.0f * scale, header_h - 6.0f * scale);
                    const ImVec2 tp = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("##ExHdrSort", ImVec2(avail_w, btn_h));
                    const bool hdr_hovered = ImGui::IsItemHovered();
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                        if (is_sorted) {
                            sort_ascending_ = !sort_ascending_;
                        } else {
                            sort_kind_ = SortKind::ExpertLaborSkill;
                            sort_col_id_ = def.labor_id;
                            sort_ascending_ = false;
                        }
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                        open_col_menu_ = true;
                        col_menu_is_expert_ = true;
                        col_menu_target_id_ = def.labor_id;
                    }

                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    if (hdr_hovered || is_sorted) {
                        dl->AddRectFilled(tp,
                                          ImVec2(tp.x + avail_w, tp.y + btn_h),
                                          ImGui::ColorConvertFloat4ToU32(is_sorted ? palette.accent_container : palette.surface_container_high),
                                          4.0f * scale);
                    }
                    dl->PushClipRect(tp, ImVec2(tp.x + avail_w, tp.y + btn_h), true);
                    const float line_h = ImGui::GetTextLineHeight();
                    float label_x = tp.x + 2.0f * scale;
                    if (icons != nullptr) {
                        const float isz = 15.0f * scale;
                        const float iy = tp.y + 2.0f * scale;
                        const LaborSpriteSpec sp = resolveExpertLaborSprite(def);
                        if (drawLaborSprite(dl,
                                            icons,
                                            sp,
                                            ImVec2(tp.x + 2.0f * scale, iy),
                                            ImVec2(tp.x + 2.0f * scale + isz, iy + isz),
                                            is_sorted ? palette.col_on_accent_container : palette.col_text_primary)) {
                            label_x = tp.x + isz + 4.5f * scale;
                        }
                    }
                    dl->AddText(ImVec2(label_x, tp.y + 2.0f * scale),
                                is_sorted ? palette.col_on_accent_container : palette.col_text_primary,
                                title.c_str());

                    char cnt_line[32];
                    std::snprintf(cnt_line,
                                  sizeof(cnt_line),
                                  uiText(en, "%d人%s", "%d%s"),
                                  static_cast<int>(col_active_counts[c]),
                                  is_sorted ? (sort_ascending_ ? " ▲" : " ▼") : "");
                    const float row2_y = tp.y + std::max(line_h + 3.0f * scale, 19.0f * scale);
                    ImFont* cap_font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
                    dl->AddText(cap_font,
                                cap_font->FontSize,
                                ImVec2(tp.x + 2.0f * scale, row2_y),
                                palette.col_text_secondary,
                                cnt_line);
                    if (def.requires_tool && icons != nullptr) {
                        const float tsz = 12.0f * scale;
                        const float tx = tp.x + avail_w - tsz - 2.0f * scale;
                        drawLaborSprite(dl,
                                        icons,
                                        resolveToolSprite(def.labor_id),
                                        ImVec2(tx, row2_y),
                                        ImVec2(tx + tsz, row2_y + tsz),
                                        palette.col_accent_primary);
                    }
                    dl->PopClipRect();

                    if (hdr_hovered) {
                        const std::string cat_tr = svToStr(i18n.translateTerm(def.category_key, eff_mode));
                        ImGui::BeginTooltip();
                        ImGui::TextColored(palette.accent_primary, "%s", title.c_str());
                        ImGui::TextColored(palette.text_secondary,
                                           uiText(en, "英文: %s (%s)", "Raw: %s (%s)"),
                                           def.caption.c_str(),
                                           def.key.c_str());
                        ImGui::Text(uiText(en, "分类: %s · 启用人数: %d", "Category: %s · Enabled: %d"),
                                    cat_tr.c_str(), static_cast<int>(col_active_counts[c]));
                        if (def.skill_id >= 0 && !def.skill_key.empty()) {
                            const std::string sk_tr = svToStr(i18n.translateTerm(def.skill_key, eff_mode));
                            ImGui::Text(uiText(en, "关联技能: %s", "Skill: %s"), sk_tr.c_str());
                        } else {
                            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "关联技能: 无", "Skill: None"));
                        }
                        if (def.requires_tool) {
                            ImGui::TextColored(palette.warning, "%s", laborToolDesc(def.labor_id, en));
                        }
                        if (auto_managed_labors[static_cast<size_t>(def.labor_id)]) {
                            ImGui::TextColored(palette.warning, "%s", uiText(en, "DFHack auto: 托管组已接管该工种（只读）", "DFHack auto: managed group owns this labor (read-only)"));
                        }
                        ImGui::Separator();
                        ImGui::TextDisabled("%s", uiText(en, "左键按技能排序 · 右键打开批量操作", "Left-click: sort by skill · Right-click: batch menu"));
                        ImGui::EndTooltip();
                    }
                }

                ImGui::PopID();
            }

            // ---- 虚拟化市民数据行（ImGuiListClipper） ----
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered_indices_.size()), row_h);
            while (clipper.Step()) {
                for (int row_pos = clipper.DisplayStart; row_pos < clipper.DisplayEnd; ++row_pos) {
                    const size_t citizen_idx = filtered_indices_[static_cast<size_t>(row_pos)];
                    const CitizenLaborRow& row = labor.citizens[citizen_idx];
                    const bool eff_only_assigned = effectiveOnlyAssigned(row);

                    ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);
                    ImGui::PushID(row.unit_id);

                    // 冻结列 0：压力色条 + 22x22 职业微肖像 + 主次排版姓名/职业 + 情绪/伤病/军役微图标 + [定焦]
                    if (ImGui::TableSetColumnIndex(0)) {
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        const float avail_w = std::max(20.0f, ImGui::GetContentRegionAvail().x);
                        ImDrawList* dl = ImGui::GetWindowDrawList();

                        // 左侧迷你压力色条
                        const float bar_w = 3.5f * scale;
                        const ImU32 st_col = stressColorU32(row.stress_tier, palette);
                        dl->AddRectFilled(ImVec2(p0.x, p0.y + 2.0f * scale),
                                          ImVec2(p0.x + bar_w, p0.y + row_h - 6.0f * scale),
                                          st_col,
                                          2.0f * scale);

                        float text_x = p0.x + bar_w + 5.0f * scale;
                        if (icons != nullptr) {
                            const float portrait_sz = 22.0f * scale;
                            const float px0 = p0.x + bar_w + 4.0f * scale;
                            const float py0 = p0.y + std::max(0.0f, (row_h - 4.0f * scale - portrait_sz) * 0.5f);
                            const ImVec2 pf0(px0, py0);
                            const ImVec2 pf1(px0 + portrait_sz, py0 + portrait_sz);
                            dl->AddRectFilled(pf0, pf1, palette.col_surface, 2.0f * scale);
                            const PortraitSpriteId pid = portraitForUnit("", row.raw_profession, -1, false, 30);
                            icons->drawPortrait(dl,
                                                pid,
                                                ImVec2(pf0.x + 1.0f, pf0.y + 1.0f),
                                                ImVec2(pf1.x - 1.0f, pf1.y - 1.0f),
                                                IM_COL32_WHITE);
                            dl->AddRect(pf0, pf1, palette.col_brass_rim, 2.0f * scale, 0, 1.0f);
                            text_x = pf1.x + 5.0f * scale;
                        }

                        const float focus_btn_w = row.pos.valid() ? (36.0f * scale) : 0.0f;
                        const float text_max_x = p0.x + avail_w - focus_btn_w - (row.pos.valid() ? 3.0f * scale : 0.0f);

                        // 第一行：粗体质感姓名 + 高亮昵称
                        dl->PushClipRect(ImVec2(text_x, p0.y), ImVec2(std::max(text_x + 4.0f, text_max_x), p0.y + row_h), true);
                        const char* name_cstr = row.display_name.empty()
                            ? uiText(en, "未命名市民", "Unnamed Citizen")
                            : row.display_name.c_str();
                        ImFont* body_font = (fonts.bodyFont() != nullptr) ? fonts.bodyFont() : ImGui::GetFont();
                        ImFont* cap_font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
                        const float body_sz = body_font->FontSize;
                        const float cap_sz = cap_font->FontSize;

                        dl->AddText(body_font, body_sz, ImVec2(text_x, p0.y + 0.5f * scale), palette.col_text_primary, name_cstr);
                        if (!row.nickname.empty()) {
                            const float name_w = body_font->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, name_cstr).x;
                            char nick_buf[64];
                            std::snprintf(nick_buf, sizeof(nick_buf), uiText(en, "「%s」", "\"%s\""), row.nickname.c_str());
                            dl->AddText(cap_font,
                                        cap_sz,
                                        ImVec2(text_x + name_w + 3.0f * scale, p0.y + 1.5f * scale),
                                        palette.col_accent_primary,
                                        nick_buf);
                        }

                        // 第二行：图标化状态（情绪/伤病/军役/生理需求） + 次色缩略职业
                        const float row2_y = p0.y + body_sz + 0.5f * scale;
                        const std::string prof = svToStr(i18n.translateTerm(row.raw_profession, eff_mode));
                        if (icons != nullptr) {
                            const float msz = 12.0f * scale;
                            float ix = text_x;
                            auto drawMiniStatusIcon = [&](IconId iid, ImU32 tint) {
                                icons->drawIcon(dl, iid, ImVec2(ix, row2_y), ImVec2(ix + msz, row2_y + msz), tint);
                                ix += msz + 2.5f * scale;
                            };
                            drawMiniStatusIcon(stressMoodIcon(row.stress_tier), st_col);
                            if (row.injured) {
                                drawMiniStatusIcon(IconId::Wounded, palette.col_crisis);
                            }
                            if (row.in_military) {
                                drawMiniStatusIcon(IconId::Military, palette.col_info);
                            }
                            if (row.thirsty) {
                                drawMiniStatusIcon(IconId::Drink, palette.col_warning);
                            }
                            if (row.hungry) {
                                drawMiniStatusIcon(IconId::Food, palette.col_warning);
                            }
                            if (row.drowsy) {
                                drawMiniStatusIcon(IconId::Bed, palette.col_info);
                            }
                            dl->AddText(cap_font, cap_sz, ImVec2(ix + 1.5f * scale, row2_y), palette.col_text_secondary, prof.c_str());
                        } else {
                            ImVec2 badge_cur(text_x, row2_y);
                            bool drew_badge = false;
                            if (row.in_military) {
                                drawCompactBadge(dl, badge_cur, uiText(en, "军", "Mil"), palette.col_info, palette, scale);
                                drew_badge = true;
                            }
                            if (row.injured) {
                                drawCompactBadge(dl, badge_cur, uiText(en, "伤", "Inj"), palette.col_crisis, palette, scale);
                                drew_badge = true;
                            }
                            if (row.thirsty) {
                                drawCompactBadge(dl, badge_cur, uiText(en, "渴", "Thr"), palette.col_warning, palette, scale);
                                drew_badge = true;
                            }
                            if (row.hungry) {
                                drawCompactBadge(dl, badge_cur, uiText(en, "饿", "Hng"), palette.col_warning, palette, scale);
                                drew_badge = true;
                            }
                            if (row.drowsy) {
                                drawCompactBadge(dl, badge_cur, uiText(en, "困", "Slp"), palette.col_info, palette, scale);
                                drew_badge = true;
                            }
                            if (!drew_badge) {
                                dl->AddText(cap_font, cap_sz, badge_cur, palette.col_text_secondary, prof.c_str());
                            }
                        }
                        dl->PopClipRect();

                        // 悬停热区（左侧信息区域）
                        const float info_w = std::max(8.0f, text_max_x - p0.x);
                        ImGui::InvisibleButton("##UnitInfoHover", ImVec2(info_w, row_h - 4.0f * scale));
                        if (ImGui::IsItemHovered()) {
                            const std::string prof = svToStr(i18n.translateTerm(row.raw_profession, eff_mode));
                            ImGui::BeginTooltip();
                            ImGui::TextColored(palette.accent_primary, "%s", name_cstr);
                            if (!row.nickname.empty()) {
                                ImGui::SameLine();
                                ImGui::TextColored(palette.text_primary, uiText(en, "「%s」", "\"%s\""), row.nickname.c_str());
                            }
                            ImGui::Text(uiText(en, "职业: %s", "Profession: %s"), prof.c_str());
                            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(st_col),
                                               uiText(en, "情绪压力: %s (%d)", "Stress: %s (%d)"),
                                               stressLabel(row.stress_tier, en),
                                               static_cast<int>(row.stress));
                            if (row.top_skill_rating >= 0 && !row.top_skill_key.empty()) {
                                const std::string top_sk = svToStr(i18n.translateTerm(row.top_skill_key, eff_mode));
                                ImGui::Text(uiText(en, "最高技能: %s Lv.%d", "Top Skill: %s Lv.%d"),
                                            top_sk.c_str(), static_cast<int>(row.top_skill_rating));
                            }
                            if (row.pos.valid()) {
                                ImGui::TextColored(palette.text_secondary,
                                                   uiText(en, "位置: (%d, %d, Z:%d)", "Location: (%d, %d, Z:%d)"),
                                                   row.pos.x,
                                                   row.pos.y,
                                                   row.pos.z);
                            }
                            ImGui::EndTooltip();
                        }

                        // [定焦] 按钮
                        if (row.pos.valid()) {
                            ImGui::SameLine(0.0f, 2.0f * scale);
                            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f * scale, 2.0f * scale));
                            if (ImGui::SmallButton(uiText(en, "定焦", "Go"))) {
                                emitFocusCoordCmd(row.pos, out_commands);
                            }
                            ImGui::PopStyleVar();
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip(uiText(en,
                                                         "定位镜头到该市民 (%d, %d, Z:%d)",
                                                         "Focus camera on citizen (%d, %d, Z:%d)"),
                                                  row.pos.x, row.pos.y, row.pos.z);
                            }
                        }
                    }

                    // 冻结列 1：[全职]/[专职] 切换按钮 + 当前任务
                    if (ImGui::TableSetColumnIndex(1)) {
                        const ImVec4 pill_col = eff_only_assigned ? palette.warning : palette.info;
                        ImGui::BeginDisabled(read_only);
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f * scale, 2.0f * scale));
                        ImGui::PushStyleColor(ImGuiCol_Button,
                                              ImVec4(pill_col.x * 0.28f + palette.surface_container.x * 0.72f,
                                                     pill_col.y * 0.28f + palette.surface_container.y * 0.72f,
                                                     pill_col.z * 0.28f + palette.surface_container.z * 0.72f,
                                                     0.95f));
                        ImGui::PushStyleColor(ImGuiCol_Border, pill_col);
                        if (ImGui::SmallButton(eff_only_assigned
                                                   ? uiText(en, "专职", "Only")
                                                   : uiText(en, "全职", "All"))) {
                            const bool next_only = !eff_only_assigned;
                            syncOptimisticGeneration(labor.labor_generation);
                            pending_only_assigned_[row.unit_id] = next_only;
                            UiCommand cmd{};
                            cmd.type = CommandType::SetUnitOnlyAssignedJobs;
                            cmd.bool_arg = next_only;
                            cmd.unit_ids.push_back(row.unit_id);
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::PopStyleColor(2);
                        ImGui::PopStyleVar();
                        ImGui::EndDisabled();

                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            ImGui::SetTooltip("%s", eff_only_assigned
                                ? uiText(en,
                                         "当前: [专职] (仅执行明确勾选的工种，忽略[全员]组)\n点击切回[全职]",
                                         "Mode: [Only] (only selected labors, ignores [All] groups)\nClick to switch to [All]")
                                : uiText(en,
                                         "当前: [全职] (执行[全员]组及所有已勾选工种)\n点击切换为[专职]",
                                         "Mode: [All] (does [All] groups plus selected labors)\nClick to switch to [Only]"));
                        }

                        ImGui::SameLine(0.0f, 5.0f * scale);
                        const std::string_view job_raw = row.current_job.empty()
                            ? (row.is_idle ? std::string_view("Idle") : std::string_view("No Job"))
                            : std::string_view(row.current_job);
                        const std::string job_txt = svToStr(i18n.translateTerm(job_raw, eff_mode));
                        ImGui::TextColored(row.is_idle ? palette.text_secondary : palette.text_primary,
                                           "%s",
                                           job_txt.c_str());
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip(uiText(en, "当前任务: %s%s%s", "Current Job: %s%s%s"),
                                              job_txt.c_str(),
                                              (job_txt != job_raw) ? uiText(en, "\n原文: ", "\nOriginal: ") : "",
                                              (job_txt != job_raw) ? std::string(job_raw).c_str() : "");
                        }
                    }

                    // 动态矩阵单元格
                    for (size_t c = 0; c < dyn_col_count; ++c) {
                        if (!ImGui::TableSetColumnIndex(static_cast<int>(2 + c))) {
                            continue;
                        }
                        ImGui::PushID(static_cast<int>(c));

                        const ImVec2 cell_min = ImGui::GetCursorScreenPos();
                        const float cell_w = std::max(4.0f, ImGui::GetContentRegionAvail().x);
                        const float cell_h = std::max(8.0f, row_h - 4.0f * scale);
                        const ImVec2 cell_max(cell_min.x + cell_w, cell_min.y + cell_h);

                        ImGui::InvisibleButton("##Cell", ImVec2(cell_w, cell_h));
                        const bool item_hovered = ImGui::IsItemHovered();

                        ImDrawList* dl = ImGui::GetWindowDrawList();
                        const ImVec2 clip_min = dl->GetClipRectMin();
                        const ImVec2 clip_max = dl->GetClipRectMax();
                        const ImVec2 vis_min(std::max(cell_min.x, clip_min.x), std::max(cell_min.y, clip_min.y));
                        const ImVec2 vis_max(std::min(cell_max.x, clip_max.x), std::min(cell_max.y, clip_max.y));
                        const ImVec2 mp = ImGui::GetIO().MousePos;
                        const bool mouse_in_visible_cell =
                            (vis_max.x > vis_min.x && vis_max.y > vis_min.y) &&
                            (mp.x >= vis_min.x && mp.x <= vis_max.x && mp.y >= vis_min.y && mp.y <= vis_max.y);

                        if (view_mode_ == ViewMode::WorkDetails) {
                            const WorkDetailSnapshot& wd = *visible_wds_[c];
                            const WorkDetailMode eff_wd_mode = effectiveWorkDetailMode(wd);
                            const bool editable = !read_only && !wd.is_autolabor_managed;
                            bool is_member = effectiveWorkDetailMember(wd, row.unit_id);

                            if (editable && !popup_open) {
                                if (item_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                    beginBrush(false, !is_member, labor.labor_generation);
                                    applyBrushCell(wd.index, wd.raw_name, row.unit_id, labor.labor_generation);
                                    is_member = brush_target_val_;
                                } else if (brush_active_ && !brush_is_expert_ &&
                                           ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                                           mouse_in_visible_cell) {
                                    applyBrushCell(wd.index, wd.raw_name, row.unit_id, labor.labor_generation);
                                    is_member = brush_target_val_;
                                }
                            }

                            const int32_t rating = maxSkillForWorkDetail(row, wd);
                            const bool effectively_on =
                                (eff_wd_mode == WorkDetailMode::OnlySelected && is_member) ||
                                (eff_wd_mode == WorkDetailMode::Everybody && (!eff_only_assigned || is_member));
                            const bool is_muted = (eff_wd_mode == WorkDetailMode::Nobody);

                            const HeatmapStyle hs = computeHeatmapStyle(rating, effectively_on, is_muted, palette);
                            const float rounding = 2.5f * scale;
                            dl->AddRectFilled(cell_min, cell_max, hs.fill, rounding);
                            dl->AddRect(cell_min,
                                        cell_max,
                                        item_hovered ? palette.col_text_primary : hs.border,
                                        rounding,
                                        0,
                                        item_hovered ? 1.5f : hs.border_thickness);

                            // 状态符号（左侧）
                            const float left_x = cell_min.x + 5.0f * scale;
                            const float mid_y = (cell_min.y + cell_max.y) * 0.5f;
                            if (eff_wd_mode == WorkDetailMode::OnlySelected) {
                                if (is_member) {
                                    drawVectorCheckmark(dl,
                                                        ImVec2(left_x + 5.0f * scale, mid_y),
                                                        10.0f * scale,
                                                        palette.col_text_primary,
                                                        2.0f * scale);
                                }
                            } else if (eff_wd_mode == WorkDetailMode::Everybody) {
                                if (!eff_only_assigned) {
                                    const char* all_tag = uiText(en, "全", "All");
                                    const ImVec2 tag_sz = ImGui::CalcTextSize(all_tag);
                                    dl->AddText(ImVec2(left_x, mid_y - tag_sz.y * 0.5f),
                                                palette.col_healthy,
                                                all_tag);
                                    if (is_member) {
                                        drawVectorCheckmark(dl,
                                                            ImVec2(left_x + tag_sz.x + 6.0f * scale, mid_y),
                                                            8.5f * scale,
                                                            palette.col_text_primary,
                                                            1.8f * scale);
                                    }
                                } else if (is_member) {
                                    drawVectorCheckmark(dl,
                                                        ImVec2(left_x + 5.0f * scale, mid_y),
                                                        10.0f * scale,
                                                        palette.col_text_primary,
                                                        2.0f * scale);
                                }
                            } else {
                                // Nobody
                                const char* off_tag = uiText(en, "禁", "Off");
                                const ImVec2 tag_sz = ImGui::CalcTextSize(off_tag);
                                dl->AddText(ImVec2(left_x, mid_y - tag_sz.y * 0.5f),
                                            palette.col_text_secondary,
                                            off_tag);
                            }

                            // 技能等级数字（右侧）
                            if (rating >= 0) {
                                char num_buf[16];
                                std::snprintf(num_buf, sizeof(num_buf), "%d", static_cast<int>(rating));
                                const ImVec2 nsz = ImGui::CalcTextSize(num_buf);
                                dl->AddText(ImVec2(cell_max.x - nsz.x - 5.0f * scale, mid_y - nsz.y * 0.5f),
                                            hs.text,
                                            num_buf);
                            }

                            if (item_hovered && !brush_active_) {
                                const std::string wd_title = translateWorkDetailLabel(wd, i18n, eff_mode);
                                ImGui::BeginTooltip();
                                ImGui::TextColored(palette.accent_primary,
                                                   "%s · %s",
                                                   row.display_name.c_str(),
                                                   wd_title.c_str());
                                if (rating >= 0) {
                                    ImGui::Text(uiText(en, "组内最高技能等级: Lv.%d", "Best Group Skill: Lv.%d"),
                                                static_cast<int>(rating));
                                } else {
                                    ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "组内技能: 未习得 / 无关联技能", "Group Skill: Untrained / None"));
                                }
                                ImGui::Text(uiText(en, "组名单勾选: %s", "Assigned in Group: %s"),
                                            is_member ? uiText(en, "已勾选", "Yes") : uiText(en, "未勾选", "No"));
                                if (eff_wd_mode == WorkDetailMode::Everybody) {
                                    if (!eff_only_assigned) {
                                        ImGui::TextColored(palette.healthy,
                                                           "%s",
                                                           uiText(en,
                                                                  "当前组为[全员]模式，非专职市民自动生效；点列头切为[仅选]可按勾选名单限制",
                                                                  "Group is in [All] mode; non-specialized citizens participate automatically"));
                                    } else {
                                        ImGui::TextColored(palette.warning,
                                                           "%s",
                                                           uiText(en,
                                                                  "该市民为[专职]模式，由勾选名单直接决定是否执行",
                                                                  "Citizen is in [Only] mode; determined strictly by group assignment"));
                                    }
                                } else if (eff_wd_mode == WorkDetailMode::Nobody) {
                                    ImGui::TextColored(palette.text_secondary,
                                                       "%s",
                                                       uiText(en,
                                                              "当前组为[禁用]模式；点列头切为[仅选]后生效",
                                                              "Group is [None]; click column header to switch to [Sel]"));
                                }
                                if (read_only) {
                                    ImGui::TextColored(palette.crisis, "%s", uiText(en, "当前处于只读检视模式", "Matrix is currently read-only"));
                                } else if (wd.is_autolabor_managed) {
                                    ImGui::TextColored(palette.warning, "%s", uiText(en, "DFHack auto: 托管组不可手动勾选", "DFHack auto: managed group cannot be edited"));
                                }
                                ImGui::EndTooltip();
                            }
                        } else {
                            // View 2: 82 项精细工种单元格
                            const LaborDefInfo& def = *visible_labors_[c];
                            const int32_t lid = def.labor_id;
                            const bool med_locked = isMedicalOccupationLocked(row.medical_occupation_locks, lid);
                            const bool auto_locked = auto_managed_labors[static_cast<size_t>(lid)];
                            const bool editable = !read_only && !med_locked && !auto_locked;
                            bool is_active = effectiveExpertLabor(row, lid);

                            if (editable && !popup_open) {
                                if (item_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                    beginBrush(true, !is_active, labor.labor_generation);
                                    applyBrushCell(lid, std::string{}, row.unit_id, labor.labor_generation);
                                    is_active = brush_target_val_;
                                } else if (brush_active_ && brush_is_expert_ &&
                                           ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                                           mouse_in_visible_cell) {
                                    applyBrushCell(lid, std::string{}, row.unit_id, labor.labor_generation);
                                    is_active = brush_target_val_;
                                }
                            }

                            const int32_t rating = static_cast<int32_t>(row.labor_skill_ratings[static_cast<size_t>(lid)]);
                            const HeatmapStyle hs = computeHeatmapStyle(rating, is_active, false, palette);
                            const float rounding = 2.5f * scale;
                            dl->AddRectFilled(cell_min, cell_max, hs.fill, rounding);
                            dl->AddRect(cell_min,
                                        cell_max,
                                        item_hovered ? palette.col_text_primary : hs.border,
                                        rounding,
                                        0,
                                        item_hovered ? 1.5f : hs.border_thickness);

                            const float left_x = cell_min.x + 5.0f * scale;
                            const float mid_y = (cell_min.y + cell_max.y) * 0.5f;

                            if (is_active) {
                                drawVectorCheckmark(dl,
                                                    ImVec2(left_x + 4.5f * scale, mid_y),
                                                    9.5f * scale,
                                                    palette.col_text_primary,
                                                    2.0f * scale);
                            }

                            // 医院岗位锁定 / auto: 托管锁定 / 专用工具角标
                            if (med_locked) {
                                const char* lock_tag = uiText(en, "锁", "L");
                                const ImVec2 lsz = ImGui::CalcTextSize(lock_tag);
                                dl->AddText(ImVec2(left_x + (is_active ? 12.0f * scale : 0.0f), mid_y - lsz.y * 0.5f),
                                            palette.col_warning,
                                            lock_tag);
                            } else if (auto_locked) {
                                const char* auto_tag = uiText(en, "自", "A");
                                const ImVec2 asz = ImGui::CalcTextSize(auto_tag);
                                dl->AddText(ImVec2(left_x + (is_active ? 12.0f * scale : 0.0f), mid_y - asz.y * 0.5f),
                                            palette.col_warning,
                                            auto_tag);
                            } else if (def.requires_tool) {
                                if (icons != nullptr) {
                                    const float tsz = 13.0f * scale;
                                    const float tx = left_x + (is_active ? 12.0f * scale : 0.0f);
                                    drawLaborSprite(dl,
                                                    icons,
                                                    resolveToolSprite(lid),
                                                    ImVec2(tx, mid_y - tsz * 0.5f),
                                                    ImVec2(tx + tsz, mid_y + tsz * 0.5f),
                                                    palette.col_accent_primary);
                                } else {
                                    dl->AddCircleFilled(ImVec2(cell_max.x - 4.0f * scale, cell_min.y + 4.0f * scale),
                                                        2.2f * scale,
                                                        palette.col_accent_primary);
                                }
                            }

                            if (rating >= 0) {
                                char num_buf[16];
                                std::snprintf(num_buf, sizeof(num_buf), "%d", static_cast<int>(rating));
                                const ImVec2 nsz = ImGui::CalcTextSize(num_buf);
                                dl->AddText(ImVec2(cell_max.x - nsz.x - 4.0f * scale, mid_y - nsz.y * 0.5f),
                                            hs.text,
                                            num_buf);
                            }

                            if (item_hovered && !brush_active_) {
                                const std::string labor_disp = translateLaborLabel(def, i18n, en ? eff_mode : GlossaryMode::GlossaryLookup);
                                const char* raw_cap = def.caption.empty() ? def.key.c_str() : def.caption.c_str();
                                ImGui::BeginTooltip();
                                if (labor_disp != raw_cap) {
                                    ImGui::TextColored(palette.accent_primary, "%s (%s)", labor_disp.c_str(), raw_cap);
                                } else {
                                    ImGui::TextColored(palette.accent_primary, "%s", labor_disp.c_str());
                                }
                                ImGui::Text(uiText(en, "市民: %s · 指派策略: %s", "Citizen: %s · Mode: %s"),
                                            row.display_name.c_str(),
                                            eff_only_assigned
                                                ? uiText(en, "专职 (仅做指派)", "Only Assigned")
                                                : uiText(en, "全职 (常规)", "All (Standard)"));
                                if (def.skill_id >= 0 && !def.skill_key.empty()) {
                                    const std::string sk_tr = svToStr(i18n.translateTerm(def.skill_key, eff_mode));
                                    if (rating >= 0) {
                                        ImGui::Text(uiText(en, "关联技能: %s Lv.%d", "Skill: %s Lv.%d"),
                                                    sk_tr.c_str(), static_cast<int>(rating));
                                    } else {
                                        ImGui::Text(uiText(en, "关联技能: %s (未习得)", "Skill: %s (Untrained)"),
                                                    sk_tr.c_str());
                                    }
                                } else {
                                    ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "关联技能: 无", "Skill: None"));
                                }
                                ImGui::Text(uiText(en, "当前生效: %s", "Active: %s"),
                                            is_active ? uiText(en, "已启用", "Enabled") : uiText(en, "未启用", "Disabled"));
                                if (def.requires_tool) {
                                    ImGui::TextColored(palette.warning, "%s", laborToolDesc(lid, en));
                                }
                                if (med_locked) {
                                    ImGui::TextColored(palette.warning, "%s",
                                                       uiText(en,
                                                              "医院岗位强制启用该医疗工种（医师/诊断师/外科医生/正骨师）",
                                                              "Locked by hospital appointment (Doctor / Diagnostician / Surgeon / Bone Doctor)"));
                                }
                                if (auto_locked) {
                                    ImGui::TextColored(palette.warning, "%s",
                                                       uiText(en,
                                                              "DFHack auto: 托管组已接管该工种（只读）",
                                                              "DFHack auto: managed group owns this labor (read-only)"));
                                }

                                // 列出覆盖此工种的所有劳动组及模式
                                ImGui::Separator();
                                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "覆盖该工种的劳动组:", "Covering Work Details:"));
                                bool any_cover = false;
                                for (const auto& wd : labor.work_details) {
                                    if (!wd.allowed_labors[static_cast<size_t>(lid)]) {
                                        continue;
                                    }
                                    any_cover = true;
                                    const std::string wd_lbl = translateWorkDetailLabel(wd, i18n, eff_mode);
                                    const WorkDetailMode wm = effectiveWorkDetailMode(wd);
                                    const bool mem = effectiveWorkDetailMember(wd, row.unit_id);
                                    ImGui::Text("  · %s [%s]%s",
                                                wd_lbl.c_str(),
                                                workDetailModeShort(wm, en),
                                                mem ? uiText(en, " (已勾选)", " (Selected)") : "");
                                }
                                if (!any_cover) {
                                    ImGui::TextColored(palette.text_secondary, "%s",
                                                       uiText(en,
                                                              "  · 无（点击后将自动创建细分项持久化）",
                                                              "  · None (clicking auto-creates a split work detail)"));
                                }
                                ImGui::EndTooltip();
                            }
                        }

                        ImGui::PopID();
                    }

                    ImGui::PopID();
                }
            }
            clipper.End();

            ImGui::EndTable();
        }
        ImGui::PopStyleVar();

        // 左键松开（含同帧点击抬起）时统一按列打包提交涂刷命令
        if (brush_active_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            commitBrush(out_commands, labor.labor_generation);
        }

        // 7) 列头右键批量操作上下文菜单
        if (open_col_menu_) {
            ImGui::OpenPopup("##LaborColContextMenu");
            open_col_menu_ = false;
        }
        if (ImGui::BeginPopup("##LaborColContextMenu")) {
            if (!col_menu_is_expert_) {
                const WorkDetailSnapshot* target_wd = nullptr;
                for (const auto& wd : labor.work_details) {
                    if (wd.index == col_menu_target_id_) {
                        target_wd = &wd;
                        break;
                    }
                }
                if (target_wd != nullptr) {
                    const std::string title = translateWorkDetailLabel(*target_wd, i18n, eff_mode);
                    ImGui::TextColored(palette.accent_primary, "%s", title.c_str());
                    ImGui::Separator();
                    const bool disabled = read_only || target_wd->is_autolabor_managed;
                    ImGui::BeginDisabled(disabled);
                    if (ImGui::MenuItem(uiText(en, "按高技能优选前 5 人", "Assign Top 5 by Skill"))) {
                        emitBatchTopKWorkDetail(labor, *target_wd, filtered_indices_, 5, out_commands);
                    }
                    if (ImGui::MenuItem(uiText(en, "按高技能优选前 10 人", "Assign Top 10 by Skill"))) {
                        emitBatchTopKWorkDetail(labor, *target_wd, filtered_indices_, 10, out_commands);
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(uiText(en, "全选当前筛选市民", "Select All Filtered"))) {
                        emitBatchSetWorkDetail(*target_wd, labor, filtered_indices_, true, out_commands);
                    }
                    if (ImGui::MenuItem(uiText(en, "清空当前筛选市民", "Clear All Filtered"))) {
                        emitBatchSetWorkDetail(*target_wd, labor, filtered_indices_, false, out_commands);
                    }
                    ImGui::EndDisabled();
                } else {
                    ImGui::TextDisabled("%s", uiText(en, "目标劳动组已失效", "Work detail no longer exists"));
                }
            } else {
                const LaborDefInfo* target_def = nullptr;
                for (const auto& def : labor.valid_labors) {
                    if (def.labor_id == col_menu_target_id_) {
                        target_def = &def;
                        break;
                    }
                }
                if (target_def != nullptr) {
                    const std::string title = translateLaborLabel(*target_def, i18n, eff_mode);
                    ImGui::TextColored(palette.accent_primary, "%s", title.c_str());
                    ImGui::Separator();
                    const bool auto_locked = (target_def->labor_id >= 0 &&
                                              static_cast<size_t>(target_def->labor_id) < kUnitLaborCount) &&
                                             auto_managed_labors[static_cast<size_t>(target_def->labor_id)];
                    const bool disabled = read_only || auto_locked;
                    ImGui::BeginDisabled(disabled);
                    if (ImGui::MenuItem(uiText(en, "按高技能优选前 5 人", "Assign Top 5 by Skill"))) {
                        emitBatchTopKExpertLabor(labor, target_def->labor_id, filtered_indices_, 5, out_commands);
                    }
                    if (ImGui::MenuItem(uiText(en, "按高技能优选前 10 人", "Assign Top 10 by Skill"))) {
                        emitBatchTopKExpertLabor(labor, target_def->labor_id, filtered_indices_, 10, out_commands);
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(uiText(en, "全选当前筛选市民", "Select All Filtered"))) {
                        emitBatchSetExpertLabor(target_def->labor_id, labor, filtered_indices_, true, out_commands);
                    }
                    if (ImGui::MenuItem(uiText(en, "清空当前筛选市民", "Clear All Filtered"))) {
                        emitBatchSetExpertLabor(target_def->labor_id, labor, filtered_indices_, false, out_commands);
                    }
                    ImGui::EndDisabled();
                } else {
                    ImGui::TextDisabled("%s", uiText(en, "目标工种已失效", "Labor definition no longer exists"));
                }
            }
            ImGui::EndPopup();
        }

    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

} // namespace modern_ui
