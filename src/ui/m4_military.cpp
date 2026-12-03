#include "m4_military.h"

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

constexpr ImGuiWindowFlags kMilitaryWindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing;

constexpr ImGuiTableFlags kRegimeTableFlags =
    ImGuiTableFlags_Borders |
    ImGuiTableFlags_RowBg |
    ImGuiTableFlags_ScrollX |
    ImGuiTableFlags_ScrollY |
    ImGuiTableFlags_SizingFixedFit |
    ImGuiTableFlags_NoHostExtendX;

constexpr ImGuiTableFlags kEquipTableFlags =
    ImGuiTableFlags_Borders |
    ImGuiTableFlags_RowBg |
    ImGuiTableFlags_ScrollX |
    ImGuiTableFlags_ScrollY |
    ImGuiTableFlags_SizingFixedFit |
    ImGuiTableFlags_NoHostExtendX;

constexpr std::array<const char*, kSquadMonthCount> kDwarfMonthKeys = {
    "Granite", "Slate", "Felsite",
    "Hematite", "Malachite", "Galena",
    "Limestone", "Sandstone", "Timber",
    "Moonstone", "Opal", "Obsidian",
};

const char* equipSlotLabel(size_t idx, bool en) noexcept {
    static constexpr std::array<const char*, kEquipSlotCount> kZh = {
        "武器", "盾牌", "头盔", "胸甲", "护腿",
        "护手", "战靴", "箭袋", "背包", "水壶",
    };
    static constexpr std::array<const char*, kEquipSlotCount> kEn = {
        "Weapon", "Shield", "Helm", "Armor", "Legs",
        "Gloves", "Boots", "Quiver", "Pack", "Flask",
    };
    if (idx >= kEquipSlotCount) {
        return uiText(en, "装备", "Gear");
    }
    return uiText(en, kZh[idx], kEn[idx]);
}

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

ImU32 stressDotColor(uint8_t tier, const ThemePalette& palette) noexcept {
    switch (tier) {
        case 0: return palette.col_healthy;
        case 1: return palette.col_info;
        case 2: return palette.col_warning;
        case 3: return palette.col_crisis;
        default: return palette.col_info;
    }
}

const char* dutyShortLabel(ScheduleDutyType duty, bool en) noexcept {
    switch (duty) {
        case ScheduleDutyType::OffDuty:      return uiText(en, "休整", "Off");
        case ScheduleDutyType::Train:        return uiText(en, "训练", "Train");
        case ScheduleDutyType::DefendBurrow: return uiText(en, "驻守", "Defend");
        case ScheduleDutyType::PatrolRoute:  return uiText(en, "巡逻", "Patrol");
        case ScheduleDutyType::ReadyStandby: return uiText(en, "战备", "Ready");
        case ScheduleDutyType::CustomOther:  return uiText(en, "复合", "Custom");
    }
    return uiText(en, "休整", "Off");
}

const char* dutyFullLabel(ScheduleDutyType duty, bool en) noexcept {
    switch (duty) {
        case ScheduleDutyType::OffDuty:      return uiText(en, "休整待命 (便装)", "Off Duty (Civilian)");
        case ScheduleDutyType::Train:        return uiText(en, "兵营训练 (军装)", "Barracks Training (Uniform)");
        case ScheduleDutyType::DefendBurrow: return uiText(en, "驻守防区 (军装)", "Defend Burrow (Uniform)");
        case ScheduleDutyType::PatrolRoute:  return uiText(en, "路线巡逻 (军装)", "Patrol Route (Uniform)");
        case ScheduleDutyType::ReadyStandby: return uiText(en, "战备执勤 (军装待命)", "Ready / Standby (Uniform)");
        case ScheduleDutyType::CustomOther:  return uiText(en, "原版复合命令", "Vanilla Custom Orders");
    }
    return uiText(en, "休整待命", "Off Duty");
}

ImVec4 dutyAccentVec(ScheduleDutyType duty, const ThemePalette& palette) noexcept {
    switch (duty) {
        case ScheduleDutyType::OffDuty:
            return ImVec4(palette.text_secondary.x * 0.55f,
                          palette.text_secondary.y * 0.55f,
                          palette.text_secondary.z * 0.55f,
                          1.0f);
        case ScheduleDutyType::Train:
            return palette.healthy;
        case ScheduleDutyType::DefendBurrow:
            return palette.info;
        case ScheduleDutyType::PatrolRoute:
            return ImVec4(0.37f, 0.25f, 0.49f, 1.0f); // 古籍矿物紫靛 (#5E407D)
        case ScheduleDutyType::ReadyStandby:
            return palette.warning;
        case ScheduleDutyType::CustomOther:
            return palette.accent_primary;
    }
    return palette.text_secondary;
}

ImU32 seasonBandColor(int32_t month) noexcept {
    if (month < 3) {
        return IM_COL32(46, 104, 62, 235);  // 春：松烟绿
    }
    if (month < 6) {
        return IM_COL32(166, 110, 34, 235); // 夏：赭金
    }
    if (month < 9) {
        return IM_COL32(150, 62, 40, 235);  // 秋：红褐
    }
    return IM_COL32(44, 82, 118, 235);      // 冬：普鲁士蓝
}

const char* seasonShortName(int32_t month, bool en) noexcept {
    if (month < 3) return uiText(en, "春", "Spr");
    if (month < 6) return uiText(en, "夏", "Sum");
    if (month < 9) return uiText(en, "秋", "Aut");
    return uiText(en, "冬", "Win");
}

IconId seasonIconForMonth(int32_t month) noexcept {
    if (month < 3) return IconId::SeasonSpring;
    if (month < 6) return IconId::SeasonSummer;
    if (month < 9) return IconId::SeasonAutumn;
    return IconId::SeasonWinter;
}

ItemZoneSpriteId dutySpriteForType(ScheduleDutyType duty) noexcept {
    switch (duty) {
        case ScheduleDutyType::OffDuty:      return ItemZoneSpriteId::DutyOff;
        case ScheduleDutyType::Train:        return ItemZoneSpriteId::DutyTrain;
        case ScheduleDutyType::DefendBurrow: return ItemZoneSpriteId::DutyDefend;
        case ScheduleDutyType::PatrolRoute:  return ItemZoneSpriteId::DutyPatrol;
        case ScheduleDutyType::ReadyStandby: return ItemZoneSpriteId::DutyReady;
        case ScheduleDutyType::CustomOther:  return ItemZoneSpriteId::DutyReady;
    }
    return ItemZoneSpriteId::DutyOff;
}

inline char asciiLowerM4(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsCIM4(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (haystack.size() < needle.size()) {
        return false;
    }
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needle.size() && asciiLowerM4(haystack[i + j]) == asciiLowerM4(needle[j])) {
            ++j;
        }
        if (j == needle.size()) {
            return true;
        }
    }
    return false;
}

PortraitSpriteId resolveSoldierPortrait(const SoldierEquipRow& row, const SquadSnapshot& sq) noexcept {
    const auto& quiver = row.slots[static_cast<size_t>(EquipSlotKind::Quiver)];
    if (quiver.state != EquipSlotState::Unspecified || quiver.required_count > 0) {
        return PortraitSpriteId::DwarfMarksmanM;
    }
    const auto& wep = row.slots[static_cast<size_t>(EquipSlotKind::Weapon)];
    auto hasRanged = [](std::string_view s) noexcept -> bool {
        return containsCIM4(s, "crossbow") || containsCIM4(s, "bow") ||
               containsCIM4(s, "marks") || containsCIM4(s, "archer") ||
               containsCIM4(s, "弩") || containsCIM4(s, "弓");
    };
    if (hasRanged(wep.spec_summary) || hasRanged(wep.item_summary) || hasRanged(row.current_job)) {
        return PortraitSpriteId::DwarfMarksmanM;
    }
    if (sq.ammo.total_quota > 0 && wep.state == EquipSlotState::Unspecified) {
        return PortraitSpriteId::DwarfMarksmanM;
    }
    return PortraitSpriteId::DwarfSoldierMeleeM;
}

float calcFilterChipWidthM4(const char* label, bool has_icon, float scale) {
    const char* text = (label != nullptr) ? label : "";
    const float icon_sz = 13.0f * scale;
    const float gap = (has_icon && text[0] != '\0') ? (5.0f * scale) : 0.0f;
    const float pad_x = 10.0f * scale;
    return pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + ImGui::CalcTextSize(text).x;
}

void flowSameLineM4(float next_item_w, float spacing) {
    const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float rem = win_right - ImGui::GetItemRectMax().x;
    if (rem >= next_item_w + spacing) {
        ImGui::SameLine(0.0f, spacing);
    }
}

std::string findBurrowName(const MilitarySnapshot& mil,
                           int32_t burrow_id,
                           const I18nManager& i18n,
                           GlossaryMode mode) {
    const bool en = i18n.isEnglishUi();
    for (const auto& b : mil.burrows) {
        if (b.burrow_id == burrow_id) {
            if (!b.display_name.empty()) {
                return svToStr(i18n.translateTerm(b.display_name, mode));
            }
            return std::string(uiText(en, "防区 #", "Burrow #")) + std::to_string(b.burrow_id);
        }
    }
    return burrow_id >= 0
        ? (std::string(uiText(en, "防区 #", "Burrow #")) + std::to_string(burrow_id))
        : std::string(uiText(en, "未指定防区", "No Burrow"));
}

std::string findRouteName(const MilitarySnapshot& mil,
                          int32_t route_id,
                          const I18nManager& i18n,
                          GlossaryMode mode) {
    const bool en = i18n.isEnglishUi();
    for (const auto& r : mil.patrol_routes) {
        if (r.route_id == route_id) {
            if (!r.display_name.empty()) {
                return svToStr(i18n.translateTerm(r.display_name, mode));
            }
            return std::string(uiText(en, "路线 #", "Route #")) + std::to_string(r.route_id);
        }
    }
    return route_id >= 0
        ? (std::string(uiText(en, "路线 #", "Route #")) + std::to_string(route_id))
        : std::string(uiText(en, "未指定路线", "No Route"));
}

