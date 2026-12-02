#include "m10_lifecycle.h"

#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <unordered_map>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kFullscreenFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus |
    ImGuiWindowFlags_NoScrollbar |
    ImGuiWindowFlags_NoScrollWithMouse;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

void copyStringToBuf(const std::string& src, char* dst, size_t dst_size) noexcept {
    if (dst == nullptr || dst_size == 0) {
        return;
    }
    const size_t n = std::min(src.size(), dst_size - 1);
    if (n > 0) {
        std::memcpy(dst, src.data(), n);
    }
    dst[n] = '\0';
}

const char* progressTitleForKind(LifecycleScreenKind kind, bool en) noexcept {
    switch (kind) {
        case LifecycleScreenKind::LoadGame:    return uiText(en, "正在载入存档", "Loading Save");
        case LifecycleScreenKind::SaveGame:    return uiText(en, "正在保存进度", "Saving Game");
        case LifecycleScreenKind::AdoptRegion: return uiText(en, "正在展开世界", "Loading Region");
        default:                               return uiText(en, "正在处理中", "Processing");
    }
}

const char* gameTypeLabel(int32_t game_type, std::string_view key, bool en) noexcept {
    if (key == "DWARF_MAIN" || game_type == 0) {
        return uiText(en, "要塞模式", "Fortress Mode");
    }
    if (key == "ADVENTURE_MAIN" || game_type == 1) {
        return uiText(en, "冒险者模式", "Adventure Mode");
    }
    if (key == "VIEW_LEGENDS" || game_type == 2) {
        return uiText(en, "世界编年史", "Legends");
    }
    if (key == "DWARF_RECLAIM" || game_type == 3) {
        return uiText(en, "光复旧寨", "Reclaim Fortress");
    }
    if (key == "DWARF_UNRETIRE" || game_type == 8) {
        return uiText(en, "重返要塞", "Unretire Fortress");
    }
    return nullptr;
}

const char* gameTypeDesc(int32_t game_type, std::string_view key, bool en) noexcept {
    if (key == "DWARF_MAIN" || game_type == 0) {
        return uiText(en,
                      "率领七名矮人开山建寨、经营工坊、抵御外敌，谱写要塞史诗",
                      "Lead seven dwarves to carve a fortress, run workshops, and defend against threats.");
    }
    if (key == "ADVENTURE_MAIN" || game_type == 1) {
        return uiText(en,
                      "扮演独行旅者游历世界、探索遗迹与地城、结交四方豪杰",
                      "Travel the world as a lone adventurer, explore ruins and dungeons, and meet its inhabitants.");
    }
    if (key == "VIEW_LEGENDS" || game_type == 2) {
        return uiText(en,
                      "查阅世界诞生的完整历史、文明兴衰、英雄谱系与传世神器",
                      "Explore the world's full history, civilizations, notable figures, and artifacts.");
    }
    return uiText(en, "以该模式进入当前世界", "Enter the current world in this mode.");
}

const char* skillTabLabel(int32_t tab, bool en) noexcept {
    switch (tab) {
        case 0:  return uiText(en, "核心", "Crucial");
        case 1:  return uiText(en, "劳动", "Labor");
        case 2:  return uiText(en, "战斗", "Combat");
        default: return uiText(en, "其他", "Other");
    }
}

const char* animalSexDisplay(std::string_view sex_label, bool en) noexcept {
    if (sex_label == "female") {
        return uiText(en, "雌", "F");
    }
    if (sex_label == "male") {
        return uiText(en, "雄", "M");
    }
    return "—";
}

std::string translateAnimalDisplayName(const EmbarkAnimalEntry& animal,
                                       const I18nManager& i18n,
                                       GlossaryMode mode) {
    if (mode == GlossaryMode::Original) {
        return animal.display_name.empty() ? animal.raw_name : animal.display_name;
    }
    std::string_view base = animal.raw_name.empty()
        ? std::string_view(animal.display_name)
        : std::string_view(animal.raw_name);
    const char* suffix = "";
    if (animal.display_name.size() > 10 &&
        animal.display_name.compare(animal.display_name.size() - 10, 10, " (hunting)") == 0) {
        suffix = "（狩猎）";
    } else if (animal.display_name.size() > 6 &&
               animal.display_name.compare(animal.display_name.size() - 6, 6, " (war)") == 0) {
        suffix = "（战兽）";
    }
    std::string out = svToStr(i18n.translateTerm(base, mode));
    out += suffix;
    return out;
}

std::string translateSupplyCategory(std::string_view cat_key,
                                    const I18nManager& i18n,
                                    GlossaryMode mode,
                                    bool en) {
    if (cat_key.empty()) {
        return uiText(en, "杂项", "Miscellaneous");
    }
    if (!en && mode == GlossaryMode::Original) {
        return svToStr(cat_key);
    }
    if (!en) {
        const std::string_view tr = i18n.translateTerm(cat_key, mode);
        if (tr != cat_key) {
            return svToStr(tr);
        }
    }
    if (cat_key == "DiggingImplements") return uiText(en, "挖掘工具", "Digging Implements");
    if (cat_key == "Wood") return uiText(en, "木材", "Wood");
    if (cat_key == "Stone") return uiText(en, "石材", "Stone");
    if (cat_key == "MetalBars") return uiText(en, "金属锭", "Metal Bars");
    if (cat_key == "StoneBlocks") return uiText(en, "石砖", "Stone Blocks");
    if (cat_key == "Leather") return uiText(en, "皮革", "Leather");
    if (cat_key == "ClothPlant" || cat_key == "ClothSilk" || cat_key == "ClothYarn") return uiText(en, "布料", "Cloth");
    if (cat_key == "ThreadPlant" || cat_key == "ThreadSilk" || cat_key == "ThreadYarn") return uiText(en, "丝线", "Thread");
    if (cat_key == "RopesPlant" || cat_key == "RopesSilk" || cat_key == "RopesYarn") return uiText(en, "绳索", "Ropes");
    if (cat_key == "BagsPlant" || cat_key == "BagsLeather" || cat_key == "BagsSilk" || cat_key == "BagsYarn") return uiText(en, "袋子", "Bags");
    if (cat_key == "Drinks") return uiText(en, "酒水", "Drinks");
    if (cat_key == "Meat") return uiText(en, "肉类", "Meat");
    if (cat_key == "Fish") return uiText(en, "鱼类", "Fish");
    if (cat_key == "Plants") return uiText(en, "植物作物", "Plants");
    if (cat_key == "Seeds") return uiText(en, "种子", "Seeds");
    if (cat_key == "FruitsNuts") return uiText(en, "果仁", "Fruits & Nuts");
    if (cat_key == "GardenVegetables") return uiText(en, "蔬菜", "Vegetables");
    if (cat_key == "Cheese") return uiText(en, "奶酪", "Cheese");
    if (cat_key == "Eggs") return uiText(en, "禽蛋", "Eggs");
    if (cat_key == "Powders") return uiText(en, "粉末", "Powders");
    if (cat_key == "Extracts") return uiText(en, "精华", "Extracts");
    if (cat_key == "Barrels") return uiText(en, "木桶", "Barrels");
    if (cat_key == "Buckets") return uiText(en, "水桶", "Buckets");
    if (cat_key == "Cages") return uiText(en, "笼子", "Cages");
    if (cat_key == "Anvils") return uiText(en, "铁砧", "Anvils");
    if (cat_key == "Weapons" || cat_key == "TrainingWeapons") return uiText(en, "武器", "Weapons");
    if (cat_key == "Ammo") return uiText(en, "弹药", "Ammo");
    if (cat_key == "Shields") return uiText(en, "盾牌", "Shields");
    if (cat_key == "Tools") return uiText(en, "工具", "Tools");
    if (cat_key == "Splints") return uiText(en, "夹板", "Splints");
    if (cat_key == "Crutches") return uiText(en, "拐杖", "Crutches");
    if (cat_key == "Quivers") return uiText(en, "箭袋", "Quivers");
    if (cat_key == "Backpacks") return uiText(en, "背包", "Backpacks");
    if (cat_key == "FlasksWaterskins") return uiText(en, "水壶", "Flasks & Waterskins");
    if (cat_key == "CupsMugsGoblets") return uiText(en, "杯具", "Cups & Mugs");
    if (cat_key == "Sand") return uiText(en, "沙土", "Sand");
    if (cat_key == "Clay") return uiText(en, "黏土", "Clay");
    if (cat_key == "Glass") return uiText(en, "玻璃", "Glass");
    if (cat_key == "Parchment") return uiText(en, "羊皮纸", "Parchment");
    if (cat_key == "Miscellaneous") return uiText(en, "杂项", "Miscellaneous");
    return svToStr(cat_key);
}

ImU32 rgbaWithAlpha(const ImVec4& base, float alpha) noexcept {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(base.x, base.y, base.z, std::clamp(alpha, 0.0f, 1.0f)));
}

std::string visibleLabelOf(const char* widget_id) {
    if (widget_id == nullptr) {
        return {};
    }
    const char* sep = std::strstr(widget_id, "##");
    if (sep == nullptr) {
        return std::string(widget_id);
    }
    return std::string(widget_id, static_cast<size_t>(sep - widget_id));
}

void drawTitleHeroBackdrop(ImDrawList* dl,
                           const ImVec2& display_size,
                           const IconAtlas& icons,
                           const ThemePalette& palette,
                           bool is_title_screen) {
    (void)palette;
    if (dl == nullptr || display_size.x <= 0.0f || display_size.y <= 0.0f) {
        return;
    }

    const ImVec2 p0(0.0f, 0.0f);
    const ImVec2 p1 = display_size;
    // 深暖褐暗角晕影基色（#170F0A），稳固托起 title_hero.png 与前景暖黄卷轴浮岛
    const ImVec4 base(0.09f, 0.06f, 0.04f, 1.0f);

    // 深暖褐底层，确保图未加载或透明边缘仍具古籍厚重质感
    dl->AddRectFilled(p0, p1, rgbaWithAlpha(base, 1.0f));

    if (icons.hasTitleHero()) {
        const ImVec2 hero_sz = icons.titleHeroSize();
        if (hero_sz.x > 0.0f && hero_sz.y > 0.0f) {
            const float disp_aspect = display_size.x / display_size.y;
            const float tex_aspect = hero_sz.x / hero_sz.y;
            ImVec2 uv0(0.0f, 0.0f);
            ImVec2 uv1(1.0f, 1.0f);
            if (disp_aspect > tex_aspect) {
                const float vis_v = tex_aspect / disp_aspect;
                const float pad_v = (1.0f - vis_v) * 0.5f;
                uv0.y = pad_v;
                uv1.y = 1.0f - pad_v;
            } else if (tex_aspect > disp_aspect) {
                const float vis_u = disp_aspect / tex_aspect;
                const float pad_u = (1.0f - vis_u) * 0.5f;
                uv0.x = pad_u;
                uv1.x = 1.0f - pad_u;
            }
            // Subdivide large fullscreen quads into an 8x8 tile grid so SDL2 software/fallback
            // renderers never hit SDL_RenderGeometry's fixed-point "triangle area overflow".
            constexpr int kGridX = 8;
            constexpr int kGridY = 8;
            for (int gy = 0; gy < kGridY; ++gy) {
                const float ty0 = static_cast<float>(gy) / static_cast<float>(kGridY);
                const float ty1 = static_cast<float>(gy + 1) / static_cast<float>(kGridY);
                const float py0 = p0.y + (p1.y - p0.y) * ty0;
                const float py1 = p0.y + (p1.y - p0.y) * ty1;
                const float v0 = uv0.y + (uv1.y - uv0.y) * ty0;
                const float v1 = uv0.y + (uv1.y - uv0.y) * ty1;
                for (int gx = 0; gx < kGridX; ++gx) {
                    const float tx0 = static_cast<float>(gx) / static_cast<float>(kGridX);
                    const float tx1 = static_cast<float>(gx + 1) / static_cast<float>(kGridX);
                    const float px0 = p0.x + (p1.x - p0.x) * tx0;
                    const float px1 = p0.x + (p1.x - p0.x) * tx1;
                    const float u0 = uv0.x + (uv1.x - uv0.x) * tx0;
                    const float u1 = uv0.x + (uv1.x - uv0.x) * tx1;
                    dl->AddImage(icons.titleHeroTexture(),
                                 ImVec2(px0, py0),
                                 ImVec2(px1, py1),
                                 ImVec2(u0, v0),
                                 ImVec2(u1, v1),
                                 IM_COL32_WHITE);
                }
            }
        }
    }

    if (is_title_screen) {
        // 标题页：左侧深暗托起导航与正文，右侧轻度渐变（0.18~0.26）清晰透出黑曜石柱厅与熔炉岩浆瀑布光影
        const ImU32 tl = rgbaWithAlpha(base, 0.74f);
        const ImU32 tr = rgbaWithAlpha(base, 0.18f);
        const ImU32 br = rgbaWithAlpha(base, 0.26f);
        const ImU32 bl = rgbaWithAlpha(base, 0.80f);
        dl->AddRectFilledMultiColor(p0, p1, tl, tr, br, bl);

        // 顶部与底部柔和径向暗角，右侧更通透以保留主图纵深层次
        const float top_h = display_size.y * 0.20f;
        const float bot_h = display_size.y * 0.24f;
        const ImU32 clear_col = rgbaWithAlpha(base, 0.0f);
        const ImU32 edge_left = rgbaWithAlpha(base, 0.36f);
        const ImU32 edge_right = rgbaWithAlpha(base, 0.18f);
        dl->AddRectFilledMultiColor(p0, ImVec2(p1.x, top_h), edge_left, edge_right, clear_col, clear_col);
        dl->AddRectFilledMultiColor(ImVec2(0.0f, p1.y - bot_h), p1, clear_col, clear_col, edge_right, edge_left);
    } else {
        // 非标题页（选址/出发/进度/模式）：加深遮罩至 ~0.86 保证高密度信息清晰阅读
        const ImU32 tl = rgbaWithAlpha(base, 0.88f);
        const ImU32 tr = rgbaWithAlpha(base, 0.84f);
        const ImU32 br = rgbaWithAlpha(base, 0.86f);
        const ImU32 bl = rgbaWithAlpha(base, 0.90f);
        dl->AddRectFilledMultiColor(p0, p1, tl, tr, br, bl);
    }
}

