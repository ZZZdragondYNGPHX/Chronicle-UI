#include "m7_zones_burrows.h"

#include "bridge/viewport_projector.h"
#include "m8_inspector_stocks.h"
#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kM7WindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

constexpr ImGuiWindowFlags kM7PreviewCanvasFlags =
    ImGuiWindowFlags_NoInputs |
    ImGuiWindowFlags_NoBackground |
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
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

void pushPillColor(bool active, const ThemePalette& palette, int& pushed) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.accent_container);
        ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent_container);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);
        pushed = 4;
    } else {
        pushed = 0;
    }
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

void emitDeconstruct(int32_t building_id, std::vector<UiCommand>& out_commands) {
    if (building_id < 0) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::DeconstructBuilding;
    cmd.phase8.building_id = building_id;
    out_commands.push_back(std::move(cmd));
}

const IconAtlas& effectiveAtlas(const IconAtlas* icons) noexcept {
    static const IconAtlas kFallbackAtlas{};
    return (icons != nullptr) ? *icons : kFallbackAtlas;
}

ImU32 withAlphaCol(const ImVec4& c, float a) noexcept {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(a, 0.0f, 1.0f)));
}

void flowSameLineIfFits(float item_w, float gap_x, float max_screen_x) {
    const float next_x = ImGui::GetItemRectMax().x + gap_x;
    if (next_x + item_w <= max_screen_x) {
        ImGui::SameLine(0.0f, gap_x);
    }
}

// 带 items_zones_atlas 图标的紧凑胶囊筛选按钮（保持 widget_id 精确可定位）
bool spriteChipButton(const char* widget_id,
                      ItemZoneSpriteId sprite,
                      const char* label,
                      bool selected,
                      const IconAtlas& icons,
                      const FontManager& fonts,
                      const ThemePalette& pal,
                      float scale,
                      float fixed_width = 0.0f) {
    ImFont* font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.0f * scale);
    const char* text = (label != nullptr) ? label : "";
    const bool has_spr = (sprite != ItemZoneSpriteId::Count);
    const float icon_sz = 14.0f * scale;
    const float gap = (has_spr && text[0] != '\0') ? (4.0f * scale) : 0.0f;
    const float pad_x = 7.0f * scale;
    const ImVec2 txt_sz = (font != nullptr && text[0] != '\0')
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, text)
        : ImVec2(0.0f, font_sz);
    const float auto_w = pad_x * 2.0f + (has_spr ? icon_sz : 0.0f) + gap + txt_sz.x;
    const float chip_w = (fixed_width > 0.0f) ? fixed_width : auto_w;
    const float chip_h = std::max(22.0f * scale, std::max(icon_sz, txt_sz.y) + 6.0f * scale);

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
        const float bar_h = 2.0f * scale;
        dl->AddRectFilled(ImVec2(p0.x + 1.5f, p1.y - bar_h - 0.5f),
                          ImVec2(p1.x - 1.5f, p1.y - 0.5f),
                          pal.col_accent_primary,
                          0.0f);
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
        dl->PushClipRect(ImVec2(cx, p0.y), ImVec2(p1.x - pad_x * 0.5f, p1.y), true);
        dl->AddText(font, font_sz, ImVec2(cx, cy - txt_sz.y * 0.5f), fg, text);
        dl->PopClipRect();
    }
    return clicked;
}

// 17 大类储藏开关紧凑图文方格（左勾选态指示 + 类别图标 + 标签，保持原标签为 widget_id）
bool stockpileCategoryTile(const char* widget_id,
                           ItemZoneSpriteId sprite,
                           const char* label,
                           bool enabled,
                           const IconAtlas& icons,
                           const FontManager& fonts,
                           const ThemePalette& pal,
                           float scale,
                           float width) {
    ImFont* font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (12.0f * scale);
    const float tile_h = 26.0f * scale;

    const bool clicked = ImGui::InvisibleButton(widget_id, ImVec2(width, tile_h));
    const bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float r = pal.radius_control;

    const ImU32 bg = enabled
        ? (hovered ? pal.col_surface_highest : withAlphaCol(pal.healthy_container, 0.92f))
        : (hovered ? pal.col_surface_high : withAlphaCol(pal.surface_container_low, 0.85f));
    const ImU32 rim = enabled ? pal.col_healthy : (hovered ? pal.col_outline_strong : pal.col_outline_subtle);
    dl->AddRectFilled(p0, p1, bg, r);
    if (enabled) {
        dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f * scale, p1.y), pal.col_healthy, r, ImDrawFlags_RoundCornersLeft);
    }
    dl->AddRect(p0, p1, rim, r, 0, enabled ? 1.25f : 1.0f);

    const float cy = (p0.y + p1.y) * 0.5f;
    const float icon_sz = 16.0f * scale;
    const float ix = p0.x + 6.0f * scale;
    icons.drawItemZoneIcon(dl, sprite,
                           ImVec2(ix, cy - icon_sz * 0.5f),
                           ImVec2(ix + icon_sz, cy + icon_sz * 0.5f),
                           enabled ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 130));

    const float dot_r = 3.2f * scale;
    const float dot_x = p1.x - 7.0f * scale;
    if (enabled) {
        dl->AddCircleFilled(ImVec2(dot_x, cy), dot_r, pal.col_healthy, 10);
    } else {
        dl->AddCircle(ImVec2(dot_x, cy), dot_r, pal.col_outline_subtle, 10, 1.0f);
    }

    if (font != nullptr && label != nullptr && label[0] != '\0') {
        const float tx = ix + icon_sz + 5.0f * scale;
        const float tx_max = dot_x - dot_r - 3.0f * scale;
        const ImVec2 tsz = font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label);
        dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(std::max(tx + 4.0f, tx_max), p1.y), true);
        dl->AddText(font, font_sz, ImVec2(tx, cy - tsz.y * 0.5f),
                    enabled ? pal.col_text_primary : pal.col_text_secondary, label);
        dl->PopClipRect();
    }
    return clicked;
}

struct StockpilePresetDef {
    const char* label;
    const char* en_label;
    uint32_t mask;
    ItemZoneSpriteId sprite;
};

constexpr StockpilePresetDef kStockpilePresets[] = {
    {"全类别",   "All",            kStockpileCatAllMask,                                                                     ItemZoneSpriteId::ItemContainer},
    {"食物酒水", "Food",           kStockpileCatFood,                                                                        ItemZoneSpriteId::ItemFoodMeal},
    {"原石矿料", "Stone",          kStockpileCatStone,                                                                       ItemZoneSpriteId::ItemBoulder},
    {"原木木材", "Wood",           kStockpileCatWood,                                                                        ItemZoneSpriteId::ItemWood},
    {"金属锭砖", "Bars/Blocks",    kStockpileCatBarsBlocks,                                                                  ItemZoneSpriteId::ItemBar},
    {"家具设施", "Furniture",      kStockpileCatFurniture,                                                                   ItemZoneSpriteId::ItemFurniture},
    {"武器护甲", "Weapons/Armor",  kStockpileCatWeapons | kStockpileCatArmor | kStockpileCatAmmo,                            ItemZoneSpriteId::ItemWeapon},
    {"成品工艺", "Goods/Gems",     kStockpileCatFinishedGoods | kStockpileCatGems | kStockpileCatCoins | kStockpileCatSheet, ItemZoneSpriteId::ItemCrafts},
    {"皮革布匹", "Leather/Cloth",  kStockpileCatLeather | kStockpileCatCloth,                                                ItemZoneSpriteId::ItemLeather},
    {"废料遗骸", "Refuse/Corpses", kStockpileCatRefuse | kStockpileCatCorpses,                                               ItemZoneSpriteId::ItemRefuse},
};

struct StockpileCategoryDef {
    uint32_t bit;
    const char* label;
    const char* en_label;
    ItemZoneSpriteId sprite;
};

constexpr StockpileCategoryDef kStockpileCategories[] = {
    {kStockpileCatAnimals,       "动物",       "Animals",        ItemZoneSpriteId::ItemAnimals},
    {kStockpileCatFood,          "食物",       "Food",           ItemZoneSpriteId::ItemFoodMeal},
    {kStockpileCatFurniture,     "家具",       "Furniture",      ItemZoneSpriteId::ItemFurniture},
    {kStockpileCatCorpses,       "尸体",       "Corpses",        ItemZoneSpriteId::ItemCorpse},
    {kStockpileCatRefuse,        "废料",       "Refuse",         ItemZoneSpriteId::ItemRefuse},
    {kStockpileCatStone,         "石料",       "Stone",          ItemZoneSpriteId::ItemBoulder},
    {kStockpileCatAmmo,          "弹药",       "Ammo",           ItemZoneSpriteId::ItemAmmo},
    {kStockpileCatCoins,         "钱币",       "Coins",          ItemZoneSpriteId::ItemCoins},
    {kStockpileCatBarsBlocks,    "锭与块",     "Bars/Blocks",    ItemZoneSpriteId::ItemBar},
    {kStockpileCatGems,          "宝石",       "Gems",           ItemZoneSpriteId::ItemGem},
    {kStockpileCatFinishedGoods, "成品",       "Finished Goods", ItemZoneSpriteId::ItemCrafts},
    {kStockpileCatLeather,       "皮革",       "Leather",        ItemZoneSpriteId::ItemLeather},
    {kStockpileCatCloth,         "布匹",       "Cloth",          ItemZoneSpriteId::ItemCloth},
    {kStockpileCatWood,          "木材",       "Wood",           ItemZoneSpriteId::ItemWood},
    {kStockpileCatWeapons,       "武器",       "Weapons",        ItemZoneSpriteId::ItemWeapon},
    {kStockpileCatArmor,         "护甲",       "Armor",          ItemZoneSpriteId::ItemArmor},
    {kStockpileCatSheet,         "纸张羊皮纸", "Sheet",          ItemZoneSpriteId::ItemSheet},
};

ItemZoneSpriteId stockpilePrimarySprite(uint32_t mask) noexcept {
    if (mask == 0u || mask == kStockpileCatAllMask) {
        return ItemZoneSpriteId::ItemContainer;
    }
    int bits = 0;
    ItemZoneSpriteId first_spr = ItemZoneSpriteId::ItemContainer;
    for (const auto& cat : kStockpileCategories) {
        if ((mask & cat.bit) != 0u) {
            if (bits == 0) {
                first_spr = cat.sprite;
            }
            ++bits;
        }
    }
    if (bits == 1) {
        return first_spr;
    }
    for (const auto& pre : kStockpilePresets) {
        if (pre.mask == mask) {
            return pre.sprite;
        }
    }
    return first_spr;
}

constexpr const char* kQualityTierLabelsZh[7] = {
    "普通", "精良", "上乘", "卓越", "杰出", "大师", "神器"
};

constexpr const char* kQualityTierLabelsEn[7] = {
    "Ordinary", "Well-Crafted", "Finely-Crafted", "Superior", "Exceptional", "Masterwork", "Artifact"
};

const char* linkModeLabel(StockpileLinkMode mode, bool en) noexcept {
    switch (mode) {
        case StockpileLinkMode::GiveToPile:       return uiText(en, "供给储藏区", "Give to Pile");
        case StockpileLinkMode::TakeFromPile:     return uiText(en, "取自储藏区", "Take from Pile");
        case StockpileLinkMode::GiveToWorkshop:   return uiText(en, "供给车间",   "Give to Workshop");
        case StockpileLinkMode::TakeFromWorkshop: return uiText(en, "取自车间",   "Take from Workshop");
    }
    return uiText(en, "供给储藏区", "Give to Pile");
}

struct CivzoneDef {
    CivzoneKind kind;
    uint8_t group; // 0=起居墓葬, 1=公共场所, 2=农牧采集, 3=军备司法
    const char* label;
    const char* en_label;
};

constexpr CivzoneDef kCivzoneDefs[] = {
    // 起居墓葬 (6)
    {CivzoneKind::MeetingHall,    0, "集会区",     "Meeting Area"},
    {CivzoneKind::Bedroom,        0, "卧室",       "Bedroom"},
    {CivzoneKind::DiningHall,     0, "餐厅",       "Dining Hall"},
    {CivzoneKind::Dormitory,      0, "集体宿舍",   "Dormitory"},
    {CivzoneKind::Office,         0, "办公室",     "Office"},
    {CivzoneKind::Tomb,           0, "墓室",       "Tomb"},
    // 公共场所 (5)
    {CivzoneKind::Hospital,       1, "医院",       "Hospital"},
    {CivzoneKind::Temple,         1, "神殿",       "Temple"},
    {CivzoneKind::InnTavern,      1, "酒馆旅店",   "Tavern / Inn"},
    {CivzoneKind::Library,        1, "图书馆",     "Library"},
    {CivzoneKind::Guildhall,      1, "行会大厅",   "Guildhall"},
    // 农牧采集 (9)
    {CivzoneKind::PenPasture,     2, "牧场围栏",   "Pen / Pasture"},
    {CivzoneKind::PitPond,        2, "陷坑水塘",   "Pit / Pond"},
    {CivzoneKind::AnimalTraining, 2, "驯兽区",     "Animal Training"},
    {CivzoneKind::WaterSource,    2, "取水点",     "Water Source"},
    {CivzoneKind::PlantGathering, 2, "采果采集区", "Gather Fruit"},
    {CivzoneKind::SandCollection, 2, "采沙区",     "Sand"},
    {CivzoneKind::ClayCollection, 2, "采陶土区",   "Clay"},
    {CivzoneKind::FishingArea,    2, "垂钓区",     "Fishing"},
    {CivzoneKind::Dump,           2, "垃圾倾倒区", "Garbage Dump"},
    // 军备司法 (3)
    {CivzoneKind::Barracks,       3, "兵营训练场", "Barracks"},
    {CivzoneKind::ArcheryRange,   3, "靶场",       "Archery Range"},
    {CivzoneKind::Dungeon,        3, "地牢监禁区", "Dungeon"},
};

const char* civzoneKindLabel(CivzoneKind kind, bool en) noexcept {
    for (const auto& def : kCivzoneDefs) {
        if (def.kind == kind) {
            return uiText(en, def.label, def.en_label);
        }
    }
    return uiText(en, "活动区域", "Zone");
}

