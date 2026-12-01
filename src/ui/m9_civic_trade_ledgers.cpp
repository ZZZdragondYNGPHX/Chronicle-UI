#include "m9_civic_trade_ledgers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kM9WindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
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
    const WorldCoord c{x, y, z};
    if (!c.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = c;
    out_commands.push_back(std::move(cmd));
}

const char* fortressRankLabel(int32_t rank) noexcept {
    static constexpr const char* kRanks[6] = {
        "哨站", "村落", "村庄", "城镇", "城市", "大都会"
    };
    return kRanks[std::clamp(rank, 0, 5)];
}

const char* bookkeeperPrecisionLabel(int32_t level) noexcept {
    static constexpr const char* kLabels[5] = {
        "最低(10%)", "低(25%)", "中(50%)", "高(75%)", "最高精确"
    };
    return kLabels[std::clamp(level, 0, 4)];
}

const char* mandateModeLabel(std::string_view key) noexcept {
    if (key == "Export") return "禁止出口";
    if (key == "Make")   return "勒令制造";
    if (key == "Guild")  return "行会诉求";
    return "贵族政令";
}

// 贸易商品类别映射（对齐契约 BAR/CRAFTS/FOOD/WEAPON/ARMOR/FURNITURE/GEM/CONTAINER/OTHER）
struct TradeCategoryDef {
    const char* label;
};

constexpr TradeCategoryDef kTradeCategories[] = {
    {"全部"},     // 0
    {"成品工艺"}, // 1: CRAFTS
    {"金属石块"}, // 2: BAR / BOULDER / BLOCKS / STONE / WOOD
    {"武器护甲"}, // 3: WEAPON / ARMOR / AMMO
    {"家具"},     // 4: FURNITURE
    {"食物饮品"}, // 5: FOOD / DRINK
    {"宝石"},     // 6: GEM / GEMS
    {"容器"},     // 7: CONTAINER
    {"其它"},     // 8: OTHER / fallback
};

int32_t tradeCategoryIndex(std::string_view key) noexcept {
    if (key == "CRAFTS") return 1;
    if (key == "BAR" || key == "BOULDER" || key == "BLOCKS" || key == "STONE" || key == "WOOD") return 2;
    if (key == "WEAPON" || key == "ARMOR" || key == "AMMO") return 3;
    if (key == "FURNITURE") return 4;
    if (key == "FOOD" || key == "DRINK") return 5;
    if (key == "GEM" || key == "GEMS") return 6;
    if (key == "CONTAINER") return 7;
    return 8;
}

const char* tradeCategoryLabel(std::string_view key) noexcept {
    return kTradeCategories[tradeCategoryIndex(key)].label;
}

const char* caravanStateLabel(const CaravanSummaryEntry& c) noexcept {
    if (c.still_unloading) {
        return "卸货中";
    }
    switch (c.trade_state) {
        case 1: return "行进中";
        case 2: return "驻站待命";
        case 3: return "即将离境";
        case 4: return "受阻滞留";
        default: return "未到达";
    }
}

const char* petitionKindLabel(std::string_view key) noexcept {
    if (key == "Residency")   return "居留申请";
    if (key == "Citizenship") return "入籍申请";
    if (key == "Temple")      return "神殿请愿";
    if (key == "Guildhall")   return "行会大厅";
    return "其他请愿";
}

const char* relationLabel(std::string_view key) noexcept {
    if (key == "Motherland") return "母国";
    if (key == "Allies")     return "盟友";
    if (key == "War")        return "交战";
    return "和平";
}

const char* missionKindLabel(std::string_view key) noexcept {
    if (key == "Pillage")         return "劫掠物资";
    if (key == "Raid")            return "突袭侦察";
    if (key == "DemandTribute")   return "勒索贡品";
    if (key == "RecoverArtifact") return "寻回神器";
    if (key == "None")            return "无";
    return "远征行动";
}

struct LogCategoryDef {
    const char* key;
    const char* label;
};

constexpr LogCategoryDef kLogCategories[] = {
    {"",               "全部"},
    {"Combat",         "战斗交锋"},
    {"MoodArtifact",   "奇思神器"},
    {"TradeDiplomacy", "商贸外交"},
    {"General",        "日常通告"},
};

const char* logCategoryLabel(std::string_view key) noexcept {
    for (size_t i = 1; i < std::size(kLogCategories); ++i) {
        if (key == kLogCategories[i].key) {
            return kLogCategories[i].label;
        }
    }
    return "日常通告";
}

ImU32 logCategoryColor(std::string_view key, const ThemePalette& palette) noexcept {
    if (key == "Combat")         return palette.col_crisis;
    if (key == "MoodArtifact")   return palette.col_border_gold;
    if (key == "TradeDiplomacy") return palette.col_healthy;
    return palette.col_info;
}

WorldCoord findUnitCoordInSnapshot(const FortressSnapshot& snapshot, int32_t unit_id) noexcept {
    if (unit_id < 0) {
        return {};
    }
    if (snapshot.selected_unit.present &&
        snapshot.selected_unit.unit_id == unit_id &&
        snapshot.selected_unit.pos.valid()) {
        return snapshot.selected_unit.pos;
    }
    if (snapshot.unit_inspector != nullptr &&
        snapshot.unit_inspector->valid &&
        snapshot.unit_inspector->unit_id == unit_id) {
        const WorldCoord c{snapshot.unit_inspector->x, snapshot.unit_inspector->y, snapshot.unit_inspector->z};
        if (c.valid()) {
            return c;
        }
    }
    if (snapshot.labor != nullptr) {
        for (const auto& cit : snapshot.labor->citizens) {
            if (cit.unit_id == unit_id && cit.pos.valid()) {
                return cit.pos;
            }
        }
    }
    return {};
}

bool containsInt(const std::vector<int32_t>& vec, int32_t value) noexcept {
    return std::binary_search(vec.begin(), vec.end(), value);
}

} // namespace

void M9CivicTradeLedgers::resetSessionState() noexcept {
    open_ = false;
    active_tab_ = M9Tab::Nobles;
    noble_cand_search_[0] = '\0';

    selected_depot_id_ = -1;
    trade_sub_view_ = TradeSubView::DepotHaul;
    haul_search_[0] = '\0';
    haul_cat_idx_ = 0;
    haul_only_marked_ = false;
    selected_caravan_index_ = -1;
    selected_caravan_entity_id_ = -1;
    selected_caravan_token_ = 0;
    barter_merchant_search_[0] = '\0';
    barter_merchant_cat_idx_ = 0;
    barter_fortress_search_[0] = '\0';
    barter_fortress_cat_idx_ = 0;
    clearBarterSelection();

    petition_filter_ = PetitionFilter::Pending;

    selected_mission_squad_id_ = -1;
    mission_mode_ = MissionMode::WorldSites;
    selected_site_mission_kind_ = SquadMissionKind::Raid;
    mission_site_search_[0] = '\0';
    site_filter_war_only_ = false;
    site_filter_non_own_ = false;
    site_filter_has_artifacts_ = false;
    mission_art_search_[0] = '\0';

    justice_open_only_ = true;
    selected_crime_id_ = -1;
    selected_suspect_unit_id_ = -1;
    selected_suspect_hf_id_ = -1;
    justice_suspect_search_[0] = '\0';

    artifact_search_[0] = '\0';
    artifact_loc_filter_ = ArtifactLocationFilter::All;

    log_cat_idx_ = 0;
    log_search_[0] = '\0';
    log_only_locatable_ = false;
}

void M9CivicTradeLedgers::appendDemandState(FrontendDemandState& state) const noexcept {
    if (!open_) {
        return;
    }
    switch (active_tab_) {
        case M9Tab::Nobles:
            state.flags |= kDemandPhase9Nobles;
            break;
        case M9Tab::Trade:
            state.flags |= kDemandPhase9Trade;
            state.selected_trade_depot_id = selected_depot_id_;
            break;
        case M9Tab::Diplomacy:
            state.flags |= kDemandPhase9Diplomacy;
            break;
        case M9Tab::Missions:
            state.flags |= kDemandPhase9Missions;
            break;
        case M9Tab::Justice:
            state.flags |= kDemandPhase9Justice;
            break;
        case M9Tab::Artifacts:
        case M9Tab::Logs:
            state.flags |= kDemandPhase9LogsArtifacts;
            break;
    }
}