std::string routineDisplayName(const MilitarySnapshot& mil,
                               int32_t routine_idx,
                               const I18nManager& i18n,
                               GlossaryMode mode) {
    if (routine_idx >= 0 && static_cast<size_t>(routine_idx) < mil.routine_names.size()) {
        const std::string& raw = mil.routine_names[static_cast<size_t>(routine_idx)];
        if (!raw.empty()) {
            return svToStr(i18n.translateTerm(raw, mode));
        }
    }
    return std::string(uiText(i18n, "班次 ", "Routine ")) + std::to_string(routine_idx + 1);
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

void M4Military::setOpen(bool open) {
    if (open_ == open) {
        return;
    }
    if (!open) {
        cancelBrush();
        open_slot_menu_ = false;
    }
    open_ = open;
}

void M4Military::resetSessionState() noexcept {
    cancelBrush();
    clearOptimisticState();
    selected_squad_id_ = -1;
    selected_burrow_id_ = -1;
    selected_route_id_ = -1;
    squad_edit_routine_.clear();
    open_slot_menu_ = false;
    show_replenish_banner_ = false;
    replenish_banner_text_.clear();
    replenish_banner_expire_ = 0.0;
}

void M4Military::syncOptimisticGeneration(uint64_t generation) {
    if (optimistic_gen_ != generation) {
        clearOptimisticState();
        optimistic_gen_ = generation;
    }
}

void M4Military::clearOptimisticState() noexcept {
    pending_cur_routine_.clear();
    pending_month_cells_.clear();
    pending_replenish_keys_.clear();
}

void M4Military::cancelBrush() noexcept {
    brush_active_ = false;
    brush_squad_id_ = -1;
    brush_routine_idx_ = 0;
    brush_last_month_ = -1;
    brush_months_mask_ = 0;
}

int32_t M4Military::effectiveCurRoutine(const SquadSnapshot& sq) const noexcept {
    if (auto it = pending_cur_routine_.find(sq.squad_id); it != pending_cur_routine_.end()) {
        return it->second;
    }
    return sq.cur_routine_idx;
}

int32_t M4Military::getEditRoutine(const SquadSnapshot& sq, int32_t routine_count) const noexcept {
    if (routine_count <= 0) {
        return 0;
    }
    int32_t idx = effectiveCurRoutine(sq);
    if (auto it = squad_edit_routine_.find(sq.squad_id); it != squad_edit_routine_.end()) {
        idx = it->second;
    }
    return std::clamp(idx, 0, routine_count - 1);
}

SquadMonthCell M4Military::effectiveMonthCell(const SquadSnapshot& sq,
                                              int32_t routine_idx,
                                              int32_t month) const {
    SquadMonthCell cell{};
    if (routine_idx >= 0 &&
        static_cast<size_t>(routine_idx) < sq.routine_months.size() &&
        month >= 0 &&
        static_cast<size_t>(month) < kSquadMonthCount) {
        cell = sq.routine_months[static_cast<size_t>(routine_idx)][static_cast<size_t>(month)];
    }

    const uint64_t key = makeScheduleKey(sq.squad_id, routine_idx, month);
    if (auto it = pending_month_cells_.find(key); it != pending_month_cells_.end()) {
        cell.duty = it->second.duty;
        cell.min_count = it->second.min_count;
        cell.primary_target_id = it->second.target_id;
        cell.wear_uniform_always = (cell.duty != ScheduleDutyType::OffDuty);
        cell.summary.clear();
    }
    return cell;
}

void M4Military::emitReplenishOrder(int32_t squad_id,
                                    int32_t unit_id,
                                    int32_t slot_kind,
                                    const std::string& feedback_desc,
                                    std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::EnqueueMissingEquipOrders;
    cmd.squad_id = squad_id;
    cmd.equip_unit_id = unit_id;
    cmd.equip_slot_kind = slot_kind;
    out_commands.push_back(std::move(cmd));

    pending_replenish_keys_.insert(makeEquipOrderKey(squad_id, unit_id, slot_kind));
    show_replenish_banner_ = true;
    replenish_banner_text_ = feedback_desc;
    replenish_banner_expire_ = ImGui::GetTime() + 12.0;
}

void M4Military::renderScheduleRegimeView(float scale,
                                          const FortressSnapshot& snapshot,
                                          const MilitarySnapshot& mil,
                                          const ModConfig& config,
                                          const I18nManager& i18n,
                                          const FontManager& fonts,
                                          const ThemePalette& palette,
                                          const IconAtlas* icons,
                                          std::vector<UiCommand>& out_commands) {
    (void)fonts;
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    // 同步防区与巡逻路线默认选中项
    auto findBurrow = [&](int32_t id) -> bool {
        for (const auto& b : mil.burrows) {
            if (b.burrow_id == id) return true;
        }
        return false;
    };
    auto findRoute = [&](int32_t id) -> bool {
        for (const auto& r : mil.patrol_routes) {
            if (r.route_id == id) return true;
        }
        return false;
    };
    if (mil.burrows.empty()) {
        selected_burrow_id_ = -1;
    } else if (!findBurrow(selected_burrow_id_)) {
        selected_burrow_id_ = mil.burrows.front().burrow_id;
    }
    if (mil.patrol_routes.empty()) {
        selected_route_id_ = -1;
    } else if (!findRoute(selected_route_id_)) {
        selected_route_id_ = mil.patrol_routes.front().route_id;
    }

    // 1) 排班画笔工具栏（带 DutyOff..DutyReady 图标画笔芯片 + 流式自动换行，绝不越界）
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.surface_container);
    if (ImGui::BeginChild("##M4BrushBar",
                          ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "排班画笔:", "Schedule Brush:"));

        auto brushButton = [&](const char* label,
                               ScheduleDutyType duty,
                               bool disabled,
                               const char* disabled_tip) {
            const float icon_sz = (icons != nullptr) ? (15.0f * scale) : 0.0f;
            const float icon_gap = (icons != nullptr) ? (5.0f * scale) : 0.0f;
            const ImVec2 txt_sz = ImGui::CalcTextSize(label);
            const float pad_x = 9.0f * scale;
            const float chip_w = pad_x * 2.0f + icon_sz + icon_gap + txt_sz.x;
            const float chip_h = 24.0f * scale;

            flowSameLineM4(chip_w, 5.0f * scale);

            const bool active = (brush_duty_ == duty);
            const ImVec4 ac = dutyAccentVec(duty, palette);
            ImGui::BeginDisabled(disabled);
            const bool clicked = ImGui::InvisibleButton(label, ImVec2(chip_w, chip_h));
            const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            if (clicked && !disabled) {
                brush_duty_ = duty;
            }

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float rounding = palette.radius_chip;
            const ImU32 fill_col = active
                ? ImGui::ColorConvertFloat4ToU32(
                      ImVec4(ac.x * 0.34f + palette.surface_container.x * 0.66f,
                             ac.y * 0.34f + palette.surface_container.y * 0.66f,
                             ac.z * 0.34f + palette.surface_container.z * 0.66f,
                             1.0f))
                : (hovered && !disabled ? palette.col_surface_high : palette.col_surface_low);
            const ImU32 rim_col = active
                ? ImGui::ColorConvertFloat4ToU32(ac)
                : (hovered && !disabled ? palette.col_outline_strong : palette.col_outline_subtle);
            dl->AddRectFilled(p0, p1, fill_col, rounding);
            dl->AddRect(p0, p1, rim_col, rounding, 0, active ? 1.5f : 1.0f);
            if (active) {
                dl->AddRectFilled(ImVec2(p0.x + 1.5f, p1.y - 2.0f * scale),
                                  ImVec2(p1.x - 1.5f, p1.y - 0.5f),
                                  ImGui::ColorConvertFloat4ToU32(ac),
                                  0.0f);
            }

            float cx = p0.x + pad_x;
            const float cy = (p0.y + p1.y) * 0.5f;
            if (icons != nullptr) {
                const ImU32 tint = disabled ? IM_COL32(255, 255, 255, 115) : IM_COL32_WHITE;
                icons->drawItemZoneIcon(dl,
                                        dutySpriteForType(duty),
                                        ImVec2(cx, cy - icon_sz * 0.5f),
                                        ImVec2(cx + icon_sz, cy + icon_sz * 0.5f),
                                        tint);
                cx += icon_sz + icon_gap;
            }
            const ImU32 text_col = disabled ? palette.col_text_tertiary : palette.col_text_primary;
            dl->AddText(ImVec2(cx, cy - txt_sz.y * 0.5f), text_col, label);
            ImGui::EndDisabled();

            if (hovered) {
                if (disabled && disabled_tip != nullptr) {
                    ImGui::SetTooltip("%s", disabled_tip);
                } else {
                    ImGui::SetTooltip(uiText(en,
                                             "%s — 选择后在下方 1..12 月格子左键单击或横向拖拽连刷",
                                             "%s — Click or drag across months 1..12 below to paint"),
                                      dutyFullLabel(duty, en));
                }
            }
        };

        brushButton(uiText(en, "休整", "Off Duty"), ScheduleDutyType::OffDuty, false, nullptr);
        brushButton(uiText(en, "训练", "Train"), ScheduleDutyType::Train, false, nullptr);
        brushButton(uiText(en, "驻守防区", "Defend Burrow"),
                    ScheduleDutyType::DefendBurrow,
                    mil.burrows.empty(),
                    uiText(en,
                           "当前要塞尚未划定防区（Burrow），请先在原版界面的防区工具中创建防区",
                           "No burrows defined yet. Create a burrow first."));
        brushButton(uiText(en, "路线巡逻", "Patrol Route"),
                    ScheduleDutyType::PatrolRoute,
                    mil.patrol_routes.empty(),
                    uiText(en,
                           "当前要塞尚未划定巡逻路线（Patrol Route），请先在原版中创建路线",
                           "No patrol routes defined yet. Create a patrol route first."));
        brushButton(uiText(en, "战备执勤", "Ready / Standby"), ScheduleDutyType::ReadyStandby, false, nullptr);

        // 若所选画笔依赖的防区或路线已不存在，自动退回训练避免悬空
        if (brush_duty_ == ScheduleDutyType::DefendBurrow && mil.burrows.empty()) {
            brush_duty_ = ScheduleDutyType::Train;
        }
        if (brush_duty_ == ScheduleDutyType::PatrolRoute && mil.patrol_routes.empty()) {
            brush_duty_ = ScheduleDutyType::Train;
        }

        // 联动目标选择（防区 / 巡逻路线，流式换行）
        if (brush_duty_ == ScheduleDutyType::DefendBurrow) {
            const char* b_lbl = uiText(en, "目标防区:", "Burrow:");
            const float bw = ImGui::CalcTextSize(b_lbl).x + 140.0f * scale;
            flowSameLineM4(bw, 10.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", b_lbl);
            ImGui::SameLine(0.0f, 4.0f * scale);
            const std::string cur_b = findBurrowName(mil, selected_burrow_id_, i18n, eff_mode);
            ImGui::SetNextItemWidth(135.0f * scale);
            if (ImGui::BeginCombo("##BurrowCombo", cur_b.c_str())) {
                for (const auto& b : mil.burrows) {
                    const std::string lbl = b.display_name.empty()
                        ? (std::string(uiText(en, "防区 #", "Burrow #")) + std::to_string(b.burrow_id))
                        : svToStr(i18n.translateTerm(b.display_name, eff_mode));
                    const bool sel = (b.burrow_id == selected_burrow_id_);
                    if (ImGui::Selectable((lbl + "##B" + std::to_string(b.burrow_id)).c_str(), sel)) {
                        selected_burrow_id_ = b.burrow_id;
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        } else if (brush_duty_ == ScheduleDutyType::PatrolRoute) {
            const char* r_lbl = uiText(en, "巡逻路线:", "Route:");
            const float rw = ImGui::CalcTextSize(r_lbl).x + 140.0f * scale;
            flowSameLineM4(rw, 10.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", r_lbl);
            ImGui::SameLine(0.0f, 4.0f * scale);
            const std::string cur_r = findRouteName(mil, selected_route_id_, i18n, eff_mode);
            ImGui::SetNextItemWidth(135.0f * scale);
            if (ImGui::BeginCombo("##RouteCombo", cur_r.c_str())) {
                for (const auto& r : mil.patrol_routes) {
                    const std::string lbl = r.display_name.empty()
                        ? (std::string(uiText(en, "路线 #", "Route #")) + std::to_string(r.route_id))
                        : svToStr(i18n.translateTerm(r.display_name, eff_mode));
                    const bool sel = (r.route_id == selected_route_id_);
                    if (ImGui::Selectable((lbl + "##R" + std::to_string(r.route_id)).c_str(), sel)) {
                        selected_route_id_ = r.route_id;
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }

        // 最小在岗人数（1..10，流式换行）
        if (brush_duty_ == ScheduleDutyType::Train ||
            brush_duty_ == ScheduleDutyType::DefendBurrow ||
            brush_duty_ == ScheduleDutyType::PatrolRoute) {
            const char* min_lbl = uiText(en, "最少在岗:", "Min On-Duty:");
            const float min_group_w = ImGui::CalcTextSize(min_lbl).x + 84.0f * scale;
            flowSameLineM4(min_group_w, 10.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", min_lbl);
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (ImGui::SmallButton("-##MinCnt")) {
                brush_min_count_ = std::max(1, brush_min_count_ - 1);
            }
            ImGui::SameLine(0.0f, 4.0f * scale);
            ImGui::TextColored(palette.text_primary, uiText(en, "%d人", "%d"), brush_min_count_);
            ImGui::SameLine(0.0f, 4.0f * scale);
            if (ImGui::SmallButton("+##MinCnt")) {
                brush_min_count_ = std::min(10, brush_min_count_ + 1);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "执行训练/驻守/巡逻时至少在岗的士兵数 (1..10)",
                                               "Minimum soldiers required on duty for Train/Defend/Patrol (1..10)"));
            }
        }

        const char* tip_txt = uiText(en, "左键单击或横向拖拽涂刷 · 右键取消", "Click or drag to paint · Right-click cancel");
        const float tip_w = ImGui::CalcTextSize(tip_txt).x;
        const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        if (win_right - ImGui::GetItemRectMax().x >= tip_w + 16.0f * scale) {
            ImGui::SameLine(0.0f, 12.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", tip_txt);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // 2) 12月排班涂刷网格
    const float table_avail_w = ImGui::GetContentRegionAvail().x;
    const float header_col_w = std::clamp(236.0f * scale, 195.0f * scale, 280.0f * scale);
    const float month_col_w = std::max(60.0f * scale,
                                       (table_avail_w - header_col_w - ImGui::GetStyle().ScrollbarSize - 10.0f * scale) /
                                           static_cast<float>(kSquadMonthCount));

    const int32_t cur_game_month = std::clamp(snapshot.calendar.month, 0, static_cast<int32_t>(kSquadMonthCount) - 1);
    const bool can_brush_cur_duty =
        (brush_duty_ != ScheduleDutyType::DefendBurrow || selected_burrow_id_ >= 0) &&
        (brush_duty_ != ScheduleDutyType::PatrolRoute || selected_route_id_ >= 0);

    // 预统计每月激活班次执勤军团数（用于底部覆盖行与防务空窗期预警）
    std::array<int32_t, kSquadMonthCount> active_duty_per_month{};
    for (const auto& sq : mil.squads) {
        const int32_t rcount = static_cast<int32_t>(sq.routine_months.size());
        if (rcount <= 0) continue;
        const int32_t act_r = std::clamp(effectiveCurRoutine(sq), 0, rcount - 1);
        for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
            const SquadMonthCell c = effectiveMonthCell(sq, act_r, m);
            if (c.duty != ScheduleDutyType::OffDuty) {
                ++active_duty_per_month[static_cast<size_t>(m)];
            }
        }
    }

    const float regime_avail_y = ImGui::GetContentRegionAvail().y;
    const float regime_table_h = std::max(190.0f * scale, regime_avail_y - 2.0f * scale);
    const ImVec2 win_pos = ImGui::GetWindowPos();
    const ImVec2 win_size = ImGui::GetWindowSize();
    const float win_pad_y = ImGui::GetStyle().WindowPadding.y;
    const float table_top_y = ImGui::GetCursorScreenPos().y;
    const float table_vis_h = std::max(
        0.0f,
        std::min(table_top_y + regime_table_h, win_pos.y + win_size.y - win_pad_y) -
            std::max(table_top_y, win_pos.y + win_pad_y));
    const bool freeze_header = (table_vis_h >= 38.0f * scale + 56.0f * scale);

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(3.0f * scale, 4.0f * scale));
    if (ImGui::BeginTable("##M4RegimeGrid", 1 + static_cast<int>(kSquadMonthCount), kRegimeTableFlags, ImVec2(0.0f, regime_table_h))) {
        ImGui::TableSetupScrollFreeze(1, freeze_header ? 1 : 0);
        ImGui::TableSetupColumn(uiText(en, "本要塞军团 / 班次控制", "Fortress Squads / Routines"), ImGuiTableColumnFlags_WidthFixed, header_col_w);
        for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
            char col_id[32];
            std::snprintf(col_id, sizeof(col_id), "##MonthCol%d", m);
            ImGui::TableSetupColumn(col_id, ImGuiTableColumnFlags_WidthFixed, month_col_w);
        }

        // 自定义春夏秋冬四色带列头
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, 38.0f * scale);
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.accent_primary,
                           uiText(en, "军团 (%zu) · 激活/编辑班次", "Squads (%zu) · Active / Edit"),
                           mil.squads.size());

        for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
            ImGui::TableSetColumnIndex(1 + m);
            const ImVec2 cell_p0 = ImGui::GetCursorScreenPos();
            const float cw = ImGui::GetContentRegionAvail().x;
            const float ch = 34.0f * scale;
            const bool is_cur_m = (m == cur_game_month);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 season_col = seasonBandColor(m);
            // 顶部四季色带
            dl->AddRectFilled(ImVec2(cell_p0.x, cell_p0.y),
                              ImVec2(cell_p0.x + cw, cell_p0.y + 4.0f * scale),
                              season_col,
                              1.5f * scale,
                              ImDrawFlags_RoundCornersTop);
            if (is_cur_m) {
                dl->AddRectFilled(ImVec2(cell_p0.x, cell_p0.y + 4.0f * scale),
                                  ImVec2(cell_p0.x + cw, cell_p0.y + ch),
                                  ImGui::ColorConvertFloat4ToU32(
                                      ImVec4(palette.accent_primary.x, palette.accent_primary.y, palette.accent_primary.z, 0.24f)),
                                  2.0f * scale);
                dl->AddRect(ImVec2(cell_p0.x, cell_p0.y),
                            ImVec2(cell_p0.x + cw, cell_p0.y + ch),
                            palette.col_accent_primary,
                            2.0f * scale,
                            0,
                            1.5f);
            }

            char top_lbl[32];
            std::snprintf(top_lbl, sizeof(top_lbl), uiText(en, "%s %d月%s", "%s M%d%s"),
                          seasonShortName(m, en), m + 1, is_cur_m ? "*" : "");
            const std::string m_name = svToStr(i18n.translateTerm(kDwarfMonthKeys[static_cast<size_t>(m)], eff_mode));

            const ImVec2 t1_sz = ImGui::CalcTextSize(top_lbl);
            const float s_isz = (icons != nullptr) ? (12.0f * scale) : 0.0f;
            const float s_gap = (icons != nullptr) ? (3.0f * scale) : 0.0f;
            const float top_total_w = s_isz + s_gap + t1_sz.x;
            const float top_x0 = cell_p0.x + std::max(2.0f, (cw - top_total_w) * 0.5f);
            const float top_y0 = cell_p0.y + 5.0f * scale;
            if (icons != nullptr) {
                const float iy = top_y0 + (t1_sz.y - s_isz) * 0.5f;
                icons->drawIcon(dl,
                                seasonIconForMonth(m),
                                ImVec2(top_x0, iy),
                                ImVec2(top_x0 + s_isz, iy + s_isz),
                                season_col);
            }
            dl->AddText(ImVec2(top_x0 + s_isz + s_gap, top_y0),
                        is_cur_m ? palette.col_accent_primary : palette.col_text_primary,
                        top_lbl);

            dl->PushClipRect(ImVec2(cell_p0.x + 1.0f, cell_p0.y + 18.0f * scale),
                             ImVec2(cell_p0.x + cw - 1.0f, cell_p0.y + ch),
                             true);
            const ImVec2 t2_sz = ImGui::CalcTextSize(m_name.c_str());
            dl->AddText(ImVec2(cell_p0.x + std::max(2.0f, (cw - t2_sz.x) * 0.5f), cell_p0.y + 19.0f * scale),
                        palette.col_text_secondary,
                        m_name.c_str());
            dl->PopClipRect();

            ImGui::Dummy(ImVec2(cw, ch));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uiText(en, "第 %d 月 · %s (%s)%s", "Month %d · %s (%s)%s"),
                                  m + 1,
                                  m_name.c_str(),
                                  kDwarfMonthKeys[static_cast<size_t>(m)],
                                  is_cur_m ? uiText(en, "\n★ 当前要塞所在月份", "\n★ Current fortress month") : "");
            }
        }

        // 各军团排班行
        for (const auto& sq : mil.squads) {
            ImGui::PushID(sq.squad_id);
            const bool is_sel_sq = (sq.squad_id == selected_squad_id_);
            const int32_t routine_count = static_cast<int32_t>(
                std::max(mil.routine_names.size(), sq.routine_months.size()));
            const int32_t eff_cur_r = (routine_count > 0)
                ? std::clamp(effectiveCurRoutine(sq), 0, routine_count - 1)
                : 0;
            const int32_t edit_r = getEditRoutine(sq, routine_count);

            ImGui::TableNextRow(ImGuiTableRowFlags_None, 56.0f * scale);
            if (is_sel_sq) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                                       ImGui::ColorConvertFloat4ToU32(
                                           ImVec4(palette.accent_container.x, palette.accent_container.y, palette.accent_container.z, 0.35f)));
            }

            // 行首：军团名 + 编制 + 激活班次切换 + 编辑班次切换
            ImGui::TableSetColumnIndex(0);
            const std::string sq_name = sq.display_name.empty()
                ? (std::string(uiText(en, "军团 #", "Squad #")) + std::to_string(sq.squad_id))
                : svToStr(i18n.translateTerm(sq.display_name, eff_mode));

            ImGui::PushStyleColor(ImGuiCol_Text, is_sel_sq ? palette.accent_primary : palette.text_primary);
            if (ImGui::Selectable((sq_name + "##SqSelect").c_str(),
                                  is_sel_sq,
                                  ImGuiSelectableFlags_None,
                                  ImVec2(header_col_w - 64.0f * scale, 18.0f * scale))) {
                selected_squad_id_ = sq.squad_id;
            }
            ImGui::PopStyleColor();
            ImGui::SameLine(0.0f, 4.0f * scale);
            ImGui::TextColored(palette.text_secondary, uiText(en, "%d/%d人", "%d/%d"), sq.filled_positions, sq.total_positions);

            // 激活班次 & 编辑班次下拉
            const float combo_w = std::max(64.0f * scale, (header_col_w - 58.0f * scale) * 0.5f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "用", "Act"));
            ImGui::SameLine(0.0f, 2.0f * scale);
            const std::string cur_r_lbl = routineDisplayName(mil, eff_cur_r, i18n, eff_mode);
            ImGui::SetNextItemWidth(combo_w);
            if (ImGui::BeginCombo("##CurRoutine", cur_r_lbl.c_str())) {
                for (int32_t r = 0; r < routine_count; ++r) {
                    const std::string rlbl = routineDisplayName(mil, r, i18n, eff_mode);
                    const bool s = (r == eff_cur_r);
                    if (ImGui::Selectable((rlbl + "##CR" + std::to_string(r)).c_str(), s)) {
                        if (r != eff_cur_r) {
                            UiCommand cmd{};
                            cmd.type = CommandType::SetSquadRoutine;
                            cmd.squad_id = sq.squad_id;
                            cmd.routine_idx = r;
                            out_commands.push_back(std::move(cmd));
                            pending_cur_routine_[sq.squad_id] = r;
                            squad_edit_routine_[sq.squad_id] = r;
                        }
                    }
                    if (s) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "当前激活执行班次 (SetSquadRoutine)", "Active schedule routine (SetSquadRoutine)"));
            }

            ImGui::SameLine(0.0f, 4.0f * scale);
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "编", "Edt"));
            ImGui::SameLine(0.0f, 2.0f * scale);
            const std::string edit_r_lbl = routineDisplayName(mil, edit_r, i18n, eff_mode);
            ImGui::SetNextItemWidth(combo_w);
            if (ImGui::BeginCombo("##EditRoutine", edit_r_lbl.c_str())) {
                for (int32_t r = 0; r < routine_count; ++r) {
                    const std::string rlbl = routineDisplayName(mil, r, i18n, eff_mode);
                    const bool s = (r == edit_r);
                    if (ImGui::Selectable((rlbl + "##ER" + std::to_string(r)).c_str(), s)) {
                        squad_edit_routine_[sq.squad_id] = r;
                    }
                    if (s) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "当前在右侧 12 月网格中查看与涂刷的班次", "Routine currently viewed and painted in the 12-month grid"));
            }

            // 1..12月单元格
            for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
                ImGui::TableSetColumnIndex(1 + m);
                ImGui::PushID(m);

                const bool is_cur_m = (m == cur_game_month);
                const bool in_brush_preview =
                    brush_active_ &&
                    brush_squad_id_ == sq.squad_id &&
                    brush_routine_idx_ == edit_r &&
                    ((brush_months_mask_ & static_cast<uint16_t>(1u << m)) != 0);

                SquadMonthCell cell = effectiveMonthCell(sq, edit_r, m);
                if (in_brush_preview) {
                    cell.duty = brush_duty_;
                    cell.min_count = (brush_duty_ == ScheduleDutyType::OffDuty ||
                                      brush_duty_ == ScheduleDutyType::ReadyStandby)
                        ? 0
                        : brush_min_count_;
                    cell.primary_target_id = (brush_duty_ == ScheduleDutyType::DefendBurrow)
                        ? selected_burrow_id_
                        : ((brush_duty_ == ScheduleDutyType::PatrolRoute) ? selected_route_id_ : -1);
                }

                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float cw = ImGui::GetContentRegionAvail().x;
                const float ch = 46.0f * scale;

                ImGui::InvisibleButton("##MonthCell", ImVec2(cw, ch));
                const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

                // 开始或延伸横向拖拽涂刷
                if (hovered && can_brush_cur_duty && routine_count > 0) {
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        selected_squad_id_ = sq.squad_id;
                        brush_active_ = true;
                        brush_squad_id_ = sq.squad_id;
                        brush_routine_idx_ = edit_r;
                        brush_last_month_ = m;
                        brush_months_mask_ = static_cast<uint16_t>(1u << m);
                    } else if (brush_active_ &&
                               ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                               brush_squad_id_ == sq.squad_id &&
                               brush_routine_idx_ == edit_r) {
                        const int32_t lo = std::min(brush_last_month_, m);
                        const int32_t hi = std::max(brush_last_month_, m);
                        for (int32_t k = lo; k <= hi; ++k) {
                            brush_months_mask_ |= static_cast<uint16_t>(1u << k);
                        }
                        brush_last_month_ = m;
                    }
                }

                // 绘制时间块色块
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 p1(p0.x + cw, p0.y + ch);
                const ImVec4 ac = dutyAccentVec(cell.duty, palette);
                const float tint = (cell.duty == ScheduleDutyType::OffDuty) ? 0.10f : (in_brush_preview ? 0.38f : 0.24f);
                const ImU32 fill_col = ImGui::ColorConvertFloat4ToU32(
                    ImVec4(ac.x * tint + palette.surface_container_low.x * (1.0f - tint),
                           ac.y * tint + palette.surface_container_low.y * (1.0f - tint),
                           ac.z * tint + palette.surface_container_low.z * (1.0f - tint),
                           0.98f));
                const ImU32 border_col = in_brush_preview
                    ? palette.col_accent_primary
                    : (hovered ? palette.col_outline_strong
                               : (is_cur_m ? palette.col_accent_primary
                                           : ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.78f))));

                const float rounding = palette.radius_control;
                dl->AddRectFilled(p0, p1, fill_col, rounding);
                dl->AddRect(p0, p1, border_col, rounding, 0, in_brush_preview ? 2.0f : (is_cur_m ? 1.5f : 1.0f));

                // 主标签（带微型执勤图标） + 最小人数/目标缩写
                const char* main_lbl = dutyShortLabel(cell.duty, en);
                const ImVec2 msz = ImGui::CalcTextSize(main_lbl);
                const bool has_sub = (cell.min_count > 0) ||
                                     cell.duty == ScheduleDutyType::DefendBurrow ||
                                     cell.duty == ScheduleDutyType::PatrolRoute;
                const float main_y = has_sub ? (p0.y + 6.0f * scale) : (p0.y + (ch - msz.y) * 0.5f);
                const bool draw_cell_icon = (icons != nullptr && cw >= 56.0f * scale);
                const float d_isz = draw_cell_icon ? (13.0f * scale) : 0.0f;
                const float d_gap = draw_cell_icon ? (3.0f * scale) : 0.0f;
                const float main_total_w = d_isz + d_gap + msz.x;
                const float main_x0 = p0.x + std::max(2.0f, (cw - main_total_w) * 0.5f);
                if (draw_cell_icon) {
                    const float diy = main_y + (msz.y - d_isz) * 0.5f;
                    const ImU32 d_tint = (cell.duty == ScheduleDutyType::OffDuty)
                        ? IM_COL32(255, 255, 255, 160)
                        : IM_COL32_WHITE;
                    icons->drawItemZoneIcon(dl,
                                            dutySpriteForType(cell.duty),
                                            ImVec2(main_x0, diy),
                                            ImVec2(main_x0 + d_isz, diy + d_isz),
                                            d_tint);
                }
                dl->AddText(ImVec2(main_x0 + d_isz + d_gap, main_y),
                            (cell.duty == ScheduleDutyType::OffDuty) ? palette.col_text_secondary : palette.col_text_primary,
                            main_lbl);

                if (has_sub) {
                    char sub_buf[32];
                    if (cell.min_count > 0) {
                        std::snprintf(sub_buf, sizeof(sub_buf), uiText(en, "≥%d人", "≥%d"), cell.min_count);
                    } else if (cell.duty == ScheduleDutyType::DefendBurrow) {
                        std::snprintf(sub_buf, sizeof(sub_buf), "%s", uiText(en, "防区", "Burrow"));
                    } else {
                        std::snprintf(sub_buf, sizeof(sub_buf), "%s", uiText(en, "巡逻", "Patrol"));
                    }
                    const ImVec2 ssz = ImGui::CalcTextSize(sub_buf);
                    dl->AddText(ImVec2(p0.x + (cw - ssz.x) * 0.5f, p0.y + 24.0f * scale),
                                palette.col_text_secondary,
                                sub_buf);
                }

                if (hovered && !brush_active_) {
                    const std::string m_tr = svToStr(
                        i18n.translateTerm(kDwarfMonthKeys[static_cast<size_t>(m)], eff_mode));
                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.accent_primary,
                                       uiText(en, "%s · %d月 (%s)", "%s · Month %d (%s)"),
                                       sq_name.c_str(), m + 1, m_tr.c_str());
                    ImGui::Text(uiText(en, "编辑班次: %s%s", "Editing Routine: %s%s"),
                                edit_r_lbl.c_str(),
                                (edit_r == eff_cur_r) ? uiText(en, " (当前激活)", " (Active)") : "");
                    ImGui::Separator();
                    ImGui::Text(uiText(en, "执勤类型: %s", "Duty: %s"), dutyFullLabel(cell.duty, en));
                    if (cell.min_count > 0) {
                        ImGui::Text(uiText(en, "最小在岗人数: %d 人", "Min On-Duty: %d"), cell.min_count);
                    }
                    if (cell.duty == ScheduleDutyType::DefendBurrow) {
                        const std::string bname = findBurrowName(mil, cell.primary_target_id, i18n, eff_mode);
                        ImGui::Text(uiText(en, "目标防区: %s", "Burrow: %s"), bname.c_str());
                    } else if (cell.duty == ScheduleDutyType::PatrolRoute) {
                        const std::string rname = findRouteName(mil, cell.primary_target_id, i18n, eff_mode);
                        ImGui::Text(uiText(en, "巡逻路线: %s", "Route: %s"), rname.c_str());
                    }
                    if (!cell.summary.empty()) {
                        const std::string sum_tr = en
                            ? std::string(dutyFullLabel(cell.duty, true))
                            : svToStr(i18n.translateTerm(cell.summary, eff_mode));
                        ImGui::TextColored(palette.text_secondary, uiText(en, "详情: %s", "Details: %s"), sum_tr.c_str());
                    }
                    ImGui::TextDisabled("%s", uiText(en, "左键点击或按住横向拖拽以当前画笔涂刷", "Click or drag horizontally to paint with current brush"));
                    ImGui::EndTooltip();
                }

                ImGui::PopID();
            }

            ImGui::PopID();
        }

        // 底部覆盖率与防务空窗期汇总行
        ImGui::TableNextRow(ImGuiTableRowFlags_None, 32.0f * scale);
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                               ImGui::ColorConvertFloat4ToU32(
                                   ImVec4(palette.surface_container_low.x, palette.surface_container_low.y, palette.surface_container_low.z, 0.96f)));
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "全年防务覆盖 (激活班次)", "Annual Coverage (Active)"));

        for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
            ImGui::TableSetColumnIndex(1 + m);
            const int32_t cnt = active_duty_per_month[static_cast<size_t>(m)];
            const bool is_gap = (cnt == 0 && !mil.squads.empty());
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float cw = ImGui::GetContentRegionAvail().x;
            const float ch = 24.0f * scale;
            const ImVec2 p1(p0.x + cw, p0.y + ch);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 bg_col = is_gap
                ? ImGui::ColorConvertFloat4ToU32(
                      ImVec4(palette.warning.x * 0.34f + palette.surface_container_low.x * 0.66f,
                             palette.warning.y * 0.34f + palette.surface_container_low.y * 0.66f,
                             palette.warning.z * 0.34f + palette.surface_container_low.z * 0.66f,
                             0.95f))
                : ImGui::ColorConvertFloat4ToU32(
                      ImVec4(palette.healthy.x * 0.22f + palette.surface_container_low.x * 0.78f,
                             palette.healthy.y * 0.22f + palette.surface_container_low.y * 0.78f,
                             palette.healthy.z * 0.22f + palette.surface_container_low.z * 0.78f,
                             0.90f));
            dl->AddRectFilled(p0, p1, bg_col, 2.5f * scale);
            dl->AddRect(p0, p1, is_gap ? palette.col_warning : palette.col_outline_subtle, 2.5f * scale, 0, 1.0f);

            char cov_buf[32];
            if (is_gap) {
                std::snprintf(cov_buf, sizeof(cov_buf), "%s", uiText(en, "空窗!", "Gap!"));
            } else {
                std::snprintf(cov_buf, sizeof(cov_buf), uiText(en, "%d支执勤", "%d active"), cnt);
            }
            const ImVec2 csz = ImGui::CalcTextSize(cov_buf);
            dl->AddText(ImVec2(p0.x + (cw - csz.x) * 0.5f, p0.y + (ch - csz.y) * 0.5f),
                        is_gap ? palette.col_warning : palette.col_healthy,
                        cov_buf);
            ImGui::Dummy(ImVec2(cw, ch));
            if (ImGui::IsItemHovered()) {
                if (is_gap) {
                    ImGui::SetTooltip(uiText(en,
                                             "防务空窗期预警：第 %d 月所有本要塞军团在激活班次下均处于休整状态！",
                                             "Defense gap warning: All squads are off duty in month %d!"),
                                      m + 1);
                } else {
                    ImGui::SetTooltip(uiText(en,
                                             "第 %d 月共有 %d 支军团处于训练/驻守/巡逻/战备执勤状态",
                                             "Month %d: %d squad(s) on Train/Defend/Patrol/Ready duty"),
                                      m + 1, cnt);
                }
            }
        }

        ImGui::EndTable();
    }
    ImGui::PopStyleVar();

    // 涂刷结束提交单条 ApplySquadScheduleBrush；右键取消
    if (brush_active_) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            cancelBrush();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (brush_squad_id_ >= 0 && brush_months_mask_ != 0 && can_brush_cur_duty) {
                const int32_t min_cnt = (brush_duty_ == ScheduleDutyType::OffDuty ||
                                         brush_duty_ == ScheduleDutyType::ReadyStandby)
                    ? 0
                    : std::clamp(brush_min_count_, 1, 10);
                const int32_t target_id = (brush_duty_ == ScheduleDutyType::DefendBurrow)
                    ? selected_burrow_id_
                    : ((brush_duty_ == ScheduleDutyType::PatrolRoute) ? selected_route_id_ : -1);

                UiCommand cmd{};
                cmd.type = CommandType::ApplySquadScheduleBrush;
                cmd.squad_id = brush_squad_id_;
                cmd.routine_idx = brush_routine_idx_;
                cmd.months_mask = brush_months_mask_;
                cmd.schedule_duty = brush_duty_;
                cmd.schedule_min_count = min_cnt;
                cmd.schedule_target_id = target_id;
                out_commands.push_back(std::move(cmd));

                for (int32_t m = 0; m < static_cast<int32_t>(kSquadMonthCount); ++m) {
                    if ((brush_months_mask_ & static_cast<uint16_t>(1u << m)) != 0) {
                        pending_month_cells_[makeScheduleKey(brush_squad_id_, brush_routine_idx_, m)] =
                            PendingCellOverride{brush_duty_, min_cnt, target_id};
                    }
                }
            }
            cancelBrush();
        }
    }
}

