#include "m3_work_orders.h"

#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace modern_ui {

namespace {

constexpr int32_t kMaxOrderAmount = static_cast<int32_t>(std::numeric_limits<int16_t>::max());

constexpr ImGuiWindowFlags kOrdersWindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing;

constexpr ImGuiTableFlags kOrdersTableFlags =
    ImGuiTableFlags_Borders |
    ImGuiTableFlags_RowBg |
    ImGuiTableFlags_ScrollY |
    ImGuiTableFlags_Resizable |
    ImGuiTableFlags_SizingStretchProp;

thread_local bool t_m3_en = false;

struct ScopedM3En {
    bool prev;
    explicit ScopedM3En(bool en) noexcept : prev(t_m3_en) { t_m3_en = en; }
    ~ScopedM3En() noexcept { t_m3_en = prev; }
};

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

const char* frequencyLabel(OrderFrequency freq, bool en) noexcept {
    switch (freq) {
        case OrderFrequency::OneTime:    return uiText(en, "单次", "Once");
        case OrderFrequency::Daily:      return uiText(en, "每日", "Daily");
        case OrderFrequency::Monthly:    return uiText(en, "每月", "Monthly");
        case OrderFrequency::Seasonally: return uiText(en, "每季", "Seasonal");
        case OrderFrequency::Yearly:     return uiText(en, "每年", "Yearly");
    }
    return uiText(en, "单次", "Once");
}

const char* boardStateLabel(OrderBoardState st, bool en) noexcept {
    switch (st) {
        case OrderBoardState::Executing:        return uiText(en, "执行中", "Active");
        case OrderBoardState::Queued:           return uiText(en, "排队中", "Queued");
        case OrderBoardState::Blocked:          return uiText(en, "生产受阻", "Blocked");
        case OrderBoardState::WaitingCondition: return uiText(en, "等待条件", "Waiting");
        case OrderBoardState::Unvalidated:      return uiText(en, "未审批", "Unchecked");
    }
    return uiText(en, "未审批", "Unchecked");
}

ImU32 boardStateColorU32(OrderBoardState st, const ThemePalette& palette) noexcept {
    switch (st) {
        case OrderBoardState::Executing:        return palette.col_healthy;
        case OrderBoardState::Queued:           return palette.col_info;
        case OrderBoardState::Blocked:          return palette.col_crisis;
        case OrderBoardState::WaitingCondition: return IM_COL32(36, 91, 99, 255); // 深普鲁士青等待态 (#245B63)
        case OrderBoardState::Unvalidated:      return palette.col_warning;
    }
    return palette.col_warning;
}

const char* blockerKindLabel(OrderBlockerKind kind, bool en) noexcept {
    switch (kind) {
        case OrderBlockerKind::None:                   return uiText(en, "正常", "Normal");
        case OrderBlockerKind::MissingManager:         return uiText(en, "缺少管理员/办公桌", "Missing Manager / Office");
        case OrderBlockerKind::MissingWorkshop:        return uiText(en, "缺少可用车间", "No Available Workshop");
        case OrderBlockerKind::WorkshopProfileBlocked: return uiText(en, "车间门槛/名单拦截", "Workshop Profile Restricted");
        case OrderBlockerKind::NoAssignedLaborer:      return uiText(en, "无人开启所需工种", "No Assigned Laborer");
        case OrderBlockerKind::JobsSuspended:          return uiText(en, "车间任务已挂起", "Workshop Jobs Suspended");
        case OrderBlockerKind::MissingReagent:         return uiText(en, "原料或容器不足", "Missing Reagents / Containers");
    }
    return uiText(en, "未知阻塞", "Unknown Blocker");
}

struct OrderSpriteSpec {
    ItemZoneSpriteId item_zone = ItemZoneSpriteId::Count;
    BuildingSpriteId building = BuildingSpriteId::Count;
    IconId icon = IconId::Count;

    static constexpr OrderSpriteSpec fromItemZone(ItemZoneSpriteId id) noexcept {
        return OrderSpriteSpec{id, BuildingSpriteId::Count, IconId::Count};
    }
    static constexpr OrderSpriteSpec fromBuilding(BuildingSpriteId id) noexcept {
        return OrderSpriteSpec{ItemZoneSpriteId::Count, id, IconId::Count};
    }
    static constexpr OrderSpriteSpec fromIcon(IconId id) noexcept {
        return OrderSpriteSpec{ItemZoneSpriteId::Count, BuildingSpriteId::Count, id};
    }
};

inline char asciiLowerM3(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsCI(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (haystack.size() < needle.size()) {
        return false;
    }
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needle.size() && asciiLowerM3(haystack[i + j]) == asciiLowerM3(needle[j])) {
            ++j;
        }
        if (j == needle.size()) {
            return true;
        }
    }
    return false;
}

bool drawOrderSprite(ImDrawList* dl,
                     const IconAtlas* icons,
                     const OrderSpriteSpec& sp,
                     ImVec2 p0,
                     ImVec2 p1,
                     ImU32 icon_tint) {
    if (dl == nullptr || icons == nullptr) {
        return false;
    }
    if (sp.item_zone != ItemZoneSpriteId::Count) {
        icons->drawItemZoneIcon(dl, sp.item_zone, p0, p1, IM_COL32_WHITE);
        return true;
    }
    if (sp.building != BuildingSpriteId::Count) {
        icons->drawBuildingIcon(dl, sp.building, p0, p1, IM_COL32_WHITE);
        return true;
    }
    if (sp.icon != IconId::Count) {
        icons->drawIcon(dl, sp.icon, p0, p1, icon_tint);
        return true;
    }
    return false;
}

IconId boardStateIcon(OrderBoardState st) noexcept {
    switch (st) {
        case OrderBoardState::Executing:        return IconId::Play;
        case OrderBoardState::Queued:           return IconId::SpeedFast;
        case OrderBoardState::Blocked:          return IconId::AlertCrisis;
        case OrderBoardState::WaitingCondition: return IconId::Pause;
        case OrderBoardState::Unvalidated:      return IconId::AlertWarning;
    }
    return IconId::AlertWarning;
}

OrderSpriteSpec resolveOrderSprite(const WorkOrderCard& order) noexcept {
    auto hasAny = [&](std::string_view needle) noexcept -> bool {
        return containsCI(order.raw_job_key, needle) ||
               containsCI(order.title, needle) ||
               containsCI(order.reaction_name, needle);
    };
    auto hasWs = [&](std::string_view needle) noexcept -> bool {
        return containsCI(order.workshop_name, needle);
    };

    if (hasAny("brew") || hasAny("drink") || hasAny("酿酒") || hasAny("酒"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemDrinkBarrel);
    if (hasAny("meal") || hasAny("cook") || hasAny("熟食") || hasAny("餐"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemFoodMeal);
    if (hasAny("charcoal") || hasAny("coke") || hasAny("coal") || hasAny("木炭") || hasAny("焦炭"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCharcoal);
    if (hasAny("bed") || hasAny("木床") || hasAny("床"))
        return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBed);
    if (hasAny("bin") || hasAny("chest") || hasAny("box") || hasAny("箱"))
        return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBox);
    if (hasAny("barrel") || hasAny("pot") || hasAny("bag") || hasAny("桶") || hasAny("容器"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer);
    if (hasAny("block") || hasAny("brick") || hasAny("石砖") || hasAny("砖"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBlocks);
    if (hasAny("bolt") || hasAny("arrow") || hasAny("ammo") || hasAny("箭") || hasAny("弹药"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemAmmo);
    if (hasAny("shield") || hasAny("buckler") || hasAny("盾"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemShield);
    if (hasAny("weapon") || hasAny("sword") || hasAny("axe") || hasAny("mace") || hasAny("spear") ||
        hasAny("hammer") || hasAny("crossbow") || hasAny("pick") || hasAny("武器") || hasAny("剑") ||
        hasAny("斧") || hasAny("弩"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemWeapon);
    if (hasAny("armor") || hasAny("helm") || hasAny("breastplate") || hasAny("mail") || hasAny("greaves") ||
        hasAny("gauntlet") || hasAny("boot") || hasAny("甲") || hasAny("盔") || hasAny("靴"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemArmor);
    if (hasAny("table") || hasAny("桌"))   return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnTable);
    if (hasAny("chair") || hasAny("throne") || hasAny("椅")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnChair);
    if (hasAny("door") || hasAny("门"))    return OrderSpriteSpec::fromBuilding(BuildingSpriteId::DoorDoor);
    if (hasAny("coffin") || hasAny("casket") || hasAny("棺")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnCoffin);
    if (hasAny("cabinet") || hasAny("柜")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnCabinet);
    if (hasAny("statue") || hasAny("雕像")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnStatue);
    if (hasAny("cage") || hasAny("笼"))    return OrderSpriteSpec::fromBuilding(BuildingSpriteId::DoorCage);
    if (hasAny("mechanism") || hasAny("gear") || hasAny("机械") || hasAny("齿轮"))
        return OrderSpriteSpec::fromBuilding(BuildingSpriteId::MechGear);
    if (hasAny("gem") || hasAny("jewel") || hasAny("宝石"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemGem);
    if (hasAny("craft") || hasAny("goblet") || hasAny("mug") || hasAny("工艺"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCrafts);
    if (hasAny("smelt") || hasAny("bar") || hasAny("熔炼") || hasAny("锭"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBar);
    if (hasAny("cloth") || hasAny("robe") || hasAny("tunic") || hasAny("trouser") || hasAny("布") || hasAny("衣"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCloth);
    if (hasAny("leather") || hasAny("tan") || hasAny("皮"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemLeather);
    if (hasAny("soap") || hasAny("肥皂"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemSoap);
    if (hasAny("splint") || hasAny("夹板"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemSplint);
    if (hasAny("crutch") || hasAny("拐杖"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCrutch);
    if (hasAny("plaster") || hasAny("石膏"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemPlaster);
    if (hasAny("thread") || hasAny("线"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemThread);
    if (hasAny("cheese") || hasAny("奶酪"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCheeseEgg);
    if (hasAny("butcher") || hasAny("meat") || hasAny("fish") || hasAny("屠宰") || hasAny("鱼"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemMeatFish);

    // 按车间名兜底
    if (hasWs("carpenter") || hasWs("木工")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsCarpenter);
    if (hasWs("mason") || hasWs("石工"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsMason);
    if (hasWs("metal") || hasWs("forge") || hasWs("锻")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsMetalsmith);
    if (hasWs("smelt") || hasWs("熔炉"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurSmelter);
    if (hasWs("kiln") || hasWs("窑"))        return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurKiln);
    if (hasWs("glass") || hasWs("玻璃"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurGlass);
    if (hasWs("still") || hasWs("酿酒"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsStill);
    if (hasWs("kitchen") || hasWs("厨房"))   return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsKitchen);
    if (hasWs("craft") || hasWs("工艺"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsCraftsdwarf);
    if (hasWs("jewel") || hasWs("珠宝"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsJeweler);
    if (hasWs("mechan") || hasWs("机械"))    return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsMechanic);
    if (hasWs("cloth") || hasWs("裁缝"))     return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsClothier);
    if (hasWs("leather") || hasWs("制革"))   return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsLeatherworks);
    if (hasWs("bowyer") || hasWs("制弓"))    return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsBowyer);
    if (hasWs("farmer") || hasWs("农"))      return OrderSpriteSpec::fromBuilding(BuildingSpriteId::WsFarmer);
    return OrderSpriteSpec::fromIcon(IconId::Orders);
}

OrderSpriteSpec resolveConditionItemSprite(const OrderItemConditionView& cond) noexcept {
    const std::string_view k = cond.item_key;
    const std::string_view s = cond.summary;
    auto has = [&](std::string_view n) noexcept -> bool {
        return containsCI(k, n) || containsCI(s, n);
    };
    if (has("drink") || has("酒"))           return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemDrinkBarrel);
    if (has("food") || has("meal") || has("食")) return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemFoodMeal);
    if (has("charcoal") || has("coal") || has("fuel") || has("炭")) return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCharcoal);
    if (has("wood") || has("log") || has("木"))  return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemWood);
    if (has("bed") || has("床"))             return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBed);
    if (has("bin") || has("box") || has("箱")) return OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBox);
    if (has("barrel") || has("pot") || has("container") || has("桶") || has("容器"))
        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer);
    if (has("block") || has("砖"))           return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBlocks);
    if (has("bar") || has("metal") || has("锭")) return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBar);
    if (has("boulder") || has("stone") || has("石")) return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBoulder);
    if (has("plant") || has("植物"))         return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemPlant);
    if (has("seed") || has("种"))            return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemSeeds);
    if (has("weapon") || has("武器"))        return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemWeapon);
    if (has("armor") || has("甲"))           return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemArmor);
    if (has("shield") || has("盾"))          return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemShield);
    if (has("ammo") || has("bolt") || has("箭")) return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemAmmo);
    if (has("cloth") || has("布"))           return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCloth);
    if (has("leather") || has("皮"))         return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemLeather);
    if (has("gem") || has("宝石"))           return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemGem);
    if (has("soap") || has("肥皂"))          return OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemSoap);
    return OrderSpriteSpec::fromItemZone(itemZoneSpriteForStockCategory(k));
}