bool renderFilterPill(const char* label,
                      bool active,
                      const ThemePalette& palette,
                      float scale,
                      bool is_first,
                      float max_x) {
    const std::string visible = visibleLabelOf(label);
    const float chip_w = ImGui::CalcTextSize(visible.c_str()).x + 20.0f * scale;
    if (!is_first) {
        const float next_x = ImGui::GetItemRectMax().x + 6.0f * scale + chip_w;
        if (next_x <= max_x) {
            ImGui::SameLine(0.0f, 6.0f * scale);
        }
    }
    return filterChip(label, visible.c_str(), active, palette, scale);
}

bool renderM10IconAction(const char* widget_id,
                         IconId icon,
                         bool enabled,
                         bool active,
                         ImU32 accent_col,
                         const IconAtlas& icons,
                         const FontManager& fonts,
                         const ThemePalette& palette,
                         float scale,
                         const ImVec2& size) {
    const std::string visible = visibleLabelOf(widget_id);
    ImGui::BeginDisabled(!enabled);
    const bool clicked = iconActionButton(widget_id,
                                          icon,
                                          visible.c_str(),
                                          active,
                                          accent_col,
                                          icons,
                                          fonts,
                                          palette,
                                          scale,
                                          size);
    if (!enabled) {
        const ImVec2 p0 = ImGui::GetItemRectMin();
        const ImVec2 p1 = ImGui::GetItemRectMax();
        const float r = std::min(palette.radius_control, (p1.y - p0.y) * 0.5f);
        ImGui::GetWindowDrawList()->AddRectFilled(p0, p1, rgbaWithAlpha(palette.surface_dim, 0.52f), r);
    }
    ImGui::EndDisabled();
    return clicked;
}

void drawChildFloatingIsland(const ImVec2& size,
                             const ThemePalette& palette,
                             float scale) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    drawFloatingIsland(ImGui::GetWindowDrawList(), p0, ImVec2(p0.x + size.x, p0.y + size.y), palette, scale);
}

void emitLegacyPassthrough(std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::LifecycleToggleLegacyPassthrough;
    cmd.bool_arg = true;
    out_commands.push_back(std::move(cmd));
}

void renderSiteSelectScreenImpl(const ImVec2& display_size,
                                float scale,
                                const Phase10SiteSelectSnapshot& site,
                                bool en,
                                const FontManager& fonts,
                                const ThemePalette& palette,
                                int32_t& site_drag_last_x,
                                int32_t& site_drag_last_y,
                                std::vector<UiCommand>& out_commands);

} // namespace

void M10Lifecycle::resetSessionState() noexcept {
    title_tab_initialized_ = false;
    title_tab_ = TitleRightTab::ContinueSaves;
    selected_timeline_world_index_ = -1;
    save_search_[0] = '\0';
    region_search_[0] = '\0';

    site_drag_last_x_ = -1;
    site_drag_last_y_ = -1;

    embark_tab_ = EmbarkTab::Dwarves;
    selected_dwarf_index_ = 0;
    selected_profile_index_ = 0;
    skill_tab_filter_ = -1;
    supply_category_filter_ = -1;
    supplies_show_catalog_ = false;
    animals_chosen_only_ = false;
    open_embark_confirm_popup_ = false;

    skill_search_[0] = '\0';
    supply_search_[0] = '\0';
    animal_search_[0] = '\0';

    fort_name_buf_[0] = '\0';
    group_name_buf_[0] = '\0';
    synced_fort_name_.clear();
    synced_group_name_.clear();
    names_synced_ = false;

    synced_dwarf_index_ = -1;
    dwarf_first_buf_[0] = '\0';
    dwarf_nick_buf_[0] = '\0';
    synced_dwarf_first_.clear();
    synced_dwarf_nick_.clear();
}

void M10Lifecycle::syncEmbarkNameDrafts(const Phase10EmbarkSetupSnapshot& embark) {
    if (!names_synced_ ||
        embark.fort_name != synced_fort_name_ ||
        embark.group_name != synced_group_name_) {
        copyStringToBuf(embark.fort_name, fort_name_buf_, sizeof(fort_name_buf_));
        copyStringToBuf(embark.group_name, group_name_buf_, sizeof(group_name_buf_));
        synced_fort_name_ = embark.fort_name;
        synced_group_name_ = embark.group_name;
        names_synced_ = true;
    }
}

void M10Lifecycle::syncSelectedDwarfDrafts(const EmbarkDwarfEntry& dwarf) {
    if (synced_dwarf_index_ != dwarf.index ||
        dwarf.first_name != synced_dwarf_first_ ||
        dwarf.nickname != synced_dwarf_nick_) {
        copyStringToBuf(dwarf.first_name, dwarf_first_buf_, sizeof(dwarf_first_buf_));
        copyStringToBuf(dwarf.nickname, dwarf_nick_buf_, sizeof(dwarf_nick_buf_));
        synced_dwarf_index_ = dwarf.index;
        synced_dwarf_first_ = dwarf.first_name;
        synced_dwarf_nick_ = dwarf.nickname;
    }
}