CivzoneKind civzoneKindFromKey(std::string_view key) noexcept {
    if (key == "Bedroom")        return CivzoneKind::Bedroom;
    if (key == "DiningHall")     return CivzoneKind::DiningHall;
    if (key == "Dormitory")      return CivzoneKind::Dormitory;
    if (key == "Office")         return CivzoneKind::Office;
    if (key == "Tomb")           return CivzoneKind::Tomb;
    if (key == "Hospital")       return CivzoneKind::Hospital;
    if (key == "Pen" || key == "PenPasture") return CivzoneKind::PenPasture;
    if (key == "Pond" || key == "PitPond")   return CivzoneKind::PitPond;
    if (key == "Temple")         return CivzoneKind::Temple;
    if (key == "InnTavern")      return CivzoneKind::InnTavern;
    if (key == "Library")        return CivzoneKind::Library;
    if (key == "Guildhall")      return CivzoneKind::Guildhall;
    if (key == "Barracks")       return CivzoneKind::Barracks;
    if (key == "ArcheryRange")   return CivzoneKind::ArcheryRange;
    if (key == "Dungeon")        return CivzoneKind::Dungeon;
    if (key == "AnimalTraining") return CivzoneKind::AnimalTraining;
    if (key == "WaterSource")    return CivzoneKind::WaterSource;
    if (key == "PlantGathering") return CivzoneKind::PlantGathering;
    if (key == "SandCollection") return CivzoneKind::SandCollection;
    if (key == "ClayCollection") return CivzoneKind::ClayCollection;
    if (key == "FishingArea")    return CivzoneKind::FishingArea;
    if (key == "Dump")           return CivzoneKind::Dump;
    return CivzoneKind::MeetingHall;
}

ItemZoneSpriteId zoneEntrySprite(const CivzoneDetailEntry& z) noexcept {
    switch (z.location_kind) {
        case LocationKind::Hospital:  return ItemZoneSpriteId::ZoneHospital;
        case LocationKind::Temple:    return ItemZoneSpriteId::ZoneTemple;
        case LocationKind::InnTavern: return ItemZoneSpriteId::ZoneTavern;
        case LocationKind::Library:   return ItemZoneSpriteId::ZoneLibrary;
        case LocationKind::Guildhall: return ItemZoneSpriteId::ZoneGuildhall;
        case LocationKind::None:
        default:
            break;
    }
    return itemZoneSpriteForCivzone(civzoneKindFromKey(z.zone_type_key));
}

const char* locationKindLabel(LocationKind kind, bool en) noexcept {
    switch (kind) {
        case LocationKind::None:      return uiText(en, "无场所",   "No Location");
        case LocationKind::Hospital:  return uiText(en, "医院",     "Hospital");
        case LocationKind::Temple:    return uiText(en, "神殿",     "Temple");
        case LocationKind::InnTavern: return uiText(en, "酒馆旅店", "Tavern / Inn");
        case LocationKind::Library:   return uiText(en, "图书馆",   "Library");
        case LocationKind::Guildhall: return uiText(en, "行会大厅", "Guildhall");
    }
    return uiText(en, "无场所", "No Location");
}

const char* brushToolLabel(M7BrushTool tool, CivzoneKind zkind, bool en) noexcept {
    switch (tool) {
        case M7BrushTool::None:            return uiText(en, "无画笔",     "No Brush");
        case M7BrushTool::StockpileNew:    return uiText(en, "新建储藏区", "New Stockpile");
        case M7BrushTool::StockpileExtend: return uiText(en, "扩展储藏区", "Extend Stockpile");
        case M7BrushTool::StockpileErase:  return uiText(en, "擦除储藏格", "Erase Stockpile");
        case M7BrushTool::CivzoneNew:      return civzoneKindLabel(zkind, en);
        case M7BrushTool::CivzoneExtend:   return uiText(en, "扩展活动区", "Extend Zone");
        case M7BrushTool::CivzoneErase:    return uiText(en, "擦除活动区", "Erase Zone");
        case M7BrushTool::BurrowPaint:     return uiText(en, "涂刷防区",   "Paint Burrow");
        case M7BrushTool::BurrowErase:     return uiText(en, "擦除防区",   "Erase Burrow");
    }
    return uiText(en, "画笔", "Brush");
}

bool isEraseBrush(M7BrushTool tool) noexcept {
    return tool == M7BrushTool::StockpileErase ||
           tool == M7BrushTool::CivzoneErase ||
           tool == M7BrushTool::BurrowErase;
}

bool isKeyOneOf(std::string_view key, std::string_view a, std::string_view b = {}) noexcept {
    return key == a || (!b.empty() && key == b);
}

} // namespace

void M7ZonesBurrows::invalidateDrafts() noexcept {
    sp_draft_synced_ = false;
    sp_draft_dirty_ = false;
    zone_draft_synced_ = false;
    zone_draft_dirty_ = false;
    burrow_draft_synced_ = false;
    burrow_draft_dirty_ = false;
}

void M7ZonesBurrows::openTab(M7Tab tab) noexcept {
    drawer_open_ = true;
    active_tab_ = tab;
    invalidateDrafts();
    // 切换主分页时清理不属于该分页的地图画笔，防止误刷
    if (tab == M7Tab::Stockpiles &&
        active_tool_ != M7BrushTool::StockpileNew &&
        active_tool_ != M7BrushTool::StockpileExtend &&
        active_tool_ != M7BrushTool::StockpileErase) {
        clearActiveTool();
    } else if (tab == M7Tab::Zones &&
               active_tool_ != M7BrushTool::CivzoneNew &&
               active_tool_ != M7BrushTool::CivzoneExtend &&
               active_tool_ != M7BrushTool::CivzoneErase) {
        clearActiveTool();
    } else if (tab == M7Tab::Burrows &&
               active_tool_ != M7BrushTool::BurrowPaint &&
               active_tool_ != M7BrushTool::BurrowErase) {
        clearActiveTool();
    }
}

void M7ZonesBurrows::toggleTab(M7Tab tab) noexcept {
    if (drawer_open_ && active_tab_ == tab) {
        closeDrawer();
    } else {
        openTab(tab);
    }
}

void M7ZonesBurrows::openZoneById(int32_t building_id) noexcept {
    openTab(M7Tab::Zones);
    selected_zone_id_ = building_id;
    zone_draft_synced_ = false;
    zone_draft_dirty_ = false;
}

void M7ZonesBurrows::closeDrawer() noexcept {
    drawer_open_ = false;
    invalidateDrafts();
}

void M7ZonesBurrows::clearActiveTool() noexcept {
    active_tool_ = M7BrushTool::None;
    clearDragState();
}

void M7ZonesBurrows::closeAll() noexcept {
    drawer_open_ = false;
    invalidateDrafts();
    clearActiveTool();
}

void M7ZonesBurrows::resetSessionState() noexcept {
    closeAll();
    active_tab_ = M7Tab::Stockpiles;
    new_sp_preset_mask_ = kStockpileCatAllMask;
    selected_stockpile_id_ = -1;
    sp_search_.fill('\0');
    synced_sp_id_ = -1;
    synced_sp_gen_ = 0;
    link_create_mode_ = StockpileLinkMode::GiveToPile;
    link_target_search_.fill('\0');

    civ_group_ = 0;
    new_civzone_kind_ = CivzoneKind::MeetingHall;
    selected_zone_id_ = -1;
    zone_search_.fill('\0');
    zone_owner_search_.fill('\0');
    zone_animal_search_.fill('\0');
    synced_zone_id_ = -1;
    synced_zone_gen_ = 0;
    zone_draft_squads_.clear();
    attach_loc_kind_ = LocationKind::Hospital;
    attach_existing_loc_id_ = -1;
    attach_deity_idx_ = -1;
    attach_guild_prof_id_ = -1;

    selected_burrow_id_ = -1;
    new_burrow_name_.fill('\0');
    burrow_citizen_search_.fill('\0');
    synced_burrow_id_ = -1;
    synced_burrow_gen_ = 0;
}

void M7ZonesBurrows::setDragState(bool active, const WorldCoord& start, const WorldCoord& end) noexcept {
    drag_active_ = active;
    drag_start_ = start;
    drag_end_ = end;
}

void M7ZonesBurrows::clearDragState() noexcept {
    drag_active_ = false;
    drag_start_ = {};
    drag_end_ = {};
}

void M7ZonesBurrows::commitMapAction(const WorldCoord& a,
                                     const WorldCoord& b,
                                     const std::shared_ptr<const Phase8ZonesBurrowsSnapshot>& zb,
                                     std::vector<UiCommand>& out_commands) {
    if (!a.valid() || active_tool_ == M7BrushTool::None) {
        return;
    }
    const WorldCoord end = b.valid() ? b : a;
    int32_t min_x = 0, min_y = 0, min_z = 0;
    int32_t max_x = 0, max_y = 0, max_z = 0;
    normalizeBoxBounds(a.x, a.y, a.z, end.x, end.y, end.z,
                       min_x, min_y, min_z, max_x, max_y, max_z);

    auto fillBox2D = [&](UiCommand& cmd) {
        cmd.target_coord = WorldCoord{min_x, min_y, a.z};
        cmd.phase8.corner_ax = min_x;
        cmd.phase8.corner_ay = min_y;
        cmd.phase8.corner_az = a.z;
        cmd.phase8.corner_bx = max_x;
        cmd.phase8.corner_by = max_y;
        cmd.phase8.corner_bz = a.z;
    };
    auto fillBox3D = [&](UiCommand& cmd) {
        cmd.target_coord = WorldCoord{min_x, min_y, min_z};
        cmd.phase8.corner_ax = min_x;
        cmd.phase8.corner_ay = min_y;
        cmd.phase8.corner_az = min_z;
        cmd.phase8.corner_bx = max_x;
        cmd.phase8.corner_by = max_y;
        cmd.phase8.corner_bz = max_z;
    };

    switch (active_tool_) {
        case M7BrushTool::StockpileNew:
        case M7BrushTool::StockpileExtend:
        case M7BrushTool::StockpileErase: {
            if (active_tool_ == M7BrushTool::StockpileExtend && selected_stockpile_id_ < 0) {
                return;
            }
            UiCommand cmd{};
            cmd.type = CommandType::PaintStockpileBox;
            fillBox2D(cmd);
            cmd.phase8.building_id = (active_tool_ == M7BrushTool::StockpileExtend) ? selected_stockpile_id_ : -1;
            cmd.phase8.erase = (active_tool_ == M7BrushTool::StockpileErase);
            cmd.phase8.stockpile_category_mask = new_sp_preset_mask_;
            out_commands.push_back(std::move(cmd));
            break;
        }
        case M7BrushTool::CivzoneNew:
        case M7BrushTool::CivzoneExtend:
        case M7BrushTool::CivzoneErase: {
            if (active_tool_ == M7BrushTool::CivzoneExtend && selected_zone_id_ < 0) {
                return;
            }
            UiCommand cmd{};
            cmd.type = CommandType::PaintCivzoneBox;
            fillBox2D(cmd);
            cmd.phase8.building_id = (active_tool_ == M7BrushTool::CivzoneExtend) ? selected_zone_id_ : -1;
            cmd.phase8.erase = (active_tool_ == M7BrushTool::CivzoneErase);
            CivzoneKind zkind = new_civzone_kind_;
            if (active_tool_ != M7BrushTool::CivzoneNew && zb != nullptr && selected_zone_id_ >= 0) {
                for (const auto& z : zb->zones) {
                    if (z.building_id == selected_zone_id_) {
                        zkind = civzoneKindFromKey(z.zone_type_key);
                        break;
                    }
                }
            }
            cmd.phase8.civzone_kind = zkind;
            out_commands.push_back(std::move(cmd));
            break;
        }
        case M7BrushTool::BurrowPaint:
        case M7BrushTool::BurrowErase: {
            if (selected_burrow_id_ < 0) {
                return;
            }
            UiCommand cmd{};
            cmd.type = CommandType::PaintBurrowBox;
            fillBox3D(cmd);
            cmd.phase8.burrow_id = selected_burrow_id_;
            cmd.phase8.erase = (active_tool_ == M7BrushTool::BurrowErase);
            out_commands.push_back(std::move(cmd));
            break;
        }
        case M7BrushTool::None:
            break;
    }
}

void M7ZonesBurrows::syncStockpileDraft(const StockpileDetailEntry& sp, uint64_t generation) {
    if (!sp_draft_synced_ || synced_sp_id_ != sp.building_id) {
        sp_draft_synced_ = true;
        sp_draft_dirty_ = false;
        synced_sp_id_ = sp.building_id;
        synced_sp_gen_ = generation;
    } else if (sp_draft_dirty_ || synced_sp_gen_ == generation) {
        return;
    } else {
        synced_sp_gen_ = generation;
    }
    sp_draft_cat_mask_ = sp.category_mask;
    sp_draft_organic_ = sp.allow_organic;
    sp_draft_inorganic_ = sp.allow_inorganic;
    sp_draft_core_qual_ = sp.core_quality_mask;
    sp_draft_total_qual_ = sp.total_quality_mask;
    sp_draft_barrels_ = sp.max_barrels;
    sp_draft_bins_ = sp.max_bins;
    sp_draft_wheelbarrows_ = sp.max_wheelbarrows;
    sp_draft_links_only_ = sp.use_links_only;
    copyStrToBuf(sp.custom_name, sp_draft_name_.data(), sp_draft_name_.size());
}

void M7ZonesBurrows::syncZoneDraft(const CivzoneDetailEntry& z,
                                   const std::shared_ptr<const MilitarySnapshot>& military,
                                   uint64_t generation) {
    if (!zone_draft_synced_ || synced_zone_id_ != z.building_id) {
        zone_draft_synced_ = true;
        zone_draft_dirty_ = false;
        synced_zone_id_ = z.building_id;
        synced_zone_gen_ = generation;
    } else if (zone_draft_dirty_ || synced_zone_gen_ == generation) {
        return;
    } else {
        synced_zone_gen_ = generation;
    }
    zone_draft_active_ = z.active;
    copyStrToBuf(z.custom_name, zone_draft_name_.data(), zone_draft_name_.size());
    zone_draft_tomb_citizens_ = z.tomb_allow_citizens;
    zone_draft_tomb_pets_ = z.tomb_allow_pets;
    zone_draft_pond_filled_ = z.pond_keep_filled;
    zone_draft_gather_trees_ = z.gather_trees;
    zone_draft_gather_shrubs_ = z.gather_shrubs;
    zone_draft_gather_fallen_ = z.gather_fallen;
    zone_draft_splints_ = z.desired_splints;
    zone_draft_thread_ = z.desired_thread_spools;
    zone_draft_cloth_ = z.desired_cloth_bolts;
    zone_draft_crutches_ = z.desired_crutches;
    zone_draft_powder_ = z.desired_powder_bags;
    zone_draft_buckets_ = z.desired_buckets;
    zone_draft_soap_ = z.desired_soap_bars;

    zone_draft_squads_.clear();
    if (military != nullptr) {
        for (const auto& sq : military->squads) {
            zone_draft_squads_[sq.squad_id] = BarracksSquadDraft{};
        }
    }
    for (const auto& bsq : z.barracks_squads) {
        zone_draft_squads_[bsq.squad_id] = BarracksSquadDraft{
            bsq.sleep, bsq.train, bsq.indiv_eq, bsq.squad_eq
        };
    }
}