void drawIconStatusPill(ImDrawList* dl,
                        ImVec2 pos,
                        IconId icon,
                        const IconAtlas* icons,
                        const char* text,
                        ImU32 accent_col,
                        const ThemePalette& palette,
                        float scale,
                        ImVec2* out_size) {
    if (icons == nullptr || icon == IconId::Count) {
        drawStatusPill(dl, pos, text, accent_col, palette, scale, out_size);
        return;
    }
    const ImVec2 txt_sz = ImGui::CalcTextSize(text);
    const float icon_sz = 12.0f * scale;
    const float icon_gap = 4.0f * scale;
    const float pad_x = 6.0f * scale;
    const float pad_y = 2.0f * scale;
    const float pill_w = pad_x * 2.0f + icon_sz + icon_gap + txt_sz.x;
    const float pill_h = std::max(icon_sz, txt_sz.y) + pad_y * 2.0f;
    const ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    const ImVec2 p1(p0.x + std::ceil(pill_w), p0.y + std::ceil(pill_h));

    const ImVec4 af = ImGui::ColorConvertU32ToFloat4(accent_col);
    const ImU32 fill = ImGui::ColorConvertFloat4ToU32(
        ImVec4(af.x * 0.22f + palette.surface_container.x * 0.78f,
               af.y * 0.22f + palette.surface_container.y * 0.78f,
               af.z * 0.22f + palette.surface_container.z * 0.78f,
               0.96f));
    const float rounding = std::min(palette.radius_chip, pill_h * 0.35f);
    dl->AddRectFilled(p0, p1, fill, rounding);
    dl->AddRect(p0, p1, accent_col, rounding, 0, 1.0f);

    const float cy = (p0.y + p1.y) * 0.5f;
    const float ix = p0.x + pad_x;
    icons->drawIcon(dl, icon, ImVec2(ix, cy - icon_sz * 0.5f), ImVec2(ix + icon_sz, cy + icon_sz * 0.5f), accent_col);
    dl->AddText(ImVec2(ix + icon_sz + icon_gap, cy - txt_sz.y * 0.5f), palette.col_text_primary, text);

    if (out_size != nullptr) {
        *out_size = ImVec2(p1.x - p0.x, p1.y - p0.y);
    }
}

float calcFilterChipWidthM3(const char* label, bool has_icon, float scale) {
    const char* text = (label != nullptr) ? label : "";
    const float icon_sz = 13.0f * scale;
    const float gap = (has_icon && text[0] != '\0') ? (5.0f * scale) : 0.0f;
    const float pad_x = 10.0f * scale;
    return pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + ImGui::CalcTextSize(text).x;
}

void flowSameLineM3(float next_item_w, float spacing) {
    const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float rem = win_right - ImGui::GetItemRectMax().x;
    if (rem >= next_item_w + spacing) {
        ImGui::SameLine(0.0f, spacing);
    }
}

struct QuickTemplateSpec {
    OrderQuickTemplate tpl;
    const char* zh_label;
    const char* en_label;
    const char* zh_short;
    const char* en_short;
    OrderSpriteSpec sprite;
    int32_t default_amount;
    int32_t default_threshold;
    OrderFrequency default_freq;
};

constexpr QuickTemplateSpec kQuickTemplates[] = {
    {OrderQuickTemplate::BrewDrinksFromPlants, "植物酿酒 (维持酒水)", "Brew Drinks from Plants", "酿酒", "Brew",    OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemDrinkBarrel), 20, 80, OrderFrequency::Daily},
    {OrderQuickTemplate::PrepareLavishMeals,   "丰盛熟食 (维持食物)", "Prepare Lavish Meals",    "熟食", "Meals",   OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemFoodMeal),    15, 60, OrderFrequency::Daily},
    {OrderQuickTemplate::MakeCharcoal,         "烧制木炭 (维持燃料)", "Make Charcoal",           "木炭", "Coal",    OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemCharcoal),    10, 30, OrderFrequency::Daily},
    {OrderQuickTemplate::ConstructWoodenBeds,  "木床维持 (保障床位)", "Construct Wooden Beds",   "木床", "Beds",    OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBed),         5,  5,  OrderFrequency::Monthly},
    {OrderQuickTemplate::ConstructWoodenBins,  "木储物箱 (保障收纳)", "Construct Wooden Bins",   "木箱", "Bins",    OrderSpriteSpec::fromBuilding(BuildingSpriteId::FurnBox),         5,  10, OrderFrequency::Monthly},
    {OrderQuickTemplate::MakeWoodenBarrels,    "木桶维持 (保障容器)", "Make Wooden Barrels",     "木桶", "Barrels", OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemContainer),   5,  10, OrderFrequency::Monthly},
    {OrderQuickTemplate::ConstructRockBlocks,  "石砖维持 (保障建材)", "Construct Rock Blocks",   "石砖", "Blocks",  OrderSpriteSpec::fromItemZone(ItemZoneSpriteId::ItemBlocks),      20, 40, OrderFrequency::Daily},
};

const QuickTemplateSpec& getQuickTemplateSpec(OrderQuickTemplate tpl) noexcept {
    for (const auto& sp : kQuickTemplates) {
        if (sp.tpl == tpl) {
            return sp;
        }
    }
    return kQuickTemplates[0];
}

const char* compareOpPhrase(std::string_view compare_key, bool en) noexcept {
    if (compare_key == "AtLeast")     return uiText(en, "至少为", "at least");
    if (compare_key == "AtMost")      return uiText(en, "至多为", "at most");
    if (compare_key == "GreaterThan") return uiText(en, "多于", "greater than");
    if (compare_key == "LessThan")    return uiText(en, "少于", "less than");
    if (compare_key == "Exactly")     return uiText(en, "恰好等于", "exactly");
    if (compare_key == "Not")         return uiText(en, "不等于", "not");
    return uiText(en, "满足", "meets");
}

std::string normalizeConditionSummaryEn(std::string s) {
    auto replaceAll = [](std::string& str, std::string_view from, std::string_view to) {
        size_t pos = 0;
        while ((pos = str.find(from, pos)) != std::string::npos) {
            str.replace(pos, from.size(), to);
            pos += to.size();
        }
    };
    replaceAll(s, "空的 ", "empty ");
    replaceAll(s, "食物容器", "food storage");
    return s;
}

std::string formatConditionNatural(const OrderItemConditionView& cond,
                                   const I18nManager& i18n,
                                   GlossaryMode mode) {
    const bool en = i18n.isEnglishUi();
    if (!en && mode == GlossaryMode::Original && !cond.summary.empty()) {
        return cond.summary;
    }
    const bool is_empty = cond.summary.find("空的 ") != std::string::npos;
    const bool is_food_storage = cond.summary.find("食物容器") != std::string::npos;
    std::string mat_str;
    if (!cond.material_key.empty()) {
        mat_str = svToStr(i18n.translateTerm(cond.material_key, mode));
    }
    std::string item_str;
    if (is_food_storage) {
        item_str = uiText(en, "食物容器", "food storage");
    } else if (!cond.item_key.empty()) {
        item_str = svToStr(i18n.translateTerm(cond.item_key, mode));
    }
    if (item_str.empty() && !cond.summary.empty()) {
        return en ? normalizeConditionSummaryEn(cond.summary)
                  : svToStr(i18n.translateTerm(cond.summary, mode));
    }
    std::string out = uiText(en, "当可用 ", "When available ");
    if (is_empty) {
        out += uiText(en, "空的 ", "empty ");
    }
    if (!mat_str.empty()) {
        out += mat_str;
        out += " ";
    }
    out += item_str.empty() ? uiText(en, "物品", "items") : item_str;
    out += " ";
    out += compareOpPhrase(cond.compare_key, en);
    out += " ";
    out += std::to_string(cond.compare_val);
    out += uiText(en, " 时触发", "");
    return out;
}

std::string translateWorkshopName(const WorkshopOptionInfo& ws,
                                  const I18nManager& i18n,
                                  GlossaryMode mode) {
    if (!ws.display_name.empty()) {
        return svToStr(i18n.translateTerm(ws.display_name, mode));
    }
    if (!ws.raw_type_key.empty()) {
        return svToStr(i18n.translateTerm(ws.raw_type_key, mode));
    }
    return std::string(uiText(i18n, "未命名车间 #", "Workshop #")) + std::to_string(ws.building_id);
}

std::string formatWorkshopOptionLabel(const WorkshopOptionInfo& ws,
                                      const I18nManager& i18n,
                                      GlossaryMode mode) {
    const bool en = i18n.isEnglishUi();
    std::string label = translateWorkshopName(ws, i18n, mode);
    label += " (#" + std::to_string(ws.building_id) + ")";
    if (ws.min_skill_level > 0 || ws.max_skill_level < 3000) {
        char buf[48];
        if (ws.max_skill_level < 3000) {
            std::snprintf(buf, sizeof(buf), uiText(en, " [技Lv.%d-%d]", " [Skill %d-%d]"),
                          ws.min_skill_level, ws.max_skill_level);
        } else {
            std::snprintf(buf, sizeof(buf), uiText(en, " [技>=Lv.%d]", " [Skill >=%d]"),
                          ws.min_skill_level);
        }
        label += buf;
    }
    if (ws.permitted_worker_count > 0) {
        char wbuf[32];
        std::snprintf(wbuf, sizeof(wbuf), uiText(en, " [限%d人]", " [%d workers]"), ws.permitted_worker_count);
        label += wbuf;
    }
    if (ws.block_general_orders) {
        label += uiText(en, " [禁通用单]", " [No General]");
    }
    return label;
}

void drawVectorCheck(ImDrawList* dl, ImVec2 center, float size, ImU32 color, float thickness) {
    const ImVec2 p0(center.x - size * 0.42f, center.y + size * 0.04f);
    const ImVec2 p1(center.x - size * 0.10f, center.y + size * 0.36f);
    const ImVec2 p2(center.x + size * 0.46f, center.y - size * 0.34f);
    dl->AddLine(p0, p1, color, thickness);
    dl->AddLine(p1, p2, color, thickness);
}

