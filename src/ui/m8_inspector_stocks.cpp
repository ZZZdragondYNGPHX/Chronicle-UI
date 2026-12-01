#include "m8_inspector_stocks.h"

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
        ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
        pushed = 2;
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

const char* sexLabel(int8_t sex) noexcept {
    if (sex == 0) return "雌";
    if (sex == 1) return "雄";
    return "无";
}

const char* invModeLabel(std::string_view key) noexcept {
    if (key == "Worn")     return "穿戴";
    if (key == "Weapon")   return "武器";
    if (key == "Hauled")   return "搬运";
    if (key == "Strapped") return "背负";
    if (key == "StuckIn")  return "刺入";
    return "携带";
}

const char* qualityLabel(int32_t q) noexcept {
    static constexpr const char* kLabels[7] = {
        "普通", "精良", "上乘", "卓越", "杰出", "大师", "神器"
    };
    return kLabels[std::clamp(q, 0, 6)];
}

const char* wearLabel(int32_t wear) noexcept {
    switch (wear) {
        case 0: return "完好";
        case 1: return "轻微磨损";
        case 2: return "破旧";
        default: return "残破";
    }
}

const char* relationLabel(std::string_view key) noexcept {
    if (key == "Spouse")   return "配偶";
    if (key == "Mother")   return "母亲";
    if (key == "Father")   return "父亲";
    if (key == "Child")    return "子女";
    if (key == "Lover")    return "爱人";
    if (key == "Deity")    return "信仰神明";
    if (key == "Friend")   return "挚友";
    if (key == "Grudge")   return "宿怨";
    if (key == "PetOwner") return "宠物主人";
    return "关系";
}

struct StockCategoryFilterDef {
    const char* key;
    const char* label;
};

constexpr StockCategoryFilterDef kStockCatFilters[] = {
    {"",          "全部"},
    {"BAR",       "金属锭"},
    {"BOULDER",   "原石"},
    {"BLOCKS",    "砖块"},
    {"WOOD",      "原木"},
    {"FOOD",      "食物"},
    {"DRINK",     "酒水"},
    {"SEEDS",     "种子"},
    {"PLANT",     "植物"},
    {"WEAPON",    "武器"},
    {"ARMOR",     "护甲"},
    {"FURNITURE", "家具"},
    {"CRAFTS",    "工艺"},
    {"OTHER",     "其他"},
};