void M7ZonesBurrows::syncBurrowDraft(const BurrowDetailEntry& b, uint64_t generation) {
    if (!burrow_draft_synced_ || synced_burrow_id_ != b.burrow_id) {
        burrow_draft_synced_ = true;
        burrow_draft_dirty_ = false;
        synced_burrow_id_ = b.burrow_id;
        synced_burrow_gen_ = generation;
    } else if (burrow_draft_dirty_ || synced_burrow_gen_ == generation) {
        return;
    } else {
        synced_burrow_gen_ = generation;
    }
    copyStrToBuf(b.display_name.empty() ? b.raw_name : b.display_name,
                 burrow_draft_name_.data(),
                 burrow_draft_name_.size());
    burrow_draft_limit_ws_ = b.limit_workshops;
}

void M7ZonesBurrows::emitConfigureCivzone(const CivzoneDetailEntry& z,
                                          std::vector<UiCommand>& out_commands) const {
    UiCommand cmd{};
    cmd.type = CommandType::ConfigureCivzone;
    cmd.phase8.building_id = z.building_id;
    cmd.phase8.enable_flag = zone_draft_active_;
    cmd.phase8.custom_name = zone_draft_name_.data();
    cmd.phase8.tomb_allow_citizens = zone_draft_tomb_citizens_;
    cmd.phase8.tomb_allow_pets = zone_draft_tomb_pets_;
    cmd.phase8.pond_keep_filled = zone_draft_pond_filled_;
    cmd.phase8.gather_trees = zone_draft_gather_trees_;
    cmd.phase8.gather_shrubs = zone_draft_gather_shrubs_;
    cmd.phase8.gather_fallen = zone_draft_gather_fallen_;
    cmd.phase8.desired_splints = std::clamp(zone_draft_splints_, 0, 999);
    cmd.phase8.desired_thread_spools = std::clamp(zone_draft_thread_, 0, 999);
    cmd.phase8.desired_cloth_bolts = std::clamp(zone_draft_cloth_, 0, 999);
    cmd.phase8.desired_crutches = std::clamp(zone_draft_crutches_, 0, 999);
    cmd.phase8.desired_powder_bags = std::clamp(zone_draft_powder_, 0, 999);
    cmd.phase8.desired_buckets = std::clamp(zone_draft_buckets_, 0, 999);
    cmd.phase8.desired_soap_bars = std::clamp(zone_draft_soap_, 0, 999);
    out_commands.push_back(std::move(cmd));
}

void M7ZonesBurrows::renderPreviewCanvas(const ImVec2& display_size,
                                         float scale,
                                         const FortressSnapshot& snapshot,
                                         const WorldCoord& hovered_tile,
                                         const ThemePalette& palette,
                                         bool english_ui) const {
    if (!snapshot.ui_takeover_active || !snapshot.map_loaded) {
        return;
    }
    const bool show_burrows =
        ((drawer_open_ && active_tab_ == M7Tab::Burrows) ||
         active_tool_ == M7BrushTool::BurrowPaint ||
         active_tool_ == M7BrushTool::BurrowErase) &&
        snapshot.zones_burrows != nullptr && !snapshot.zones_burrows->burrows.empty();
    const bool show_brush = hasActiveTool();

    if (!show_burrows && !show_brush) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##ModernUiZonesBurrowsPreviewCanvas", nullptr, kM7PreviewCanvasFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // 1) 当前 Z 层防区区间高亮
        if (show_burrows) {
            const int32_t cur_z = snapshot.viewport.window_z;
            for (const auto& b : snapshot.zones_burrows->burrows) {
                const bool is_sel = (b.burrow_id == selected_burrow_id_);
                const ImU32 fill_col = !b.paused
                    ? (is_sel ? IM_COL32(238, 124, 58, 92) : IM_COL32(218, 96, 48, 52))
                    : (is_sel ? IM_COL32(72, 178, 224, 86) : IM_COL32(64, 148, 192, 44));
                const ImU32 rim_col = !b.paused
                    ? (is_sel ? IM_COL32(255, 168, 76, 235) : IM_COL32(236, 120, 68, 155))
                    : (is_sel ? IM_COL32(118, 224, 255, 225) : IM_COL32(84, 180, 220, 130));
                for (const auto& layer : b.z_layers) {
                    if (layer.z != cur_z) {
                        continue;
                    }
                    for (const auto& sp : layer.spans) {
                        float rx0 = 0.0f, ry0 = 0.0f, rx1 = 0.0f, ry1 = 0.0f;
                        if (ViewportProjector::tileSpanToLogicalRect(
                                snapshot.viewport, cur_z, sp.y, sp.x1, sp.x2, rx0, ry0, rx1, ry1)) {
                            dl->AddRectFilled(ImVec2(rx0, ry0), ImVec2(rx1, ry1), fill_col);
                            dl->AddRect(ImVec2(rx0, ry0), ImVec2(rx1, ry1), rim_col, 0.0f, 0, is_sel ? 1.5f * scale : 1.0f);
                        }
                    }
                }
            }
        }

        // 2) M7 画笔悬停/拖拽框选预览
        if (show_brush) {
            WorldCoord a = drag_active_ ? drag_start_ : hovered_tile;
            WorldCoord b = drag_active_ ? (drag_end_.valid() ? drag_end_ : drag_start_) : hovered_tile;
            if (a.valid() && b.valid()) {
                int32_t min_x = 0, min_y = 0, min_z = 0;
                int32_t max_x = 0, max_y = 0, max_z = 0;
                normalizeBoxBounds(a.x, a.y, a.z, b.x, b.y, b.z,
                                   min_x, min_y, min_z, max_x, max_y, max_z);
                const bool is_3d_burrow_brush =
                    (active_tool_ == M7BrushTool::BurrowPaint || active_tool_ == M7BrushTool::BurrowErase);
                const bool z_visible = is_3d_burrow_brush
                    ? (min_z <= snapshot.viewport.window_z && snapshot.viewport.window_z <= max_z)
                    : (a.z == snapshot.viewport.window_z);
                if (z_visible) {

                const bool erase = isEraseBrush(active_tool_);
                ImU32 fill_col = IM_COL32(74, 206, 148, 72);
                ImU32 rim_col  = IM_COL32(102, 240, 178, 235);
                if (erase) {
                    fill_col = IM_COL32(224, 68, 68, 78);
                    rim_col  = IM_COL32(255, 112, 112, 235);
                } else if (active_tool_ == M7BrushTool::CivzoneNew || active_tool_ == M7BrushTool::CivzoneExtend) {
                    fill_col = IM_COL32(94, 174, 246, 72);
                    rim_col  = IM_COL32(138, 208, 255, 235);
                } else if (active_tool_ == M7BrushTool::BurrowPaint) {
                    fill_col = IM_COL32(240, 182, 68, 78);
                    rim_col  = IM_COL32(255, 214, 108, 235);
                }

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
                    dl->AddRect(ImVec2(box_min_x, box_min_y), ImVec2(box_max_x, box_max_y),
                                rim_col, 2.0f * scale, 0, 2.0f * scale);
                    char badge[128];
                    const int32_t w = max_x - min_x + 1;
                    const int32_t h = max_y - min_y + 1;
                    std::snprintf(badge, sizeof(badge),
                                  uiText(en, "%s %d×%d (%d格)", "%s %d×%d (%d tiles)"),
                                  brushToolLabel(active_tool_, new_civzone_kind_, en),
                                  static_cast<int>(w), static_cast<int>(h),
                                  static_cast<int>(w * h));
                    const ImVec2 txt_sz = ImGui::CalcTextSize(badge);
                    const ImVec2 pad(6.0f * scale, 3.0f * scale);
                    const float bx = std::clamp(box_min_x, 8.0f * scale,
                                                std::max(8.0f * scale, display_size.x - txt_sz.x - pad.x * 2.0f - 8.0f * scale));
                    float by = box_min_y - txt_sz.y - pad.y * 2.0f - 6.0f * scale;
                    if (by < 44.0f * scale) {
                        by = box_max_y + 6.0f * scale;
                    }
                    const ImVec2 p0(bx, by);
                    const ImVec2 p1(bx + txt_sz.x + pad.x * 2.0f + 3.0f * scale, by + txt_sz.y + pad.y * 2.0f);
                    dl->AddRectFilled(p0, p1, palette.col_surface_low, palette.radius_card);
                    dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f * scale, p1.y), rim_col, palette.radius_card, ImDrawFlags_RoundCornersLeft);
                    dl->AddRect(p0, p1, palette.col_outline_strong, palette.radius_card, 0, 1.4f * scale);
                    dl->AddText(ImVec2(p0.x + pad.x + 3.0f * scale, p0.y + pad.y), palette.col_text_primary, badge);
                }
                }
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