void emitFocusCoord(const WorldCoord& coord, std::vector<UiCommand>& out_commands) {
    if (!coord.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = coord;
    out_commands.push_back(std::move(cmd));
}

} // namespace

void M3WorkOrders::setOpen(bool open) {
    if (open_ == open) {
        return;
    }
    if (!open) {
        cancelDrag();
    }
    open_ = open;
}

void M3WorkOrders::resetSessionState() noexcept {
    cancelDrag();
    clearOptimisticState();
    selected_order_id_ = -1;
    draft_order_id_ = -1;
    draft_order_gen_ = 0;
    pending_focus_latest_ = false;
    highlight_min_order_id_ = -1;
    max_seen_order_id_ = -1;
    scroll_to_selected_ = false;
    feedback_msg_.clear();
    feedback_expire_time_ = 0.0;
}

void M3WorkOrders::focusExternal(int32_t order_id, bool highlight_latest) {
    state_filter_ = StateFilter::All;
    search_buf_[0] = '\0';
    if (order_id >= 0) {
        selected_order_id_ = order_id;
        scroll_to_selected_ = true;
        pending_focus_latest_ = false;
    } else if (highlight_latest) {
        pending_focus_latest_ = true;
        highlight_min_order_id_ = max_seen_order_id_;
    }
}

void M3WorkOrders::syncOptimisticGeneration(uint64_t generation, const WorkOrdersSnapshot& orders) {
    if (optimistic_gen_ != generation) {
        clearOptimisticState();
        optimistic_gen_ = generation;

        int32_t cur_max_id = max_seen_order_id_;
        int32_t newest_id = -1;
        for (const auto& o : orders.orders) {
            if (o.order_id > cur_max_id) {
                cur_max_id = o.order_id;
            }
            if (o.order_id > newest_id) {
                newest_id = o.order_id;
            }
        }
        max_seen_order_id_ = cur_max_id;

        if (pending_focus_latest_ && newest_id >= 0) {
            selected_order_id_ = newest_id;
            scroll_to_selected_ = true;
            if (newest_id > highlight_min_order_id_) {
                pending_focus_latest_ = false;
            }
        }
    }
}

void M3WorkOrders::clearOptimisticState() noexcept {
    optimistic_order_ids_.clear();
    pending_amount_freq_.clear();
    pending_workshop_.clear();
    pending_suspended_.clear();
    pending_deleted_ids_.clear();
}

void M3WorkOrders::cancelDrag() noexcept {
    drag_active_ = false;
    drag_order_id_ = -1;
    drag_start_queue_idx_ = -1;
    drag_hover_queue_idx_ = -1;
}

int16_t M3WorkOrders::effectiveAmountTotal(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_amount_freq_.find(order.order_id); it != pending_amount_freq_.end()) {
        return it->second.amount_total;
    }
    return order.amount_total;
}

OrderFrequency M3WorkOrders::effectiveFrequency(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_amount_freq_.find(order.order_id); it != pending_amount_freq_.end()) {
        return it->second.frequency;
    }
    return order.frequency;
}

int32_t M3WorkOrders::effectiveWorkshopId(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_workshop_.find(order.order_id); it != pending_workshop_.end()) {
        return it->second.workshop_id;
    }
    return order.workshop_id;
}

int32_t M3WorkOrders::effectiveMaxWorkshops(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_workshop_.find(order.order_id); it != pending_workshop_.end()) {
        return it->second.max_workshops;
    }
    return order.max_workshops;
}

bool M3WorkOrders::effectiveSuspended(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_suspended_.find(order.order_id); it != pending_suspended_.end()) {
        return it->second;
    }
    return order.active_job_count == 0 && order.suspended_job_count > 0;
}

void M3WorkOrders::applyOptimisticReorder(const WorkOrdersSnapshot& orders,
                                          int32_t moving_order_id,
                                          int32_t target_queue_index) {
    if (optimistic_order_ids_.empty()) {
        optimistic_order_ids_.reserve(orders.orders.size());
        for (const auto& o : orders.orders) {
            optimistic_order_ids_.push_back(o.order_id);
        }
    }
    auto it = std::find(optimistic_order_ids_.begin(), optimistic_order_ids_.end(), moving_order_id);
    if (it == optimistic_order_ids_.end()) {
        return;
    }
    optimistic_order_ids_.erase(it);
    const size_t clamped_idx = static_cast<size_t>(
        std::clamp<int32_t>(target_queue_index, 0, static_cast<int32_t>(optimistic_order_ids_.size())));
    optimistic_order_ids_.insert(optimistic_order_ids_.begin() + static_cast<std::ptrdiff_t>(clamped_idx),
                                 moving_order_id);
}