const char* stockCategoryZh(std::string_view key) noexcept {
    for (const auto& def : kStockCatFilters) {
        if (def.key[0] != '\0' && key == def.key) {
            return def.label;
        }
    }
    return "其他";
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

    const float pad = 10.0f * scale;
    const float avail_w = std::max(300.0f, display_size.x - pad * 2.0f);
    const float avail_h = std::max(200.0f, display_size.y - top_bar_h - bottom_reserve - pad * 2.0f);
    const float win_w = std::min(640.0f * scale, avail_w);
    const float win_h = std::min(540.0f * scale, avail_h);

    const float pos_x = std::max(pad, display_size.x - win_w - pad);
    const float pos_y = top_bar_h + pad;

    ImGui::SetNextWindowPos(ImVec2(pos_x, pos_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiUnitInspector", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        const auto uptr = snapshot.unit_inspector;
        const bool ready = (uptr != nullptr && uptr->valid && uptr->unit_id == inspected_unit_id_);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "单位深度档案");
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
            ImGui::TextColored(palette.text_secondary, "正在读取单位 #%d 的详细档案…", static_cast<int>(inspected_unit_id_));
        } else {
            const auto& u = *uptr;
            syncUnitDraft(u);

            const std::string race_zh = svToStr(i18n.translateTerm(u.race_name, config.glossary_mode));
            const std::string prof_zh = svToStr(i18n.translateTerm(u.raw_profession, config.glossary_mode));
            const std::string job_zh = svToStr(i18n.translateTerm(
                u.current_job.empty() ? std::string_view("No Job") : std::string_view(u.current_job),
                config.glossary_mode));

            ImGui::TextColored(palette.text_primary, "%s%s%s  (%s · %s · %d岁)",
                               u.display_name.c_str(),
                               u.nickname.empty() ? "" : " 「",
                               u.nickname.empty() ? "" : (u.nickname + "」").c_str(),
                               race_zh.c_str(),
                               sexLabel(u.sex),
                               static_cast<int>(u.age_years));
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (ImGui::SmallButton("定位##UnitFocus")) {
                emitFocus(u.x, u.y, u.z, out_commands);
            }
            ImGui::TextColored(palette.text_secondary, "职业: %s · 当前工作: %s", prof_zh.c_str(), job_zh.c_str());

            // 昵称编辑 + 驱逐 + 动物屠宰/阉割
            ImGui::SetNextItemWidth(std::min(160.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
            if (ImGui::InputTextWithHint("##M8UnitNickname", "输入昵称...", unit_nick_buf_.data(), unit_nick_buf_.size())) {
                unit_draft_dirty_ = true;
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (ImGui::SmallButton("保存昵称")) {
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
            if (ImGui::SmallButton("驱逐离境")) {
                UiCommand cmd{};
                cmd.type = CommandType::ExpelUnit;
                cmd.phase8.unit_id = u.unit_id;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !u.can_expel) {
                ImGui::SetTooltip("%s", u.cannot_expel_reason.empty() ? "当前单位无法驱逐" : u.cannot_expel_reason.c_str());
            }

            if (u.is_animal) {
                ImGui::SameLine(0.0f, 6.0f * scale);
                const bool disable_slaughter = u.is_pet || !u.can_slaughter;
                ImGui::BeginDisabled(disable_slaughter);
                if (ImGui::SmallButton(u.marked_for_slaughter ? "取消屠宰" : "标记屠宰")) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetAnimalSlaughter;
                    cmd.phase8.unit_id = u.unit_id;
                    cmd.phase8.enable_flag = !u.marked_for_slaughter;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && disable_slaughter) {
                    ImGui::SetTooltip("%s", u.is_pet ? "宠物不可屠宰" : "当前动物无法标记屠宰");
                }

                ImGui::SameLine(0.0f, 6.0f * scale);
                if (u.is_gelded) {
                    ImGui::BeginDisabled(true);
                    ImGui::SmallButton("已阉割");
                    ImGui::EndDisabled();
                } else {
                    ImGui::BeginDisabled(!u.is_geldable);
                    if (ImGui::SmallButton(u.marked_for_gelding ? "取消阉割" : "标记阉割")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::SetAnimalGelding;
                        cmd.phase8.unit_id = u.unit_id;
                        cmd.phase8.enable_flag = !u.marked_for_gelding;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !u.is_geldable) {
                        ImGui::SetTooltip("该动物不可阉割");
                    }
                }
            }

            ImGui::Separator();
            // 5 个内部分页
            static constexpr std::pair<M8UnitTab, const char*> kUnitTabs[] = {
                {M8UnitTab::EmotionsNeeds,  "情绪与需求"},
                {M8UnitTab::HealthWounds,   "伤情与医疗"},
                {M8UnitTab::Inventory,      "随身物品"},
                {M8UnitTab::RelationsRooms, "亲友信仰与房间"},
                {M8UnitTab::SkillsAttrs,    "技能与属性"},
            };
            for (size_t i = 0; i < std::size(kUnitTabs); ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                int pushed = 0;
                pushPillColor(unit_tab_ == kUnitTabs[i].first, palette, pushed);
                if (ImGui::SmallButton(kUnitTabs[i].second)) {
                    unit_tab_ = kUnitTabs[i].first;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }

            ImGui::Spacing();
            if (ImGui::BeginChild("##M8UnitTabBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
                switch (unit_tab_) {
                    case M8UnitTab::EmotionsNeeds: {
                        const float gauge_w = std::max(140.0f * scale, ImGui::GetContentRegionAvail().x - 16.0f * scale);
                        ImGui::TextColored(palette.border_gold, "压力: %d · 长期压力: %d · 专注度: %d / %d",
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
                        ImGui::TextColored(palette.border_gold, "近期情绪思绪 (%zu)", u.emotions.size());
                        for (const auto& em : u.emotions) {
                            const std::string emo_zh = svToStr(i18n.translateTerm(em.emotion_key, config.glossary_mode));
                            const std::string th_zh = svToStr(i18n.translateTerm(em.thought_caption, config.glossary_mode));
                            ImGui::BulletText("[%s] %s (强度 %d · 第 %d 年)",
                                              emo_zh.c_str(), th_zh.c_str(),
                                              static_cast<int>(em.strength), static_cast<int>(em.year));
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.border_gold, "未满足需求 (%zu)", u.unmet_needs.size());
                        for (const auto& nd : u.unmet_needs) {
                            const std::string nd_zh = svToStr(i18n.translateTerm(nd.need_key, config.glossary_mode));
                            ImGui::TextColored(nd.focus_level < 0 ? palette.warning : palette.text_primary,
                                               "• %s%s%s (专注 %d / 需求 %d)",
                                               nd_zh.c_str(),
                                               nd.deity_name.empty() ? "" : " · ",
                                               nd.deity_name.c_str(),
                                               static_cast<int>(nd.focus_level),
                                               static_cast<int>(nd.need_level));
                        }

                        if (!u.personality_facets.empty() || !u.preferences.empty()) {
                            ImGui::Separator();
                            ImGui::TextColored(palette.border_gold, "性格与偏好");
                            for (const auto& pf : u.personality_facets) {
                                ImGui::BulletText("%s", svToStr(i18n.translateTerm(pf, config.glossary_mode)).c_str());
                            }
                            for (const auto& pref : u.preferences) {
                                ImGui::BulletText("偏好: %s", svToStr(i18n.translateTerm(pref, config.glossary_mode)).c_str());
                            }
                        }
                        break;
                    }
                    case M8UnitTab::HealthWounds: {
                        ImGui::TextColored(palette.border_gold, "医疗诊断需求");
                        auto medTag = [&](bool active, const char* lbl) {
                            if (!active) return;
                            ImGui::SameLine(0.0f, 6.0f * scale);
                            ImGui::TextColored(palette.crisis, "[%s]", lbl);
                        };
                        ImGui::TextColored(u.needs_healthcare ? palette.crisis : palette.healthy,
                                           "%s", u.needs_healthcare ? "需要医护" : "健康良好");
                        medTag(u.needs_diagnosis,  "待诊断");
                        medTag(u.needs_recovery,   "需救护");
                        medTag(u.needs_immobilize, "需固定骨折");
                        medTag(u.needs_dressing,   "需包扎");
                        medTag(u.needs_suture,     "需缝合");
                        medTag(u.needs_crutch,     "需拐杖");
                        if (!u.medical_summary.empty()) {
                            ImGui::TextWrapped("%s", u.medical_summary.c_str());
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.border_gold, "身体部位伤情 (%zu)", u.wounds.size());
                        if (u.wounds.empty()) {
                            ImGui::TextColored(palette.healthy, "无可见外伤");
                        } else if (ImGui::BeginTable("##M8WoundsTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn("部位", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("出血", ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn("疼痛", ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn("状态", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableHeadersRow();
                            for (const auto& w : u.wounds) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::TextUnformatted(w.body_part_summary.c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::TextColored(w.bleeding > 0 ? palette.crisis : palette.text_secondary,
                                                   "%d", static_cast<int>(w.bleeding));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%d", static_cast<int>(w.pain));
                                ImGui::TableSetColumnIndex(3);
                                std::string st;
                                if (w.artery_torn) st += "动脉破裂 ";
                                if (w.broken)      st += "骨折 ";
                                if (w.infected)    st += "感染 ";
                                if (w.sutured)     st += "已缝合 ";
                                if (w.splinted)    st += "已夹板 ";
                                ImGui::TextUnformatted(st.empty() ? "外伤" : st.c_str());
                            }
                            ImGui::EndTable();
                        }
                        break;
                    }
                    case M8UnitTab::Inventory: {
                        if (u.inventory.empty()) {
                            ImGui::TextColored(palette.text_secondary, "未携带任何物品");
                        } else if (ImGui::BeginTable("##M8InvTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn("物品", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("携带方式", ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
                            ImGui::TableSetupColumn("品质", ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
                            ImGui::TableSetupColumn("磨损", ImGuiTableColumnFlags_WidthFixed, 64.0f * scale);
                            ImGui::TableHeadersRow();
                            for (const auto& it : u.inventory) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::TextUnformatted(svToStr(i18n.translateTerm(it.display_name, config.glossary_mode)).c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::TextUnformatted(invModeLabel(it.mode_key));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::TextUnformatted(qualityLabel(it.quality));
                                ImGui::TableSetColumnIndex(3);
                                ImGui::TextColored(it.wear >= 2 ? palette.warning : palette.text_secondary,
                                                   "%s", wearLabel(it.wear));
                            }
                            ImGui::EndTable();
                        }
                        break;
                    }
                    case M8UnitTab::RelationsRooms: {
                        ImGui::TextColored(palette.border_gold, "亲友与神明信仰 (%zu)", u.relations.size());
                        for (size_t i = 0; i < u.relations.size(); ++i) {
                            const auto& rel = u.relations[i];
                            ImGui::PushID(static_cast<int>(i) + 1000);
                            ImGui::Text("[%s] %s (亲密度 %d)",
                                        relationLabel(rel.relation_key),
                                        rel.target_name.c_str(),
                                        static_cast<int>(rel.strength));
                            if (rel.x > -30000) {
                                ImGui::SameLine(0.0f, 6.0f * scale);
                                if (ImGui::SmallButton("定位")) {
                                    emitFocus(rel.x, rel.y, rel.z, out_commands);
                                }
                            }
                            if (rel.target_unit_id >= 0) {
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                if (ImGui::SmallButton("检视")) {
                                    openUnitInspector(rel.target_unit_id);
                                }
                            }
                            ImGui::PopID();
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.border_gold, "名下房间 (%zu)", u.owned_rooms.size());
                        for (const auto& rm : u.owned_rooms) {
                            ImGui::PushID(rm.building_id + 5000);
                            const std::string rtype = svToStr(i18n.translateTerm(rm.zone_type_key, config.glossary_mode));
                            ImGui::Text("%s [%s · 家具 %d]", rm.display_name.c_str(), rtype.c_str(),
                                        static_cast<int>(rm.furniture_count));
                            ImGui::SameLine(0.0f, 6.0f * scale);
                            if (ImGui::SmallButton("定位")) {
                                emitFocus(rm.x, rm.y, rm.z, out_commands);
                            }
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton("设施管理")) {
                                openBuildingInspector(rm.building_id);
                            }
                            ImGui::PopID();
                        }
                        break;
                    }
                    case M8UnitTab::SkillsAttrs: {
                        ImGui::TextColored(palette.border_gold, "技能列表 (%zu)", u.skills.size());
                        if (ImGui::BeginTable("##M8SkillTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn("技能", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("等级", ImGuiTableColumnFlags_WidthFixed, 56.0f * scale);
                            ImGui::TableSetupColumn("经验", ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
                            ImGui::TableHeadersRow();
                            for (const auto& sk : u.skills) {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                const std::string sname = resolveTermText(sk.skill_caption, sk.skill_key, i18n, config.glossary_mode);
                                ImGui::TextUnformatted(sname.c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::Text("Lv.%d", static_cast<int>(sk.rating));
                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%d", static_cast<int>(sk.experience));
                            }
                            ImGui::EndTable();
                        }

                        ImGui::Separator();
                        ImGui::TextColored(palette.border_gold, "体格与精神属性 (%zu)", u.attributes.size());
                        for (bool mental : {false, true}) {
                            ImGui::TextColored(palette.text_secondary, "%s", mental ? "精神属性" : "体格属性");
                            for (const auto& at : u.attributes) {
                                if (at.is_mental != mental) continue;
                                const std::string aname = svToStr(i18n.translateTerm(at.attr_key, config.glossary_mode));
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

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiBuildingInspector", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        const auto bptr = snapshot.building_inspector;
        const bool ready = (bptr != nullptr && bptr->valid && bptr->building_id == inspected_building_id_);

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "建筑与设施管理");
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
            ImGui::TextColored(palette.text_secondary, "正在读取建筑 #%d 的详细信息…", static_cast<int>(inspected_building_id_));
        } else {
            const auto& b = *bptr;
            syncBuildingDraft(b);

            const std::string bname = resolveTermText(b.display_name, b.raw_type_name, i18n, config.glossary_mode);
            const char* stage = b.is_constructed ? "已完工" : (b.is_actual ? "施工中" : "计划中");
            ImGui::TextColored(palette.text_primary, "%s [%s · %d×%d]",
                               bname.c_str(), stage, static_cast<int>(b.width), static_cast<int>(b.height));
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (ImGui::SmallButton("定位##BldFocus")) {
                emitFocus(b.x, b.y, b.z, out_commands);
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            const bool can_toggle_suspend = !b.is_constructed || b.marked_for_removal || !b.jobs.empty() || b.is_suspended;
            ImGui::BeginDisabled(!can_toggle_suspend);
            if (ImGui::SmallButton(b.is_suspended ? "恢复运作" : "挂起设施")) {
                UiCommand cmd{};
                cmd.type = CommandType::SetBuildingSuspended;
                cmd.phase8.building_id = b.building_id;
                cmd.phase8.enable_flag = !b.is_suspended;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::EndDisabled();
            if (!can_toggle_suspend && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("当前无排队任务");
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (b.marked_for_removal) {
                ImGui::BeginDisabled(true);
                ImGui::SmallButton("等待拆除中");
                ImGui::EndDisabled();
            } else {
                ImGui::BeginDisabled(!b.can_deconstruct);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                if (ImGui::SmallButton("拆除设施")) {
                    UiCommand cmd{};
                    cmd.type = CommandType::DeconstructBuilding;
                    cmd.phase8.building_id = b.building_id;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor();
                ImGui::EndDisabled();
            }

            ImGui::Separator();
            if (ImGui::BeginChild("##M8BldBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
                // 1) 车间 / 熔炉分区
                if (b.is_workshop_or_furnace) {
                    ImGui::TextColored(palette.border_gold, "车间任务队列 (%zu)", b.jobs.size());
                    if (b.jobs.empty()) {
                        ImGui::TextColored(palette.text_secondary, "当前无排队任务");
                    } else if (ImGui::BeginTable("##M8WsJobs", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                        ImGui::TableSetupColumn("任务", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("工人", ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
                        ImGui::TableSetupColumn("控制", ImGuiTableColumnFlags_WidthFixed, 128.0f * scale);
                        ImGui::TableSetupColumn("排序与取消", ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
                        ImGui::TableHeadersRow();
                        for (size_t i = 0; i < b.jobs.size(); ++i) {
                            const auto& job = b.jobs[i];
                            ImGui::PushID(job.job_id);
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            ImGui::TextUnformatted(resolveTermText(job.title, job.raw_job_key, i18n, config.glossary_mode).c_str());
                            ImGui::TableSetColumnIndex(1);
                            ImGui::TextUnformatted(job.worker_name.empty() ? "待接单" : job.worker_name.c_str());
                            ImGui::TableSetColumnIndex(2);
                            bool rep = job.repeat;
                            if (ImGui::Checkbox("循环", &rep)) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetWorkshopJobRepeat;
                                cmd.phase8.building_id = b.building_id;
                                cmd.phase8.job_id = job.job_id;
                                cmd.phase8.enable_flag = rep;
                                out_commands.push_back(std::move(cmd));
                            }
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            bool susp = job.suspended;
                            if (ImGui::Checkbox("挂起", &susp)) {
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
                            if (ImGui::SmallButton("取消")) {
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
                    ImGui::TextColored(palette.border_gold, "可添加配方目录 (%zu)", b.available_recipes.size());
                    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x));
                    ImGui::InputTextWithHint("##M8RecipeSearch", "搜索配方(中/英/拼音)...", recipe_search_.data(), recipe_search_.size());
                    const std::string_view rq(recipe_search_.data());

                    if (ImGui::BeginChild("##M8RecipeList", ImVec2(0.0f, 130.0f * scale), ImGuiChildFlags_Borders)) {
                        int shown_recipes = 0;
                        for (const auto& rec : b.available_recipes) {
                            const std::string rname = resolveTermText(rec.display_name, rec.raw_name, i18n, config.glossary_mode);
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
                            if (ImGui::SmallButton("添加任务")) {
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
                            ImGui::TextColored(palette.text_secondary, "未找到匹配配方");
                        }
                    }
                    ImGui::EndChild();

                    ImGui::Separator();
                    ImGui::TextColored(palette.border_gold, "车间工人与技能门槛");
                    ImGui::SetNextItemWidth(110.0f * scale);
                    if (ImGui::SliderInt("最低技能等级", &ws_draft_min_skill_, 0, 15)) {
                        if (!ws_draft_max_unlimited_ && ws_draft_max_skill_ < ws_draft_min_skill_) {
                            ws_draft_max_skill_ = ws_draft_min_skill_;
                        }
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    if (ImGui::Checkbox("不限最高技能", &ws_draft_max_unlimited_)) {
                        if (!ws_draft_max_unlimited_) {
                            ws_draft_max_skill_ = std::max(ws_draft_max_skill_, ws_draft_min_skill_);
                        }
                        bld_draft_dirty_ = true;
                    }
                    if (!ws_draft_max_unlimited_) {
                        ImGui::SameLine(0.0f, 8.0f * scale);
                        ImGui::SetNextItemWidth(110.0f * scale);
                        if (ImGui::SliderInt("最高技能等级", &ws_draft_max_skill_, 0, 15)) {
                            if (ws_draft_min_skill_ > ws_draft_max_skill_) {
                                ws_draft_min_skill_ = ws_draft_max_skill_;
                            }
                            bld_draft_dirty_ = true;
                        }
                    }
                    ImGui::SetNextItemWidth(110.0f * scale);
                    if (ImGui::InputInt("最大通用工单数", &ws_draft_max_orders_, 1, 5)) {
                        ws_draft_max_orders_ = std::clamp(ws_draft_max_orders_, 0, 10);
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    if (ImGui::Checkbox("拒接通用工单", &ws_draft_block_orders_)) {
                        bld_draft_dirty_ = true;
                    }

                    ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
                    ImGui::InputTextWithHint("##M8WsWorkerSearch", "筛选允许工人(中/英/拼音)...", ws_worker_search_.data(), ws_worker_search_.size());
                    const std::string_view wq(ws_worker_search_.data());
                    int widx = 0;
                    for (const auto& c : b.assignable_citizens) {
                        const std::string prof_zh = svToStr(i18n.translateTerm(c.raw_profession, config.glossary_mode));
                        if (!wq.empty() &&
                            !matchesTextOrPinyin(c.display_name, wq) &&
                            !matchesTextOrPinyin(prof_zh, wq)) {
                            continue;
                        }
                        bool allowed = (ws_draft_workers_.find(c.unit_id) != ws_draft_workers_.end());
                        if (widx % 3 != 0) ImGui::SameLine(0.0f, 8.0f * scale);
                        ImGui::PushID(80000 + c.unit_id);
                        char wlbl[128];
                        std::snprintf(wlbl, sizeof(wlbl), "%s (%s)##WsWkr", c.display_name.c_str(), prof_zh.c_str());
                        if (ImGui::Checkbox(wlbl, &allowed)) {
                            if (allowed) ws_draft_workers_.insert(c.unit_id);
                            else ws_draft_workers_.erase(c.unit_id);
                            bld_draft_dirty_ = true;
                        }
                        ImGui::PopID();
                        ++widx;
                    }

                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::SmallButton("保存车间配置")) {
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
                    ImGui::TextColored(palette.border_gold, "农田四季作物轮作 (肥力: %d / %d)",
                                       static_cast<int>(b.current_fertilization),
                                       static_cast<int>(b.max_fertilization));
                    static constexpr const char* kSeasons[4] = {"春季作物", "夏季作物", "秋季作物", "冬季作物"};
                    for (int s = 0; s < 4; ++s) {
                        std::string preview = "休耕";
                        for (const auto& crop : b.available_crops) {
                            if (crop.plant_id == farm_draft_plants_[static_cast<size_t>(s)]) {
                                const std::string cname = resolveTermText(crop.display_name, crop.raw_name, i18n, config.glossary_mode);
                                preview = cname + " (种子 " + std::to_string(crop.available_seeds) + ")";
                                break;
                            }
                        }
                        ImGui::PushID(s);
                        ImGui::SetNextItemWidth(std::min(280.0f * scale, ImGui::GetContentRegionAvail().x * 0.65f));
                        if (ImGui::BeginCombo(kSeasons[s], preview.c_str())) {
                            if (ImGui::Selectable("休耕", farm_draft_plants_[static_cast<size_t>(s)] == -1)) {
                                farm_draft_plants_[static_cast<size_t>(s)] = -1;
                                bld_draft_dirty_ = true;
                            }
                            for (const auto& crop : b.available_crops) {
                                if (!crop.season_allowed[static_cast<size_t>(s)]) continue;
                                const std::string cname = resolveTermText(crop.display_name, crop.raw_name, i18n, config.glossary_mode);
                                char item_lbl[160];
                                std::snprintf(item_lbl, sizeof(item_lbl), "%s (种子 %d)##Crop%d",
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
                    if (ImGui::Checkbox("季节性施肥", &farm_draft_fertilize_)) {
                        bld_draft_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::SmallButton("应用农田轮作")) {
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
                    ImGui::TextColored(palette.border_gold, "活动区域与房间管理");
                    if (ImGui::SmallButton("在区域抽屉编辑")) {
                        if (out_open_zone_drawer_id != nullptr) {
                            *out_open_zone_drawer_id = b.building_id;
                        }
                    }
                    if (b.accepts_owner) {
                        ImGui::Text("当前归属: %s",
                                    b.owner_unit_id >= 0 && !b.owner_name.empty() ? b.owner_name.c_str() : "未指派");
                        if (b.owner_unit_id >= 0) {
                            ImGui::SameLine(0.0f, 8.0f * scale);
                            if (ImGui::SmallButton("解除归属##BldUnown")) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetRoomOwner;
                                cmd.phase8.building_id = b.building_id;
                                cmd.phase8.unit_id = -1;
                                out_commands.push_back(std::move(cmd));
                            }
                        }
                        ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x));
                        ImGui::InputTextWithHint("##M8RoomOwnerSearch", "搜索市民指派归属...", room_owner_search_.data(), room_owner_search_.size());
                        const std::string_view roq(room_owner_search_.data());
                        int shown = 0;
                        for (const auto& c : b.assignable_citizens) {
                            const std::string prof_zh = svToStr(i18n.translateTerm(c.raw_profession, config.glossary_mode));
                            if (!roq.empty() && !matchesTextOrPinyin(c.display_name, roq) && !matchesTextOrPinyin(prof_zh, roq)) {
                                continue;
                            }
                            ImGui::PushID(90000 + c.unit_id);
                            if (shown > 0 && (shown % 3) != 0) ImGui::SameLine(0.0f, 4.0f * scale);
                            char clbl[128];
                            std::snprintf(clbl, sizeof(clbl), "指派: %s##BldOwn", c.display_name.c_str());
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

                // 4) 底部建筑结构材料列表
                ImGui::Separator();
                ImGui::TextColored(palette.border_gold, "建筑结构与内置物品 (%zu)", b.contained_items.size());
                if (b.contained_items.empty()) {
                    ImGui::TextColored(palette.text_secondary, "无关联结构材料记录");
                } else {
                    for (const auto& ci : b.contained_items) {
                        ImGui::BulletText("[%s] %s",
                                          ci.is_architecture ? "建筑材料" : "内置物品",
                                          svToStr(i18n.translateTerm(ci.display_name, config.glossary_mode)).c_str());
                    }
                }
            }
            ImGui::EndChild();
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

    const float pad_x = 12.0f * scale;
    const float pad_y = 6.0f * scale;
    const float win_x = pad_x;
    const float win_y = top_bar_h + pad_y;
    const float win_w = std::max(360.0f, display_size.x - pad_x * 2.0f);
    const float win_h = std::max(220.0f, display_size.y - win_y - std::max(0.0f, bottom_reserve));

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiStocksKitchen", nullptr, kM8WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "全局库存与厨房石材中心");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        auto tabBtn = [&](const char* label, M8StocksTab tab) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            int pushed = 0;
            pushPillColor(stocks_tab_ == tab, palette, pushed);
            if (ImGui::Button(label)) {
                stocks_tab_ = tab;
            }
            if (pushed > 0) ImGui::PopStyleColor(pushed);
        };
        tabBtn("全局库存", M8StocksTab::Stocks);
        tabBtn("厨房与酿造", M8StocksTab::Kitchen);
        tabBtn("经济石材", M8StocksTab::EconomicStones);

        if (snapshot.stocks_kitchen != nullptr) {
            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::TextColored(palette.text_secondary, "库存总件数: %d · 分组 %zu",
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
            ImGui::TextColored(palette.text_secondary, "正在采集全局库存、厨房与经济石材快照…");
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

void M8InspectorStocks::renderStocksSubTab(float scale,
                                           const Phase8StocksKitchenSnapshot& sk,
                                           const ModConfig& config,
                                           const I18nManager& i18n,
                                           const ThemePalette& palette,
                                           std::vector<UiCommand>& out_commands) {
    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
    ImGui::InputTextWithHint("##M8StockSearch", "搜索物品(中/英/拼音)...", stock_search_.data(), stock_search_.size());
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
        std::snprintf(clbl, sizeof(clbl), "%s##StCat%zu", kStockCatFilters[i].label, i);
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
        const std::string disp = resolveTermText(g.display_name, g.raw_name, i18n, config.glossary_mode);
        const char* cat_zh = stockCategoryZh(g.category_key);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(g.display_name, q) &&
            !matchesTextOrPinyin(g.raw_name, q) &&
            !matchesTextOrPinyin(g.item_type_key, q) &&
            !matchesTextOrPinyin(cat_zh, q)) {
            continue;
        }
        filtered_stocks_.push_back(&g);
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##M8StocksTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("物品译名", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("类别", ImGuiTableColumnFlags_WidthFixed, 68.0f * scale);
        ImGui::TableSetupColumn("总数量", ImGuiTableColumnFlags_WidthFixed, 66.0f * scale);
        ImGui::TableSetupColumn("件数", ImGuiTableColumnFlags_WidthFixed, 54.0f * scale);
        ImGui::TableSetupColumn("标记状态", ImGuiTableColumnFlags_WidthFixed, 132.0f * scale);
        ImGui::TableSetupColumn("批量操作", ImGuiTableColumnFlags_WidthFixed, 290.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stocks_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& g = *filtered_stocks_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(g.display_name, g.raw_name, i18n, config.glossary_mode).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(stockCategoryZh(g.category_key));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(g.stack_total));
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%d", static_cast<int>(g.item_count));
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("禁%d 倾%d 熔%d",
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

                if (ImGui::SmallButton("定位")) {
                    emitFocus(g.sample_x, g.sample_y, g.sample_z, out_commands);
                }
                ImGui::SameLine(0.0f, 3.0f * scale);
                if (ImGui::SmallButton("禁用")) emitBatch(StockBatchAction::Forbid);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton("解禁")) emitBatch(StockBatchAction::Reclaim);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton("倾倒")) emitBatch(StockBatchAction::Dump);
                ImGui::SameLine(0.0f, 2.0f * scale);
                if (ImGui::SmallButton("取消倾倒")) emitBatch(StockBatchAction::Undump);
                if (g.can_melt || g.melt_count > 0) {
                    ImGui::SameLine(0.0f, 2.0f * scale);
                    if (ImGui::SmallButton("熔炼")) emitBatch(StockBatchAction::Melt);
                    ImGui::SameLine(0.0f, 2.0f * scale);
                    if (ImGui::SmallButton("取消熔炼")) emitBatch(StockBatchAction::Unmelt);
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
    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8KitchenSearch", "搜索食材/作物(中/英/拼音)...", kitchen_search_.data(), kitchen_search_.size());
    const std::string_view q(kitchen_search_.data());

    filtered_kitchen_.clear();
    filtered_kitchen_.reserve(sk.kitchen_items.size());
    for (const auto& k : sk.kitchen_items) {
        const std::string disp = resolveTermText(k.display_name, k.raw_name, i18n, config.glossary_mode);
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
        ImGui::TableSetupColumn("食材译名", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("库存数", ImGuiTableColumnFlags_WidthFixed, 70.0f * scale);
        ImGui::TableSetupColumn("种子数", ImGuiTableColumnFlags_WidthFixed, 70.0f * scale);
        ImGui::TableSetupColumn("允许烹饪", ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
        ImGui::TableSetupColumn("允许种子烹饪", ImGuiTableColumnFlags_WidthFixed, 114.0f * scale);
        ImGui::TableSetupColumn("允许酿酒", ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_kitchen_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& k = *filtered_kitchen_[static_cast<size_t>(row)];
                ImGui::PushID(row);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(k.display_name, k.raw_name, i18n, config.glossary_mode).c_str());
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
    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
    ImGui::InputTextWithHint("##M8StoneSearch", "搜索石材/矿石(中/英/拼音)...", stone_search_.data(), stone_search_.size());
    const std::string_view q(stone_search_.data());

    filtered_stones_.clear();
    filtered_stones_.reserve(sk.economic_stones.size());
    for (const auto& st : sk.economic_stones) {
        const std::string disp = resolveTermText(st.display_name, st.raw_name, i18n, config.glossary_mode);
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
        ImGui::TableSetupColumn("石材译名", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("属性标签", ImGuiTableColumnFlags_WidthFixed, 130.0f * scale);
        ImGui::TableSetupColumn("原石库存", ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
        ImGui::TableSetupColumn("保护为经济石材", ImGuiTableColumnFlags_WidthFixed, 136.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_stones_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const auto& st = *filtered_stones_[static_cast<size_t>(row)];
                ImGui::PushID(st.mat_index);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resolveTermText(st.display_name, st.raw_name, i18n, config.glossary_mode).c_str());
                ImGui::TableSetColumnIndex(1);
                if (st.is_flux && st.is_metal_ore) {
                    ImGui::TextColored(palette.warning, "助熔剂 · 金属矿石");
                } else if (st.is_flux) {
                    ImGui::TextColored(palette.info, "助熔剂");
                } else if (st.is_metal_ore) {
                    ImGui::TextColored(palette.warning, "金属矿石");
                } else {
                    ImGui::TextColored(palette.text_secondary, "经济石材");
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(st.available_boulders));
                ImGui::TableSetColumnIndex(3);
                bool restricted = st.restricted_as_economic;
                if (ImGui::Checkbox("保护##EconChk", &restricted)) {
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