bool M7ZonesBurrows::renderDrawer(const ImVec2& display_size,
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
                                  int32_t* out_inspect_building_id,
                                  const IconAtlas* icons) {
    if (!drawer_open_) {
        return false;
    }

    const IconAtlas& atlas = effectiveAtlas(icons);
    const bool en = i18n.isEnglishUi();

    const float avail_w = std::max(360.0f, display_size.x - 16.0f * scale);
    const float drawer_w = std::min(avail_w, std::max(780.0f * scale, display_size.x * 0.84f));
    const float avail_h = std::max(180.0f * scale, display_size.y - top_bar_h - bottom_reserve - 16.0f * scale);
    const float drawer_h = std::min(430.0f * scale, std::min(avail_h, std::max(180.0f * scale, avail_h * 0.65f)));
    const float bottom_y = display_size.y - bottom_reserve - 4.0f * scale;

    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, bottom_y), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(drawer_w, drawer_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiZonesBurrowsDrawer", nullptr, kM7WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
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
                           uiText(en, "区域与防区管理", "Zones, Stockpiles & Burrows"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        auto renderMainTab = [&](const char* label, M7Tab tab, IconId icon) {
            const float est_w = ImGui::CalcTextSize(label).x + 38.0f * scale;
            const float limit_x = on_first_line ? row0_max_screen_x : full_max_screen_x;
            if (ImGui::GetItemRectMax().x + 6.0f * scale + est_w <= limit_x) {
                ImGui::SameLine(0.0f, 6.0f * scale);
            } else {
                on_first_line = false;
            }
            if (filterChip(label, label, active_tab_ == tab, palette, scale, icon, &atlas)) {
                openTab(tab);
            }
        };

        renderMainTab(uiText(en, "储藏区 [P]", "Stockpiles [P]"), M7Tab::Stockpiles, IconId::Stockpile);
        renderMainTab(uiText(en, "活动区域与场所 [Z]", "Zones & Locations [Z]"), M7Tab::Zones, IconId::Zone);
        renderMainTab(uiText(en, "防区与紧急避难 [U]", "Burrows & Alerts [U]"), M7Tab::Burrows, IconId::Burrow);

        if (hasActiveTool()) {
            char brush_buf[128];
            std::snprintf(brush_buf, sizeof(brush_buf),
                          uiText(en, "激活画笔: %s", "Active Brush: %s"),
                          brushToolLabel(active_tool_, new_civzone_kind_, en));
            const char* clr_lbl = uiText(en, "清除画笔", "Clear Brush");
            const float need_w = ImGui::CalcTextSize(brush_buf).x + ImGui::CalcTextSize(clr_lbl).x + 30.0f * scale;
            const float limit_x = on_first_line ? row0_max_screen_x : full_max_screen_x;
            if (ImGui::GetItemRectMax().x + 10.0f * scale + need_w <= limit_x) {
                ImGui::SameLine(0.0f, 10.0f * scale);
            } else {
                on_first_line = false;
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(isEraseBrush(active_tool_) ? palette.crisis : palette.healthy, "%s", brush_buf);
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (ImGui::SmallButton(clr_lbl)) {
                clearActiveTool();
            }
        }

        const ImVec2 after_hdr = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(std::max(hdr_start.x, content_max_x_local - close_w), hdr_start.y));
        if (ImGui::SmallButton("×##CloseM7")) {
            closeDrawer();
        }
        ImGui::SetCursorPos(after_hdr);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        ImGui::Separator();

        switch (active_tab_) {
            case M7Tab::Stockpiles:
                renderStockpilesTab(scale, snapshot, config, i18n, fonts, palette, atlas, out_commands);
                break;
            case M7Tab::Zones:
                renderZonesTab(scale, snapshot, config, i18n, fonts, palette, atlas, out_commands, out_inspect_building_id);
                break;
            case M7Tab::Burrows:
                renderBurrowsTab(scale, snapshot, config, i18n, fonts, palette, atlas, out_commands);
                break;
        }

    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

void M7ZonesBurrows::renderStockpilesTab(float scale,
                                         const FortressSnapshot& snapshot,
                                         const ModConfig& config,
                                         const I18nManager& i18n,
                                         const FontManager& fonts,
                                         const ThemePalette& palette,
                                         const IconAtlas& icons,
                                         std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const auto zb = snapshot.zones_burrows;
    const float row_max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;

    // 1) 涂刷工具条（支持流式自动换行）
    {
        const char* lbl = uiText(en, "新建储藏区涂刷", "New Stockpile Brush");
        int pushed = 0;
        pushPillColor(active_tool_ == M7BrushTool::StockpileNew, palette, pushed);
        if (ImGui::SmallButton(lbl)) {
            active_tool_ = (active_tool_ == M7BrushTool::StockpileNew) ? M7BrushTool::None : M7BrushTool::StockpileNew;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }
    {
        const char* lbl = uiText(en, "扩展选中储藏区", "Extend Selected");
        flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 16.0f * scale, 4.0f * scale, row_max_x);
        ImGui::BeginDisabled(selected_stockpile_id_ < 0);
        int pushed = 0;
        pushPillColor(active_tool_ == M7BrushTool::StockpileExtend, palette, pushed);
        if (ImGui::SmallButton(lbl)) {
            active_tool_ = (active_tool_ == M7BrushTool::StockpileExtend) ? M7BrushTool::None : M7BrushTool::StockpileExtend;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
        ImGui::EndDisabled();
    }
    {
        const char* lbl = uiText(en, "橡皮擦除储藏格", "Erase Tiles");
        flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 16.0f * scale, 4.0f * scale, row_max_x);
        int pushed = 0;
        pushPillColor(active_tool_ == M7BrushTool::StockpileErase, palette, pushed);
        if (ImGui::SmallButton(lbl)) {
            active_tool_ = (active_tool_ == M7BrushTool::StockpileErase) ? M7BrushTool::None : M7BrushTool::StockpileErase;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }
    {
        const char* lbl = uiText(en, "清除画笔##SpClearBrush", "Clear Brush##SpClearBrush");
        const char* vis_lbl = uiText(en, "清除画笔", "Clear Brush");
        flowSameLineIfFits(ImGui::CalcTextSize(vis_lbl).x + 16.0f * scale, 4.0f * scale, row_max_x);
        if (ImGui::SmallButton(lbl)) {
            clearActiveTool();
        }
    }

    // 10 组快捷预设芯片（带对应物品大类图标 + 流式换行）
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "新建预设:", "Preset:"));
    for (size_t i = 0; i < std::size(kStockpilePresets); ++i) {
        const char* plbl = uiText(en, kStockpilePresets[i].label, kStockpilePresets[i].en_label);
        const float est_w = ImGui::CalcTextSize(plbl).x + 34.0f * scale;
        flowSameLineIfFits(est_w, 4.0f * scale, row_max_x);
        if (spriteChipButton(plbl, kStockpilePresets[i].sprite, plbl,
                             new_sp_preset_mask_ == kStockpilePresets[i].mask,
                             icons, fonts, palette, scale)) {
            new_sp_preset_mask_ = kStockpilePresets[i].mask;
            active_tool_ = M7BrushTool::StockpileNew;
        }
    }

    if (zb == nullptr) {
        ImGui::TextColored(palette.text_secondary, "%s",
                           uiText(en, "正在等待储藏区快照刷新…", "Waiting for stockpile snapshot..."));
        return;
    }

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float left_w = std::clamp(avail_w * 0.34f, 210.0f * scale, 340.0f * scale);

    // 左侧：储藏区列表（主类目图标 + 占用率迷你条）
    if (ImGui::BeginChild("##M7StockpileList", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##M7SpSearch",
                                 uiText(en, "搜索储藏区(中/英/拼音)...", "Search stockpiles..."),
                                 sp_search_.data(), sp_search_.size());
        const std::string_view q(sp_search_.data());

        if (zb->stockpiles.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "当前要塞尚无储藏区", "No stockpiles in fortress"));
        } else {
            const float list_inner_w = ImGui::GetContentRegionAvail().x;
            for (const auto& sp : zb->stockpiles) {
                const std::string name = sp.display_name.empty()
                    ? (std::string(uiText(en, "储藏区 #", "Stockpile #")) + std::to_string(sp.stockpile_number))
                    : svToStr(i18n.translateTerm(sp.display_name, eff_mode));
                if (!q.empty() && !matchesTextOrPinyin(name, q) && !matchesTextOrPinyin(sp.custom_name, q)) {
                    continue;
                }
                ImGui::PushID(sp.building_id);
                const bool sel = (selected_stockpile_id_ == sp.building_id);

                // 主类目图标 + 可选行
                const float ic_sz = 16.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                icons.drawItemZoneIcon(ldl, stockpilePrimarySprite(sp.category_mask),
                                       ImVec2(ip.x, ip.y + 1.0f * scale),
                                       ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                       IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                ImGui::SameLine(0.0f, 5.0f * scale);

                char row_lbl[160];
                std::snprintf(row_lbl, sizeof(row_lbl),
                              uiText(en, "%s (%d/%d格 Z:%d)##SpSel", "%s (%d/%d tiles Z:%d)##SpSel"),
                              name.c_str(),
                              static_cast<int>(sp.occupied_tiles),
                              static_cast<int>(sp.total_tiles),
                              static_cast<int>(sp.z));
                if (ImGui::Selectable(row_lbl, sel)) {
                    selected_stockpile_id_ = sp.building_id;
                    sp_draft_synced_ = false;
                    sp_draft_dirty_ = false;
                }

                // 占用率迷你条
                const float occ_frac = (sp.total_tiles > 0)
                    ? std::clamp(static_cast<float>(sp.occupied_tiles) / static_cast<float>(sp.total_tiles), 0.0f, 1.0f)
                    : 0.0f;
                const ImU32 occ_col = (occ_frac >= 0.90f) ? palette.col_crisis
                                    : (occ_frac >= 0.70f) ? palette.col_warning
                                                          : palette.col_healthy;
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                const float bar_w = std::max(60.0f * scale, list_inner_w - 4.0f * scale);
                const float bar_h = 5.0f * scale;
                drawProgressGauge(ldl, gp, ImVec2(gp.x + bar_w, gp.y + bar_h), occ_frac, occ_col, palette, scale);
                ImGui::Dummy(ImVec2(bar_w, bar_h + 2.0f * scale));

                if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                    emitFocus(sp.center_x, sp.center_y, sp.z, out_commands);
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton(uiText(en, "拆除", "Remove"))) {
                    emitDeconstruct(sp.building_id, out_commands);
                }
                if (sp.use_links_only) {
                    const bool has_in = std::any_of(sp.links.begin(), sp.links.end(), [](const StockpileLinkSummary& lk) {
                        return lk.mode == StockpileLinkMode::TakeFromPile ||
                               lk.mode == StockpileLinkMode::TakeFromWorkshop;
                    });
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(ldl, pp,
                                   has_in ? uiText(en, "仅链入", "Links Only") : uiText(en, "缺上游链", "No Source"),
                                   has_in ? palette.col_info : palette.col_warning,
                                   palette, scale, &psz);
                    ImGui::Dummy(psz);
                }
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右侧：详情编辑器
    if (ImGui::BeginChild("##M7StockpileDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ddl = ImGui::GetWindowDrawList();
        const StockpileDetailEntry* sel_sp = nullptr;
        for (const auto& sp : zb->stockpiles) {
            if (sp.building_id == selected_stockpile_id_) {
                sel_sp = &sp;
                break;
            }
        }
        if (sel_sp == nullptr) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "请在左侧选择一个储藏区编辑类别、容器配额与双向供应链链接，或直接在地图涂刷新建储藏区。",
                                          "Select a stockpile on the left to edit categories, containers, and links, or paint a new one on the map."));
        } else {
            syncStockpileDraft(*sel_sp, zb->generation);

            const float det_w = ImGui::GetContentRegionAvail().x;
            const float det_max_x = ImGui::GetCursorScreenPos().x + det_w;

            const std::string sp_disp = sel_sp->display_name.empty()
                ? (std::string(uiText(en, "储藏区 #", "Stockpile #")) + std::to_string(sel_sp->stockpile_number))
                : svToStr(i18n.translateTerm(sel_sp->display_name, eff_mode));
            {
                const float ic_sz = 18.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                icons.drawItemZoneIcon(ddl, stockpilePrimarySprite(sp_draft_cat_mask_),
                                       ImVec2(ip.x, ip.y + 1.0f * scale),
                                       ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                       IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                ImGui::SameLine(0.0f, 6.0f * scale);
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "%s (共 %d 格 · 已占 %d 格)", "%s (%d tiles · %d used)"),
                               sp_disp.c_str(),
                               static_cast<int>(sel_sp->total_tiles),
                               static_cast<int>(sel_sp->occupied_tiles));
            {
                const char* all_vis = uiText(en, "全选", "All");
                flowSameLineIfFits(ImGui::CalcTextSize(all_vis).x + 16.0f * scale, 8.0f * scale, det_max_x);
                if (ImGui::SmallButton(uiText(en, "全选##SpCatAll", "All##SpCatAll"))) {
                    sp_draft_cat_mask_ = kStockpileCatAllMask;
                    sp_draft_dirty_ = true;
                }
            }
            {
                const char* none_vis = uiText(en, "全清", "None");
                flowSameLineIfFits(ImGui::CalcTextSize(none_vis).x + 16.0f * scale, 4.0f * scale, det_max_x);
                if (ImGui::SmallButton(uiText(en, "全清##SpCatNone", "None##SpCatNone"))) {
                    sp_draft_cat_mask_ = 0u;
                    sp_draft_dirty_ = true;
                }
            }
            {
                const char* save_lbl = uiText(en, "保存储藏配置", "Save Stockpile");
                flowSameLineIfFits(ImGui::CalcTextSize(save_lbl).x + 16.0f * scale, 8.0f * scale, det_max_x);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::SmallButton(save_lbl)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ConfigureStockpile;
                    cmd.phase8.building_id = sel_sp->building_id;
                    cmd.phase8.stockpile_category_mask = sp_draft_cat_mask_;
                    cmd.phase8.allow_organic = sp_draft_organic_;
                    cmd.phase8.allow_inorganic = sp_draft_inorganic_;
                    cmd.phase8.core_quality_mask = sp_draft_core_qual_;
                    cmd.phase8.total_quality_mask = sp_draft_total_qual_;
                    cmd.phase8.max_barrels = std::clamp(sp_draft_barrels_, 0, std::max(0, sel_sp->total_tiles));
                    cmd.phase8.max_bins = std::clamp(sp_draft_bins_, 0, std::max(0, sel_sp->total_tiles));
                    cmd.phase8.max_wheelbarrows = std::clamp(sp_draft_wheelbarrows_, 0, std::max(0, sel_sp->total_tiles));
                    cmd.phase8.use_links_only = sp_draft_links_only_;
                    cmd.phase8.custom_name = sp_draft_name_.data();
                    out_commands.push_back(std::move(cmd));
                    sp_draft_dirty_ = false;
                    synced_sp_gen_ = zb->generation;
                }
                ImGui::PopStyleColor();
            }

            // 17 大类开关：紧凑图文网格单元
            const float cat_gap = 5.0f * scale;
            const int cat_cols = std::max(2, static_cast<int>((det_w + cat_gap) / (104.0f * scale + cat_gap)));
            const float cat_tile_w = (det_w - cat_gap * static_cast<float>(cat_cols - 1)) / static_cast<float>(cat_cols);
            for (size_t i = 0; i < std::size(kStockpileCategories); ++i) {
                if (static_cast<int>(i) % cat_cols != 0) {
                    ImGui::SameLine(0.0f, cat_gap);
                }
                const bool on = (sp_draft_cat_mask_ & kStockpileCategories[i].bit) != 0u;
                const char* clbl = uiText(en, kStockpileCategories[i].label, kStockpileCategories[i].en_label);
                if (stockpileCategoryTile(clbl, kStockpileCategories[i].sprite, clbl, on,
                                          icons, fonts, palette, scale, cat_tile_w)) {
                    if (on) sp_draft_cat_mask_ &= ~kStockpileCategories[i].bit;
                    else    sp_draft_cat_mask_ |= kStockpileCategories[i].bit;
                    sp_draft_dirty_ = true;
                }
            }

            ImGui::Separator();
            // 材质与仅链入开关（流式换行）
            if (ImGui::Checkbox(uiText(en, "允许有机材料", "Allow Organic"), &sp_draft_organic_)) {
                sp_draft_dirty_ = true;
            }
            {
                const char* lbl = uiText(en, "允许无机材料", "Allow Inorganic");
                flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 10.0f * scale, det_max_x);
                if (ImGui::Checkbox(lbl, &sp_draft_inorganic_)) {
                    sp_draft_dirty_ = true;
                }
            }
            {
                const char* lbl = uiText(en, "仅接收链接输入", "Take From Links Only");
                flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 10.0f * scale, det_max_x);
                if (ImGui::Checkbox(lbl, &sp_draft_links_only_)) {
                    sp_draft_dirty_ = true;
                }
            }

            // 开启仅接收链接输入且无上游供货链时，用 calloutBanner 醒目提示
            if (sp_draft_links_only_ || sel_sp->use_links_only) {
                const bool has_upstream_link = std::any_of(
                    sel_sp->links.begin(), sel_sp->links.end(),
                    [](const StockpileLinkSummary& lk) {
                        return lk.mode == StockpileLinkMode::TakeFromPile ||
                               lk.mode == StockpileLinkMode::TakeFromWorkshop;
                    });
                if (!has_upstream_link) {
                    calloutBanner("##M7SpLinksOnlyWarn",
                                  AlertSeverity::Warning,
                                  IconId::AlertWarning,
                                  uiText(en,
                                         "已开启「仅接收链接输入」但当前无上游供货链，矮人不会主动搬运物品入库，请在下方添加「取自储藏区/车间」链接。",
                                         "Take From Links Only is enabled without an upstream link; dwarves will not haul items here until a source link is added below."),
                                  icons, fonts, palette, scale, nullptr, false, det_w);
                }
            }

            auto renderQualityRow = [&](const char* title, const char* id_prefix, uint8_t& mask) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%s:", title);
                for (int q = 0; q < 7; ++q) {
                    const char* vis = uiText(en, kQualityTierLabelsZh[q], kQualityTierLabelsEn[q]);
                    flowSameLineIfFits(ImGui::CalcTextSize(vis).x + 14.0f * scale, 3.0f * scale, det_max_x);
                    const uint8_t bit = static_cast<uint8_t>(1u << q);
                    const bool on = (mask & bit) != 0u;
                    int pushed = 0;
                    pushPillColor(on, palette, pushed);
                    char qlbl[48];
                    std::snprintf(qlbl, sizeof(qlbl), "%s##%s%d", vis, id_prefix, q);
                    if (ImGui::SmallButton(qlbl)) {
                        mask ^= bit;
                        sp_draft_dirty_ = true;
                    }
                    if (pushed > 0) ImGui::PopStyleColor(pushed);
                }
            };
            renderQualityRow(uiText(en, "基础品质", "Core Quality"), "CoreQ", sp_draft_core_qual_);
            renderQualityRow(uiText(en, "整体品质", "Total Quality"), "TotQ", sp_draft_total_qual_);

            // 容器上限（自适应宽度 + 流式换行）
            const int32_t max_tiles = std::max<int32_t>(0, sel_sp->total_tiles);
            const float slider_w = std::clamp(det_w * 0.19f, 70.0f * scale, 130.0f * scale);
            {
                const char* lbl = uiText(en, "最大木桶", "Max Barrels");
                ImGui::SetNextItemWidth(slider_w);
                if (ImGui::SliderInt(lbl, &sp_draft_barrels_, 0, max_tiles)) {
                    sp_draft_dirty_ = true;
                }
            }
            {
                const char* lbl = uiText(en, "最大储物箱", "Max Bins");
                flowSameLineIfFits(slider_w + ImGui::CalcTextSize(lbl).x + 12.0f * scale, 8.0f * scale, det_max_x);
                ImGui::SetNextItemWidth(slider_w);
                if (ImGui::SliderInt(lbl, &sp_draft_bins_, 0, max_tiles)) {
                    sp_draft_dirty_ = true;
                }
            }
            {
                const char* lbl = uiText(en, "最大独轮车", "Max Wheelbarrows");
                flowSameLineIfFits(slider_w + ImGui::CalcTextSize(lbl).x + 12.0f * scale, 8.0f * scale, det_max_x);
                ImGui::SetNextItemWidth(slider_w);
                if (ImGui::SliderInt(lbl, &sp_draft_wheelbarrows_, 0, max_tiles)) {
                    sp_draft_dirty_ = true;
                }
            }

            ImGui::Separator();
            // 双向供应链链接区（左侧绘制目标车间/储藏区图标）
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "供应链链接 (%zu)", "Supply Links (%zu)"),
                               sel_sp->links.size());
            for (size_t i = 0; i < sel_sp->links.size(); ++i) {
                const auto& lk = sel_sp->links[i];
                ImGui::PushID(static_cast<int>(i) + 9000);

                const float ic_sz = 16.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                const bool is_ws_link =
                    (lk.mode == StockpileLinkMode::GiveToWorkshop ||
                     lk.mode == StockpileLinkMode::TakeFromWorkshop);
                if (is_ws_link) {
                    std::string_view raw_type_key{};
                    for (const auto& ws : zb->linkable_workshops) {
                        if (ws.building_id == lk.target_building_id) {
                            raw_type_key = ws.raw_type_key;
                            break;
                        }
                    }
                    icons.drawBuildingIcon(ddl,
                                           buildingSpriteForRawTypeName(raw_type_key, lk.target_name),
                                           ImVec2(ip.x, ip.y + 1.0f * scale),
                                           ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                           IM_COL32_WHITE);
                } else {
                    ItemZoneSpriteId sp_spr = ItemZoneSpriteId::ItemContainer;
                    for (const auto& tp : zb->stockpiles) {
                        if (tp.building_id == lk.target_building_id) {
                            sp_spr = stockpilePrimarySprite(tp.category_mask);
                            break;
                        }
                    }
                    icons.drawItemZoneIcon(ddl, sp_spr,
                                           ImVec2(ip.x, ip.y + 1.0f * scale),
                                           ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                           IM_COL32_WHITE);
                }
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                ImGui::SameLine(0.0f, 5.0f * scale);

                const std::string lk_name = svToStr(i18n.translateTerm(lk.target_name, eff_mode));
                ImGui::AlignTextToFramePadding();
                ImGui::Text("[%s] %s", linkModeLabel(lk.mode, en), lk_name.c_str());
                ImGui::SameLine(0.0f, 6.0f * scale);
                if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                    emitFocus(lk.x, lk.y, lk.z, out_commands);
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton(uiText(en, "解绑", "Unlink"))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetStockpileLink;
                    cmd.phase8.building_id = sel_sp->building_id;
                    cmd.phase8.target_building_id = lk.target_building_id;
                    cmd.phase8.link_mode = lk.mode;
                    cmd.phase8.enable_flag = false;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopID();
            }

            // 建立新链接（流式换行）
            ImGui::Spacing();
            static constexpr StockpileLinkMode kModes[] = {
                StockpileLinkMode::GiveToPile,
                StockpileLinkMode::TakeFromPile,
                StockpileLinkMode::GiveToWorkshop,
                StockpileLinkMode::TakeFromWorkshop,
            };
            for (size_t i = 0; i < std::size(kModes); ++i) {
                const char* mvis = linkModeLabel(kModes[i], en);
                if (i > 0) {
                    flowSameLineIfFits(ImGui::CalcTextSize(mvis).x + 14.0f * scale, 3.0f * scale, det_max_x);
                }
                int pushed = 0;
                pushPillColor(link_create_mode_ == kModes[i], palette, pushed);
                char mlbl[48];
                std::snprintf(mlbl, sizeof(mlbl), "%s##LkMode%zu", mvis, i);
                if (ImGui::SmallButton(mlbl)) {
                    link_create_mode_ = kModes[i];
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }
            const float lq_w = std::clamp(det_w * 0.30f, 120.0f * scale, 220.0f * scale);
            flowSameLineIfFits(lq_w, 6.0f * scale, det_max_x);
            ImGui::SetNextItemWidth(lq_w);
            ImGui::InputTextWithHint("##M7LinkTargetSearch",
                                     uiText(en, "搜目标(中/英/拼音)...", "Search target..."),
                                     link_target_search_.data(), link_target_search_.size());
            const std::string_view lq(link_target_search_.data());

            const bool target_is_pile =
                (link_create_mode_ == StockpileLinkMode::GiveToPile ||
                 link_create_mode_ == StockpileLinkMode::TakeFromPile);
            int shown_targets = 0;
            if (target_is_pile) {
                for (const auto& tp : zb->stockpiles) {
                    if (tp.building_id == sel_sp->building_id) {
                        continue;
                    }
                    const std::string tname = tp.display_name.empty()
                        ? (std::string(uiText(en, "储藏区 #", "Stockpile #")) + std::to_string(tp.stockpile_number))
                        : svToStr(i18n.translateTerm(tp.display_name, eff_mode));
                    if (!lq.empty() && !matchesTextOrPinyin(tname, lq) && !matchesTextOrPinyin(tp.custom_name, lq)) {
                        continue;
                    }
                    ImGui::PushID(20000 + tp.building_id);
                    char btn_lbl[128];
                    std::snprintf(btn_lbl, sizeof(btn_lbl),
                                  uiText(en, "链接: %s##AddSpLk", "Link: %s##AddSpLk"),
                                  tname.c_str());
                    if (shown_targets > 0) {
                        flowSameLineIfFits(ImGui::CalcTextSize(btn_lbl, std::strstr(btn_lbl, "##")).x + 16.0f * scale,
                                           4.0f * scale, det_max_x);
                    }
                    if (ImGui::SmallButton(btn_lbl)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetStockpileLink;
                        cmd.phase8.building_id = sel_sp->building_id;
                        cmd.phase8.target_building_id = tp.building_id;
                        cmd.phase8.link_mode = link_create_mode_;
                        cmd.phase8.enable_flag = true;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopID();
                    ++shown_targets;
                }
            } else {
                for (const auto& ws : zb->linkable_workshops) {
                    const std::string tr_type = svToStr(i18n.translateTerm(ws.raw_type_key, eff_mode));
                    const std::string tname = ws.display_name.empty()
                        ? tr_type
                        : svToStr(i18n.translateTerm(ws.display_name, eff_mode));
                    if (!lq.empty() &&
                        !matchesTextOrPinyin(tname, lq) &&
                        !matchesTextOrPinyin(tr_type, lq) &&
                        !matchesTextOrPinyin(ws.raw_type_key, lq)) {
                        continue;
                    }
                    ImGui::PushID(30000 + ws.building_id);
                    char btn_lbl[128];
                    std::snprintf(btn_lbl, sizeof(btn_lbl),
                                  uiText(en, "链接: %s##AddWsLk", "Link: %s##AddWsLk"),
                                  tname.c_str());
                    if (shown_targets > 0) {
                        flowSameLineIfFits(ImGui::CalcTextSize(btn_lbl, std::strstr(btn_lbl, "##")).x + 16.0f * scale,
                                           4.0f * scale, det_max_x);
                    }
                    if (ImGui::SmallButton(btn_lbl)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetStockpileLink;
                        cmd.phase8.building_id = sel_sp->building_id;
                        cmd.phase8.target_building_id = ws.building_id;
                        cmd.phase8.link_mode = link_create_mode_;
                        cmd.phase8.enable_flag = true;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopID();
                    ++shown_targets;
                }
            }
            if (shown_targets == 0) {
                ImGui::TextColored(palette.text_secondary, "%s",
                                   uiText(en, "暂无匹配的可链接目标", "No matching linkable targets"));
            }
        }
    }
    ImGui::EndChild();
}