void M3WorkOrders::renderQuickCreateBar(float scale,
                                        const WorkOrdersSnapshot& orders,
                                        const FontManager& fonts,
                                        const ThemePalette& palette,
                                        const IconAtlas* icons,
                                        std::vector<UiCommand>& out_commands) {
    const bool en = t_m3_en;
    const float avail_w = ImGui::GetContentRegionAvail().x;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container);
    if (ImGui::BeginChild("##M3QuickCreateBar",
                          ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // 第一行：7 大高频补货图文快捷卡片（流式自动换行，一秒辨识）
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "快捷补货:", "Quick Restock:"));

        for (size_t i = 0; i < sizeof(kQuickTemplates) / sizeof(kQuickTemplates[0]); ++i) {
            const auto& sp = kQuickTemplates[i];
            const char* short_lbl = uiText(en, sp.zh_short, sp.en_short);
            const char* full_lbl = uiText(en, sp.zh_label, sp.en_label);
            const bool active = (quick_template_ == sp.tpl);

            const float icon_sz = (icons != nullptr) ? (20.0f * scale) : 0.0f;
            const float gap = (icons != nullptr) ? (5.0f * scale) : 0.0f;
            const ImVec2 txt_sz = ImGui::CalcTextSize(short_lbl);
            const float pad_x = 8.0f * scale;
            const float card_w = std::max(64.0f * scale, pad_x * 2.0f + icon_sz + gap + txt_sz.x);
            const float card_h = 26.0f * scale;

            flowSameLineM3(card_w, 5.0f * scale);

            char card_id[48];
            std::snprintf(card_id, sizeof(card_id), "##QuickTplCard_%zu", i);
            const bool clicked = ImGui::InvisibleButton(card_id, ImVec2(card_w, card_h));
            const bool hovered = ImGui::IsItemHovered();
            if (clicked) {
                quick_template_ = sp.tpl;
                quick_amount_ = sp.default_amount;
                quick_threshold_ = sp.default_threshold;
                quick_freq_ = sp.default_freq;
            }

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float rounding = palette.radius_card;
            const ImU32 bg = active
                ? palette.col_accent_container
                : (hovered ? palette.col_surface_high : palette.col_surface_low);
            const ImU32 rim = active
                ? palette.col_accent_primary
                : (hovered ? palette.col_outline_strong : palette.col_outline_subtle);
            dl->AddRectFilled(p0, p1, bg, rounding);
            dl->AddRect(p0, p1, rim, rounding, 0, active ? 1.5f : 1.0f);

            float cx = p0.x + pad_x;
            const float cy = (p0.y + p1.y) * 0.5f;
            if (icons != nullptr) {
                drawOrderSprite(dl,
                                icons,
                                sp.sprite,
                                ImVec2(cx, cy - icon_sz * 0.5f),
                                ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                                palette.col_text_primary);
                cx += icon_sz + gap;
            }
            dl->AddText(ImVec2(cx, cy - txt_sz.y * 0.5f),
                        active ? palette.col_on_accent_container : palette.col_text_primary,
                        short_lbl);

            if (hovered) {
                ImGui::BeginTooltip();
                ImGui::TextColored(palette.accent_primary, "%s", full_lbl);
                ImGui::TextColored(palette.text_secondary,
                                   uiText(en, "默认单批 %d · 阈值 <= %d · 周期 %s", "Default Batch %d · Stock <= %d · %s"),
                                   sp.default_amount,
                                   sp.default_threshold,
                                   frequencyLabel(sp.default_freq, en));
                ImGui::EndTooltip();
            }
        }

        // 第二行：模板下拉 + 单批 / 阈值 / 周期 + 创建主按钮（全流式换行）
        const QuickTemplateSpec& cur_spec = getQuickTemplateSpec(quick_template_);
        const char* cur_tpl_lbl = uiText(en, cur_spec.zh_label, cur_spec.en_label);
        const float combo_w = std::min(210.0f * scale, std::max(140.0f * scale, avail_w * 0.24f));
        ImGui::SetNextItemWidth(combo_w);
        if (ImGui::BeginCombo("##QuickTplCombo", cur_tpl_lbl)) {
            for (const auto& sp : kQuickTemplates) {
                const bool sel = (sp.tpl == quick_template_);
                if (ImGui::Selectable(uiText(en, sp.zh_label, sp.en_label), sel)) {
                    quick_template_ = sp.tpl;
                    quick_amount_ = sp.default_amount;
                    quick_threshold_ = sp.default_threshold;
                    quick_freq_ = sp.default_freq;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        const auto& input_style = ImGui::GetStyle();
        const float quantity_width = ImGui::CalcTextSize("99999").x +
            2.0f * input_style.FramePadding.x +
            2.0f * (ImGui::GetFrameHeight() + input_style.ItemInnerSpacing.x);

        const char* batch_lbl = uiText(en, "单批", "Batch");
        flowSameLineM3(ImGui::CalcTextSize(batch_lbl).x + 4.0f * scale + quantity_width, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", batch_lbl);
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(quantity_width);
        if (ImGui::InputInt("##QuickAmt", &quick_amount_, 1, 5)) {
            quick_amount_ = std::clamp(quick_amount_, 1, kMaxOrderAmount);
        }

        const char* thresh_lbl = uiText(en, "至多 (<=)", "At Most (<=)");
        flowSameLineM3(ImGui::CalcTextSize(thresh_lbl).x + 4.0f * scale + quantity_width, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", thresh_lbl);
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(quantity_width);
        if (ImGui::InputInt("##QuickThreshold", &quick_threshold_, 5, 20)) {
            quick_threshold_ = std::clamp(quick_threshold_, 0, 99999);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", uiText(en,
                                           "当成品可用库存至多 (<=) 该阈值时自动触发；设为 0 表示不附加库存上限条件",
                                           "Trigger automatically when available stock is at most (<=) this value; 0 disables threshold"));
        }

        const char* freq_lbl = uiText(en, "周期", "Cycle");
        const float freq_combo_w = 74.0f * scale;
        flowSameLineM3(ImGui::CalcTextSize(freq_lbl).x + 4.0f * scale + freq_combo_w, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", freq_lbl);
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(freq_combo_w);
        if (ImGui::BeginCombo("##QuickFreqCombo", frequencyLabel(quick_freq_, en))) {
            constexpr OrderFrequency kFreqs[] = {
                OrderFrequency::OneTime,
                OrderFrequency::Daily,
                OrderFrequency::Monthly,
                OrderFrequency::Seasonally,
                OrderFrequency::Yearly,
            };
            for (OrderFrequency f : kFreqs) {
                const bool sel = (f == quick_freq_);
                if (ImGui::Selectable(frequencyLabel(f, en), sel)) {
                    quick_freq_ = f;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        const char* create_lbl = uiText(en, "＋ 创建维持工单", "+ Create Standing Order");
        const float create_w = ImGui::CalcTextSize(create_lbl).x + (icons != nullptr ? 42.0f * scale : 20.0f * scale);
        flowSameLineM3(create_w, 10.0f * scale);
        bool create_clicked = false;
        if (icons != nullptr) {
            create_clicked = iconActionButton(create_lbl,
                                              IconId::Orders,
                                              create_lbl,
                                              true,
                                              palette.col_healthy,
                                              *icons,
                                              fonts,
                                              palette,
                                              scale,
                                              ImVec2(0.0f, ImGui::GetFrameHeight()));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                  ImVec4(palette.healthy.x * 0.42f + palette.surface_container.x * 0.58f,
                                         palette.healthy.y * 0.42f + palette.surface_container.y * 0.58f,
                                         palette.healthy.z * 0.42f + palette.surface_container.z * 0.58f,
                                         1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            create_clicked = ImGui::Button(create_lbl);
            ImGui::PopStyleColor(3);
        }
        if (create_clicked) {
            UiCommand cmd{};
            cmd.type = CommandType::CreateQuickWorkOrder;
            cmd.order_template = quick_template_;
            cmd.order_amount_total = static_cast<int16_t>(std::clamp(quick_amount_, 1, kMaxOrderAmount));
            cmd.order_threshold = std::clamp(quick_threshold_, 0, 99999);
            cmd.order_frequency = quick_freq_;
            out_commands.push_back(std::move(cmd));

            pending_focus_latest_ = true;
            highlight_min_order_id_ = max_seen_order_id_;
            feedback_msg_ = std::string(uiText(en, "已提交创建维持工单: ", "Submitted standing order: ")) + cur_tpl_lbl;
            feedback_expire_time_ = ImGui::GetTime() + 4.0;
        }
        if (ImGui::IsItemHovered() && !orders.has_appointed_manager) {
            ImGui::SetTooltip("%s", uiText(en,
                                           "提示：工单可先入队，但任命总管并配置办公桌后才会自动审批执行",
                                           "Note: orders can be queued now, but require an appointed manager with an office to validate"));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M3WorkOrders::renderQueuePane(float width,
                                   float height,
                                   float scale,
                                   const WorkOrdersSnapshot& orders,
                                   const ModConfig& config,
                                   const I18nManager& i18n,
                                   const ThemePalette& palette,
                                   const IconAtlas* icons,
                                   std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M3QueuePane",
                          ImVec2(width, height),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (visible_cards_.empty()) {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(palette.text_secondary,
                               "%s",
                               orders.orders.empty()
                                   ? uiText(en,
                                            "当前要塞尚无工单，可使用上方「快速维持」模板一键创建。",
                                            "No work orders yet. Use the Quick Standing bar above to create one.")
                                   : uiText(en,
                                            "当前筛选条件下没有匹配的工单。",
                                            "No work orders match the current filter."));
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            return;
        }

        // 建立车间 ID 查表映射与乐观队列位置映射
        std::unordered_map<int32_t, const WorkshopOptionInfo*> ws_map;
        ws_map.reserve(orders.workshops.size() * 2 + 1);
        for (const auto& ws : orders.workshops) {
            ws_map[ws.building_id] = &ws;
        }
        std::unordered_map<int32_t, int32_t> ordered_pos_map;
        ordered_pos_map.reserve(ordered_cards_.size() * 2 + 1);
        for (size_t i = 0; i < ordered_cards_.size(); ++i) {
            ordered_pos_map[ordered_cards_[i]->order_id] = static_cast<int32_t>(i);
        }

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * scale, 4.0f * scale));
        if (ImGui::BeginTable("##M3OrdersTable", 6, kOrdersTableFlags, ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(uiText(en, "序 / 调序", "# / Order"), ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
            ImGui::TableSetupColumn(uiText(en, "工单标题", "Work Order"), ImGuiTableColumnFlags_WidthStretch, 2.2f);
            ImGui::TableSetupColumn(uiText(en, "进度", "Progress"), ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
            ImGui::TableSetupColumn(uiText(en, "周期", "Cycle"), ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
            ImGui::TableSetupColumn(uiText(en, "状态与诊断", "Status & Diagnosis"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableSetupColumn(uiText(en, "绑定车间", "Workshop"), ImGuiTableColumnFlags_WidthFixed, 118.0f * scale);
            ImGui::TableHeadersRow();

            const int32_t total_queue_len = static_cast<int32_t>(ordered_cards_.size());

            for (size_t row_idx = 0; row_idx < visible_cards_.size(); ++row_idx) {
                const WorkOrderCard& order = *visible_cards_[row_idx];
                const bool is_selected = (order.order_id == selected_order_id_);
                const bool is_newly_highlighted =
                    (highlight_min_order_id_ >= 0 && order.order_id > highlight_min_order_id_);
                const bool is_drag_source = (drag_active_ && drag_order_id_ == order.order_id);

                ImGui::PushID(order.order_id);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, 28.0f * scale);

                if (is_selected) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                                           ImGui::ColorConvertFloat4ToU32(
                                               ImVec4(palette.accent_container.x,
                                                      palette.accent_container.y,
                                                      palette.accent_container.z,
                                                      0.86f)));
                } else if (is_newly_highlighted) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                                           ImGui::ColorConvertFloat4ToU32(
                                               ImVec4(palette.accent_primary.x * 0.22f + palette.surface_container.x * 0.78f,
                                                      palette.accent_primary.y * 0.22f + palette.surface_container.y * 0.78f,
                                                      palette.accent_primary.z * 0.22f + palette.surface_container.z * 0.78f,
                                                      0.80f)));
                }

                // 列 0: 优先级序号 + 拖拽抓手 + 上移/下移
                ImGui::TableSetColumnIndex(0);
                const int32_t display_pos = static_cast<int32_t>(row_idx);
                int32_t queue_idx = (order.queue_index >= 0) ? order.queue_index : display_pos;
                if (auto it = ordered_pos_map.find(order.order_id); it != ordered_pos_map.end()) {
                    queue_idx = it->second;
                }

                char idx_buf[24];
                std::snprintf(idx_buf, sizeof(idx_buf), "::%2d", queue_idx + 1);
                if (is_drag_source) {
                    ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);
                }
                ImGui::SmallButton(idx_buf);
                if (is_drag_source) {
                    ImGui::PopStyleColor(2);
                }
                if (ImGui::IsItemHovered() && !drag_active_) {
                    ImGui::SetTooltip("%s", uiText(en, "按住左键上下拖拽调整工单优先级", "Hold left-click and drag to reorder priority"));
                }
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f * scale) && !drag_active_) {
                    drag_active_ = true;
                    drag_order_id_ = order.order_id;
                    drag_start_queue_idx_ = queue_idx;
                    drag_hover_queue_idx_ = queue_idx;
                    selected_order_id_ = order.order_id;
                }

                ImGui::SameLine(0.0f, 3.0f * scale);
                ImGui::BeginDisabled(queue_idx <= 0);
                if (ImGui::SmallButton("↑")) {
                    const int32_t target = std::max(0, queue_idx - 1);
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = order.order_id;
                    cmd.order_target_index = target;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, order.order_id, target);
                    selected_order_id_ = order.order_id;
                }
                ImGui::EndDisabled();

                ImGui::SameLine(0.0f, 2.0f * scale);
                ImGui::BeginDisabled(queue_idx + 1 >= total_queue_len);
                if (ImGui::SmallButton("↓")) {
                    const int32_t target = std::min(total_queue_len - 1, queue_idx + 1);
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = order.order_id;
                    cmd.order_target_index = target;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, order.order_id, target);
                    selected_order_id_ = order.order_id;
                }
                ImGui::EndDisabled();

                // 列 1: 产物/车间 20x20 图标 + 工单标题（整行点击选中 + 拖拽目标探测）
                ImGui::TableSetColumnIndex(1);
                const std::string title_str = svToStr(
                    i18n.translateTerm(order.title.empty() ? std::string_view(order.raw_job_key)
                                                           : std::string_view(order.title),
                                       eff_mode));

                const ImVec2 row_min_screen = ImGui::GetCursorScreenPos();
                if (icons != nullptr) {
                    const float isz = 20.0f * scale;
                    const ImVec2 ip0(row_min_screen.x, row_min_screen.y + 1.0f * scale);
                    const ImVec2 ip1(ip0.x + isz, ip0.y + isz);
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(ip0, ip1, palette.col_surface, 2.0f * scale);
                    drawOrderSprite(dl,
                                    icons,
                                    resolveOrderSprite(order),
                                    ImVec2(ip0.x + 1.0f, ip0.y + 1.0f),
                                    ImVec2(ip1.x - 1.0f, ip1.y - 1.0f),
                                    palette.col_text_primary);
                    dl->AddRect(ip0, ip1, palette.col_outline_subtle, 2.0f * scale, 0, 1.0f);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + isz + 5.0f * scale);
                }
                if (ImGui::Selectable(title_str.c_str(),
                                      is_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                                      ImVec2(0.0f, 22.0f * scale))) {
                    selected_order_id_ = order.order_id;
                }
                if (scroll_to_selected_ && is_selected) {
                    ImGui::SetScrollHereY(0.35f);
                    scroll_to_selected_ = false;
                }

                // 在标题列检测左键拖拽启动或悬停目标
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f * scale) && !drag_active_) {
                    drag_active_ = true;
                    drag_order_id_ = order.order_id;
                    drag_start_queue_idx_ = queue_idx;
                    drag_hover_queue_idx_ = queue_idx;
                }
                if (drag_active_ && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                    drag_hover_queue_idx_ = queue_idx;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const float line_y = (queue_idx < drag_start_queue_idx_)
                        ? (row_min_screen.y - 2.0f * scale)
                        : (row_min_screen.y + 24.0f * scale);
                    dl->AddLine(ImVec2(row_min_screen.x - 86.0f * scale, line_y),
                                ImVec2(row_min_screen.x + width, line_y),
                                palette.col_accent_primary,
                                2.5f * scale);
                }

                if (ImGui::IsItemHovered() && !drag_active_) {
                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.accent_primary, "#%d %s", order.order_id, title_str.c_str());
                    if (!order.reaction_name.empty()) {
                        const std::string react_tr = svToStr(i18n.translateTerm(order.reaction_name, eff_mode));
                        ImGui::TextColored(palette.text_secondary, uiText(en, "反应配方: %s", "Reaction: %s"), react_tr.c_str());
                    }
                    if (!order.blocker_reason.empty()) {
                        ImGui::TextColored(palette.crisis, uiText(en, "根因: %s", "Cause: %s"), order.blocker_reason.c_str());
                    }
                    ImGui::TextDisabled("%s", uiText(en, "左键点击查看详情 · 上下拖拽调整队列优先级", "Click for details · Drag to reorder queue"));
                    ImGui::EndTooltip();
                }

                // 列 2: 进度条
                ImGui::TableSetColumnIndex(2);
                const int32_t eff_total = std::max<int32_t>(1, effectiveAmountTotal(order));
                const int32_t left = std::clamp<int32_t>(order.amount_left, 0, eff_total);
                const int32_t done = std::max<int32_t>(0, eff_total - left);
                const float frac = static_cast<float>(done) / static_cast<float>(eff_total);

                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float bar_w = std::max(46.0f * scale, ImGui::GetContentRegionAvail().x - 4.0f * scale);
                const float bar_h = 16.0f * scale;
                const ImU32 bar_col = (order.board_state == OrderBoardState::Blocked)
                    ? IM_COL32(0xC9, 0x7A, 0x6A, 255)
                    : ((order.board_state == OrderBoardState::Executing)
                        ? IM_COL32(0x88, 0xAD, 0x78, 255)
                        : IM_COL32(0xC6, 0x9C, 0x58, 255));
                drawProgressGauge(ImGui::GetWindowDrawList(),
                                  ImVec2(p0.x, p0.y + 3.0f * scale),
                                  ImVec2(p0.x + bar_w, p0.y + 3.0f * scale + bar_h),
                                  frac,
                                  bar_col,
                                  palette,
                                  scale);
                char prog_buf[32];
                std::snprintf(prog_buf, sizeof(prog_buf), "%d / %d", done, eff_total);
                const ImVec2 psz = ImGui::CalcTextSize(prog_buf);
                ImGui::GetWindowDrawList()->AddText(
                    ImVec2(p0.x + (bar_w - psz.x) * 0.5f, p0.y + 3.0f * scale + (bar_h - psz.y) * 0.5f),
                    palette.col_text_primary,
                    prog_buf);
                ImGui::Dummy(ImVec2(bar_w, bar_h + 4.0f * scale));

                // 列 3: 周期
                ImGui::TableSetColumnIndex(3);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%s", frequencyLabel(effectiveFrequency(order), en));

                // 列 4: 带语义图标的五态药丸 + 根因徽章
                ImGui::TableSetColumnIndex(4);
                const ImU32 st_col = boardStateColorU32(order.board_state, palette);
                const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
                ImVec2 pill_sz{};
                drawIconStatusPill(ImGui::GetWindowDrawList(),
                                   ImVec2(pill_pos.x, pill_pos.y + 1.0f * scale),
                                   boardStateIcon(order.board_state),
                                   icons,
                                   boardStateLabel(order.board_state, en),
                                   st_col,
                                   palette,
                                   scale,
                                   &pill_sz);
                ImGui::Dummy(ImVec2(pill_sz.x, pill_sz.y + 2.0f * scale));

                if (!order.blocker_reason.empty()) {
                    ImGui::SameLine(0.0f, 5.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    const ImVec4 reason_col = (order.board_state == OrderBoardState::Blocked)
                        ? palette.crisis
                        : palette.warning;
                    ImGui::TextColored(reason_col, "%s", order.blocker_reason.c_str());
                } else if (order.active_job_count > 0) {
                    ImGui::SameLine(0.0f, 5.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(palette.healthy, uiText(en, "%d 项制作中", "%d active"), order.active_job_count);
                }

                // 列 5: 绑定车间
                ImGui::TableSetColumnIndex(5);
                ImGui::AlignTextToFramePadding();
                const int32_t eff_ws_id = effectiveWorkshopId(order);
                if (eff_ws_id < 0) {
                    ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "任意同类", "Any matching"));
                } else {
                    std::string ws_lbl;
                    if (auto it = ws_map.find(eff_ws_id); it != ws_map.end()) {
                        ws_lbl = translateWorkshopName(*it->second, i18n, eff_mode);
                    } else if (!order.workshop_name.empty()) {
                        ws_lbl = svToStr(i18n.translateTerm(order.workshop_name, eff_mode));
                    } else {
                        ws_lbl = std::string(uiText(en, "车间 #", "Workshop #")) + std::to_string(eff_ws_id);
                    }
                    ImGui::TextColored(palette.text_primary, "%s", ws_lbl.c_str());
                }

                ImGui::PopID();
            }

            ImGui::EndTable();
        }
        ImGui::PopStyleVar();

        // 拖拽松手提交 ReorderWorkOrder；右键取消拖拽
        if (drag_active_) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                cancelDrag();
            } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (drag_order_id_ >= 0 &&
                    drag_hover_queue_idx_ >= 0 &&
                    drag_hover_queue_idx_ != drag_start_queue_idx_) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = drag_order_id_;
                    cmd.order_target_index = drag_hover_queue_idx_;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, drag_order_id_, drag_hover_queue_idx_);
                }
                cancelDrag();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M3WorkOrders::renderDetailPane(float width,
                                    float height,
                                    float scale,
                                    const WorkOrdersSnapshot& orders,
                                    const ModConfig& config,
                                    const I18nManager& i18n,
                                    const FontManager& fonts,
                                    const ThemePalette& palette,
                                    const IconAtlas* icons,
                                    std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container);
    if (ImGui::BeginChild("##M3DetailPane",
                          ImVec2(width, height),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_None)) {
        const WorkOrderCard* sel = nullptr;
        for (const WorkOrderCard* card : ordered_cards_) {
            if (card->order_id == selected_order_id_) {
                sel = card;
                break;
            }
        }
        if (sel == nullptr && !visible_cards_.empty()) {
            sel = visible_cards_.front();
            selected_order_id_ = sel->order_id;
        }

        if (sel == nullptr) {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en,
                                      "请从左侧选择一条工单，查看根因诊断、条件依赖与车间绑定配置。",
                                      "Select a work order on the left to inspect blockers, conditions, and workshop bindings."));
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            return;
        }

        const WorkOrderCard& order = *sel;
        const int16_t eff_total = effectiveAmountTotal(order);
        const OrderFrequency eff_freq = effectiveFrequency(order);
        const int32_t eff_ws_id = effectiveWorkshopId(order);
        const int32_t eff_max_ws = effectiveMaxWorkshops(order);
        const bool eff_susp = effectiveSuspended(order);

        if (draft_order_id_ != order.order_id || draft_order_gen_ != orders.orders_generation) {
            draft_order_id_ = order.order_id;
            draft_order_gen_ = orders.orders_generation;
            draft_amount_ = eff_total;
        }

        const std::string title_str = svToStr(
            i18n.translateTerm(order.title.empty() ? std::string_view(order.raw_job_key)
                                                   : std::string_view(order.title),
                               eff_mode));

        // 1) 顶部工单名片卡（产物/车间图标 + 标题 + 语义图标状态药丸 + 进度统计）
        {
            const ImVec2 hdr_p0 = ImGui::GetCursorScreenPos();
            const float card_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float pad = 8.0f * scale;
            const float sprite_sz = (icons != nullptr) ? (30.0f * scale) : 0.0f;

            ImGui::BeginGroup();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + pad * 0.75f);

            if (icons != nullptr) {
                const ImVec2 sp0 = ImGui::GetCursorScreenPos();
                const ImVec2 sp1(sp0.x + sprite_sz, sp0.y + sprite_sz);
                dl->AddRectFilled(sp0, sp1, palette.col_surface, 2.5f * scale);
                drawOrderSprite(dl,
                                icons,
                                resolveOrderSprite(order),
                                ImVec2(sp0.x + 2.0f * scale, sp0.y + 2.0f * scale),
                                ImVec2(sp1.x - 2.0f * scale, sp1.y - 2.0f * scale),
                                palette.col_text_primary);
                dl->AddRect(sp0, sp1, palette.col_brass_rim, 2.5f * scale, 0, 1.25f);
                ImGui::Dummy(ImVec2(sprite_sz, sprite_sz));
                ImGui::SameLine(0.0f, 8.0f * scale);
            }

            ImGui::BeginGroup();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(80.0f * scale, card_w - sprite_sz - pad * 3.0f));
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "#%d  %s", order.order_id, title_str.c_str());
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::PopTextWrapPos();

            const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
            ImVec2 pill_sz{};
            drawIconStatusPill(dl,
                               pill_pos,
                               boardStateIcon(order.board_state),
                               icons,
                               boardStateLabel(order.board_state, en),
                               boardStateColorU32(order.board_state, palette),
                               palette,
                               scale,
                               &pill_sz);
            ImGui::Dummy(pill_sz);

            char kpi_buf[96];
            std::snprintf(kpi_buf,
                          sizeof(kpi_buf),
                          uiText(en, "进行中: %d · 挂起: %d · 剩余: %d", "Active: %d · Suspended: %d · Left: %d"),
                          order.active_job_count,
                          order.suspended_job_count,
                          static_cast<int>(order.amount_left));
            flowSameLineM3(ImGui::CalcTextSize(kpi_buf).x + pad, 8.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", kpi_buf);

            if (!order.reaction_name.empty()) {
                const std::string react_tr = svToStr(i18n.translateTerm(order.reaction_name, eff_mode));
                ImGui::TextColored(palette.text_secondary, uiText(en, "反应配方: %s", "Reaction: %s"), react_tr.c_str());
            }
            ImGui::EndGroup();
            ImGui::Dummy(ImVec2(0.0f, pad * 0.6f));
            ImGui::EndGroup();

            const ImVec2 hdr_p1(hdr_p0.x + card_w, std::max(hdr_p0.y + 44.0f * scale, ImGui::GetItemRectMax().y));
            dl->AddRect(hdr_p0, hdr_p1, palette.col_outline_subtle, palette.radius_card, 0, 1.0f);
            dl->AddLine(ImVec2(hdr_p0.x + 2.0f, hdr_p0.y + 1.0f),
                        ImVec2(hdr_p1.x - 2.0f, hdr_p0.y + 1.0f),
                        palette.col_brass_rim,
                        1.0f);
        }

        // 2) 根因诊断提示条（使用 calloutBanner 高亮呈现）
        if (order.board_state == OrderBoardState::Blocked ||
            order.board_state == OrderBoardState::Unvalidated ||
            !order.blocker_reason.empty()) {
            ImGui::Spacing();
            const bool is_blocked = (order.board_state == OrderBoardState::Blocked);
            const std::string diag_text = !order.blocker_reason.empty()
                ? (std::string(blockerKindLabel(order.blocker_kind, en)) + " — " + order.blocker_reason)
                : std::string(blockerKindLabel(order.blocker_kind, en));
            if (icons != nullptr) {
                calloutBanner("##M3DetailBlocker",
                              is_blocked ? AlertSeverity::Crisis : AlertSeverity::Warning,
                              is_blocked ? IconId::AlertCrisis : IconId::AlertWarning,
                              diag_text.c_str(),
                              *icons,
                              fonts,
                              palette,
                              scale);
            } else {
                const ImVec4 accent = is_blocked ? palette.crisis : palette.warning;
                const ImU32 accent_u32 = ImGui::ColorConvertFloat4ToU32(accent);
                const ImVec2 box_p0 = ImGui::GetCursorScreenPos();
                const float box_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
                const ImVec2 txt_sz = ImGui::CalcTextSize(diag_text.c_str(), nullptr, false, box_w - 22.0f * scale);
                const float box_h = std::max(40.0f * scale, txt_sz.y + 26.0f * scale);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 box_p1(box_p0.x + box_w, box_p0.y + box_h);
                dl->AddRectFilled(box_p0,
                                  box_p1,
                                  ImGui::ColorConvertFloat4ToU32(
                                      ImVec4(accent.x * 0.18f + palette.surface_container_low.x * 0.82f,
                                             accent.y * 0.18f + palette.surface_container_low.y * 0.82f,
                                             accent.z * 0.18f + palette.surface_container_low.z * 0.82f,
                                             0.95f)),
                                  3.5f * scale);
                dl->AddRectFilled(box_p0,
                                  ImVec2(box_p0.x + 4.0f * scale, box_p1.y),
                                  accent_u32,
                                  3.5f * scale,
                                  ImDrawFlags_RoundCornersLeft);
                dl->AddRect(box_p0, box_p1, accent_u32, 3.5f * scale, 0, 1.0f);

                dl->AddText(ImVec2(box_p0.x + 10.0f * scale, box_p0.y + 4.0f * scale),
                            accent_u32,
                            blockerKindLabel(order.blocker_kind, en));
                dl->AddText(ImGui::GetFont(),
                            ImGui::GetFontSize(),
                            ImVec2(box_p0.x + 10.0f * scale, box_p0.y + 20.0f * scale),
                            palette.col_text_primary,
                            diag_text.c_str(),
                            nullptr,
                            box_w - 18.0f * scale);
                ImGui::Dummy(ImVec2(box_w, box_h + 2.0f * scale));
            }
        }

        ImGui::Separator();

        // 3) 数量与周期调整 (SetWorkOrderAmountAndFreq)
        auto emitAmountFreq = [&](int32_t new_amt, OrderFrequency new_freq, bool allow_zero = false) {
            const int32_t min_amt = allow_zero ? 0 : 1;
            const int16_t clamped = static_cast<int16_t>(std::clamp(new_amt, min_amt, kMaxOrderAmount));
            draft_amount_ = clamped;
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderAmountAndFreq;
            cmd.order_id = order.order_id;
            cmd.order_amount_total = clamped;
            cmd.order_frequency = new_freq;
            out_commands.push_back(std::move(cmd));
            pending_amount_freq_[order.order_id] = PendingAmountFreq{clamped, new_freq};
        };

        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "批量与循环周期", "Batch Size & Cycle"));
        ImGui::BeginDisabled(eff_total <= 0);
        if (ImGui::SmallButton("-5")) { emitAmountFreq(eff_total - 5, eff_freq); }
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("-1")) { emitAmountFreq(eff_total - 1, eff_freq); }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(72.0f * scale);
        ImGui::InputInt("##DetailAmt", &draft_amount_, 0, 0);
        if (ImGui::IsItemDeactivatedAfterEdit() && draft_amount_ != eff_total) {
            emitAmountFreq(draft_amount_, eff_freq);
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("+1")) { emitAmountFreq(eff_total + 1, eff_freq); }
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("+5")) { emitAmountFreq(eff_total + 5, eff_freq); }

        const float same_line_rem =
            (ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) - ImGui::GetItemRectMax().x - 8.0f * scale;
        if (same_line_rem >= 80.0f * scale) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::SetNextItemWidth(std::min(108.0f * scale, same_line_rem));
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "周期:", "Cycle:"));
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::SetNextItemWidth(108.0f * scale);
        }
        if (ImGui::BeginCombo("##DetailFreq", frequencyLabel(eff_freq, en))) {
            constexpr OrderFrequency kFreqs[] = {
                OrderFrequency::OneTime,
                OrderFrequency::Daily,
                OrderFrequency::Monthly,
                OrderFrequency::Seasonally,
                OrderFrequency::Yearly,
            };
            for (OrderFrequency f : kFreqs) {
                const bool s = (f == eff_freq);
                if (ImGui::Selectable(frequencyLabel(f, en), s)) {
                    if (f != eff_freq) {
                        emitAmountFreq(eff_total, f, true);
                    }
                }
                if (s) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        ImGui::Spacing();

        // 4) 车间绑定与并发上限 (SetWorkOrderWorkshop + FocusCoord)
        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "车间绑定与并发上限", "Workshop Binding & Concurrency"));

        std::unordered_map<int32_t, const WorkshopOptionInfo*> ws_by_id;
        ws_by_id.reserve(orders.workshops.size() * 2 + 1);
        for (const auto& ws : orders.workshops) {
            ws_by_id[ws.building_id] = &ws;
        }

        auto emitWorkshopBind = [&](int32_t ws_id, int32_t max_ws) {
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderWorkshop;
            cmd.order_id = order.order_id;
            cmd.workshop_id = ws_id;
            cmd.max_workshops = std::clamp(max_ws, 0, 50);
            out_commands.push_back(std::move(cmd));
            pending_workshop_[order.order_id] = PendingWorkshopBind{ws_id, cmd.max_workshops};
        };

        const char* any_ws_lbl = uiText(en, "任意同类车间 (-1)", "Any Matching Workshop (-1)");
        std::string current_ws_preview = any_ws_lbl;
        WorldCoord bound_ws_coord = order.workshop_pos;
        if (eff_ws_id >= 0) {
            if (auto it = ws_by_id.find(eff_ws_id); it != ws_by_id.end()) {
                current_ws_preview = formatWorkshopOptionLabel(*it->second, i18n, eff_mode);
                if (it->second->pos.valid()) {
                    bound_ws_coord = it->second->pos;
                }
            } else if (!order.workshop_name.empty()) {
                current_ws_preview = svToStr(i18n.translateTerm(order.workshop_name, eff_mode)) +
                                     " (#" + std::to_string(eff_ws_id) + ")";
            } else {
                current_ws_preview = std::string(uiText(en, "已绑定车间 #", "Bound Workshop #")) +
                                     std::to_string(eff_ws_id) + uiText(en, " (已失效)", " (Missing)");
            }
        }

        const bool can_focus_ws = (eff_ws_id >= 0 && bound_ws_coord.valid());
        const float focus_btn_w = can_focus_ws ? (66.0f * scale) : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f * scale, ImGui::GetContentRegionAvail().x - focus_btn_w - (can_focus_ws ? 6.0f * scale : 0.0f)));
        if (ImGui::BeginCombo("##DetailWorkshop", current_ws_preview.c_str())) {
            const bool any_sel = (eff_ws_id < 0);
            if (ImGui::Selectable(any_ws_lbl, any_sel)) {
                if (eff_ws_id != -1) {
                    emitWorkshopBind(-1, eff_max_ws);
                }
            }
            if (any_sel) {
                ImGui::SetItemDefaultFocus();
            }

            if (order.compatible_workshop_ids.empty()) {
                ImGui::TextDisabled("%s", uiText(en, "  (当前未建造同类完工车间)", "  (No compatible built workshops)"));
            } else {
                for (int32_t cid : order.compatible_workshop_ids) {
                    auto it = ws_by_id.find(cid);
                    if (it == ws_by_id.end()) {
                        continue;
                    }
                    const std::string opt_lbl = formatWorkshopOptionLabel(*it->second, i18n, eff_mode);
                    const bool is_cur = (eff_ws_id == cid);
                    if (ImGui::Selectable(opt_lbl.c_str(), is_cur)) {
                        if (eff_ws_id != cid) {
                            emitWorkshopBind(cid, eff_max_ws);
                        }
                    }
                    if (is_cur) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
            }
            ImGui::EndCombo();
        }
        if (can_focus_ws) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (ImGui::Button(uiText(en, "定位车间", "Focus"), ImVec2(focus_btn_w, 0.0f))) {
                emitFocusCoord(bound_ws_coord, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uiText(en, "跳转视角至该车间 (%d, %d, Z:%d)", "Focus camera on workshop (%d, %d, Z:%d)"),
                                  bound_ws_coord.x, bound_ws_coord.y, bound_ws_coord.z);
            }
        }

        // 并发上限控制
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "并发上限:", "Max Workshops:"));
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::BeginDisabled(eff_max_ws <= 0);
        if (ImGui::SmallButton("-##MaxWs")) {
            emitWorkshopBind(eff_ws_id, std::max(0, eff_max_ws - 1));
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (eff_max_ws <= 0) {
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "不限 (0)", "Unlimited (0)"));
        } else {
            ImGui::TextColored(palette.text_primary, uiText(en, "%d 座车间", "%d workshops"), eff_max_ws);
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("+##MaxWs")) {
            emitWorkshopBind(eff_ws_id, std::min(50, eff_max_ws + 1));
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", uiText(en,
                                           "限制同时承接本工单的最大车间数；0 表示不限制",
                                           "Limit how many workshops run this order simultaneously; 0 = unlimited"));
        }

        ImGui::Spacing();
        ImGui::Separator();

        // 5) 快捷操作按钮行（流式换行，窄屏绝不裁切删除按钮）
        const bool has_jobs = (order.active_job_count + order.suspended_job_count > 0);
        const char* susp_lbl = eff_susp ? uiText(en, "恢复任务", "Resume Jobs") : uiText(en, "挂起任务", "Suspend Jobs");
        ImGui::BeginDisabled(!has_jobs);
        if (ImGui::Button(susp_lbl)) {
            const bool next_susp = !eff_susp;
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderJobsSuspended;
            cmd.order_id = order.order_id;
            cmd.bool_arg = next_susp;
            out_commands.push_back(std::move(cmd));
            pending_suspended_[order.order_id] = next_susp;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", has_jobs
                                  ? uiText(en, "挂起或恢复该工单当前关联到车间的进行中任务", "Suspend or resume active workshop jobs for this order")
                                  : uiText(en, "当前尚无关联车间任务可挂起/恢复", "No active workshop jobs to suspend or resume"));
        }

        const char* recheck_lbl = uiText(en, "重验条件", "Recheck");
        flowSameLineM3(ImGui::CalcTextSize(recheck_lbl).x + 16.0f * scale, 5.0f * scale);
        if (ImGui::Button(recheck_lbl)) {
            UiCommand cmd{};
            cmd.type = CommandType::RecheckWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            feedback_msg_ = std::string(uiText(en, "已触发工单 #", "Recheck requested for order #")) +
                            std::to_string(order.order_id) + uiText(en, " 重新核验条件", "");
            feedback_expire_time_ = ImGui::GetTime() + 3.0;
        }

        const char* dup_lbl = uiText(en, "复制工单", "Duplicate");
        flowSameLineM3(ImGui::CalcTextSize(dup_lbl).x + 16.0f * scale, 5.0f * scale);
        if (ImGui::Button(dup_lbl)) {
            UiCommand cmd{};
            cmd.type = CommandType::DuplicateWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            pending_focus_latest_ = true;
            highlight_min_order_id_ = max_seen_order_id_;
            feedback_msg_ = std::string(uiText(en, "已复制工单 #", "Duplicated order #")) +
                            std::to_string(order.order_id) + uiText(en, " 至队列末尾", " to queue end");
            feedback_expire_time_ = ImGui::GetTime() + 3.0;
        }

        const char* del_lbl = uiText(en, "删除工单", "Delete");
        flowSameLineM3(ImGui::CalcTextSize(del_lbl).x + 16.0f * scale, 8.0f * scale);
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(palette.crisis.x * 0.28f + palette.surface_container_low.x * 0.72f,
                                     palette.crisis.y * 0.28f + palette.surface_container_low.y * 0.72f,
                                     palette.crisis.z * 0.28f + palette.surface_container_low.z * 0.72f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImVec4(palette.crisis.x * 0.45f + palette.surface_container_low.x * 0.55f,
                                     palette.crisis.y * 0.45f + palette.surface_container_low.y * 0.55f,
                                     palette.crisis.z * 0.45f + palette.surface_container_low.z * 0.55f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        if (ImGui::Button(del_lbl)) {
            UiCommand cmd{};
            cmd.type = CommandType::DeleteWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            pending_deleted_ids_.insert(order.order_id);
            selected_order_id_ = -1;
        }
        ImGui::PopStyleColor(3);

        ImGui::Spacing();
        ImGui::Separator();

        // 6) 物品库存条件自然语言卡片（带状态与物品小图标）
        ImGui::TextColored(palette.accent_primary, uiText(en, "物品库存条件 (%zu)", "Item Conditions (%zu)"), order.item_conditions.size());
        if (order.item_conditions.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "  无物品库存条件（满足周期即直接派单）", "  No item conditions (runs whenever cycle triggers)"));
        } else {
            for (size_t i = 0; i < order.item_conditions.size(); ++i) {
                const auto& cond = order.item_conditions[i];
                const std::string desc = formatConditionNatural(cond, i18n, eff_mode);
                const bool evaluated = (cond.current_stock >= 0);
                const ImU32 cond_col = !evaluated
                    ? palette.col_info
                    : (cond.satisfied_hint ? palette.col_healthy : palette.col_warning);

                const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                const float cw = std::max(100.0f * scale, ImGui::GetContentRegionAvail().x);
                const float ch = 28.0f * scale;
                const ImVec2 cp1(cp0.x + cw, cp0.y + ch);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                drawCardSection(dl, cp0, cp1, palette, scale, false);
                dl->AddRect(cp0, cp1, cond_col, std::min(palette.radius_card, ch * 0.5f), 0, 1.0f);

                const ImVec2 icon_center(cp0.x + 12.0f * scale, cp0.y + ch * 0.5f);
                if (!evaluated) {
                    if (icons != nullptr) {
                        const float ssz = 12.0f * scale;
                        icons->drawIcon(dl,
                                        IconId::AlertInfo,
                                        ImVec2(icon_center.x - ssz * 0.5f, icon_center.y - ssz * 0.5f),
                                        ImVec2(icon_center.x + ssz * 0.5f, icon_center.y + ssz * 0.5f),
                                        palette.col_info);
                    } else {
                        dl->AddCircleFilled(icon_center, 4.0f * scale, palette.col_info);
                    }
                } else if (cond.satisfied_hint) {
                    drawVectorCheck(dl, icon_center, 9.0f * scale, palette.col_healthy, 2.0f * scale);
                } else {
                    if (icons != nullptr) {
                        const float ssz = 12.0f * scale;
                        icons->drawIcon(dl,
                                        IconId::AlertWarning,
                                        ImVec2(icon_center.x - ssz * 0.5f, icon_center.y - ssz * 0.5f),
                                        ImVec2(icon_center.x + ssz * 0.5f, icon_center.y + ssz * 0.5f),
                                        palette.col_warning);
                    } else {
                        dl->AddCircleFilled(icon_center, 4.0f * scale, palette.col_warning);
                    }
                }

                float text_start_x = cp0.x + 22.0f * scale;
                if (icons != nullptr) {
                    const float isz = 16.0f * scale;
                    const float iy = cp0.y + (ch - isz) * 0.5f;
                    drawOrderSprite(dl,
                                    icons,
                                    resolveConditionItemSprite(cond),
                                    ImVec2(text_start_x, iy),
                                    ImVec2(text_start_x + isz, iy + isz),
                                    palette.col_text_primary);
                    text_start_x += isz + 5.0f * scale;
                }

                char stock_buf[64];
                if (evaluated) {
                    std::snprintf(stock_buf,
                                  sizeof(stock_buf),
                                  uiText(en, "可用 %d · %s", "Avail %d · %s"),
                                  cond.current_stock,
                                  cond.satisfied_hint
                                      ? uiText(en, "预计满足", "Likely Met")
                                      : uiText(en, "等待中", "Waiting"));
                } else {
                    std::snprintf(stock_buf, sizeof(stock_buf), "%s", uiText(en, "待核验", "Pending"));
                }
                const ImVec2 ssz = ImGui::CalcTextSize(stock_buf);
                dl->AddText(ImVec2(cp0.x + cw - ssz.x - 8.0f * scale, cp0.y + (ch - ssz.y) * 0.5f),
                            cond_col,
                            stock_buf);

                const float text_max_w = std::max(40.0f * scale, (cp0.x + cw - ssz.x - 14.0f * scale) - text_start_x);
                dl->PushClipRect(ImVec2(text_start_x, cp0.y),
                                 ImVec2(text_start_x + text_max_w, cp0.y + ch),
                                 true);
                const ImVec2 dsz = ImGui::CalcTextSize(desc.c_str());
                dl->AddText(ImVec2(text_start_x, cp0.y + (ch - dsz.y) * 0.5f),
                            palette.col_text_primary,
                            desc.c_str());
                dl->PopClipRect();

                ImGui::InvisibleButton((std::string("##CondCard") + std::to_string(i)).c_str(), ImVec2(cw, ch));
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.accent_primary, "%s", desc.c_str());
                    if (!cond.summary.empty()) {
                        const std::string rule_sum = en ? normalizeConditionSummaryEn(cond.summary) : cond.summary;
                        ImGui::TextColored(palette.text_secondary, uiText(en, "规则摘要: %s", "Rule: %s"), rule_sum.c_str());
                    }
                    if (evaluated) {
                        ImGui::Text(uiText(en, "当前快照可用存量: %d", "Available stock (snapshot): %d"), cond.current_stock);
                        ImGui::Text(uiText(en, "快照预估: %s", "Estimate: %s"),
                                    cond.satisfied_hint ? uiText(en, "条件满足", "Met") : uiText(en, "条件未满足", "Not Met"));
                        ImGui::TextColored(palette.text_secondary, "%s",
                                           uiText(en,
                                                  "可用量排除任务占用、携带中等暂不可用物品，可能低于顶部储备数。",
                                                  "Excludes in-use or carried items; may be lower than total stocks."));
                        ImGui::TextColored(palette.text_secondary, "%s",
                                           uiText(en,
                                                  "实际派单由游戏引擎按工单周期核验。",
                                                  "Actual dispatch is checked by the game engine each cycle."));
                    } else {
                        ImGui::TextColored(palette.info, "%s", uiText(en, "判定状态: 待核验", "Status: Pending"));
                        ImGui::TextColored(palette.text_secondary, "%s",
                                           uiText(en,
                                                  "复杂条件由游戏引擎在周期核验时判定",
                                                  "Complex conditions are evaluated by the game engine each cycle"));
                    }
                    ImGui::EndTooltip();
                }
            }
        }

        ImGui::Spacing();

        // 7) 前置工单依赖链
        ImGui::TextColored(palette.accent_primary, uiText(en, "前置工单依赖链 (%zu)", "Order Dependencies (%zu)"), order.order_dependencies.size());
        if (order.order_dependencies.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "  无前置工单依赖", "  No prerequisite orders"));
        } else {
            for (size_t i = 0; i < order.order_dependencies.size(); ++i) {
                const auto& dep = order.order_dependencies[i];
                const std::string target_tr = svToStr(i18n.translateTerm(dep.target_title, eff_mode));
                const ImVec4 dep_col = dep.satisfied ? palette.healthy : palette.warning;
                char dep_buf[256];
                std::snprintf(dep_buf, sizeof(dep_buf),
                              "└─ #%d %s [%s · %s]##Dep%zu",
                              dep.target_order_id,
                              target_tr.empty() ? uiText(en, "前置工单", "Prerequisite") : target_tr.c_str(),
                              dep.require_completed
                                  ? uiText(en, "需完成", "Completed")
                                  : uiText(en, "需激活", "Active"),
                              dep.satisfied
                                  ? uiText(en, "已满足", "Met")
                                  : uiText(en, "等待中", "Waiting"),
                              i);
                ImGui::PushStyleColor(ImGuiCol_Text, dep_col);
                if (ImGui::Selectable(dep_buf, false)) {
                    if (dep.target_order_id >= 0) {
                        selected_order_id_ = dep.target_order_id;
                        scroll_to_selected_ = true;
                    }
                }
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip(uiText(en, "点击跳转选中前置工单 #%d", "Click to select prerequisite order #%d"),
                                      dep.target_order_id);
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

bool M3WorkOrders::render(const ImVec2& display_size,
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

    // 严格遵守安全边距：顶部 top_bar_h + 8*scale，底部按 bottom_reserve 避让现代底坞或原版工具栏
    const float margin_x = std::min(14.0f * scale, std::max(0.0f, (display_size.x - 160.0f) * 0.5f));
    const float win_x = margin_x;
    const float win_y = top_bar_h + 8.0f * scale;
    const float win_w = std::max(160.0f, display_size.x - win_x * 2.0f);
    // 非接管模式保留 1px 缝隙防止 HudRect 右下边界包含判定触及原版底栏
    const float bottom_guard = std::max(0.0f, bottom_reserve) + (snapshot.ui_takeover_active ? 0.0f : 1.0f);
    const float win_h = std::max(80.0f, display_size.y - win_y - bottom_guard);

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiWorkOrders", nullptr, kOrdersWindowFlags)) {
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
        const ScopedM3En en_guard(en);
        const auto& orders_ptr = snapshot.orders;

        // 1) 顶部标题（配 IconId::Orders） + 管理员状态徽章 + 关闭按钮
        const char* close_label = uiText(en, "× 关闭", "× Close");
        const float close_w = ImGui::CalcTextSize(close_label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float hdr_row_y = ImGui::GetCursorPosY();

        if (icons != nullptr) {
            const float isz = 20.0f * scale;
            const ImVec2 ip0 = ImGui::GetCursorScreenPos();
            const float iy = ip0.y + std::max(0.0f, (ImGui::GetFrameHeight() - isz) * 0.5f);
            icons->drawIcon(ImGui::GetWindowDrawList(),
                            IconId::Orders,
                            ImVec2(ip0.x, iy),
                            ImVec2(ip0.x + isz, iy + isz),
                            palette.col_text_primary);
            ImGui::Dummy(ImVec2(isz, ImGui::GetFrameHeight()));
            ImGui::SameLine(0.0f, 7.0f * scale);
        }

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "工单与车间流水线", "Work Orders"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        std::string mgr_pill_text;
        ImU32 mgr_pill_col = palette.col_healthy;
        bool mgr_rendered_top = false;
        auto drawMgrPill = [&]() {
            if (icons != nullptr) {
                const float nsz = 16.0f * scale;
                const ImVec2 np0 = ImGui::GetCursorScreenPos();
                const float ny = np0.y + std::max(0.0f, (ImGui::GetFrameHeight() - nsz) * 0.5f);
                icons->drawItemZoneIcon(ImGui::GetWindowDrawList(),
                                        ItemZoneSpriteId::NobleManager,
                                        ImVec2(np0.x, ny),
                                        ImVec2(np0.x + nsz, ny + nsz),
                                        IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(nsz, ImGui::GetFrameHeight()));
                ImGui::SameLine(0.0f, 4.0f * scale);
            }
            const ImVec2 badge_pos = ImGui::GetCursorScreenPos();
            ImVec2 badge_sz{};
            drawStatusPill(ImGui::GetWindowDrawList(),
                           ImVec2(badge_pos.x, badge_pos.y + 2.0f * scale),
                           mgr_pill_text.c_str(),
                           mgr_pill_col,
                           palette,
                           scale,
                           &badge_sz);
            ImGui::Dummy(badge_sz);
        };

        if (orders_ptr != nullptr) {
            const WorkOrdersSnapshot& orders = *orders_ptr;
            syncOptimisticGeneration(orders.orders_generation, orders);

            if (!orders.has_appointed_manager) {
                mgr_pill_text = uiText(en,
                                       "未任命总管（管理员）— 工单无法自动审批",
                                       "No Manager Appointed — Orders Cannot Auto-Validate");
                mgr_pill_col = palette.col_crisis;
            } else if (!orders.manager_has_office) {
                std::string mgr_tr = orders.manager_name.empty()
                    ? std::string(uiText(en, "总管", "Manager"))
                    : svToStr(i18n.translateTerm(orders.manager_name, eff_mode));
                mgr_pill_text = mgr_tr + uiText(en, " 缺少办公桌椅（审批受限）", " missing office (validation limited)");
                mgr_pill_col = palette.col_warning;
            } else {
                std::string mgr_tr = orders.manager_name.empty()
                    ? std::string(uiText(en, "总管", "Manager"))
                    : svToStr(i18n.translateTerm(orders.manager_name, eff_mode));
                mgr_pill_text = std::string(uiText(en, "总管: ", "Manager: ")) + mgr_tr +
                                uiText(en, " · 办公桌就绪", " · Office Ready");
                mgr_pill_col = palette.col_healthy;
            }

            const float header_right_limit = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - close_w - 10.0f * scale;
            const float est_pill_w = ImGui::CalcTextSize(mgr_pill_text.c_str()).x + (icons != nullptr ? 34.0f * scale : 16.0f * scale);
            if (ImGui::GetItemRectMax().x + 12.0f * scale + est_pill_w <= header_right_limit) {
                ImGui::SameLine(0.0f, 12.0f * scale);
                drawMgrPill();
                mgr_rendered_top = true;
            }
        }

        // 右上角关闭按钮（固定留在顶行右侧）
        const float close_x = ImGui::GetWindowContentRegionMax().x - close_w;
        ImGui::SetCursorPos(ImVec2(std::max(ImGui::GetCursorPosX(), close_x), hdr_row_y));
        if (ImGui::Button(close_label)) {
            setOpen(false);
        }

        if (orders_ptr != nullptr && !mgr_rendered_top && !mgr_pill_text.empty()) {
            drawMgrPill();
        }

        ImGui::Separator();

        if (orders_ptr == nullptr) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "正在同步要塞工单与车间快照...", "Syncing work orders snapshot..."));
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            return rendered;
        }

        const WorkOrdersSnapshot& orders = *orders_ptr;

        // 2) 五态带图标筛选胶囊 + 搜索框（全流式自动换行）
        auto stateFilterPill = [&](const char* name, int32_t count, StateFilter target, IconId icon, bool first) {
            const bool active = (state_filter_ == target);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s %d", name, static_cast<int>(count));
            const float chip_w = calcFilterChipWidthM3(buf, icons != nullptr && icon != IconId::Count, scale);
            if (!first) {
                flowSameLineM3(chip_w, 4.0f * scale);
            }
            if (filterChip(buf, buf, active, palette, scale, icon, icons)) {
                state_filter_ = target;
            }
        };

        stateFilterPill(uiText(en, "全部", "All"), orders.total_orders, StateFilter::All, IconId::Orders, true);
        stateFilterPill(uiText(en, "执行中", "Active"), orders.executing_count, StateFilter::Executing, IconId::Play, false);
        stateFilterPill(uiText(en, "排队中", "Queued"), orders.queued_count, StateFilter::Queued, IconId::SpeedFast, false);
        stateFilterPill(uiText(en, "生产受阻", "Blocked"), orders.blocked_count, StateFilter::Blocked, IconId::AlertCrisis, false);
        stateFilterPill(uiText(en, "等待条件", "Waiting"), orders.waiting_count, StateFilter::WaitingCondition, IconId::Pause, false);
        stateFilterPill(uiText(en, "未审批", "Unchecked"), orders.unvalidated_count, StateFilter::Unvalidated, IconId::AlertWarning, false);

        // 搜索框靠右或折行
        const float search_w = std::min(200.0f * scale, std::max(120.0f * scale, win_w * 0.18f));
        const float clear_extra = (search_buf_[0] != '\0') ? (26.0f * scale) : 0.0f;
        const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        const float rem_after_pills = win_right - ImGui::GetItemRectMax().x;
        if (rem_after_pills >= search_w + clear_extra + 16.0f * scale) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - search_w - clear_extra);
        }
        ImGui::SetNextItemWidth(search_w);
        ImGui::InputTextWithHint("##M3Search",
                                 uiText(en, "搜索工单/车间/根因/拼音...", "Search orders / workshop / cause..."),
                                 search_buf_,
                                 sizeof(search_buf_));
        if (search_buf_[0] != '\0') {
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::SmallButton("×##ClearSearch")) {
                search_buf_[0] = '\0';
            }
        }

        // 2.5) 存在受阻或未审批工单时，顶部展示醒目 calloutBanner 汇总阻塞根因
        if (orders.blocked_count > 0 || orders.unvalidated_count > 0) {
            bool has_mgr = (!orders.has_appointed_manager || !orders.manager_has_office);
            bool has_ws = false;
            bool has_labor = false;
            bool has_susp = false;
            bool has_reag = false;
            for (const auto& o : orders.orders) {
                if (pending_deleted_ids_.find(o.order_id) != pending_deleted_ids_.end()) {
                    continue;
                }
                switch (o.blocker_kind) {
                    case OrderBlockerKind::MissingManager:         has_mgr = true; break;
                    case OrderBlockerKind::MissingWorkshop:
                    case OrderBlockerKind::WorkshopProfileBlocked: has_ws = true; break;
                    case OrderBlockerKind::NoAssignedLaborer:      has_labor = true; break;
                    case OrderBlockerKind::JobsSuspended:          has_susp = true; break;
                    case OrderBlockerKind::MissingReagent:         has_reag = true; break;
                    case OrderBlockerKind::None:                   break;
                }
            }
            std::string causes;
            auto addCause = [&](const char* c) {
                if (!causes.empty()) {
                    causes += "/";
                }
                causes += c;
            };
            if (has_mgr)   addCause(uiText(en, "缺管理员", "Manager"));
            if (has_ws)    addCause(uiText(en, "车间受限", "Workshop"));
            if (has_labor) addCause(uiText(en, "缺工种", "Labor"));
            if (has_susp)  addCause(uiText(en, "任务挂起", "Suspended"));
            if (has_reag)  addCause(uiText(en, "缺原料", "Reagent"));

            std::string summary;
            if (orders.blocked_count > 0) {
                char sbuf[128];
                std::snprintf(sbuf,
                              sizeof(sbuf),
                              uiText(en, "%d 条工单生产受阻", "%d order(s) blocked"),
                              static_cast<int>(orders.blocked_count));
                summary = sbuf;
                if (orders.unvalidated_count > 0) {
                    char ubuf[64];
                    std::snprintf(ubuf,
                                  sizeof(ubuf),
                                  uiText(en, " · %d 条待审批", " · %d unvalidated"),
                                  static_cast<int>(orders.unvalidated_count));
                    summary += ubuf;
                }
            } else {
                char ubuf[128];
                std::snprintf(ubuf,
                              sizeof(ubuf),
                              uiText(en, "%d 条工单待总管审批", "%d order(s) awaiting validation"),
                              static_cast<int>(orders.unvalidated_count));
                summary = ubuf;
            }
            if (!causes.empty()) {
                summary += " · ";
                summary += causes;
            }

            const bool is_crisis = (orders.blocked_count > 0);
            const char* banner_act = (is_crisis && state_filter_ != StateFilter::Blocked)
                ? uiText(en, "筛选受阻", "Show Blocked")
                : ((!is_crisis && state_filter_ != StateFilter::Unvalidated)
                       ? uiText(en, "筛选未审批", "Show Unchecked")
                       : nullptr);
            if (icons != nullptr) {
                if (calloutBanner("##M3TopBlockerBanner",
                                  is_crisis ? AlertSeverity::Crisis : AlertSeverity::Warning,
                                  is_crisis ? IconId::AlertCrisis : IconId::AlertWarning,
                                  summary.c_str(),
                                  *icons,
                                  fonts,
                                  palette,
                                  scale,
                                  banner_act,
                                  false)) {
                    state_filter_ = is_crisis ? StateFilter::Blocked : StateFilter::Unvalidated;
                }
            } else {
                ImGui::TextColored(is_crisis ? palette.crisis : palette.warning, "! %s", summary.c_str());
            }
        }

        // 3) 快速维持模板创建条（7 大高频图文卡片 + 参数配置）
        renderQuickCreateBar(scale, orders, fonts, palette, icons, out_commands);

        // 即时操作反馈条
        if (!feedback_msg_.empty() && ImGui::GetTime() < feedback_expire_time_) {
            ImGui::TextColored(palette.healthy, "● %s", feedback_msg_.c_str());
        } else if (!feedback_msg_.empty()) {
            feedback_msg_.clear();
        }

        // 4) 构建按乐观顺序排列的工单列表与筛选结果
        ordered_cards_.clear();
        ordered_cards_.reserve(orders.orders.size());
        if (optimistic_order_ids_.empty()) {
            for (const auto& o : orders.orders) {
                if (pending_deleted_ids_.find(o.order_id) == pending_deleted_ids_.end()) {
                    ordered_cards_.push_back(&o);
                }
            }
        } else {
            std::unordered_map<int32_t, const WorkOrderCard*> by_id;
            by_id.reserve(orders.orders.size() * 2 + 1);
            for (const auto& o : orders.orders) {
                if (pending_deleted_ids_.find(o.order_id) == pending_deleted_ids_.end()) {
                    by_id[o.order_id] = &o;
                }
            }
            for (int32_t oid : optimistic_order_ids_) {
                if (auto it = by_id.find(oid); it != by_id.end()) {
                    ordered_cards_.push_back(it->second);
                    by_id.erase(it);
                }
            }
            for (const auto& o : orders.orders) {
                if (auto it = by_id.find(o.order_id); it != by_id.end()) {
                    ordered_cards_.push_back(it->second);
                }
            }
        }

        visible_cards_.clear();
        visible_cards_.reserve(ordered_cards_.size());
        const std::string_view needle(search_buf_);
        for (const WorkOrderCard* card : ordered_cards_) {
            bool match_state = true;
            switch (state_filter_) {
                case StateFilter::All:              match_state = true; break;
                case StateFilter::Executing:        match_state = (card->board_state == OrderBoardState::Executing); break;
                case StateFilter::Queued:           match_state = (card->board_state == OrderBoardState::Queued); break;
                case StateFilter::Blocked:          match_state = (card->board_state == OrderBoardState::Blocked); break;
                case StateFilter::WaitingCondition: match_state = (card->board_state == OrderBoardState::WaitingCondition); break;
                case StateFilter::Unvalidated:      match_state = (card->board_state == OrderBoardState::Unvalidated); break;
            }
            if (!match_state) {
                continue;
            }
            if (!needle.empty()) {
                const std::string_view title_src =
                    card->title.empty() ? std::string_view(card->raw_job_key)
                                        : std::string_view(card->title);
                const std::string_view title_tr = i18n.translateTerm(title_src, eff_mode);
                const std::string_view react_tr = i18n.translateTerm(card->reaction_name, eff_mode);
                const std::string_view ws_tr = i18n.translateTerm(card->workshop_name, eff_mode);
                const bool hit = matchesTextOrPinyin(title_tr, needle) ||
                                 matchesTextOrPinyin(card->title, needle) ||
                                 matchesTextOrPinyin(card->raw_job_key, needle) ||
                                 matchesTextOrPinyin(react_tr, needle) ||
                                 matchesTextOrPinyin(card->reaction_name, needle) ||
                                 matchesTextOrPinyin(ws_tr, needle) ||
                                 matchesTextOrPinyin(card->workshop_name, needle) ||
                                 matchesTextOrPinyin(card->blocker_reason, needle);
                if (!hit) {
                    continue;
                }
            }
            visible_cards_.push_back(card);
        }

        // 5) 响应式分栏：宽屏左右分栏，窄屏上下分栏
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const bool side_by_side = (avail.x >= 860.0f * scale);

        if (side_by_side) {
            const float body_h = std::max(200.0f * scale, avail.y - 4.0f * scale);
            const float gap = 8.0f * scale;
            const float detail_w = std::clamp(avail.x * 0.37f, 320.0f * scale, 480.0f * scale);
            const float queue_w = std::max(260.0f * scale, avail.x - detail_w - gap);
            renderQueuePane(queue_w, body_h, scale, orders, config, i18n, palette, icons, out_commands);
            ImGui::SameLine(0.0f, gap);
            renderDetailPane(detail_w, body_h, scale, orders, config, i18n, fonts, palette, icons, out_commands);
        } else {
            const float gap = ImGui::GetStyle().ItemSpacing.y;
            const float min_pane_h = 180.0f * scale;
            const float stacked_h = std::max(min_pane_h * 2.0f + gap, avail.y - 4.0f * scale);
            const float queue_h = std::max(min_pane_h, (stacked_h - gap) * 0.54f);
            const float detail_h = std::max(min_pane_h, stacked_h - gap - queue_h);
            renderQueuePane(avail.x, queue_h, scale, orders, config, i18n, palette, icons, out_commands);
            renderDetailPane(avail.x, detail_h, scale, orders, config, i18n, fonts, palette, icons, out_commands);
        }

    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

} // namespace modern_ui