bool M9CivicTradeLedgers::render(const ImVec2& display_size,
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
                                 int32_t* out_inspect_unit_id) {
    if (!open_) {
        return false;
    }

    // 严格钳制于 [0, display_size.x] × [top_bar_h, display_size.y - bottom_reserve] 内
    const float safe_bottom = std::max(0.0f, bottom_reserve);
    const float avail_w = std::max(0.0f, display_size.x);
    const float avail_h = std::max(0.0f, display_size.y - top_bar_h - safe_bottom);
    const float pad_x = std::min(12.0f * scale, avail_w * 0.04f);
    const float pad_y = std::min(6.0f * scale, avail_h * 0.04f);
    const float win_x = std::clamp(pad_x, 0.0f, avail_w);
    const float win_y = top_bar_h + pad_y;
    const float win_w = std::max(0.0f, avail_w - pad_x * 2.0f);
    const float win_h = std::max(0.0f, display_size.y - safe_bottom - win_y - pad_y);

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiM9CivicTrade", nullptr, kM9WindowFlags | ImGuiWindowFlags_NoScrollbar)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_pos != nullptr) *out_pos = wp;
        if (out_size != nullptr) *out_size = ws;

        // 标题行 + 右上角关闭按钮
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "要塞政务、商贸与编年总账");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::SameLine();
        const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
        if (close_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::SmallButton("×##CloseM9")) {
            setOpen(false);
        }

        // 七大页签栏（窄屏/高缩放自动换行防止溢出）
        struct TabDef {
            M9Tab tab;
            const char* label;
            const char* id;
        };
        static constexpr TabDef kTabs[] = {
            {M9Tab::Nobles,    "贵族内政 [N]", "##M9Tab0"},
            {M9Tab::Trade,     "贸易商队 [T]", "##M9Tab1"},
            {M9Tab::Diplomacy, "外交请愿 [Y]", "##M9Tab2"},
            {M9Tab::Missions,  "世界远征 [G]", "##M9Tab3"},
            {M9Tab::Justice,   "司法地牢 [J]", "##M9Tab4"},
            {M9Tab::Artifacts, "传世神器 [H]", "##M9Tab5"},
            {M9Tab::Logs,      "战报日志 [L]", "##M9Tab6"},
        };
        const float content_max_x = ImGui::GetWindowContentRegionMax().x;
        const ImVec2 frame_pad = ImGui::GetStyle().FramePadding;
        for (size_t i = 0; i < std::size(kTabs); ++i) {
            const float btn_w = ImGui::CalcTextSize(kTabs[i].label).x + frame_pad.x * 2.0f + 4.0f * scale;
            if (i > 0) {
                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::GetCursorPosX() + btn_w > content_max_x) {
                    ImGui::NewLine();
                }
            }
            int pushed = 0;
            pushPillColor(active_tab_ == kTabs[i].tab, palette, pushed);
            char full_lbl[64];
            std::snprintf(full_lbl, sizeof(full_lbl), "%s%s", kTabs[i].label, kTabs[i].id);
            if (ImGui::Button(full_lbl)) {
                openTab(kTabs[i].tab);
            }
            if (pushed > 0) {
                ImGui::PopStyleColor(pushed);
            }
        }

        ImGui::Separator();

        // 主体内容区
        switch (active_tab_) {
            case M9Tab::Nobles:
                if (snapshot.nobles == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集贵族内政与账房快照…");
                } else {
                    renderNoblesTab(scale, snapshot, config, i18n, palette, out_commands, out_inspect_unit_id);
                }
                break;

            case M9Tab::Trade:
                if (snapshot.trade == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集贸易站与商队货单快照…");
                } else {
                    renderTradeTab(scale, *snapshot.trade, config, i18n, palette, out_commands);
                }
                break;

            case M9Tab::Diplomacy:
                if (snapshot.diplomacy == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集外交联络官与请愿快照…");
                } else {
                    renderDiplomacyTab(scale, *snapshot.diplomacy, config, i18n, palette, out_commands);
                }
                break;

            case M9Tab::Missions:
                if (snapshot.missions == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集世界地图据点与远征军团快照…");
                } else {
                    renderMissionsTab(scale, *snapshot.missions, config, i18n, palette, out_commands);
                }
                break;

            case M9Tab::Justice:
                if (snapshot.justice == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集司法案件、审讯与地牢快照…");
                } else {
                    renderJusticeTab(scale, *snapshot.justice, config, i18n, palette, out_commands);
                }
                break;

            case M9Tab::Artifacts:
                if (snapshot.logs_artifacts == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集传世神器台账快照…");
                } else {
                    renderArtifactsTab(scale, *snapshot.logs_artifacts, config, i18n, palette, out_commands);
                }
                break;

            case M9Tab::Logs:
                if (snapshot.logs_artifacts == nullptr) {
                    ImGui::TextColored(palette.text_secondary, "正在采集战报与历史事件日志快照…");
                } else {
                    renderLogsTab(scale, *snapshot.logs_artifacts, config, i18n, palette, out_commands);
                }
                break;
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

// ============================================================================
// 页签 0 — 贵族内政 [N]
// ============================================================================

void M9CivicTradeLedgers::renderNoblesTab(float scale,
                                          const FortressSnapshot& snapshot,
                                          const ModConfig& config,
                                          const I18nManager& i18n,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands,
                                          int32_t* out_inspect_unit_id) {
    const Phase9NoblesSnapshot& nobles = *snapshot.nobles;

    // 1) 顶栏摘要与账房总管精度控制
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 pill_sz{};
        char rank_buf[64];
        std::snprintf(rank_buf, sizeof(rank_buf), "要塞等级: %s", fortressRankLabel(nobles.fortress_rank));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), rank_buf, palette.col_border_gold, palette, scale, &pill_sz);
        ImGui::Dummy(pill_sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char cit_buf[64];
        std::snprintf(cit_buf, sizeof(cit_buf), "成年市民: %d", static_cast<int>(nobles.citizen_count));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), cit_buf, palette.col_info, palette, scale, &pill_sz);
        ImGui::Dummy(pill_sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char demand_buf[64];
        std::snprintf(demand_buf, sizeof(demand_buf), "房间需求缺口: %d", static_cast<int>(nobles.unsatisfied_demand_count));
        drawStatusPill(dl,
                       ImGui::GetCursorScreenPos(),
                       demand_buf,
                       nobles.unsatisfied_demand_count > 0 ? palette.col_warning : palette.col_healthy,
                       palette,
                       scale,
                       &pill_sz);
        ImGui::Dummy(pill_sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char mand_buf[64];
        std::snprintf(mand_buf, sizeof(mand_buf), "生效政令: %d", static_cast<int>(nobles.active_mandate_count));
        drawStatusPill(dl,
                       ImGui::GetCursorScreenPos(),
                       mand_buf,
                       nobles.active_mandate_count > 0 ? palette.col_warning : palette.col_info,
                       palette,
                       scale,
                       &pill_sz);
        ImGui::Dummy(pill_sz);
    }

    // 账房总管库存账本精度控制组
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.border_gold, "账房账本精度:");
        ImGui::SameLine(0.0f, 6.0f * scale);

        const int32_t acc = std::clamp(nobles.bookkeeper_accuracy_pct, 0, 100);
        const float gauge_w = 110.0f * scale;
        const float gauge_h = 12.0f * scale;
        const ImVec2 gp0 = ImGui::GetCursorScreenPos();
        const float gy = gp0.y + (ImGui::GetFrameHeight() - gauge_h) * 0.5f;
        drawProgressGauge(ImGui::GetWindowDrawList(),
                          ImVec2(gp0.x, gy),
                          ImVec2(gp0.x + gauge_w, gy + gauge_h),
                          static_cast<float>(acc) / 100.0f,
                          acc >= 80 ? palette.col_healthy : (acc >= 40 ? palette.col_border_gold : palette.col_warning),
                          palette,
                          scale);
        ImGui::Dummy(ImVec2(gauge_w, ImGui::GetFrameHeight()));
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%d%%", static_cast<int>(acc));

        for (int32_t lvl = 0; lvl < 5; ++lvl) {
            ImGui::SameLine(0.0f, 4.0f * scale);
            int pushed = 0;
            pushPillColor(nobles.bookkeeper_precision_level == lvl, palette, pushed);
            char btn_lbl[48];
            std::snprintf(btn_lbl, sizeof(btn_lbl), "%s##BkPrec%d", bookkeeperPrecisionLabel(lvl), static_cast<int>(lvl));
            if (ImGui::SmallButton(btn_lbl)) {
                UiCommand cmd{};
                cmd.type = CommandType::SetBookkeeperPrecision;
                cmd.phase9.precision_level = lvl;
                out_commands.push_back(std::move(cmd));
            }
            if (pushed > 0) {
                ImGui::PopStyleColor(pushed);
            }
        }
        if (!nobles.has_bookkeeper) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::TextColored(palette.warning, "[未任命账房总管]");
        }
    }

    ImGui::Separator();

    // 2) 主体：上部职位表 + 底部生效政令区
    const float avail_h = ImGui::GetContentRegionAvail().y;
    const float mandates_h = std::clamp(avail_h * 0.25f, 92.0f * scale, 165.0f * scale);
    const float positions_h = std::max(100.0f * scale, avail_h - mandates_h - 6.0f * scale);

    if (ImGui::BeginChild("##M9NoblesPositions", ImVec2(0.0f, positions_h), ImGuiChildFlags_None)) {
        if (ImGui::BeginTable("##M9NoblesPosTable", 4,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                              ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("职位头衔", ImGuiTableColumnFlags_WidthFixed, 210.0f * scale);
            ImGui::TableSetupColumn("现任官员", ImGuiTableColumnFlags_WidthFixed, 230.0f * scale);
            ImGui::TableSetupColumn("房间与家具需求", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("任免操作", ImGuiTableColumnFlags_WidthFixed, 210.0f * scale);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < nobles.positions.size(); ++i) {
                const NoblePositionEntry& pos = nobles.positions[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();

                // 列 0：职位名称与层级徽章
                ImGui::TableSetColumnIndex(0);
                std::string title = resolveTermText(pos.display_title, pos.raw_title, i18n, config.glossary_mode);
                if (config.glossary_mode == GlossaryMode::GlossaryLookup &&
                    !pos.position_code.empty() && title == pos.raw_title) {
                    const std::string_view code_tr = i18n.translateTerm(pos.position_code, config.glossary_mode);
                    if (!code_tr.empty() && code_tr != pos.position_code) {
                        title = svToStr(code_tr);
                    }
                }
                ImGui::TextColored(pos.is_civ_level ? palette.border_gold : palette.text_primary,
                                   "%s", title.c_str());
                ImGui::TextColored(palette.text_secondary, "%s%s",
                                   pos.is_civ_level ? "文明贵族" : "要塞行政官",
                                   pos.is_elected ? " · 民选" : "");

                // 列 1：现任官员
                ImGui::TableSetColumnIndex(1);
                const bool occupied = (pos.holder_unit_id >= 0 || pos.holder_hf_id >= 0);
                if (!occupied) {
                    ImGui::TextColored(palette.text_secondary, "空缺");
                } else {
                    ImGui::TextUnformatted(pos.holder_name.empty() ? "已任命" : pos.holder_name.c_str());
                    if (pos.holder_on_site && pos.holder_unit_id >= 0) {
                        const WorldCoord coord = findUnitCoordInSnapshot(snapshot, pos.holder_unit_id);
                        if (coord.valid()) {
                            if (ImGui::SmallButton("定位##NobleLoc")) {
                                emitFocus(coord.x, coord.y, coord.z, out_commands);
                            }
                            ImGui::SameLine(0.0f, 4.0f * scale);
                        }
                        if (ImGui::SmallButton("检视##NobleInsp")) {
                            if (out_inspect_unit_id != nullptr) {
                                *out_inspect_unit_id = pos.holder_unit_id;
                            }
                        }
                    } else {
                        ImGui::TextColored(palette.text_secondary, "(不在本地)");
                    }
                }

                // 列 2：房间与家具需求徽章
                ImGui::TableSetColumnIndex(2);
                struct DemandMetric {
                    const char* label;
                    int32_t cur;
                    int32_t req;
                };
                const DemandMetric metrics[] = {
                    {"办公", pos.cur_office,   pos.req_office},
                    {"卧室", pos.cur_bedroom,  pos.req_bedroom},
                    {"餐厅", pos.cur_dining,   pos.req_dining},
                    {"墓室", pos.cur_tomb,     pos.req_tomb},
                    {"箱",   pos.cur_boxes,    pos.req_boxes},
                    {"柜",   pos.cur_cabinets, pos.req_cabinets},
                    {"武架", pos.cur_racks,    pos.req_racks},
                    {"甲架", pos.cur_stands,   pos.req_stands},
                };
                bool any_req = false;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 cursor = ImGui::GetCursorScreenPos();
                const float col_w = std::max(80.0f * scale, ImGui::GetContentRegionAvail().x);
                const float max_x = cursor.x + col_w;
                float line_h = 0.0f;
                float total_h = 0.0f;
                for (const auto& m : metrics) {
                    if (m.req <= 0) {
                        continue;
                    }
                    any_req = true;
                    char badge[48];
                    std::snprintf(badge, sizeof(badge), "%s %d/%d",
                                  m.label, static_cast<int>(m.cur), static_cast<int>(m.req));
                    const float est_w = ImGui::CalcTextSize(badge).x + 14.0f * scale;
                    if (cursor.x > ImGui::GetCursorScreenPos().x && cursor.x + est_w > max_x) {
                        cursor.x = ImGui::GetCursorScreenPos().x;
                        cursor.y += line_h + 3.0f * scale;
                        total_h += line_h + 3.0f * scale;
                        line_h = 0.0f;
                    }
                    ImVec2 bsz{};
                    drawStatusPill(dl,
                                   cursor,
                                   badge,
                                   m.cur >= m.req ? palette.col_healthy : palette.col_crisis,
                                   palette,
                                   scale,
                                   &bsz);
                    cursor.x += bsz.x + 4.0f * scale;
                    line_h = std::max(line_h, bsz.y);
                }
                if (any_req) {
                    total_h += line_h;
                    ImGui::Dummy(ImVec2(col_w, total_h + 2.0f * scale));
                } else {
                    ImGui::TextColored(palette.text_secondary, "无房间/家具要求");
                }

                // 列 3：任免操作与候选人弹窗
                ImGui::TableSetColumnIndex(3);
                if (pos.can_appoint) {
                    if (ImGui::SmallButton(occupied ? "更换##NobleAppoint" : "任命##NobleAppoint")) {
                        noble_cand_search_[0] = '\0';
                        ImGui::OpenPopup("##NobleAppointPopup");
                    }
                    if (occupied) {
                        ImGui::SameLine(0.0f, 4.0f * scale);
                        if (ImGui::SmallButton("卸任##NobleVacate")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::AppointNoblePosition;
                            cmd.phase9.entity_id = pos.entity_id;
                            cmd.phase9.assignment_id = pos.assignment_id;
                            cmd.phase9.position_id = pos.position_id;
                            cmd.phase9.unit_id = -1;
                            out_commands.push_back(std::move(cmd));
                        }
                    }

                    ImGui::SetNextWindowSizeConstraints(ImVec2(420.0f * scale, 120.0f * scale),
                                                        ImVec2(540.0f * scale, 340.0f * scale));
                    if (ImGui::BeginPopup("##NobleAppointPopup")) {
                        ImGui::TextColored(palette.border_gold, "为「%s」选择候选市民", title.c_str());
                        ImGui::SetNextItemWidth(260.0f * scale);
                        ImGui::InputTextWithHint("##NobleCandSearch", "搜索市民(中/英/拼音)...",
                                                 noble_cand_search_.data(), noble_cand_search_.size());
                        ImGui::Separator();

                        const std::string_view q(noble_cand_search_.data());
                        filtered_noble_cands_.clear();
                        filtered_noble_cands_.reserve(nobles.candidates.size());
                        for (const auto& cand : nobles.candidates) {
                            if (!containsInt(pos.eligible_unit_ids, cand.unit_id)) {
                                continue;
                            }
                            if (!q.empty()) {
                                const std::string prof = svToStr(
                                    i18n.translateTerm(cand.raw_profession, config.glossary_mode));
                                if (!matchesTextOrPinyin(cand.display_name, q) &&
                                    !matchesTextOrPinyin(prof, q) &&
                                    !matchesTextOrPinyin(cand.raw_profession, q)) {
                                    continue;
                                }
                            }
                            filtered_noble_cands_.push_back(&cand);
                        }
                        if (ImGui::BeginChild("##NobleCandList", ImVec2(0.0f, 220.0f * scale), ImGuiChildFlags_None)) {
                            if (filtered_noble_cands_.empty()) {
                                ImGui::TextColored(palette.text_secondary, "无符合条件的合法候选市民");
                            } else {
                                ImGuiListClipper clipper;
                                clipper.Begin(static_cast<int>(filtered_noble_cands_.size()));
                                while (clipper.Step()) {
                                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                                        const NobleCandidateEntry& cand =
                                            *filtered_noble_cands_[static_cast<size_t>(row)];
                                        const std::string prof = svToStr(
                                            i18n.translateTerm(cand.raw_profession, config.glossary_mode));
                                        ImGui::PushID(cand.unit_id);
                                        const bool is_cur = (cand.unit_id == pos.holder_unit_id);
                                        if (ImGui::SmallButton(is_cur ? "当前##PickCand" : "任命##PickCand")) {
                                            UiCommand cmd{};
                                            cmd.type = CommandType::AppointNoblePosition;
                                            cmd.phase9.entity_id = pos.entity_id;
                                            cmd.phase9.assignment_id = pos.assignment_id;
                                            cmd.phase9.position_id = pos.position_id;
                                            cmd.phase9.unit_id = cand.unit_id;
                                            out_commands.push_back(std::move(cmd));
                                            ImGui::CloseCurrentPopup();
                                        }
                                        ImGui::SameLine(0.0f, 6.0f * scale);
                                        ImGui::TextColored(is_cur ? palette.border_gold : palette.text_primary,
                                                           "%s (%s)", cand.display_name.c_str(), prof.c_str());

                                        // 直观展示核心政务/医疗/警卫技能等级
                                        char skill_buf[192];
                                        std::snprintf(skill_buf,
                                                      sizeof(skill_buf),
                                                      "  管理:%d 记账:%d 估价:%d 谈判:%d 诊断:%d 格斗:%d",
                                                      std::max(0, cand.organizer_rating),
                                                      std::max(0, cand.record_keeper_rating),
                                                      std::max(0, cand.appraiser_rating),
                                                      std::max(0, cand.negotiator_rating),
                                                      std::max(0, cand.diagnostician_rating),
                                                      std::max(0, cand.combat_guard_rating));
                                        ImGui::TextColored(palette.text_secondary, "%s", skill_buf);
                                        ImGui::PopID();
                                    }
                                }
                            }
                        }
                        ImGui::EndChild();
                        ImGui::EndPopup();
                    }
                } else {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 195.0f * scale);
                    ImGui::TextColored(palette.text_secondary, "%s",
                                       pos.cannot_appoint_reason.empty()
                                           ? "不可直接任命"
                                           : pos.cannot_appoint_reason.c_str());
                    ImGui::PopTextWrapPos();
                }

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();

    ImGui::Separator();

    // 3) 生效贵族政令区
    if (ImGui::BeginChild("##M9NoblesMandates", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
        ImGui::TextColored(palette.border_gold, "生效中的贵族政令 (%zu)", nobles.mandates.size());
        if (nobles.mandates.empty()) {
            ImGui::TextColored(palette.text_secondary, "当前无生效中的贵族出口禁令、制造政令或行会诉求。");
        } else if (ImGui::BeginTable("##M9MandatesTable", 5,
                                     ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                     ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("政令类型", ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
            ImGui::TableSetupColumn("颁布贵族", ImGuiTableColumnFlags_WidthFixed, 160.0f * scale);
            ImGui::TableSetupColumn("物品要求", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("剩余数量", ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
            ImGui::TableSetupColumn("倒计时", ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < nobles.mandates.size(); ++i) {
                const NobleMandateEntry& m = nobles.mandates[i];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(m.mode_key == "Export" ? palette.crisis : palette.warning,
                                   "%s", mandateModeLabel(m.mode_key));
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(m.noble_name.c_str());
                ImGui::TableSetColumnIndex(2);
                const std::string item_txt = svToStr(i18n.translateTerm(m.item_summary, config.glossary_mode));
                ImGui::TextUnformatted(item_txt.c_str());
                ImGui::TableSetColumnIndex(3);
                if (m.amount_total > 0) {
                    ImGui::Text("%d / %d", static_cast<int>(m.amount_remaining), static_cast<int>(m.amount_total));
                } else {
                    ImGui::TextUnformatted("-");
                }
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%d 天", static_cast<int>(m.days_remaining));
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

// ============================================================================
// 页签 1 — 贸易商队 [T]
// ============================================================================

void M9CivicTradeLedgers::renderTradeTab(float scale,
                                         const Phase9TradeSnapshot& trade,
                                         const ModConfig& config,
                                         const I18nManager& i18n,
                                         const ThemePalette& palette,
                                         std::vector<UiCommand>& out_commands) {
    if (trade.depots.empty()) {
        ImGui::TextColored(palette.warning, "当前要塞尚未建造贸易站。请先在「建造 [V]」中放置并完工贸易站。");
        return;
    }

    // 同步当前选中贸易站
    const TradeDepotEntry* cur_depot = nullptr;
    for (const auto& d : trade.depots) {
        if (d.building_id == selected_depot_id_) {
            cur_depot = &d;
            break;
        }
    }
    if (cur_depot == nullptr) {
        for (const auto& d : trade.depots) {
            if (d.building_id == trade.active_depot_id) {
                cur_depot = &d;
                selected_depot_id_ = d.building_id;
                break;
            }
        }
    }
    if (cur_depot == nullptr) {
        cur_depot = &trade.depots.front();
        selected_depot_id_ = cur_depot->building_id;
    }

    // 1) 贸易站控制条
    {
        char depot_preview[128];
        std::snprintf(depot_preview, sizeof(depot_preview), "%s (站内 %d / 运途中 %d)",
                      cur_depot->display_name.c_str(),
                      static_cast<int>(cur_depot->in_depot_item_count),
                      static_cast<int>(cur_depot->pending_haul_item_count));
        ImGui::SetNextItemWidth(std::min(280.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
        if (ImGui::BeginCombo("##M9DepotCombo", depot_preview)) {
            for (const auto& d : trade.depots) {
                const bool sel = (d.building_id == selected_depot_id_);
                char opt_lbl[128];
                std::snprintf(opt_lbl, sizeof(opt_lbl), "%s (站内 %d)##DepotOpt%d",
                              d.display_name.c_str(),
                              static_cast<int>(d.in_depot_item_count),
                              static_cast<int>(d.building_id));
                if (ImGui::Selectable(opt_lbl, sel)) {
                    selected_depot_id_ = d.building_id;
                    cur_depot = &d;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ImGui::SmallButton("定位贸易站##M9DepotFocus")) {
            emitFocus(cur_depot->x, cur_depot->y, cur_depot->z, out_commands);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        bool req_trader = cur_depot->trader_requested;
        if (ImGui::Checkbox("请求贸易总管驻场##M9ReqTrader", &req_trader)) {
            UiCommand cmd{};
            cmd.type = CommandType::SetTradeDepotFlags;
            cmd.phase9.depot_building_id = cur_depot->building_id;
            cmd.phase9.trader_requested = req_trader;
            cmd.phase9.anyone_can_trade = cur_depot->anyone_can_trade;
            out_commands.push_back(std::move(cmd));
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        bool any_trade = cur_depot->anyone_can_trade;
        if (ImGui::Checkbox("允许任意市民交易##M9AnyTrade", &any_trade)) {
            UiCommand cmd{};
            cmd.type = CommandType::SetTradeDepotFlags;
            cmd.phase9.depot_building_id = cur_depot->building_id;
            cmd.phase9.trader_requested = cur_depot->trader_requested;
            cmd.phase9.anyone_can_trade = any_trade;
            out_commands.push_back(std::move(cmd));
        }

        ImGui::SameLine(0.0f, 10.0f * scale);
        const char* appraisal_tag = !cur_depot->appraisal_exact
            ? "(无估价)"
            : (cur_depot->broker_appraisal_skill >= 15 ? "(精确)" : "(已习得)");
        char broker_badge[128];
        std::snprintf(broker_badge, sizeof(broker_badge), "%s · %s · 估价 Lv.%d%s",
                      cur_depot->broker_present ? "贸易总管已到场" : "等待贸易总管",
                      cur_depot->broker_name.empty() ? "未指派" : cur_depot->broker_name.c_str(),
                      static_cast<int>(cur_depot->broker_appraisal_skill),
                      appraisal_tag);
        ImVec2 pill_sz{};
        drawStatusPill(ImGui::GetWindowDrawList(),
                       ImGui::GetCursorScreenPos(),
                       broker_badge,
                       cur_depot->broker_present ? palette.col_healthy : palette.col_warning,
                       palette,
                       scale,
                       &pill_sz);
        ImGui::Dummy(pill_sz);
    }

    // 2) 双子视图切换栏
    {
        int p0 = 0;
        pushPillColor(trade_sub_view_ == TradeSubView::DepotHaul, palette, p0);
        if (ImGui::Button("贸易站备货搬运##M9TradeSub0")) {
            if (trade_sub_view_ != TradeSubView::DepotHaul) {
                clearBarterSelection();
            }
            trade_sub_view_ = TradeSubView::DepotHaul;
        }
        if (p0 > 0) ImGui::PopStyleColor(p0);

        ImGui::SameLine(0.0f, 6.0f * scale);
        int p1 = 0;
        pushPillColor(trade_sub_view_ == TradeSubView::CaravanBarter, palette, p1);
        char barter_btn[64];
        std::snprintf(barter_btn, sizeof(barter_btn), "商队以物易物 (%zu)##M9TradeSub1", trade.caravans.size());
        if (ImGui::Button(barter_btn)) {
            trade_sub_view_ = TradeSubView::CaravanBarter;
        }
        if (p1 > 0) ImGui::PopStyleColor(p1);

        const CaravanSummaryEntry* ready_caravan = nullptr;
        for (const auto& c : trade.caravans) {
            if (c.ready_to_barter) {
                ready_caravan = &c;
                break;
            }
        }
        if (ready_caravan != nullptr && trade_sub_view_ != TradeSubView::CaravanBarter) {
            ImGui::SameLine(0.0f, 10.0f * scale);
            ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
            if (ImGui::Button("商队已驻站就绪 · 一键切入易物##M9QuickBarter")) {
                trade_sub_view_ = TradeSubView::CaravanBarter;
                selected_caravan_index_ = ready_caravan->caravan_index;
                selected_caravan_entity_id_ = ready_caravan->entity_id;
                selected_caravan_token_ = ready_caravan->caravan_token;
                clearBarterSelection();
            }
            ImGui::PopStyleColor(2);
        }
    }

    ImGui::Separator();

    if (trade_sub_view_ == TradeSubView::DepotHaul) {
        renderTradeHaulView(scale, trade, *cur_depot, config, i18n, palette, out_commands);
    } else {
        renderTradeBarterView(scale, trade, *cur_depot, config, i18n, palette, out_commands);
    }
}

void M9CivicTradeLedgers::renderTradeHaulView(float scale,
                                              const Phase9TradeSnapshot& trade,
                                              const TradeDepotEntry& depot,
                                              const ModConfig& config,
                                              const I18nManager& i18n,
                                              const ThemePalette& palette,
                                              std::vector<UiCommand>& out_commands) {
    ImGui::SetNextItemWidth(std::min(240.0f * scale, ImGui::GetContentRegionAvail().x * 0.30f));
    ImGui::InputTextWithHint("##M9HaulSearch", "搜索货物(中/英/拼音)...", haul_search_.data(), haul_search_.size());
    if (haul_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M9HaulClear")) {
            haul_search_[0] = '\0';
        }
    }
    ImGui::SameLine(0.0f, 8.0f * scale);
    ImGui::Checkbox("仅看已标记或已在站内##M9HaulOnlyMarked", &haul_only_marked_);

    // 类别筛选胶囊
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(kTradeCategories)); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 3.0f * scale);
        int pushed = 0;
        pushPillColor(haul_cat_idx_ == i, palette, pushed);
        char lbl[48];
        std::snprintf(lbl, sizeof(lbl), "%s##HaulCat%d", kTradeCategories[i].label, static_cast<int>(i));
        if (ImGui::SmallButton(lbl)) {
            haul_cat_idx_ = i;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    // 过滤候选物品
    const std::string_view q(haul_search_.data());
    filtered_haul_items_.clear();
    filtered_haul_items_.reserve(trade.depot_candidates.size());
    for (const auto& item : trade.depot_candidates) {
        if (haul_only_marked_ && !item.marked_for_depot && !item.in_depot) {
            continue;
        }
        if (haul_cat_idx_ > 0 && tradeCategoryIndex(item.category_key) != haul_cat_idx_) {
            continue;
        }
        const std::string disp = resolveTermText(item.display_name, item.raw_name, i18n, config.glossary_mode);
        const char* cat_zh = tradeCategoryLabel(item.category_key);
        if (!q.empty() &&
            !matchesTextOrPinyin(disp, q) &&
            !matchesTextOrPinyin(item.display_name, q) &&
            !matchesTextOrPinyin(item.raw_name, q) &&
            !matchesTextOrPinyin(cat_zh, q)) {
            continue;
        }
        filtered_haul_items_.push_back(&item);
    }

    // 批量快捷操作
    if (ImGui::SmallButton("全选当前可运项##M9HaulAll")) {
        std::vector<int32_t> ids;
        ids.reserve(filtered_haul_items_.size());
        for (const auto* it : filtered_haul_items_) {
            if (!it->marked_for_depot) {
                ids.push_back(it->item_id);
            }
        }
        if (!ids.empty()) {
            UiCommand cmd{};
            cmd.type = CommandType::SetItemTradeMark;
            cmd.phase9.depot_building_id = depot.building_id;
            cmd.phase9.mark_for_trade = true;
            cmd.phase9.fortress_item_ids = std::move(ids);
            out_commands.push_back(std::move(cmd));
        }
    }
    ImGui::SameLine(0.0f, 6.0f * scale);
    if (ImGui::SmallButton("批量取消搬运##M9HaulNone")) {
        std::vector<int32_t> ids;
        ids.reserve(filtered_haul_items_.size());
        for (const auto* it : filtered_haul_items_) {
            if (it->marked_for_depot) {
                ids.push_back(it->item_id);
            }
        }
        if (!ids.empty()) {
            UiCommand cmd{};
            cmd.type = CommandType::SetItemTradeMark;
            cmd.phase9.depot_building_id = depot.building_id;
            cmd.phase9.mark_for_trade = false;
            cmd.phase9.fortress_item_ids = std::move(ids);
            out_commands.push_back(std::move(cmd));
        }
    }
    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::TextColored(palette.text_secondary, "显示 %zu / %zu 件可搬运货品",
                       filtered_haul_items_.size(), trade.depot_candidates.size());

    if (ImGui::BeginTable("##M9HaulTable", 7,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("搬运", ImGuiTableColumnFlags_WidthFixed, 48.0f * scale);
        ImGui::TableSetupColumn("物品名称", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("类别", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
        ImGui::TableSetupColumn("数量", ImGuiTableColumnFlags_WidthFixed, 54.0f * scale);
        ImGui::TableSetupColumn("估价", ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
        ImGui::TableSetupColumn("重量", ImGuiTableColumnFlags_WidthFixed, 72.0f * scale);
        ImGui::TableSetupColumn("状态", ImGuiTableColumnFlags_WidthFixed, 96.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_haul_items_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const DepotMarkableItemEntry& item = *filtered_haul_items_[static_cast<size_t>(row)];
                ImGui::PushID(item.item_id);
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                bool marked = item.marked_for_depot;
                if (ImGui::Checkbox("##HaulChk", &marked)) {
                    UiCommand cmd{};
                    cmd.type = CommandType::SetItemTradeMark;
                    cmd.phase9.depot_building_id = depot.building_id;
                    cmd.phase9.mark_for_trade = marked;
                    cmd.phase9.fortress_item_ids.push_back(item.item_id);
                    out_commands.push_back(std::move(cmd));
                }

                ImGui::TableSetColumnIndex(1);
                const std::string disp = resolveTermText(item.display_name, item.raw_name, i18n, config.glossary_mode);
                ImGui::TextUnformatted(disp.c_str());
                if (item.is_container) {
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    ImGui::TextColored(palette.info, "[容器]");
                }
                if (item.export_banned) {
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    ImGui::TextColored(palette.crisis, "[出口禁令]");
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(tradeCategoryLabel(item.category_key));

                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%d", static_cast<int>(item.stack_size));

                ImGui::TableSetColumnIndex(4);
                if (!item.value_display.empty()) {
                    ImGui::TextUnformatted(item.value_display.c_str());
                } else {
                    ImGui::Text("%d", static_cast<int>(item.exact_value));
                }

                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%d kg", static_cast<int>(item.weight_kg));

                ImGui::TableSetColumnIndex(6);
                if (item.in_depot && item.marked_for_depot) {
                    ImGui::TextColored(palette.healthy, "已在站内");
                } else if (item.in_depot) {
                    ImGui::TextColored(palette.warning, "已退回待搬离");
                } else if (item.marked_for_depot) {
                    ImGui::TextColored(palette.border_gold, "搬运待命");
                } else {
                    ImGui::TextColored(palette.text_secondary, "库内未标记");
                }

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

void M9CivicTradeLedgers::renderTradeBarterView(float scale,
                                                const Phase9TradeSnapshot& trade,
                                                const TradeDepotEntry& depot,
                                                const ModConfig& config,
                                                const I18nManager& i18n,
                                                const ThemePalette& palette,
                                                std::vector<UiCommand>& out_commands) {
    if (trade.caravans.empty()) {
        selected_caravan_index_ = -1;
        selected_caravan_entity_id_ = -1;
        selected_caravan_token_ = 0;
        clearBarterSelection();
        ImGui::TextColored(palette.text_secondary, "当前地图上无商队驻泊或来访。");
        return;
    }

    // 1) 商队切换栏（按 caravan_token + entity_id 追踪单次到访身份，防同文明二次到访/换位误赠）
    const CaravanSummaryEntry* cur_caravan = nullptr;
    if (selected_caravan_token_ != 0) {
        for (const auto& c : trade.caravans) {
            if (c.caravan_token == selected_caravan_token_ &&
                c.entity_id == selected_caravan_entity_id_ &&
                c.caravan_index == selected_caravan_index_) {
                cur_caravan = &c;
                break;
            }
        }
        if (cur_caravan == nullptr) {
            for (const auto& c : trade.caravans) {
                if (c.caravan_token == selected_caravan_token_ &&
                    c.entity_id == selected_caravan_entity_id_) {
                    cur_caravan = &c;
                    selected_caravan_index_ = c.caravan_index;
                    break;
                }
            }
        }
    } else if (selected_caravan_entity_id_ >= 0) {
        for (const auto& c : trade.caravans) {
            if (c.caravan_token == 0 &&
                c.entity_id == selected_caravan_entity_id_ &&
                c.caravan_index == selected_caravan_index_) {
                cur_caravan = &c;
                break;
            }
        }
        if (cur_caravan == nullptr) {
            for (const auto& c : trade.caravans) {
                if (c.caravan_token == 0 &&
                    c.entity_id == selected_caravan_entity_id_) {
                    cur_caravan = &c;
                    selected_caravan_index_ = c.caravan_index;
                    break;
                }
            }
        }
    }
    if (cur_caravan == nullptr) {
        clearBarterSelection();
        for (const auto& c : trade.caravans) {
            if (c.ready_to_barter) {
                cur_caravan = &c;
                break;
            }
        }
        if (cur_caravan == nullptr) {
            cur_caravan = &trade.caravans.front();
        }
        selected_caravan_index_ = cur_caravan->caravan_index;
        selected_caravan_entity_id_ = cur_caravan->entity_id;
        selected_caravan_token_ = cur_caravan->caravan_token;
    }

    for (size_t i = 0; i < trade.caravans.size(); ++i) {
        const CaravanSummaryEntry& c = trade.caravans[i];
        if (i > 0) ImGui::SameLine(0.0f, 6.0f * scale);
        int pushed = 0;
        pushPillColor(c.caravan_index == selected_caravan_index_ &&
                          c.entity_id == selected_caravan_entity_id_ &&
                          c.caravan_token == selected_caravan_token_,
                      palette,
                      pushed);
        char clbl[128];
        std::snprintf(clbl, sizeof(clbl), "%s [%s · 剩%d天]##CaravanBtn%d",
                      c.civ_name.c_str(),
                      caravanStateLabel(c),
                      static_cast<int>(c.days_remaining),
                      static_cast<int>(c.caravan_index));
        if (ImGui::Button(clbl)) {
            if (selected_caravan_index_ != c.caravan_index ||
                selected_caravan_entity_id_ != c.entity_id ||
                selected_caravan_token_ != c.caravan_token) {
                selected_caravan_index_ = c.caravan_index;
                selected_caravan_entity_id_ = c.entity_id;
                selected_caravan_token_ = c.caravan_token;
                clearBarterSelection();
            }
            cur_caravan = &c;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    // 当前商队详情与伦理禁忌徽章条
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 sz{};
        char mood_buf[64];
        std::snprintf(mood_buf, sizeof(mood_buf), "商队心情: %d", static_cast<int>(cur_caravan->mood));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), mood_buf,
                       cur_caravan->mood >= 50 ? palette.col_healthy : palette.col_warning,
                       palette, scale, &sz);
        ImGui::Dummy(sz);

        if (cur_caravan->is_mountainhome) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            drawStatusPill(dl, ImGui::GetCursorScreenPos(), "母国商队", palette.col_border_gold, palette, scale, &sz);
            ImGui::Dummy(sz);
        }
        if (cur_caravan->wood_ethics) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            drawStatusPill(dl, ImGui::GetCursorScreenPos(), "禁木制品", palette.col_crisis, palette, scale, &sz);
            ImGui::Dummy(sz);
        }
        if (cur_caravan->animal_ethics) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            drawStatusPill(dl, ImGui::GetCursorScreenPos(), "禁活体动物", palette.col_crisis, palette, scale, &sz);
            ImGui::Dummy(sz);
        }
        if (cur_caravan->offended) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            drawStatusPill(dl, ImGui::GetCursorScreenPos(), "已被冒犯", palette.col_crisis, palette, scale, &sz);
            ImGui::Dummy(sz);
        }
        if (cur_caravan->seized) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            drawStatusPill(dl, ImGui::GetCursorScreenPos(), "已遭扣押", palette.col_crisis, palette, scale, &sz);
            ImGui::Dummy(sz);
        }
        if (!cur_caravan->status_hint.empty()) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", cur_caravan->status_hint.c_str());
        }
    }

    // 2) 主体左右双栏货单（为底部交易天平结算栏保留固定高度）
    const float footer_h = 68.0f * scale;
    const float lists_h = std::max(120.0f * scale, ImGui::GetContentRegionAvail().y - footer_h - 6.0f * scale);
    const float half_w = std::max(160.0f * scale, (ImGui::GetContentRegionAvail().x - 8.0f * scale) * 0.5f);

    auto renderGoodsColumn = [&](const char* child_id,
                                 const char* header_title,
                                 const char* search_id,
                                 std::array<char, 96>& search_buf,
                                 int32_t& cat_idx,
                                 const char* cat_prefix,
                                 const char* table_id,
                                 const char* chk_id,
                                 const std::vector<BarterGoodEntry>& source_goods,
                                 std::vector<const BarterGoodEntry*>& filtered_buf,
                                 std::unordered_set<int32_t>& selected_set,
                                 bool show_fortress_warnings) {
        if (ImGui::BeginChild(child_id, ImVec2(half_w, lists_h), ImGuiChildFlags_Borders)) {
            ImGui::TextColored(palette.border_gold, "%s (%zu)", header_title, source_goods.size());
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::SetNextItemWidth(std::max(120.0f * scale, ImGui::GetContentRegionAvail().x - 24.0f * scale));
            ImGui::InputTextWithHint(search_id, "搜索(中/英/拼音)...", search_buf.data(), search_buf.size());

            // 类别胶囊
            for (int32_t i = 0; i < static_cast<int32_t>(std::size(kTradeCategories)); ++i) {
                if (i > 0) {
                    ImGui::SameLine(0.0f, 2.0f * scale);
                    const float btn_w = ImGui::CalcTextSize(kTradeCategories[i].label).x + 12.0f * scale;
                    if (ImGui::GetCursorPosX() + btn_w > ImGui::GetWindowContentRegionMax().x) {
                        ImGui::NewLine();
                    }
                }
                int pushed = 0;
                pushPillColor(cat_idx == i, palette, pushed);
                char clbl[48];
                std::snprintf(clbl, sizeof(clbl), "%s##%s%d", kTradeCategories[i].label, cat_prefix, static_cast<int>(i));
                if (ImGui::SmallButton(clbl)) {
                    cat_idx = i;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            }

            const std::string_view q(search_buf.data());
            filtered_buf.clear();
            filtered_buf.reserve(source_goods.size());
            for (const auto& g : source_goods) {
                if (cat_idx > 0 && tradeCategoryIndex(g.category_key) != cat_idx) {
                    continue;
                }
                const std::string disp = resolveTermText(g.display_name, g.raw_name, i18n, config.glossary_mode);
                const char* cat_zh = tradeCategoryLabel(g.category_key);
                if (!q.empty() &&
                    !matchesTextOrPinyin(disp, q) &&
                    !matchesTextOrPinyin(g.display_name, q) &&
                    !matchesTextOrPinyin(g.raw_name, q) &&
                    !matchesTextOrPinyin(cat_zh, q)) {
                    continue;
                }
                filtered_buf.push_back(&g);
            }

            if (ImGui::BeginTable(table_id, 4,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0f, 0.0f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("选", ImGuiTableColumnFlags_WidthFixed, 32.0f * scale);
                ImGui::TableSetupColumn("货品", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("估价", ImGuiTableColumnFlags_WidthFixed, 72.0f * scale);
                ImGui::TableSetupColumn("重", ImGuiTableColumnFlags_WidthFixed, 56.0f * scale);
                ImGui::TableHeadersRow();

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(filtered_buf.size()));
                while (clipper.Step()) {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                        const BarterGoodEntry& g = *filtered_buf[static_cast<size_t>(row)];
                        ImGui::PushID(g.item_id);
                        ImGui::TableNextRow();

                        ImGui::TableSetColumnIndex(0);
                        bool checked = (selected_set.count(g.item_id) != 0);
                        if (ImGui::Checkbox(chk_id, &checked)) {
                            if (checked) {
                                selected_set.insert(g.item_id);
                            } else {
                                selected_set.erase(g.item_id);
                            }
                        }

                        ImGui::TableSetColumnIndex(1);
                        const std::string disp = resolveTermText(g.display_name, g.raw_name, i18n, config.glossary_mode);
                        if (g.container_item_id >= 0) {
                            ImGui::Text("  └ %s", disp.c_str());
                        } else {
                            ImGui::TextUnformatted(disp.c_str());
                        }
                        if (g.stack_size > 1) {
                            ImGui::SameLine(0.0f, 3.0f * scale);
                            ImGui::TextColored(palette.text_secondary, "×%d", static_cast<int>(g.stack_size));
                        }
                        if (show_fortress_warnings) {
                            if (g.ethical_violation) {
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                ImGui::TextColored(palette.crisis, "[触犯禁忌]");
                            }
                            if (g.export_banned) {
                                ImGui::SameLine(0.0f, 4.0f * scale);
                                ImGui::TextColored(palette.crisis, "[禁止出口]");
                            }
                        }

                        ImGui::TableSetColumnIndex(2);
                        if (!g.value_display.empty()) {
                            ImGui::TextUnformatted(g.value_display.c_str());
                        } else {
                            ImGui::Text("%d", static_cast<int>(g.exact_value));
                        }

                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%dkg", static_cast<int>(g.weight_kg));

                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
    };

    renderGoodsColumn("##M9BarterMerchant",
                      "商队货物",
                      "##M9BarterMerchSearch",
                      barter_merchant_search_,
                      barter_merchant_cat_idx_,
                      "MCat",
                      "##M9BarterMerchTable",
                      "##MerchChk",
                      cur_caravan->merchant_goods,
                      filtered_merchant_goods_,
                      selected_merchant_items_,
                      false);

    ImGui::SameLine(0.0f, 8.0f * scale);

    renderGoodsColumn("##M9BarterFortress",
                      "本塞站内货物",
                      "##M9BarterFortSearch",
                      barter_fortress_search_,
                      barter_fortress_cat_idx_,
                      "FCat",
                      "##M9BarterFortTable",
                      "##FortChk",
                      cur_caravan->fortress_depot_goods,
                      filtered_fortress_goods_,
                      selected_fortress_items_,
                      true);

    // 实时汇总已选有效货品并校验交易天平/禁忌/负重
    std::vector<int32_t> valid_merchant_ids;
    std::vector<int32_t> valid_fortress_ids;
    int64_t merchant_val = 0;
    int64_t merchant_wt = 0;
    int64_t merchant_wt_mg = 0;
    int64_t fortress_val = 0;
    int64_t fortress_wt = 0;
    int64_t fortress_wt_mg = 0;
    bool all_selected_exact = depot.appraisal_exact;
    bool has_ethical_violation = false;
    bool has_export_ban = false;

    for (const auto& g : cur_caravan->merchant_goods) {
        if (selected_merchant_items_.count(g.item_id) != 0) {
            valid_merchant_ids.push_back(g.item_id);
            merchant_val += g.exact_value;
            merchant_wt += g.weight_kg;
            merchant_wt_mg += (g.weight_mg > 0 ? g.weight_mg : static_cast<int64_t>(g.weight_kg) * 1000000LL);
            if (!g.value_exact) {
                all_selected_exact = false;
            }
        }
    }
    for (const auto& g : cur_caravan->fortress_depot_goods) {
        if (selected_fortress_items_.count(g.item_id) != 0) {
            valid_fortress_ids.push_back(g.item_id);
            fortress_val += g.exact_value;
            fortress_wt += g.weight_kg;
            fortress_wt_mg += (g.weight_mg > 0 ? g.weight_mg : static_cast<int64_t>(g.weight_kg) * 1000000LL);
            if (!g.value_exact) {
                all_selected_exact = false;
            }
            if (g.ethical_violation) has_ethical_violation = true;
            if (g.export_banned) has_export_ban = true;
        }
    }

    // 3) 底部固定交易天平结算栏
    if (ImGui::BeginChild("##M9BarterFooter", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar)) {
        const int64_t profit_diff = fortress_val - merchant_val;
        const bool use_mg = (cur_caravan->total_capacity_mg > 0) ||
                            (cur_caravan->total_capacity_kg == 0 &&
                             (cur_caravan->current_load_mg > 0 ||
                              merchant_wt_mg > 0 ||
                              fortress_wt_mg > 0 ||
                              cur_caravan->current_load_kg == 0));
        const int64_t base_load_mg = (cur_caravan->current_load_mg > 0)
            ? cur_caravan->current_load_mg
            : static_cast<int64_t>(cur_caravan->current_load_kg) * 1000000LL;
        const int64_t projected_load_mg =
            std::max<int64_t>(0, base_load_mg - merchant_wt_mg + fortress_wt_mg);
        const int64_t projected_load_kg =
            std::max<int64_t>(0, static_cast<int64_t>(cur_caravan->current_load_kg) + fortress_wt - merchant_wt);
        const bool overweight = use_mg
            ? (projected_load_mg > cur_caravan->total_capacity_mg)
            : (cur_caravan->total_capacity_kg > 0
                   ? (projected_load_kg > cur_caravan->total_capacity_kg)
                   : (projected_load_mg > 0 || projected_load_kg > 0));

        if (!depot.appraisal_exact) {
            ImGui::TextUnformatted("索取商队估价: ???");
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::TextUnformatted("本塞出价估价: ???");
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::TextColored(palette.text_secondary, "商人利润差额: 未知(无估价技能)");
        } else if (!all_selected_exact) {
            ImGui::Text("索取商队估价: ~%lld", static_cast<long long>(merchant_val));
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::Text("本塞出价估价: ~%lld", static_cast<long long>(fortress_val));
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::TextColored(profit_diff > 0 ? palette.healthy : palette.warning,
                               "估算利润差额: ~%+lld (模糊估价)", static_cast<long long>(profit_diff));
        } else {
            ImGui::Text("索取商队估价: %lld", static_cast<long long>(merchant_val));
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::Text("本塞出价估价: %lld", static_cast<long long>(fortress_val));
            ImGui::SameLine(0.0f, 14.0f * scale);
            ImGui::TextColored(profit_diff > 0 ? palette.healthy : palette.warning,
                               "商人利润差额: %+lld", static_cast<long long>(profit_diff));
        }

        ImGui::SameLine(0.0f, 16.0f * scale);
        if (use_mg) {
            ImGui::Text("商队负重: %.1f / %.1f kg",
                        static_cast<double>(projected_load_mg) / 1000000.0,
                        static_cast<double>(cur_caravan->total_capacity_mg) / 1000000.0);
        } else {
            ImGui::Text("商队负重: %lld / %d kg",
                        static_cast<long long>(projected_load_kg),
                        static_cast<int>(cur_caravan->total_capacity_kg));
        }
        ImGui::SameLine(0.0f, 6.0f * scale);
        const double cap = use_mg
            ? std::max(1.0, static_cast<double>(cur_caravan->total_capacity_mg))
            : std::max(1.0, static_cast<double>(cur_caravan->total_capacity_kg));
        const double load_val = use_mg
            ? static_cast<double>(projected_load_mg)
            : static_cast<double>(projected_load_kg);
        const float load_frac = overweight
            ? 1.0f
            : std::clamp(static_cast<float>(load_val / cap), 0.0f, 1.0f);
        const float load_w = 110.0f * scale;
        const float load_h = 11.0f * scale;
        const ImVec2 lp0 = ImGui::GetCursorScreenPos();
        drawProgressGauge(ImGui::GetWindowDrawList(),
                          ImVec2(lp0.x, lp0.y + 3.0f * scale),
                          ImVec2(lp0.x + load_w, lp0.y + 3.0f * scale + load_h),
                          load_frac,
                          overweight ? palette.col_crisis : palette.col_healthy,
                          palette,
                          scale);
        ImGui::Dummy(ImVec2(load_w, load_h + 4.0f * scale));

        // 按钮逻辑与精确禁令原因
        const char* trade_disable_reason = nullptr;
        if (!cur_caravan->ready_to_barter) {
            trade_disable_reason = "商队尚未在贸易站就绪，或贸易总管未到场";
        } else if (valid_merchant_ids.empty() || valid_fortress_ids.empty()) {
            trade_disable_reason = "交易需同时勾选商队与本塞双方货物";
        } else if (has_ethical_violation) {
            trade_disable_reason = "选中货物触犯商队伦理禁忌，交易被拦截";
        } else if (has_export_ban) {
            trade_disable_reason = "选中货物命中贵族禁止出口政令，交易被拦截";
        } else if (overweight) {
            trade_disable_reason = "本塞交货重量超出商队剩余负重上限";
        } else if (all_selected_exact && fortress_val <= merchant_val) {
            trade_disable_reason = "本塞出价未高于商队索价，商人不会接受该交易";
        }

        const char* gift_disable_reason = nullptr;
        if (!cur_caravan->ready_to_barter) {
            gift_disable_reason = "商队尚未就绪，暂不可赠礼";
        } else if (!valid_merchant_ids.empty()) {
            gift_disable_reason = "无偿赠礼不可同时勾选商队货物";
        } else if (valid_fortress_ids.empty()) {
            gift_disable_reason = "请勾选要无偿赠予商队的本塞货物";
        } else if (has_ethical_violation) {
            gift_disable_reason = "赠礼包含触犯商队伦理禁忌的物品";
        } else if (has_export_ban) {
            gift_disable_reason = "赠礼包含贵族禁止出口的物品";
        } else if (overweight) {
            gift_disable_reason = "赠礼重量超出商队运力上限";
        }

        const char* seize_disable_reason = nullptr;
        if (cur_caravan->is_mountainhome) {
            seize_disable_reason = "不可强行扣押母国商队货物";
        } else if (!cur_caravan->ready_to_barter) {
            seize_disable_reason = "商队尚未就绪，暂不可强行扣押";
        } else if (valid_merchant_ids.empty()) {
            seize_disable_reason = "请先勾选要强行扣押的商队货物";
        }

        auto emitTradeAction = [&](CaravanTradeAction action) {
            UiCommand cmd{};
            cmd.type = CommandType::ExecuteCaravanTrade;
            cmd.phase9.depot_building_id = depot.building_id;
            cmd.phase9.caravan_index = cur_caravan->caravan_index;
            cmd.phase9.caravan_entity_id = cur_caravan->entity_id;
            cmd.phase9.caravan_token = cur_caravan->caravan_token;
            cmd.phase9.trade_action = action;
            if (action != CaravanTradeAction::OfferGift) {
                cmd.phase9.merchant_item_ids = valid_merchant_ids;
                std::sort(cmd.phase9.merchant_item_ids.begin(), cmd.phase9.merchant_item_ids.end());
            }
            if (action != CaravanTradeAction::SeizeGoods) {
                cmd.phase9.fortress_item_ids = valid_fortress_ids;
                std::sort(cmd.phase9.fortress_item_ids.begin(), cmd.phase9.fortress_item_ids.end());
            }
            out_commands.push_back(std::move(cmd));
            selected_merchant_items_.clear();
            selected_fortress_items_.clear();
        };

        ImGui::BeginDisabled(trade_disable_reason != nullptr);
        if (ImGui::Button("达成交易##M9ExecTrade")) {
            emitTradeAction(CaravanTradeAction::Trade);
        }
        ImGui::EndDisabled();
        if (trade_disable_reason != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", trade_disable_reason);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::BeginDisabled(gift_disable_reason != nullptr);
        if (ImGui::Button("无偿赠礼##M9ExecGift")) {
            emitTradeAction(CaravanTradeAction::OfferGift);
        }
        ImGui::EndDisabled();
        if (gift_disable_reason != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", gift_disable_reason);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::BeginDisabled(seize_disable_reason != nullptr);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        if (ImGui::Button("强行扣押##M9ExecSeize")) {
            emitTradeAction(CaravanTradeAction::SeizeGoods);
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (seize_disable_reason != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", seize_disable_reason);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        if (ImGui::Button("清空已选##M9ClearBarter")) {
            selected_merchant_items_.clear();
            selected_fortress_items_.clear();
        }
    }
    ImGui::EndChild();
}

// ============================================================================
// 页签 2 — 外交请愿 [Y]
// ============================================================================

void M9CivicTradeLedgers::renderDiplomacyTab(float scale,
                                             const Phase9DiplomacySnapshot& dip,
                                             const ModConfig& config,
                                             const I18nManager& i18n,
                                             const ThemePalette& palette,
                                             std::vector<UiCommand>& out_commands) {
    const float total_h = std::max(0.0f, ImGui::GetContentRegionAvail().y);
    const float spacing = 2.0f * ImGui::GetStyle().ItemSpacing.y;
    const float usable = std::max(0.0f, total_h - spacing);
    const float meeting_h = std::max(1.0f, std::floor(usable * (dip.active_meeting ? 0.38f : 0.14f)));
    const float rel_h = std::max(1.0f, std::floor(usable * 0.24f));
    const float pet_h = std::max(1.0f, std::floor(usable - meeting_h - rel_h));

    // 1) 联络官外交会谈区
    if (ImGui::BeginChild("##M9DipMeeting", ImVec2(0.0f, meeting_h), ImGuiChildFlags_Borders)) {
        if (dip.active_meeting) {
            ImGui::TextColored(palette.border_gold, "外交联络官会谈: %s · %s",
                               dip.diplomat_name.c_str(), dip.diplomat_civ_name.c_str());
            ImGui::SameLine();
            const float end_w = 108.0f * scale;
            const float target_x = ImGui::GetWindowContentRegionMax().x - end_w;
            if (target_x > ImGui::GetCursorPosX()) {
                ImGui::SetCursorPosX(target_x);
            }
            ImGui::BeginDisabled(!dip.can_conclude_meeting);
            if (ImGui::SmallButton("结束外交会谈##M9ConcludeMeeting")) {
                UiCommand cmd{};
                cmd.type = CommandType::ConcludeDiplomacyMeeting;
                cmd.phase9.meeting_index = dip.meeting_index;
                out_commands.push_back(std::move(cmd));
            }
            ImGui::EndDisabled();

            ImGui::Separator();

            const float split_w = std::max(160.0f * scale, (ImGui::GetContentRegionAvail().x - 8.0f * scale) * 0.54f);
            // 左栏：进口商品请求优先级 0..4
            if (ImGui::BeginChild("##M9DipImportsBox", ImVec2(split_w, 0.0f), ImGuiChildFlags_None)) {
                ImGui::TextColored(palette.text_secondary, "下一年进口商品请求优先级");
                if (ImGui::BeginTable("##M9DipImportsTable", 3,
                                      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                      ImVec2(0.0f, 0.0f))) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("商品名称", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("溢价", ImGuiTableColumnFlags_WidthFixed, 56.0f * scale);
                    ImGui::TableSetupColumn("优先级 (0..4)", ImGuiTableColumnFlags_WidthFixed, 152.0f * scale);
                    ImGui::TableHeadersRow();

                    for (size_t i = 0; i < dip.import_requests.size(); ++i) {
                        const ImportRequestItemEntry& req = dip.import_requests[i];
                        ImGui::PushID(static_cast<int>(i));
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        const std::string disp = resolveTermText(req.display_name, req.raw_name, i18n, config.glossary_mode);
                        ImGui::TextUnformatted(disp.c_str());

                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextColored(req.price_pct > 100 ? palette.warning : palette.text_secondary,
                                           "%d%%", static_cast<int>(req.price_pct));

                        ImGui::TableSetColumnIndex(2);
                        ImGui::BeginDisabled(!dip.can_edit_import_requests);
                        for (int8_t p = 0; p <= 4; ++p) {
                            if (p > 0) ImGui::SameLine(0.0f, 2.0f * scale);
                            int pushed = 0;
                            pushPillColor(req.priority == p, palette, pushed);
                            char plbl[16];
                            std::snprintf(plbl, sizeof(plbl), "%d##Pri%d", static_cast<int>(p), static_cast<int>(p));
                            if (ImGui::SmallButton(plbl)) {
                                UiCommand cmd{};
                                cmd.type = CommandType::SetDiplomacyImportPriority;
                                cmd.phase9.meeting_index = dip.meeting_index;
                                cmd.phase9.sell_category_id = req.category_id;
                                cmd.phase9.sell_entry_index = req.entry_index;
                                cmd.phase9.import_priority = p;
                                out_commands.push_back(std::move(cmd));
                            }
                            if (pushed > 0) ImGui::PopStyleColor(pushed);
                        }
                        ImGui::EndDisabled();
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::EndChild();

            ImGui::SameLine(0.0f, 8.0f * scale);

            // 右栏：母国高价收购配额表
            if (ImGui::BeginChild("##M9DipExportsBox", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
                ImGui::TextColored(palette.text_secondary, "母国高价收购配额表");
                if (ImGui::BeginTable("##M9DipExportsTable", 3,
                                      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                      ImVec2(0.0f, 0.0f))) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("收购商品", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("档位", ImGuiTableColumnFlags_WidthFixed, 48.0f * scale);
                    ImGui::TableSetupColumn("收购溢价", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
                    ImGui::TableHeadersRow();

                    for (const auto& eq : dip.export_quotas) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        const std::string disp = resolveTermText(eq.display_name, eq.raw_name, i18n, config.glossary_mode);
                        ImGui::TextUnformatted(disp.c_str());
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("%d", static_cast<int>(eq.priority));
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextColored(eq.price_pct > 100 ? palette.healthy : palette.text_secondary,
                                           "%d%%", static_cast<int>(eq.price_pct));
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::EndChild();
        } else {
            ImGui::TextColored(palette.text_secondary,
                               "当前无活跃的外交联络官会谈。母国矮人联络官通常于秋季随商队造访，届时可在此敲定次年进口清单与高价收购协定。");
        }
    }
    ImGui::EndChild();

    // 2) 访客请愿与神殿/行会协定区
    if (ImGui::BeginChild("##M9DipPetitions", ImVec2(0.0f, pet_h), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "访客请愿与场所协定 (待批复 %d · 进行中 %d)",
                           static_cast<int>(dip.pending_petition_count),
                           static_cast<int>(dip.unfulfilled_agreement_count));
        ImGui::SameLine(0.0f, 10.0f * scale);

        auto petFilterBtn = [&](const char* lbl, PetitionFilter f) {
            int pushed = 0;
            pushPillColor(petition_filter_ == f, palette, pushed);
            if (ImGui::SmallButton(lbl)) {
                petition_filter_ = f;
            }
            if (pushed > 0) ImGui::PopStyleColor(pushed);
        };
        petFilterBtn("待批复请愿##PetFilt0", PetitionFilter::Pending);
        ImGui::SameLine(0.0f, 4.0f * scale);
        petFilterBtn("建设中场所协定##PetFilt1", PetitionFilter::ActiveAgreements);
        ImGui::SameLine(0.0f, 4.0f * scale);
        petFilterBtn("全部##PetFilt2", PetitionFilter::All);

        if (ImGui::BeginTable("##M9PetitionsTable", 6,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                              ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("类型", ImGuiTableColumnFlags_WidthFixed, 82.0f * scale);
            ImGui::TableSetupColumn("申请人/种族", ImGuiTableColumnFlags_WidthFixed, 180.0f * scale);
            ImGui::TableSetupColumn("神明/行会/目的详情", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("等级", ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
            ImGui::TableSetupColumn("状态", ImGuiTableColumnFlags_WidthFixed, 120.0f * scale);
            ImGui::TableSetupColumn("批复操作", ImGuiTableColumnFlags_WidthFixed, 124.0f * scale);
            ImGui::TableHeadersRow();

            for (const auto& pet : dip.petitions) {
                if (petition_filter_ == PetitionFilter::Pending && !pet.is_pending) {
                    continue;
                }
                if (petition_filter_ == PetitionFilter::ActiveAgreements && (pet.is_pending || pet.is_fulfilled)) {
                    continue;
                }
                ImGui::PushID(pet.agreement_id);
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(pet.is_pending ? palette.warning : palette.info,
                                   "%s", petitionKindLabel(pet.kind_key));

                ImGui::TableSetColumnIndex(1);
                const std::string race_txt = svToStr(i18n.translateTerm(pet.applicant_race, config.glossary_mode));
                ImGui::Text("%s (%s)", pet.applicant_name.c_str(), race_txt.c_str());

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(pet.target_detail.c_str());

                ImGui::TableSetColumnIndex(3);
                if (pet.kind_key == "Temple" || pet.kind_key == "Guildhall") {
                    ImGui::TextUnformatted(pet.tier >= 2 ? "宏伟级(10000)" : "标准级(2000)");
                } else {
                    ImGui::Text("第%d年", static_cast<int>(pet.year));
                }

                ImGui::TableSetColumnIndex(4);
                if (!pet.status_summary.empty()) {
                    ImGui::TextUnformatted(pet.status_summary.c_str());
                } else if (pet.is_pending) {
                    ImGui::TextColored(palette.warning, "待批复");
                } else if (pet.is_fulfilled) {
                    ImGui::TextColored(palette.healthy, "已达标");
                } else {
                    ImGui::TextColored(palette.info, "建设中");
                }

                ImGui::TableSetColumnIndex(5);
                if (pet.is_pending) {
                    ImGui::BeginDisabled(!pet.can_approve);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                    if (ImGui::SmallButton("批准##PetApprove")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::ResolvePetition;
                        cmd.phase9.agreement_id = pet.agreement_id;
                        cmd.phase9.approve_petition = true;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndDisabled();

                    ImGui::SameLine(0.0f, 6.0f * scale);
                    ImGui::BeginDisabled(!pet.can_reject);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                    if (ImGui::SmallButton("驳回##PetReject")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::ResolvePetition;
                        cmd.phase9.agreement_id = pet.agreement_id;
                        cmd.phase9.approve_petition = false;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndDisabled();
                } else {
                    ImGui::TextColored(palette.text_secondary, "-");
                }

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();

    // 3) 已知文明外交关系表
    if (ImGui::BeginChild("##M9DipRelations", ImVec2(0.0f, rel_h), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "已知文明外交关系 (%zu)", dip.relations.size());
        if (ImGui::BeginTable("##M9RelationsTable", 3,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                              ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("文明名称", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("主导种族", ImGuiTableColumnFlags_WidthFixed, 140.0f * scale);
            ImGui::TableSetupColumn("外交状态", ImGuiTableColumnFlags_WidthFixed, 120.0f * scale);
            ImGui::TableHeadersRow();

            for (const auto& rel : dip.relations) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(rel.civ_name.c_str());
                ImGui::TableSetColumnIndex(1);
                const std::string race_txt = svToStr(i18n.translateTerm(rel.race_name, config.glossary_mode));
                ImGui::TextUnformatted(race_txt.c_str());
                ImGui::TableSetColumnIndex(2);
                const ImU32 rcol = rel.at_war
                    ? palette.col_crisis
                    : (rel.is_mountainhome ? palette.col_border_gold
                                           : (rel.relation_key == "Allies" ? palette.col_healthy : palette.col_info));
                ImVec2 sz{};
                drawStatusPill(ImGui::GetWindowDrawList(),
                               ImGui::GetCursorScreenPos(),
                               relationLabel(rel.relation_key),
                               rcol,
                               palette,
                               scale,
                               &sz);
                ImGui::Dummy(sz);
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

// ============================================================================
// 页签 3 — 世界远征 [G]
// ============================================================================

void M9CivicTradeLedgers::renderMissionsTab(float scale,
                                            const Phase9MissionsSnapshot& mis,
                                            const ModConfig& config,
                                            const I18nManager& i18n,
                                            const ThemePalette& palette,
                                            std::vector<UiCommand>& out_commands) {
    ImGui::TextColored(palette.text_secondary, "本要塞据点: %s (%d, %d) · 执行中远征: %d",
                       mis.fort_site_name.c_str(),
                       static_cast<int>(mis.fort_region_x),
                       static_cast<int>(mis.fort_region_y),
                       static_cast<int>(mis.active_mission_count));
    ImGui::Separator();

    // 同步当前选中军团
    const MissionSquadStatusEntry* sel_squad = nullptr;
    for (const auto& sq : mis.squads) {
        if (sq.squad_id == selected_mission_squad_id_) {
            sel_squad = &sq;
            break;
        }
    }
    if (sel_squad == nullptr && !mis.squads.empty()) {
        sel_squad = &mis.squads.front();
        selected_mission_squad_id_ = sel_squad->squad_id;
    }

    const float left_w = std::clamp(ImGui::GetContentRegionAvail().x * 0.32f, 220.0f * scale, 340.0f * scale);

    // 左侧：本要塞军团状态栏
    if (ImGui::BeginChild("##M9MissionSquads", ImVec2(left_w, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "本要塞军团 (%zu)", mis.squads.size());
        ImGui::Separator();
        if (mis.squads.empty()) {
            ImGui::TextColored(palette.text_secondary, "尚未组建本要塞军团。");
        }
        for (const auto& sq : mis.squads) {
            ImGui::PushID(sq.squad_id);
            const bool selected = (sq.squad_id == selected_mission_squad_id_);
            char sq_lbl[128];
            std::snprintf(sq_lbl, sizeof(sq_lbl), "%s (%d人)##SquadSel",
                          sq.display_name.c_str(), static_cast<int>(sq.soldier_count));
            if (ImGui::Selectable(sq_lbl, selected)) {
                selected_mission_squad_id_ = sq.squad_id;
                sel_squad = &sq;
            }

            const char* st_text = !sq.on_mission
                ? "本塞驻防"
                : (sq.off_map_traveling ? "世界地图行军中" : "集结待出发");
            const ImU32 st_col = !sq.on_mission
                ? palette.col_healthy
                : (sq.off_map_traveling ? palette.col_info : palette.col_warning);
            ImVec2 psz{};
            drawStatusPill(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), st_text, st_col, palette, scale, &psz);
            ImGui::Dummy(psz);

            if (sq.on_mission) {
                ImGui::TextColored(palette.text_secondary, "  任务: %s -> %s",
                                   missionKindLabel(sq.mission_kind_key),
                                   sq.target_site_name.c_str());
                if (!sq.target_artifact_name.empty()) {
                    ImGui::TextColored(palette.border_gold, "  目标神器: %s", sq.target_artifact_name.c_str());
                }
                if (sq.can_cancel_pre_departure) {
                    if (ImGui::SmallButton("取消远征##CancelMission")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::CancelSquadMission;
                        cmd.phase9.squad_id = sq.squad_id;
                        out_commands.push_back(std::move(cmd));
                    }
                }
            }
            ImGui::Separator();
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 右侧：世界据点行动 / 流落神器寻回
    if (ImGui::BeginChild("##M9MissionTargets", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        int pm0 = 0;
        pushPillColor(mission_mode_ == MissionMode::WorldSites, palette, pm0);
        if (ImGui::Button("世界据点行动##M9MisMode0")) {
            mission_mode_ = MissionMode::WorldSites;
        }
        if (pm0 > 0) ImGui::PopStyleColor(pm0);

        ImGui::SameLine(0.0f, 6.0f * scale);
        int pm1 = 0;
        pushPillColor(mission_mode_ == MissionMode::RecoverArtifacts, palette, pm1);
        char art_tab_lbl[64];
        std::snprintf(art_tab_lbl, sizeof(art_tab_lbl), "流落神器寻回 (%zu)##M9MisMode1", mis.remote_artifacts.size());
        if (ImGui::Button(art_tab_lbl)) {
            mission_mode_ = MissionMode::RecoverArtifacts;
        }
        if (pm1 > 0) ImGui::PopStyleColor(pm1);

        ImGui::Separator();

        const bool can_dispatch = (sel_squad != nullptr && sel_squad->can_dispatch);

        if (mission_mode_ == MissionMode::WorldSites) {
            ImGui::SetNextItemWidth(std::min(220.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
            ImGui::InputTextWithHint("##M9SiteSearch", "搜索据点/文明(中/英/拼音)...",
                                     mission_site_search_.data(), mission_site_search_.size());
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::Checkbox("交战敌国##SiteWar", &site_filter_war_only_);
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::Checkbox("非本文明##SiteNonOwn", &site_filter_non_own_);
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::Checkbox("含已知神器##SiteHasArt", &site_filter_has_artifacts_);

            // 行动类型选择
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "行动类型:");
            auto kindBtn = [&](const char* lbl, SquadMissionKind kind) {
                ImGui::SameLine(0.0f, 4.0f * scale);
                int pushed = 0;
                pushPillColor(selected_site_mission_kind_ == kind, palette, pushed);
                if (ImGui::SmallButton(lbl)) {
                    selected_site_mission_kind_ = kind;
                }
                if (pushed > 0) ImGui::PopStyleColor(pushed);
            };
            kindBtn("突袭侦察##MisKindRaid", SquadMissionKind::Raid);
            kindBtn("劫掠物资##MisKindPillage", SquadMissionKind::Pillage);
            kindBtn("勒索贡品##MisKindTribute", SquadMissionKind::DemandTribute);

            const std::string_view q(mission_site_search_.data());
            filtered_sites_.clear();
            filtered_sites_.reserve(mis.target_sites.size());
            for (const auto& s : mis.target_sites) {
                if (site_filter_war_only_ && !s.at_war) continue;
                if (site_filter_non_own_ && s.is_own_civ) continue;
                if (site_filter_has_artifacts_ && s.known_artifact_count <= 0) continue;
                const std::string disp = resolveTermText(s.display_name, s.raw_name, i18n, config.glossary_mode);
                const std::string type_tr = svToStr(i18n.translateTerm(s.site_type_key, config.glossary_mode));
                if (!q.empty() &&
                    !matchesTextOrPinyin(disp, q) &&
                    !matchesTextOrPinyin(s.raw_name, q) &&
                    !matchesTextOrPinyin(s.owner_civ_name, q) &&
                    !matchesTextOrPinyin(type_tr, q)) {
                    continue;
                }
                filtered_sites_.push_back(&s);
            }
            std::sort(filtered_sites_.begin(), filtered_sites_.end(),
                      [](const WorldSiteTargetEntry* a, const WorldSiteTargetEntry* b) noexcept {
                          if (a->distance_tiles != b->distance_tiles) {
                              return a->distance_tiles < b->distance_tiles;
                          }
                          return a->site_id < b->site_id;
                      });

            if (ImGui::BeginTable("##M9SitesTable", 6,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0f, 0.0f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("据点名称", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("类型", ImGuiTableColumnFlags_WidthFixed, 92.0f * scale);
                ImGui::TableSetupColumn("所属文明", ImGuiTableColumnFlags_WidthFixed, 140.0f * scale);
                ImGui::TableSetupColumn("距离", ImGuiTableColumnFlags_WidthFixed, 64.0f * scale);
                ImGui::TableSetupColumn("神器", ImGuiTableColumnFlags_WidthFixed, 46.0f * scale);
                ImGui::TableSetupColumn("派遣", ImGuiTableColumnFlags_WidthFixed, 88.0f * scale);
                ImGui::TableHeadersRow();

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(filtered_sites_.size()));
                while (clipper.Step()) {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                        const WorldSiteTargetEntry& s = *filtered_sites_[static_cast<size_t>(row)];
                        ImGui::PushID(s.site_id);
                        ImGui::TableNextRow();

                        ImGui::TableSetColumnIndex(0);
                        const std::string disp = resolveTermText(s.display_name, s.raw_name, i18n, config.glossary_mode);
                        ImGui::TextUnformatted(disp.c_str());

                        ImGui::TableSetColumnIndex(1);
                        const std::string type_tr = svToStr(i18n.translateTerm(s.site_type_key, config.glossary_mode));
                        ImGui::TextUnformatted(type_tr.c_str());

                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextColored(s.at_war ? palette.crisis : (s.is_own_civ ? palette.border_gold : palette.text_primary),
                                           "%s", s.owner_civ_name.c_str());

                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%d格", static_cast<int>(s.distance_tiles));

                        ImGui::TableSetColumnIndex(4);
                        ImGui::Text("%d", static_cast<int>(s.known_artifact_count));

                        ImGui::TableSetColumnIndex(5);
                        ImGui::BeginDisabled(!can_dispatch);
                        if (ImGui::SmallButton("派遣远征##DispatchSite")) {
                            UiCommand cmd{};
                            cmd.type = CommandType::DispatchSquadMission;
                            cmd.phase9.squad_id = sel_squad->squad_id;
                            cmd.phase9.mission_kind = selected_site_mission_kind_;
                            cmd.phase9.target_site_id = s.site_id;
                            cmd.phase9.target_artifact_id = -1;
                            out_commands.push_back(std::move(cmd));
                        }
                        ImGui::EndDisabled();
                        if (!can_dispatch && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            ImGui::SetTooltip("请先在左侧选择处于驻防待命状态且有编制士兵的军团");
                        }

                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
        } else {
            // 流落神器寻回模式
            ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.45f));
            ImGui::InputTextWithHint("##M9RemoteArtSearch", "搜索流落神器或据点(中/英/拼音)...",
                                     mission_art_search_.data(), mission_art_search_.size());

            const std::string_view q(mission_art_search_.data());
            filtered_remote_arts_.clear();
            filtered_remote_arts_.reserve(mis.remote_artifacts.size());
            for (const auto& art : mis.remote_artifacts) {
                if (!q.empty() &&
                    !matchesTextOrPinyin(art.display_name, q) &&
                    !matchesTextOrPinyin(art.item_summary, q) &&
                    !matchesTextOrPinyin(art.site_name, q)) {
                    continue;
                }
                filtered_remote_arts_.push_back(&art);
            }
            std::sort(filtered_remote_arts_.begin(), filtered_remote_arts_.end(),
                      [](const RecoverableArtifactTarget* a, const RecoverableArtifactTarget* b) noexcept {
                          if (a->distance_tiles != b->distance_tiles) {
                              return a->distance_tiles < b->distance_tiles;
                          }
                          return a->artifact_id < b->artifact_id;
                      });

            if (ImGui::BeginTable("##M9RemoteArtsTable", 5,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0f, 0.0f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("神器名称", ImGuiTableColumnFlags_WidthFixed, 170.0f * scale);
                ImGui::TableSetupColumn("物品描述", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("所在据点", ImGuiTableColumnFlags_WidthFixed, 140.0f * scale);
                ImGui::TableSetupColumn("距离", ImGuiTableColumnFlags_WidthFixed, 64.0f * scale);
                ImGui::TableSetupColumn("行动", ImGuiTableColumnFlags_WidthFixed, 88.0f * scale);
                ImGui::TableHeadersRow();

                for (const auto* art_ptr : filtered_remote_arts_) {
                    const RecoverableArtifactTarget& art = *art_ptr;
                    ImGui::PushID(art.artifact_id);
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextColored(palette.border_gold, "%s", art.display_name.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(art.item_summary.c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(art.site_name.c_str());
                    ImGui::TableSetColumnIndex(3);
                    ImGui::Text("%d格", static_cast<int>(art.distance_tiles));
                    ImGui::TableSetColumnIndex(4);
                    ImGui::BeginDisabled(!can_dispatch);
                    if (ImGui::SmallButton("派遣寻回##DispatchArt")) {
                        UiCommand cmd{};
                        cmd.type = CommandType::DispatchSquadMission;
                        cmd.phase9.squad_id = sel_squad->squad_id;
                        cmd.phase9.mission_kind = SquadMissionKind::RecoverArtifact;
                        cmd.phase9.target_site_id = art.site_id;
                        cmd.phase9.target_artifact_id = art.artifact_id;
                        out_commands.push_back(std::move(cmd));
                    }
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
    }
    ImGui::EndChild();
}

// ============================================================================
// 页签 4 — 司法地牢 [J]
// ============================================================================

void M9CivicTradeLedgers::renderJusticeTab(float scale,
                                           const Phase9JusticeSnapshot& jus,
                                           const ModConfig& config,
                                           const I18nManager& i18n,
                                           const ThemePalette& palette,
                                           std::vector<UiCommand>& out_commands) {
    // 1) 顶栏摘要
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 sz{};
        char officer_buf[128];
        if (jus.sheriff_unit_id >= 0) {
            const std::string role_tr = svToStr(i18n.translateTerm(jus.sheriff_role_title, config.glossary_mode));
            std::snprintf(officer_buf, sizeof(officer_buf), "执法官: %s (%s)",
                          jus.sheriff_name.c_str(), role_tr.c_str());
        } else {
            std::snprintf(officer_buf, sizeof(officer_buf), "执法官: 未任命治安官/卫队长");
        }
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), officer_buf,
                       jus.sheriff_unit_id >= 0 ? palette.col_border_gold : palette.col_warning,
                       palette, scale, &sz);
        ImGui::Dummy(sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char dung_buf[96];
        std::snprintf(dung_buf, sizeof(dung_buf), "地牢区域: %d", static_cast<int>(jus.dungeon_zone_count));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), dung_buf, palette.col_info, palette, scale, &sz);
        ImGui::Dummy(sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char cage_buf[96];
        std::snprintf(cage_buf, sizeof(cage_buf), "监禁笼 空闲 %d/%d",
                      static_cast<int>(jus.free_prison_cages), static_cast<int>(jus.total_prison_cages));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), cage_buf,
                       jus.free_prison_cages > 0 ? palette.col_healthy : palette.col_warning,
                       palette, scale, &sz);
        ImGui::Dummy(sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        char chain_buf[96];
        std::snprintf(chain_buf, sizeof(chain_buf), "刑具铁链 空闲 %d/%d",
                      static_cast<int>(jus.free_prison_chains), static_cast<int>(jus.total_prison_chains));
        drawStatusPill(dl, ImGui::GetCursorScreenPos(), chain_buf,
                       jus.free_prison_chains > 0 ? palette.col_healthy : palette.col_warning,
                       palette, scale, &sz);
        ImGui::Dummy(sz);
    }

    // 过滤切换
    {
        int p0 = 0;
        pushPillColor(justice_open_only_, palette, p0);
        if (ImGui::SmallButton("未决案件##JusFilt0")) {
            justice_open_only_ = true;
        }
        if (p0 > 0) ImGui::PopStyleColor(p0);

        ImGui::SameLine(0.0f, 4.0f * scale);
        int p1 = 0;
        pushPillColor(!justice_open_only_, palette, p1);
        if (ImGui::SmallButton("全部案件##JusFilt1")) {
            justice_open_only_ = false;
        }
        if (p1 > 0) ImGui::PopStyleColor(p1);
    }

    ImGui::Separator();

    const float total_h = ImGui::GetContentRegionAvail().y;
    const float sent_h = std::clamp(total_h * 0.25f, 92.0f * scale, 150.0f * scale);
    const float body_h = std::max(140.0f * scale, total_h - sent_h - 6.0f * scale);
    const float left_w = std::clamp(ImGui::GetContentRegionAvail().x * 0.36f, 240.0f * scale, 400.0f * scale);

    std::vector<const CrimeCaseEntry*> visible_cases;
    visible_cases.reserve(jus.crimes.size());
    for (const auto& c : jus.crimes) {
        if (justice_open_only_ && c.sentenced) {
            continue;
        }
        visible_cases.push_back(&c);
    }

    const CrimeCaseEntry* sel_case = nullptr;
    for (const auto* c : visible_cases) {
        if (c->crime_id == selected_crime_id_) {
            sel_case = c;
            break;
        }
    }
    if (sel_case == nullptr && !visible_cases.empty()) {
        sel_case = visible_cases.front();
        selected_crime_id_ = sel_case->crime_id;
        selected_suspect_unit_id_ = -1;
        selected_suspect_hf_id_ = -1;
        justice_suspect_search_[0] = '\0';
    }

    // 2) 左侧案件列表
    if (ImGui::BeginChild("##M9JusticeCases", ImVec2(left_w, body_h), ImGuiChildFlags_Borders)) {
        if (visible_cases.empty()) {
            ImGui::TextColored(palette.text_secondary, "当前无符合条件的司法案件。");
        }
        for (const auto* c_ptr : visible_cases) {
            const CrimeCaseEntry& c = *c_ptr;
            ImGui::PushID(c.crime_id);
            const std::string crime_title = resolveTermText(c.crime_caption, c.crime_type_key, i18n, config.glossary_mode);
            char clbl[160];
            std::snprintf(clbl, sizeof(clbl), "[第%d年] %s %s##CrimeSel",
                          static_cast<int>(c.event_year),
                          crime_title.c_str(),
                          c.sentenced ? "(已结案)" : "(待审)");
            const bool is_sel = (sel_case != nullptr && sel_case->crime_id == c.crime_id);
            if (ImGui::Selectable(clbl, is_sel)) {
                if (selected_crime_id_ != c.crime_id) {
                    justice_suspect_search_[0] = '\0';
                }
                selected_crime_id_ = c.crime_id;
                sel_case = &c;
                selected_suspect_unit_id_ = -1;
                selected_suspect_hf_id_ = -1;
            }
            ImGui::TextColored(palette.text_secondary, "  受害: %s · 指控: %s",
                               c.victim_name.empty() ? "-" : c.victim_name.c_str(),
                               c.accused_name.empty() ? "未知" : c.accused_name.c_str());
            if (!c.stolen_item_name.empty()) {
                ImGui::TextColored(palette.warning, "  涉案物: %s", c.stolen_item_name.c_str());
            }
            ImGui::Separator();
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f * scale);

    // 3) 右侧案件详情：证词审讯队列 + 定罪裁决
    if (ImGui::BeginChild("##M9JusticeDetail", ImVec2(0.0f, body_h), ImGuiChildFlags_Borders)) {
        if (sel_case == nullptr) {
            ImGui::TextColored(palette.text_secondary, "请在左侧选择一宗案件查看证词、传唤审讯或宣判定罪。");
        } else {
            const CrimeCaseEntry& c = *sel_case;
            const std::string crime_title = resolveTermText(c.crime_caption, c.crime_type_key, i18n, config.glossary_mode);
            ImGui::TextColored(palette.border_gold, "案件 #%d · %s (第%d年)",
                               static_cast<int>(c.crime_id), crime_title.c_str(), static_cast<int>(c.event_year));
            ImGui::Text("受害人: %s   |   被指控人: %s",
                        c.victim_name.empty() ? "-" : c.victim_name.c_str(),
                        c.accused_name.empty() ? "待查明" : c.accused_name.c_str());
            if (!c.stolen_item_name.empty()) {
                ImGui::TextColored(palette.warning, "失窃物品: %s", c.stolen_item_name.c_str());
            }
            ImGui::Separator();

            // 证人证词与审讯队列
            ImGui::TextColored(palette.border_gold, "证人证词与审讯队列 (%zu)", c.witnesses.size());
            if (c.witnesses.empty()) {
                ImGui::TextColored(palette.text_secondary, "暂无目击证人记录。");
            } else {
                for (size_t wi = 0; wi < c.witnesses.size(); ++wi) {
                    const CrimeWitnessEntry& w = c.witnesses[wi];
                    ImGui::PushID(w.witness_hf_id >= 0 ? w.witness_hf_id : static_cast<int>(100000 + wi));
                    bool drew_action = false;
                    if (w.already_interviewed) {
                        ImGui::TextColored(palette.healthy, "[已审讯]");
                        drew_action = true;
                    } else if (!c.sentenced && w.witness_hf_id >= 0) {
                        if (w.interrogation_queued) {
                            ImGui::TextColored(palette.border_gold, "[已排期]");
                            ImGui::SameLine(0.0f, 4.0f * scale);
                            if (ImGui::SmallButton("取消传唤##UnIntWit")) {
                                UiCommand cmd{};
                                cmd.type = CommandType::ScheduleInterrogation;
                                cmd.phase9.crime_id = c.crime_id;
                                cmd.phase9.target_hf_id = w.witness_hf_id;
                                cmd.phase9.queue_interrogation = false;
                                out_commands.push_back(std::move(cmd));
                            }
                            drew_action = true;
                        } else {
                            if (ImGui::SmallButton("传唤审讯##IntWit")) {
                                UiCommand cmd{};
                                cmd.type = CommandType::ScheduleInterrogation;
                                cmd.phase9.crime_id = c.crime_id;
                                cmd.phase9.target_hf_id = w.witness_hf_id;
                                cmd.phase9.queue_interrogation = true;
                                out_commands.push_back(std::move(cmd));
                            }
                            drew_action = true;
                        }
                    }
                    if (drew_action) {
                        ImGui::SameLine(0.0f, 6.0f * scale);
                    }
                    ImGui::Text("证人: %s (指认 %s · 第%d年)",
                                w.witness_name.c_str(),
                                w.accused_name.empty() ? "未知" : w.accused_name.c_str(),
                                static_cast<int>(w.reported_year));
                    ImGui::PopID();
                }
            }

            ImGui::Separator();

            // 定罪裁决区
            if (!c.sentenced) {
                ImGui::AlignTextToFramePadding();
            }
            ImGui::TextColored(palette.border_gold, "定罪裁决区");
            if (c.sentenced) {
                ImGui::TextColored(palette.healthy, "已宣判定罪: %s",
                                   c.convicted_name.empty() ? "罪犯" : c.convicted_name.c_str());
                if (!c.punishment_summary.empty()) {
                    ImGui::TextColored(palette.text_secondary, "判罚摘要: %s", c.punishment_summary.c_str());
                }
            } else {
                ImGui::SameLine(0.0f, 8.0f * scale);
                ImGui::SetNextItemWidth(std::min(220.0f * scale,
                                                 std::max(120.0f * scale, ImGui::GetContentRegionAvail().x - 28.0f * scale)));
                ImGui::InputTextWithHint("##M9SuspectSearch", "搜索嫌疑人(中/英/拼音)...",
                                         justice_suspect_search_.data(), justice_suspect_search_.size());
                if (justice_suspect_search_[0] != '\0') {
                    ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton("×##M9SusClear")) {
                        justice_suspect_search_[0] = '\0';
                    }
                }

                // 默认选中第一个被指控的嫌疑人（若有）
                bool selected_valid = false;
                for (const auto& s : c.suspect_options) {
                    if (s.unit_id == selected_suspect_unit_id_ && s.hf_id == selected_suspect_hf_id_ &&
                        (s.unit_id >= 0 || s.hf_id >= 0)) {
                        selected_valid = true;
                        break;
                    }
                }
                if (!selected_valid && !c.suspect_options.empty()) {
                    const CrimeSuspectOption* def_s = &c.suspect_options.front();
                    for (const auto& s : c.suspect_options) {
                        if (s.is_accused) {
                            def_s = &s;
                            break;
                        }
                    }
                    selected_suspect_unit_id_ = def_s->unit_id;
                    selected_suspect_hf_id_ = def_s->hf_id;
                    selected_valid = (def_s->unit_id >= 0 || def_s->hf_id >= 0);
                }

                const std::string_view q(justice_suspect_search_.data());
                filtered_suspects_.clear();
                filtered_suspects_.reserve(c.suspect_options.size());
                for (const auto& s : c.suspect_options) {
                    if (!q.empty()) {
                        const std::string prof = svToStr(i18n.translateTerm(s.raw_profession, config.glossary_mode));
                        if (!matchesTextOrPinyin(s.display_name, q) &&
                            !matchesTextOrPinyin(prof, q) &&
                            !matchesTextOrPinyin(s.raw_profession, q)) {
                            continue;
                        }
                    }
                    filtered_suspects_.push_back(&s);
                }
                std::stable_partition(filtered_suspects_.begin(), filtered_suspects_.end(),
                                      [](const CrimeSuspectOption* s) noexcept { return s->is_accused; });

                const float list_h = std::max(72.0f * scale, ImGui::GetContentRegionAvail().y - 36.0f * scale);
                if (ImGui::BeginChild("##M9SuspectList", ImVec2(0.0f, list_h), ImGuiChildFlags_Borders)) {
                    if (filtered_suspects_.empty()) {
                        ImGui::TextColored(palette.text_secondary, "无匹配嫌疑人。");
                    } else {
                        ImGuiListClipper clipper;
                        clipper.Begin(static_cast<int>(filtered_suspects_.size()));
                        while (clipper.Step()) {
                            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                                const CrimeSuspectOption& s = *filtered_suspects_[static_cast<size_t>(row)];
                                ImGui::PushID(s.hf_id >= 0 ? (200000 + s.hf_id) : (300000 + row));
                                bool drew_action = false;
                                if (s.already_interviewed) {
                                    ImGui::AlignTextToFramePadding();
                                    ImGui::TextColored(palette.healthy, "[已审讯]");
                                    drew_action = true;
                                } else if (s.hf_id >= 0) {
                                    if (s.interrogation_queued) {
                                        if (ImGui::SmallButton("取消传唤##UnIntSus")) {
                                            UiCommand cmd{};
                                            cmd.type = CommandType::ScheduleInterrogation;
                                            cmd.phase9.crime_id = c.crime_id;
                                            cmd.phase9.target_hf_id = s.hf_id;
                                            cmd.phase9.queue_interrogation = false;
                                            out_commands.push_back(std::move(cmd));
                                        }
                                        drew_action = true;
                                    } else {
                                        if (ImGui::SmallButton("传唤审讯##IntSus")) {
                                            UiCommand cmd{};
                                            cmd.type = CommandType::ScheduleInterrogation;
                                            cmd.phase9.crime_id = c.crime_id;
                                            cmd.phase9.target_hf_id = s.hf_id;
                                            cmd.phase9.queue_interrogation = true;
                                            out_commands.push_back(std::move(cmd));
                                        }
                                        drew_action = true;
                                    }
                                }
                                if (drew_action) {
                                    ImGui::SameLine(0.0f, 6.0f * scale);
                                }
                                const std::string prof = svToStr(i18n.translateTerm(s.raw_profession, config.glossary_mode));
                                const bool is_sel = (s.unit_id == selected_suspect_unit_id_ && s.hf_id == selected_suspect_hf_id_);
                                char slbl[160];
                                std::snprintf(slbl, sizeof(slbl), "%s (%s)%s##SusSel",
                                              s.display_name.c_str(),
                                              prof.c_str(),
                                              s.is_accused ? " [被指控]" : "");
                                if (ImGui::RadioButton(slbl, is_sel)) {
                                    selected_suspect_unit_id_ = s.unit_id;
                                    selected_suspect_hf_id_ = s.hf_id;
                                    selected_valid = true;
                                }
                                ImGui::PopID();
                            }
                        }
                    }
                }
                ImGui::EndChild();

                ImGui::Spacing();
                const char* convict_disable_reason = nullptr;
                if (!c.needs_trial) {
                    convict_disable_reason = "该案件当前不需要宣判定罪";
                } else if (!selected_valid) {
                    convict_disable_reason = "请先选择一名有效嫌疑人";
                }
                ImGui::BeginDisabled(convict_disable_reason != nullptr);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                if (ImGui::Button("宣判定罪##ConvictBtn")) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ConvictCrimeSuspect;
                    cmd.phase9.crime_id = c.crime_id;
                    cmd.phase9.unit_id = selected_suspect_unit_id_;
                    cmd.phase9.target_hf_id = selected_suspect_hf_id_;
                    out_commands.push_back(std::move(cmd));
                }
                ImGui::PopStyleColor();
                ImGui::EndDisabled();
                if (convict_disable_reason != nullptr &&
                    ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", convict_disable_reason);
                }
            }
        }
    }
    ImGui::EndChild();

    // 4) 底部在执行刑罚表
    if (ImGui::BeginChild("##M9JusticeSentences", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
        ImGui::TextColored(palette.border_gold, "在执行刑罚 (%zu)", jus.active_sentences.size());
        if (jus.active_sentences.empty()) {
            ImGui::TextColored(palette.text_secondary, "当前无在执行的杖责、锤击或监禁刑罚。");
        } else if (ImGui::BeginTable("##M9SentencesTable", 6,
                                     ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                     ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("犯人", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("执法官", ImGuiTableColumnFlags_WidthFixed, 150.0f * scale);
            ImGui::TableSetupColumn("剩余杖责", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableSetupColumn("剩余锤击", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
            ImGui::TableSetupColumn("剩余监禁", ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
            ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 64.0f * scale);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < jus.active_sentences.size(); ++i) {
                const ActiveSentenceEntry& s = jus.active_sentences[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(s.criminal_name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(s.officer_name.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", static_cast<int>(s.beating_strikes));
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%d", static_cast<int>(s.hammer_strikes));
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%d天", static_cast<int>(s.prison_days_remaining));
                ImGui::TableSetColumnIndex(5);
                if (WorldCoord{s.x, s.y, s.z}.valid()) {
                    if (ImGui::SmallButton("定位##SentLoc")) {
                        emitFocus(s.x, s.y, s.z, out_commands);
                    }
                } else {
                    ImGui::TextColored(palette.text_secondary, "-");
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

// ============================================================================
// 页签 5 — 传世神器 [H]
// ============================================================================

void M9CivicTradeLedgers::renderArtifactsTab(float scale,
                                             const Phase9LogsArtifactsSnapshot& la,
                                             const ModConfig& config,
                                             const I18nManager& i18n,
                                             const ThemePalette& palette,
                                             std::vector<UiCommand>& out_commands) {
    ImGui::SetNextItemWidth(std::min(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
    ImGui::InputTextWithHint("##M9ArtSearch", "搜索神器名/材质/作者(中/英/拼音)...",
                             artifact_search_.data(), artifact_search_.size());
    if (artifact_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M9ArtClear")) {
            artifact_search_[0] = '\0';
        }
    }

    auto filtBtn = [&](const char* lbl, ArtifactLocationFilter f) {
        ImGui::SameLine(0.0f, 6.0f * scale);
        int pushed = 0;
        pushPillColor(artifact_loc_filter_ == f, palette, pushed);
        if (ImGui::SmallButton(lbl)) {
            artifact_loc_filter_ = f;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    };
    filtBtn("全部##ArtFilt0", ArtifactLocationFilter::All);
    filtBtn("本塞在场##ArtFilt1", ArtifactLocationFilter::Local);
    filtBtn("流落外地##ArtFilt2", ArtifactLocationFilter::Remote);

    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::TextColored(palette.text_secondary, "在场神器: %d · 展示台: %zu",
                       static_cast<int>(la.local_artifact_count), la.pedestals.size());

    const std::string_view q(artifact_search_.data());
    filtered_artifacts_.clear();
    filtered_artifacts_.reserve(la.artifacts.size());
    for (const auto& art : la.artifacts) {
        if (artifact_loc_filter_ == ArtifactLocationFilter::Local && !art.on_local_map) continue;
        if (artifact_loc_filter_ == ArtifactLocationFilter::Remote && art.on_local_map) continue;
        const std::string desc_tr = svToStr(i18n.translateTerm(art.item_description, config.glossary_mode));
        if (!q.empty() &&
            !matchesTextOrPinyin(art.display_name, q) &&
            !matchesTextOrPinyin(desc_tr, q) &&
            !matchesTextOrPinyin(art.item_description, q) &&
            !matchesTextOrPinyin(art.creator_name, q) &&
            !matchesTextOrPinyin(art.holder_name, q) &&
            !matchesTextOrPinyin(art.remote_site_name, q)) {
            continue;
        }
        filtered_artifacts_.push_back(&art);
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##M9ArtifactsTable", 6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("神器真名", ImGuiTableColumnFlags_WidthFixed, 156.0f * scale);
        ImGui::TableSetupColumn("物品材质描述", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("创造者", ImGuiTableColumnFlags_WidthFixed, 128.0f * scale);
        ImGui::TableSetupColumn("估值", ImGuiTableColumnFlags_WidthFixed, 72.0f * scale);
        ImGui::TableSetupColumn("位置/持有人", ImGuiTableColumnFlags_WidthFixed, 175.0f * scale);
        ImGui::TableSetupColumn("展示台陈列", ImGuiTableColumnFlags_WidthFixed, 170.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_artifacts_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const ArtifactLedgerEntry& art = *filtered_artifacts_[static_cast<size_t>(row)];
                ImGui::PushID(art.artifact_id);
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(palette.border_gold, "%s", art.display_name.c_str());

                ImGui::TableSetColumnIndex(1);
                const std::string desc_tr = svToStr(i18n.translateTerm(art.item_description, config.glossary_mode));
                ImGui::TextUnformatted(desc_tr.c_str());

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(art.creator_name.c_str());

                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%d", static_cast<int>(art.value));

                ImGui::TableSetColumnIndex(4);
                if (art.on_local_map) {
                    if (!art.holder_name.empty()) {
                        ImGui::Text("持有: %s", art.holder_name.c_str());
                    } else if (!art.assigned_pedestal_name.empty()) {
                        ImGui::Text("展台: %s", art.assigned_pedestal_name.c_str());
                    } else {
                        ImGui::TextUnformatted("本要塞在场");
                    }
                    if (WorldCoord{art.x, art.y, art.z}.valid()) {
                        ImGui::SameLine(0.0f, 6.0f * scale);
                        if (ImGui::SmallButton("定位##ArtLoc")) {
                            emitFocus(art.x, art.y, art.z, out_commands);
                        }
                    }
                } else {
                    ImGui::TextColored(art.stolen_or_missing ? palette.crisis : palette.warning,
                                       "%s%s",
                                       art.stolen_or_missing ? "[外地被盗] " : "[流落外地] ",
                                       art.remote_site_name.empty() ? "未知据点" : art.remote_site_name.c_str());
                }

                ImGui::TableSetColumnIndex(5);
                if (art.on_local_map && art.item_id >= 0) {
                    const char* preview = art.assigned_pedestal_id >= 0
                        ? (art.assigned_pedestal_name.empty() ? "已绑定展示台" : art.assigned_pedestal_name.c_str())
                        : "不陈列/未绑定";
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                    if (ImGui::BeginCombo("##ArtPedCombo", preview)) {
                        if (ImGui::Selectable("不陈列/解绑##PedNone", art.assigned_pedestal_id < 0)) {
                            UiCommand cmd{};
                            cmd.type = CommandType::AssignArtifactPedestal;
                            cmd.phase9.artifact_item_id = art.item_id;
                            cmd.phase9.pedestal_building_id = -1;
                            out_commands.push_back(std::move(cmd));
                        }
                        for (const auto& p : la.pedestals) {
                            const bool sel = (p.building_id == art.assigned_pedestal_id);
                            char plbl[128];
                            std::snprintf(plbl, sizeof(plbl), "%s%s (已展%d)##Ped%d",
                                          p.display_name.c_str(),
                                          p.location_name.empty() ? "" : (" · " + p.location_name).c_str(),
                                          static_cast<int>(p.displayed_count),
                                          static_cast<int>(p.building_id));
                            if (ImGui::Selectable(plbl, sel)) {
                                UiCommand cmd{};
                                cmd.type = CommandType::AssignArtifactPedestal;
                                cmd.phase9.artifact_item_id = art.item_id;
                                cmd.phase9.pedestal_building_id = p.building_id;
                                out_commands.push_back(std::move(cmd));
                            }
                            if (sel) {
                                ImGui::SetItemDefaultFocus();
                            }
                        }
                        ImGui::EndCombo();
                    }
                } else {
                    ImGui::TextColored(palette.text_secondary, "-");
                }

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

// ============================================================================
// 页签 6 — 战报日志 [L]
// ============================================================================

void M9CivicTradeLedgers::renderLogsTab(float scale,
                                        const Phase9LogsArtifactsSnapshot& la,
                                        const ModConfig& config,
                                        const I18nManager& i18n,
                                        const ThemePalette& palette,
                                        std::vector<UiCommand>& out_commands) {
    // 分类筛选胶囊
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(kLogCategories)); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
        int pushed = 0;
        pushPillColor(log_cat_idx_ == i, palette, pushed);
        char lbl[48];
        std::snprintf(lbl, sizeof(lbl), "%s##LogCat%d", kLogCategories[i].label, static_cast<int>(i));
        if (ImGui::SmallButton(lbl)) {
            log_cat_idx_ = i;
        }
        if (pushed > 0) ImGui::PopStyleColor(pushed);
    }

    ImGui::SameLine(0.0f, 10.0f * scale);
    ImGui::SetNextItemWidth(std::min(240.0f * scale, ImGui::GetContentRegionAvail().x * 0.35f));
    ImGui::InputTextWithHint("##M9LogSearch", "检索战报与通告(中/英/拼音)...",
                             log_search_.data(), log_search_.size());
    if (log_search_[0] != '\0') {
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("×##M9LogClear")) {
            log_search_[0] = '\0';
        }
    }

    ImGui::SameLine(0.0f, 8.0f * scale);
    ImGui::Checkbox("仅看可定位事件##LogOnlyLoc", &log_only_locatable_);

    const std::string_view q(log_search_.data());
    const std::string_view cat_key(kLogCategories[std::clamp<int32_t>(log_cat_idx_, 0, static_cast<int32_t>(std::size(kLogCategories)) - 1)].key);

    filtered_reports_.clear();
    filtered_reports_.reserve(la.reports.size());
    for (const auto& r : la.reports) {
        if (!cat_key.empty() && r.category_key != cat_key) {
            continue;
        }
        const bool has_p1 = WorldCoord{r.pos_x, r.pos_y, r.pos_z}.valid();
        const bool has_p2 = WorldCoord{r.pos2_x, r.pos2_y, r.pos2_z}.valid();
        if (log_only_locatable_ && !has_p1 && !has_p2) {
            continue;
        }
        const std::string text_tr = svToStr(i18n.translateTerm(r.raw_text, config.glossary_mode));
        const char* cat_zh = logCategoryLabel(r.category_key);
        if (!q.empty() &&
            !matchesTextOrPinyin(text_tr, q) &&
            !matchesTextOrPinyin(r.raw_text, q) &&
            !matchesTextOrPinyin(r.type_key, q) &&
            !matchesTextOrPinyin(cat_zh, q)) {
            continue;
        }
        filtered_reports_.push_back(&r);
    }

    ImGui::TextColored(palette.text_secondary, "日志条数: %zu / %zu · 战斗报告: %d",
                       filtered_reports_.size(), la.reports.size(), static_cast<int>(la.combat_report_count));

    if (ImGui::BeginTable("##M9LogsTable", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("年份", ImGuiTableColumnFlags_WidthFixed, 76.0f * scale);
        ImGui::TableSetupColumn("分类", ImGuiTableColumnFlags_WidthFixed, 84.0f * scale);
        ImGui::TableSetupColumn("事件内容", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("定位", ImGuiTableColumnFlags_WidthFixed, 104.0f * scale);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_reports_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const LogReportEntry& r = *filtered_reports_[static_cast<size_t>(row)];
                ImGui::PushID(r.report_id >= 0 ? r.report_id : row);
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                ImGui::Text("[第%d年]", static_cast<int>(r.year));

                ImGui::TableSetColumnIndex(1);
                ImVec2 psz{};
                drawStatusPill(ImGui::GetWindowDrawList(),
                               ImGui::GetCursorScreenPos(),
                               logCategoryLabel(r.category_key),
                               logCategoryColor(r.category_key, palette),
                               palette,
                               scale,
                               &psz);
                ImGui::Dummy(psz);

                ImGui::TableSetColumnIndex(2);
                const std::string text_tr = svToStr(i18n.translateTerm(r.raw_text, config.glossary_mode));
                ImGui::TextUnformatted(text_tr.c_str());
                if (r.repeat_count > 1) {
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    ImGui::TextColored(palette.border_gold, "×%d", static_cast<int>(r.repeat_count));
                }

                ImGui::TableSetColumnIndex(3);
                const bool has_p1 = WorldCoord{r.pos_x, r.pos_y, r.pos_z}.valid();
                const bool has_p2 = WorldCoord{r.pos2_x, r.pos2_y, r.pos2_z}.valid();
                if (has_p1) {
                    if (ImGui::SmallButton("定位##LogPos1")) {
                        emitFocus(r.pos_x, r.pos_y, r.pos_z, out_commands);
                    }
                }
                if (has_p2) {
                    if (has_p1) ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton("对端##LogPos2")) {
                        emitFocus(r.pos2_x, r.pos2_y, r.pos2_z, out_commands);
                    }
                }
                if (!has_p1 && !has_p2) {
                    ImGui::TextColored(palette.text_secondary, "-");
                }

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

} // namespace modern_ui