void M4Military::renderEquipmentGapsView(float scale,
                                         const MilitarySnapshot& mil,
                                         const ModConfig& config,
                                         const I18nManager& i18n,
                                         const FontManager& fonts,
                                         const ThemePalette& palette,
                                         const IconAtlas* icons,
                                         std::vector<UiCommand>& out_commands) {
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    // 1) 军团选择条（流式自动换行，绝不越界）
    const SquadSnapshot* active_sq = nullptr;
    for (const auto& sq : mil.squads) {
        if (sq.squad_id == selected_squad_id_) {
            active_sq = &sq;
            break;
        }
    }
    if (active_sq == nullptr && !mil.squads.empty()) {
        active_sq = &mil.squads.front();
        selected_squad_id_ = active_sq->squad_id;
    }

    for (size_t i = 0; i < mil.squads.size(); ++i) {
        const auto& sq = mil.squads[i];
        const bool sel = (active_sq != nullptr && sq.squad_id == active_sq->squad_id);
        const std::string sq_name = sq.display_name.empty()
            ? (std::string(uiText(en, "军团 #", "Squad #")) + std::to_string(sq.squad_id))
            : svToStr(i18n.translateTerm(sq.display_name, eff_mode));
        char btn_buf[128];
        if (sq.missing_slots > 0) {
            std::snprintf(btn_buf, sizeof(btn_buf),
                          uiText(en, "%s (%d人 · 缺%d)##SqTab%d", "%s (%d · %d miss)##SqTab%d"),
                          sq_name.c_str(), sq.filled_positions, sq.missing_slots, sq.squad_id);
        } else {
            std::snprintf(btn_buf, sizeof(btn_buf),
                          uiText(en, "%s (%d人)##SqTab%d", "%s (%d)##SqTab%d"),
                          sq_name.c_str(), sq.filled_positions, sq.squad_id);
        }
        const char* hash_pos = std::strstr(btn_buf, "##");
        const float lbl_w = ImGui::CalcTextSize(btn_buf, hash_pos).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        if (i > 0) {
            flowSameLineM4(lbl_w, 5.0f * scale);
        }
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.accent_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);
        } else if (sq.missing_slots > 0) {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.surface_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.surface_container);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.outline_subtle);
        }
        if (ImGui::Button(btn_buf)) {
            selected_squad_id_ = sq.squad_id;
            active_sq = &sq;
        }
        ImGui::PopStyleColor(2);
    }

    if (active_sq == nullptr) {
        return;
    }

    const SquadSnapshot& sq = *active_sq;
    const std::string active_sq_name = sq.display_name.empty()
        ? (std::string(uiText(en, "军团 #", "Squad #")) + std::to_string(sq.squad_id))
        : svToStr(i18n.translateTerm(sq.display_name, eff_mode));

    // 2) 军团弹药配额卡
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(palette.surface_container.x, palette.surface_container.y, palette.surface_container.z, 0.90f));
    if (ImGui::BeginChild("##M4AmmoCard",
                          ImVec2(0.0f, 36.0f * scale),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const auto& ammo = sq.ammo;
        if (icons != nullptr) {
            const float aisz = 16.0f * scale;
            const ImVec2 ap0 = ImGui::GetCursorScreenPos();
            const float ay = ap0.y + std::max(0.0f, (ImGui::GetFrameHeight() - aisz) * 0.5f);
            icons->drawItemZoneIcon(ImGui::GetWindowDrawList(),
                                    ItemZoneSpriteId::ItemAmmo,
                                    ImVec2(ap0.x, ay),
                                    ImVec2(ap0.x + aisz, ay + aisz),
                                    IM_COL32_WHITE);
            ImGui::Dummy(ImVec2(aisz, ImGui::GetFrameHeight()));
            ImGui::SameLine(0.0f, 5.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "军团弹药配额:", "Squad Ammo Quota:"));
        ImGui::SameLine(0.0f, 8.0f * scale);
        if (ammo.spec_count <= 0 && ammo.total_quota <= 0) {
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "未配置远程弹药配额", "No ranged ammo quota configured"));
        } else {
            std::string ammo_sum;
            if (en) {
                ammo_sum = "Ammo " + std::to_string(ammo.total_assigned) + " / " + std::to_string(ammo.total_quota);
                if (ammo.summary.find("待领现货") != std::string::npos) {
                    ammo_sum += " (stockpile stock available)";
                }
            } else {
                ammo_sum = ammo.summary.empty()
                    ? std::string("远程弹药")
                    : svToStr(i18n.translateTerm(ammo.summary, eff_mode));
            }
            ImGui::TextColored(palette.text_primary, "%s", ammo_sum.c_str());
            ImGui::SameLine(0.0f, 10.0f * scale);
            ImGui::TextColored(ammo.total_missing > 0
                                   ? palette.crisis
                                   : (ammo.total_assigned < ammo.total_quota || ammo.summary.find("待领现货") != std::string::npos ? palette.warning : palette.healthy),
                               uiText(en, "已配 %d / 配额 %d (缺口 %d)", "Assigned %d / Quota %d (Missing %d)"),
                               ammo.total_assigned,
                               ammo.total_quota,
                               ammo.total_missing);

            if (ammo.total_missing > 0 && ammo.craftable) {
                ImGui::SameLine(0.0f, 12.0f * scale);
                const bool already_ordered =
                    pending_replenish_keys_.find(makeEquipOrderKey(sq.squad_id, -1, 10)) !=
                    pending_replenish_keys_.end();
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(palette.warning.x * 0.38f + palette.surface_container_low.x * 0.62f,
                                             palette.warning.y * 0.38f + palette.surface_container_low.y * 0.62f,
                                             palette.warning.z * 0.38f + palette.surface_container_low.z * 0.62f,
                                             1.0f));
                ImGui::PushStyleColor(ImGuiCol_Border, palette.warning);
                if (ImGui::SmallButton(already_ordered
                                           ? uiText(en, "已下单补造弹药", "Ammo Ordered")
                                           : uiText(en, "补造弹药", "Craft Ammo"))) {
                    emitReplenishOrder(sq.squad_id,
                                       -1,
                                       10,
                                       std::string(uiText(en, "已为「", "Queued ammo replenish order for \"")) +
                                           active_sq_name +
                                           uiText(en, "」提交弹药缺口补造工单", "\""),
                                       out_commands);
                }
                ImGui::PopStyleColor(2);
            }
        }

        // 右侧三色图例
        const char* legend = uiText(en,
                                    "图例: [齐]=已穿戴  [待领]=已分配未拾取(可定位)  [缺]=缺货(可一键补造)",
                                    "Legend: [OK]=Worn  [Wait]=Pending pickup (focus)  [Miss]=Missing (craft)");
        const float leg_w = ImGui::CalcTextSize(legend).x;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > leg_w + 14.0f * scale) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - leg_w - 4.0f * scale);
            ImGui::TextColored(palette.text_secondary, "%s", legend);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (sq.soldiers.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "该军团当前尚未编入士兵。", "No soldiers assigned to this squad."));
        return;
    }

    // 3) 士兵 × 10槽位装备缺口矩阵表（10 槽位图文列头 + 20x20 战士微肖像）
    const float table_w = ImGui::GetContentRegionAvail().x;
    const float soldier_col_w = std::clamp(228.0f * scale, 190.0f * scale, 265.0f * scale);
    const float action_col_w = 76.0f * scale;
    const float slot_col_w = std::max(56.0f * scale,
                                      (table_w - soldier_col_w - action_col_w - ImGui::GetStyle().ScrollbarSize - 12.0f * scale) /
                                          static_cast<float>(kEquipSlotCount));

    const float equip_avail_y = ImGui::GetContentRegionAvail().y;
    const float equip_table_h = std::max(190.0f * scale, equip_avail_y - 2.0f * scale);
    const float equip_hdr_h = (icons != nullptr) ? (44.0f * scale) : (26.0f * scale);
    const ImVec2 win_pos = ImGui::GetWindowPos();
    const ImVec2 win_size = ImGui::GetWindowSize();
    const float win_pad_y = ImGui::GetStyle().WindowPadding.y;
    const float table_top_y = ImGui::GetCursorScreenPos().y;
    const float table_vis_h = std::max(
        0.0f,
        std::min(table_top_y + equip_table_h, win_pos.y + win_size.y - win_pad_y) -
            std::max(table_top_y, win_pos.y + win_pad_y));
    const bool freeze_header = (table_vis_h >= equip_hdr_h + 42.0f * scale);

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f * scale, 4.0f * scale));
    if (ImGui::BeginTable("##M4EquipMatrix", 2 + static_cast<int>(kEquipSlotCount), kEquipTableFlags, ImVec2(0.0f, equip_table_h))) {
        ImGui::TableSetupScrollFreeze(1, freeze_header ? 1 : 0);
        ImGui::TableSetupColumn(uiText(en, "士兵 (点击定焦)", "Soldier (Click Focus)"), ImGuiTableColumnFlags_WidthFixed, soldier_col_w);
        for (size_t s = 0; s < kEquipSlotCount; ++s) {
            ImGui::TableSetupColumn(equipSlotLabel(s, en), ImGuiTableColumnFlags_WidthFixed, slot_col_w);
        }
        ImGui::TableSetupColumn(uiText(en, "整人补造", "Craft All"), ImGuiTableColumnFlags_WidthFixed, action_col_w);

        // 自定义图文列头：10 个装备槽位全部展示 itemZoneSpriteForEquipSlot(s) 图标 + 简明中英文名
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, equip_hdr_h);
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "士兵 (点击定焦)", "Soldier (Click Focus)"));

        ImFont* cap_font = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        for (size_t s = 0; s < kEquipSlotCount; ++s) {
            ImGui::TableSetColumnIndex(1 + static_cast<int>(s));
            const ImVec2 hp0 = ImGui::GetCursorScreenPos();
            const float cw = ImGui::GetContentRegionAvail().x;
            const float ch = equip_hdr_h - 6.0f * scale;
            const char* slot_lbl = equipSlotLabel(s, en);
            ImDrawList* dl = ImGui::GetWindowDrawList();

            if (icons != nullptr) {
                const float isz = 20.0f * scale;
                const float ix = hp0.x + (cw - isz) * 0.5f;
                const float iy = hp0.y + 1.0f * scale;
                icons->drawItemZoneIcon(dl,
                                        itemZoneSpriteForEquipSlot(s),
                                        ImVec2(ix, iy),
                                        ImVec2(ix + isz, iy + isz),
                                        IM_COL32_WHITE);
                const ImVec2 tsz = cap_font->CalcTextSizeA(cap_font->FontSize, FLT_MAX, 0.0f, slot_lbl);
                dl->AddText(cap_font,
                            cap_font->FontSize,
                            ImVec2(hp0.x + (cw - tsz.x) * 0.5f, iy + isz + 2.0f * scale),
                            palette.col_text_primary,
                            slot_lbl);
            } else {
                const ImVec2 tsz = ImGui::CalcTextSize(slot_lbl);
                dl->AddText(ImVec2(hp0.x + (cw - tsz.x) * 0.5f, hp0.y + (ch - tsz.y) * 0.5f),
                            palette.col_text_primary,
                            slot_lbl);
            }
            ImGui::Dummy(ImVec2(cw, ch));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", slot_lbl);
            }
        }

        ImGui::TableSetColumnIndex(1 + static_cast<int>(kEquipSlotCount));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "整人补造", "Craft All"));

        for (size_t row_idx = 0; row_idx < sq.soldiers.size(); ++row_idx) {
            const SoldierEquipRow& row = sq.soldiers[row_idx];
            ImGui::PushID(row.unit_id >= 0 ? row.unit_id : static_cast<int>(row_idx + 100000));
            ImGui::TableNextRow(ImGuiTableRowFlags_None, 42.0f * scale);

            // 列 0: 士兵信息（20x20 战士微肖像 + 情绪圆点 + 姓名可点 FocusCoord + 当前任务）
            ImGui::TableSetColumnIndex(0);
            const std::string s_name = row.display_name.empty()
                ? (std::string(uiText(en, "空缺位 #", "Empty Slot #")) + std::to_string(row.position_index + 1))
                : svToStr(i18n.translateTerm(row.display_name, eff_mode));
            const std::string s_job = svToStr(i18n.translateTerm(
                row.current_job.empty() ? std::string_view("No Job") : std::string_view(row.current_job),
                eff_mode));

            const ImVec2 name_p0 = ImGui::GetCursorScreenPos();
            ImDrawList* row_dl = ImGui::GetWindowDrawList();
            float left_offset = 14.0f * scale;
            if (icons != nullptr) {
                const float psz = 20.0f * scale;
                const ImVec2 pf0(name_p0.x, name_p0.y + 7.0f * scale);
                const ImVec2 pf1(pf0.x + psz, pf0.y + psz);
                row_dl->AddRectFilled(pf0, pf1, palette.col_surface, 2.0f * scale);
                icons->drawPortrait(row_dl,
                                    resolveSoldierPortrait(row, sq),
                                    ImVec2(pf0.x + 1.0f, pf0.y + 1.0f),
                                    ImVec2(pf1.x - 1.0f, pf1.y - 1.0f),
                                    IM_COL32_WHITE);
                row_dl->AddRect(pf0, pf1, palette.col_brass_rim, 2.0f * scale, 0, 1.0f);
                // 肖像右下角情绪状态圆点
                const ImVec2 dot_c(pf1.x - 1.5f * scale, pf1.y - 1.5f * scale);
                row_dl->AddCircleFilled(dot_c, 4.5f * scale, palette.col_surface_low);
                row_dl->AddCircleFilled(dot_c, 3.2f * scale, stressDotColor(row.stress_tier, palette));
                left_offset = psz + 7.0f * scale;
            } else {
                row_dl->AddCircleFilled(
                    ImVec2(name_p0.x + 5.0f * scale, name_p0.y + 8.0f * scale),
                    4.0f * scale,
                    stressDotColor(row.stress_tier, palette));
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + left_offset);

            const bool can_focus_soldier = row.pos.valid() && !row.off_site_or_missing;
            ImGui::PushStyleColor(ImGuiCol_Text,
                                  row.off_site_or_missing ? palette.text_secondary : palette.text_primary);
            if (ImGui::Selectable((s_name + "##SoldierName").c_str(),
                                  false,
                                  ImGuiSelectableFlags_None,
                                  ImVec2(std::max(60.0f * scale, soldier_col_w - left_offset - 8.0f * scale), 17.0f * scale))) {
                if (can_focus_soldier) {
                    emitFocusCoord(row.pos, out_commands);
                }
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(palette.accent_primary, "%s", s_name.c_str());
                ImGui::Text(uiText(en, "当前任务: %s", "Current Job: %s"), s_job.c_str());
                if (row.off_site_or_missing) {
                    ImGui::TextColored(palette.warning, "%s", uiText(en, "该士兵当前离城或失踪", "Soldier is currently off-site or missing"));
                } else if (can_focus_soldier) {
                    ImGui::TextColored(palette.info,
                                       uiText(en, "左键点击定焦视角 (%d, %d, Z:%d)", "Click to focus (%d, %d, Z:%d)"),
                                       row.pos.x, row.pos.y, row.pos.z);
                }
                ImGui::EndTooltip();
            }

            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + left_offset);
            if (row.off_site_or_missing) {
                ImGui::TextColored(palette.warning, "%s", uiText(en, "[离城/失踪]", "[Off-site]"));
            } else {
                ImGui::TextColored(palette.text_secondary, "%s", s_job.c_str());
            }

            int32_t soldier_craftable_missing = 0;

            // 列 1..10: 10 个装备槽位三色矩阵
            for (size_t s = 0; s < kEquipSlotCount; ++s) {
                ImGui::TableSetColumnIndex(1 + static_cast<int>(s));
                ImGui::PushID(static_cast<int>(s));

                const EquipSlotDiag& slot = row.slots[s];
                if (slot.state == EquipSlotState::Missing && slot.craftable) {
                    soldier_craftable_missing += std::max(1, slot.missing_count);
                }

                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float cw = ImGui::GetContentRegionAvail().x;
                const float ch = 32.0f * scale;
                const ImVec2 p1(p0.x + cw, p0.y + ch);

                ImGui::InvisibleButton("##SlotBtn", ImVec2(cw, ch));
                const bool hovered = ImGui::IsItemHovered();
                const bool left_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool right_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float rounding = 3.0f * scale;

                const bool ordered_optimistic =
                    (row.unit_id >= 0) &&
                    (pending_replenish_keys_.find(makeEquipOrderKey(sq.squad_id, row.unit_id, static_cast<int32_t>(s))) !=
                         pending_replenish_keys_.end() ||
                     pending_replenish_keys_.find(makeEquipOrderKey(sq.squad_id, row.unit_id, -1)) !=
                         pending_replenish_keys_.end() ||
                     pending_replenish_keys_.find(makeEquipOrderKey(sq.squad_id, -1, -1)) !=
                         pending_replenish_keys_.end());

                if (slot.state == EquipSlotState::Unspecified) {
                    dl->AddRectFilled(p0,
                                      p1,
                                      ImGui::ColorConvertFloat4ToU32(
                                          ImVec4(palette.surface_container_low.x, palette.surface_container_low.y, palette.surface_container_low.z, 0.45f)),
                                      rounding);
                    dl->AddRect(p0, p1, palette.col_outline_subtle, rounding, 0, 1.0f);
                    const ImVec2 dsz = ImGui::CalcTextSize("-");
                    dl->AddText(ImVec2(p0.x + (cw - dsz.x) * 0.5f, p0.y + (ch - dsz.y) * 0.5f),
                                palette.col_text_secondary,
                                "-");
                } else {
                    ImVec4 accent = palette.healthy;
                    const char* badge = uiText(en, "齐", "OK");
                    if (slot.state == EquipSlotState::AssignedPending) {
                        accent = palette.warning;
                        badge = uiText(en, "待领", "Wait");
                    } else if (slot.state == EquipSlotState::Missing) {
                        accent = palette.crisis;
                        badge = ordered_optimistic ? uiText(en, "已下单", "Ord") : uiText(en, "缺", "Miss");
                    }

                    const float mix = hovered ? 0.34f : 0.22f;
                    const ImU32 fill = ImGui::ColorConvertFloat4ToU32(
                        ImVec4(accent.x * mix + palette.surface_container_low.x * (1.0f - mix),
                               accent.y * mix + palette.surface_container_low.y * (1.0f - mix),
                               accent.z * mix + palette.surface_container_low.z * (1.0f - mix),
                               0.98f));
                    const ImU32 rim = hovered ? palette.col_text_primary : ImGui::ColorConvertFloat4ToU32(accent);
                    dl->AddRectFilled(p0, p1, fill, rounding);
                    dl->AddRect(p0, p1, rim, rounding, 0, hovered ? 1.5f : 1.0f);

                    const ImVec2 bsz = ImGui::CalcTextSize(badge);
                    dl->AddText(ImVec2(p0.x + (cw - bsz.x) * 0.5f, p0.y + (ch - bsz.y) * 0.5f),
                                palette.col_text_primary,
                                badge);

                    // 右上角微标：待领可定位点 / 缺口可补造点
                    if (slot.state == EquipSlotState::AssignedPending && slot.pending_item_pos.valid()) {
                        dl->AddCircleFilled(ImVec2(p1.x - 5.0f * scale, p0.y + 5.0f * scale),
                                            2.5f * scale,
                                            palette.col_info);
                    } else if (slot.state == EquipSlotState::Missing && slot.craftable && !ordered_optimistic) {
                        dl->AddCircleFilled(ImVec2(p1.x - 5.0f * scale, p0.y + 5.0f * scale),
                                            2.5f * scale,
                                            palette.col_accent_primary);
                    }
                }

                // 交互处理
                if (left_clicked) {
                    if (slot.state == EquipSlotState::AssignedPending && slot.pending_item_pos.valid()) {
                        emitFocusCoord(slot.pending_item_pos, out_commands);
                    } else if (slot.state == EquipSlotState::Missing && slot.craftable && row.unit_id >= 0) {
                        emitReplenishOrder(
                            sq.squad_id,
                            row.unit_id,
                            static_cast<int32_t>(s),
                            std::string(uiText(en, "已为「", "Queued ")) + s_name +
                                uiText(en, "」提交", " ") + equipSlotLabel(s, en) +
                                uiText(en, "补造工单", " replenish order"),
                            out_commands);
                    }
                }
                if (right_clicked && slot.state == EquipSlotState::Missing && slot.craftable && row.unit_id >= 0) {
                    open_slot_menu_ = true;
                    slot_menu_squad_id_ = sq.squad_id;
                    slot_menu_unit_id_ = row.unit_id;
                    slot_menu_slot_idx_ = static_cast<int32_t>(s);
                    slot_menu_soldier_name_ = s_name;
                }

                if (hovered) {
                    const std::string spec_tr = slot.spec_summary.empty()
                        ? std::string(uiText(en, "无特殊要求", "No specific requirement"))
                        : svToStr(i18n.translateTerm(slot.spec_summary, eff_mode));
                    const std::string item_tr = slot.item_summary.empty()
                        ? std::string()
                        : svToStr(i18n.translateTerm(slot.item_summary, eff_mode));

                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.accent_primary, "%s · %s", s_name.c_str(), equipSlotLabel(s, en));
                    ImGui::Separator();
                    ImGui::Text(uiText(en, "装备策略: %s", "Uniform Spec: %s"), spec_tr.c_str());
                    if (!item_tr.empty()) {
                        ImGui::Text(uiText(en, "当前详情: %s", "Current: %s"), item_tr.c_str());
                    }
                    if (slot.state != EquipSlotState::Unspecified) {
                        ImGui::Text(uiText(en,
                                           "需求 %d · 已分配 %d · 已穿戴 %d · 缺口 %d",
                                           "Req %d · Assigned %d · Worn %d · Missing %d"),
                                    slot.required_count,
                                    slot.assigned_count,
                                    slot.worn_count,
                                    slot.missing_count);
                    }
                    if (slot.state == EquipSlotState::AssignedPending && slot.pending_item_pos.valid()) {
                        ImGui::TextColored(palette.info,
                                           uiText(en, "左键点击定位待拾取装备 (%d, %d, Z:%d)", "Click to focus pending item (%d, %d, Z:%d)"),
                                           slot.pending_item_pos.x,
                                           slot.pending_item_pos.y,
                                           slot.pending_item_pos.z);
                    } else if (slot.state == EquipSlotState::Missing) {
                        if (slot.craftable && row.unit_id >= 0) {
                            ImGui::TextColored(palette.healthy, "%s",
                                               uiText(en,
                                                      "左键一键补造此槽位 · 右键更多补造选项",
                                                      "Left-click to craft slot · Right-click for more options"));
                        } else if (slot.item_summary.find("在途") != std::string::npos) {
                            ImGui::TextColored(palette.info, "%s",
                                               uiText(en,
                                                      "对应补造工单已在途生产中，无需重复下单",
                                                      "Replenish work order already in progress"));
                        } else {
                            ImGui::TextColored(palette.text_secondary, "%s",
                                               uiText(en,
                                                      "该规格无法自动映射为标准制造工单",
                                                      "Spec cannot be mapped to a standard craft order"));
                        }
                    }
                    ImGui::EndTooltip();
                }

                ImGui::PopID();
            }

            // 列 11: 整行士兵一键补造
            ImGui::TableSetColumnIndex(1 + static_cast<int>(kEquipSlotCount));
            const bool can_order_row = (soldier_craftable_missing > 0 && row.unit_id >= 0);
            ImGui::BeginDisabled(!can_order_row);
            if (ImGui::SmallButton(uiText(en, "补造全套", "Craft Kit"))) {
                emitReplenishOrder(sq.squad_id,
                                   row.unit_id,
                                   -1,
                                   std::string(uiText(en, "已为士兵「", "Queued full gear replenish for \"")) +
                                       s_name +
                                       uiText(en, "」提交全部缺口装备补造工单", "\""),
                                   out_commands);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", can_order_row
                                      ? uiText(en,
                                               "为该士兵全部可制造缺口槽位一键下达补造工单",
                                               "Queue craft orders for all craftable missing slots of this soldier")
                                      : uiText(en,
                                               "该士兵当前无可制造装备缺口",
                                               "No craftable missing equipment for this soldier"));
            }

            ImGui::PopID();
        }

        ImGui::EndTable();
    }
    ImGui::PopStyleVar();

    // 右键槽位快捷菜单
    if (open_slot_menu_) {
        ImGui::OpenPopup("##M4SlotContextMenu");
        open_slot_menu_ = false;
    }
    if (ImGui::BeginPopup("##M4SlotContextMenu")) {
        const char* slot_lbl = (slot_menu_slot_idx_ >= 0 && static_cast<size_t>(slot_menu_slot_idx_) < kEquipSlotCount)
            ? equipSlotLabel(static_cast<size_t>(slot_menu_slot_idx_), en)
            : uiText(en, "装备", "Gear");
        ImGui::TextColored(palette.accent_primary, "%s · %s", slot_menu_soldier_name_.c_str(), slot_lbl);
        ImGui::Separator();
        if (ImGui::MenuItem(uiText(en, "补造该士兵此槽位装备", "Craft This Slot"))) {
            emitReplenishOrder(slot_menu_squad_id_,
                               slot_menu_unit_id_,
                               slot_menu_slot_idx_,
                               std::string(uiText(en, "已为「", "Queued ")) + slot_menu_soldier_name_ +
                                   uiText(en, "」提交", " ") + slot_lbl +
                                   uiText(en, "补造工单", " replenish order"),
                               out_commands);
        }
        if (ImGui::MenuItem(uiText(en, "补造该士兵全部缺口装备", "Craft All Missing for Soldier"))) {
            emitReplenishOrder(slot_menu_squad_id_,
                               slot_menu_unit_id_,
                               -1,
                               std::string(uiText(en, "已为士兵「", "Queued full gear replenish for \"")) +
                                   slot_menu_soldier_name_ +
                                   uiText(en, "」提交全部缺口装备补造工单", "\""),
                               out_commands);
        }
        if (ImGui::MenuItem(uiText(en, "补造整支军团全部缺口装备", "Craft All Missing for Squad"))) {
            emitReplenishOrder(slot_menu_squad_id_,
                               -1,
                               -1,
                               std::string(uiText(en, "已为「", "Queued squad gear replenish for \"")) +
                                   active_sq_name +
                                   uiText(en, "」提交整支军团缺口装备补造工单", "\""),
                               out_commands);
        }
        ImGui::EndPopup();
    }
}

