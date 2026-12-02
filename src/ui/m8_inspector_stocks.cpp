#include "m8_inspector_stocks.h"

#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kM8WindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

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

} // namespace

void M8InspectorStocks::openUnitInspector(int32_t unit_id) noexcept {
    if (unit_id < 0) {
        return;
    }
    unit_open_ = true;
    inspected_unit_id_ = unit_id;
    unit_draft_synced_ = false;
    unit_draft_dirty_ = false;
}

void M8InspectorStocks::closeUnitInspector() noexcept {
    unit_open_ = false;
    inspected_unit_id_ = -1;
    unit_draft_synced_ = false;
    unit_draft_dirty_ = false;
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
                                            ImVec2* out_size) {
    if (!unit_open_) {
        return false;
    }

    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    const float pad = 10.0f * scale;
    const float avail_w = std::max(300.0f, display_size.x - pad * 2.0f);
    const float avail_h = std::max(200.0f, display_size.y - top_bar_h - bottom_reserve - pad * 2.0f);
    const float win_w = std::min(640.0f * scale, avail_w);
    const float win_h = std::min(540.0f * scale, avail_h);

    const float pos_x = std::max(pad, display_size.x - win_w - pad);
    const float pos_y = top_bar_h + pad;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiUnitInspector", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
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

        const auto uptr = snapshot.unit_inspector;
        const bool ready = (uptr != nullptr && uptr->valid && uptr->unit_id == inspected_unit_id_);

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

            const std::string nick_suffix = u.nickname.empty()
                ? std::string()
                : (u.nickname + uiText(en, "」", "\""));
            ImGui::TextColored(palette.text_primary,
                               uiText(en, "%s%s%s  (%s · %s · %d岁)", "%s%s%s  (%s · %s · Age %d)"),
                               u.display_name.c_str(),
                               u.nickname.empty() ? "" : uiText(en, " 「", " \""),
                               nick_suffix.c_str(),
                               race_tr.c_str(),
                               sexLabel(u.sex, en),
                               static_cast<int>(u.age_years));
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (ImGui::SmallButton(uiText(en, "定位##UnitFocus", "Focus##UnitFocus"))) {
                emitFocus(u.x, u.y, u.z, out_commands);
            }
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "职业: %s · 当前工作: %s", "Profession: %s · Job: %s"),
                               prof_tr.c_str(), job_tr.c_str());

            // 昵称编辑 + 驱逐 + 动物屠宰/阉割
            ImGui::SetNextItemWidth(std::min(160.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
            if (ImGui::InputTextWithHint("##M8UnitNickname",
                                         uiText(en, "输入昵称...", "Nickname..."),
                                         unit_nick_buf_.data(), unit_nick_buf_.size())) {
                unit_draft_dirty_ = true;
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (ImGui::SmallButton(uiText(en, "保存昵称", "Save Nickname"))) {
                UiCommand cmd{};
                cmd.type = CommandType::SetUnitNickname;
                cmd.phase8.unit_id = u.unit_id;
                cmd.phase8.custom_name = unit_nick_buf_.data();
                out_commands.push_back(std::move(cmd));
                unit_draft_dirty_ = false;
                synced_unit_gen_ = u.generation;
            }
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::BeginDisabled(!u.can_expel);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
            if (ImGui::SmallButton(uiText(en, "驱逐离境", "Expel"))) {
                UiCommand cmd{};
                cmd.type = CommandType::ExpelUnit;
                cmd.phase8.unit_id = u.unit_id;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !u.can_expel) {
                const std::string expel_tip = u.cannot_expel_reason.empty()
                    ? std::string(uiText(en, "当前单位无法驱逐", "This unit cannot be expelled"))
                    : svToStr(i18n.translateTerm(u.cannot_expel_reason, eff_mode));
                ImGui::SetTooltip("%s", expel_tip.c_str());
            }

            if (u.is_animal) {
                ImGui::SameLine(0.0f, 6.0f * scale);
                const bool disable_slaughter = u.is_pet || !u.can_slaughter;
                ImGui::BeginDisabled(disable_slaughter);
                if (ImGui::SmallButton(u.marked_for_slaughter
                                           ? uiText(en, "取消屠宰", "Cancel Butcher")
                                           : uiText(en, "标记屠宰", "Butcher"))) {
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

                ImGui::SameLine(0.0f, 6.0f * scale);
                if (u.is_gelded) {
                    ImGui::BeginDisabled(true);
                    ImGui::SmallButton(uiText(en, "已阉割", "Gelded"));
                    ImGui::EndDisabled();
                } else {
                    ImGui::BeginDisabled(!u.is_geldable);
                    if (ImGui::SmallButton(u.marked_for_gelding
                                               ? uiText(en, "取消阉割", "Cancel Geld")
                                               : uiText(en, "标记阉割", "Geld"))) {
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
                }
            }

            ImGui::Separator();
            // 5 个内部分页
            struct UnitTabDef {
                M8UnitTab tab;
                const char* zh;
                const char* en;
            };
            static constexpr UnitTabDef kUnitTabs[] = {
                {M8UnitTab::EmotionsNeeds,  "情绪与需求",     "Mood & Needs"},
                {M8UnitTab::HealthWounds,   "伤情与医疗",     "Health & Wounds"},
                {M8UnitTab::Inventory,      "随身物品",       "Inventory"},
                {M8UnitTab::RelationsRooms, "亲友信仰与房间", "Relations & Rooms"},
                {M8UnitTab::SkillsAttrs,    "技能与属性",     "Skills & Attrs"},
            };
            for (size_t i = 0; i < std::size(kUnitTabs); ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                int pushed = 0;
                pushPillColor(unit_tab_ == kUnitTabs[i].tab, palette, pushed);
                if (ImGui::SmallButton(uiText(en, kUnitTabs[i].zh, kUnitTabs[i].en))) {
                    unit_tab_ = kUnitTabs[i].tab;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }

            ImGui::Spacing();
            if (ImGui::BeginChild("##M8UnitTabBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
                switch (unit_tab_) {
                    case M8UnitTab::EmotionsNeeds: {
                        const float gauge_w = std::max(140.0f * scale, ImGui::GetContentRegionAvail().x - 16.0f * scale);
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "压力: %d · 长期压力: %d · 专注度: %d / %d",
                                                      "Stress: %d · Long-term: %d · Focus: %d / %d"),
                                           static_cast<int>(u.stress),
                                           static_cast<int>(u.longterm_stress),
                                           static_cast<int>(u.current_focus),
                                           static_cast<int>(u.undistracted_focus));
                        const float stress_frac = std::clamp((static_cast<float>(u.stress) + 50000.0f) / 100000.0f, 0.0f, 1.0f);
                        const ImU32 st_col = (u.stress_tier >= 3) ? palette.col_crisis
                            : (u.stress_tier == 2 ? palette.col_warning : (u.stress_tier == 0 ? palette.col_healthy : palette.col_info));
                        const ImVec2 gp0 = ImGui::GetCursorScreenPos();
                        drawProgressGauge(ImGui::GetWindowDrawList(), gp0,
                                          ImVec2(gp0.x + gauge_w, gp0.y + 8.0f * scale),
                                          stress_frac, st_col, palette, scale);
                        ImGui::Dummy(ImVec2(gauge_w, 12.0f * scale));

                        ImGui::Separator();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "近期情绪思绪 (%zu)", "Recent Thoughts (%zu)"),
                                           u.emotions.size());
                        for (const auto& em : u.emotions) {
                            const std::string emo_tr = svToStr(i18n.translateTerm(em.emotion_key, eff_mode));
                            const std::string th_tr = svToStr(i18n.translateTerm(em.thought_caption, eff_mode));
                            ImGui::BulletText(uiText(en, "[%s] %s (强度 %d · 第 %d 年)",
                                                         "[%s] %s (Strength %d · Year %d)"),
                                              emo_tr.c_str(), th_tr.c_str(),
                                              static_cast<int>(em.strength), static_cast<int>(em.year));
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "未满足需求 (%zu)", "Unmet Needs (%zu)"),
                                           u.unmet_needs.size());
                        for (const auto& nd : u.unmet_needs) {
                            const std::string nd_tr = svToStr(i18n.translateTerm(nd.need_key, eff_mode));
                            ImGui::TextColored(nd.focus_level < 0 ? palette.warning : palette.text_primary,
                                               uiText(en, "• %s%s%s (专注 %d / 需求 %d)",
                                                          "• %s%s%s (Focus %d / Need %d)"),
                                               nd_tr.c_str(),
                                               nd.deity_name.empty() ? "" : " · ",
                                               nd.deity_name.c_str(),
                                               static_cast<int>(nd.focus_level),
                                               static_cast<int>(nd.need_level));
                        }

                        if (!u.personality_facets.empty() || !u.preferences.empty()) {
                            ImGui::Separator();
                            ImGui::TextColored(palette.accent_primary, "%s",
                                               uiText(en, "性格与偏好", "Personality & Preferences"));
                            for (const auto& pf : u.personality_facets) {
                                ImGui::BulletText("%s", svToStr(i18n.translateTerm(pf, eff_mode)).c_str());
                            }
                            for (const auto& pref : u.preferences) {
                                ImGui::BulletText(uiText(en, "偏好: %s", "Pref: %s"),
                                                  svToStr(i18n.translateTerm(pref, eff_mode)).c_str());
                            }
                        }
                        break;
                    }
                    case M8UnitTab::HealthWounds: {
                        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "医疗诊断需求", "Healthcare Status"));
                        auto medTag = [&](bool active, const char* lbl) {
                            if (!active) return;
                            ImGui::SameLine(0.0f, 6.0f * scale);
                            ImGui::TextColored(palette.crisis, "[%s]", lbl);
                        };
                        ImGui::TextColored(u.needs_healthcare ? palette.crisis : palette.healthy,
                                           "%s", u.needs_healthcare
                                                     ? uiText(en, "需要医护", "Needs Healthcare")
                                                     : uiText(en, "健康良好", "Healthy"));
                        medTag(u.needs_diagnosis,  uiText(en, "待诊断",     "Diagnosis"));
                        medTag(u.needs_recovery,   uiText(en, "需救护",     "Recovery"));
                        medTag(u.needs_immobilize, uiText(en, "需固定骨折", "Immobilize"));
                        medTag(u.needs_dressing,   uiText(en, "需包扎",     "Dressing"));
                        medTag(u.needs_suture,     uiText(en, "需缝合",     "Suture"));
                        medTag(u.needs_crutch,     uiText(en, "需拐杖",     "Crutch"));
                        if (!u.medical_summary.empty()) {
                            const std::string med_tr = translateCommaSeparated(u.medical_summary, i18n, eff_mode);
                            ImGui::TextWrapped("%s", med_tr.c_str());
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "身体部位伤情 (%zu)", "Wounds (%zu)"),
                                           u.wounds.size());
                        if (u.wounds.empty()) {
                            ImGui::TextColored(palette.healthy, "%s", uiText(en, "无可见外伤", "No visible wounds"));
                        } else if (ImGui::BeginTable("##M8WoundsTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn(uiText(en, "部位", "Body Part"), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn(uiText(en, "出血", "Bleed"), ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "疼痛", "Pain"), ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "状态", "Status"), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableHeadersRow();
                            for (const auto& w : u.wounds) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                const std::string bp_tr = translateCommaSeparated(w.body_part_summary, i18n, eff_mode);
                                ImGui::TextUnformatted(bp_tr.c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::TextColored(w.bleeding > 0 ? palette.crisis : palette.text_secondary,
                                                   "%d", static_cast<int>(w.bleeding));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%d", static_cast<int>(w.pain));
                                ImGui::TableSetColumnIndex(3);
                                std::string st;
                                if (w.artery_torn) st += uiText(en, "动脉破裂 ", "Artery torn ");
                                if (w.broken)      st += uiText(en, "骨折 ",     "Broken ");
                                if (w.infected)    st += uiText(en, "感染 ",     "Infected ");
                                if (w.sutured)     st += uiText(en, "已缝合 ",   "Sutured ");
                                if (w.splinted)    st += uiText(en, "已夹板 ",   "Splinted ");
                                ImGui::TextUnformatted(st.empty() ? uiText(en, "外伤", "Wound") : st.c_str());
                            }
                            ImGui::EndTable();
                        }
                        break;
                    }
                    case M8UnitTab::Inventory: {
                        if (u.inventory.empty()) {
                            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "未携带任何物品", "Carrying no items"));
                        } else if (ImGui::BeginTable("##M8InvTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn(uiText(en, "物品", "Item"), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn(uiText(en, "携带方式", "Role"), ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "品质", "Quality"), ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "磨损", "Wear"), ImGuiTableColumnFlags_WidthFixed, 64.0f * scale);
                            ImGui::TableHeadersRow();
                            for (const auto& it : u.inventory) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::TextUnformatted(svToStr(i18n.translateTerm(it.display_name, eff_mode)).c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::TextUnformatted(invModeLabel(it.mode_key, en));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::TextUnformatted(qualityLabel(it.quality, en));
                                ImGui::TableSetColumnIndex(3);
                                ImGui::TextColored(it.wear >= 2 ? palette.warning : palette.text_secondary,
                                                   "%s", wearLabel(it.wear, en));
                            }
                            ImGui::EndTable();
                        }
                        break;
                    }
                    case M8UnitTab::RelationsRooms: {
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "亲友与神明信仰 (%zu)", "Relations & Worship (%zu)"),
                                           u.relations.size());
                        for (size_t i = 0; i < u.relations.size(); ++i) {
                            const auto& rel = u.relations[i];
                            ImGui::PushID(static_cast<int>(i) + 1000);
                            ImGui::Text(uiText(en, "[%s] %s (亲密度 %d)", "[%s] %s (Strength %d)"),
                                        relationLabel(rel.relation_key, en),
                                        rel.target_name.c_str(),
                                        static_cast<int>(rel.strength));
                            if (rel.x > -30000) {
                                ImGui::SameLine(0.0f, 6.0f * scale);
                                if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                                    emitFocus(rel.x, rel.y, rel.z, out_commands);
                                }
                            }
                            if (rel.target_unit_id >= 0) {
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                if (ImGui::SmallButton(uiText(en, "检视", "Inspect"))) {
                                    openUnitInspector(rel.target_unit_id);
                                }
                            }
                            ImGui::PopID();
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "名下房间 (%zu)", "Owned Rooms (%zu)"),
                                           u.owned_rooms.size());
                        for (const auto& rm : u.owned_rooms) {
                            ImGui::PushID(rm.building_id + 5000);
                            const std::string rtype = svToStr(i18n.translateTerm(rm.zone_type_key, eff_mode));
                            const std::string rname = svToStr(i18n.translateTerm(rm.display_name, eff_mode));
                            ImGui::Text(uiText(en, "%s [%s · 家具 %d]", "%s [%s · %d furniture]"),
                                        rname.c_str(), rtype.c_str(),
                                        static_cast<int>(rm.furniture_count));
                            ImGui::SameLine(0.0f, 6.0f * scale);
                            if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                                emitFocus(rm.x, rm.y, rm.z, out_commands);
                            }
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton(uiText(en, "设施管理", "Manage"))) {
                                openBuildingInspector(rm.building_id);
                            }
                            ImGui::PopID();
                        }
                        break;
                    }
                    case M8UnitTab::SkillsAttrs: {
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "技能列表 (%zu)", "Skills (%zu)"),
                                           u.skills.size());
                        if (ImGui::BeginTable("##M8SkillTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn(uiText(en, "技能", "Skill"), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn(uiText(en, "等级", "Level"), ImGuiTableColumnFlags_WidthFixed, 56.0f * scale);
                            ImGui::TableSetupColumn(uiText(en, "经验", "XP"), ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
                            ImGui::TableHeadersRow();
                            for (const auto& sk : u.skills) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                const std::string sname = resolveTermText(sk.skill_caption, sk.skill_key, i18n, eff_mode);
                                ImGui::TextUnformatted(sname.c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::Text("Lv.%d", static_cast<int>(sk.rating));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%d", static_cast<int>(sk.experience));
                            }
                            ImGui::EndTable();
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.accent_primary,
                                           uiText(en, "体格与精神属性 (%zu)", "Physical & Mental Attributes (%zu)"),
                                           u.attributes.size());
                        for (bool mental : {false, true}) {
                            ImGui::TextColored(palette.text_secondary, "%s",
                                               mental ? uiText(en, "精神属性", "Mental Attributes")
                                                      : uiText(en, "体格属性", "Physical Attributes"));
                            for (const auto& at : u.attributes) {
                                if (at.is_mental != mental) continue;
                                const std::string aname = svToStr(i18n.translateTerm(at.attr_key, eff_mode));
                                const float frac = (at.max_value > 0)
                                    ? std::clamp(static_cast<float>(at.value) / static_cast<float>(at.max_value), 0.0f, 1.0f)
                                    : 0.5f;
                                char abuf[96];
                                std::snprintf(abuf, sizeof(abuf), "%s: %d / %d",
                                              aname.c_str(), static_cast<int>(at.value), static_cast<int>(at.max_value));
                                ImGui::ProgressBar(frac, ImVec2(-1.0f, 16.0f * scale), abuf);
                            }
                        }
                        break;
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
                                                int32_t* out_open_zone_drawer_id) {
    if (!bld_open_) {
        return false;
    }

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

        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
            dl->PopClipRect();
        }

        const auto bptr = snapshot.building_inspector;
        const bool ready = (bptr != nullptr && bptr->valid && bptr->building_id == inspected_building_id_);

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

        if (!ready) {
            ImGui::Separator();
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "正在读取建筑 #%d 的详细信息…", "Loading details for building #%d..."),
                               static_cast<int>(inspected_building_id_));
        } else {
            const auto& b = *bptr;
            syncBuildingDraft(b);

            const std::string bname = resolveTermText(b.display_name, b.raw_type_name, i18n, eff_mode);
            const char* stage = b.is_constructed
                ? uiText(en, "已完工", "Built")
                : (b.is_actual ? uiText(en, "施工中", "Building") : uiText(en, "计划中", "Planned"));
            ImGui::TextColored(palette.text_primary, "%s [%s · %d×%d]",
                               bname.c_str(), stage, static_cast<int>(b.width), static_cast<int>(b.height));
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (ImGui::SmallButton(uiText(en, "定位##BldFocus", "Focus##BldFocus"))) {
                emitFocus(b.x, b.y, b.z, out_commands);
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            const bool can_toggle_suspend = !b.is_constructed || b.marked_for_removal || !b.jobs.empty() || b.is_suspended;
            ImGui::BeginDisabled(!can_toggle_suspend);
            if (ImGui::SmallButton(b.is_suspended ? uiText(en, "恢复运作", "Resume") : uiText(en, "挂起设施", "Suspend"))) {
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
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (b.marked_for_removal) {
                ImGui::BeginDisabled(true);
                ImGui::SmallButton(uiText(en, "等待拆除中", "Removing..."));
                ImGui::EndDisabled();
            } else {
                ImGui::BeginDisabled(!b.can_deconstruct);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                if (ImGui::SmallButton(uiText(en, "拆除设施", "Deconstruct"))) {
                    UiCommand cmd{};
                    cmd.type = CommandType::DeconstructBuilding;
                    cmd.phase8.building_id = b.building_id;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor();
                ImGui::EndDisabled();
            }

            ImGui::Separator();
            if (ImGui::BeginChild("##M8BldBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
                // 1) 车间 / 熔炉分区
                if (b.is_workshop_or_furnace) {
                    ImGui::TextColored(palette.accent_primary,
                                       uiText(en, "可添加配方目录 (%zu)", "Available Recipes (%zu)"),
                                       b.available_recipes.size());
                    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x));
                    ImGui::InputTextWithHint("##M8RecipeSearch",
                                             uiText(en, "搜索配方(中/英/拼音)...", "Search recipes..."),
                                             recipe_search_.data(), recipe_search_.size());
                    const std::string_view rq(recipe_search_.data());

                    if (ImGui::BeginChild("##M8RecipeList", ImVec2(0.0f, 130.0f * scale), ImGuiChildFlags_Borders)) {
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
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextUnformatted(rname.c_str());
                            ImGui::SameLine();
                            const float add_x = ImGui::GetWindowContentRegionMax().x - 76.0f * scale;
                            if (add_x > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(add_x);
                            if (ImGui::SmallButton(uiText(en, "添加任务", "Add Job"))) {
                                UiCommand cmd{};
                                cmd.type = CommandType::AddWorkshopJob;
                                cmd.phase8.building_id = b.building_id;
                                cmd.phase8.recipe_id = rec.recipe_id;
                                out_commands.push_back(std::move(cmd));
                            }
                            ImGui::PopID();
                            ++shown_recipes;
                        }
                        if (shown_recipes == 0) {
                            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "未找到匹配配方", "No matching recipes"));
                        }
                    }
                    ImGui::EndChild();

                    ImGui::Separator();
                    ImGui::TextColored(palette.accent_primary,
                                       uiText(en, "车间任务队列 (%zu)", "Workshop Queue (%zu)"),
                                       b.jobs.size());
                    if (b.jobs.empty()) {
                        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "当前无排队任务", "No queued jobs"));
                    } else if (ImGui::BeginTable("##M8WsJobs", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                        ImGui::TableSetupColumn(uiText(en, "任务", "Job"), ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn(uiText(en, "工人", "Worker"), ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
                        ImGui::TableSetupColumn(uiText(en, "控制", "Control"), ImGuiTableColumnFlags_WidthFixed, 128.0f * scale);
                        ImGui::TableSetupColumn(uiText(en, "排序与取消", "Order / Cancel"), ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
                        ImGui::TableHeadersRow();
                        for (size_t i = 0; i < b.jobs.size(); ++i) {
                            const auto& job = b.jobs[i];
                            ImGui::PushID(job.job_id);
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            const auto& title = job.title.empty() ? job.raw_job_key : job.title;
                            ImGui::TextUnformatted(resolveTermText(title, title, i18n, eff_mode).c_str());
                            ImGui::TableSetColumnIndex(1);
                            ImGui::TextUnformatted(job.worker_name.empty() ? uiText(en, "待接单", "Unassigned") : job.worker_name.c_str());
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

                    ImGui::Separator();
                    ImGui::TextColored(palette.accent_primary, "%s",
                                       uiText(en, "车间工人与技能门槛", "Workers & Skill Restrictions"));
                    ImGui::SetNextItemWidth(110.0f * scale);
                    if (ImGui::SliderInt(uiText(en, "最低技能等级", "Min Skill"), &ws_draft_min_skill_, 0, 15)) {
                        if (!ws_draft_max_unlimited_ && ws_draft_max_skill_ < ws_draft_min_skill_) {
                            ws_draft_max_skill_ = ws_draft_min_skill_;
                        }
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    if (ImGui::Checkbox(uiText(en, "不限最高技能", "No Max Skill"), &ws_draft_max_unlimited_)) {
                        if (!ws_draft_max_unlimited_) {
                            ws_draft_max_skill_ = std::max(ws_draft_max_skill_, ws_draft_min_skill_);
                        }
                        bld_draft_dirty_ = true;
                    }
                    if (!ws_draft_max_unlimited_) {
                        ImGui::SameLine(0.0f, 8.0f * scale);
                        ImGui::SetNextItemWidth(110.0f * scale);
                        if (ImGui::SliderInt(uiText(en, "最高技能等级", "Max Skill"), &ws_draft_max_skill_, 0, 15)) {
                            if (ws_draft_min_skill_ > ws_draft_max_skill_) {
                                ws_draft_min_skill_ = ws_draft_max_skill_;
                            }
                            bld_draft_dirty_ = true;
                        }
                    }
                    ImGui::SetNextItemWidth(110.0f * scale);
                    if (ImGui::InputInt(uiText(en, "最大通用工单数", "Max General Orders"), &ws_draft_max_orders_, 1, 5)) {
                        ws_draft_max_orders_ = std::clamp(ws_draft_max_orders_, 0, 10);
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    if (ImGui::Checkbox(uiText(en, "拒接通用工单", "Block General Orders"), &ws_draft_block_orders_)) {
                        bld_draft_dirty_ = true;
                    }

                    ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
                    ImGui::InputTextWithHint("##M8WsWorkerSearch",
                                             uiText(en, "筛选允许工人(中/英/拼音)...", "Filter allowed workers..."),
                                             ws_worker_search_.data(), ws_worker_search_.size());
                    const std::string_view wq(ws_worker_search_.data());
                    int widx = 0;
                    for (const auto& c : b.assignable_citizens) {
                        const std::string prof_tr = svToStr(i18n.translateTerm(c.raw_profession, eff_mode));
                        if (!wq.empty() &&
                            !matchesTextOrPinyin(c.display_name, wq) &&
                            !matchesTextOrPinyin(prof_tr, wq)) {
                            continue;
                        }
                        bool allowed = (ws_draft_workers_.find(c.unit_id) != ws_draft_workers_.end());
                        if (widx % 3 != 0) ImGui::SameLine(0.0f, 8.0f * scale);
                        ImGui::PushID(80000 + c.unit_id);
                        char wlbl[128];
                        std::snprintf(wlbl, sizeof(wlbl), "%s (%s)##WsWkr", c.display_name.c_str(), prof_tr.c_str());
                        if (ImGui::Checkbox(wlbl, &allowed)) {
                            if (allowed) ws_draft_workers_.insert(c.unit_id);
                            else ws_draft_workers_.erase(c.unit_id);
                            bld_draft_dirty_ = true;
                        }
                        ImGui::PopID();
                        ++widx;
                    }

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
                }

                // 2) 农田四季轮作与施肥
                if (b.is_farm_plot) {
                    ImGui::Separator();
                    ImGui::TextColored(palette.accent_primary,
                                       uiText(en, "农田四季作物轮作 (肥力: %d / %d)", "Seasonal Crops (Fertilization: %d / %d)"),
                                       static_cast<int>(b.current_fertilization),
                                       static_cast<int>(b.max_fertilization));
                    static constexpr const char* kSeasonsZh[4] = {"春季作物###FarmCrop", "夏季作物###FarmCrop", "秋季作物###FarmCrop", "冬季作物###FarmCrop"};
                    static constexpr const char* kSeasonsEn[4] = {"Spring###FarmCrop", "Summer###FarmCrop", "Autumn###FarmCrop", "Winter###FarmCrop"};
                    for (int s = 0; s < 4; ++s) {
                        std::string preview = uiText(en, "休耕", "Fallow");
                        for (const auto& crop : b.available_crops) {
                            if (crop.plant_id == farm_draft_plants_[static_cast<size_t>(s)]) {
                                const std::string cname = resolveTermText(crop.display_name, crop.raw_name, i18n, eff_mode);
                                preview = cname + uiText(en, " (种子 ", " (Seeds ") + std::to_string(crop.available_seeds) + ")";
                                break;
                            }
                        }
                        ImGui::PushID(s);
                        ImGui::SetNextItemWidth(std::min(280.0f * scale, ImGui::GetContentRegionAvail().x * 0.65f));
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
                        ImGui::PopID();
                    }
                    if (ImGui::Checkbox(uiText(en, "季节性施肥", "Seasonal Fertilization"), &farm_draft_fertilize_)) {
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::SmallButton(uiText(en, "应用农田轮作", "Apply Farm Crops"))) {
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

                // 3) 活动区域 / 房间归属与快捷跳转
                if (b.is_civzone) {
                    ImGui::Separator();
                    ImGui::TextColored(palette.accent_primary, "%s",
                                       uiText(en, "活动区域与房间管理", "Zone & Room Management"));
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
                        ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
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
                            if (shown > 0 && (shown % 3) != 0) ImGui::SameLine(0.0f, 4.0f * scale);
                            char clbl[128];
                            std::snprintf(clbl, sizeof(clbl),
                                          uiText(en, "指派: %s##BldOwn", "Assign: %s##BldOwn"),
                                          c.display_name.c_str());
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
                }

                // 4) 建筑或农田内物品；农田的 PERM 物品是种子，不是建材。
                ImGui::Separator();
                ImGui::TextColored(palette.accent_primary, "%s (%zu)",
                                   b.is_farm_plot
                                       ? uiText(en, "农田内物品", "Farm Plot Items")
                                       : uiText(en, "建筑结构与内置物品", "Building Materials & Contents"),
                                   b.contained_items.size());
                if (b.contained_items.empty()) {
                    ImGui::TextColored(palette.text_secondary, "%s",
                                       b.is_farm_plot
                                           ? uiText(en, "农田内暂无物品", "No items in farm plot")
                                           : uiText(en, "无关联结构材料记录", "No recorded materials or contents"));
                } else {
                    for (const auto& ci : b.contained_items) {
                        ImGui::BulletText("[%s] %s",
                                          b.is_farm_plot
                                              ? uiText(en, "农田物品", "Farm Item")
                                              : (ci.is_architecture
                                                     ? uiText(en, "建筑材料", "Material")
                                                     : uiText(en, "内置物品", "Content")),
                                          svToStr(i18n.translateTerm(ci.display_name, eff_mode)).c_str());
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
                                            ImVec2* out_size) {
    if (!stocks_open_) {
        return false;
    }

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
    if (ImGui::Begin("##ModernUiStocksKitchen", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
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
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s",
                           uiText(en, "全局库存与厨房石材中心", "Stocks, Kitchen & Stone"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        auto tabBtn = [&](const char* label, M8StocksTab tab) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (filterChip(label, label, stocks_tab_ == tab, palette, scale)) {
                stocks_tab_ = tab;
            }
        };
        tabBtn(uiText(en, "全局库存", "Stocks"), M8StocksTab::Stocks);
        tabBtn(uiText(en, "厨房与酿造", "Kitchen"), M8StocksTab::Kitchen);
        tabBtn(uiText(en, "经济石材", "Stone"), M8StocksTab::EconomicStones);

        if (snapshot.stocks_kitchen != nullptr) {
            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "库存总件数: %d · 分组 %zu", "Total Items: %d · Groups %zu"),
                               static_cast<int>(snapshot.stocks_kitchen->total_stock_items),
                               snapshot.stocks_kitchen->stock_groups.size());
        }

        ImGui::SameLine();
        const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
        if (close_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::SmallButton("×##CloseM8Stocks")) {
            stocks_open_ = false;
        }

        ImGui::Separator();

        if (snapshot.stocks_kitchen == nullptr) {
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en, "正在采集全局库存、厨房与经济石材快照…",
                                          "Loading stocks, kitchen & stone snapshot..."));
        } else {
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
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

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

    // 类别筛选胶囊
    for (size_t i = 0; i < std::size(kStockCatFilters); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 3.0f * scale);
        const bool active = (stock_cat_filter_ == kStockCatFilters[i].key);
        int pushed = 0;
        pushPillColor(active, palette, pushed);
        char clbl[48];
        std::snprintf(clbl, sizeof(clbl), "%s##StCat%zu",
                      uiText(en, kStockCatFilters[i].label, kStockCatFilters[i].en_label), i);
        if (ImGui::SmallButton(clbl)) {
            stock_cat_filter_ = kStockCatFilters[i].key;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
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
    if (ImGui::BeginTable("##M8StocksTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "物品译名", "Item"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "类别", "Category"), ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "总数量", "Total"), ImGuiTableColumnFlags_WidthFixed, 66.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "件数", "Stacks"), ImGuiTableColumnFlags_WidthFixed, 54.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "标记状态", "Flags"), ImGuiTableColumnFlags_WidthFixed, 132.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "批量操作", "Batch Actions"), ImGuiTableColumnFlags_WidthFixed, 290.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stocks_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& g = *filtered_stocks_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(g.display_name, g.raw_name, i18n, eff_mode).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(stockCategoryLabel(g.category_key, en));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(g.stack_total));
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%d", static_cast<int>(g.item_count));
                ImGui::TableSetColumnIndex(4);
                ImGui::Text(uiText(en, "禁%d 倾%d 熔%d", "F:%d D:%d M:%d"),
                            static_cast<int>(g.forbidden_count),
                            static_cast<int>(g.dump_count),
                            static_cast<int>(g.melt_count));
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

                if (ImGui::SmallButton(uiText(en, "定位", "Focus"))) {
                    emitFocus(g.sample_x, g.sample_y, g.sample_z, out_commands);
                }
                ImGui::SameLine(0.0f, 3.0f * scale);
                if (ImGui::SmallButton(uiText(en, "禁用", "Forbid"))) emitBatch(StockBatchAction::Forbid);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton(uiText(en, "解禁", "Reclaim"))) emitBatch(StockBatchAction::Reclaim);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton(uiText(en, "倾倒", "Dump"))) emitBatch(StockBatchAction::Dump);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton(uiText(en, "取消倾倒", "Undump"))) emitBatch(StockBatchAction::Undump);
                if (g.can_melt || g.melt_count > 0) {
                    ImGui::SameLine(0.0f, 2.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "熔炼", "Melt"))) emitBatch(StockBatchAction::Melt);
                    ImGui::SameLine(0.0f, 2.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "取消熔炼", "Unmelt"))) emitBatch(StockBatchAction::Unmelt);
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
    (void)palette;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8KitchenSearch",
                             uiText(en, "搜索食材/作物(中/英/拼音)...", "Search ingredients / crops..."),
                             kitchen_search_.data(), kitchen_search_.size());
    const std::string_view q(kitchen_search_.data());

    filtered_kitchen_.clear();
    filtered_kitchen_.reserve(sk.kitchen_items.size());
    for (const auto& k : sk.kitchen_items) {
        const std::string disp = resolveTermText(k.display_name, k.raw_name, i18n, eff_mode);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(k.display_name, q) &&
            !matchesTextOrPinyin(k.raw_name, q)) {
            continue;
        }
        filtered_kitchen_.push_back(&k);
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##M8KitchenTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "食材译名", "Ingredient"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "库存数", "Stock"), ImGuiTableColumnFlags_WidthFixed, 70.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "种子数", "Seeds"), ImGuiTableColumnFlags_WidthFixed, 70.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许烹饪", "Cook"), ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许种子烹饪", "Cook Seeds"), ImGuiTableColumnFlags_WidthFixed, 114.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "允许酿酒", "Brew"), ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_kitchen_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& k = *filtered_kitchen_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(k.display_name, k.raw_name, i18n, eff_mode).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%d", static_cast<int>(k.available_amount));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(k.seed_amount));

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

                ImGui::TableSetColumnIndex(3);
                ImGui::BeginDisabled(!k.can_cook);
                bool allow_cook = k.allow_cook;
                if (ImGui::Checkbox("##AllowCook", &allow_cook)) {
                    emitKitchen(false, false, allow_cook);
                }
                ImGui::EndDisabled();

                ImGui::TableSetColumnIndex(4);
                ImGui::BeginDisabled(!k.can_seed_cook);
                bool allow_seed = k.allow_seed_cook;
                if (ImGui::Checkbox("##AllowSeedCook", &allow_seed)) {
                    emitKitchen(false, true, allow_seed);
                }
                ImGui::EndDisabled();

                ImGui::TableSetColumnIndex(5);
                ImGui::BeginDisabled(!k.can_brew);
                bool allow_brew = k.allow_brew;
                if (ImGui::Checkbox("##AllowBrew", &allow_brew)) {
                    emitKitchen(true, false, allow_brew);
                }
                ImGui::EndDisabled();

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
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8StoneSearch",
                             uiText(en, "搜索石材/矿石(中/英/拼音)...", "Search stone / ore..."),
                             stone_search_.data(), stone_search_.size());
    const std::string_view q(stone_search_.data());

    filtered_stones_.clear();
    filtered_stones_.reserve(sk.economic_stones.size());
    for (const auto& st : sk.economic_stones) {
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

    ImGui::Spacing();
    if (ImGui::BeginTable("##M8StonesTable", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(uiText(en, "石材译名", "Stone"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(uiText(en, "属性标签", "Tags"), ImGuiTableColumnFlags_WidthFixed, 130.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "原石库存", "Boulders"), ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
        ImGui::TableSetupColumn(uiText(en, "保护为经济石材", "Economic Stone"), ImGuiTableColumnFlags_WidthFixed, 136.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stones_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& st = *filtered_stones_[static_cast<size_t>(row)];
                ImGui::PushID(st.mat_index);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(st.display_name, st.raw_name, i18n, eff_mode).c_str());
                ImGui::TableSetColumnIndex(1);
                if (st.is_flux && st.is_metal_ore) {
                    ImGui::TextColored(palette.warning, "%s", uiText(en, "助熔剂 · 金属矿石", "Flux · Metal Ore"));
                } else if (st.is_flux) {
                    ImGui::TextColored(palette.info, "%s", uiText(en, "助熔剂", "Flux"));
                } else if (st.is_metal_ore) {
                    ImGui::TextColored(palette.warning, "%s", uiText(en, "金属矿石", "Metal Ore"));
                } else {
                    ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "经济石材", "Economic Stone"));
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(st.available_boulders));
                ImGui::TableSetColumnIndex(3);
                bool restricted = st.restricted_as_economic;
                if (ImGui::Checkbox(uiText(en, "保护##EconChk", "Protect##EconChk"), &restricted)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetEconomicStone;
                    cmd.phase8.mat_index = st.mat_index;
                    cmd.phase8.enable_flag = restricted;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

} // namespace modern_ui
