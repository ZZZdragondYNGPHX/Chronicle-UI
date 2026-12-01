#include "m10_lifecycle.h"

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

const char* progressTitleForKind(LifecycleScreenKind kind) noexcept {
    switch (kind) {
        case LifecycleScreenKind::LoadGame:    return "正在载入存档";
        case LifecycleScreenKind::SaveGame:    return "正在保存进度";
        case LifecycleScreenKind::AdoptRegion: return "正在展开世界";
        default:                               return "正在处理中";
    }
}

const char* gameTypeLabel(int32_t game_type, std::string_view key) noexcept {
    if (key == "DWARF_MAIN" || game_type == 0) {
        return "要塞模式";
    }
    if (key == "ADVENTURE_MAIN" || game_type == 1) {
        return "冒险者模式";
    }
    if (key == "VIEW_LEGENDS" || game_type == 2) {
        return "世界编年史";
    }
    if (key == "DWARF_RECLAIM" || game_type == 3) {
        return "光复旧寨";
    }
    if (key == "DWARF_UNRETIRE" || game_type == 8) {
        return "重返要塞";
    }
    return nullptr;
}

const char* gameTypeDesc(int32_t game_type, std::string_view key) noexcept {
    if (key == "DWARF_MAIN" || game_type == 0) {
        return "率领七名矮人开山建寨、经营工坊、抵御外敌，谱写要塞史诗";
    }
    if (key == "ADVENTURE_MAIN" || game_type == 1) {
        return "扮演独行旅者游历世界、探索遗迹与地城、结交四方豪杰";
    }
    if (key == "VIEW_LEGENDS" || game_type == 2) {
        return "查阅世界诞生的完整历史、文明兴衰、英雄谱系与传世神器";
    }
    return "以该模式进入当前世界";
}

const char* skillTabLabel(int32_t tab) noexcept {
    switch (tab) {
        case 0:  return "核心";
        case 1:  return "劳动";
        case 2:  return "战斗";
        default: return "其他";
    }
}

const char* animalSexDisplay(std::string_view sex_label) noexcept {
    if (sex_label == "female") {
        return "雌";
    }
    if (sex_label == "male") {
        return "雄";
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
                                    GlossaryMode mode) {
    if (cat_key.empty()) {
        return "杂项";
    }
    if (mode == GlossaryMode::Original) {
        return svToStr(cat_key);
    }
    const std::string_view tr = i18n.translateTerm(cat_key, mode);
    if (tr != cat_key) {
        return svToStr(tr);
    }
    if (cat_key == "DiggingImplements") return "挖掘工具";
    if (cat_key == "Wood") return "木材";
    if (cat_key == "Stone") return "石材";
    if (cat_key == "MetalBars") return "金属锭";
    if (cat_key == "StoneBlocks") return "石砖";
    if (cat_key == "Leather") return "皮革";
    if (cat_key == "ClothPlant" || cat_key == "ClothSilk" || cat_key == "ClothYarn") return "布料";
    if (cat_key == "ThreadPlant" || cat_key == "ThreadSilk" || cat_key == "ThreadYarn") return "丝线";
    if (cat_key == "RopesPlant" || cat_key == "RopesSilk" || cat_key == "RopesYarn") return "绳索";
    if (cat_key == "BagsPlant" || cat_key == "BagsLeather" || cat_key == "BagsSilk" || cat_key == "BagsYarn") return "袋子";
    if (cat_key == "Drinks") return "酒水";
    if (cat_key == "Meat") return "肉类";
    if (cat_key == "Fish") return "鱼类";
    if (cat_key == "Plants") return "植物作物";
    if (cat_key == "Seeds") return "种子";
    if (cat_key == "FruitsNuts") return "果仁";
    if (cat_key == "GardenVegetables") return "蔬菜";
    if (cat_key == "Cheese") return "奶酪";
    if (cat_key == "Eggs") return "禽蛋";
    if (cat_key == "Powders") return "粉末";
    if (cat_key == "Extracts") return "精华";
    if (cat_key == "Barrels") return "木桶";
    if (cat_key == "Buckets") return "水桶";
    if (cat_key == "Cages") return "笼子";
    if (cat_key == "Anvils") return "铁砧";
    if (cat_key == "Weapons" || cat_key == "TrainingWeapons") return "武器";
    if (cat_key == "Ammo") return "弹药";
    if (cat_key == "Shields") return "盾牌";
    if (cat_key == "Tools") return "工具";
    if (cat_key == "Splints") return "夹板";
    if (cat_key == "Crutches") return "拐杖";
    if (cat_key == "Quivers") return "箭袋";
    if (cat_key == "Backpacks") return "背包";
    if (cat_key == "FlasksWaterskins") return "水壶";
    if (cat_key == "CupsMugsGoblets") return "杯具";
    if (cat_key == "Sand") return "沙土";
    if (cat_key == "Clay") return "黏土";
    if (cat_key == "Glass") return "玻璃";
    if (cat_key == "Parchment") return "羊皮纸";
    if (cat_key == "Miscellaneous") return "杂项";
    return svToStr(cat_key);
}

ImVec4 tintedBg(const ImVec4& accent, const ImVec4& base, float mix) noexcept {
    return ImVec4(
        accent.x * mix + base.x * (1.0f - mix),
        accent.y * mix + base.y * (1.0f - mix),
        accent.z * mix + base.z * (1.0f - mix),
        1.0f);
}

bool renderFilterPill(const char* label,
                      bool active,
                      const ThemePalette& palette,
                      float scale,
                      bool is_first,
                      float max_x) {
    const float btn_w = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    if (!is_first) {
        const float next_x = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + btn_w;
        if (next_x <= max_x) {
            ImGui::SameLine(0.0f, 6.0f * scale);
        }
    }
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
    }
    const bool clicked = ImGui::Button(label);
    if (active) {
        ImGui::PopStyleColor(2);
    }
    return clicked;
}