bool M4Military::render(const ImVec2& display_size,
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
                        bool* out_jump_to_orders,
                        const IconAtlas* icons) {
    if (!open_) {
        return false;
    }

    if (out_jump_to_orders != nullptr) {
        *out_jump_to_orders = false;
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
    if (ImGui::Begin("##ModernUiMilitary", nullptr, kMilitaryWindowFlags)) {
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
        const auto& mil_ptr = snapshot.military;

        // 1) 顶部标题（配 IconId::Military）+ 本要塞军团态势 + KPI 摘要胶囊 + 关闭按钮
        const char* close_label = uiText(en, "× 关闭", "× Close");
        const float close_w = ImGui::CalcTextSize(close_label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float hdr_row_y = ImGui::GetCursorPosY();

        if (icons != nullptr) {
            const float isz = 20.0f * scale;
            const ImVec2 ip0 = ImGui::GetCursorScreenPos();
            const float iy = ip0.y + std::max(0.0f, (ImGui::GetFrameHeight() - isz) * 0.5f);
            icons->drawIcon(ImGui::GetWindowDrawList(),
                            IconId::Military,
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
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "军团排班与装备缺口矩阵", "Military Schedule & Equipment Gaps"));
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        int32_t total_filled = 0;
        int32_t total_cap = 0;
        int32_t total_equipped = 0;
        int32_t total_pending = 0;
        int32_t total_missing = 0;
        int32_t total_craftable = 0;

        if (mil_ptr != nullptr) {
            const MilitarySnapshot& mil = *mil_ptr;
            syncOptimisticGeneration(mil.military_generation);

            for (const auto& sq : mil.squads) {
                total_filled += sq.filled_positions;
                total_cap += sq.total_positions;
                total_equipped += sq.equipped_slots;
                total_pending += sq.pending_pickup_slots;
                total_missing += sq.missing_slots;
                total_craftable += sq.craftable_missing_items;
            }

            const int32_t filtered_ext =
                std::max<int32_t>(0, mil.total_world_squads - static_cast<int32_t>(mil.squads.size()));

            const float header_right_limit = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - close_w - 10.0f * scale;
            char sq_cnt_buf[64];
            std::snprintf(sq_cnt_buf, sizeof(sq_cnt_buf), uiText(en, "本要塞军团: %zu 支", "Fortress Squads: %zu"), mil.squads.size());
            char ext_cnt_buf[96];
            std::snprintf(ext_cnt_buf,
                          sizeof(ext_cnt_buf),
                          uiText(en, "(已过滤外部文明军团 %d 支 / 世界共 %d 支)", "(Filtered %d external / %d world squads)"),
                          filtered_ext,
                          mil.total_world_squads);

            if (ImGui::GetItemRectMax().x + 12.0f * scale + ImGui::CalcTextSize(sq_cnt_buf).x <= header_right_limit) {
                ImGui::SameLine(0.0f, 12.0f * scale);
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_primary, "%s", sq_cnt_buf);

            if (ImGui::GetItemRectMax().x + 8.0f * scale + ImGui::CalcTextSize(ext_cnt_buf).x <= header_right_limit) {
                ImGui::SameLine(0.0f, 8.0f * scale);
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", ext_cnt_buf);

            // 顶栏 KPI 摘要胶囊（战力 / 小队 / 装备缺口，空间充足时紧贴同排展示）
            auto drawHeaderKpiPill = [&](const char* txt, ImU32 accent) {
                const float est_w = ImGui::CalcTextSize(txt).x + 16.0f * scale;
                if (ImGui::GetItemRectMax().x + 8.0f * scale + est_w <= header_right_limit) {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                    const ImVec2 pp = ImGui::GetCursorScreenPos();
                    ImVec2 psz{};
                    drawStatusPill(ImGui::GetWindowDrawList(),
                                   ImVec2(pp.x, pp.y + 2.0f * scale),
                                   txt,
                                   accent,
                                   palette,
                                   scale,
                                   &psz);
                    ImGui::Dummy(psz);
                }
            };
            char kpi_str[64];
            std::snprintf(kpi_str, sizeof(kpi_str), uiText(en, "战力 %d/%d", "Soldiers %d/%d"), total_filled, total_cap);
            drawHeaderKpiPill(kpi_str, palette.col_info);
            char kpi_gap[64];
            std::snprintf(kpi_gap, sizeof(kpi_gap), uiText(en, "缺口 %d", "Gaps %d"), total_missing);
            drawHeaderKpiPill(kpi_gap, total_missing > 0 ? palette.col_crisis : palette.col_healthy);
        }

        // 右上角关闭按钮（固定留在顶行右端，同时保留已折行表头的垂直高度）
        const float after_hdr_y = ImGui::GetCursorPosY();
        const float close_x = ImGui::GetWindowContentRegionMax().x - close_w;
        ImGui::SetCursorPos(ImVec2(std::max(ImGui::GetCursorPosX(), close_x), hdr_row_y));
        if (ImGui::Button(close_label)) {
            setOpen(false);
        }
        if (after_hdr_y > ImGui::GetCursorPosY()) {
            ImGui::SetCursorPosY(after_hdr_y);
        }

        ImGui::Separator();

        if (mil_ptr == nullptr) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "正在同步要塞军团排班与装备快照...", "Syncing military schedule & equipment snapshot..."));
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            return rendered;
        }

        const MilitarySnapshot& mil = *mil_ptr;

        // 维护默认选中军团
        const SquadSnapshot* sel_sq = nullptr;
        for (const auto& sq : mil.squads) {
            if (sq.squad_id == selected_squad_id_) {
                sel_sq = &sq;
                break;
            }
        }
        if (sel_sq == nullptr && !mil.squads.empty()) {
            sel_sq = &mil.squads.front();
            selected_squad_id_ = sel_sq->squad_id;
        }

        // 2) 子页签切换（带图标 + 流式换行） + 装备覆盖汇总 + 朱砂火漆「一键补造缺口装备」主按钮
        auto viewTabBtn = [&](const char* lbl, ViewMode target, IconId icon, bool first) {
            const float cw = calcFilterChipWidthM4(lbl, icons != nullptr && icon != IconId::Count, scale);
            if (!first) {
                flowSameLineM4(cw, 5.0f * scale);
            }
            if (filterChip(lbl, lbl, view_mode_ == target, palette, scale, icon, icons)) {
                if (view_mode_ != target) {
                    cancelBrush();
                    view_mode_ = target;
                }
            }
        };

        viewTabBtn(uiText(en, "12月排班涂刷矩阵 (Regime)", "12-Month Schedule Matrix"),
                   ViewMode::ScheduleRegime,
                   IconId::SeasonSpring,
                   true);
        viewTabBtn(uiText(en, "士兵装备缺口矩阵 (Assign & Gaps)", "Soldier Equipment Gaps"),
                   ViewMode::EquipmentGaps,
                   IconId::Military,
                   false);

        char ok_buf[32];
        char wait_buf[32];
        char miss_buf[32];
        std::snprintf(ok_buf, sizeof(ok_buf), uiText(en, "全军齐:%d", "OK:%d"), total_equipped);
        std::snprintf(wait_buf, sizeof(wait_buf), uiText(en, "待领:%d", "Wait:%d"), total_pending);
        std::snprintf(miss_buf, sizeof(miss_buf), uiText(en, "缺货:%d", "Miss:%d"), total_missing);
        const float stat_w = ImGui::CalcTextSize(ok_buf).x + ImGui::CalcTextSize(wait_buf).x +
                             ImGui::CalcTextSize(miss_buf).x + 24.0f * scale;
        flowSameLineM4(stat_w, 12.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.healthy, "%s", ok_buf);
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(palette.warning, "%s", wait_buf);
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(total_missing > 0 ? palette.crisis : palette.text_secondary, "%s", miss_buf);

        // 朱砂火漆主操作按钮：「一键补造本军团缺口装备 (%d)」（保留原按钮文本与命令契约）
        const int32_t sel_craftable = (sel_sq != nullptr) ? sel_sq->craftable_missing_items : 0;
        const bool can_replenish_sq = (sel_sq != nullptr && sel_craftable > 0);
        char cta_buf[96];
        if (sel_sq != nullptr) {
            std::snprintf(cta_buf, sizeof(cta_buf),
                          uiText(en, "一键补造本军团缺口装备 (%d)", "Craft Missing Squad Gear (%d)"),
                          sel_craftable);
        } else {
            std::snprintf(cta_buf, sizeof(cta_buf),
                          "%s",
                          uiText(en, "一键补造本军团缺口装备 (0)", "Craft Missing Squad Gear (0)"));
        }
        const float cta_w = ImGui::CalcTextSize(cta_buf).x +
                            (icons != nullptr ? 44.0f * scale : (ImGui::GetStyle().FramePadding.x * 2.0f + 10.0f * scale));
        const float win_right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        if (win_right - ImGui::GetItemRectMax().x >= cta_w + 14.0f * scale) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - cta_w);
        }

        ImGui::BeginDisabled(!can_replenish_sq);
        bool cta_clicked = false;
        if (icons != nullptr) {
            cta_clicked = iconActionButton(cta_buf,
                                           IconId::Orders,
                                           cta_buf,
                                           can_replenish_sq,
                                           can_replenish_sq ? palette.col_seal_bg : 0,
                                           *icons,
                                           fonts,
                                           palette,
                                           scale,
                                           ImVec2(cta_w, 0.0f));
        } else {
            if (can_replenish_sq) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.seal_bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                      ImVec4(palette.seal_bg.x * 0.88f,
                                             palette.seal_bg.y * 0.88f,
                                             palette.seal_bg.z * 0.88f,
                                             1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, palette.on_seal);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.outline_strong);
            }
            cta_clicked = ImGui::Button(cta_buf, ImVec2(cta_w, 0.0f));
            if (can_replenish_sq) {
                ImGui::PopStyleColor(4);
            }
        }
        if (cta_clicked && sel_sq != nullptr) {
            const std::string sq_tr = sel_sq->display_name.empty()
                ? (std::string(uiText(en, "军团 #", "Squad #")) + std::to_string(sel_sq->squad_id))
                : svToStr(i18n.translateTerm(sel_sq->display_name, eff_mode));
            emitReplenishOrder(sel_sq->squad_id,
                               -1,
                               -1,
                               std::string(uiText(en, "已为「", "Queued missing gear craft orders for \"")) +
                                   sq_tr +
                                   uiText(en, "」提交缺口装备补造工单（自动扣减在途同款工单防重复）", "\" (deducting in-progress orders)"),
                               out_commands);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            if (can_replenish_sq) {
                ImGui::SetTooltip(uiText(en,
                                         "为当前选中军团的全部可制造装备与弹药缺口生成原版制造工单\n全军可补造缺口总计: %d 件",
                                         "Create work orders for all craftable missing gear & ammo of this squad\nTotal craftable across all squads: %d"),
                                  total_craftable);
            } else {
                ImGui::SetTooltip(uiText(en,
                                         "当前选中军团暂无可自动补造的缺口装备（全军可补造: %d 件）",
                                         "No craftable missing gear for selected squad (all squads: %d)"),
                                  total_craftable);
            }
        }

        // 2.5) 存在装备缺口时前置语义诊断提示条 (calloutBanner)
        if ((total_missing > 0 || sel_craftable > 0) && !show_replenish_banner_) {
            char gap_msg[192];
            std::snprintf(gap_msg,
                          sizeof(gap_msg),
                          uiText(en,
                                 "全军存在 %d 处装备缺口（可自动补造 %d 件）· 点击右上方火漆按钮或红标槽位即可一键排单补齐",
                                 "Fortress has %d missing gear slot(s) (%d craftable) — click the wax-seal button above or any red slot to craft"),
                          total_missing,
                          total_craftable);
            const char* jump_gaps_lbl = (view_mode_ == ViewMode::ScheduleRegime)
                ? uiText(en, "查看装备缺口", "Inspect Gaps")
                : nullptr;
            if (icons != nullptr) {
                if (calloutBanner("##M4GapCallout",
                                  AlertSeverity::Warning,
                                  IconId::AlertWarning,
                                  gap_msg,
                                  *icons,
                                  fonts,
                                  palette,
                                  scale,
                                  jump_gaps_lbl,
                                  false)) {
                    cancelBrush();
                    view_mode_ = ViewMode::EquipmentGaps;
                }
            } else {
                ImGui::TextColored(palette.warning, "! %s", gap_msg);
            }
        }

        // 3) 补造提交即时反馈条（支持一键切往 M3 工单面板查看）
        if (show_replenish_banner_) {
            if (ImGui::GetTime() > replenish_banner_expire_) {
                show_replenish_banner_ = false;
            } else {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.healthy_container);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::BeginChild("##M4ReplenishBanner",
                                      ImVec2(0.0f, 30.0f * scale),
                                      ImGuiChildFlags_Borders,
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(palette.healthy, "✓ %s", replenish_banner_text_.c_str());
                    ImGui::SameLine(0.0f, 10.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "前往工单面板查看 →", "View in Work Orders →"))) {
                        if (out_jump_to_orders != nullptr) {
                            *out_jump_to_orders = true;
                        }
                    }
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    if (ImGui::SmallButton("×##CloseBanner")) {
                        show_replenish_banner_ = false;
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor(2);
            }
        }

        // 4) 空军团兜底提示或主视图渲染
        if (mil.squads.empty()) {
            ImGui::Spacing();
            const int32_t filtered_ext = std::max<int32_t>(0, mil.total_world_squads);
            ImGui::TextColored(palette.text_secondary,
                               uiText(en,
                                      "当前要塞尚未组建本方军团（已过滤外部文明军团 %d 支）。",
                                      "No fortress squads formed yet (%d external squads filtered)."),
                               filtered_ext);
            ImGui::TextColored(palette.text_secondary, "%s",
                               uiText(en,
                                      "请先在原版军事界面创建小队后返回本面板进行 12 月排班涂刷与装备查缺补漏。",
                                      "Create a squad in the military screen first, then return here to paint schedules and fill gear gaps."));
        } else if (view_mode_ == ViewMode::ScheduleRegime) {
            renderScheduleRegimeView(scale, snapshot, mil, config, i18n, fonts, palette, icons, out_commands);
        } else {
            renderEquipmentGapsView(scale, mil, config, i18n, fonts, palette, icons, out_commands);
        }

    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return rendered;
}

} // namespace modern_ui