void M7ZonesBurrows::renderZonesTab(float scale,
                                    const FortressSnapshot& snapshot,
                                    const ModConfig& config,
                                    const I18nManager& i18n,
                                    const FontManager& fonts,
                                    const ThemePalette& palette,
                                    const IconAtlas& icons,
                                    std::vector<UiCommand>& out_commands,
                                    int32_t* out_inspect_building_id) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const auto zb = snapshot.zones_burrows;
    const float row_max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;

    // 1) 区域分组标签与扩展/擦除工具条（流式换行）
    static constexpr const char* kGroupTitlesZh[4] = {"起居墓葬", "公共场所", "农牧采集", "军备司法"};
    static constexpr const char* kGroupTitlesEn[4] = {"Living & Tombs", "Locations", "Ranch & Gather", "Military & Justice"};
    static constexpr IconId kGroupIcons[4] = {IconId::Bed, IconId::Nobles, IconId::Food, IconId::Military};

    for (uint8_t g = 0; g < 4; ++g) {
        const char* glbl = uiText(en, kGroupTitlesZh[g], kGroupTitlesEn[g]);
        if (g > 0) {
            flowSameLineIfFits(ImGui::CalcTextSize(glbl).x + 38.0f * scale, 4.0f * scale, row_max_x);
        }
        if (filterChip(glbl, glbl, civ_group_ == g, palette, scale, kGroupIcons[g], &icons)) {
            civ_group_ = g;
        }
    }
    {
        const char* ext_lbl = uiText(en, "扩展选中区域", "Extend Selected");
        flowSameLineIfFits(ImGui::CalcTextSize(ext_lbl).x + 16.0f * scale, 8.0f * scale, row_max_x);
        ImGui::BeginDisabled(selected_zone_id_ < 0);
        int pushed = 0;
        pushPillColor(active_tool_ == M7BrushTool::CivzoneExtend, palette, pushed);
        if (ImGui::SmallButton(ext_lbl)) {
            active_tool_ = (active_tool_ == M7BrushTool::CivzoneExtend) ? M7BrushTool::None : M7BrushTool::CivzoneExtend;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
        ImGui::EndDisabled();
    }
    {
        const char* ers_lbl = uiText(en, "橡皮擦除区域格", "Erase Tiles");
        flowSameLineIfFits(ImGui::CalcTextSize(ers_lbl).x + 16.0f * scale, 4.0f * scale, row_max_x);
        int pushed = 0;
        pushPillColor(active_tool_ == M7BrushTool::CivzoneErase, palette, pushed);
        if (ImGui::SmallButton(ers_lbl)) {
            active_tool_ = (active_tool_ == M7BrushTool::CivzoneErase) ? M7BrushTool::None : M7BrushTool::CivzoneErase;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    // 23 种活动区域新建画笔：带 itemZoneSpriteForCivzone 图标的 visualCardTile 紧凑图文方卡网格
    const ImVec2 card_sz(66.0f * scale, 52.0f * scale);
    const float card_gap = 5.0f * scale;
    bool first_kind = true;
    for (const auto& def : kCivzoneDefs) {
        if (def.group != civ_group_) {
            continue;
        }
        if (!first_kind) {
            flowSameLineIfFits(card_sz.x, card_gap, row_max_x);
        }
        first_kind = false;
        const bool active = (active_tool_ == M7BrushTool::CivzoneNew && new_civzone_kind_ == def.kind);
        const char* zlbl = uiText(en, def.label, def.en_label);
        VisualCardSpec spec{};
        spec.label = zlbl;
        spec.item_zone_sprite = itemZoneSpriteForCivzone(def.kind);
        spec.active = active;
        spec.size = card_sz;
        if (visualCardTile(zlbl, spec, icons, fonts, palette, scale)) {
            if (active) {
                clearActiveTool();
            } else {
                new_civzone_kind_ = def.kind;
                active_tool_ = M7BrushTool::CivzoneNew;
            }
        }
    }

    if (zb == nullptr) {
        ImGui::TextColored(palette.text_secondary, "%s",
                           uiText(en, "正在等待活动区域快照刷新…", "Waiting for zone snapshot..."));
        return;
    }

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float left_w = std::clamp(avail_w * 0.34f, 210.0f * scale, 340.0f * scale);

    // 左侧：活动区域列表（区域图标 + 场所徽标）
    if (ImGui::BeginChild("##M7ZoneList", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##M7ZoneSearch",
                                 uiText(en, "搜索区域(中/英/拼音)...", "Search zones..."),
                                 zone_search_.data(), zone_search_.size());
        const std::string_view q(zone_search_.data());

        if (zb->zones.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "当前要塞尚无活动区域", "No zones in fortress"));
        } else {
            const ImGuiStyle& st = ImGui::GetStyle();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(st.ItemSpacing.x, 2.0f * scale));
            for (const auto& z : zb->zones) {
                const std::string type_tr = svToStr(i18n.translateTerm(z.zone_type_key, eff_mode));
                const std::string name = z.display_name.empty()
                    ? type_tr
                    : svToStr(i18n.translateTerm(z.display_name, eff_mode));
                if (!q.empty() &&
                    !matchesTextOrPinyin(name, q) &&
                    !matchesTextOrPinyin(type_tr, q) &&
                    !matchesTextOrPinyin(z.zone_type_key, q) &&
                    !matchesTextOrPinyin(z.location_name, q)) {
                    continue;
                }
                ImGui::PushID(z.building_id);
                const bool sel = (selected_zone_id_ == z.building_id);

                // 区域图标
                const float ic_sz = 14.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                icons.drawItemZoneIcon(ldl, zoneEntrySprite(z),
                                       ImVec2(ip.x, ip.y + 1.0f * scale),
                                       ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                       IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 1.0f * scale));
                ImGui::SameLine(0.0f, 5.0f * scale);

                char row_lbl[192];
                if (z.location_kind != LocationKind::None) {
                    std::snprintf(row_lbl, sizeof(row_lbl),
                                  uiText(en, "%s [%s] (%d格)##ZoneSel", "%s [%s] (%d tiles)##ZoneSel"),
                                  name.c_str(), locationKindLabel(z.location_kind, en), static_cast<int>(z.total_tiles));
                } else {
                    std::snprintf(row_lbl, sizeof(row_lbl),
                                  uiText(en, "%s [%s] (%d格)##ZoneSel", "%s [%s] (%d tiles)##ZoneSel"),
                                  name.c_str(), type_tr.c_str(), static_cast<int>(z.total_tiles));
                }
                if (ImGui::Selectable(row_lbl, sel)) {
                    selected_zone_id_ = z.building_id;
                    zone_draft_synced_ = false;
                    zone_draft_dirty_ = false;
                }

                if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                    emitFocus(z.center_x, z.center_y, z.z, out_commands);
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton(uiText(en, "检视设施", "Inspect"))) {
                    if (out_inspect_building_id != nullptr) {
                        *out_inspect_building_id = z.building_id;
                    }
                }
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton(uiText(en, "拆除", "Remove"))) {
                    emitDeconstruct(z.building_id, out_commands);
                }
                if (z.location_kind != LocationKind::None) {
                    const ImU32 loc_col = (z.location_kind == LocationKind::Hospital)  ? palette.col_crisis
                                        : (z.location_kind == LocationKind::Temple)    ? palette.col_brass_rim
                                        : (z.location_kind == LocationKind::InnTavern) ? palette.col_warning
                                        : (z.location_kind == LocationKind::Library)   ? palette.col_info
                                                                                       : palette.col_healthy;
                    const char* loc_badge = locationKindLabel(z.location_kind, en);
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    const ImVec2 bp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(ldl, bp, loc_badge, loc_col, palette, scale, &psz);
                    ImGui::Dummy(ImVec2(psz.x, std::min(psz.y, ImGui::GetFrameHeight())));
                }
                ImGui::Separator();
                ImGui::PopID();
            }
            ImGui::PopStyleVar();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右侧：活动区域详情配置器
    if (ImGui::BeginChild("##M7ZoneDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ddl = ImGui::GetWindowDrawList();
        const CivzoneDetailEntry* sel_z = nullptr;
        for (const auto& z : zb->zones) {
            if (z.building_id == selected_zone_id_) {
                sel_z = &z;
                break;
            }
        }
        if (sel_z == nullptr) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "请在左侧选择一个活动区域配置归属、场所挂载、医院配额、牧场动物或兵营小队。",
                                          "Select a zone on the left to configure ownership, locations, hospital supplies, pastures, or barracks squads."));
        } else {
            syncZoneDraft(*sel_z, snapshot.military, zb->generation);

            const float det_w = ImGui::GetContentRegionAvail().x;
            const float det_max_x = ImGui::GetCursorScreenPos().x + det_w;

            const std::string type_tr = svToStr(i18n.translateTerm(sel_z->zone_type_key, eff_mode));
            const std::string z_disp = sel_z->display_name.empty()
                ? type_tr
                : svToStr(i18n.translateTerm(sel_z->display_name, eff_mode));
            {
                const float ic_sz = 18.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                icons.drawItemZoneIcon(ddl, zoneEntrySprite(*sel_z),
                                       ImVec2(ip.x, ip.y + 1.0f * scale),
                                       ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                                       IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                ImGui::SameLine(0.0f, 6.0f * scale);
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "%s (%s · %d格 · 家具 %d)", "%s (%s · %d tiles · %d furniture)"),
                               z_disp.c_str(),
                               type_tr.c_str(),
                               static_cast<int>(sel_z->total_tiles),
                               static_cast<int>(sel_z->room_furniture_count));
            {
                const char* act_lbl = uiText(en, "启用区域", "Active");
                flowSameLineIfFits(ImGui::CalcTextSize(act_lbl).x + 28.0f * scale, 10.0f * scale, det_max_x);
                if (ImGui::Checkbox(act_lbl, &zone_draft_active_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
            }

            // 墓室 / 水塘 / 采果专属开关
            if (isKeyOneOf(sel_z->zone_type_key, "Tomb")) {
                if (ImGui::Checkbox(uiText(en, "允许安葬市民", "Allow Citizens"), &zone_draft_tomb_citizens_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
                const char* pet_lbl = uiText(en, "允许安葬宠物", "Allow Pets");
                flowSameLineIfFits(ImGui::CalcTextSize(pet_lbl).x + 28.0f * scale, 10.0f * scale, det_max_x);
                if (ImGui::Checkbox(pet_lbl, &zone_draft_tomb_pets_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
            }
            if (isKeyOneOf(sel_z->zone_type_key, "Pond", "PitPond")) {
                if (ImGui::Checkbox(uiText(en, "注水作为水塘", "Fill Pond"), &zone_draft_pond_filled_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
            }
            if (isKeyOneOf(sel_z->zone_type_key, "PlantGathering")) {
                if (ImGui::Checkbox(uiText(en, "采摘树果", "Gather Trees"), &zone_draft_gather_trees_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
                const char* shr_lbl = uiText(en, "采集灌木", "Gather Shrubs");
                flowSameLineIfFits(ImGui::CalcTextSize(shr_lbl).x + 28.0f * scale, 8.0f * scale, det_max_x);
                if (ImGui::Checkbox(shr_lbl, &zone_draft_gather_shrubs_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
                const char* fal_lbl = uiText(en, "拾取落果", "Gather Fallen");
                flowSameLineIfFits(ImGui::CalcTextSize(fal_lbl).x + 28.0f * scale, 8.0f * scale, det_max_x);
                if (ImGui::Checkbox(fal_lbl, &zone_draft_gather_fallen_)) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
            }

            // 房间归属指派
            if (sel_z->accepts_owner) {
                ImGui::Separator();
                ImGui::TextColored(palette.accent_primary,
                                   uiText(en, "房间归属: %s", "Owner: %s"),
                                   sel_z->owner_unit_id >= 0 && !sel_z->owner_name.empty()
                                       ? sel_z->owner_name.c_str()
                                       : uiText(en, "未指派", "Unassigned"));
                if (sel_z->owner_unit_id >= 0) {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "解除归属", "Unassign"))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetRoomOwner;
                        cmd.phase8.building_id = sel_z->building_id;
                        cmd.phase8.unit_id = -1;
                        out_commands.push_back(std::move(cmd));
                    }
                }
                ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
                ImGui::InputTextWithHint("##M7OwnerSearch",
                                         uiText(en, "搜索市民(中/英/拼音)...", "Search citizens..."),
                                         zone_owner_search_.data(), zone_owner_search_.size());
                const std::string_view oq(zone_owner_search_.data());
                int shown = 0;
                for (const auto& c : zb->citizens) {
                    if (!c.is_adult) continue;
                    const std::string prof_tr = svToStr(i18n.translateTerm(c.raw_profession, eff_mode));
                    if (!oq.empty() &&
                        !matchesTextOrPinyin(c.display_name, oq) &&
                        !matchesTextOrPinyin(prof_tr, oq) &&
                        !matchesTextOrPinyin(c.raw_profession, oq)) {
                        continue;
                    }
                    ImGui::PushID(40000 + c.unit_id);
                    char clbl[128];
                    std::snprintf(clbl, sizeof(clbl),
                                  uiText(en, "指派归属: %s (%s)##AssignOwn", "Assign: %s (%s)##AssignOwn"),
                                  c.display_name.c_str(), prof_tr.c_str());
                    if (shown > 0) {
                        flowSameLineIfFits(ImGui::CalcTextSize(clbl, std::strstr(clbl, "##")).x + 16.0f * scale,
                                           4.0f * scale, det_max_x);
                    }
                    if (ImGui::SmallButton(clbl)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetRoomOwner;
                        cmd.phase8.building_id = sel_z->building_id;
                        cmd.phase8.unit_id = c.unit_id;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopID();
                    if (++shown >= 12) break;
                }
            }

            // 场所挂载面板
            const bool can_attach_location = (sel_z->zone_type_key == "MeetingHall");
            if (can_attach_location || sel_z->location_kind != LocationKind::None) {
                ImGui::Separator();
                ImGui::TextColored(palette.accent_primary,
                                   uiText(en, "场所挂载: %s%s%s", "Location: %s%s%s"),
                                   locationKindLabel(sel_z->location_kind, en),
                                   sel_z->location_name.empty() ? "" : " · ",
                                   sel_z->location_name.c_str());
                if (sel_z->location_kind != LocationKind::None) {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "解绑场所", "Unassign Location"))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::AttachCivzoneLocation;
                        cmd.phase8.building_id = sel_z->building_id;
                        cmd.phase8.location_kind = LocationKind::None;
                        cmd.phase8.location_id = -1;
                        out_commands.push_back(std::move(cmd));
                    }
                }

                if (can_attach_location) {
                    static constexpr LocationKind kLocKinds[] = {
                        LocationKind::Hospital,
                        LocationKind::Temple,
                        LocationKind::InnTavern,
                        LocationKind::Library,
                        LocationKind::Guildhall,
                    };
                    for (size_t i = 0; i < std::size(kLocKinds); ++i) {
                        const char* lvis = locationKindLabel(kLocKinds[i], en);
                        if (i > 0) {
                            flowSameLineIfFits(ImGui::CalcTextSize(lvis).x + 14.0f * scale, 3.0f * scale, det_max_x);
                        }
                        int pushed = 0;
                        pushPillColor(attach_loc_kind_ == kLocKinds[i], palette, pushed);
                        char llbl[48];
                        std::snprintf(llbl, sizeof(llbl), "%s##LocKind%zu", lvis, i);
                        if (ImGui::SmallButton(llbl)) {
                            attach_loc_kind_ = kLocKinds[i];
                            attach_existing_loc_id_ = -1;
                        }
                        if (pushed > 0) ImGui::PopStyleColor(pushed);
                    }

                    // 选择新建或挂载已有场所
                    const float combo_w = std::min(220.0f * scale, det_w * 0.45f);
                    ImGui::SetNextItemWidth(combo_w);
                    std::string loc_preview = uiText(en, "新建场所", "New Location");
                    for (const auto& loc : zb->locations) {
                        if (loc.location_id == attach_existing_loc_id_ && loc.kind == attach_loc_kind_) {
                            loc_preview = loc.display_name;
                            break;
                        }
                    }
                    if (ImGui::BeginCombo("##M7LocSelect", loc_preview.c_str())) {
                        if (ImGui::Selectable(uiText(en, "新建场所", "New Location"), attach_existing_loc_id_ == -1)) {
                            attach_existing_loc_id_ = -1;
                        }
                        for (const auto& loc : zb->locations) {
                            if (loc.kind != attach_loc_kind_) continue;
                            ImGui::PushID(loc.location_id);
                            if (ImGui::Selectable(loc.display_name.c_str(), attach_existing_loc_id_ == loc.location_id)) {
                                attach_existing_loc_id_ = loc.location_id;
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }

                    if (attach_existing_loc_id_ == -1 && attach_loc_kind_ == LocationKind::Temple) {
                        const float sub_w = std::min(180.0f * scale, det_w * 0.35f);
                        flowSameLineIfFits(sub_w, 6.0f * scale, det_max_x);
                        ImGui::SetNextItemWidth(sub_w);
                        const char* deity_preview = uiText(en, "泛神殿(无特定神明)", "No Specific Deity");
                        if (attach_deity_idx_ >= 0 && static_cast<size_t>(attach_deity_idx_) < zb->deities.size()) {
                            deity_preview = zb->deities[static_cast<size_t>(attach_deity_idx_)].display_name.c_str();
                        }
                        if (ImGui::BeginCombo("##M7DeityCombo", deity_preview)) {
                            if (ImGui::Selectable(uiText(en, "泛神殿(无特定神明)", "No Specific Deity"), attach_deity_idx_ == -1)) {
                                attach_deity_idx_ = -1;
                            }
                            for (size_t i = 0; i < zb->deities.size(); ++i) {
                                ImGui::PushID(static_cast<int>(i));
                                if (ImGui::Selectable(zb->deities[i].display_name.c_str(), attach_deity_idx_ == static_cast<int32_t>(i))) {
                                    attach_deity_idx_ = static_cast<int32_t>(i);
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndCombo();
                        }
                    } else if (attach_existing_loc_id_ == -1 && attach_loc_kind_ == LocationKind::Guildhall) {
                        const float sub_w = std::min(180.0f * scale, det_w * 0.35f);
                        flowSameLineIfFits(sub_w, 6.0f * scale, det_max_x);
                        ImGui::SetNextItemWidth(sub_w);
                        std::string prof_preview = uiText(en, "选择行会职业", "Select Guild Profession");
                        for (const auto& gp : zb->guild_professions) {
                            if (gp.profession_id == attach_guild_prof_id_) {
                                prof_preview = gp.display_name.empty()
                                    ? svToStr(i18n.translateTerm(gp.raw_key, eff_mode))
                                    : svToStr(i18n.translateTerm(gp.display_name, eff_mode));
                                break;
                            }
                        }
                        if (ImGui::BeginCombo("##M7GuildProfCombo", prof_preview.c_str())) {
                            for (const auto& gp : zb->guild_professions) {
                                const std::string gname = gp.display_name.empty()
                                    ? svToStr(i18n.translateTerm(gp.raw_key, eff_mode))
                                    : svToStr(i18n.translateTerm(gp.display_name, eff_mode));
                                ImGui::PushID(gp.profession_id);
                                if (ImGui::Selectable(gname.c_str(), attach_guild_prof_id_ == gp.profession_id)) {
                                    attach_guild_prof_id_ = gp.profession_id;
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndCombo();
                        }
                    }

                    const char* apply_loc = uiText(en, "应用场所挂载", "Apply Location");
                    flowSameLineIfFits(ImGui::CalcTextSize(apply_loc).x + 16.0f * scale, 6.0f * scale, det_max_x);
                    if (ImGui::SmallButton(apply_loc)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::AttachCivzoneLocation;
                        cmd.phase8.building_id = sel_z->building_id;
                        cmd.phase8.location_kind = attach_loc_kind_;
                        cmd.phase8.location_id = attach_existing_loc_id_;
                        if (attach_existing_loc_id_ == -1 && attach_loc_kind_ == LocationKind::Temple &&
                            attach_deity_idx_ >= 0 && static_cast<size_t>(attach_deity_idx_) < zb->deities.size()) {
                            const auto& d = zb->deities[static_cast<size_t>(attach_deity_idx_)];
                            cmd.phase8.deity_or_religion_id = d.id;
                            cmd.phase8.deity_is_religion = d.is_religion;
                        }
                        if (attach_existing_loc_id_ == -1 && attach_loc_kind_ == LocationKind::Guildhall) {
                            cmd.phase8.guild_profession_id = attach_guild_prof_id_;
                        }
                        out_commands.push_back(std::move(cmd));
                    }
                }
            }

            // 医院医疗物资配额卡（7 项医疗补给配对应物品图标 + 进度条卡片 + 缺口高亮）
            if (sel_z->location_kind == LocationKind::Hospital) {
                ImGui::Separator();
                const auto roles = sel_z->hospital_medical_roles;
                const char* appointed = uiText(en, "已任命", "Assigned");
                const char* missing = uiText(en, "缺员", "Missing");
                ImGui::TextColored(roles == 0x7u ? palette.healthy : palette.warning,
                                   uiText(en, "医院岗位: 诊断 %s · 手术 %s · 接骨 %s",
                                              "Hospital Staff: Diag. %s · Surg. %s · Bone %s"),
                                   roles & 0x1u ? appointed : missing,
                                   roles & 0x2u ? appointed : missing,
                                   roles & 0x4u ? appointed : missing);
                if (roles != 0x7u) {
                    calloutBanner("##M7HospStaffWarn",
                                  AlertSeverity::Warning,
                                  IconId::Wounded,
                                  uiText(en,
                                         "请在原版医院场所人员页任命医生或对应专科人员；首席医疗矮人不等同于医院岗位。",
                                         "Assign doctors or specialists in the vanilla Hospital location staff screen; Chief Medical Dwarf alone does not fill hospital roles."),
                                  icons, fonts, palette, scale, nullptr, false, det_w);
                }
                ImGui::TextColored(palette.accent_primary,
                                   uiText(en, "医院设施: 病床 %d · 手术台 %d · 牵引床 %d · 医疗箱 %d",
                                              "Hospital Furniture: Beds %d · Tables %d · Traction %d · Containers %d"),
                                   static_cast<int>(sel_z->hospital_beds),
                                   static_cast<int>(sel_z->hospital_tables),
                                   static_cast<int>(sel_z->hospital_traction_benches),
                                   static_cast<int>(sel_z->hospital_containers));

                struct HospSupplyCardDef {
                    const char* label;
                    const char* id;
                    ItemZoneSpriteId sprite;
                    int32_t cur_raw;
                    int32_t unit_scale;
                    int32_t* draft;
                };
                const HospSupplyCardDef supplies[7] = {
                    {uiText(en, "夹板",       "Splints"),         "##HospSplint", ItemZoneSpriteId::ItemSplint,    sel_z->count_splints,    1,     &zone_draft_splints_},
                    {uiText(en, "缝合线[轴]", "Thread [spools]"), "##HospThread", ItemZoneSpriteId::ItemThread,    sel_z->count_thread_raw, 15000, &zone_draft_thread_},
                    {uiText(en, "布匹[匹]",   "Cloth [bolts]"),   "##HospCloth",  ItemZoneSpriteId::ItemCloth,     sel_z->count_cloth_raw,  10000, &zone_draft_cloth_},
                    {uiText(en, "拐杖",       "Crutches"),        "##HospCrutch", ItemZoneSpriteId::ItemCrutch,    sel_z->count_crutches,   1,     &zone_draft_crutches_},
                    {uiText(en, "石膏粉[袋]", "Plaster [bags]"),  "##HospPowder", ItemZoneSpriteId::ItemPlaster,   sel_z->count_powder_raw, 150,   &zone_draft_powder_},
                    {uiText(en, "水桶",       "Buckets"),         "##HospBucket", ItemZoneSpriteId::ItemContainer, sel_z->count_buckets,    1,     &zone_draft_buckets_},
                    {uiText(en, "肥皂[块]",   "Soap [bars]"),     "##HospSoap",   ItemZoneSpriteId::ItemSoap,      sel_z->count_soap_raw,   150,   &zone_draft_soap_},
                };

                const float card_gap = 6.0f * scale;
                const int hcols = (det_w >= 430.0f * scale) ? 2 : 1;
                const float card_w = (det_w - card_gap * static_cast<float>(hcols - 1)) / static_cast<float>(hcols);
                const float card_h = 54.0f * scale;
                const float input_w = 88.0f * scale;

                for (int si = 0; si < 7; ++si) {
                    const auto& sup = supplies[si];
                    if (si % hcols != 0) {
                        ImGui::SameLine(0.0f, card_gap);
                    }
                    const int32_t cur_units = (sup.unit_scale > 1) ? (sup.cur_raw / sup.unit_scale) : sup.cur_raw;
                    const int64_t target_raw = static_cast<int64_t>(*sup.draft) * static_cast<int64_t>(sup.unit_scale);
                    const bool is_short = (static_cast<int64_t>(sup.cur_raw) < target_raw);
                    const bool is_zero_short = (is_short && sup.cur_raw <= 0);
                    const ImU32 st_col = is_zero_short ? palette.col_crisis
                                       : is_short      ? palette.col_warning
                                                       : palette.col_healthy;
                    const ImVec4 txt_col = is_zero_short ? palette.crisis
                                         : is_short      ? palette.warning
                                                         : palette.healthy;
                    const float frac = (target_raw > 0)
                        ? std::clamp(static_cast<float>(sup.cur_raw) / static_cast<float>(target_raw), 0.0f, 1.0f)
                        : 1.0f;

                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    const ImVec2 p1(p0.x + card_w, p0.y + card_h);
                    drawCardSection(ddl, p0, p1, palette, scale, false);
                    if (is_short) {
                        ddl->AddRectFilled(p0, p1,
                                           withAlphaCol(is_zero_short ? palette.crisis_container : palette.warning_container, 0.50f),
                                           palette.radius_card);
                        ddl->AddRect(p0, p1, withAlphaCol(txt_col, 0.72f), palette.radius_card, 0, 1.1f);
                    }
                    ddl->AddRectFilled(p0, ImVec2(p0.x + 3.5f * scale, p1.y),
                                       st_col, palette.radius_card, ImDrawFlags_RoundCornersLeft);

                    const float ic_sz = 20.0f * scale;
                    const ImVec2 ip0(p0.x + 9.0f * scale, p0.y + (card_h - ic_sz) * 0.5f);
                    icons.drawItemZoneIcon(ddl, sup.sprite, ip0, ImVec2(ip0.x + ic_sz, ip0.y + ic_sz), IM_COL32_WHITE);

                    const float mid_x = ip0.x + ic_sz + 7.0f * scale;
                    const float right_x = p1.x - input_w - 7.0f * scale;
                    const float gauge_x1 = std::max(mid_x + 36.0f * scale, right_x - 8.0f * scale);

                    ImGui::BeginGroup();
                    ImGui::SetCursorScreenPos(ImVec2(mid_x, p0.y + 6.0f * scale));
                    ImGui::TextColored(txt_col, uiText(en, "%s %d/%d", "%s %d/%d"),
                                       sup.label, static_cast<int>(cur_units), static_cast<int>(*sup.draft));

                    drawProgressGauge(ddl,
                                      ImVec2(mid_x, p0.y + 32.0f * scale),
                                      ImVec2(gauge_x1, p0.y + 41.0f * scale),
                                      frac, st_col, palette, scale);

                    ImGui::SetCursorScreenPos(ImVec2(right_x, p0.y + (card_h - ImGui::GetFrameHeight()) * 0.5f));
                    ImGui::SetNextItemWidth(input_w);
                    if (ImGui::InputInt(sup.id, sup.draft, 1, 5)) {
                        *sup.draft = std::clamp(*sup.draft, 0, 999);
                        zone_draft_dirty_ = true;
                    }
                    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
                    ImGui::Dummy(ImVec2(card_w, 0.0f));
                    ImGui::EndGroup();
                }

                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::SmallButton(uiText(en, "保存医院配额", "Save Hospital Quotas"))) {
                    emitConfigureCivzone(*sel_z, out_commands);
                    zone_draft_dirty_ = false;
                    synced_zone_gen_ = zb->generation;
                }
                ImGui::PopStyleColor();
            }

            // 牧场/陷坑生物指派列表（每只动物前置微型动物肖像）
            const bool is_pen = isKeyOneOf(sel_z->zone_type_key, "Pen", "PenPasture");
            const bool is_pond = isKeyOneOf(sel_z->zone_type_key, "Pond", "PitPond");
            if (is_pen || is_pond) {
                ImGui::Separator();
                ImGui::TextColored(palette.accent_primary,
                                   uiText(en, "牧场/陷坑生物指派 (已指派 %zu)", "Pen/Pit Creature Assignment (%zu assigned)"),
                                   sel_z->assigned_unit_ids.size());
                ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
                ImGui::InputTextWithHint("##M7AnimalSearch",
                                         uiText(en, "搜索动物(中/英/拼音)...", "Search creatures..."),
                                         zone_animal_search_.data(), zone_animal_search_.size());
                const std::string_view aq(zone_animal_search_.data());

                for (const auto& a : zb->animals) {
                    bool assigned = std::find(sel_z->assigned_unit_ids.begin(),
                                              sel_z->assigned_unit_ids.end(),
                                              a.unit_id) != sel_z->assigned_unit_ids.end();
                    if (is_pen && !a.is_tame && !assigned) {
                        continue;
                    }
                    if (is_pond && !a.can_assign_pond && !assigned) {
                        continue;
                    }
                    const std::string race_tr = svToStr(i18n.translateTerm(a.race_name, eff_mode));
                    if (!aq.empty() &&
                        !matchesTextOrPinyin(a.display_name, aq) &&
                        !matchesTextOrPinyin(race_tr, aq) &&
                        !matchesTextOrPinyin(a.race_name, aq)) {
                        continue;
                    }
                    ImGui::PushID(50000 + a.unit_id);

                    const float port_sz = 18.0f * scale;
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    const float py_off = std::max(0.0f, (ImGui::GetFrameHeight() - port_sz) * 0.5f);
                    icons.drawPortrait(ddl,
                                       portraitForUnit(a.race_name, "", a.is_male ? 1 : 0, true, a.is_adult ? 5 : 0),
                                       ImVec2(pp.x, pp.y + py_off),
                                       ImVec2(pp.x + port_sz, pp.y + py_off + port_sz),
                                       IM_COL32_WHITE);
                    ImGui::Dummy(ImVec2(port_sz, ImGui::GetFrameHeight()));
                    ImGui::SameLine(0.0f, 5.0f * scale);

                    char albl[256];
                    if (a.unit_missing) {
                        std::snprintf(albl, sizeof(albl),
                                      uiText(en, "%s [单位已失效]##AnimChk", "%s [Unit Missing]##AnimChk"),
                                      a.display_name.c_str());
                    } else {
                        std::snprintf(albl, sizeof(albl), "%s [%s · %s · %s%s%s%s%s]##AnimChk",
                                      a.display_name.c_str(),
                                      race_tr.c_str(),
                                      a.is_male ? uiText(en, "公", "Male") : uiText(en, "母", "Female"),
                                      a.is_adult ? uiText(en, "成年", "Adult") : uiText(en, "幼崽", "Young"),
                                      a.is_grazer ? uiText(en, " · 食草", " · Grazer") : "",
                                      a.is_caged ? uiText(en, " · 笼内", " · Caged") : "",
                                      a.is_pet ? uiText(en, " · 宠物", " · Pet") : "",
                                      a.is_tame ? "" : uiText(en, " · 未驯服", " · Untamed"));
                    }
                    if (ImGui::Checkbox(albl, &assigned)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetCivzoneAnimal;
                        cmd.phase8.building_id = sel_z->building_id;
                        cmd.phase8.unit_id = a.unit_id;
                        cmd.phase8.enable_flag = assigned;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopID();
                }
            }

            // 兵营军团指派矩阵
            if (sel_z->zone_type_key == "Barracks") {
                ImGui::Separator();
                ImGui::TextColored(palette.accent_primary, "%s",
                                   uiText(en, "兵营军团指派矩阵", "Barracks Squad Assignments"));

                struct SquadRowItem {
                    int32_t squad_id;
                    std::string name;
                };
                std::vector<SquadRowItem> squads;
                if (snapshot.military != nullptr) {
                    for (const auto& sq : snapshot.military->squads) {
                        squads.push_back({sq.squad_id, sq.display_name});
                    }
                }
                for (const auto& bsq : sel_z->barracks_squads) {
                    const bool exists = std::any_of(squads.begin(), squads.end(), [&](const SquadRowItem& s) {
                        return s.squad_id == bsq.squad_id;
                    });
                    if (!exists) {
                        squads.push_back({bsq.squad_id, bsq.squad_name});
                    }
                }

                if (squads.empty()) {
                    ImGui::TextColored(palette.text_secondary, "%s",
                                       uiText(en, "当前要塞尚无已编组军团", "No military squads formed"));
                } else {
                    for (const auto& sq : squads) {
                        auto& draft = zone_draft_squads_[sq.squad_id];
                        ImGui::PushID(60000 + sq.squad_id);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(sq.name.c_str());
                        {
                            const char* lbl = uiText(en, "住宿", "Sleep");
                            flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 8.0f * scale, det_max_x);
                            if (ImGui::Checkbox(lbl, &draft.sleep)) {
                                zone_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "训练", "Train");
                            flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 6.0f * scale, det_max_x);
                            if (ImGui::Checkbox(lbl, &draft.train)) {
                                zone_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "个人装备柜", "Indiv. Equip");
                            flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 6.0f * scale, det_max_x);
                            if (ImGui::Checkbox(lbl, &draft.indiv_eq)) {
                                zone_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "军团补给箱", "Squad Equip");
                            flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 28.0f * scale, 6.0f * scale, det_max_x);
                            if (ImGui::Checkbox(lbl, &draft.squad_eq)) {
                                zone_draft_dirty_ = true;
                            }
                        }
                        {
                            const char* lbl = uiText(en, "应用", "Apply");
                            flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 16.0f * scale, 8.0f * scale, det_max_x);
                            if (ImGui::SmallButton(lbl)) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetBarracksSquad;
                                cmd.phase8.building_id = sel_z->building_id;
                                cmd.phase8.squad_id = sq.squad_id;
                                cmd.phase8.squad_sleep = draft.sleep;
                                cmd.phase8.squad_train = draft.train;
                                cmd.phase8.squad_indiv_eq = draft.indiv_eq;
                                cmd.phase8.squad_squad_eq = draft.squad_eq;
                                out_commands.push_back(std::move(cmd));
                                zone_draft_dirty_ = false;
                                synced_zone_gen_ = zb->generation;
                            }
                        }
                        ImGui::PopID();
                    }
                }
            }
        }
    }
    ImGui::EndChild();
}

void M7ZonesBurrows::renderBurrowsTab(float scale,
                                      const FortressSnapshot& snapshot,
                                      const ModConfig& config,
                                      const I18nManager& i18n,
                                      const FontManager& fonts,
                                      const ThemePalette& palette,
                                      const IconAtlas& icons,
                                      std::vector<UiCommand>& out_commands) {
    (void)fonts;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const auto zb = snapshot.zones_burrows;
    const float row_max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;

    // 顶部战备横幅 + 新建防区栏（支持流式换行）
    const int32_t emergency_cnt = (zb != nullptr) ? zb->active_emergency_burrow_count : 0;
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float ic_sz = 16.0f * scale;
        const ImVec2 ip = ImGui::GetCursorScreenPos();
        icons.drawIcon(dl, IconId::Burrow,
                       ImVec2(ip.x, ip.y + 2.0f * scale),
                       ImVec2(ip.x + ic_sz, ip.y + 2.0f * scale + ic_sz),
                       emergency_cnt > 0 ? palette.col_warning : palette.col_healthy);
        ImGui::Dummy(ImVec2(ic_sz, ic_sz + 4.0f * scale));
        ImGui::SameLine(0.0f, 5.0f * scale);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(emergency_cnt > 0 ? palette.warning : palette.healthy,
                       uiText(en, "战备状态: 当前激活限行防区 %d 个", "Readiness: %d active burrow alert(s)"),
                       static_cast<int>(emergency_cnt));

    const float new_w = std::clamp(ImGui::GetContentRegionAvail().x * 0.32f, 140.0f * scale, 210.0f * scale);
    flowSameLineIfFits(new_w + 80.0f * scale, 12.0f * scale, row_max_x);
    ImGui::SetNextItemWidth(new_w);
    ImGui::InputTextWithHint("##M7NewBurrowName",
                             uiText(en, "输入新防区名称...", "New burrow name..."),
                             new_burrow_name_.data(), new_burrow_name_.size());
    ImGui::SameLine(0.0f, 4.0f * scale);
    if (ImGui::SmallButton(uiText(en, "新建防区", "New Burrow"))) {
        UiCommand cmd{};
        cmd.type = CommandType::CreateBurrow;
        cmd.phase8.custom_name = new_burrow_name_.data();
        out_commands.push_back(std::move(cmd));
        new_burrow_name_[0] = '\0';
    }

    if (zb == nullptr) {
        ImGui::TextColored(palette.text_secondary, "%s",
                           uiText(en, "正在等待防区快照刷新…", "Waiting for burrow snapshot..."));
        return;
    }

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float left_w = std::clamp(avail_w * 0.38f, 230.0f * scale, 380.0f * scale);

    // 左侧：防区列表（IconId::Burrow + 紧急限行/已暂停彩色状态药丸）
    if (ImGui::BeginChild("##M7BurrowList", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        if (zb->burrows.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "尚未创建防区，可在上方输入名称新建防区。",
                                          "No burrows yet. Enter a name above to create one."));
        } else {
            const float list_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
            for (const auto& b : zb->burrows) {
                ImGui::PushID(b.burrow_id);
                const bool sel = (selected_burrow_id_ == b.burrow_id);
                const std::string bname = b.display_name.empty() ? b.raw_name : b.display_name;

                // 防区图标
                const float ic_sz = 16.0f * scale;
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                icons.drawIcon(ldl, IconId::Burrow,
                               ImVec2(ip.x, ip.y + 1.0f * scale),
                               ImVec2(ip.x + ic_sz, ip.y + 1.0f * scale + ic_sz),
                               b.paused ? palette.col_text_secondary : palette.col_crisis);
                ImGui::Dummy(ImVec2(ic_sz, ic_sz + 2.0f * scale));
                ImGui::SameLine(0.0f, 5.0f * scale);

                char blbl[160];
                std::snprintf(blbl, sizeof(blbl),
                              uiText(en, "%s (%d格 · %zu人 · %s)##BurSel", "%s (%d tiles · %zu citizens · %s)##BurSel"),
                              bname.c_str(),
                              static_cast<int>(b.total_tiles),
                              b.assigned_unit_ids.size(),
                              b.paused ? uiText(en, "已暂停", "Paused") : uiText(en, "限行中", "Active"));
                if (ImGui::Selectable(blbl, sel)) {
                    selected_burrow_id_ = b.burrow_id;
                    burrow_draft_synced_ = false;
                    burrow_draft_dirty_ = false;
                }

                // 彩色状态药丸
                {
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(ldl, pp,
                                   b.paused ? uiText(en, "已暂停", "Paused") : uiText(en, "紧急限行", "Restricted"),
                                   b.paused ? palette.col_info : palette.col_crisis,
                                   palette, scale, &psz);
                    ImGui::Dummy(psz);
                }

                if (b.paused) {
                    const char* act_lbl = uiText(en, "紧急避难激活(限行)", "Activate Alert");
                    flowSameLineIfFits(ImGui::CalcTextSize(act_lbl).x + 16.0f * scale, 5.0f * scale, list_max_x);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.warning);
                    if (ImGui::SmallButton(act_lbl)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetBurrowPaused;
                        cmd.phase8.burrow_id = b.burrow_id;
                        cmd.phase8.burrow_paused = false;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor();
                } else {
                    const char* pau_lbl = uiText(en, "解除限行(暂停)", "Pause Alert");
                    flowSameLineIfFits(ImGui::CalcTextSize(pau_lbl).x + 16.0f * scale, 5.0f * scale, list_max_x);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::SmallButton(pau_lbl)) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetBurrowPaused;
                        cmd.phase8.burrow_id = b.burrow_id;
                        cmd.phase8.burrow_paused = true;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor();
                }
                {
                    const char* foc_lbl = uiText(en, "定位中心", "Focus Center");
                    flowSameLineIfFits(ImGui::CalcTextSize(foc_lbl).x + 16.0f * scale, 4.0f * scale, list_max_x);
                    if (ImGui::SmallButton(foc_lbl)) {
                        emitFocus(b.center_x, b.center_y, b.center_z, out_commands);
                    }
                }
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右侧：防区编辑、地图画笔与市民分配（带微型头像）
    if (ImGui::BeginChild("##M7BurrowDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImDrawList* ddl = ImGui::GetWindowDrawList();
        const BurrowDetailEntry* sel_b = nullptr;
        for (const auto& b : zb->burrows) {
            if (b.burrow_id == selected_burrow_id_) {
                sel_b = &b;
                break;
            }
        }
        if (sel_b == nullptr) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "请在左侧选择一个防区涂刷地块、修改名称或分配避难市民。",
                                          "Select a burrow on the left to paint tiles, rename, or assign citizens."));
        } else {
            syncBurrowDraft(*sel_b, zb->generation);

            const float det_w = ImGui::GetContentRegionAvail().x;
            const float det_max_x = ImGui::GetCursorScreenPos().x + det_w;

            // 防区编辑与删除（流式换行）
            ImGui::SetNextItemWidth(std::min(200.0f * scale, det_w * 0.40f));
            if (ImGui::InputText("##M7BurrowEditName", burrow_draft_name_.data(), burrow_draft_name_.size())) {
                burrow_draft_dirty_ = true;
            }
            {
                const char* lim_lbl = uiText(en, "仅限防区内车间", "Limit Workshops");
                flowSameLineIfFits(ImGui::CalcTextSize(lim_lbl).x + 28.0f * scale, 6.0f * scale, det_max_x);
                if (ImGui::Checkbox(lim_lbl, &burrow_draft_limit_ws_)) {
                    burrow_draft_dirty_ = true;
                }
            }
            {
                const char* sav_lbl = uiText(en, "保存防区设置", "Save Burrow");
                flowSameLineIfFits(ImGui::CalcTextSize(sav_lbl).x + 16.0f * scale, 6.0f * scale, det_max_x);
                if (ImGui::SmallButton(sav_lbl)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::RenameBurrow;
                    cmd.phase8.burrow_id = sel_b->burrow_id;
                    cmd.phase8.custom_name = burrow_draft_name_.data();
                    cmd.phase8.limit_workshops = burrow_draft_limit_ws_;
                    out_commands.push_back(std::move(cmd));
                    burrow_draft_dirty_ = false;
                    synced_burrow_gen_ = zb->generation;
                }
            }
            {
                const char* del_lbl = uiText(en, "删除防区", "Delete Burrow");
                flowSameLineIfFits(ImGui::CalcTextSize(del_lbl).x + 16.0f * scale, 6.0f * scale, det_max_x);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                if (ImGui::SmallButton(del_lbl)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::DeleteBurrow;
                    cmd.phase8.burrow_id = sel_b->burrow_id;
                    out_commands.push_back(std::move(cmd));
                    if (active_tool_ == M7BrushTool::BurrowPaint || active_tool_ == M7BrushTool::BurrowErase) {
                        clearActiveTool();
                    }
                }
                ImGui::PopStyleColor();
            }

            // 地图防区画笔（流式换行）
            ImGui::Spacing();
            {
                const char* lbl = uiText(en, "涂刷防区地块", "Paint Burrow Tiles");
                int pushed = 0;
                pushPillColor(active_tool_ == M7BrushTool::BurrowPaint, palette, pushed);
                if (ImGui::SmallButton(lbl)) {
                    active_tool_ = (active_tool_ == M7BrushTool::BurrowPaint) ? M7BrushTool::None : M7BrushTool::BurrowPaint;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }
            {
                const char* lbl = uiText(en, "擦除防区地块", "Erase Burrow Tiles");
                flowSameLineIfFits(ImGui::CalcTextSize(lbl).x + 16.0f * scale, 4.0f * scale, det_max_x);
                int pushed = 0;
                pushPillColor(active_tool_ == M7BrushTool::BurrowErase, palette, pushed);
                if (ImGui::SmallButton(lbl)) {
                    active_tool_ = (active_tool_ == M7BrushTool::BurrowErase) ? M7BrushTool::None : M7BrushTool::BurrowErase;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }
            {
                const char* vis = uiText(en, "清除画笔", "Clear Brush");
                flowSameLineIfFits(ImGui::CalcTextSize(vis).x + 16.0f * scale, 4.0f * scale, det_max_x);
                if (ImGui::SmallButton(uiText(en, "清除画笔##BurClearBrush", "Clear Brush##BurClearBrush"))) {
                    clearActiveTool();
                }
            }

            ImGui::Separator();
            // 市民分配列表（每行配微型肖像）
            size_t eligible_burrow_citizens = 0;
            for (const auto& c : zb->citizens) {
                if (c.can_assign_burrow) {
                    ++eligible_burrow_citizens;
                }
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "防区市民分配 (已指派 %zu / %zu)", "Burrow Citizens (%zu / %zu assigned)"),
                               sel_b->assigned_unit_ids.size(), eligible_burrow_citizens);
            const float cq_w = std::min(220.0f * scale, det_w * 0.45f);
            flowSameLineIfFits(cq_w, 8.0f * scale, det_max_x);
            ImGui::SetNextItemWidth(cq_w);
            ImGui::InputTextWithHint("##M7BurrowCitSearch",
                                     uiText(en, "搜索市民(中/英/拼音)...", "Search citizens..."),
                                     burrow_citizen_search_.data(), burrow_citizen_search_.size());
            const std::string_view cq(burrow_citizen_search_.data());

            const float col_gap = 8.0f * scale;
            const int cols = std::max(1, static_cast<int>((det_w + col_gap) / (200.0f * scale + col_gap)));
            const float col_w = (det_w - col_gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
            int idx = 0;
            for (const auto& c : zb->citizens) {
                bool assigned = std::find(sel_b->assigned_unit_ids.begin(),
                                          sel_b->assigned_unit_ids.end(),
                                          c.unit_id) != sel_b->assigned_unit_ids.end();
                if (!c.can_assign_burrow && !assigned) {
                    continue;
                }
                const std::string prof_tr = svToStr(i18n.translateTerm(c.raw_profession, eff_mode));
                if (!cq.empty() &&
                    !matchesTextOrPinyin(c.display_name, cq) &&
                    !matchesTextOrPinyin(prof_tr, cq) &&
                    !matchesTextOrPinyin(c.raw_profession, cq)) {
                    continue;
                }
                if (idx % cols != 0) {
                    ImGui::SameLine(0.0f, col_gap);
                }
                ImGui::PushID(70000 + c.unit_id);
                const ImVec2 cell_start = ImGui::GetCursorScreenPos();
                ImGui::BeginGroup();
                const float port_sz = 18.0f * scale;
                const float py_off = std::max(0.0f, (ImGui::GetFrameHeight() - port_sz) * 0.5f);
                icons.drawPortrait(ddl,
                                   portraitForUnit("Dwarf", c.raw_profession, (c.unit_id & 1) ? 1 : 0, false, c.is_adult ? 30 : 5),
                                   ImVec2(cell_start.x, cell_start.y + py_off),
                                   ImVec2(cell_start.x + port_sz, cell_start.y + py_off + port_sz),
                                   IM_COL32_WHITE);
                ImGui::Dummy(ImVec2(port_sz, ImGui::GetFrameHeight()));
                ImGui::SameLine(0.0f, 5.0f * scale);
                char clbl[128];
                std::snprintf(clbl, sizeof(clbl), "%s (%s)##BurCit", c.display_name.c_str(), prof_tr.c_str());
                if (ImGui::Checkbox(clbl, &assigned)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetBurrowUnit;
                    cmd.phase8.burrow_id = sel_b->burrow_id;
                    cmd.phase8.unit_id = c.unit_id;
                    cmd.phase8.enable_flag = assigned;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::SameLine(0.0f, 0.0f);
                const float used_w = ImGui::GetCursorScreenPos().x - cell_start.x;
                if (used_w < col_w) {
                    ImGui::Dummy(ImVec2(col_w - used_w, 0.0f));
                }
                ImGui::EndGroup();
                ImGui::PopID();
                ++idx;
            }
        }
    }
    ImGui::EndChild();
}

} // namespace modern_ui