void M10Lifecycle::render(const ImVec2& display_size,
                          float scale,
                          const FortressSnapshot& snapshot,
                          const ModConfig& config,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas& icons,
                          std::vector<UiCommand>& out_commands,
                          bool* out_toggle_settings) {
    if (out_toggle_settings != nullptr) {
        *out_toggle_settings = false;
    }
    const auto& lc = snapshot.lifecycle;
    const LifecycleScreenKind screen = (lc != nullptr) ? lc->screen : LifecycleScreenKind::None;
    const bool is_title = (screen == LifecycleScreenKind::Title);

    const float pad_x = std::min((is_title ? 20.0f : 16.0f) * scale, display_size.x * 0.025f);
    const float pad_y = std::min((is_title ? 20.0f : 14.0f) * scale, display_size.y * 0.025f);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    if (ImGui::Begin("##ModernUiM10Lifecycle", nullptr, kFullscreenFlags)) {
        drawTitleHeroBackdrop(ImGui::GetWindowDrawList(), display_size, icons, palette, is_title);

        switch (screen) {
            case LifecycleScreenKind::Title:
                renderTitleScreen(display_size, scale, lc->title, config, i18n, fonts, palette, icons, out_commands, out_toggle_settings);
                break;
            case LifecycleScreenKind::LoadGame:
            case LifecycleScreenKind::SaveGame:
            case LifecycleScreenKind::AdoptRegion:
                renderProgressScreen(display_size, scale, screen, lc->progress, config, i18n, fonts, palette);
                break;
            case LifecycleScreenKind::ChooseGameType:
                renderChooseGameTypeScreen(display_size, scale, lc->choose_game_type, config, i18n, fonts, palette, out_commands);
                break;
            case LifecycleScreenKind::ChooseStartSite:
                renderSiteSelectScreenImpl(display_size, scale, lc->site_select, i18n.isEnglishUi(),
                                           fonts, palette, site_drag_last_x_, site_drag_last_y_, out_commands);
                break;
            case LifecycleScreenKind::SetupDwarfGame:
                renderEmbarkSetupScreen(display_size, scale, lc->embark_setup, config, i18n, fonts, palette, out_commands);
                break;
            case LifecycleScreenKind::None:
            default: {
                const ImVec2 avail = ImGui::GetContentRegionAvail();
                const char* msg = uiText(i18n, "正在同步界面状态...", "Syncing screen state...");
                const ImVec2 sz = ImGui::CalcTextSize(msg);
                ImGui::SetCursorPos(ImVec2(
                    std::max(pad_x, (avail.x - sz.x) * 0.5f),
                    std::max(pad_y, (avail.y - sz.y) * 0.5f)));
                ImGui::TextColored(palette.on_seal, "%s", msg);
                break;
            }
        }
    }
    ImGui::End();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void M10Lifecycle::renderTitleScreen(const ImVec2& display_size,
                                     float scale,
                                     const Phase10TitleSnapshot& title,
                                     const ModConfig& config,
                                     const I18nManager& i18n,
                                     const FontManager& fonts,
                                     const ThemePalette& palette,
                                     const IconAtlas& icons,
                                     std::vector<UiCommand>& out_commands,
                                     bool* out_toggle_settings) {
    (void)display_size;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    if (!title_tab_initialized_) {
        title_tab_ = (!title.saves.empty() && title.can_continue)
            ? TitleRightTab::ContinueSaves
            : TitleRightTab::ExistingWorlds;
        title_tab_initialized_ = true;
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = std::min(18.0f * scale, avail.x * 0.022f);
    const float nav_w = std::clamp(268.0f * scale, 215.0f, std::max(215.0f, avail.x * 0.34f));
    const float remain_w = std::max(220.0f, avail.x - nav_w - gap);
    const float right_w = (avail.x >= 960.0f * scale)
        ? std::max(220.0f, std::min(remain_w, std::max(540.0f * scale, avail.x * 0.48f)))
        : remain_w;

    // 标题页左右卷轴浮岛保持高不透明度（0.95），确保深铁胆墨在暖黄卷轴上高对比清晰可读
    ThemePalette title_island_palette = palette;
    title_island_palette.surface_container_low.w = 0.95f;
    title_island_palette.col_surface_low = rgbaWithAlpha(palette.surface_container_low, 0.95f);

    // 左侧导航浮岛（支持纵向滚动，确保 1280x800 @ 2.0x 下全部按钮可达）
    drawChildFloatingIsland(ImVec2(nav_w, avail.y), title_island_palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 14.0f * scale));
    if (ImGui::BeginChild("##M10TitleNav", ImVec2(nav_w, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        ImFont* hero_font = (fonts.displayFont() != nullptr) ? fonts.displayFont() : fonts.titleFont();
        if (hero_font != nullptr) {
            ImGui::PushFont(hero_font);
        }
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "矮人要塞", "Dwarf Fortress"));
        if (hero_font != nullptr) {
            ImGui::PopFont();
        }

        // 柔和强调色胶囊徽标
        {
            ImVec2 pill_sz{};
            const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            drawStatusPill(ImGui::GetWindowDrawList(),
                           pill_pos,
                           uiText(en, "现代界面 v2.0", "Modern UI v2.0"),
                           palette.col_accent_primary,
                           palette,
                           scale,
                           &pill_sz);
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::Dummy(ImVec2(pill_sz.x, pill_sz.y + 2.0f * scale));
        }

        if (!title.version_text.empty()) {
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::TextColored(palette.text_tertiary, "%s", title.version_text.c_str());
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float btn_w = std::max(120.0f, ImGui::GetContentRegionAvail().x);
        const float btn_h = ImGui::GetFrameHeight() + 8.0f * scale;
        const ImVec2 btn_sz(btn_w, btn_h);

        auto navTabBtn = [&](const char* widget_id, IconId icon, bool enabled, bool active, auto on_click) {
            if (renderM10IconAction(widget_id,
                                    icon,
                                    enabled,
                                    active,
                                    active ? palette.col_accent_primary : 0,
                                    icons,
                                    fonts,
                                    palette,
                                    scale,
                                    btn_sz)) {
                on_click();
            }
            ImGui::Spacing();
        };

        navTabBtn(uiText(en, "继续游玩##M10TitleContinue", "Continue Playing##M10TitleContinue"),
                  IconId::Play,
                  title.can_continue,
                  title_tab_ == TitleRightTab::ContinueSaves,
                  [&]() { title_tab_ = TitleRightTab::ContinueSaves; });

        navTabBtn(uiText(en, "开始新游戏##M10TitleStartWorld", "Start New Game##M10TitleStartWorld"),
                  IconId::Missions,
                  title.can_start_world,
                  title_tab_ == TitleRightTab::ExistingWorlds,
                  [&]() { title_tab_ = TitleRightTab::ExistingWorlds; });

        if (renderM10IconAction(uiText(en, "创建新世界##M10TitleNewWorld", "Create New World##M10TitleNewWorld"),
                                IconId::Layers,
                                title.can_new_world,
                                false,
                                0,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 2; // NewWorld
            out_commands.push_back(std::move(cmd));
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (renderM10IconAction(uiText(en, "模组管理##M10TitleMods", "Mods##M10TitleMods"),
                                IconId::Artifacts,
                                title.can_mods,
                                false,
                                0,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 4; // Mods
            out_commands.push_back(std::move(cmd));
        }
        ImGui::Spacing();

        if (renderM10IconAction(uiText(en, "原版设置##M10TitleNativeSettings", "Game Settings##M10TitleNativeSettings"),
                                IconId::SystemMenu,
                                title.can_settings,
                                false,
                                0,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 5; // Settings
            out_commands.push_back(std::move(cmd));
        }
        ImGui::Spacing();

        if (renderM10IconAction(uiText(en, "界面设置##M10TitleUiSettings", "UI Settings##M10TitleUiSettings"),
                                IconId::Settings,
                                true,
                                false,
                                0,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            if (out_toggle_settings != nullptr) {
                *out_toggle_settings = true;
            }
        }
        ImGui::Spacing();

        if (renderM10IconAction(uiText(en, "原版界面##M10TitleLegacy", "Classic UI##M10TitleLegacy"),
                                IconId::Glossary,
                                true,
                                false,
                                0,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            emitLegacyPassthrough(out_commands);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (renderM10IconAction(uiText(en, "退出游戏##M10TitleQuit", "Quit##M10TitleQuit"),
                                IconId::Clear,
                                true,
                                true,
                                palette.col_crisis,
                                icons,
                                fonts,
                                palette,
                                scale,
                                btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleQuit;
            out_commands.push_back(std::move(cmd));
        }

        if (!title.copyright_text.empty()) {
            ImGui::Spacing();
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::TextColored(palette.text_tertiary, "%s", title.copyright_text.c_str());
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, gap);

    // 右侧内容浮岛
    drawChildFloatingIsland(ImVec2(right_w, avail.y), title_island_palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 14.0f * scale));
    if (ImGui::BeginChild("##M10TitleContent", ImVec2(right_w, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (!title.status_message.empty()) {
            const std::string status_tr = svToStr(i18n.translateTerm(title.status_message, eff_mode));
            ImGui::TextColored(palette.warning, "%s", status_tr.c_str());
            ImGui::Separator();
        }

        if (title_tab_ == TitleRightTab::ContinueSaves) {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s",
                               uiText(en, "继续游玩 · 存档与时间线", "Continue Playing · Saves & Timelines"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::Spacing();

            // 搜索栏
            const float clear_w = (save_search_[0] != '\0')
                ? (ImGui::CalcTextSize(uiText(en, "清空", "Clear")).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
                : 0.0f;
            ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
            ImGui::InputTextWithHint("##M10SaveSearch",
                                     uiText(en, "搜索要塞名 / 世界名 / 拼音...", "Search fortress or world..."),
                                     save_search_, sizeof(save_search_));
            if (save_search_[0] != '\0') {
                ImGui::SameLine();
                if (ImGui::Button(uiText(en, "清空##M10SaveSearchClear", "Clear##M10SaveSearchClear"))) {
                    save_search_[0] = '\0';
                }
            }

            // 校验当前选中的时间线仍存在
            if (selected_timeline_world_index_ >= 0) {
                const bool exists = std::any_of(title.timelines.begin(), title.timelines.end(), [&](const auto& tl) {
                    return tl.world_index == selected_timeline_world_index_;
                });
                if (!exists) {
                    selected_timeline_world_index_ = -1;
                }
            }

            // 时间线筛选胶囊
            if (!title.timelines.empty()) {
                ImGui::Spacing();
                const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
                if (renderFilterPill(uiText(en, "全部时间线##M10TimelineAll", "All Timelines##M10TimelineAll"),
                                     selected_timeline_world_index_ < 0,
                                     palette,
                                     scale,
                                     true,
                                     max_x)) {
                    selected_timeline_world_index_ = -1;
                }
                for (const auto& tl : title.timelines) {
                    char pill_buf[160];
                    const char* tl_name = tl.world_name.empty() ? tl.folder_name.c_str() : tl.world_name.c_str();
                    std::snprintf(pill_buf,
                                  sizeof(pill_buf),
                                  "%s (%d)##M10Tl_%d",
                                  tl_name,
                                  static_cast<int>(tl.save_count),
                                  static_cast<int>(tl.world_index));
                    if (renderFilterPill(pill_buf,
                                         selected_timeline_world_index_ == tl.world_index,
                                         palette,
                                         scale,
                                         false,
                                         max_x)) {
                        selected_timeline_world_index_ = tl.world_index;
                    }
                }
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // 存档卡片列表
            if (ImGui::BeginChild("##M10SaveList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
                const std::string_view q(save_search_);
                int shown = 0;
                const float list_w = ImGui::GetContentRegionAvail().x;
                const float load_btn_w = std::max(
                    118.0f * scale,
                    ImGui::CalcTextSize(uiText(en, "载入存档", "Load Save")).x + 42.0f * scale);
                const float load_btn_h = ImGui::GetFrameHeight() + 6.0f * scale;
                const bool stack_btn = (list_w < load_btn_w * 2.4f);

                for (size_t i = 0; i < title.saves.size(); ++i) {
                    const auto& save = title.saves[i];
                    if (selected_timeline_world_index_ >= 0 && save.world_index != selected_timeline_world_index_) {
                        continue;
                    }
                    if (!q.empty() &&
                        !matchesTextOrPinyin(save.fort_name, q) &&
                        !matchesTextOrPinyin(save.world_name, q) &&
                        !matchesTextOrPinyin(save.folder_name, q)) {
                        continue;
                    }
                    ++shown;
                    ImGui::PushID(save.flat_index >= 0 ? save.flat_index : static_cast<int>(i));
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->ChannelsSplit(2);
                    dl->ChannelsSetCurrent(1);

                    const ImVec2 card_min = ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    ImGui::Indent(12.0f * scale);

                    const char* fort_disp = save.fort_name.empty()
                        ? uiText(en, "未命名要塞", "Unnamed Fortress")
                        : save.fort_name.c_str();
                    const char* mode_lbl = gameTypeLabel(save.game_type, {}, en);
                    ImGui::TextColored(palette.text_primary, "%s", fort_disp);
                    if (mode_lbl != nullptr) {
                        ImGui::SameLine(0.0f, 8.0f * scale);
                        ImVec2 pill_sz{};
                        drawStatusPill(dl,
                                       ImGui::GetCursorScreenPos(),
                                       mode_lbl,
                                       palette.col_accent_primary,
                                       palette,
                                       scale,
                                       &pill_sz);
                        ImGui::Dummy(pill_sz);
                    }
                    ImGui::TextColored(palette.text_secondary,
                                       uiText(en,
                                              "世界: %s  ·  第 %d 年  ·  目录: %s",
                                              "World: %s  ·  Year %d  ·  Folder: %s"),
                                       save.world_name.empty() ? "—" : save.world_name.c_str(),
                                       static_cast<int>(save.year),
                                       save.folder_name.c_str());

                    const bool can_load = (save.world_index >= 0 && !save.folder_name.empty());
                    if (!stack_btn) {
                        const float btn_x = card_min.x + list_w - load_btn_w - 12.0f * scale;
                        const float btn_y = card_min.y + 12.0f * scale;
                        ImGui::SetCursorScreenPos(ImVec2(btn_x, btn_y));
                    }
                    const float action_w = stack_btn ? std::max(100.0f, list_w - 24.0f * scale) : load_btn_w;
                    if (renderM10IconAction(uiText(en, "载入存档##LoadSave", "Load Save##LoadSave"),
                                            IconId::Play,
                                            can_load,
                                            true,
                                            palette.col_healthy,
                                            icons,
                                            fonts,
                                            palette,
                                            scale,
                                            ImVec2(action_w, load_btn_h))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleTitleLoadSave;
                        cmd.phase10.world_index = save.world_index;
                        cmd.phase10.save_folder = save.folder_name;
                        out_commands.push_back(std::move(cmd));
                    }

                    ImGui::Unindent(12.0f * scale);
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    const float card_max_y = std::max(ImGui::GetCursorScreenPos().y,
                                                      card_min.y + load_btn_h + 24.0f * scale);
                    ImGui::SetCursorScreenPos(ImVec2(card_min.x, card_max_y));
                    const ImVec2 card_max(card_min.x + list_w, card_max_y);
                    const bool card_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                                              ImGui::IsMouseHoveringRect(card_min, card_max);

                    dl->ChannelsSetCurrent(0);
                    drawCardSection(dl, card_min, card_max, palette, scale, card_hovered);
                    if (card_hovered) {
                        dl->AddRect(card_min, card_max, palette.col_outline_strong, palette.radius_card, 0, 1.2f);
                    }
                    dl->ChannelsMerge();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    ImGui::PopID();
                }

                if (shown == 0) {
                    ImGui::TextColored(palette.text_secondary, "%s",
                                       title.saves.empty()
                                           ? uiText(en, "当前尚无已保存的游玩存档", "No saved games available yet")
                                           : uiText(en, "未找到匹配的存档", "No matching saves found"));
                }
            }
            ImGui::EndChild();
        } else {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s",
                               uiText(en, "开始新游戏 · 既有世界", "Start New Game · Existing Worlds"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::Spacing();

            const float clear_w = (region_search_[0] != '\0')
                ? (ImGui::CalcTextSize(uiText(en, "清空", "Clear")).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
                : 0.0f;
            ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
            ImGui::InputTextWithHint("##M10RegionSearch",
                                     uiText(en, "搜索世界名 / 目录名 / 拼音...", "Search world or folder..."),
                                     region_search_, sizeof(region_search_));
            if (region_search_[0] != '\0') {
                ImGui::SameLine();
                if (ImGui::Button(uiText(en, "清空##M10RegionSearchClear", "Clear##M10RegionSearchClear"))) {
                    region_search_[0] = '\0';
                }
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::BeginChild("##M10RegionList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
                const std::string_view q(region_search_);
                int shown = 0;
                const float list_w = ImGui::GetContentRegionAvail().x;
                const float start_btn_w = std::max(
                    118.0f * scale,
                    ImGui::CalcTextSize(uiText(en, "进入世界", "Enter World")).x + 42.0f * scale);
                const float start_btn_h = ImGui::GetFrameHeight() + 6.0f * scale;
                const bool stack_btn = (list_w < start_btn_w * 2.4f);

                for (size_t i = 0; i < title.regions.size(); ++i) {
                    const auto& reg = title.regions[i];
                    if (!q.empty() &&
                        !matchesTextOrPinyin(reg.display_name, q) &&
                        !matchesTextOrPinyin(reg.folder_name, q)) {
                        continue;
                    }
                    ++shown;
                    ImGui::PushID(reg.region_index >= 0 ? reg.region_index : static_cast<int>(i));
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->ChannelsSplit(2);
                    dl->ChannelsSetCurrent(1);

                    const ImVec2 card_min = ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    ImGui::Indent(12.0f * scale);

                    const char* reg_disp = reg.display_name.empty() ? reg.folder_name.c_str() : reg.display_name.c_str();
                    ImGui::TextColored(palette.text_primary, "%s", reg_disp);
                    ImGui::TextColored(palette.text_secondary,
                                       uiText(en, "世界目录: %s", "Folder: %s"),
                                       reg.folder_name.c_str());

                    const bool can_enter = (reg.region_index >= 0);
                    if (!stack_btn) {
                        const float btn_x = card_min.x + list_w - start_btn_w - 12.0f * scale;
                        const float btn_y = card_min.y + 12.0f * scale;
                        ImGui::SetCursorScreenPos(ImVec2(btn_x, btn_y));
                    }
                    const float action_w = stack_btn ? std::max(100.0f, list_w - 24.0f * scale) : start_btn_w;
                    if (renderM10IconAction(uiText(en, "进入世界##StartWorld", "Enter World##StartWorld"),
                                            IconId::Play,
                                            can_enter,
                                            true,
                                            palette.col_accent_primary,
                                            icons,
                                            fonts,
                                            palette,
                                            scale,
                                            ImVec2(action_w, start_btn_h))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleTitleStartWorld;
                        cmd.phase10.region_index = reg.region_index;
                        out_commands.push_back(std::move(cmd));
                    }

                    ImGui::Unindent(12.0f * scale);
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    const float card_max_y = std::max(ImGui::GetCursorScreenPos().y,
                                                      card_min.y + start_btn_h + 24.0f * scale);
                    ImGui::SetCursorScreenPos(ImVec2(card_min.x, card_max_y));
                    const ImVec2 card_max(card_min.x + list_w, card_max_y);
                    const bool card_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                                              ImGui::IsMouseHoveringRect(card_min, card_max);

                    dl->ChannelsSetCurrent(0);
                    drawCardSection(dl, card_min, card_max, palette, scale, card_hovered);
                    if (card_hovered) {
                        dl->AddRect(card_min, card_max, palette.col_outline_strong, palette.radius_card, 0, 1.2f);
                    }
                    dl->ChannelsMerge();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                    ImGui::PopID();
                }

                if (shown == 0) {
                    ImGui::TextColored(palette.text_secondary, "%s",
                                       title.regions.empty()
                                           ? uiText(en,
                                                    "暂无既有世界，请点击左侧「创建新世界」生成新世界",
                                                    "No existing worlds. Click \"Create New World\" on the left to generate one.")
                                           : uiText(en, "未找到匹配的世界", "No matching worlds found"));
                }
            }
            ImGui::EndChild();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void M10Lifecycle::renderProgressScreen(const ImVec2& display_size,
                                        float scale,
                                        LifecycleScreenKind screen_kind,
                                        const Phase10ProgressSnapshot& progress,
                                        const ModConfig& config,
                                        const I18nManager& i18n,
                                        const FontManager& fonts,
                                        const ThemePalette& palette) {
    (void)display_size;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float card_w = std::clamp(520.0f * scale, 320.0f, std::max(320.0f, avail.x - 32.0f));
    const float card_h = std::min(std::max(180.0f * scale, ImGui::GetTextLineHeightWithSpacing() * 7.5f),
                                  std::max(160.0f, avail.y - 24.0f));

    const ImVec2 start_pos = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(
        start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
        start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

    drawChildFloatingIsland(ImVec2(card_w, card_h), palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * scale, 18.0f * scale));
    if (ImGui::BeginChild("##M10ProgressCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const LifecycleScreenKind effective_kind =
            (progress.kind != LifecycleScreenKind::None) ? progress.kind : screen_kind;
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.text_primary, "%s", progressTitleForKind(effective_kind, en));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (!progress.target_name.empty()) {
            ImGui::TextColored(palette.text_primary,
                               uiText(en, "目标: %s", "Target: %s"),
                               progress.target_name.c_str());
        }
        if (!progress.stage_key.empty()) {
            const std::string stage_disp = svToStr(i18n.translateTerm(progress.stage_key, eff_mode));
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "当前阶段: %s", "Stage: %s"),
                               stage_disp.c_str());
        }

        ImGui::Spacing();
        const int32_t max_val = std::max<int32_t>(1, progress.progress_max);
        const int32_t cur_val = std::clamp<int32_t>(progress.progress_current, 0, max_val);
        const float frac = static_cast<float>(cur_val) / static_cast<float>(max_val);

        const float gauge_w = std::max(120.0f, ImGui::GetContentRegionAvail().x);
        const float gauge_h = std::max(14.0f, 14.0f * scale);
        const ImVec2 gp0 = ImGui::GetCursorScreenPos();
        drawProgressGauge(ImGui::GetWindowDrawList(),
                          gp0,
                          ImVec2(gp0.x + gauge_w, gp0.y + gauge_h),
                          frac,
                          palette.col_accent_primary,
                          palette,
                          scale);
        ImGui::Dummy(ImVec2(gauge_w, gauge_h + 4.0f * scale));

        ImGui::TextColored(palette.text_secondary,
                           uiText(en, "进度: %d%% (%d / %d)", "Progress: %d%% (%d / %d)"),
                           static_cast<int>(std::lround(frac * 100.0f)),
                           static_cast<int>(cur_val),
                           static_cast<int>(max_val));
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void M10Lifecycle::renderChooseGameTypeScreen(const ImVec2& display_size,
                                              float scale,
                                              const Phase10ChooseGameTypeSnapshot& choose,
                                              const ModConfig& config,
                                              const I18nManager& i18n,
                                              const FontManager& fonts,
                                              const ThemePalette& palette,
                                              std::vector<UiCommand>& out_commands) {
    (void)display_size;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float card_w = std::clamp(680.0f * scale, 360.0f, std::max(360.0f, avail.x - 24.0f));
    const float card_h = std::min(std::max(340.0f * scale, avail.y * 0.72f), std::max(260.0f, avail.y - 16.0f));

    const ImVec2 start_pos = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(
        start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
        start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

    drawChildFloatingIsland(ImVec2(card_w, card_h), palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * scale, 18.0f * scale));
    if (ImGui::BeginChild("##M10GameTypeCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "选择游戏模式", "Select Game Mode"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "为当前世界选择游玩方式", "Choose how to play in this world"));
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float footer_h = ImGui::GetFrameHeight() + 14.0f * scale;
        const float body_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - footer_h);

        if (ImGui::BeginChild("##M10GameTypeList", ImVec2(0.0f, body_h), ImGuiChildFlags_None)) {
            const float btn_h = ImGui::GetFrameHeight() + 8.0f * scale;
            const float list_w = ImGui::GetContentRegionAvail().x;
            for (const auto& opt : choose.options) {
                ImGui::PushID(opt.index);
                const char* mapped = gameTypeLabel(opt.game_type, opt.key, en);
                const std::string title_lbl = (mapped != nullptr)
                    ? std::string(mapped)
                    : svToStr(i18n.translateTerm(opt.key, eff_mode));
                const char* desc = gameTypeDesc(opt.game_type, opt.key, en);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->ChannelsSplit(2);
                dl->ChannelsSetCurrent(1);
                const ImVec2 c_min = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                ImGui::Indent(10.0f * scale);

                const bool is_dwarf_main = (opt.key == "DWARF_MAIN" || opt.game_type == 0);
                if (is_dwarf_main) {
                    ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent_container);
                }
                const std::string btn_id = title_lbl + "##ChooseMode";
                if (ImGui::Button(btn_id.c_str(), ImVec2(std::max(120.0f, list_w - 20.0f * scale), btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleChooseGameType;
                    cmd.phase10.game_type_index = opt.index;
                    out_commands.push_back(std::move(cmd));
                }
                if (is_dwarf_main) {
                    ImGui::PopStyleColor(2);
                }
                ImGui::TextColored(palette.text_secondary, "%s", desc);
                ImGui::Unindent(10.0f * scale);
                ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                const ImVec2 c_max(c_min.x + list_w, ImGui::GetCursorScreenPos().y);

                dl->ChannelsSetCurrent(0);
                drawCardSection(dl, c_min, c_max, palette, scale, is_dwarf_main);
                dl->ChannelsMerge();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
                ImGui::PopID();
            }
            if (choose.options.empty()) {
                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "暂无可选游戏模式", "No game modes available"));
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::Spacing();
        if (ImGui::Button(uiText(en, "返回标题##M10ModeBackTitle", "Back to Title##M10ModeBackTitle"))) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleSiteBackToTitle;
            out_commands.push_back(std::move(cmd));
        }
        ImGui::SameLine();
        if (ImGui::Button(uiText(en, "原版界面##M10ModeLegacy", "Classic UI##M10ModeLegacy"))) {
            emitLegacyPassthrough(out_commands);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

namespace {

void renderSiteSelectScreenImpl(const ImVec2& display_size,
                                float scale,
                                const Phase10SiteSelectSnapshot& site,
                                bool en,
                                const FontManager& fonts,
                                const ThemePalette& palette,
                                int32_t& site_drag_last_x,
                                int32_t& site_drag_last_y,
                                std::vector<UiCommand>& out_commands) {
    (void)display_size;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = std::min(14.0f * scale, avail.x * 0.018f);
    const float side_w = std::clamp(360.0f * scale, 290.0f, std::max(290.0f, avail.x * 0.44f));
    const float map_pane_w = std::max(240.0f, avail.x - side_w - gap);

    const int32_t max_dim = std::clamp(site.max_embark_dim, 1, 16);
    const int16_t cur_w = static_cast<int16_t>(std::clamp<int>(site.embark_max_x - site.embark_min_x + 1, 1, 16));
    const int16_t cur_h = static_cast<int16_t>(std::clamp<int>(site.embark_max_y - site.embark_min_y + 1, 1, 16));

    // 左侧：交互式世界选址地图浮岛
    drawChildFloatingIsland(ImVec2(map_pane_w, avail.y), palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 12.0f * scale));
    if (ImGui::BeginChild("##M10SiteMapPane",
                          ImVec2(map_pane_w, avail.y),
                          ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "世界选址地图", "Embark Site Map"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::SameLine(0.0f, 10.0f * scale);
        ImGui::TextColored(palette.text_secondary,
                           uiText(en,
                                  "(%d × %d) · 点击或拖拽定位出发坐标",
                                  "(%d × %d) · Click or drag to select embark site"),
                           static_cast<int>(site.world_width),
                           static_cast<int>(site.world_height));
        ImGui::Separator();

        const ImVec2 canvas_avail = ImGui::GetContentRegionAvail();
        const int w = site.world_width;
        const int h = site.world_height;
        const bool has_map = (w > 0 && h > 0 &&
                              site.world_map_rgba.size() >= static_cast<size_t>(w) * static_cast<size_t>(h));

        if (has_map && canvas_avail.x > 16.0f && canvas_avail.y > 16.0f) {
            const float px_scale = std::min(canvas_avail.x / static_cast<float>(w),
                                            canvas_avail.y / static_cast<float>(h));
            const float map_w = static_cast<float>(w) * px_scale;
            const float map_h = static_cast<float>(h) * px_scale;
            const float off_x = std::max(0.0f, (canvas_avail.x - map_w) * 0.5f);
            const float off_y = std::max(0.0f, (canvas_avail.y - map_h) * 0.5f);

            const ImVec2 base_cursor = ImGui::GetCursorPos();
            ImGui::SetCursorPos(ImVec2(base_cursor.x + off_x, base_cursor.y + off_y));
            const ImVec2 map_p0 = ImGui::GetCursorScreenPos();
            const ImVec2 map_p1(map_p0.x + map_w, map_p0.y + map_h);

            ImGui::InvisibleButton("##M10WorldMapCanvas", ImVec2(map_w, map_h));
            const bool hovered = ImGui::IsItemHovered();
            const bool active = ImGui::IsItemActive();

            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(map_p0, map_p1, IM_COL32(18, 15, 12, 255));

            // 降采样渲染世界地形像素，超大世界保持高帧率
            const int stride = std::max(1, std::max(w, h) / 96);
            for (int y = 0; y < h; y += stride) {
                const int y_end = std::min(h, y + stride);
                const float py0 = map_p0.y + static_cast<float>(y) * px_scale;
                const float py1 = map_p0.y + static_cast<float>(y_end) * px_scale;
                const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(w);
                for (int x = 0; x < w; x += stride) {
                    const int x_end = std::min(w, x + stride);
                    const float px0 = map_p0.x + static_cast<float>(x) * px_scale;
                    const float px1 = map_p0.x + static_cast<float>(x_end) * px_scale;
                    dl->AddRectFilled(ImVec2(px0, py0),
                                      ImVec2(px1, py1),
                                      site.world_map_rgba[row_off + static_cast<size_t>(x)]);
                }
            }

            // 叠加文明据点标点
            const float dot_r = std::clamp(2.5f * scale, 2.0f, 5.5f);
            for (const auto& marker : site.sites) {
                if (marker.x < 0 || marker.x >= w || marker.y < 0 || marker.y >= h) {
                    continue;
                }
                const ImVec2 mp(map_p0.x + (static_cast<float>(marker.x) + 0.5f) * px_scale,
                                map_p0.y + (static_cast<float>(marker.y) + 0.5f) * px_scale);
                if (marker.is_own_civ) {
                    dl->AddCircleFilled(mp, dot_r + 1.2f, IM_COL32(15, 12, 10, 220));
                    dl->AddCircleFilled(mp, dot_r, IM_COL32(246, 206, 108, 245));
                } else {
                    dl->AddCircleFilled(mp, std::max(1.5f, dot_r * 0.65f), IM_COL32(236, 224, 198, 185));
                }
            }

            // 叠加亮金出发选框与坐标十字线（在深海暗褐地图底上保持高对比）
            const float sel_cx = map_p0.x + (static_cast<float>(std::clamp<int>(site.region_x, 0, w - 1)) + 0.5f) * px_scale;
            const float sel_cy = map_p0.y + (static_cast<float>(std::clamp<int>(site.region_y, 0, h - 1)) + 0.5f) * px_scale;
            const ImU32 cross_col = IM_COL32(246, 206, 108, 150);
            dl->AddLine(ImVec2(map_p0.x, sel_cy), ImVec2(map_p1.x, sel_cy), cross_col, 1.0f);
            dl->AddLine(ImVec2(sel_cx, map_p0.y), ImVec2(sel_cx, map_p1.y), cross_col, 1.0f);

            const float half_box = std::max(6.0f * scale, px_scale * 0.6f);
            const ImVec2 box_min(std::max(map_p0.x, sel_cx - half_box), std::max(map_p0.y, sel_cy - half_box));
            const ImVec2 box_max(std::min(map_p1.x, sel_cx + half_box), std::min(map_p1.y, sel_cy + half_box));
            dl->AddRect(box_min, box_max, IM_COL32(15, 12, 10, 220), 2.0f * scale, 0, 3.0f);
            dl->AddRect(box_min, box_max, IM_COL32(246, 206, 108, 245), 2.0f * scale, 0, 1.8f);
            dl->AddRect(map_p0, map_p1, palette.col_outline_strong, 2.0f * scale, 0, 1.2f);

            // 左键点击或拖拽画布按像素反算 (rx, ry) 下发 LifecycleSiteSetLocation
            const bool left_clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            const bool left_dragging = active && ImGui::IsMouseDown(ImGuiMouseButton_Left);
            if (left_clicked || left_dragging) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const int rx = std::clamp<int>(static_cast<int>(std::floor((mouse.x - map_p0.x) / px_scale)), 0, w - 1);
                const int ry = std::clamp<int>(static_cast<int>(std::floor((mouse.y - map_p0.y) / px_scale)), 0, h - 1);
                if (left_clicked || rx != site_drag_last_x || ry != site_drag_last_y) {
                    site_drag_last_x = rx;
                    site_drag_last_y = ry;
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleSiteSetLocation;
                    cmd.phase10.region_x = static_cast<int16_t>(rx);
                    cmd.phase10.region_y = static_cast<int16_t>(ry);
                    cmd.phase10.embark_w = static_cast<int16_t>(std::clamp<int>(cur_w, 1, max_dim));
                    cmd.phase10.embark_h = static_cast<int16_t>(std::clamp<int>(cur_h, 1, max_dim));
                    out_commands.push_back(std::move(cmd));
                }
            } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                site_drag_last_x = -1;
                site_drag_last_y = -1;
            }

            if (hovered) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const int hx = std::clamp<int>(static_cast<int>(std::floor((mouse.x - map_p0.x) / px_scale)), 0, w - 1);
                const int hy = std::clamp<int>(static_cast<int>(std::floor((mouse.y - map_p0.y) / px_scale)), 0, h - 1);
                ImGui::BeginTooltip();
                ImGui::Text(uiText(en, "区域坐标: (%d, %d)", "Region: (%d, %d)"), hx, hy);
                for (const auto& marker : site.sites) {
                    if (std::abs(marker.x - hx) <= 1 && std::abs(marker.y - hy) <= 1) {
                        ImGui::TextColored(marker.is_own_civ ? palette.accent_primary : palette.text_secondary,
                                           uiText(en, "据点: %s%s", "Site: %s%s"),
                                           marker.name.c_str(),
                                           marker.is_own_civ ? uiText(en, " (母国)", " (Mountainhome)") : "");
                        break;
                    }
                }
                ImGui::EndTooltip();
            }
        } else {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "正在读取世界地形图数据...", "Loading world terrain data..."));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, gap);

    // 右侧：可滚动信息与控制浮岛 + 底部固定操作栏
    drawChildFloatingIsland(ImVec2(side_w, avail.y), palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    if (ImGui::BeginChild("##M10SiteSidePane",
                          ImVec2(side_w, avail.y),
                          ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {

        const bool can_confirm = site.embark_location_valid &&
                                 !site.has_site_overlap &&
                                 !site.setting_up_embark;
        const bool pure_mountain_blocked =
            !site.embark_location_valid && site.is_mountain && !site.is_ocean && !site.has_site_overlap;
        const float fh = ImGui::GetFrameHeight();
        const float sp = ImGui::GetStyle().ItemSpacing.y;
        const float reason_h = can_confirm ? 0.0f : (ImGui::GetTextLineHeightWithSpacing() * 2.1f + sp);
        const float primary_h = fh + 6.0f * scale;
        const float footer_h = reason_h + primary_h + sp + fh + 14.0f * scale;
        const float info_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - footer_h - sp);

        // 上半：可滚动地形气候、地块尺寸与文明选择
        if (ImGui::BeginChild("##M10SiteInfoScroll", ImVec2(0.0f, info_h), ImGuiChildFlags_None)) {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary,
                               uiText(en, "选址坐标 (%d, %d)", "Selected Site (%d, %d)"),
                               static_cast<int>(site.region_x),
                               static_cast<int>(site.region_y));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }

            // 河流 / 海洋 / 山脉状态胶囊
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
                ImVec2 cursor = ImGui::GetCursorScreenPos();
                const float start_x = cursor.x;
                float line_h = 0.0f;
                float total_h = 0.0f;
                bool first = true;
                auto addPill = [&](const char* txt, ImU32 col) {
                    const ImVec2 est = ImGui::CalcTextSize(txt);
                    const float est_w = est.x + 14.0f * scale;
                    if (!first && cursor.x + est_w > max_x) {
                        cursor.x = start_x;
                        cursor.y += line_h + 4.0f * scale;
                        total_h += line_h + 4.0f * scale;
                        line_h = 0.0f;
                    }
                    first = false;
                    ImVec2 sz{};
                    drawStatusPill(dl, cursor, txt, col, palette, scale, &sz);
                    cursor.x += sz.x + 6.0f * scale;
                    line_h = std::max(line_h, sz.y);
                };
                if (site.is_ocean) {
                    addPill(uiText(en, "海洋", "Ocean"), palette.col_crisis);
                } else {
                    addPill(uiText(en, "陆地", "Land"), palette.col_healthy);
                }
                if (site.has_river) {
                    addPill(uiText(en, "河流", "River"), palette.col_info);
                }
                if (site.is_mountain) {
                    addPill(uiText(en, "山脉", "Mountain"), palette.col_accent_primary);
                }
                if (site.has_site_overlap) {
                    addPill(uiText(en, "据点重叠", "Site Overlap"), palette.col_crisis);
                }
                total_h += line_h;
                ImGui::Dummy(ImVec2(1.0f, total_h + 4.0f * scale));
            }

            ImGui::Separator();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "气候与地形摘要", "Climate & Terrain"));
            if (ImGui::BeginTable("##M10SiteClimateTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                auto row = [&](const char* k1, int32_t v1, const char* k2, int32_t v2) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%s: %d", k1, static_cast<int>(v1));
                    ImGui::TableNextColumn();
                    if (k2 != nullptr) {
                        ImGui::Text("%s: %d", k2, static_cast<int>(v2));
                    }
                };
                row(uiText(en, "海拔", "Elevation"), site.elevation, uiText(en, "温度", "Temp"), site.temperature);
                row(uiText(en, "降水", "Rainfall"), site.rainfall, uiText(en, "排水", "Drainage"), site.drainage);
                row(uiText(en, "火山", "Volcanism"), site.volcanism, uiText(en, "野性", "Savagery"), site.savagery);
                row(uiText(en, "邪恶", "Evil"), site.evilness, nullptr, 0);
                ImGui::EndTable();
            }

            // 警告徽章（解析 df::warn_flag 位掩码 + 据点重叠 + 纯山地禁用）
            if (site.warn_flags != 0 || site.has_site_overlap || pure_mountain_blocked) {
                ImGui::Spacing();
                ImGui::TextColored(palette.warning, "%s", uiText(en, "选址警告", "Site Warnings"));
                if (site.has_site_overlap) {
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.crisis);
                    ImGui::TextWrapped("%s", uiText(en,
                                                    "与已有据点重叠，无法在此建寨",
                                                    "Overlaps an existing site; cannot embark here"));
                    ImGui::PopStyleColor();
                }
                if (pure_mountain_blocked) {
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.crisis);
                    ImGui::TextWrapped("%s", uiText(en,
                                                    "纯山地区域不可作为着陆点",
                                                    "Pure mountain tiles cannot be selected for embark"));
                    ImGui::PopStyleColor();
                }
                if (site.warn_flags != 0) {
                    struct WarnDef {
                        uint16_t mask;
                        const char* zh;
                        const char* en;
                        bool severe;
                    };
                    static constexpr WarnDef kWarnDefs[] = {
                        {0x0002u, "轻度含水层", "Light Aquifer", false},
                        {0x0004u, "重度含水层", "Heavy Aquifer", true},
                        {0x0008u, "含盐水层",   "Saline Water", false},
                        {0x0010u, "地块面积偏大", "Large Embark Area", false},
                        {0x0020u, "地块面积偏小", "Small Embark Area", false},
                        {0x0040u, "衰落文明",   "Dying Civilization", true},
                        {0x0080u, "野性险境",   "Savage Surroundings", false},
                        {0x0100u, "邪恶腐化",   "Evil Surroundings", true},
                        {0x0200u, "亡灵复苏",   "Reanimating Biome", true},
                        {0x0001u, "存在环境警告", "Site Warning", false},
                    };
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
                    ImVec2 cursor = ImGui::GetCursorScreenPos();
                    const float start_x = cursor.x;
                    float line_h = 0.0f;
                    float total_h = 0.0f;
                    bool first = true;
                    for (const auto& wd : kWarnDefs) {
                        if ((site.warn_flags & wd.mask) == 0) {
                            continue;
                        }
                        const char* warn_txt = uiText(en, wd.zh, wd.en);
                        const float est_w = ImGui::CalcTextSize(warn_txt).x + 14.0f * scale;
                        if (!first && cursor.x + est_w > max_x) {
                            cursor.x = start_x;
                            cursor.y += line_h + 4.0f * scale;
                            total_h += line_h + 4.0f * scale;
                            line_h = 0.0f;
                        }
                        first = false;
                        ImVec2 sz{};
                        drawStatusPill(dl, cursor, warn_txt, wd.severe ? palette.col_crisis : palette.col_warning, palette, scale, &sz);
                        cursor.x += sz.x + 6.0f * scale;
                        line_h = std::max(line_h, sz.y);
                    }
                    total_h += line_h;
                    ImGui::Dummy(ImVec2(1.0f, total_h + 4.0f * scale));
                }
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // 出发地块尺寸控制
            auto emitSize = [&](int16_t nw, int16_t nh) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleSiteSetLocation;
                cmd.phase10.region_x = site.region_x;
                cmd.phase10.region_y = site.region_y;
                cmd.phase10.embark_w = static_cast<int16_t>(std::clamp<int>(nw, 1, max_dim));
                cmd.phase10.embark_h = static_cast<int16_t>(std::clamp<int>(nh, 1, max_dim));
                out_commands.push_back(std::move(cmd));
            };

            ImGui::TextColored(palette.text_secondary,
                               uiText(en,
                                      "出发地块尺寸: %d × %d (上限 %d×%d)",
                                      "Embark Size: %d × %d (Max %d×%d)"),
                               static_cast<int>(cur_w),
                               static_cast<int>(cur_h),
                               static_cast<int>(max_dim),
                               static_cast<int>(max_dim));

            ImGui::BeginDisabled(site.setting_up_embark);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(uiText(en, "宽", "W"));
            ImGui::SameLine();
            ImGui::BeginDisabled(cur_w <= 1);
            if (ImGui::Button("-##EmbarkWDec")) {
                emitSize(static_cast<int16_t>(cur_w - 1), cur_h);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("%d", static_cast<int>(cur_w));
            ImGui::SameLine();
            ImGui::BeginDisabled(cur_w >= max_dim);
            if (ImGui::Button("+##EmbarkWInc")) {
                emitSize(static_cast<int16_t>(cur_w + 1), cur_h);
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::TextUnformatted(uiText(en, "高", "H"));
            ImGui::SameLine();
            ImGui::BeginDisabled(cur_h <= 1);
            if (ImGui::Button("-##EmbarkHDec")) {
                emitSize(cur_w, static_cast<int16_t>(cur_h - 1));
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("%d", static_cast<int>(cur_h));
            ImGui::SameLine();
            ImGui::BeginDisabled(cur_h >= max_dim);
            if (ImGui::Button("+##EmbarkHInc")) {
                emitSize(cur_w, static_cast<int16_t>(cur_h + 1));
            }
            ImGui::EndDisabled();

            // 快捷尺寸预设 2×2 / 3×3 / 4×4 / 6×6
            {
                const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
                static constexpr int16_t kPresets[] = {2, 3, 4, 6};
                for (size_t i = 0; i < 4; ++i) {
                    char pbuf[32];
                    std::snprintf(pbuf, sizeof(pbuf), "%d×%d##SitePreset%d",
                                  static_cast<int>(kPresets[i]),
                                  static_cast<int>(kPresets[i]),
                                  static_cast<int>(kPresets[i]));
                    ImGui::BeginDisabled(kPresets[i] > max_dim);
                    if (renderFilterPill(pbuf,
                                         cur_w == kPresets[i] && cur_h == kPresets[i],
                                         palette,
                                         scale,
                                         i == 0,
                                         max_x)) {
                        emitSize(kPresets[i], kPresets[i]);
                    }
                    ImGui::EndDisabled();
                }
            }
            ImGui::EndDisabled();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // 母国文明选择
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "母国文明", "Civilization"));
            if (site.start_civs.empty()) {
                ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "无可选母国文明", "No available civilizations"));
            } else {
                const EmbarkStartCivEntry* cur_civ = &site.start_civs.front();
                for (const auto& civ : site.start_civs) {
                    if (civ.index == site.selected_civ_index) {
                        cur_civ = &civ;
                        break;
                    }
                }
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::BeginDisabled(site.setting_up_embark);
                if (ImGui::BeginCombo("##M10SiteCivCombo", cur_civ->name.c_str())) {
                    for (const auto& civ : site.start_civs) {
                        ImGui::PushID(civ.index);
                        const bool is_sel = (civ.index == site.selected_civ_index);
                        char cbuf[160];
                        std::snprintf(cbuf,
                                      sizeof(cbuf),
                                      uiText(en, "%s (人口 %d · 据点 %d)##CivOpt", "%s (Pop %d · Sites %d)##CivOpt"),
                                      civ.name.c_str(),
                                      static_cast<int>(civ.population),
                                      static_cast<int>(civ.site_count));
                        if (ImGui::Selectable(cbuf, is_sel)) {
                            UiCommand cmd{};
                            cmd.type = CommandType::LifecycleSiteSelectCiv;
                            cmd.phase10.civ_index = civ.index;
                            out_commands.push_back(std::move(cmd));
                        }
                        if (is_sel) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();
                ImGui::TextColored(palette.text_secondary,
                                   uiText(en, "人口: %d  ·  据点数: %d", "Population: %d  ·  Sites: %d"),
                                   static_cast<int>(cur_civ->population),
                                   static_cast<int>(cur_civ->site_count));
            }
        }
        ImGui::EndChild();

        // 下半：底部固定操作栏
        ImGui::Separator();
        if (ImGui::BeginChild("##M10SiteFooter",
                              ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            if (!can_confirm) {
                const char* reason = site.setting_up_embark
                    ? uiText(en, "正在准备出发工作台，请稍候...", "Preparing embark setup, please wait...")
                    : (site.is_ocean
                           ? uiText(en, "海洋区域无法建寨，请选择陆地坐标", "Cannot embark on ocean; choose a land tile")
                           : (site.has_site_overlap
                                  ? uiText(en, "与已有据点重叠，无法在此建寨", "Overlaps an existing site; cannot embark here")
                                  : (pure_mountain_blocked
                                         ? uiText(en, "纯山地区域不可作为着陆点", "Pure mountain tiles cannot be selected for embark")
                                         : uiText(en, "当前选址坐标不可出发", "Cannot embark at the selected location"))));
                ImGui::PushStyleColor(ImGuiCol_Text, site.setting_up_embark ? palette.warning : palette.crisis);
                ImGui::TextWrapped("%s", reason);
                ImGui::PopStyleColor();
            }

            ImGui::BeginDisabled(!can_confirm);
            ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            if (ImGui::Button(uiText(en, "确认选址 · 整备出发##M10SiteConfirm", "Embark Here · Prepare##M10SiteConfirm"),
                              ImVec2(-1.0f, primary_h))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleSiteConfirmEmbark;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::PopStyleColor(2);
            ImGui::EndDisabled();

            const float half_w = std::max(60.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
            if (ImGui::Button(uiText(en, "返回标题##M10SiteBack", "Back to Title##M10SiteBack"), ImVec2(half_w, 0.0f))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleSiteBackToTitle;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "原版选址##M10SiteLegacy", "Classic Finder##M10SiteLegacy"), ImVec2(-1.0f, 0.0f))) {
                emitLegacyPassthrough(out_commands);
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace

void M10Lifecycle::renderSiteSelectScreen(const ImVec2& display_size,
                                          float scale,
                                          const Phase10SiteSelectSnapshot& site,
                                          const FontManager& fonts,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands) {
    renderSiteSelectScreenImpl(display_size, scale, site, false,
                               fonts, palette, site_drag_last_x_, site_drag_last_y_, out_commands);
}

void M10Lifecycle::renderEmbarkSetupScreen(const ImVec2& display_size,
                                           float scale,
                                           const Phase10EmbarkSetupSnapshot& embark,
                                           const ModConfig& config,
                                           const I18nManager& i18n,
                                           const FontManager& fonts,
                                           const ThemePalette& palette,
                                           std::vector<UiCommand>& out_commands) {
    (void)display_size;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const ImVec2 avail = ImGui::GetContentRegionAvail();

    // 子模式 1：初始引导双卡（快速启程 vs 精心筹备）
    if (embark.initial_selection) {
        const float card_w = std::clamp(740.0f * scale, 380.0f, std::max(380.0f, avail.x - 24.0f));
        const float card_h = std::min(std::max(340.0f * scale, avail.y * 0.68f), std::max(260.0f, avail.y - 16.0f));
        const ImVec2 start_pos = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(
            start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
            start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

        drawChildFloatingIsland(ImVec2(card_w, card_h), palette, scale);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * scale, 18.0f * scale));
        if (ImGui::BeginChild("##M10EmbarkGuideCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding)) {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s",
                               uiText(en, "整备出发 · 选择启程方式", "Prepare for Embark · Choose Mode"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            if (!embark.fort_translated_name.empty() || !embark.group_translated_name.empty()) {
                ImGui::TextColored(palette.text_secondary,
                                   uiText(en, "要塞: %s  ·  远征队: %s", "Fortress: %s  ·  Group: %s"),
                                   embark.fort_translated_name.empty() ? embark.fort_name.c_str() : embark.fort_translated_name.c_str(),
                                   embark.group_translated_name.empty() ? embark.group_name.c_str() : embark.group_translated_name.c_str());
            }
            if (embark.preparing_embark) {
                ImGui::TextColored(palette.warning, "%s",
                                   uiText(en, "正在生成要塞地图，请稍候...", "Generating fortress map, please wait..."));
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const float footer_h = ImGui::GetFrameHeight() + 14.0f * scale;
            const float body_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - footer_h);
            if (ImGui::BeginChild("##M10EmbarkGuideBody", ImVec2(0.0f, body_h), ImGuiChildFlags_None)) {
                const float btn_h = ImGui::GetFrameHeight() + 10.0f * scale;
                ImGui::BeginDisabled(embark.preparing_embark);

                ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::Button(uiText(en,
                                         "快速启程（默认配置）##M10EmbarkQuickStart",
                                         "Play Now (Default Setup)##M10EmbarkQuickStart"),
                                  ImVec2(-1.0f, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkQuickStart;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor(2);
                ImGui::TextColored(palette.text_secondary, "%s",
                                   uiText(en,
                                          "使用原版推荐的七矮人技能与基础物资，直接开始建设要塞",
                                          "Embark immediately with recommended dwarven skills and starter supplies."));
                ImGui::Spacing();
                ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
                ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent_container);
                if (ImGui::Button(uiText(en,
                                         "精心筹备（自定义队伍与补给）##M10EmbarkCustom",
                                         "Prepare Carefully (Custom Crew & Supplies)##M10EmbarkCustom"),
                                  ImVec2(-1.0f, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkEnterCustom;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor(2);
                ImGui::TextColored(palette.text_secondary, "%s",
                                   uiText(en,
                                          "自定义七名矮人的技能专精、采购补给原料并挑选随行牲畜",
                                          "Customize skills for all seven dwarves, choose supplies, and select livestock."));

                ImGui::EndDisabled();
            }
            ImGui::EndChild();

            ImGui::Separator();
            ImGui::Spacing();
            ImGui::BeginDisabled(embark.preparing_embark);
            if (ImGui::Button(uiText(en, "返回选址##M10EmbarkGuideBack", "Back to Site Map##M10EmbarkGuideBack"))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleEmbarkBackToSite;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "原版界面##M10EmbarkGuideLegacy", "Classic UI##M10EmbarkGuideLegacy"))) {
                emitLegacyPassthrough(out_commands);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }

    // 子模式 2：自定义七矮人与采购工作台（整体包裹于暖黄卷轴浮岛内，确保铁胆墨高对比可读）
    syncEmbarkNameDrafts(embark);

    if (!embark.profiles.empty()) {
        const bool valid_prof = std::any_of(embark.profiles.begin(), embark.profiles.end(), [&](const auto& pr) {
            return pr.index == selected_profile_index_;
        });
        if (!valid_prof) {
            selected_profile_index_ = embark.profiles.front().index;
        }
    } else {
        selected_profile_index_ = -1;
    }

    const float bench_w = std::max(320.0f, avail.x);
    const float bench_h = std::max(260.0f, avail.y);
    drawChildFloatingIsland(ImVec2(bench_w, bench_h), palette, scale);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    if (ImGui::BeginChild("##M10EmbarkWorkbench",
                          ImVec2(bench_w, bench_h),
                          ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // 顶部信息条（窄屏/2.0x 自动换行）
        const float top_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "出发整备工作台", "Embark Preparation"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }

            // 预算、技能点、异议徽章
            ImGui::SameLine(0.0f, 12.0f * scale);
            const ImVec4 pts_col = (embark.points_remaining < 0)
                ? palette.crisis
                : (embark.points_remaining > 0 ? palette.accent_primary : palette.healthy);
            ImGui::TextColored(pts_col,
                               uiText(en, "剩余预算: %d 点", "Points Left: %d"),
                               static_cast<int>(embark.points_remaining));
            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::TextColored(embark.total_skill_picks_left > 0 ? palette.info : palette.healthy,
                               uiText(en, "剩余技能点: %d", "Skill Picks Left: %d"),
                               static_cast<int>(embark.total_skill_picks_left));

            if (!embark.objections.empty()) {
                ImGui::SameLine(0.0f, 12.0f * scale);
                ImGui::TextColored(palette.warning,
                                   uiText(en, "出发提醒 (%zu)", "Embark Warnings (%zu)"),
                                   embark.objections.size());
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    for (const auto& obj : embark.objections) {
                        const std::string obj_tr = svToStr(i18n.translateTerm(obj, eff_mode));
                        ImGui::TextWrapped("· %s", obj_tr.c_str());
                    }
                    ImGui::EndTooltip();
                }
            }

            // 要塞名、远征队名与出发预设（自动换行防截断）
            const float input_w = std::clamp(140.0f * scale, 110.0f, 220.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(uiText(en, "要塞名", "Fortress"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(input_w);
            ImGui::InputText("##M10FortName", fort_name_buf_, sizeof(fort_name_buf_));

            const char* group_lbl = uiText(en, "远征队名", "Group");
            const float group_need = ImGui::CalcTextSize(group_lbl).x + input_w + 24.0f * scale;
            if (ImGui::GetItemRectMax().x + group_need <= top_max_x) {
                ImGui::SameLine(0.0f, 10.0f * scale);
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(group_lbl);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(input_w);
            ImGui::InputText("##M10GroupName", group_name_buf_, sizeof(group_name_buf_));

            const char* save_names_txt = uiText(en, "保存名称", "Save Names");
            const float save_btn_w = ImGui::CalcTextSize(save_names_txt).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale;
            if (ImGui::GetItemRectMax().x + save_btn_w <= top_max_x) {
                ImGui::SameLine(0.0f, 8.0f * scale);
            }
            ImGui::BeginDisabled(embark.preparing_embark);
            if (ImGui::Button(uiText(en, "保存名称##M10SaveNames", "Save Names##M10SaveNames"))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleEmbarkSetNames;
                cmd.phase10.text_primary = fort_name_buf_;
                cmd.phase10.text_secondary = group_name_buf_;
                out_commands.push_back(std::move(cmd));
            }

            if (!embark.profiles.empty()) {
                const float prof_combo_w = std::clamp(130.0f * scale, 100.0f, 190.0f);
                const char* apply_prof_txt = uiText(en, "应用预设", "Apply Profile");
                const float prof_need = prof_combo_w + ImGui::CalcTextSize(apply_prof_txt).x + 36.0f * scale;
                if (ImGui::GetItemRectMax().x + prof_need <= top_max_x) {
                    ImGui::SameLine(0.0f, 12.0f * scale);
                }
                std::string cur_prof_name = svToStr(i18n.translateTerm(embark.profiles.front().name, eff_mode));
                for (const auto& pr : embark.profiles) {
                    if (pr.index == selected_profile_index_) {
                        cur_prof_name = svToStr(i18n.translateTerm(pr.name, eff_mode));
                        break;
                    }
                }
                ImGui::SetNextItemWidth(prof_combo_w);
                if (ImGui::BeginCombo("##M10ProfileCombo", cur_prof_name.c_str())) {
                    for (const auto& pr : embark.profiles) {
                        ImGui::PushID(pr.index);
                        const bool is_sel = (pr.index == selected_profile_index_);
                        const std::string pr_disp = svToStr(i18n.translateTerm(pr.name, eff_mode));
                        if (ImGui::Selectable(pr_disp.c_str(), is_sel)) {
                            selected_profile_index_ = pr.index;
                        }
                        if (is_sel) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                if (ImGui::Button(uiText(en, "应用预设##M10ApplyProfile", "Apply Profile##M10ApplyProfile")) &&
                    selected_profile_index_ >= 0) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkApplyProfile;
                    cmd.phase10.profile_index = selected_profile_index_;
                    out_commands.push_back(std::move(cmd));
                }
            }
            ImGui::EndDisabled();

            // 三大页签胶囊芯片
            ImGui::Spacing();
            auto tabBtn = [&](const char* label, EmbarkTab tab, bool first) {
                if (!first) {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                }
                const std::string visible = visibleLabelOf(label);
                if (filterChip(label, visible.c_str(), embark_tab_ == tab, palette, scale)) {
                    embark_tab_ = tab;
                }
            };
            tabBtn(uiText(en, "七矮人技能##M10EmbarkTab0", "Dwarves & Skills##M10EmbarkTab0"), EmbarkTab::Dwarves, true);
            tabBtn(uiText(en, "补给采购##M10EmbarkTab1", "Supplies##M10EmbarkTab1"), EmbarkTab::Supplies, false);
            tabBtn(uiText(en, "随行牲畜##M10EmbarkTab2", "Animals##M10EmbarkTab2"), EmbarkTab::Animals, false);
            ImGui::Separator();
        }

        // 中间工作区（为底部固定操作栏预留精确高度）
        const float footer_h = ImGui::GetFrameHeight() + 14.0f * scale;
        const float body_h = std::max(140.0f, ImGui::GetContentRegionAvail().y - footer_h - ImGui::GetStyle().ItemSpacing.y);

        if (ImGui::BeginChild("##M10EmbarkBody",
                              ImVec2(0.0f, body_h),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            switch (embark_tab_) {
                case EmbarkTab::Dwarves:
                    renderEmbarkDwarvesTab(scale, embark, config, i18n, palette, out_commands);
                    break;
                case EmbarkTab::Supplies:
                    renderEmbarkSuppliesTab(scale, embark, config, i18n, palette, out_commands);
                    break;
                case EmbarkTab::Animals:
                    renderEmbarkAnimalsTab(scale, embark, config, i18n, palette, out_commands);
                    break;
            }
        }
        ImGui::EndChild();

        // 底部固定出发操作栏
        ImGui::Separator();
        if (ImGui::BeginChild("##M10EmbarkFooter",
                              ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::BeginDisabled(embark.preparing_embark);
            if (ImGui::Button(uiText(en, "返回选址##M10EmbarkBack", "Back to Site Map##M10EmbarkBack"))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleEmbarkBackToSite;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "原版界面##M10EmbarkLegacy", "Classic UI##M10EmbarkLegacy"))) {
                emitLegacyPassthrough(out_commands);
            }

            const char* launch_lbl = embark.preparing_embark
                ? uiText(en, "正在生成要塞地图...##M10EmbarkLaunch", "Generating Fortress Map...##M10EmbarkLaunch")
                : uiText(en, "踏上征途 · 正式出发##M10EmbarkLaunch", "Embark! · Launch Expedition##M10EmbarkLaunch");
            const float launch_w = ImGui::CalcTextSize(launch_lbl, nullptr, true).x +
                                   ImGui::GetStyle().FramePadding.x * 2.0f + 20.0f * scale;
            ImGui::SameLine();
            const float right_x = std::max(ImGui::GetCursorPosX() + 8.0f * scale,
                                           ImGui::GetWindowContentRegionMax().x - launch_w);
            ImGui::SetCursorPosX(right_x);

            ImGui::BeginDisabled(embark.preparing_embark || embark.points_remaining < 0);
            ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            if (ImGui::Button(launch_lbl, ImVec2(launch_w, 0.0f))) {
                const bool needs_confirm = (embark.points_remaining > 0 ||
                                            embark.total_skill_picks_left > 0 ||
                                            !embark.objections.empty());
                if (needs_confirm) {
                    open_embark_confirm_popup_ = true;
                } else {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkLaunch;
                    out_commands.push_back(std::move(cmd));
                }
            }
            ImGui::PopStyleColor(2);
            ImGui::EndDisabled();
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // 出发前确认弹窗（存在未用预算/技能点或出发异议时）
    if (open_embark_confirm_popup_) {
        ImGui::OpenPopup("##M10EmbarkConfirmPopup");
        open_embark_confirm_popup_ = false;
    }
    const ImVec2 io_disp = ImGui::GetIO().DisplaySize;
    const float modal_w = std::clamp(440.0f * scale, 300.0f, std::max(300.0f, io_disp.x - 40.0f));
    const float modal_max_h = std::max(180.0f, io_disp.y - 40.0f);
    ImGui::SetNextWindowPos(ImVec2(io_disp.x * 0.5f, io_disp.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modal_w, 0.0f), ImVec2(modal_w, modal_max_h));
    if (ImGui::BeginPopupModal("##M10EmbarkConfirmPopup",
                               nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "出发前确认", "Confirm Embark"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::Separator();
        ImGui::Spacing();

        if (embark.points_remaining > 0) {
            ImGui::TextColored(palette.warning,
                               uiText(en, "· 尚有 %d 点出发预算未分配", "· %d embark points remaining unspent"),
                               static_cast<int>(embark.points_remaining));
        }
        if (embark.total_skill_picks_left > 0) {
            ImGui::TextColored(palette.warning,
                               uiText(en, "· 尚有 %d 点矮人技能未分配", "· %d dwarf skill picks remaining"),
                               static_cast<int>(embark.total_skill_picks_left));
        }
        for (const auto& obj : embark.objections) {
            const std::string obj_tr = svToStr(i18n.translateTerm(obj, eff_mode));
            ImGui::TextWrapped("· %s", obj_tr.c_str());
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, palette.healthy_container);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
        if (ImGui::Button(uiText(en, "确认直接出发##M10ConfirmLaunch", "Embark Anyway##M10ConfirmLaunch"))) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleEmbarkLaunch;
            out_commands.push_back(std::move(cmd));
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button(uiText(en, "继续筹备##M10CancelLaunch", "Continue Preparing##M10CancelLaunch"))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void M10Lifecycle::renderEmbarkDwarvesTab(float scale,
                                          const Phase10EmbarkSetupSnapshot& embark,
                                          const ModConfig& config,
                                          const I18nManager& i18n,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    if (embark.dwarves.empty()) {
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "暂无出发矮人数据", "No embark dwarf data available"));
        return;
    }

    const EmbarkDwarfEntry* selected_dwarf = &embark.dwarves.front();
    for (const auto& d : embark.dwarves) {
        if (d.index == selected_dwarf_index_) {
            selected_dwarf = &d;
            break;
        }
    }
    selected_dwarf_index_ = selected_dwarf->index;
    syncSelectedDwarfDrafts(*selected_dwarf);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = std::min(10.0f * scale, avail.x * 0.015f);
    const float list_w = std::clamp(220.0f * scale, 165.0f, std::max(165.0f, avail.x * 0.30f));

    // 左栏：七矮人列表
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M10DwarfList", ImVec2(list_w, avail.y), ImGuiChildFlags_Border)) {
        ImGui::TextColored(palette.text_primary,
                           uiText(en, "七矮人队伍 (%zu)", "Embarking Dwarves (%zu)"),
                           embark.dwarves.size());
        ImGui::Separator();
        for (const auto& d : embark.dwarves) {
            ImGui::PushID(d.index);
            const bool is_sel = (d.index == selected_dwarf->index);
            const char* name_txt = !d.display_name.empty()
                ? d.display_name.c_str()
                : (!d.first_name.empty() ? d.first_name.c_str() : uiText(en, "矮人", "Dwarf"));
            char row_buf[160];
            std::snprintf(row_buf,
                          sizeof(row_buf),
                          uiText(en, "%s (剩%d)##DwarfSel", "%s (%d left)##DwarfSel"),
                          name_txt,
                          static_cast<int>(d.skill_picks_left));
            if (is_sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
                ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent_container);
            }
            if (ImGui::Button(row_buf, ImVec2(-1.0f, 0.0f))) {
                selected_dwarf_index_ = d.index;
            }
            if (is_sel) {
                ImGui::PopStyleColor(2);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, gap);

    // 建立技能定义与当前矮人技能等级映射
    std::unordered_map<int32_t, const EmbarkSkillDefEntry*> skill_defs;
    skill_defs.reserve(embark.available_skills.size());
    for (const auto& sd : embark.available_skills) {
        skill_defs[sd.skill_id] = &sd;
    }
    std::unordered_map<int32_t, int32_t> dwarf_ratings;
    dwarf_ratings.reserve(selected_dwarf->skills.size());
    for (const auto& [sk_id, rating] : selected_dwarf->skills) {
        dwarf_ratings[sk_id] = rating;
    }

    auto emitAdjustSkill = [&](int32_t skill_id, int32_t delta) {
        UiCommand cmd{};
        cmd.type = CommandType::LifecycleEmbarkAdjustSkill;
        cmd.phase10.dwarf_index = selected_dwarf->index;
        cmd.phase10.skill_id = skill_id;
        cmd.phase10.delta = delta;
        out_commands.push_back(std::move(cmd));
    };

    // 右栏：当前矮人姓名编辑、已分配技能与技能目录
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M10DwarfDetail", ImVec2(0.0f, avail.y), ImGuiChildFlags_Border)) {
        const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        const float name_input_w = std::clamp(130.0f * scale, 95.0f, 190.0f);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(uiText(en, "名", "Name"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(name_input_w);
        ImGui::InputText("##M10DwarfFirstName", dwarf_first_buf_, sizeof(dwarf_first_buf_));

        const char* nick_lbl = uiText(en, "昵称", "Nickname");
        const float nick_need = ImGui::CalcTextSize(nick_lbl).x + name_input_w + 24.0f * scale;
        if (ImGui::GetItemRectMax().x + nick_need <= max_x) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(nick_lbl);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(name_input_w);
        ImGui::InputText("##M10DwarfNickname", dwarf_nick_buf_, sizeof(dwarf_nick_buf_));

        const char* save_name_txt = uiText(en, "保存姓名", "Save Name");
        const float save_w = ImGui::CalcTextSize(save_name_txt).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale;
        if (ImGui::GetItemRectMax().x + save_w <= max_x) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::BeginDisabled(embark.preparing_embark);
        if (ImGui::Button(uiText(en, "保存姓名##M10SaveDwarfName", "Save Name##M10SaveDwarfName"))) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleEmbarkSetDwarfName;
            cmd.phase10.dwarf_index = selected_dwarf->index;
            cmd.phase10.text_primary = dwarf_first_buf_;
            cmd.phase10.text_secondary = dwarf_nick_buf_;
            out_commands.push_back(std::move(cmd));
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();

        // 已分配技能行
        ImGui::TextColored(palette.text_primary,
                           uiText(en, "已分配技能 (剩余技能点: %d)", "Assigned Skills (Picks Left: %d)"),
                           static_cast<int>(selected_dwarf->skill_picks_left));
        if (selected_dwarf->skills.empty()) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en,
                                      "尚未分配技能，请在下方技能目录点击「+」加点",
                                      "No skills assigned yet. Click \"+\" in the catalog below to allocate."));
        } else {
            for (const auto& [sk_id, rating] : selected_dwarf->skills) {
                ImGui::PushID(sk_id);
                std::string sk_name;
                if (auto it = skill_defs.find(sk_id); it != skill_defs.end() && it->second != nullptr) {
                    const std::string_view src = !it->second->caption.empty()
                        ? std::string_view(it->second->caption)
                        : std::string_view(it->second->key);
                    sk_name = svToStr(i18n.translateTerm(src, eff_mode));
                } else {
                    sk_name = std::string(uiText(en, "技能 #", "Skill #")) + std::to_string(sk_id);
                }

                ImGui::BeginDisabled(embark.preparing_embark || rating <= 0);
                if (ImGui::SmallButton("-##AssignedSkillDec")) {
                    emitAdjustSkill(sk_id, -1);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(embark.preparing_embark || rating >= 5 || selected_dwarf->skill_picks_left <= 0);
                if (ImGui::SmallButton("+##AssignedSkillInc")) {
                    emitAdjustSkill(sk_id, 1);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::Text("%s  Lv.%d / 5", sk_name.c_str(), static_cast<int>(rating));
                ImGui::PopID();
            }
        }

        ImGui::Spacing();
        ImGui::Separator();

        // 技能目录（分类胶囊 + 中/英/拼音检索 + ImGuiListClipper）
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "技能目录", "Skill Catalog"));
        const float sk_clear_w = (skill_search_[0] != '\0')
            ? (ImGui::CalcTextSize(uiText(en, "清空", "Clear")).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - sk_clear_w));
        ImGui::InputTextWithHint("##M10SkillSearch",
                                 uiText(en, "搜索技能名 / 英文 / 拼音...", "Search skills..."),
                                 skill_search_, sizeof(skill_search_));
        if (skill_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "清空##M10SkillSearchClear", "Clear##M10SkillSearchClear"))) {
                skill_search_[0] = '\0';
            }
        }

        if (renderFilterPill(uiText(en, "全部##SkCatAll", "All##SkCatAll"), skill_tab_filter_ < 0, palette, scale, true, max_x)) {
            skill_tab_filter_ = -1;
        }
        static constexpr const char* kCatLabelsZh[] = {"核心##SkCat0", "劳动##SkCat1", "战斗##SkCat2", "其他##SkCat3"};
        static constexpr const char* kCatLabelsEn[] = {"Crucial##SkCat0", "Labor##SkCat1", "Combat##SkCat2", "Other##SkCat3"};
        for (int c = 0; c < 4; ++c) {
            if (renderFilterPill(uiText(en, kCatLabelsZh[c], kCatLabelsEn[c]), skill_tab_filter_ == c, palette, scale, false, max_x)) {
                skill_tab_filter_ = c;
            }
        }

        std::vector<const EmbarkSkillDefEntry*> filtered_skills;
        filtered_skills.reserve(embark.available_skills.size());
        const std::string_view sq(skill_search_);
        for (const auto& sd : embark.available_skills) {
            if (skill_tab_filter_ >= 0 && sd.tab != skill_tab_filter_) {
                continue;
            }
            if (!sq.empty()) {
                const std::string_view src = !sd.caption.empty() ? std::string_view(sd.caption) : std::string_view(sd.key);
                const std::string_view tr = i18n.translateTerm(src, eff_mode);
                if (!matchesTextOrPinyin(tr, sq) &&
                    !matchesTextOrPinyin(sd.caption, sq) &&
                    !matchesTextOrPinyin(sd.key, sq)) {
                    continue;
                }
            }
            filtered_skills.push_back(&sd);
        }

        const float table_h = std::max(160.0f, ImGui::GetContentRegionAvail().y);
        constexpr ImGuiTableFlags kTableFlags =
            ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
        if (ImGui::BeginTable("##M10SkillCatalogTable", 4, kTableFlags, ImVec2(0.0f, table_h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(uiText(en, "技能名", "Skill"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn(uiText(en, "分类", "Category"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn(uiText(en, "等级", "Level"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn(uiText(en, "操作", "Action"), ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered_skills.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const auto* sd = filtered_skills[static_cast<size_t>(row)];
                    ImGui::TableNextRow();
                    ImGui::PushID(sd->skill_id);

                    const std::string_view src = !sd->caption.empty() ? std::string_view(sd->caption) : std::string_view(sd->key);
                    const std::string disp = svToStr(i18n.translateTerm(src, eff_mode));
                    int32_t rating = 0;
                    if (auto it = dwarf_ratings.find(sd->skill_id); it != dwarf_ratings.end()) {
                        rating = it->second;
                    }

                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(disp.c_str());

                    ImGui::TableNextColumn();
                    ImGui::TextColored(palette.text_secondary, "%s", skillTabLabel(sd->tab, en));

                    ImGui::TableNextColumn();
                    if (rating > 0) {
                        ImGui::TextColored(palette.accent_primary, "Lv.%d", static_cast<int>(rating));
                    } else {
                        ImGui::TextColored(palette.text_secondary, "—");
                    }

                    ImGui::TableNextColumn();
                    ImGui::BeginDisabled(embark.preparing_embark || rating <= 0);
                    if (ImGui::SmallButton("-##CatSkillDec")) {
                        emitAdjustSkill(sd->skill_id, -1);
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    ImGui::BeginDisabled(embark.preparing_embark || rating >= 5 || selected_dwarf->skill_picks_left <= 0);
                    if (ImGui::SmallButton("+##CatSkillInc")) {
                        emitAdjustSkill(sd->skill_id, 1);
                    }
                    ImGui::EndDisabled();

                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M10Lifecycle::renderEmbarkSuppliesTab(float scale,
                                           const Phase10EmbarkSetupSnapshot& embark,
                                           const ModConfig& config,
                                           const I18nManager& i18n,
                                           const ThemePalette& palette,
                                           std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M10SuppliesPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border)) {
        const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;

        // 顶部切换：已选补给 / 可购目录
        if (renderFilterPill(uiText(en, "已选补给##M10SupplyModeChosen", "Selected Supplies##M10SupplyModeChosen"),
                             !supplies_show_catalog_, palette, scale, true, max_x)) {
            supplies_show_catalog_ = false;
        }
        if (renderFilterPill(uiText(en, "可购目录##M10SupplyModeCatalog", "Catalog##M10SupplyModeCatalog"),
                             supplies_show_catalog_, palette, scale, false, max_x)) {
            supplies_show_catalog_ = true;
        }
        char mode_cnt_buf[64];
        std::snprintf(mode_cnt_buf,
                      sizeof(mode_cnt_buf),
                      uiText(en, "已选 %zu · 目录 %zu", "Selected %zu · Catalog %zu"),
                      embark.supplies.size(),
                      embark.supply_catalog.size());
        if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize(mode_cnt_buf).x + 16.0f * scale <= max_x) {
            ImGui::SameLine(0.0f, 10.0f * scale);
        }
        ImGui::TextColored(palette.text_secondary, "%s", mode_cnt_buf);

        const float clear_w = (supply_search_[0] != '\0')
            ? (ImGui::CalcTextSize(uiText(en, "清空", "Clear")).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
        ImGui::InputTextWithHint("##M10SupplySearch",
                                 uiText(en, "搜索补给名称 / 分类 / 拼音...", "Search supplies or category..."),
                                 supply_search_, sizeof(supply_search_));
        if (supply_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "清空##M10SupplySearchClear", "Clear##M10SupplySearchClear"))) {
                supply_search_[0] = '\0';
            }
        }

        // 收集当前视图存在的补给分类
        std::vector<std::pair<int32_t, std::string>> cats;
        auto pushCategory = [&](int32_t cid, std::string_view ckey) {
            const bool seen = std::any_of(cats.begin(), cats.end(), [&](const auto& c) {
                return c.first == cid;
            });
            if (!seen) {
                cats.emplace_back(cid, translateSupplyCategory(ckey, i18n, eff_mode, en));
            }
        };
        if (supplies_show_catalog_) {
            for (const auto& entry : embark.supply_catalog) {
                pushCategory(entry.category_id, entry.category_key);
            }
        } else {
            for (const auto& s : embark.supplies) {
                pushCategory(s.category_id, s.category_key);
            }
        }
        if (supply_category_filter_ >= 0) {
            const bool exists = std::any_of(cats.begin(), cats.end(), [&](const auto& c) {
                return c.first == supply_category_filter_;
            });
            if (!exists) {
                supply_category_filter_ = -1;
            }
        }

        if (renderFilterPill(uiText(en, "全部分类##SupCatAll", "All Categories##SupCatAll"),
                             supply_category_filter_ < 0, palette, scale, true, max_x)) {
            supply_category_filter_ = -1;
        }
        for (const auto& [cid, cname] : cats) {
            char cbuf[96];
            std::snprintf(cbuf, sizeof(cbuf), "%s##SupCat_%d", cname.c_str(), static_cast<int>(cid));
            if (renderFilterPill(cbuf, supply_category_filter_ == cid, palette, scale, false, max_x)) {
                supply_category_filter_ = cid;
            }
        }

        const std::string_view sq(supply_search_);
        ImGui::Spacing();
        constexpr ImGuiTableFlags kTableFlags =
            ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;

        if (!supplies_show_catalog_) {
            std::vector<const EmbarkSupplyEntry*> filtered;
            filtered.reserve(embark.supplies.size());
            for (const auto& s : embark.supplies) {
                if (supply_category_filter_ >= 0 && s.category_id != supply_category_filter_) {
                    continue;
                }
                if (!sq.empty()) {
                    const std::string_view src = !s.display_name.empty()
                        ? std::string_view(s.display_name)
                        : std::string_view(s.raw_name);
                    const std::string disp = svToStr(i18n.translateTerm(src, eff_mode));
                    const std::string cat_tr = translateSupplyCategory(s.category_key, i18n, eff_mode, en);
                    if (!matchesTextOrPinyin(disp, sq) &&
                        !matchesTextOrPinyin(s.display_name, sq) &&
                        !matchesTextOrPinyin(s.raw_name, sq) &&
                        !matchesTextOrPinyin(cat_tr, sq)) {
                        continue;
                    }
                }
                filtered.push_back(&s);
            }

            if (ImGui::BeginTable("##M10SuppliesTable", 6, kTableFlags, ImVec2(0.0f, 0.0f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn(uiText(en, "货品名", "Item"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
                ImGui::TableSetupColumn(uiText(en, "分类", "Category"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
                ImGui::TableSetupColumn(uiText(en, "单价", "Cost"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn(uiText(en, "数量", "Qty"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn(uiText(en, "小计", "Total"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn(uiText(en, "操作", "Action"), ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
                ImGui::TableHeadersRow();

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(filtered.size()));
                while (clipper.Step()) {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                        const auto* s = filtered[static_cast<size_t>(row)];
                        ImGui::TableNextRow();
                        const int row_id = s->category_id * 10000 + s->item_index;
                        ImGui::PushID(row_id);

                        const std::string_view src = !s->display_name.empty()
                            ? std::string_view(s->display_name)
                            : std::string_view(s->raw_name);
                        const std::string disp = svToStr(i18n.translateTerm(src, eff_mode));
                        const std::string cat_tr = translateSupplyCategory(s->category_key, i18n, eff_mode, en);

                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(disp.c_str());

                        ImGui::TableNextColumn();
                        ImGui::TextColored(palette.text_secondary, "%s", cat_tr.c_str());

                        ImGui::TableNextColumn();
                        ImGui::Text("%d", static_cast<int>(s->unit_cost));

                        ImGui::TableNextColumn();
                        ImGui::Text("%d", static_cast<int>(s->stack_size));

                        ImGui::TableNextColumn();
                        ImGui::TextColored(palette.accent_primary, "%d", static_cast<int>(s->stack_size * s->unit_cost));

                        ImGui::TableNextColumn();
                        const bool can_dec = !embark.preparing_embark && s->stack_size > 0;
                        ImGui::BeginDisabled(!can_dec);
                        if (ImGui::SmallButton("-##SupDec")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::LifecycleEmbarkAdjustSupply;
                            cmd.phase10.category_id = s->category_id;
                            cmd.phase10.item_index = s->item_index;
                            cmd.phase10.item_id = s->item_id;
                            cmd.phase10.catalog_list_index = s->catalog_list_index;
                            cmd.phase10.delta = -1;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(embark.preparing_embark || embark.points_remaining < s->unit_cost);
                        if (ImGui::SmallButton("+##SupInc")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::LifecycleEmbarkAdjustSupply;
                            cmd.phase10.category_id = s->category_id;
                            cmd.phase10.item_index = s->item_index;
                            cmd.phase10.item_id = s->item_id;
                            cmd.phase10.catalog_list_index = s->catalog_list_index;
                            cmd.phase10.delta = 1;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();

                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
        } else {
            std::vector<const EmbarkCatalogEntry*> filtered;
            filtered.reserve(embark.supply_catalog.size());
            for (const auto& entry : embark.supply_catalog) {
                if (supply_category_filter_ >= 0 && entry.category_id != supply_category_filter_) {
                    continue;
                }
                if (!sq.empty()) {
                    const std::string_view src = !entry.display_name.empty()
                        ? std::string_view(entry.display_name)
                        : std::string_view(entry.raw_name);
                    const std::string disp = svToStr(i18n.translateTerm(src, eff_mode));
                    const std::string cat_tr = translateSupplyCategory(entry.category_key, i18n, eff_mode, en);
                    if (!matchesTextOrPinyin(disp, sq) &&
                        !matchesTextOrPinyin(entry.display_name, sq) &&
                        !matchesTextOrPinyin(entry.raw_name, sq) &&
                        !matchesTextOrPinyin(cat_tr, sq)) {
                        continue;
                    }
                }
                filtered.push_back(&entry);
            }

            if (ImGui::BeginTable("##M10SupplyCatalogTable", 5, kTableFlags, ImVec2(0.0f, 0.0f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn(uiText(en, "货品名", "Item"), ImGuiTableColumnFlags_WidthStretch, 3.2f);
                ImGui::TableSetupColumn(uiText(en, "分类", "Category"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
                ImGui::TableSetupColumn(uiText(en, "单价", "Cost"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn(uiText(en, "已选数量", "Chosen"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn(uiText(en, "操作", "Action"), ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
                ImGui::TableHeadersRow();

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(filtered.size()));
                while (clipper.Step()) {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                        const auto* entry = filtered[static_cast<size_t>(row)];
                        ImGui::TableNextRow();
                        ImGui::PushID(entry->category_id);
                        ImGui::PushID(entry->list_index);

                        const std::string_view src = !entry->display_name.empty()
                            ? std::string_view(entry->display_name)
                            : std::string_view(entry->raw_name);
                        const std::string disp = svToStr(i18n.translateTerm(src, eff_mode));
                        const std::string cat_tr = translateSupplyCategory(entry->category_key, i18n, eff_mode, en);

                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(disp.c_str());

                        ImGui::TableNextColumn();
                        ImGui::TextColored(palette.text_secondary, "%s", cat_tr.c_str());

                        ImGui::TableNextColumn();
                        ImGui::Text("%d", static_cast<int>(entry->unit_cost));

                        ImGui::TableNextColumn();
                        if (entry->chosen_count > 0) {
                            ImGui::TextColored(palette.healthy, "%d", static_cast<int>(entry->chosen_count));
                        } else {
                            ImGui::TextColored(palette.text_secondary, "0");
                        }

                        ImGui::TableNextColumn();
                        ImGui::BeginDisabled(embark.preparing_embark || entry->chosen_count <= 0);
                        if (ImGui::SmallButton("-##CatSupDec")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::LifecycleEmbarkAdjustSupply;
                            cmd.phase10.category_id = entry->category_id;
                            cmd.phase10.item_index = -1;
                            cmd.phase10.catalog_list_index = entry->list_index;
                            cmd.phase10.delta = -1;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::BeginDisabled(embark.preparing_embark || embark.points_remaining < entry->unit_cost);
                        if (ImGui::SmallButton("+##CatSupInc")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::LifecycleEmbarkAdjustSupply;
                            cmd.phase10.category_id = entry->category_id;
                            cmd.phase10.item_index = -1;
                            cmd.phase10.catalog_list_index = entry->list_index;
                            cmd.phase10.delta = 1;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();

                        ImGui::PopID();
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M10Lifecycle::renderEmbarkAnimalsTab(float scale,
                                          const Phase10EmbarkSetupSnapshot& embark,
                                          const ModConfig& config,
                                          const I18nManager& i18n,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container_low);
    if (ImGui::BeginChild("##M10AnimalsPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border)) {
        const float chk_w = ImGui::CalcTextSize(uiText(en, "仅看已携带", "Chosen Only")).x + ImGui::GetFrameHeight() + 20.0f * scale;
        const float clear_w = (animal_search_[0] != '\0')
            ? (ImGui::CalcTextSize(uiText(en, "清空", "Clear")).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - chk_w - clear_w));
        ImGui::InputTextWithHint("##M10AnimalSearch",
                                 uiText(en, "搜索动物名 / 性别 / 拼音...", "Search animals or sex..."),
                                 animal_search_, sizeof(animal_search_));
        if (animal_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button(uiText(en, "清空##M10AnimalSearchClear", "Clear##M10AnimalSearchClear"))) {
                animal_search_[0] = '\0';
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox(uiText(en, "仅看已携带##M10AnimalChosenOnly", "Chosen Only##M10AnimalChosenOnly"),
                        &animals_chosen_only_);

        std::vector<const EmbarkAnimalEntry*> filtered;
        filtered.reserve(embark.animals.size());
        const std::string_view aq(animal_search_);
        for (const auto& a : embark.animals) {
            if (animals_chosen_only_ && a.chosen_count <= 0) {
                continue;
            }
            if (!aq.empty()) {
                const std::string disp = translateAnimalDisplayName(a, i18n, eff_mode);
                const char* sex = animalSexDisplay(a.sex_label, en);
                if (!matchesTextOrPinyin(disp, aq) &&
                    !matchesTextOrPinyin(a.raw_name, aq) &&
                    !matchesTextOrPinyin(sex, aq)) {
                    continue;
                }
            }
            filtered.push_back(&a);
        }

        ImGui::Spacing();
        constexpr ImGuiTableFlags kTableFlags =
            ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
        if (ImGui::BeginTable("##M10AnimalsTable", 6, kTableFlags, ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(uiText(en, "动物名", "Animal"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn(uiText(en, "性别", "Sex"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableSetupColumn(uiText(en, "单价", "Cost"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn(uiText(en, "已选数量", "Chosen"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn(uiText(en, "小计", "Total"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn(uiText(en, "操作", "Action"), ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const auto* a = filtered[static_cast<size_t>(row)];
                    ImGui::TableNextRow();
                    ImGui::PushID(a->etl_index);

                    const std::string disp = translateAnimalDisplayName(*a, i18n, eff_mode);
                    const char* sex = animalSexDisplay(a->sex_label, en);

                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(disp.c_str());

                    ImGui::TableNextColumn();
                    ImGui::TextColored(palette.text_secondary, "%s", sex);

                    ImGui::TableNextColumn();
                    ImGui::Text("%d", static_cast<int>(a->unit_cost));

                    ImGui::TableNextColumn();
                    if (a->chosen_count > 0) {
                        ImGui::TextColored(palette.healthy, "%d", static_cast<int>(a->chosen_count));
                    } else {
                        ImGui::TextColored(palette.text_secondary, "0");
                    }

                    ImGui::TableNextColumn();
                    ImGui::TextColored(a->chosen_count > 0 ? palette.accent_primary : palette.text_secondary,
                                       "%d",
                                       static_cast<int>(a->chosen_count * a->unit_cost));

                    ImGui::TableNextColumn();
                    ImGui::BeginDisabled(embark.preparing_embark || a->chosen_count <= 0);
                    if (ImGui::SmallButton("-##AniDec")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleEmbarkAdjustAnimal;
                        cmd.phase10.animal_etl_index = a->etl_index;
                        cmd.phase10.delta = -1;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    ImGui::BeginDisabled(embark.preparing_embark ||
                                         a->unit_cost <= 0 ||
                                         embark.points_remaining < a->unit_cost);
                    if (ImGui::SmallButton("+##AniInc")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleEmbarkAdjustAnimal;
                        cmd.phase10.animal_etl_index = a->etl_index;
                        cmd.phase10.delta = 1;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();

                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace modern_ui