void emitLegacyPassthrough(std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::LifecycleToggleLegacyPassthrough;
    cmd.bool_arg = true;
    out_commands.push_back(std::move(cmd));
}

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
                          std::vector<UiCommand>& out_commands,
                          bool* out_toggle_settings) {
    if (out_toggle_settings != nullptr) {
        *out_toggle_settings = false;
    }
    const float pad_x = std::min(16.0f * scale, display_size.x * 0.02f);
    const float pad_y = std::min(14.0f * scale, display_size.y * 0.02f);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 1.0f));

    if (ImGui::Begin("##ModernUiM10Lifecycle", nullptr, kFullscreenFlags)) {
        const auto& lc = snapshot.lifecycle;
        const LifecycleScreenKind screen = (lc != nullptr) ? lc->screen : LifecycleScreenKind::None;
        switch (screen) {
            case LifecycleScreenKind::Title:
                renderTitleScreen(display_size, scale, lc->title, config, i18n, fonts, palette, out_commands, out_toggle_settings);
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
                renderSiteSelectScreen(display_size, scale, lc->site_select, fonts, palette, out_commands);
                break;
            case LifecycleScreenKind::SetupDwarfGame:
                renderEmbarkSetupScreen(display_size, scale, lc->embark_setup, config, i18n, fonts, palette, out_commands);
                break;
            case LifecycleScreenKind::None:
            default: {
                const ImVec2 avail = ImGui::GetContentRegionAvail();
                const char* msg = "正在同步界面状态...";
                const ImVec2 sz = ImGui::CalcTextSize(msg);
                ImGui::SetCursorPos(ImVec2(
                    std::max(pad_x, (avail.x - sz.x) * 0.5f),
                    std::max(pad_y, (avail.y - sz.y) * 0.5f)));
                ImGui::TextColored(palette.text_secondary, "%s", msg);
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
                                     std::vector<UiCommand>& out_commands,
                                     bool* out_toggle_settings) {
    (void)display_size;
    (void)config;
    (void)i18n;

    if (!title_tab_initialized_) {
        title_tab_ = (!title.saves.empty() && title.can_continue)
            ? TitleRightTab::ContinueSaves
            : TitleRightTab::ExistingWorlds;
        title_tab_initialized_ = true;
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = std::min(14.0f * scale, avail.x * 0.02f);
    const float nav_w = std::clamp(260.0f * scale, 210.0f, std::max(210.0f, avail.x * 0.34f));

    // 左侧导航栏（支持纵向滚动，确保 1280x800 @ 2.0x 下全部按钮可达）
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 12.0f * scale));
    if (ImGui::BeginChild("##M10TitleNav", ImVec2(nav_w, avail.y), ImGuiChildFlags_Border)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "矮人要塞");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::TextColored(palette.text_secondary, "现代界面 v2.0");
        if (!title.version_text.empty()) {
            ImGui::TextWrapped("%s", title.version_text.c_str());
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float btn_h = ImGui::GetFrameHeight() + 6.0f * scale;
        const ImVec2 btn_sz(-1.0f, btn_h);

        auto navTabBtn = [&](const char* label, bool enabled, bool active, auto on_click) {
            ImGui::BeginDisabled(!enabled);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            }
            if (ImGui::Button(label, btn_sz)) {
                on_click();
            }
            if (active) {
                ImGui::PopStyleColor(2);
            }
            ImGui::EndDisabled();
            ImGui::Spacing();
        };

        navTabBtn("继续游玩##M10TitleContinue",
                  title.can_continue,
                  title_tab_ == TitleRightTab::ContinueSaves,
                  [&]() { title_tab_ = TitleRightTab::ContinueSaves; });

        navTabBtn("开始新游戏##M10TitleStartWorld",
                  title.can_start_world,
                  title_tab_ == TitleRightTab::ExistingWorlds,
                  [&]() { title_tab_ = TitleRightTab::ExistingWorlds; });

        ImGui::BeginDisabled(!title.can_new_world);
        if (ImGui::Button("创建新世界##M10TitleNewWorld", btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 2; // NewWorld
            out_commands.push_back(std::move(cmd));
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::BeginDisabled(!title.can_mods);
        if (ImGui::Button("模组管理##M10TitleMods", btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 4; // Mods
            out_commands.push_back(std::move(cmd));
        }
        ImGui::EndDisabled();
        ImGui::Spacing();

        ImGui::BeginDisabled(!title.can_settings);
        if (ImGui::Button("原版设置##M10TitleNativeSettings", btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleOpenNative;
            cmd.phase10.title_choice_id = 5; // Settings
            out_commands.push_back(std::move(cmd));
        }
        ImGui::EndDisabled();
        ImGui::Spacing();

        if (ImGui::Button("界面设置##M10TitleUiSettings", btn_sz)) {
            if (out_toggle_settings != nullptr) {
                *out_toggle_settings = true;
            }
        }
        ImGui::Spacing();

        if (ImGui::Button("原版界面##M10TitleLegacy", btn_sz)) {
            emitLegacyPassthrough(out_commands);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        if (ImGui::Button("退出游戏##M10TitleQuit", btn_sz)) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleTitleQuit;
            out_commands.push_back(std::move(cmd));
        }
        ImGui::PopStyleColor();

        if (!title.copyright_text.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "%s", title.copyright_text.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, gap);

    // 右侧内容区
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    if (ImGui::BeginChild("##M10TitleContent", ImVec2(0.0f, avail.y), ImGuiChildFlags_Border)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, false);

        if (!title.status_message.empty()) {
            ImGui::TextColored(palette.warning, "%s", title.status_message.c_str());
            ImGui::Separator();
        }

        if (title_tab_ == TitleRightTab::ContinueSaves) {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.border_gold, "继续游玩 · 存档与时间线");
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::Spacing();

            // 搜索栏
            const float clear_w = (save_search_[0] != '\0')
                ? (ImGui::CalcTextSize("清空").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
                : 0.0f;
            ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
            ImGui::InputTextWithHint("##M10SaveSearch", "搜索要塞名 / 世界名 / 拼音...", save_search_, sizeof(save_search_));
            if (save_search_[0] != '\0') {
                ImGui::SameLine();
                if (ImGui::Button("清空##M10SaveSearchClear")) {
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
                if (renderFilterPill("全部时间线##M10TimelineAll",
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
                    110.0f * scale,
                    ImGui::CalcTextSize("载入存档").x + ImGui::GetStyle().FramePadding.x * 2.0f + 16.0f * scale);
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
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    ImGui::Indent(10.0f * scale);

                    const char* fort_disp = save.fort_name.empty() ? "未命名要塞" : save.fort_name.c_str();
                    const char* mode_lbl = gameTypeLabel(save.game_type, {});
                    ImGui::TextColored(palette.text_primary, "%s", fort_disp);
                    if (mode_lbl != nullptr) {
                        ImGui::SameLine(0.0f, 8.0f * scale);
                        ImGui::TextColored(palette.border_gold, "[%s]", mode_lbl);
                    }
                    ImGui::TextColored(palette.text_secondary,
                                       "世界: %s  ·  第 %d 年  ·  目录: %s",
                                       save.world_name.empty() ? "—" : save.world_name.c_str(),
                                       static_cast<int>(save.year),
                                       save.folder_name.c_str());

                    const bool can_load = (save.world_index >= 0 && !save.folder_name.empty());
                    if (!stack_btn) {
                        const float btn_x = card_min.x + list_w - load_btn_w - 10.0f * scale;
                        const float btn_y = card_min.y + 10.0f * scale;
                        ImGui::SetCursorScreenPos(ImVec2(btn_x, btn_y));
                    }
                    ImGui::BeginDisabled(!can_load);
                    ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.healthy, palette.bg_panel, 0.25f));
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::Button("载入存档##LoadSave", ImVec2(stack_btn ? -10.0f * scale : load_btn_w, 0.0f))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleTitleLoadSave;
                        cmd.phase10.world_index = save.world_index;
                        cmd.phase10.save_folder = save.folder_name;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::EndDisabled();

                    ImGui::Unindent(10.0f * scale);
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    const float card_max_y = std::max(ImGui::GetCursorScreenPos().y,
                                                      card_min.y + ImGui::GetFrameHeight() + 20.0f * scale);
                    ImGui::SetCursorScreenPos(ImVec2(card_min.x, card_max_y));

                    dl->ChannelsSetCurrent(0);
                    dl->AddRectFilled(card_min,
                                      ImVec2(card_min.x + list_w, card_max_y),
                                      palette.col_bg_obsidian,
                                      4.0f * scale);
                    dl->AddRect(card_min,
                                ImVec2(card_min.x + list_w, card_max_y),
                                palette.col_border_shadow,
                                4.0f * scale,
                                0,
                                1.0f);
                    dl->ChannelsMerge();
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    ImGui::PopID();
                }

                if (shown == 0) {
                    ImGui::TextColored(palette.text_secondary,
                                       title.saves.empty() ? "当前尚无已保存的游玩存档" : "未找到匹配的存档");
                }
            }
            ImGui::EndChild();
        } else {
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.border_gold, "开始新游戏 · 既有世界");
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::Spacing();

            const float clear_w = (region_search_[0] != '\0')
                ? (ImGui::CalcTextSize("清空").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
                : 0.0f;
            ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
            ImGui::InputTextWithHint("##M10RegionSearch", "搜索世界名 / 目录名 / 拼音...", region_search_, sizeof(region_search_));
            if (region_search_[0] != '\0') {
                ImGui::SameLine();
                if (ImGui::Button("清空##M10RegionSearchClear")) {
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
                    110.0f * scale,
                    ImGui::CalcTextSize("进入世界").x + ImGui::GetStyle().FramePadding.x * 2.0f + 16.0f * scale);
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
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    ImGui::Indent(10.0f * scale);

                    const char* reg_disp = reg.display_name.empty() ? reg.folder_name.c_str() : reg.display_name.c_str();
                    ImGui::TextColored(palette.text_primary, "%s", reg_disp);
                    ImGui::TextColored(palette.text_secondary, "世界目录: %s", reg.folder_name.c_str());

                    const bool can_enter = (reg.region_index >= 0);
                    if (!stack_btn) {
                        const float btn_x = card_min.x + list_w - start_btn_w - 10.0f * scale;
                        const float btn_y = card_min.y + 10.0f * scale;
                        ImGui::SetCursorScreenPos(ImVec2(btn_x, btn_y));
                    }
                    ImGui::BeginDisabled(!can_enter);
                    ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.border_gold, palette.bg_panel, 0.25f));
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
                    if (ImGui::Button("进入世界##StartWorld", ImVec2(stack_btn ? -10.0f * scale : start_btn_w, 0.0f))) {
                        UiCommand cmd{};
                        cmd.type = CommandType::LifecycleTitleStartWorld;
                        cmd.phase10.region_index = reg.region_index;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::EndDisabled();

                    ImGui::Unindent(10.0f * scale);
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    const float card_max_y = std::max(ImGui::GetCursorScreenPos().y,
                                                      card_min.y + ImGui::GetFrameHeight() + 20.0f * scale);
                    ImGui::SetCursorScreenPos(ImVec2(card_min.x, card_max_y));

                    dl->ChannelsSetCurrent(0);
                    dl->AddRectFilled(card_min,
                                      ImVec2(card_min.x + list_w, card_max_y),
                                      palette.col_bg_obsidian,
                                      4.0f * scale);
                    dl->AddRect(card_min,
                                ImVec2(card_min.x + list_w, card_max_y),
                                palette.col_border_shadow,
                                4.0f * scale,
                                0,
                                1.0f);
                    dl->ChannelsMerge();
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
                    ImGui::PopID();
                }

                if (shown == 0) {
                    ImGui::TextColored(palette.text_secondary,
                                       title.regions.empty()
                                           ? "暂无既有世界，请点击左侧「创建新世界」生成新世界"
                                           : "未找到匹配的世界");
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
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float card_w = std::clamp(520.0f * scale, 320.0f, std::max(320.0f, avail.x - 32.0f));
    const float card_h = std::min(std::max(180.0f * scale, ImGui::GetTextLineHeightWithSpacing() * 7.5f),
                                  std::max(160.0f, avail.y - 24.0f));

    const ImVec2 start_pos = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(
        start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
        start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * scale, 16.0f * scale));
    if (ImGui::BeginChild("##M10ProgressCard", ImVec2(card_w, card_h), ImGuiChildFlags_Border)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);

        const LifecycleScreenKind effective_kind =
            (progress.kind != LifecycleScreenKind::None) ? progress.kind : screen_kind;
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "%s", progressTitleForKind(effective_kind));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (!progress.target_name.empty()) {
            ImGui::TextColored(palette.text_primary, "目标: %s", progress.target_name.c_str());
        }
        if (!progress.stage_key.empty()) {
            const std::string stage_disp = svToStr(i18n.translateTerm(progress.stage_key, config.glossary_mode));
            ImGui::TextColored(palette.text_secondary, "当前阶段: %s", stage_disp.c_str());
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
                          palette.col_border_gold,
                          palette,
                          scale);
        ImGui::Dummy(ImVec2(gauge_w, gauge_h + 4.0f * scale));

        ImGui::TextColored(palette.text_secondary,
                           "进度: %d%% (%d / %d)",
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
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float card_w = std::clamp(680.0f * scale, 360.0f, std::max(360.0f, avail.x - 24.0f));
    const float card_h = std::min(std::max(340.0f * scale, avail.y * 0.72f), std::max(260.0f, avail.y - 16.0f));

    const ImVec2 start_pos = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(
        start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
        start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * scale, 16.0f * scale));
    if (ImGui::BeginChild("##M10GameTypeCard", ImVec2(card_w, card_h), ImGuiChildFlags_Border)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "选择游戏模式");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::TextColored(palette.text_secondary, "为当前世界选择游玩方式");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float footer_h = ImGui::GetFrameHeight() + 14.0f * scale;
        const float body_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - footer_h);

        if (ImGui::BeginChild("##M10GameTypeList", ImVec2(0.0f, body_h), ImGuiChildFlags_None)) {
            const float btn_h = ImGui::GetFrameHeight() + 8.0f * scale;
            for (const auto& opt : choose.options) {
                ImGui::PushID(opt.index);
                const char* mapped = gameTypeLabel(opt.game_type, opt.key);
                const std::string title_lbl = (mapped != nullptr)
                    ? std::string(mapped)
                    : svToStr(i18n.translateTerm(opt.key, config.glossary_mode));
                const char* desc = gameTypeDesc(opt.game_type, opt.key);

                const bool is_dwarf_main = (opt.key == "DWARF_MAIN" || opt.game_type == 0);
                if (is_dwarf_main) {
                    ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.border_gold, palette.bg_obsidian, 0.22f));
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
                }
                const std::string btn_id = title_lbl + "##ChooseMode";
                if (ImGui::Button(btn_id.c_str(), ImVec2(-1.0f, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleChooseGameType;
                    cmd.phase10.game_type_index = opt.index;
                    out_commands.push_back(std::move(cmd));
                }
                if (is_dwarf_main) {
                    ImGui::PopStyleColor(2);
                }
                ImGui::TextColored(palette.text_secondary, "%s", desc);
                ImGui::Spacing();
                ImGui::Spacing();
                ImGui::PopID();
            }
            if (choose.options.empty()) {
                ImGui::TextColored(palette.text_secondary, "暂无可选游戏模式");
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::Spacing();
        if (ImGui::Button("返回标题##M10ModeBackTitle")) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleSiteBackToTitle;
            out_commands.push_back(std::move(cmd));
        }
        ImGui::SameLine();
        if (ImGui::Button("原版界面##M10ModeLegacy")) {
            emitLegacyPassthrough(out_commands);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void M10Lifecycle::renderSiteSelectScreen(const ImVec2& display_size,
                                          float scale,
                                          const Phase10SiteSelectSnapshot& site,
                                          const FontManager& fonts,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands) {
    (void)display_size;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = std::min(12.0f * scale, avail.x * 0.015f);
    const float side_w = std::clamp(360.0f * scale, 290.0f, std::max(290.0f, avail.x * 0.44f));
    const float map_pane_w = std::max(240.0f, avail.x - side_w - gap);

    const int32_t max_dim = std::clamp(site.max_embark_dim, 1, 16);
    const int16_t cur_w = static_cast<int16_t>(std::clamp<int>(site.embark_max_x - site.embark_min_x + 1, 1, 16));
    const int16_t cur_h = static_cast<int16_t>(std::clamp<int>(site.embark_max_y - site.embark_min_y + 1, 1, 16));

    // 左侧：交互式世界选址地图画布
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 10.0f * scale));
    if (ImGui::BeginChild("##M10SiteMapPane",
                          ImVec2(map_pane_w, avail.y),
                          ImGuiChildFlags_Border,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, false);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "世界选址地图");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::SameLine(0.0f, 10.0f * scale);
        ImGui::TextColored(palette.text_secondary,
                           "(%d × %d) · 点击或拖拽定位出发坐标",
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
            dl->AddRectFilled(map_p0, map_p1, IM_COL32(12, 16, 24, 255));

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
                    dl->AddCircleFilled(mp, dot_r, palette.col_border_gold);
                } else {
                    dl->AddCircleFilled(mp, std::max(1.5f, dot_r * 0.65f), IM_COL32(220, 226, 232, 175));
                }
            }

            // 叠加金色出发选框与坐标十字线
            const float sel_cx = map_p0.x + (static_cast<float>(std::clamp<int>(site.region_x, 0, w - 1)) + 0.5f) * px_scale;
            const float sel_cy = map_p0.y + (static_cast<float>(std::clamp<int>(site.region_y, 0, h - 1)) + 0.5f) * px_scale;
            const ImU32 cross_col = IM_COL32(235, 198, 112, 130);
            dl->AddLine(ImVec2(map_p0.x, sel_cy), ImVec2(map_p1.x, sel_cy), cross_col, 1.0f);
            dl->AddLine(ImVec2(sel_cx, map_p0.y), ImVec2(sel_cx, map_p1.y), cross_col, 1.0f);

            const float half_box = std::max(6.0f * scale, px_scale * 0.6f);
            const ImVec2 box_min(std::max(map_p0.x, sel_cx - half_box), std::max(map_p0.y, sel_cy - half_box));
            const ImVec2 box_max(std::min(map_p1.x, sel_cx + half_box), std::min(map_p1.y, sel_cy + half_box));
            dl->AddRect(box_min, box_max, IM_COL32(15, 12, 10, 230), 0.0f, 0, 3.0f);
            dl->AddRect(box_min, box_max, palette.col_border_gold, 0.0f, 0, 1.6f);
            dl->AddRect(map_p0, map_p1, palette.col_border_gold, 0.0f, 0, 1.5f);

            // 左键点击或拖拽画布按像素反算 (rx, ry) 下发 LifecycleSiteSetLocation
            const bool left_clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            const bool left_dragging = active && ImGui::IsMouseDown(ImGuiMouseButton_Left);
            if (left_clicked || left_dragging) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const int rx = std::clamp<int>(static_cast<int>(std::floor((mouse.x - map_p0.x) / px_scale)), 0, w - 1);
                const int ry = std::clamp<int>(static_cast<int>(std::floor((mouse.y - map_p0.y) / px_scale)), 0, h - 1);
                if (left_clicked || rx != site_drag_last_x_ || ry != site_drag_last_y_) {
                    site_drag_last_x_ = rx;
                    site_drag_last_y_ = ry;
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleSiteSetLocation;
                    cmd.phase10.region_x = static_cast<int16_t>(rx);
                    cmd.phase10.region_y = static_cast<int16_t>(ry);
                    cmd.phase10.embark_w = static_cast<int16_t>(std::clamp<int>(cur_w, 1, max_dim));
                    cmd.phase10.embark_h = static_cast<int16_t>(std::clamp<int>(cur_h, 1, max_dim));
                    out_commands.push_back(std::move(cmd));
                }
            } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                site_drag_last_x_ = -1;
                site_drag_last_y_ = -1;
            }

            if (hovered) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const int hx = std::clamp<int>(static_cast<int>(std::floor((mouse.x - map_p0.x) / px_scale)), 0, w - 1);
                const int hy = std::clamp<int>(static_cast<int>(std::floor((mouse.y - map_p0.y) / px_scale)), 0, h - 1);
                ImGui::BeginTooltip();
                ImGui::Text("区域坐标: (%d, %d)", hx, hy);
                for (const auto& marker : site.sites) {
                    if (std::abs(marker.x - hx) <= 1 && std::abs(marker.y - hy) <= 1) {
                        ImGui::TextColored(marker.is_own_civ ? palette.border_gold : palette.text_secondary,
                                           "据点: %s%s",
                                           marker.name.c_str(),
                                           marker.is_own_civ ? " (母国)" : "");
                        break;
                    }
                }
                ImGui::EndTooltip();
            }
        } else {
            ImGui::TextColored(palette.text_secondary, "正在读取世界地形图数据...");
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, gap);

    // 右侧：可滚动信息与控制栏 + 底部固定操作栏
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    if (ImGui::BeginChild("##M10SiteSidePane",
                          ImVec2(side_w, avail.y),
                          ImGuiChildFlags_Border,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, false);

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
            ImGui::TextColored(palette.border_gold,
                               "选址坐标 (%d, %d)",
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
                    addPill("海洋", palette.col_crisis);
                } else {
                    addPill("陆地", palette.col_healthy);
                }
                if (site.has_river) {
                    addPill("河流", palette.col_info);
                }
                if (site.is_mountain) {
                    addPill("山脉", palette.col_border_gold);
                }
                if (site.has_site_overlap) {
                    addPill("据点重叠", palette.col_crisis);
                }
                total_h += line_h;
                ImGui::Dummy(ImVec2(1.0f, total_h + 4.0f * scale));
            }

            ImGui::Separator();
            ImGui::TextColored(palette.text_secondary, "气候与地形摘要");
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
                row("海拔", site.elevation, "温度", site.temperature);
                row("降水", site.rainfall, "排水", site.drainage);
                row("火山", site.volcanism, "野性", site.savagery);
                row("邪恶", site.evilness, nullptr, 0);
                ImGui::EndTable();
            }

            // 警告徽章（解析 df::warn_flag 位掩码 + 据点重叠 + 纯山地禁用）
            if (site.warn_flags != 0 || site.has_site_overlap || pure_mountain_blocked) {
                ImGui::Spacing();
                ImGui::TextColored(palette.warning, "选址警告");
                if (site.has_site_overlap) {
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.crisis);
                    ImGui::TextWrapped("与已有据点重叠，无法在此建寨");
                    ImGui::PopStyleColor();
                }
                if (pure_mountain_blocked) {
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.crisis);
                    ImGui::TextWrapped("纯山地区域不可作为着陆点");
                    ImGui::PopStyleColor();
                }
                if (site.warn_flags != 0) {
                    struct WarnDef {
                        uint16_t mask;
                        const char* text;
                        bool severe;
                    };
                    static constexpr WarnDef kWarnDefs[] = {
                        {0x0002u, "轻度含水层", false},
                        {0x0004u, "重度含水层", true},
                        {0x0008u, "含盐水层", false},
                        {0x0010u, "地块面积偏大", false},
                        {0x0020u, "地块面积偏小", false},
                        {0x0040u, "衰落文明", true},
                        {0x0080u, "野性险境", false},
                        {0x0100u, "邪恶腐化", true},
                        {0x0200u, "亡灵复苏", true},
                        {0x0001u, "存在环境警告", false},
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
                        const float est_w = ImGui::CalcTextSize(wd.text).x + 14.0f * scale;
                        if (!first && cursor.x + est_w > max_x) {
                            cursor.x = start_x;
                            cursor.y += line_h + 4.0f * scale;
                            total_h += line_h + 4.0f * scale;
                            line_h = 0.0f;
                        }
                        first = false;
                        ImVec2 sz{};
                        drawStatusPill(dl, cursor, wd.text, wd.severe ? palette.col_crisis : palette.col_warning, palette, scale, &sz);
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
                               "出发地块尺寸: %d × %d (上限 %d×%d)",
                               static_cast<int>(cur_w),
                               static_cast<int>(cur_h),
                               static_cast<int>(max_dim),
                               static_cast<int>(max_dim));

            ImGui::BeginDisabled(site.setting_up_embark);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("宽");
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
            ImGui::Text("高");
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
            ImGui::TextColored(palette.text_secondary, "母国文明");
            if (site.start_civs.empty()) {
                ImGui::TextColored(palette.text_secondary, "无可选母国文明");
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
                                      "%s (人口 %d · 据点 %d)##CivOpt",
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
                                   "人口: %d  ·  据点数: %d",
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
                    ? "正在准备出发工作台，请稍候..."
                    : (site.is_ocean
                           ? "海洋区域无法建寨，请选择陆地坐标"
                           : (site.has_site_overlap
                                  ? "与已有据点重叠，无法在此建寨"
                                  : (pure_mountain_blocked
                                         ? "纯山地区域不可作为着陆点"
                                         : "当前选址坐标不可出发")));
                ImGui::PushStyleColor(ImGuiCol_Text, site.setting_up_embark ? palette.warning : palette.crisis);
                ImGui::TextWrapped("%s", reason);
                ImGui::PopStyleColor();
            }

            ImGui::BeginDisabled(!can_confirm);
            ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.healthy, palette.bg_obsidian, 0.28f));
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            if (ImGui::Button("确认选址 · 整备出发##M10SiteConfirm", ImVec2(-1.0f, primary_h))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleSiteConfirmEmbark;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::PopStyleColor(2);
            ImGui::EndDisabled();

            const float half_w = std::max(60.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
            if (ImGui::Button("返回标题##M10SiteBack", ImVec2(half_w, 0.0f))) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleSiteBackToTitle;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::SameLine();
            if (ImGui::Button("原版选址##M10SiteLegacy", ImVec2(-1.0f, 0.0f))) {
                emitLegacyPassthrough(out_commands);
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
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
    const ImVec2 avail = ImGui::GetContentRegionAvail();

    // 子模式 1：初始引导双卡（快速启程 vs 精心筹备）
    if (embark.initial_selection) {
        const float card_w = std::clamp(740.0f * scale, 380.0f, std::max(380.0f, avail.x - 24.0f));
        const float card_h = std::min(std::max(340.0f * scale, avail.y * 0.68f), std::max(260.0f, avail.y - 16.0f));
        const ImVec2 start_pos = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(
            start_pos.x + std::max(0.0f, (avail.x - card_w) * 0.5f),
            start_pos.y + std::max(0.0f, (avail.y - card_h) * 0.5f)));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * scale, 16.0f * scale));
        if (ImGui::BeginChild("##M10EmbarkGuideCard", ImVec2(card_w, card_h), ImGuiChildFlags_Border)) {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);

            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.border_gold, "整备出发 · 选择启程方式");
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            if (!embark.fort_translated_name.empty() || !embark.group_translated_name.empty()) {
                ImGui::TextColored(palette.text_secondary,
                                   "要塞: %s  ·  远征队: %s",
                                   embark.fort_translated_name.empty() ? embark.fort_name.c_str() : embark.fort_translated_name.c_str(),
                                   embark.group_translated_name.empty() ? embark.group_name.c_str() : embark.group_translated_name.c_str());
            }
            if (embark.preparing_embark) {
                ImGui::TextColored(palette.warning, "正在生成要塞地图，请稍候...");
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const float footer_h = ImGui::GetFrameHeight() + 14.0f * scale;
            const float body_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - footer_h);
            if (ImGui::BeginChild("##M10EmbarkGuideBody", ImVec2(0.0f, body_h), ImGuiChildFlags_None)) {
                const float btn_h = ImGui::GetFrameHeight() + 10.0f * scale;
                ImGui::BeginDisabled(embark.preparing_embark);

                ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.healthy, palette.bg_obsidian, 0.25f));
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::Button("快速启程（默认配置）##M10EmbarkQuickStart", ImVec2(-1.0f, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkQuickStart;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor(2);
                ImGui::TextColored(palette.text_secondary, "使用原版推荐的七矮人技能与基础物资，直接开始建设要塞");
                ImGui::Spacing();
                ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.border_gold, palette.bg_obsidian, 0.25f));
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
                if (ImGui::Button("精心筹备（自定义队伍与补给）##M10EmbarkCustom", ImVec2(-1.0f, btn_h))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::LifecycleEmbarkEnterCustom;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor(2);
                ImGui::TextColored(palette.text_secondary, "自定义七名矮人的技能专精、采购补给原料并挑选随行牲畜");

                ImGui::EndDisabled();
            }
            ImGui::EndChild();

            ImGui::Separator();
            ImGui::Spacing();
            ImGui::BeginDisabled(embark.preparing_embark);
            if (ImGui::Button("返回选址##M10EmbarkGuideBack")) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleEmbarkBackToSite;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("原版界面##M10EmbarkGuideLegacy")) {
                emitLegacyPassthrough(out_commands);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }

    // 子模式 2：自定义七矮人与采购工作台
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

    // 顶部信息条（窄屏/2.0x 自动换行）
    const float top_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    {
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "出发整备工作台");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        // 预算、技能点、异议徽章
        ImGui::SameLine(0.0f, 12.0f * scale);
        const ImVec4 pts_col = (embark.points_remaining < 0)
            ? palette.crisis
            : (embark.points_remaining > 0 ? palette.border_gold : palette.healthy);
        ImGui::TextColored(pts_col, "剩余预算: %d 点", static_cast<int>(embark.points_remaining));
        ImGui::SameLine(0.0f, 12.0f * scale);
        ImGui::TextColored(embark.total_skill_picks_left > 0 ? palette.info : palette.healthy,
                           "剩余技能点: %d",
                           static_cast<int>(embark.total_skill_picks_left));

        if (!embark.objections.empty()) {
            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::TextColored(palette.warning, "出发提醒 (%zu)", embark.objections.size());
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                for (const auto& obj : embark.objections) {
                    ImGui::TextWrapped("· %s", obj.c_str());
                }
                ImGui::EndTooltip();
            }
        }

        // 要塞名、远征队名与出发预设（自动换行防截断）
        const float input_w = std::clamp(140.0f * scale, 110.0f, 220.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("要塞名");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputText("##M10FortName", fort_name_buf_, sizeof(fort_name_buf_));

        const float group_need = ImGui::CalcTextSize("远征队名").x + input_w + 24.0f * scale;
        if (ImGui::GetItemRectMax().x + group_need <= top_max_x) {
            ImGui::SameLine(0.0f, 10.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::Text("远征队名");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputText("##M10GroupName", group_name_buf_, sizeof(group_name_buf_));

        const float save_btn_w = ImGui::CalcTextSize("保存名称").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale;
        if (ImGui::GetItemRectMax().x + save_btn_w <= top_max_x) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::BeginDisabled(embark.preparing_embark);
        if (ImGui::Button("保存名称##M10SaveNames")) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleEmbarkSetNames;
            cmd.phase10.text_primary = fort_name_buf_;
            cmd.phase10.text_secondary = group_name_buf_;
            out_commands.push_back(std::move(cmd));
        }

        if (!embark.profiles.empty()) {
            const float prof_combo_w = std::clamp(130.0f * scale, 100.0f, 190.0f);
            const float prof_need = prof_combo_w + ImGui::CalcTextSize("应用预设").x + 36.0f * scale;
            if (ImGui::GetItemRectMax().x + prof_need <= top_max_x) {
                ImGui::SameLine(0.0f, 12.0f * scale);
            }
            const char* cur_prof_name = embark.profiles.front().name.c_str();
            for (const auto& pr : embark.profiles) {
                if (pr.index == selected_profile_index_) {
                    cur_prof_name = pr.name.c_str();
                    break;
                }
            }
            ImGui::SetNextItemWidth(prof_combo_w);
            if (ImGui::BeginCombo("##M10ProfileCombo", cur_prof_name)) {
                for (const auto& pr : embark.profiles) {
                    ImGui::PushID(pr.index);
                    const bool is_sel = (pr.index == selected_profile_index_);
                    if (ImGui::Selectable(pr.name.c_str(), is_sel)) {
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
            if (ImGui::Button("应用预设##M10ApplyProfile") && selected_profile_index_ >= 0) {
                UiCommand cmd{};
                cmd.type = CommandType::LifecycleEmbarkApplyProfile;
                cmd.phase10.profile_index = selected_profile_index_;
                out_commands.push_back(std::move(cmd));
            }
        }
        ImGui::EndDisabled();

        // 三大页签按钮
        ImGui::Spacing();
        auto tabBtn = [&](const char* label, EmbarkTab tab, bool first) {
            if (!first) {
                ImGui::SameLine(0.0f, 8.0f * scale);
            }
            const bool active = (embark_tab_ == tab);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            }
            if (ImGui::Button(label)) {
                embark_tab_ = tab;
            }
            if (active) {
                ImGui::PopStyleColor(2);
            }
        };
        tabBtn("七矮人技能##M10EmbarkTab0", EmbarkTab::Dwarves, true);
        tabBtn("补给采购##M10EmbarkTab1", EmbarkTab::Supplies, false);
        tabBtn("随行牲畜##M10EmbarkTab2", EmbarkTab::Animals, false);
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
        if (ImGui::Button("返回选址##M10EmbarkBack")) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleEmbarkBackToSite;
            out_commands.push_back(std::move(cmd));
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("原版界面##M10EmbarkLegacy")) {
            emitLegacyPassthrough(out_commands);
        }

        const char* launch_lbl = embark.preparing_embark
            ? "正在生成要塞地图...##M10EmbarkLaunch"
            : "踏上征途 · 正式出发##M10EmbarkLaunch";
        const float launch_w = ImGui::CalcTextSize(launch_lbl, nullptr, true).x +
                               ImGui::GetStyle().FramePadding.x * 2.0f + 20.0f * scale;
        ImGui::SameLine();
        const float right_x = std::max(ImGui::GetCursorPosX() + 8.0f * scale,
                                       ImGui::GetWindowContentRegionMax().x - launch_w);
        ImGui::SetCursorPosX(right_x);

        ImGui::BeginDisabled(embark.preparing_embark || embark.points_remaining < 0);
        ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.healthy, palette.bg_obsidian, 0.30f));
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
        ImGui::TextColored(palette.border_gold, "出发前确认");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::Separator();
        ImGui::Spacing();

        if (embark.points_remaining > 0) {
            ImGui::TextColored(palette.warning, "· 尚有 %d 点出发预算未分配", static_cast<int>(embark.points_remaining));
        }
        if (embark.total_skill_picks_left > 0) {
            ImGui::TextColored(palette.warning, "· 尚有 %d 点矮人技能未分配", static_cast<int>(embark.total_skill_picks_left));
        }
        for (const auto& obj : embark.objections) {
            ImGui::TextWrapped("· %s", obj.c_str());
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, tintedBg(palette.healthy, palette.bg_obsidian, 0.30f));
        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
        if (ImGui::Button("确认直接出发##M10ConfirmLaunch")) {
            UiCommand cmd{};
            cmd.type = CommandType::LifecycleEmbarkLaunch;
            out_commands.push_back(std::move(cmd));
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("继续筹备##M10CancelLaunch")) {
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
    if (embark.dwarves.empty()) {
        ImGui::TextColored(palette.text_secondary, "暂无出发矮人数据");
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    if (ImGui::BeginChild("##M10DwarfList", ImVec2(list_w, avail.y), ImGuiChildFlags_Border)) {
        ImGui::TextColored(palette.border_gold, "七矮人队伍 (%zu)", embark.dwarves.size());
        ImGui::Separator();
        for (const auto& d : embark.dwarves) {
            ImGui::PushID(d.index);
            const bool is_sel = (d.index == selected_dwarf->index);
            const char* name_txt = !d.display_name.empty()
                ? d.display_name.c_str()
                : (!d.first_name.empty() ? d.first_name.c_str() : "矮人");
            char row_buf[160];
            std::snprintf(row_buf,
                          sizeof(row_buf),
                          "%s (剩%d)##DwarfSel",
                          name_txt,
                          static_cast<int>(d.skill_picks_left));
            if (is_sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    if (ImGui::BeginChild("##M10DwarfDetail", ImVec2(0.0f, avail.y), ImGuiChildFlags_Border)) {
        const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        const float name_input_w = std::clamp(130.0f * scale, 95.0f, 190.0f);

        ImGui::AlignTextToFramePadding();
        ImGui::Text("名");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(name_input_w);
        ImGui::InputText("##M10DwarfFirstName", dwarf_first_buf_, sizeof(dwarf_first_buf_));

        const float nick_need = ImGui::CalcTextSize("昵称").x + name_input_w + 24.0f * scale;
        if (ImGui::GetItemRectMax().x + nick_need <= max_x) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::Text("昵称");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(name_input_w);
        ImGui::InputText("##M10DwarfNickname", dwarf_nick_buf_, sizeof(dwarf_nick_buf_));

        const float save_w = ImGui::CalcTextSize("保存姓名").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale;
        if (ImGui::GetItemRectMax().x + save_w <= max_x) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::BeginDisabled(embark.preparing_embark);
        if (ImGui::Button("保存姓名##M10SaveDwarfName")) {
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
        ImGui::TextColored(palette.border_gold,
                           "已分配技能 (剩余技能点: %d)",
                           static_cast<int>(selected_dwarf->skill_picks_left));
        if (selected_dwarf->skills.empty()) {
            ImGui::TextColored(palette.text_secondary, "尚未分配技能，请在下方技能目录点击「+」加点");
        } else {
            for (const auto& [sk_id, rating] : selected_dwarf->skills) {
                ImGui::PushID(sk_id);
                std::string sk_name;
                if (auto it = skill_defs.find(sk_id); it != skill_defs.end() && it->second != nullptr) {
                    const std::string_view src = !it->second->caption.empty()
                        ? std::string_view(it->second->caption)
                        : std::string_view(it->second->key);
                    sk_name = svToStr(i18n.translateTerm(src, config.glossary_mode));
                } else {
                    sk_name = "技能 #" + std::to_string(sk_id);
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
        ImGui::TextColored(palette.text_secondary, "技能目录");
        const float sk_clear_w = (skill_search_[0] != '\0')
            ? (ImGui::CalcTextSize("清空").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - sk_clear_w));
        ImGui::InputTextWithHint("##M10SkillSearch", "搜索技能名 / 英文 / 拼音...", skill_search_, sizeof(skill_search_));
        if (skill_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button("清空##M10SkillSearchClear")) {
                skill_search_[0] = '\0';
            }
        }

        if (renderFilterPill("全部##SkCatAll", skill_tab_filter_ < 0, palette, scale, true, max_x)) {
            skill_tab_filter_ = -1;
        }
        static constexpr const char* kCatLabels[] = {"核心##SkCat0", "劳动##SkCat1", "战斗##SkCat2", "其他##SkCat3"};
        for (int c = 0; c < 4; ++c) {
            if (renderFilterPill(kCatLabels[c], skill_tab_filter_ == c, palette, scale, false, max_x)) {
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
                const std::string_view tr = i18n.translateTerm(src, config.glossary_mode);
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
            ImGui::TableSetupColumn("技能名", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("分类", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("等级", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered_skills.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const auto* sd = filtered_skills[static_cast<size_t>(row)];
                    ImGui::TableNextRow();
                    ImGui::PushID(sd->skill_id);

                    const std::string_view src = !sd->caption.empty() ? std::string_view(sd->caption) : std::string_view(sd->key);
                    const std::string disp = svToStr(i18n.translateTerm(src, config.glossary_mode));
                    int32_t rating = 0;
                    if (auto it = dwarf_ratings.find(sd->skill_id); it != dwarf_ratings.end()) {
                        rating = it->second;
                    }

                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(disp.c_str());

                    ImGui::TableNextColumn();
                    ImGui::TextColored(palette.text_secondary, "%s", skillTabLabel(sd->tab));

                    ImGui::TableNextColumn();
                    if (rating > 0) {
                        ImGui::TextColored(palette.border_gold, "Lv.%d", static_cast<int>(rating));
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    if (ImGui::BeginChild("##M10SuppliesPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border)) {
        const float max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;

        // 顶部切换：已选补给 / 可购目录
        if (renderFilterPill("已选补给##M10SupplyModeChosen", !supplies_show_catalog_, palette, scale, true, max_x)) {
            supplies_show_catalog_ = false;
        }
        if (renderFilterPill("可购目录##M10SupplyModeCatalog", supplies_show_catalog_, palette, scale, false, max_x)) {
            supplies_show_catalog_ = true;
        }
        char mode_cnt_buf[64];
        std::snprintf(mode_cnt_buf,
                      sizeof(mode_cnt_buf),
                      "已选 %zu · 目录 %zu",
                      embark.supplies.size(),
                      embark.supply_catalog.size());
        if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize(mode_cnt_buf).x + 16.0f * scale <= max_x) {
            ImGui::SameLine(0.0f, 10.0f * scale);
        }
        ImGui::TextColored(palette.text_secondary, "%s", mode_cnt_buf);

        const float clear_w = (supply_search_[0] != '\0')
            ? (ImGui::CalcTextSize("清空").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(140.0f, ImGui::GetContentRegionAvail().x - clear_w));
        ImGui::InputTextWithHint("##M10SupplySearch", "搜索补给名称 / 分类 / 拼音...", supply_search_, sizeof(supply_search_));
        if (supply_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button("清空##M10SupplySearchClear")) {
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
                cats.emplace_back(cid, translateSupplyCategory(ckey, i18n, config.glossary_mode));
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

        if (renderFilterPill("全部分类##SupCatAll", supply_category_filter_ < 0, palette, scale, true, max_x)) {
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
                    const std::string disp = svToStr(i18n.translateTerm(src, config.glossary_mode));
                    const std::string cat_tr = translateSupplyCategory(s.category_key, i18n, config.glossary_mode);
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
                ImGui::TableSetupColumn("货品名", ImGuiTableColumnFlags_WidthStretch, 3.0f);
                ImGui::TableSetupColumn("分类", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                ImGui::TableSetupColumn("单价", ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn("数量", ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn("小计", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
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
                        const std::string disp = svToStr(i18n.translateTerm(src, config.glossary_mode));
                        const std::string cat_tr = translateSupplyCategory(s->category_key, i18n, config.glossary_mode);

                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(disp.c_str());

                        ImGui::TableNextColumn();
                        ImGui::TextColored(palette.text_secondary, "%s", cat_tr.c_str());

                        ImGui::TableNextColumn();
                        ImGui::Text("%d", static_cast<int>(s->unit_cost));

                        ImGui::TableNextColumn();
                        ImGui::Text("%d", static_cast<int>(s->stack_size));

                        ImGui::TableNextColumn();
                        ImGui::TextColored(palette.border_gold, "%d", static_cast<int>(s->stack_size * s->unit_cost));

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
                    const std::string disp = svToStr(i18n.translateTerm(src, config.glossary_mode));
                    const std::string cat_tr = translateSupplyCategory(entry.category_key, i18n, config.glossary_mode);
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
                ImGui::TableSetupColumn("货品名", ImGuiTableColumnFlags_WidthStretch, 3.2f);
                ImGui::TableSetupColumn("分类", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                ImGui::TableSetupColumn("单价", ImGuiTableColumnFlags_WidthStretch, 0.9f);
                ImGui::TableSetupColumn("已选数量", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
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
                        const std::string disp = svToStr(i18n.translateTerm(src, config.glossary_mode));
                        const std::string cat_tr = translateSupplyCategory(entry->category_key, i18n, config.glossary_mode);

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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_panel);
    if (ImGui::BeginChild("##M10AnimalsPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border)) {
        const float chk_w = ImGui::CalcTextSize("仅看已携带").x + ImGui::GetFrameHeight() + 20.0f * scale;
        const float clear_w = (animal_search_[0] != '\0')
            ? (ImGui::CalcTextSize("清空").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f * scale)
            : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - chk_w - clear_w));
        ImGui::InputTextWithHint("##M10AnimalSearch", "搜索动物名 / 性别 / 拼音...", animal_search_, sizeof(animal_search_));
        if (animal_search_[0] != '\0') {
            ImGui::SameLine();
            if (ImGui::Button("清空##M10AnimalSearchClear")) {
                animal_search_[0] = '\0';
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox("仅看已携带##M10AnimalChosenOnly", &animals_chosen_only_);

        std::vector<const EmbarkAnimalEntry*> filtered;
        filtered.reserve(embark.animals.size());
        const std::string_view aq(animal_search_);
        for (const auto& a : embark.animals) {
            if (animals_chosen_only_ && a.chosen_count <= 0) {
                continue;
            }
            if (!aq.empty()) {
                const std::string disp = translateAnimalDisplayName(a, i18n, config.glossary_mode);
                const char* sex = animalSexDisplay(a.sex_label);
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
            ImGui::TableSetupColumn("动物名", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("性别", ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableSetupColumn("单价", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("已选数量", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("小计", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const auto* a = filtered[static_cast<size_t>(row)];
                    ImGui::TableNextRow();
                    ImGui::PushID(a->etl_index);

                    const std::string disp = translateAnimalDisplayName(*a, i18n, config.glossary_mode);
                    const char* sex = animalSexDisplay(a->sex_label);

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
                    ImGui::TextColored(a->chosen_count > 0 ? palette.border_gold : palette.text_secondary,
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
