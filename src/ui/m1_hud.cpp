#include "m1_hud.h"

#include "bridge/viewport_projector.h"
#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kHudBaseFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav;

constexpr float kCompactSingleRowMinEffW = 920.0f;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

const char* hotkeyActionLabel(HotkeyAction action, bool en) noexcept {
    switch (action) {
        case HotkeyAction::ToggleHud:      return uiText(en, "显示编年史界面", "Toggle Chronicle UI");
        case HotkeyAction::ToggleGlossary: return uiText(en, "切换词表/原文", "Toggle Glossary / Original");
        case HotkeyAction::ToggleLabor:    return uiText(en, "矮人职责矩阵", "Labor Matrix");
        case HotkeyAction::ToggleOrders:   return uiText(en, "工单流水线看板", "Work Orders");
        case HotkeyAction::ToggleMilitary: return uiText(en, "军团排班面板", "Military Schedule");
        case HotkeyAction::ToggleOverlay:  return uiText(en, "空间物流叠层", "Spatial Overlay");
    }
    return uiText(en, "显示编年史界面", "Toggle Chronicle UI");
}

std::string formatWakeCapsuleLabel(std::string_view chord, bool en) {
    if (chord.empty()) {
        return uiText(en, "编年史界面", "Chronicle UI");
    }
    std::string out = uiText(en, "编年史界面 [", "Chronicle UI [");
    out.append(chord.data(), chord.size());
    out.push_back(']');
    return out;
}

std::string formatTooltipHotkeyTag(std::string_view chord, bool en) {
    if (chord.empty()) {
        return uiText(en, "[未绑定]", "[Unbound]");
    }
    std::string out;
    out.reserve(chord.size() + 2);
    out.push_back('[');
    out.append(chord.data(), chord.size());
    out.push_back(']');
    return out;
}

std::string formatSuffixHotkeyLabel(std::string_view base, std::string_view chord, bool with_space) {
    if (chord.empty()) {
        return std::string(base.data(), base.size());
    }
    std::string out;
    out.reserve(base.size() + chord.size() + (with_space ? 3 : 2));
    out.append(base.data(), base.size());
    if (with_space) {
        out.push_back(' ');
    }
    out.push_back('[');
    out.append(chord.data(), chord.size());
    out.push_back(']');
    return out;
}

std::string formatPrefixHotkeyLabel(std::string_view chord, std::string_view base) {
    if (chord.empty()) {
        return std::string(base.data(), base.size());
    }
    std::string out;
    out.reserve(chord.size() + base.size() + 3);
    out.push_back('[');
    out.append(chord.data(), chord.size());
    out.append("] ");
    out.append(base.data(), base.size());
    return out;
}

std::string translateHotkeyError(std::string_view err, bool en) {
    if (err.find("DFCN") != std::string_view::npos) {
        return uiText(en,
                      "已拒绝：Shift+F1/F5/F6/F8 为 DFCN 汉化保留热键",
                      "Rejected: Shift+F1/F5/F6/F8 are reserved for DFCN");
    }
    if (err.find("Super/Win") != std::string_view::npos) {
        return uiText(en,
                      "已拒绝：不支持 Win/Super 修饰键",
                      "Rejected: Win/Super modifier is not supported");
    }
    if (err.find("Ctrl or Alt") != std::string_view::npos) {
        return uiText(en,
                      "已拒绝：字母与数字热键必须配合 Ctrl 或 Alt 修饰键",
                      "Rejected: letter/digit hotkeys require Ctrl or Alt");
    }
    if (err.find("Escape") != std::string_view::npos) {
        return uiText(en,
                      "已拒绝：Esc 保留用于关闭面板与取消录制",
                      "Rejected: Esc is reserved for closing panels and canceling");
    }
    if (err.find("Duplicate hotkey") != std::string_view::npos) {
        return uiText(en,
                      "已拒绝：该热键已被其他动作占用",
                      "Rejected: hotkey is already bound to another action");
    }
    return uiText(en,
                  "已拒绝：仅支持 F1-F12 或 Ctrl/Alt + 字母/数字组合键",
                  "Rejected: only F1-F12 or Ctrl/Alt + letter/digit chords are supported");
}

const char* stressTierLabel(uint8_t tier, bool en) noexcept {
    switch (tier) {
        case 0: return uiText(en, "愉悦振奋", "Elated");
        case 1: return uiText(en, "情绪平稳", "Calm");
        case 2: return uiText(en, "高压紧绷", "Stressed");
        case 3: return uiText(en, "濒临崩溃", "Critical");
        default: return uiText(en, "情绪平稳", "Calm");
    }
}

ImU32 stressTierColor(uint8_t tier, const ThemePalette& palette) noexcept {
    switch (tier) {
        case 0: return palette.col_healthy;
        case 1: return palette.col_info;
        case 2: return palette.col_warning;
        case 3: return palette.col_crisis;
        default: return palette.col_info;
    }
}

float stressTierFraction(uint8_t tier) noexcept {
    switch (tier) {
        case 0: return 0.22f;
        case 1: return 0.48f;
        case 2: return 0.76f;
        case 3: return 1.00f;
        default: return 0.50f;
    }
}

const char* severityLabel(AlertSeverity sev, bool en) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return uiText(en, "危机", "Crisis");
        case AlertSeverity::Warning: return uiText(en, "警告", "Warning");
        case AlertSeverity::Info:    return uiText(en, "通知", "Notice");
    }
    return uiText(en, "通知", "Notice");
}

ImVec4 severityColorVec(AlertSeverity sev, const ThemePalette& palette) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return palette.crisis;
        case AlertSeverity::Warning: return palette.warning;
        case AlertSeverity::Info:    return palette.info;
    }
    return palette.info;
}

IconId seasonIconId(std::string_view key) noexcept {
    if (key == "summer") return IconId::SeasonSummer;
    if (key == "autumn") return IconId::SeasonAutumn;
    if (key == "winter") return IconId::SeasonWinter;
    return IconId::SeasonSpring;
}

ImU32 seasonIconColor(std::string_view key, const ThemePalette& palette) noexcept {
    if (key == "summer") return palette.col_warning;
    if (key == "autumn") return palette.col_accent_primary;
    if (key == "winter") return palette.col_info;
    return palette.col_healthy;
}

IconId stressTierIcon(uint8_t tier) noexcept {
    switch (tier) {
        case 0: return IconId::MoodHappy;
        case 1: return IconId::MoodNeutral;
        case 2: return IconId::MoodStressed;
        case 3: return IconId::MoodCrisis;
        default: return IconId::MoodNeutral;
    }
}

IconId alertSeverityIcon(AlertSeverity sev) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return IconId::AlertCrisis;
        case AlertSeverity::Warning: return IconId::AlertWarning;
        case AlertSeverity::Info:    return IconId::AlertInfo;
    }
    return IconId::AlertInfo;
}

ImVec4 alertSeverityContainer(AlertSeverity sev, const ThemePalette& palette) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return palette.crisis_container;
        case AlertSeverity::Warning: return palette.warning_container;
        case AlertSeverity::Info:    return palette.info_container;
    }
    return palette.info_container;
}

std::string truncateUtf8ToWidth(const std::string& text,
                                ImFont* font,
                                float font_size,
                                float max_width) {
    if (text.empty() || max_width <= 8.0f) {
        return text;
    }
    ImFont* f = (font != nullptr) ? font : ImGui::GetFont();
    if (f == nullptr) {
        return text;
    }
    const float sz = (font_size > 0.0f) ? font_size : f->FontSize;
    if (f->CalcTextSizeA(sz, FLT_MAX, 0.0f, text.c_str()).x <= max_width) {
        return text;
    }
    const float ell_w = f->CalcTextSizeA(sz, FLT_MAX, 0.0f, "…").x;
    const float budget = std::max(0.0f, max_width - ell_w);
    size_t best = 0;
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t step = 1;
        if ((c & 0xE0u) == 0xC0u) step = 2;
        else if ((c & 0xF0u) == 0xE0u) step = 3;
        else if ((c & 0xF8u) == 0xF0u) step = 4;
        const size_t next = std::min(text.size(), i + step);
        const float w = f->CalcTextSizeA(sz, FLT_MAX, 0.0f, text.data(), text.data() + next).x;
        if (w > budget) {
            break;
        }
        best = next;
        i = next;
    }
    if (best == 0) {
        return "…";
    }
    return text.substr(0, best) + "…";
}

void drawIslandVerticalDivider(ImDrawList* dl,
                               float x,
                               float y0,
                               float y1,
                               const ThemePalette& palette) {
    if (dl != nullptr && y1 > y0) {
        dl->AddLine(ImVec2(x, y0), ImVec2(x, y1), palette.col_outline_subtle, 1.0f);
    }
}

float calcIconActionButtonWidth(IconId icon,
                                const char* label,
                                const FontManager& fonts,
                                float scale,
                                float explicit_w = 0.0f) {
    if (explicit_w > 0.0f) {
        return explicit_w;
    }
    ImFont* font = (fonts.bodyFont() != nullptr) ? fonts.bodyFont() : ImGui::GetFont();
    const float font_sz = (font != nullptr) ? font->FontSize : (15.0f * scale);
    const bool has_icon = (icon != IconId::Count);
    const bool has_label = (label != nullptr && label[0] != '\0');
    const ImVec2 text_sz = (has_label && font != nullptr)
        ? font->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label)
        : ImVec2(0.0f, 0.0f);
    const float pad_x = 10.0f * scale;
    const float icon_sz = 16.0f * scale;
    const float gap = (has_icon && has_label) ? (6.0f * scale) : 0.0f;
    return pad_x * 2.0f + (has_icon ? icon_sz : 0.0f) + gap + text_sz.x;
}

std::string formatTileSummaryLocalized(const FortressSnapshot& snapshot,
                                       const I18nManager& i18n,
                                       GlossaryMode mode) {
    const bool en = i18n.isEnglishUi();
    if (snapshot.selected_tile_summary.empty()) {
        return uiText(en, "地块", "Tile");
    }
    if (mode == GlossaryMode::Original) {
        return snapshot.selected_tile_summary;
    }
    std::string out;
    size_t pos = 0;
    bool first = true;
    while (pos <= snapshot.selected_tile_summary.size()) {
        const size_t sep = snapshot.selected_tile_summary.find(" | ", pos);
        const std::string_view part = (sep == std::string_view::npos)
            ? std::string_view(snapshot.selected_tile_summary).substr(pos)
            : std::string_view(snapshot.selected_tile_summary).substr(pos, sep - pos);
        if (!first) {
            out += " · ";
        }
        first = false;
        if (part.rfind("Magma ", 0) == 0) {
            out += uiText(en, "岩浆 ", "Magma ");
            out.append(part.substr(6));
        } else if (part.rfind("Water ", 0) == 0) {
            out += uiText(en, "积水 ", "Water ");
            out.append(part.substr(6));
        } else if (part == "Stockpile") {
            out += uiText(en, "储藏区", "Stockpile");
        } else if (part.rfind("Dig: ", 0) == 0) {
            const std::string_view dig_kind = part.substr(5);
            if (dig_kind == "Default") out += uiText(en, "挖掘", "Dig");
            else if (dig_kind == "Channel") out += uiText(en, "挖沟渠", "Channel");
            else if (dig_kind == "UpStair") out += uiText(en, "上行阶梯", "Up Stair");
            else if (dig_kind == "DownStair") out += uiText(en, "下行阶梯", "Down Stair");
            else if (dig_kind == "UpDownStair") out += uiText(en, "双向阶梯", "Up/Down Stair");
            else if (dig_kind == "Ramp") out += uiText(en, "挖坡道", "Ramp");
            else out += uiText(en, "挖掘标记", "Dig Designation");
        } else {
            out += svToStr(i18n.translateTerm(part, mode));
        }
        if (sep == std::string_view::npos) {
            break;
        }
        pos = sep + 3;
    }
    return out;
}

} // namespace

float M1Hud::topBarHeight(const ImVec2& display_size, float scale) noexcept {
    const float clamped = FontManager::clampScale(scale);
    const float eff_w = display_size.x / clamped;
    return (eff_w < kCompactSingleRowMinEffW) ? (88.0f * clamped) : (54.0f * clamped);
}

float M1Hud::bottomDockHeight(float scale,
                              bool ui_takeover_active,
                              bool hud_visible,
                              bool compact_icon_dock) noexcept {
    const float clamped = FontManager::clampScale(scale);
    if (ui_takeover_active) {
        if (!hud_visible) {
            return 0.0f;
        }
        return (compact_icon_dock ? 58.0f : 68.0f) * clamped;
    }
    return 62.0f * clamped;
}

void M1Hud::setSettingsOpen(bool open) noexcept {
    settings_open_ = open;
    if (open) {
        setSystemMenuOpen(false);
    } else {
        cancelHotkeyCapture();
        eraseRectAt(settings_rect_index_);
    }
}

void M1Hud::setSystemMenuOpen(bool open) noexcept {
    if (open) {
        setSettingsOpen(false);
        active_preview_ = PreviewModule::None;
        closeM6MaterialPicker();
        closeM6Drawer();
        closeM7Drawer();
        system_menu_open_ = true;
    } else {
        system_menu_open_ = false;
        eraseRectAt(system_menu_rect_index_);
    }
}

void M1Hud::cancelHotkeyCapture() noexcept {
    capturing_hotkey_ = false;
    hotkey_feedback_msg_.clear();
}

void M1Hud::notifyRejectedHotkeyCapture(std::string reason) {
    hotkey_feedback_msg_ = std::move(reason);
}

bool M1Hud::applyCapturedHotkeyChord(std::string_view raw_chord, ModConfig& config, bool en) {
    if (!capturing_hotkey_) {
        return false;
    }

    if (raw_chord.empty()) {
        std::string& slot = config.hotkeys.mutableGet(capturing_action_);
        const bool changed = !slot.empty();
        slot.clear();
        capturing_hotkey_ = false;
        hotkey_feedback_msg_.clear();
        return changed;
    }

    std::string canonical;
    std::string err;
    if (!normalizeHotkeyChord(raw_chord, canonical, err)) {
        hotkey_feedback_msg_ = translateHotkeyError(err, en);
        return false;
    }

    for (HotkeyAction other : kAllHotkeyActions) {
        if (other == capturing_action_) {
            continue;
        }
        if (config.hotkeys.get(other) == canonical) {
            hotkey_feedback_msg_ = std::string(uiText(en, "已拒绝：", "Rejected: ")) + canonical +
                                   uiText(en, " 已被「", " is already bound to \"") +
                                   hotkeyActionLabel(other, en) +
                                   uiText(en, "」占用，请先解绑或换用其他按键", "\". Unbind it or choose another key");
            return false;
        }
    }

    HotkeyBindings candidate = config.hotkeys;
    candidate.mutableGet(capturing_action_) = canonical;
    if (!normalizeAndValidateHotkeys(candidate, err)) {
        hotkey_feedback_msg_ = translateHotkeyError(err, en);
        return false;
    }

    const bool changed = (config.hotkeys != candidate);
    config.hotkeys = std::move(candidate);
    capturing_hotkey_ = false;
    hotkey_feedback_msg_.clear();
    return changed;
}

void M1Hud::eraseRectAt(size_t& tracked_index) noexcept {
    if (tracked_index < interactive_rects_.size()) {
        const size_t erased_idx = tracked_index;
        interactive_rects_.erase(
            interactive_rects_.begin() + static_cast<std::ptrdiff_t>(erased_idx));
        tracked_index = kNoRectIndex;
        auto adjust = [erased_idx](size_t& idx) noexcept {
            if (idx != kNoRectIndex && idx > erased_idx) {
                --idx;
            }
        };
        adjust(active_panel_rect_index_);
        adjust(settings_rect_index_);
        adjust(system_menu_rect_index_);
        adjust(overlay_rects_start_index_);
        adjust(m6_drawer_rect_index_);
        adjust(m6_picker_rect_index_);
        adjust(m7_drawer_rect_index_);
        adjust(m8_unit_rect_index_);
        adjust(m8_bld_rect_index_);
    } else {
        tracked_index = kNoRectIndex;
    }
}

void M1Hud::eraseActivePanelRect() noexcept {
    eraseRectAt(active_panel_rect_index_);
}

void M1Hud::eraseOverlayRects() noexcept {
    if (overlay_rects_start_index_ < interactive_rects_.size()) {
        interactive_rects_.resize(overlay_rects_start_index_);
    }
    overlay_rects_start_index_ = kNoRectIndex;
}

void M1Hud::setOverlayOpen(bool open) noexcept {
    m5_spatial_overlay_.setOpen(open);
    if (open) {
        setSystemMenuOpen(false);
    } else {
        eraseOverlayRects();
    }
}

void M1Hud::setLaborMatrixOpen(bool open) {
    if (open) {
        setSystemMenuOpen(false);
        closeM6All();
        closeM7All();
        m3_work_orders_.setOpen(false);
        m4_military_.setOpen(false);
        m8_inspector_stocks_.setStocksOpen(false);
        m9_civic_trade_.setOpen(false);
        active_preview_ = PreviewModule::None;
        m2_labor_matrix_.setOpen(true);
    } else {
        m2_labor_matrix_.setOpen(false);
        if (!hasActiveMainPanel()) {
            eraseActivePanelRect();
        }
    }
}

void M1Hud::setWorkOrdersOpen(bool open) {
    if (open) {
        setSystemMenuOpen(false);
        closeM6All();
        closeM7All();
        m2_labor_matrix_.setOpen(false);
        m4_military_.setOpen(false);
        m8_inspector_stocks_.setStocksOpen(false);
        m9_civic_trade_.setOpen(false);
        active_preview_ = PreviewModule::None;
        m3_work_orders_.setOpen(true);
    } else {
        m3_work_orders_.setOpen(false);
        if (!hasActiveMainPanel()) {
            eraseActivePanelRect();
        }
    }
}

void M1Hud::openWorkOrdersWithFocus(int32_t focus_order_id, bool highlight_latest) {
    m3_work_orders_.focusExternal(focus_order_id, highlight_latest);
    setWorkOrdersOpen(true);
}

void M1Hud::setMilitaryOpen(bool open) {
    if (open) {
        setSystemMenuOpen(false);
        closeM6All();
        closeM7All();
        m2_labor_matrix_.setOpen(false);
        m3_work_orders_.setOpen(false);
        m8_inspector_stocks_.setStocksOpen(false);
        m9_civic_trade_.setOpen(false);
        active_preview_ = PreviewModule::None;
        m4_military_.setOpen(true);
    } else {
        m4_military_.setOpen(false);
        if (!hasActiveMainPanel()) {
            eraseActivePanelRect();
        }
    }
}

void M1Hud::setStocksOpen(bool open) {
    if (open) {
        setSystemMenuOpen(false);
        closeM6All();
        closeM7All();
        m2_labor_matrix_.setOpen(false);
        m3_work_orders_.setOpen(false);
        m4_military_.setOpen(false);
        m9_civic_trade_.setOpen(false);
        active_preview_ = PreviewModule::None;
        m8_inspector_stocks_.setStocksOpen(true);
    } else {
        m8_inspector_stocks_.setStocksOpen(false);
        if (!hasActiveMainPanel()) {
            eraseActivePanelRect();
        }
    }
}

void M1Hud::openM9Tab(M9Tab tab) {
    setSystemMenuOpen(false);
    closeM6All();
    closeM7All();
    m2_labor_matrix_.setOpen(false);
    m3_work_orders_.setOpen(false);
    m4_military_.setOpen(false);
    m8_inspector_stocks_.setStocksOpen(false);
    active_preview_ = PreviewModule::None;
    m9_civic_trade_.openTab(tab);
}

void M1Hud::toggleM9Tab(M9Tab tab) {
    if (m9_civic_trade_.isOpen() && m9_civic_trade_.activeTab() == tab) {
        closeM9();
    } else {
        openM9Tab(tab);
    }
}

void M1Hud::closeM9() {
    m9_civic_trade_.setOpen(false);
    if (!hasActiveMainPanel()) {
        eraseActivePanelRect();
    }
}

void M1Hud::closeAllMainPanels() {
    m2_labor_matrix_.setOpen(false);
    m3_work_orders_.setOpen(false);
    m4_military_.setOpen(false);
    m8_inspector_stocks_.setStocksOpen(false);
    m9_civic_trade_.setOpen(false);
    eraseActivePanelRect();
}

void M1Hud::openM6Tab(M6Tab tab) {
    setSystemMenuOpen(false);
    closeAllMainPanels();
    closeM7All();
    active_preview_ = PreviewModule::None;
    m6_construction_dock_.openTab(tab);
}

void M1Hud::toggleM6Tab(M6Tab tab) {
    if (m6_construction_dock_.isDrawerOpen() && m6_construction_dock_.activeTab() == tab) {
        closeM6Drawer();
    } else {
        openM6Tab(tab);
    }
}

void M1Hud::closeM6Drawer() noexcept {
    m6_construction_dock_.closeDrawer();
    eraseRectAt(m6_drawer_rect_index_);
}

void M1Hud::closeM6MaterialPicker() noexcept {
    m6_construction_dock_.closeMaterialPicker();
    eraseRectAt(m6_picker_rect_index_);
}

void M1Hud::clearActiveM6Tool() noexcept {
    m6_construction_dock_.clearActiveTool();
    eraseRectAt(m6_picker_rect_index_);
}

void M1Hud::closeM6All() noexcept {
    m6_construction_dock_.closeAll();
    eraseRectAt(m6_picker_rect_index_);
    eraseRectAt(m6_drawer_rect_index_);
}

void M1Hud::openM7Tab(M7Tab tab) {
    setSystemMenuOpen(false);
    closeAllMainPanels();
    closeM6All();
    active_preview_ = PreviewModule::None;
    m7_zones_burrows_.openTab(tab);
}

void M1Hud::toggleM7Tab(M7Tab tab) {
    if (m7_zones_burrows_.isDrawerOpen() && m7_zones_burrows_.activeTab() == tab) {
        closeM7Drawer();
    } else {
        openM7Tab(tab);
    }
}

void M1Hud::openM7ZoneById(int32_t building_id) {
    setSystemMenuOpen(false);
    closeAllMainPanels();
    closeM6All();
    active_preview_ = PreviewModule::None;
    m7_zones_burrows_.openZoneById(building_id);
}

void M1Hud::closeM7Drawer() noexcept {
    m7_zones_burrows_.closeDrawer();
    eraseRectAt(m7_drawer_rect_index_);
}

void M1Hud::clearActiveM7Tool() noexcept {
    m7_zones_burrows_.clearActiveTool();
}

void M1Hud::closeM7All() noexcept {
    m7_zones_burrows_.closeAll();
    eraseRectAt(m7_drawer_rect_index_);
}

void M1Hud::openUnitInspector(int32_t unit_id) {
    setSystemMenuOpen(false);
    m8_inspector_stocks_.openUnitInspector(unit_id);
}

void M1Hud::openBuildingInspector(int32_t building_id) {
    setSystemMenuOpen(false);
    m8_inspector_stocks_.openBuildingInspector(building_id);
}

void M1Hud::closeUnitInspector() noexcept {
    m8_inspector_stocks_.closeUnitInspector();
    eraseRectAt(m8_unit_rect_index_);
}

void M1Hud::closeBuildingInspector() noexcept {
    m8_inspector_stocks_.closeBuildingInspector();
    eraseRectAt(m8_bld_rect_index_);
}

void M1Hud::closeM8Inspectors() noexcept {
    m8_inspector_stocks_.closeInspectors();
    eraseRectAt(m8_unit_rect_index_);
    eraseRectAt(m8_bld_rect_index_);
}

void M1Hud::closeM8All() noexcept {
    closeM8Inspectors();
    setStocksOpen(false);
}

FrontendDemandState M1Hud::demandState() const noexcept {
    FrontendDemandState state = m6_construction_dock_.buildDemandState(hovered_map_tile_);
    state.flags |= m7_zones_burrows_.demandFlags();
    m8_inspector_stocks_.appendDemandState(state);
    m9_civic_trade_.appendDemandState(state);
    return state;
}

bool M1Hud::hitTest(float x, float y) const noexcept {
    for (const HudRect& r : interactive_rects_) {
        if (r.contains(x, y)) {
            return true;
        }
    }
    return false;
}

void M1Hud::clearInteractiveRects() noexcept {
    m5_spatial_overlay_.setOpen(false);
    interactive_rects_.clear();
    active_panel_rect_index_ = kNoRectIndex;
    settings_rect_index_ = kNoRectIndex;
    system_menu_rect_index_ = kNoRectIndex;
    overlay_rects_start_index_ = kNoRectIndex;
    m6_drawer_rect_index_ = kNoRectIndex;
    m6_picker_rect_index_ = kNoRectIndex;
    m7_drawer_rect_index_ = kNoRectIndex;
    m8_unit_rect_index_ = kNoRectIndex;
    m8_bld_rect_index_ = kNoRectIndex;
}

void M1Hud::resetInteractiveRectsToWakeCapsule(const ImVec2& display_size,
                                               float scale,
                                               std::string_view toggle_hud_chord,
                                               bool en) {
    clearInteractiveRects();
    if (display_size.x <= 0.0f || display_size.y <= 0.0f) {
        return;
    }

    const float clamped = FontManager::clampScale(scale);
    const float pad = 10.0f * clamped;
    const std::string wake_lbl = formatWakeCapsuleLabel(toggle_hud_chord, en);
    float est_w = (toggle_hud_chord.empty() ? 88.0f : 136.0f) * clamped;
    float est_h = 28.0f * clamped;

    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetFont() != nullptr) {
        const ImVec2 text_sz = ImGui::CalcTextSize(wake_lbl.c_str());
        const ImVec2 frame_pad = ImGui::GetStyle().FramePadding;
        est_w = text_sz.x + frame_pad.x * 2.0f + 12.0f * clamped;
        est_h = text_sz.y + 8.0f * clamped;
    }

    const float max_x = display_size.x - pad;
    const float min_y = pad;
    interactive_rects_.push_back(HudRect{
        std::max(0.0f, max_x - est_w),
        min_y,
        max_x,
        min_y + est_h,
    });
}

void M1Hud::recordCurrentWindowRect() {
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    if (ws.x > 0.0f && ws.y > 0.0f) {
        interactive_rects_.push_back(HudRect{wp.x, wp.y, wp.x + ws.x, wp.y + ws.y});
    }
}

void M1Hud::emitSaveConfig(const ModConfig& config, std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::SaveConfig;
    cmd.config_payload = config;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitFocusCoord(const WorldCoord& coord, std::vector<UiCommand>& out_commands) {
    if (!coord.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = coord;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitTogglePause(std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::TogglePause;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitStepZLevel(int32_t dz, std::vector<UiCommand>& out_commands) {
    if (dz == 0) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::StepZLevel;
    cmd.pan_dz = dz;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitZoomViewport(int32_t delta, std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::ZoomViewport;
    cmd.zoom_delta = delta;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitSetSimSpeed(int32_t fps_target, std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::SetSimSpeed;
    cmd.sim_fps_target = fps_target;
    out_commands.push_back(std::move(cmd));
}

void M1Hud::emitTriggerSystemSave(SystemSaveAction action, std::vector<UiCommand>& out_commands) {
    UiCommand cmd{};
    cmd.type = CommandType::TriggerSystemSave;
    cmd.save_action = action;
    out_commands.push_back(std::move(cmd));
}

HudUpdateResult M1Hud::render(const ImVec2& display_size,
                              const FortressSnapshot& snapshot,
                              const TelemetryMetrics& telemetry,
                              double local_render_us,
                              ModConfig& config,
                              const I18nManager& i18n,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              const IconAtlas& icons,
                              const LocalizationStatus& loc_status,
                              std::vector<UiCommand>& out_commands) {
    HudUpdateResult res{};
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const float scale = FontManager::clampScale(config.ui_scale);
    interactive_rects_.clear();
    active_panel_rect_index_ = kNoRectIndex;
    settings_rect_index_ = kNoRectIndex;
    system_menu_rect_index_ = kNoRectIndex;
    overlay_rects_start_index_ = kNoRectIndex;
    m6_drawer_rect_index_ = kNoRectIndex;
    m6_picker_rect_index_ = kNoRectIndex;
    m7_drawer_rect_index_ = kNoRectIndex;
    m8_unit_rect_index_ = kNoRectIndex;
    m8_bld_rect_index_ = kNoRectIndex;

    if (snapshot.takeover_scope == TakeoverScope::SystemLifecycle) {
        was_in_lifecycle_ = true;
        dismissed_report_ids_.clear();
        hovered_map_tile_ = {};
        setSystemMenuOpen(false);
        active_preview_ = PreviewModule::None;
        closeAllMainPanels();
        closeM6All();
        closeM7All();
        closeM8All();
        setOverlayOpen(false);
        if (!snapshot.world_loaded) {
            m2_labor_matrix_.resetSessionState();
            m3_work_orders_.resetSessionState();
            m4_military_.resetSessionState();
            m5_spatial_overlay_.resetSessionState();
            m6_construction_dock_.resetSessionState();
            m7_zones_burrows_.resetSessionState();
            m8_inspector_stocks_.resetSessionState();
            m9_civic_trade_.resetSessionState();
        }

        interactive_rects_.push_back(HudRect{0.0f, 0.0f, display_size.x, display_size.y});

        bool toggle_settings = false;
        m10_lifecycle_.render(display_size,
                              scale,
                              snapshot,
                              config,
                              i18n,
                              fonts,
                              palette,
                              icons,
                              out_commands,
                              &toggle_settings);
        if (toggle_settings) {
            setSettingsOpen(!settings_open_);
        }
        if (settings_open_) {
            renderSettingsDrawer(display_size,
                                 scale,
                                 false,
                                 true,
                                 0.0f,
                                 telemetry,
                                 local_render_us,
                                 fonts,
                                 palette,
                                 icons,
                                 en,
                                 loc_status,
                                 config,
                                 res,
                                 out_commands);
        }
        return res;
    }

    if (was_in_lifecycle_) {
        was_in_lifecycle_ = false;
        m10_lifecycle_.resetSessionState();
    }

    const bool show_full_fortress_hud =
        snapshot.world_loaded && (snapshot.ui_takeover_active || snapshot.in_dwarfmode_default);
    const float bottom_reserve = bottomDockHeight(scale,
                                                  snapshot.ui_takeover_active,
                                                  config.hud_visible,
                                                  config.compact_icon_dock);
    const float bar_h = topBarHeight(display_size, scale);

    if (!snapshot.world_loaded) {
        dismissed_report_ids_.clear();
        hovered_map_tile_ = {};
        setSystemMenuOpen(false);
        closeAllMainPanels();
        m2_labor_matrix_.resetSessionState();
        m3_work_orders_.resetSessionState();
        m4_military_.resetSessionState();
        m5_spatial_overlay_.resetSessionState();
        m6_construction_dock_.resetSessionState();
        m7_zones_burrows_.resetSessionState();
        m8_inspector_stocks_.resetSessionState();
        m9_civic_trade_.resetSessionState();
    } else if (!show_full_fortress_hud) {
        setSettingsOpen(false);
        setSystemMenuOpen(false);
        hovered_map_tile_ = {};
        active_preview_ = PreviewModule::None;
        closeAllMainPanels();
        closeM6All();
        closeM7All();
        closeM8All();
    }

    if (!config.hud_visible) {
        active_preview_ = PreviewModule::None;
        closeAllMainPanels();
        closeM6All();
        closeM7All();
        closeM8All();
        setOverlayOpen(false);
        if (!snapshot.ui_takeover_active) {
            setSettingsOpen(false);
            setSystemMenuOpen(false);
        }
    }

    if (!config.hud_visible && !settings_open_ && !system_menu_open_) {
        if (!snapshot.ui_takeover_active) {
            renderWakeCapsule(display_size, scale, palette, en, config, res, out_commands);
        } else if (snapshot.saving_in_progress) {
            renderSavingBanner(display_size, 0.0f, scale, palette, en);
        }
        return res;
    }

    if (config.hud_visible) {
        if (!snapshot.world_loaded) {
            active_preview_ = PreviewModule::None;
            renderMainMenuBadge(display_size, scale, palette, en, loc_status, config, res, out_commands);
        } else if (show_full_fortress_hud) {
            if (snapshot.ui_takeover_active) {
                renderMapCursorCanvas(display_size, scale, snapshot, palette);
                m6_construction_dock_.renderPreviewCanvas(display_size, scale, snapshot, hovered_map_tile_, palette, en);
                m7_zones_burrows_.renderPreviewCanvas(display_size, scale, snapshot, hovered_map_tile_, palette, en);
            }
            renderFortressTopBar(display_size, scale, snapshot, i18n, fonts, palette, icons, config, res, out_commands);
            // M5 纯背景画布绘制于顶栏之后、警报栈/速查卡/模态面板之前，严禁注册 interactive_rects_
            m5_spatial_overlay_.renderBackground(display_size,
                                                 bar_h,
                                                 scale,
                                                 hasActiveMainPanel(),
                                                 snapshot,
                                                 config,
                                                 i18n,
                                                 palette,
                                                 bottom_reserve);
            if (active_preview_ != PreviewModule::None) {
                renderDockPreviewPopover(display_size, scale, fonts, palette, en);
            }
            float selected_card_min_y = 0.0f;
            const bool show_map_selection = !hasActiveMainPanel() &&
                !hasActiveM8Inspector() && !isM6DrawerOpen() && !isM7DrawerOpen() &&
                !settings_open_ && !system_menu_open_;
            if (show_map_selection && (snapshot.selected_unit.present || snapshot.selected_building.present)) {
                selected_card_min_y = renderSelectedEntityCard(display_size,
                                                               bottom_reserve,
                                                               scale,
                                                               snapshot,
                                                               i18n,
                                                               fonts,
                                                               palette,
                                                               icons,
                                                               eff_mode,
                                                               out_commands);
            }
            if (!snapshot.alerts.empty() &&
                !hasActiveMainPanel() &&
                !hasActiveM8Inspector() &&
                !settings_open_ &&
                !system_menu_open_) {
                renderAlertStack(display_size,
                                 bottom_reserve,
                                 selected_card_min_y,
                                 scale,
                                 snapshot,
                                 i18n,
                                 fonts,
                                 palette,
                                 icons,
                                 eff_mode,
                                 out_commands);
            }
            if (snapshot.ui_takeover_active &&
                !hasActiveMainPanel() &&
                !hasActiveM8Inspector() &&
                !settings_open_ &&
                !system_menu_open_) {
                renderMinimapIsland(display_size,
                                    bar_h,
                                    bottom_reserve,
                                    scale,
                                    snapshot,
                                    fonts,
                                    palette,
                                    icons,
                                    en,
                                    config,
                                    res,
                                    out_commands);
            }
            if (snapshot.ui_takeover_active) {
                if (snapshot.selected_map_coord.valid() && show_map_selection) {
                    renderSelectedTileCapsule(display_size,
                                              bottom_reserve,
                                              scale,
                                              snapshot,
                                              i18n,
                                              fonts,
                                              palette,
                                              icons,
                                              config,
                                              out_commands);
                }
                renderBottomDock(display_size, scale, snapshot, i18n, fonts, palette, icons, config, out_commands);
            }
            if (m6_construction_dock_.isDrawerOpen()) {
                ImVec2 m6_pos{};
                ImVec2 m6_sz{};
                if (m6_construction_dock_.renderDrawer(display_size,
                                                       bar_h,
                                                       bottom_reserve,
                                                       scale,
                                                       snapshot,
                                                       hovered_map_tile_,
                                                       config,
                                                       i18n,
                                                       fonts,
                                                       palette,
                                                       icons,
                                                       out_commands,
                                                       &m6_pos,
                                                       &m6_sz) &&
                    m6_construction_dock_.isDrawerOpen() &&
                    m6_sz.x > 0.0f && m6_sz.y > 0.0f) {
                    m6_drawer_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{m6_pos.x, m6_pos.y, m6_pos.x + m6_sz.x, m6_pos.y + m6_sz.y});
                }
            }
            if (m6_construction_dock_.isMaterialPickerOpen()) {
                ImVec2 mp_pos{};
                ImVec2 mp_sz{};
                if (m6_construction_dock_.renderMaterialPicker(display_size,
                                                               bar_h,
                                                               bottom_reserve,
                                                               scale,
                                                               snapshot,
                                                               config,
                                                               i18n,
                                                               fonts,
                                                               palette,
                                                               out_commands,
                                                               &mp_pos,
                                                               &mp_sz,
                                                               &icons) &&
                    m6_construction_dock_.isMaterialPickerOpen() &&
                    mp_sz.x > 0.0f && mp_sz.y > 0.0f) {
                    m6_picker_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{mp_pos.x, mp_pos.y, mp_pos.x + mp_sz.x, mp_pos.y + mp_sz.y});
                }
            }
            if (m7_zones_burrows_.isDrawerOpen()) {
                ImVec2 m7_pos{};
                ImVec2 m7_sz{};
                int32_t inspect_bld_id = -1;
                if (m7_zones_burrows_.renderDrawer(display_size,
                                                   bar_h,
                                                   bottom_reserve,
                                                   scale,
                                                   snapshot,
                                                   config,
                                                   i18n,
                                                   fonts,
                                                   palette,
                                                   out_commands,
                                                   &m7_pos,
                                                   &m7_sz,
                                                   &inspect_bld_id,
                                                   &icons) &&
                    m7_zones_burrows_.isDrawerOpen() &&
                    m7_sz.x > 0.0f && m7_sz.y > 0.0f) {
                    m7_drawer_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{m7_pos.x, m7_pos.y, m7_pos.x + m7_sz.x, m7_pos.y + m7_sz.y});
                }
                if (inspect_bld_id >= 0) {
                    openBuildingInspector(inspect_bld_id);
                }
            }
            if (m8_inspector_stocks_.isUnitInspectorOpen()) {
                ImVec2 u_pos{};
                ImVec2 u_sz{};
                if (m8_inspector_stocks_.renderUnitInspector(display_size,
                                                             bar_h,
                                                             bottom_reserve,
                                                             scale,
                                                             snapshot,
                                                             config,
                                                             i18n,
                                                             fonts,
                                                             palette,
                                                             out_commands,
                                                             &u_pos,
                                                             &u_sz,
                                                             &icons) &&
                    m8_inspector_stocks_.isUnitInspectorOpen() &&
                    u_sz.x > 0.0f && u_sz.y > 0.0f) {
                    m8_unit_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{u_pos.x, u_pos.y, u_pos.x + u_sz.x, u_pos.y + u_sz.y});
                }
            }
            if (m8_inspector_stocks_.isBuildingInspectorOpen()) {
                ImVec2 b_pos{};
                ImVec2 b_sz{};
                int32_t open_zone_drawer_id = -1;
                if (m8_inspector_stocks_.renderBuildingInspector(display_size,
                                                                 bar_h,
                                                                 bottom_reserve,
                                                                 scale,
                                                                 snapshot,
                                                                 config,
                                                                 i18n,
                                                                 fonts,
                                                                 palette,
                                                                 out_commands,
                                                                 &b_pos,
                                                                 &b_sz,
                                                                 &open_zone_drawer_id,
                                                                 &icons) &&
                    m8_inspector_stocks_.isBuildingInspectorOpen() &&
                    b_sz.x > 0.0f && b_sz.y > 0.0f) {
                    m8_bld_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{b_pos.x, b_pos.y, b_pos.x + b_sz.x, b_pos.y + b_sz.y});
                }
                if (open_zone_drawer_id >= 0) {
                    closeBuildingInspector();
                    openM7ZoneById(open_zone_drawer_id);
                }
            }
            if (m4_military_.isOpen()) {
                ImVec2 m4_pos{};
                ImVec2 m4_sz{};
                bool jump_to_orders = false;
                if (m4_military_.render(display_size,
                                        bar_h,
                                        bottom_reserve,
                                        scale,
                                        snapshot,
                                        config,
                                        i18n,
                                        fonts,
                                        palette,
                                        out_commands,
                                        &m4_pos,
                                        &m4_sz,
                                        &jump_to_orders,
                                        &icons)) {
                    if (jump_to_orders) {
                        openWorkOrdersWithFocus(-1, true);
                    } else if (m4_military_.isOpen() && m4_sz.x > 0.0f && m4_sz.y > 0.0f) {
                        active_panel_rect_index_ = interactive_rects_.size();
                        interactive_rects_.push_back(
                            HudRect{m4_pos.x, m4_pos.y, m4_pos.x + m4_sz.x, m4_pos.y + m4_sz.y});
                    }
                }
            }
            if (m2_labor_matrix_.isOpen()) {
                ImVec2 m2_pos{};
                ImVec2 m2_sz{};
                if (m2_labor_matrix_.render(display_size,
                                            bar_h,
                                            bottom_reserve,
                                            scale,
                                            snapshot,
                                            config,
                                            i18n,
                                            fonts,
                                            palette,
                                            out_commands,
                                            &m2_pos,
                                            &m2_sz,
                                            &icons) &&
                    m2_labor_matrix_.isOpen() &&
                    m2_sz.x > 0.0f && m2_sz.y > 0.0f) {
                    active_panel_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{m2_pos.x, m2_pos.y, m2_pos.x + m2_sz.x, m2_pos.y + m2_sz.y});
                }
            } else if (m3_work_orders_.isOpen()) {
                ImVec2 m3_pos{};
                ImVec2 m3_sz{};
                if (m3_work_orders_.render(display_size,
                                           bar_h,
                                           bottom_reserve,
                                           scale,
                                           snapshot,
                                           config,
                                           i18n,
                                           fonts,
                                           palette,
                                           out_commands,
                                           &m3_pos,
                                           &m3_sz,
                                           &icons) &&
                    m3_work_orders_.isOpen() &&
                    m3_sz.x > 0.0f && m3_sz.y > 0.0f) {
                    active_panel_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{m3_pos.x, m3_pos.y, m3_pos.x + m3_sz.x, m3_pos.y + m3_sz.y});
                }
            } else if (m8_inspector_stocks_.isStocksOpen()) {
                ImVec2 sk_pos{};
                ImVec2 sk_sz{};
                if (m8_inspector_stocks_.renderStocksKitchen(display_size,
                                                             bar_h,
                                                             bottom_reserve,
                                                             scale,
                                                             snapshot,
                                                             config,
                                                             i18n,
                                                             fonts,
                                                             palette,
                                                             out_commands,
                                                             &sk_pos,
                                                             &sk_sz,
                                                             &icons) &&
                    m8_inspector_stocks_.isStocksOpen() &&
                    sk_sz.x > 0.0f && sk_sz.y > 0.0f) {
                    active_panel_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{sk_pos.x, sk_pos.y, sk_pos.x + sk_sz.x, sk_pos.y + sk_sz.y});
                }
            } else if (m9_civic_trade_.isOpen()) {
                ImVec2 m9_pos{};
                ImVec2 m9_sz{};
                int32_t inspect_unit_id = -1;
                if (m9_civic_trade_.render(display_size,
                                           bar_h,
                                           bottom_reserve,
                                           scale,
                                           snapshot,
                                           config,
                                           i18n,
                                           fonts,
                                           palette,
                                           out_commands,
                                           &m9_pos,
                                           &m9_sz,
                                           &inspect_unit_id,
                                           &icons) &&
                    m9_civic_trade_.isOpen() &&
                    m9_sz.x > 0.0f && m9_sz.y > 0.0f) {
                    active_panel_rect_index_ = interactive_rects_.size();
                    interactive_rects_.push_back(
                        HudRect{m9_pos.x, m9_pos.y, m9_pos.x + m9_sz.x, m9_pos.y + m9_sz.y});
                }
                if (inspect_unit_id >= 0) {
                    openUnitInspector(inspect_unit_id);
                }
            }
            if (snapshot.saving_in_progress) {
                renderSavingBanner(display_size, bar_h, scale, palette, en);
            }
        } else {
            // 原版子菜单下仅显示右上角避让胶囊，不绘制警报栈与左下速查卡
            active_preview_ = PreviewModule::None;
            renderSubmenuAvoidanceCapsule(display_size, scale, snapshot, palette, en, out_commands);
        }
    }

    if (settings_open_) {
        renderSettingsDrawer(display_size,
                             scale,
                             show_full_fortress_hud,
                             snapshot.ui_takeover_active,
                             bottom_reserve,
                             telemetry,
                             local_render_us,
                             fonts,
                             palette,
                             icons,
                             en,
                             loc_status,
                             config,
                             res,
                             out_commands);
    }

    if (system_menu_open_) {
        renderSystemMenu(display_size,
                         config.hud_visible ? bar_h : 0.0f,
                         bottom_reserve,
                         scale,
                         snapshot,
                         i18n,
                         fonts,
                         palette,
                         icons,
                         config,
                         out_commands);
    }

    if (config.hud_visible && show_full_fortress_hud) {
        std::vector<OverlayHitRect> blocked_hud_rects;
        blocked_hud_rects.reserve(interactive_rects_.size());
        for (const auto& r : interactive_rects_) {
            blocked_hud_rects.push_back(OverlayHitRect{r.min_x, r.min_y, r.max_x, r.max_y});
        }
        std::vector<OverlayHitRect> overlay_rects;
        m5_spatial_overlay_.renderControlsAndHover(display_size,
                                                   bar_h,
                                                   scale,
                                                   hasActiveMainPanel(),
                                                   snapshot,
                                                   config,
                                                   i18n,
                                                   palette,
                                                   blocked_hud_rects,
                                                   overlay_rects,
                                                   out_commands,
                                                   bottom_reserve);
        if (!overlay_rects.empty()) {
            overlay_rects_start_index_ = interactive_rects_.size();
            for (const auto& r : overlay_rects) {
                interactive_rects_.push_back(HudRect{r.min_x, r.min_y, r.max_x, r.max_y});
            }
        }
    }

    return res;
}

void M1Hud::renderWakeCapsule(const ImVec2& display_size,
                              float scale,
                              const ThemePalette& palette,
                              bool en,
                              ModConfig& config,
                              HudUpdateResult& res,
                              std::vector<UiCommand>& out_commands) {
    const float pad = 10.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x - pad, pad), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * scale, 4.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.72f));

    if (ImGui::Begin("##ModernUiWakeCapsule", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        const std::string wake_lbl = formatWakeCapsuleLabel(config.hotkeys.toggle_hud, en);
        if (ImGui::SmallButton(wake_lbl.c_str())) {
            config.hud_visible = true;
            res.config_changed = true;
            emitSaveConfig(config, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            if (!config.hotkeys.toggle_hud.empty()) {
                ImGui::SetTooltip(uiText(en,
                                         "点击或按 %s 恢复编年史界面",
                                         "Click or press %s to restore Chronicle UI"),
                                  config.hotkeys.toggle_hud.c_str());
            } else {
                ImGui::SetTooltip("%s", uiText(en,
                                               "点击恢复编年史界面 (热键未绑定)",
                                               "Click to restore Chronicle UI (hotkey unbound)"));
            }
        }
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             ImGui::GetWindowPos(),
                             ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x,
                                    ImGui::GetWindowPos().y + ImGui::GetWindowSize().y),
                             palette,
                             scale,
                             false);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void M1Hud::renderMainMenuBadge(const ImVec2& display_size,
                                float scale,
                                const ThemePalette& palette,
                                bool en,
                                const LocalizationStatus& loc_status,
                                ModConfig& config,
                                HudUpdateResult& res,
                                std::vector<UiCommand>& out_commands) {
    const float pad = 12.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x - pad, pad), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(11.0f * scale, 7.0f * scale));

    if (ImGui::Begin("##ModernUiMainMenuBadge", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        ImGui::TextColored(palette.border_gold,
                           "%s",
                           uiText(en, "矮人要塞 · 编年史界面", "Dwarf Fortress · Chronicle UI"));
        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::TextDisabled("|");
        ImGui::SameLine(0.0f, 8.0f * scale);

        if (loc_status.dfcn_detected) {
            ImGui::TextColored(palette.healthy,
                               uiText(en,
                                      "DFCN词库: 已挂载(%zu条/%zu模板)",
                                      "DFCN: Mounted (%zu terms / %zu templates)"),
                               loc_status.dfcn_entries,
                               loc_status.dfcn_templates);
        } else {
            ImGui::TextColored(palette.warning,
                               uiText(en,
                                      "DFCN词库: 未检测到(内置%zu条)",
                                      "DFCN: Not detected (%zu built-in)"),
                               loc_status.builtin_entries);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::TextDisabled("|");
        ImGui::SameLine(0.0f, 8.0f * scale);

        const std::string mode_btn = formatPrefixHotkeyLabel(
            config.hotkeys.toggle_glossary,
            (config.glossary_mode == GlossaryMode::GlossaryLookup)
                ? uiText(en, "词表模式", "Glossary")
                : uiText(en, "原文模式", "Original"));
        if (ImGui::SmallButton(mode_btn.c_str())) {
            config.glossary_mode = (config.glossary_mode == GlossaryMode::GlossaryLookup)
                ? GlossaryMode::Original
                : GlossaryMode::GlossaryLookup;
            res.config_changed = true;
            emitSaveConfig(config, out_commands);
        }

        ImGui::SameLine(0.0f, 6.0f * scale);
        const std::string settings_btn = formatPrefixHotkeyLabel(
            config.hotkeys.toggle_hud, uiText(en, "设置", "Settings"));
        if (ImGui::SmallButton(settings_btn.c_str())) {
            setSettingsOpen(!settings_open_);
        }

        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            setSettingsOpen(!settings_open_);
        }

        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             win_pos,
                             ImVec2(win_pos.x + win_sz.x, win_pos.y + win_sz.y),
                             palette,
                             scale,
                             true);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M1Hud::renderFortressTopBar(const ImVec2& display_size,
                                 float scale,
                                 const FortressSnapshot& snapshot,
                                 const I18nManager& i18n,
                                 const FontManager& fonts,
                                 const ThemePalette& palette,
                                 const IconAtlas& icons,
                                 ModConfig& config,
                                 HudUpdateResult& res,
                                 std::vector<UiCommand>& out_commands) {
    const float eff_w = display_size.x / scale;
    const bool double_row = (eff_w < kCompactSingleRowMinEffW);
    const bool takeover = snapshot.ui_takeover_active;
    const float bar_h = topBarHeight(display_size, scale);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(display_size.x, bar_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    constexpr ImGuiWindowFlags kTopIslandHostFlags =
        kHudBaseFlags |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (ImGui::Begin("##ModernUiTopBar", nullptr, kTopIslandHostFlags)) {
        const bool en = i18n.isEnglishUi();
        const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const auto& surv = snapshot.survival;
        const auto& cal = snapshot.calendar;

        const bool drink_zero = (surv.drinks <= 0);
        const bool food_zero = (surv.food <= 0);
        const ImU32 drink_col = drink_zero
            ? palette.col_crisis
            : (surv.drinks < std::max(10, surv.citizens) ? palette.col_warning : palette.col_healthy);
        const ImU32 food_col = food_zero
            ? palette.col_crisis
            : (surv.food < std::max(10, surv.citizens) ? palette.col_warning : palette.col_healthy);
        const ImU32 bed_col = (surv.free_beds <= 0) ? palette.col_warning : palette.col_text_primary;
        const ImU32 wound_col = (surv.wounded_citizens > 0) ? palette.col_crisis : palette.col_text_secondary;

        const std::string season_text = svToStr(
            i18n.translateTerm(cal.season_key.empty() ? std::string_view("spring") : std::string_view(cal.season_key),
                               eff_mode));

        auto showPopulationTooltip = [&]() {
            ImGui::BeginTooltip();
            if (!snapshot.fortress_name.empty()) {
                ImGui::TextColored(palette.accent_primary, "%s", snapshot.fortress_name.c_str());
                if (!snapshot.fortress_translated_name.empty()) {
                    ImGui::TextColored(palette.text_secondary, "%s", snapshot.fortress_translated_name.c_str());
                }
            } else {
                ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "要塞人口概览", "Fortress Population"));
            }
            ImGui::Separator();
            ImGui::Text(uiText(en, "市民总数: %d", "Citizens: %d"), surv.citizens);
            ImGui::Text(uiText(en, "成年市民: %d", "Adults: %d"), std::max(0, surv.citizens - surv.children));
            ImGui::Text(uiText(en, "儿童与婴儿: %d", "Children & Babies: %d"), surv.children);
            ImGui::Text(uiText(en, "外来访客: %d", "Visitors: %d"), surv.visitors);
            ImGui::Text(uiText(en, "牲畜宠物: %d", "Pets & Livestock: %d"), surv.pets_livestock);
            ImGui::EndTooltip();
        };

        auto showStressTooltip = [&]() {
            const auto& st = snapshot.stress;
            const int32_t total = std::max(0, st.crisis_count) + std::max(0, st.high_count) +
                                  std::max(0, st.neutral_count) + std::max(0, st.happy_count);
            auto pct = [total](int32_t v) -> float {
                return (total > 0) ? (100.0f * static_cast<float>(std::max(0, v)) / static_cast<float>(total)) : 0.0f;
            };
            ImGui::BeginTooltip();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "市民情绪分布 (共 %d 人)", "Citizen Mood (%d total)"),
                               total);
            ImGui::Separator();
            ImGui::TextColored(palette.healthy, uiText(en, "愉悦振奋: %d (%.1f%%)", "Elated: %d (%.1f%%)"), st.happy_count, pct(st.happy_count));
            ImGui::TextColored(palette.info, uiText(en, "平稳正常: %d (%.1f%%)", "Calm: %d (%.1f%%)"), st.neutral_count, pct(st.neutral_count));
            ImGui::TextColored(palette.warning, uiText(en, "高压紧绷: %d (%.1f%%)", "Stressed: %d (%.1f%%)"), st.high_count, pct(st.high_count));
            ImGui::TextColored(palette.crisis, uiText(en, "崩溃高危: %d (%.1f%%)", "Critical: %d (%.1f%%)"), st.crisis_count, pct(st.crisis_count));
            ImGui::EndTooltip();
        };

        auto showSurvivalTooltip = [&]() {
            ImGui::BeginTooltip();
            ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "核心生存物资与人口", "Key Supplies & Population"));
            ImGui::Separator();
            ImGui::Text(uiText(en,
                               "市民: %d | 儿童: %d | 访客: %d | 牲畜: %d",
                               "Citizens: %d | Children: %d | Visitors: %d | Livestock: %d"),
                        surv.citizens, surv.children, surv.visitors, surv.pets_livestock);
            ImGui::Separator();
            ImGui::Text(uiText(en, "酒水储备: %d%s", "Drinks: %d%s"),
                        surv.drinks, drink_zero ? uiText(en, " [告急]", " [CRITICAL]") : "");
            ImGui::Text(uiText(en, "食物储备: %d%s", "Food: %d%s"),
                        surv.food, food_zero ? uiText(en, " [告急]", " [CRITICAL]") : "");
            ImGui::Text(uiText(en, "原木库存: %d", "Logs: %d"), surv.logs);
            ImGui::Text(uiText(en, "燃料焦炭: %d", "Fuel: %d"), surv.fuel_coal);
            ImGui::Text(uiText(en, "空闲床铺: %d", "Free Beds: %d"), surv.free_beds);
            ImGui::Text(uiText(en, "受伤市民: %d", "Wounded: %d"), surv.wounded_citizens);
            ImGui::EndTooltip();
        };

        // ------------------------------------------------------------------
        // 1. 左上态势浮岛（要塞标识 + 4档情绪微表情 + 无框物资列 + 季节历法）
        // ------------------------------------------------------------------
        const float outer_margin_x = 10.0f * scale;
        const float status_y0 = (double_row ? 4.0f : 6.0f) * scale;
        const float status_h = (double_row ? 40.0f : 44.0f) * scale;
        const float status_pad_x = (double_row ? 8.0f : 10.0f) * scale;
        const float section_gap = (double_row || (!takeover && eff_w < 1180.0f)) ? (6.0f * scale) : (8.0f * scale);

        const bool show_all_6_metrics =
            (takeover && eff_w >= 1040.0f) || (!takeover && eff_w >= 1480.0f);
        const bool show_4_metrics = !show_all_6_metrics &&
            ((takeover && eff_w >= 920.0f) || (!takeover && eff_w >= 1180.0f) || (double_row && eff_w >= 620.0f));
        const bool compact_date = double_row || (!takeover && eff_w < 1220.0f);
        const bool compact_mood = double_row || (!takeover && eff_w < 1180.0f);

        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        float cur_x = outer_margin_x + status_pad_x;
        const float island_cy = status_y0 + status_h * 0.5f;
        const float div_y0 = status_y0 + 7.0f * scale;
        const float div_y1 = status_y0 + status_h - 7.0f * scale;

        ImFont* title_f = (fonts.titleFont() != nullptr) ? fonts.titleFont() : ImGui::GetFont();
        ImFont* body_f = (fonts.bodyFont() != nullptr) ? fonts.bodyFont() : ImGui::GetFont();
        ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        const float title_sz = (title_f != nullptr) ? title_f->FontSize : (17.5f * scale);
        const float body_sz = (body_f != nullptr) ? body_f->FontSize : (15.0f * scale);
        const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (11.5f * scale);

        // (1) 要塞标识（主行：fortress_name 或“要塞”；副行：translated_name 或“市民 N”）
        {
            const std::string raw_title = snapshot.fortress_name.empty()
                ? std::string(uiText(en, "要塞", "Fortress"))
                : snapshot.fortress_name;
            char pop_sub[48];
            std::snprintf(pop_sub, sizeof(pop_sub), uiText(en, "市民 %d", "Pop %d"), static_cast<int>(surv.citizens));
            const bool use_translated_sub = !snapshot.fortress_translated_name.empty();
            const std::string raw_sub = use_translated_sub ? snapshot.fortress_translated_name : std::string(pop_sub);

            const float max_id_w = double_row
                ? (64.0f * scale)
                : ((!takeover && eff_w < 1180.0f) ? (72.0f * scale) : (104.0f * scale));
            ImFont* name_font = (double_row || (!takeover && eff_w < 1180.0f)) ? body_f : title_f;
            const float name_font_sz = (name_font != nullptr) ? name_font->FontSize : body_sz;
            const std::string disp_title = truncateUtf8ToWidth(raw_title, name_font, name_font_sz, max_id_w);
            const std::string disp_sub = truncateUtf8ToWidth(raw_sub, cap_f, cap_sz, max_id_w);

            const ImVec2 t_sz = (name_font != nullptr)
                ? name_font->CalcTextSizeA(name_font_sz, FLT_MAX, 0.0f, disp_title.c_str())
                : ImGui::CalcTextSize(disp_title.c_str());
            const ImVec2 s_sz = (cap_f != nullptr)
                ? cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, disp_sub.c_str())
                : ImGui::CalcTextSize(disp_sub.c_str());
            const float pop_icon_sz = use_translated_sub ? 0.0f : (11.0f * scale);
            const float pop_icon_gap = use_translated_sub ? 0.0f : (3.0f * scale);
            const float sub_total_w = pop_icon_sz + pop_icon_gap + s_sz.x;
            const float block_w = std::max(t_sz.x, sub_total_w);
            const float block_h = t_sz.y + 1.0f * scale + std::max(pop_icon_sz, s_sz.y);
            const float block_y = island_cy - block_h * 0.5f;

            ImGui::SetCursorScreenPos(ImVec2(cur_x, status_y0));
            ImGui::Dummy(ImVec2(block_w, status_h));
            if (ImGui::IsItemHovered()) {
                showPopulationTooltip();
            }

            if (name_font != nullptr) {
                dl->AddText(name_font, name_font_sz, ImVec2(cur_x, block_y), palette.col_accent_primary, disp_title.c_str());
            } else {
                dl->AddText(ImVec2(cur_x, block_y), palette.col_accent_primary, disp_title.c_str());
            }

            float sx = cur_x;
            const float sy = block_y + t_sz.y + 1.0f * scale;
            if (!use_translated_sub) {
                icons.drawIcon(dl,
                               IconId::Population,
                               ImVec2(sx, sy + (std::max(pop_icon_sz, s_sz.y) - pop_icon_sz) * 0.5f),
                               ImVec2(sx + pop_icon_sz, sy + (std::max(pop_icon_sz, s_sz.y) + pop_icon_sz) * 0.5f),
                               palette.col_text_secondary);
                sx += pop_icon_sz + pop_icon_gap;
            }
            if (cap_f != nullptr) {
                dl->AddText(cap_f, cap_sz, ImVec2(sx, sy), palette.col_text_secondary, disp_sub.c_str());
            } else {
                dl->AddText(ImVec2(sx, sy), palette.col_text_secondary, disp_sub.c_str());
            }

            cur_x += block_w + section_gap;
        }

        drawIslandVerticalDivider(dl, cur_x, div_y0, div_y1, palette);
        cur_x += 1.0f + section_gap;

        // (2) 4 档矮人情绪微表情条（图标 + 下方人数 + 底部 4px 细圆角色条）
        {
            struct MoodCell {
                IconId icon;
                int32_t count;
                ImU32 col;
            };
            const std::array<MoodCell, 4> cells = {{
                {IconId::MoodHappy,    snapshot.stress.happy_count,   palette.col_healthy},
                {IconId::MoodNeutral,  snapshot.stress.neutral_count, palette.col_info},
                {IconId::MoodStressed, snapshot.stress.high_count,    palette.col_warning},
                {IconId::MoodCrisis,   snapshot.stress.crisis_count,  palette.col_crisis},
            }};
            const float cell_w = (compact_mood ? 20.0f : 23.0f) * scale;
            const float cell_gap = 2.0f * scale;
            const float total_w = 4.0f * cell_w + 3.0f * cell_gap;
            const float icon_sz = (compact_mood ? 12.5f : 13.5f) * scale;
            const float bar_thick = 4.0f * scale;
            const float stack_h = icon_sz + 1.0f * scale + cap_sz + 2.0f * scale + bar_thick;
            const float top_y = island_cy - stack_h * 0.5f;

            ImGui::SetCursorScreenPos(ImVec2(cur_x, status_y0));
            ImGui::Dummy(ImVec2(total_w, status_h));
            if (ImGui::IsItemHovered()) {
                showStressTooltip();
            }

            for (size_t i = 0; i < cells.size(); ++i) {
                const float cx0 = cur_x + static_cast<float>(i) * (cell_w + cell_gap);
                const float ix = cx0 + (cell_w - icon_sz) * 0.5f;
                const ImU32 icon_tint = (cells[i].count > 0) ? cells[i].col : palette.col_text_tertiary;
                icons.drawIcon(dl, cells[i].icon, ImVec2(ix, top_y), ImVec2(ix + icon_sz, top_y + icon_sz), icon_tint);

                char cnt[16];
                std::snprintf(cnt, sizeof(cnt), "%d", static_cast<int>(std::max(0, cells[i].count)));
                const ImVec2 csz = (cap_f != nullptr)
                    ? cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, cnt)
                    : ImGui::CalcTextSize(cnt);
                const float tx = cx0 + (cell_w - csz.x) * 0.5f;
                const float ty = top_y + icon_sz + 1.0f * scale;
                const ImU32 txt_col = (cells[i].count > 0) ? cells[i].col : palette.col_text_tertiary;
                if (cap_f != nullptr) {
                    dl->AddText(cap_f, cap_sz, ImVec2(tx, ty), txt_col, cnt);
                } else {
                    dl->AddText(ImVec2(tx, ty), txt_col, cnt);
                }
            }

            const float bar_y0 = top_y + icon_sz + 1.0f * scale + cap_sz + 2.0f * scale;
            drawSegmentedStressBar(dl,
                                   ImVec2(cur_x, bar_y0),
                                   ImVec2(cur_x + total_w, bar_y0 + bar_thick),
                                   snapshot.stress,
                                   palette,
                                   scale);

            cur_x += total_w + section_gap;
        }

        drawIslandVerticalDivider(dl, cur_x, div_y0, div_y1, palette);
        cur_x += 1.0f + section_gap;

        // (3) 无框两行物资列（metricColumn）
        {
            const float metric_h_est = cap_sz + title_sz + 5.0f * scale;
            const float metric_y = island_cy - metric_h_est * 0.5f;
            const float col_gap = (double_row ? 1.0f : 2.0f) * scale;
            const float group_x0 = cur_x;

            ImGui::SetCursorScreenPos(ImVec2(cur_x, metric_y));
            ImGui::BeginGroup();
            metricColumn(IconId::Drink, uiText(en, "酒", "Drk"), surv.drinks, drink_col, drink_zero, icons, fonts, palette, scale);
            ImGui::SameLine(0.0f, col_gap);
            metricColumn(IconId::Food, uiText(en, "粮", "Food"), surv.food, food_col, food_zero, icons, fonts, palette, scale);
            if (show_all_6_metrics) {
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Wood, uiText(en, "木", "Wood"), surv.logs, palette.col_text_primary, false, icons, fonts, palette, scale);
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Fuel, uiText(en, "炭", "Fuel"), surv.fuel_coal, palette.col_text_primary, false, icons, fonts, palette, scale);
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Bed, uiText(en, "床", "Bed"), surv.free_beds, bed_col, false, icons, fonts, palette, scale);
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Wounded, uiText(en, "伤", "Inj"), surv.wounded_citizens, wound_col, surv.wounded_citizens > 0, icons, fonts, palette, scale);
            } else if (show_4_metrics) {
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Bed, uiText(en, "床", "Bed"), surv.free_beds, bed_col, false, icons, fonts, palette, scale);
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Wounded, uiText(en, "伤", "Inj"), surv.wounded_citizens, wound_col, surv.wounded_citizens > 0, icons, fonts, palette, scale);
            } else {
                ImGui::SameLine(0.0f, col_gap);
                metricColumn(IconId::Wounded, uiText(en, "伤", "Inj"), surv.wounded_citizens, wound_col, surv.wounded_citizens > 0, icons, fonts, palette, scale);
            }
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showSurvivalTooltip();
            }

            cur_x = std::max(group_x0 + 60.0f * scale, ImGui::GetItemRectMax().x) + section_gap;
        }

        drawIslandVerticalDivider(dl, cur_x, div_y0, div_y1, palette);
        cur_x += 1.0f + section_gap;

        // (4) 季节图标 + 历法 + 季节进度条
        {
            char date_buf[80];
            if (compact_date) {
                std::snprintf(date_buf, sizeof(date_buf), "%s Y%d",
                              season_text.c_str(), static_cast<int>(cal.year));
            } else {
                std::snprintf(date_buf, sizeof(date_buf), "%s Y%d %d/%d",
                              season_text.c_str(),
                              static_cast<int>(cal.year),
                              static_cast<int>(cal.month + 1),
                              static_cast<int>(cal.day));
            }
            const float s_icon_sz = (double_row ? 15.0f : 17.0f) * scale;
            const float s_icon_gap = 6.0f * scale;
            const ImVec2 d_sz = (body_f != nullptr)
                ? body_f->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, date_buf)
                : ImGui::CalcTextSize(date_buf);
            const float gauge_h = 4.5f * scale;
            const float text_col_w = std::max(d_sz.x, 54.0f * scale);
            const float block_w = s_icon_sz + s_icon_gap + text_col_w;

            ImGui::SetCursorScreenPos(ImVec2(cur_x, status_y0));
            ImGui::Dummy(ImVec2(block_w, status_h));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uiText(en,
                                         "%s 第 %d 年 %d/%d | 季节进度: %.0f%% | SFPS: %d · GFPS: %d",
                                         "%s Year %d %d/%d | Season: %.0f%% | SFPS: %d · GFPS: %d"),
                                  season_text.c_str(),
                                  static_cast<int>(cal.year),
                                  static_cast<int>(cal.month + 1),
                                  static_cast<int>(cal.day),
                                  std::clamp(cal.season_progress, 0.0f, 1.0f) * 100.0f,
                                  cal.fps,
                                  cal.gfps);
            }

            const std::string_view skey = cal.season_key.empty()
                ? std::string_view("spring")
                : std::string_view(cal.season_key);
            icons.drawIcon(dl,
                           seasonIconId(skey),
                           ImVec2(cur_x, island_cy - s_icon_sz * 0.5f),
                           ImVec2(cur_x + s_icon_sz, island_cy + s_icon_sz * 0.5f),
                           seasonIconColor(skey, palette));

            const float tx = cur_x + s_icon_sz + s_icon_gap;
            const float stack_h = d_sz.y + 3.0f * scale + gauge_h;
            const float ty = island_cy - stack_h * 0.5f;
            if (body_f != nullptr) {
                dl->AddText(body_f, body_sz, ImVec2(tx, ty), palette.col_text_primary, date_buf);
            } else {
                dl->AddText(ImVec2(tx, ty), palette.col_text_primary, date_buf);
            }
            const float gy = ty + d_sz.y + 3.0f * scale;
            drawProgressGauge(dl,
                              ImVec2(tx, gy),
                              ImVec2(tx + text_col_w, gy + gauge_h),
                              cal.season_progress,
                              seasonIconColor(skey, palette),
                              palette,
                              scale);

            cur_x += block_w;
        }

        const ImVec2 status_p0(outer_margin_x, status_y0);
        const ImVec2 status_p1(std::min(display_size.x - outer_margin_x, cur_x + status_pad_x),
                               status_y0 + status_h);
        dl->ChannelsSetCurrent(0);
        dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        drawFloatingIsland(dl, status_p0, status_p1, palette, scale);
        dl->PopClipRect();
        dl->ChannelsMerge();
        interactive_rects_.push_back(HudRect{status_p0.x, status_p0.y, status_p1.x, status_p1.y});

        // ------------------------------------------------------------------
        // 2. 右上控制胶囊浮岛
        // ------------------------------------------------------------------
        const float ctrl_h = double_row ? (36.0f * scale) : (44.0f * scale);
        const float ctrl_y0 = double_row ? (48.0f * scale) : (6.0f * scale);
        const float ctrl_pad_x = (double_row ? 7.0f : 9.0f) * scale;
        const float btn_h = double_row ? (26.0f * scale) : (30.0f * scale);
        const float btn_y = ctrl_y0 + (ctrl_h - btn_h) * 0.5f;
        const float btn_gap = (double_row ? 3.0f : 4.0f) * scale;

        const bool is_glossary = (config.glossary_mode == GlossaryMode::GlossaryLookup);
        const std::string glossary_id = formatSuffixHotkeyLabel(
            is_glossary ? std::string_view(uiText(en, "词表", "Gloss"))
                        : std::string_view(uiText(en, "原文", "Raw")),
            config.hotkeys.toggle_glossary,
            false);
        const std::string settings_id = formatSuffixHotkeyLabel(
            std::string_view(uiText(en, "设置", "Settings")),
            config.hotkeys.toggle_hud,
            false);

        const bool show_hk_text = (eff_w >= 1120.0f);
        const char* glossary_lbl = show_hk_text
            ? glossary_id.c_str()
            : (is_glossary ? uiText(en, "词表", "Gloss") : uiText(en, "原文", "Raw"));
        const char* settings_lbl = show_hk_text ? settings_id.c_str() : uiText(en, "设置", "Settings");

        const char* pause_id = cal.paused
            ? uiText(en, "已暂停###TopPause", "Paused###TopPause")
            : uiText(en, "运行中###TopPause", "Running###TopPause");
        const char* pause_lbl = (eff_w >= 1120.0f)
            ? (cal.paused ? uiText(en, "已暂停", "Paused") : uiText(en, "运行中", "Running"))
            : (cal.paused ? uiText(en, "暂停", "Pause") : uiText(en, "运行", "Play"));
        const IconId pause_icon = cal.paused ? IconId::Play : IconId::Pause;
        const ImU32 pause_accent = cal.paused ? palette.col_warning : palette.col_healthy;

        if (takeover) {
            struct SpeedTier {
                const char* label;
                IconId icon;
                int32_t target_fps;
                int32_t min_fps;
                int32_t max_fps;
            };
            const std::array<SpeedTier, 4> kSpeedTiers = {{
                {"0.5x", IconId::Count,     50,  0,   65},
                {"1x",   IconId::Count,     100, 66,  150},
                {"2x",   IconId::Count,     200, 151, 350},
                {uiText(en, "极速", "Max"), IconId::SpeedFast, 500, 351, 100000},
            }};
            const int32_t cur_target = (snapshot.target_sim_fps > 0) ? snapshot.target_sim_fps : 100;
            const bool compact_takeover_ctrl = (eff_w < 1100.0f);

            const char* tk_glossary_lbl = compact_takeover_ctrl
                ? ""
                : (is_glossary ? uiText(en, "词表", "Gloss") : uiText(en, "原文", "Raw"));
            const char* tk_settings_lbl = compact_takeover_ctrl
                ? ""
                : (show_hk_text ? settings_id.c_str() : uiText(en, "设置", "Settings"));
            const float pause_w = calcIconActionButtonWidth(pause_icon, pause_lbl, fonts, scale);
            const float speed_pad = compact_takeover_ctrl ? (6.0f * scale) : (8.0f * scale);
            std::array<float, 4> speed_ws{};
            float speeds_total_w = 0.0f;
            for (size_t i = 0; i < kSpeedTiers.size(); ++i) {
                const float w = (kSpeedTiers[i].icon != IconId::Count)
                    ? calcIconActionButtonWidth(kSpeedTiers[i].icon, kSpeedTiers[i].label, fonts, scale)
                    : std::max(30.0f * scale,
                               ((body_f != nullptr)
                                    ? body_f->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, kSpeedTiers[i].label).x
                                    : ImGui::CalcTextSize(kSpeedTiers[i].label).x) + speed_pad * 2.0f);
                speed_ws[i] = w;
                speeds_total_w += w + ((i > 0) ? btn_gap : 0.0f);
            }
            const float gloss_w = compact_takeover_ctrl
                ? (30.0f * scale)
                : calcIconActionButtonWidth(IconId::Glossary, tk_glossary_lbl, fonts, scale);
            const float set_w = compact_takeover_ctrl
                ? (30.0f * scale)
                : calcIconActionButtonWidth(IconId::Settings, tk_settings_lbl, fonts, scale);

            const float inner_w = pause_w + btn_gap + speeds_total_w + (section_gap * 2.0f + 1.0f) +
                                  gloss_w + btn_gap + set_w;
            const float ctrl_w = inner_w + ctrl_pad_x * 2.0f;
            float ctrl_x0 = display_size.x - outer_margin_x - ctrl_w;
            if (!double_row) {
                ctrl_x0 = std::max(status_p1.x + 8.0f * scale, ctrl_x0);
            }
            ctrl_x0 = std::max(4.0f * scale, std::min(ctrl_x0, display_size.x - 4.0f * scale - ctrl_w));

            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);

            float bx = ctrl_x0 + ctrl_pad_x;
            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(pause_id, pause_icon, pause_lbl, true, pause_accent,
                                 icons, fonts, palette, scale, ImVec2(pause_w, btn_h))) {
                emitTogglePause(out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "切换模拟暂停/继续 (快捷键 Space)", "Toggle pause (Space)"));
            }
            bx += pause_w + btn_gap;

            for (size_t i = 0; i < kSpeedTiers.size(); ++i) {
                const auto& tier = kSpeedTiers[i];
                const bool active = (cur_target >= tier.min_fps && cur_target <= tier.max_fps);
                ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
                if (iconActionButton(tier.label, tier.icon, tier.label, active,
                                     active ? palette.col_accent_primary : 0,
                                     icons, fonts, palette, scale, ImVec2(speed_ws[i], btn_h))) {
                    emitSetSimSpeed(tier.target_fps, out_commands);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip(uiText(en,
                                             "设置目标模拟速度: %s (%d FPS)",
                                             "Set simulation speed: %s (%d FPS)"),
                                      tier.label, static_cast<int>(tier.target_fps));
                }
                bx += speed_ws[i] + ((i + 1 < kSpeedTiers.size()) ? btn_gap : 0.0f);
            }

            bx += section_gap;
            drawIslandVerticalDivider(dl, bx, ctrl_y0 + 7.0f * scale, ctrl_y0 + ctrl_h - 7.0f * scale, palette);
            bx += 1.0f + section_gap;

            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(glossary_id.c_str(), IconId::Glossary, tk_glossary_lbl, false, 0,
                                 icons, fonts, palette, scale, ImVec2(gloss_w, btn_h))) {
                config.glossary_mode = is_glossary ? GlossaryMode::Original : GlossaryMode::GlossaryLookup;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_glossary.empty()) {
                    ImGui::SetTooltip(uiText(en,
                                             "切换术语词表中文译名与英文原文 (快捷键 %s)",
                                             "Toggle glossary translation vs original terms (%s)"),
                                      config.hotkeys.toggle_glossary.c_str());
                } else {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "切换术语词表中文译名与英文原文 (未绑定热键)",
                                                   "Toggle glossary translation vs original terms (unbound)"));
                }
            }
            bx += gloss_w + btn_gap;

            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(settings_id.c_str(), IconId::Settings, tk_settings_lbl, settings_open_,
                                 settings_open_ ? palette.col_accent_primary : 0,
                                 icons, fonts, palette, scale, ImVec2(set_w, btn_h))) {
                setSettingsOpen(!settings_open_);
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_hud.empty()) {
                    ImGui::SetTooltip(uiText(en,
                                             "展开/收起设置与性能遥测抽屉 (按 %s 切换整套 HUD 显隐)",
                                             "Toggle settings & telemetry drawer (press %s to toggle HUD)"),
                                      config.hotkeys.toggle_hud.c_str());
                } else {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "展开/收起设置与性能遥测抽屉 (HUD 显隐热键未绑定)",
                                                   "Toggle settings & telemetry drawer (HUD hotkey unbound)"));
                }
            }
            bx += set_w;

            const ImVec2 ctrl_p0(ctrl_x0, ctrl_y0);
            const ImVec2 ctrl_p1(std::min(display_size.x - 4.0f * scale, bx + ctrl_pad_x), ctrl_y0 + ctrl_h);
            dl->ChannelsSetCurrent(0);
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, ctrl_p0, ctrl_p1, palette, scale);
            dl->PopClipRect();
            dl->ChannelsMerge();
            interactive_rects_.push_back(HudRect{ctrl_p0.x, ctrl_p0.y, ctrl_p1.x, ctrl_p1.y});
        } else {
            // 非接管原版透传模式：带图标的 6 枚快捷模块入口 + 词表 + 设置 + 暂停
            const bool ultra_narrow = (eff_w < 600.0f);
            const bool compact_mod = (eff_w < 1380.0f);
            const float mod_btn_w = ultra_narrow ? (30.0f * scale) : (compact_mod ? (56.0f * scale) : 0.0f);
            const float mod_gap = ultra_narrow ? (2.0f * scale) : (compact_mod ? (2.5f * scale) : (4.0f * scale));

            const bool orders_blocked = (snapshot.orders != nullptr && snapshot.orders->blocked_count > 0);
            int32_t mil_missing_total = 0;
            if (snapshot.military != nullptr) {
                for (const auto& sq : snapshot.military->squads) {
                    mil_missing_total += sq.missing_slots;
                }
            }
            const bool mil_missing = (mil_missing_total > 0);
            const bool ov_isolated = (snapshot.overlay != nullptr && snapshot.overlay->isolated_stockpile_count > 0);
            const bool civic_crisis = (snapshot.justice != nullptr && snapshot.justice->open_case_count > 0);
            const bool civic_warn =
                (snapshot.nobles != nullptr && snapshot.nobles->unsatisfied_demand_count > 0) ||
                (snapshot.diplomacy != nullptr &&
                 (snapshot.diplomacy->active_meeting || snapshot.diplomacy->pending_petition_count > 0));
            const bool civic_trade = (snapshot.trade != nullptr && snapshot.trade->at_depot_caravan_count > 0);

            struct PassthroughEntry {
                const char* id;
                IconId icon;
                bool active;
                ImU32 accent;
            };
            const std::array<PassthroughEntry, 6> entries = {{
                {uiText(en, "职责", "Labor"),  IconId::Labor,    m2_labor_matrix_.isOpen(), 0},
                {uiText(en, "工单", "Orders"), IconId::Orders,   m3_work_orders_.isOpen(),  orders_blocked ? palette.col_crisis : 0},
                {uiText(en, "军团", "Squads"), IconId::Military, m4_military_.isOpen(),     mil_missing ? palette.col_warning : 0},
                {uiText(en, "图层", "Layers"), IconId::Layers,   m5_spatial_overlay_.isOpen(), ov_isolated ? palette.col_crisis : 0},
                {uiText(en, "库存", "Stocks"), IconId::Stocks,   m8_inspector_stocks_.isStocksOpen(), 0},
                {uiText(en, "政务", "Civic"),  IconId::Nobles,   m9_civic_trade_.isOpen(),
                    civic_crisis ? palette.col_crisis : (civic_warn ? palette.col_warning : (civic_trade ? palette.col_accent_primary : 0))},
            }};

            std::array<float, 6> mod_ws{};
            float mods_total_w = 0.0f;
            for (size_t i = 0; i < entries.size(); ++i) {
                const char* lbl = ultra_narrow ? "" : entries[i].id;
                mod_ws[i] = calcIconActionButtonWidth(entries[i].icon, lbl, fonts, scale, mod_btn_w);
                mods_total_w += mod_ws[i] + ((i > 0) ? mod_gap : 0.0f);
            }

            const float gloss_w = calcIconActionButtonWidth(IconId::Glossary, glossary_lbl, fonts, scale,
                                                            compact_mod && !show_hk_text ? (56.0f * scale) : 0.0f);
            const float set_w = calcIconActionButtonWidth(IconId::Settings, settings_lbl, fonts, scale,
                                                          compact_mod && !show_hk_text ? (56.0f * scale) : 0.0f);
            const float pause_w = calcIconActionButtonWidth(pause_icon, pause_lbl, fonts, scale,
                                                            compact_mod && !show_hk_text ? (58.0f * scale) : 0.0f);
            const float div_space = ultra_narrow ? (4.0f * scale) : (section_gap * 2.0f + 1.0f);
            const float inner_w = mods_total_w + div_space + gloss_w + mod_gap + set_w + mod_gap + pause_w;
            const float ctrl_w = inner_w + ctrl_pad_x * 2.0f;

            float ctrl_x0 = display_size.x - outer_margin_x - ctrl_w;
            if (!double_row) {
                ctrl_x0 = std::max(status_p1.x + 6.0f * scale, ctrl_x0);
            }
            ctrl_x0 = std::max(4.0f * scale, std::min(ctrl_x0, display_size.x - 4.0f * scale - ctrl_w));

            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);

            float bx = ctrl_x0 + ctrl_pad_x;
            for (size_t i = 0; i < entries.size(); ++i) {
                const auto& e = entries[i];
                const char* lbl = ultra_narrow ? "" : e.id;
                const bool show_highlight = e.active || (e.accent != 0);
                ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
                if (iconActionButton(e.id, e.icon, lbl, show_highlight,
                                     e.active ? palette.col_accent_primary : e.accent,
                                     icons, fonts, palette, scale, ImVec2(mod_ws[i], btn_h))) {
                    switch (i) {
                        case 0: setLaborMatrixOpen(!m2_labor_matrix_.isOpen()); break;
                        case 1: setWorkOrdersOpen(!m3_work_orders_.isOpen()); break;
                        case 2: setMilitaryOpen(!m4_military_.isOpen()); break;
                        case 3: {
                            const bool next = !m5_spatial_overlay_.isOpen();
                            setOverlayOpen(next);
                            if (next) {
                                active_preview_ = PreviewModule::None;
                                closeAllMainPanels();
                            }
                            break;
                        }
                        case 4: setStocksOpen(!m8_inspector_stocks_.isStocksOpen()); break;
                        case 5:
                            if (m9_civic_trade_.isOpen()) closeM9();
                            else openM9Tab(m9_civic_trade_.activeTab());
                            break;
                        default: break;
                    }
                }
                if (ImGui::IsItemHovered()) {
                    switch (i) {
                        case 0: {
                            const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_labor, en);
                            ImGui::SetTooltip(uiText(en,
                                                     "打开/关闭矮人职责调度矩阵 (支持劳动组与82项精细工种) %s",
                                                     "Toggle Labor Matrix (Work Details & 82 expert labors) %s"),
                                              hk.c_str());
                            break;
                        }
                        case 1: {
                            const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_orders, en);
                            if (snapshot.orders != nullptr) {
                                const auto& o = *snapshot.orders;
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭工单与车间流水线看板 %s\n总工单 %d · 执行 %d · 排队 %d · 受阻 %d · 等待 %d",
                                                         "Toggle Work Orders Board %s\nTotal %d · Active %d · Queued %d · Blocked %d · Waiting %d"),
                                                  hk.c_str(), o.total_orders, o.executing_count, o.queued_count, o.blocked_count, o.waiting_count);
                            } else {
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭工单与车间流水线看板 %s",
                                                         "Toggle Work Orders Board %s"),
                                                  hk.c_str());
                            }
                            break;
                        }
                        case 2: {
                            const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_military, en);
                            if (snapshot.military != nullptr) {
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭军团排班与装备缺口矩阵 %s\n本要塞军团 %zu 支 · 装备缺口 %d 项",
                                                         "Toggle Military Schedule & Equipment Gaps %s\nFortress Squads %zu · Missing Gear %d"),
                                                  hk.c_str(), snapshot.military->squads.size(), mil_missing_total);
                            } else {
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭军团排班与装备缺口矩阵 %s",
                                                         "Toggle Military Schedule & Equipment Gaps %s"),
                                                  hk.c_str());
                            }
                            break;
                        }
                        case 3: {
                            const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_overlay, en);
                            if (snapshot.overlay != nullptr) {
                                const auto& ov = *snapshot.overlay;
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭空间区域与物流供应链叠层 %s\n储藏区 %zu · 活动区 %zu (医院 %d) · 物流连线 %zu · 断链告警 %d",
                                                         "Toggle Spatial & Supply Overlay %s\nStockpiles %zu · Zones %zu (Hospitals %d) · Links %zu · Isolated %d"),
                                                  hk.c_str(), ov.stockpiles.size(), ov.zones.size(), ov.hospital_zone_count, ov.links.size(), ov.isolated_stockpile_count);
                            } else {
                                ImGui::SetTooltip(uiText(en,
                                                         "打开/关闭空间区域与物流供应链叠层 %s",
                                                         "Toggle Spatial & Supply Overlay %s"),
                                                  hk.c_str());
                            }
                            break;
                        }
                        case 4:
                            ImGui::SetTooltip("%s", uiText(en,
                                                           "打开/关闭全局库存、厨房禁令与经济石材管理窗口 [K]",
                                                           "Toggle Stocks, Kitchen & Economic Stone [K]"));
                            break;
                        case 5:
                            ImGui::SetTooltip("%s", uiText(en,
                                                           "打开/关闭贵族内政、贸易商队、外交请愿、远征、司法、神器与战报总账 [N/T/Y/G/J/H/L]",
                                                           "Toggle Nobles, Trade, Diplomacy, Missions, Justice, Artifacts & Logs [N/T/Y/G/J/H/L]"));
                            break;
                        default: break;
                    }
                }
                bx += mod_ws[i] + ((i + 1 < entries.size()) ? mod_gap : 0.0f);
            }

            if (ultra_narrow) {
                bx += 4.0f * scale;
            } else {
                bx += section_gap;
                drawIslandVerticalDivider(dl, bx, ctrl_y0 + 7.0f * scale, ctrl_y0 + ctrl_h - 7.0f * scale, palette);
                bx += 1.0f + section_gap;
            }

            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(glossary_id.c_str(), IconId::Glossary, glossary_lbl, false, 0,
                                 icons, fonts, palette, scale, ImVec2(gloss_w, btn_h))) {
                config.glossary_mode = is_glossary ? GlossaryMode::Original : GlossaryMode::GlossaryLookup;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_glossary.empty()) {
                    ImGui::SetTooltip(uiText(en,
                                             "切换术语词表中文译名与英文原文 (快捷键 %s)",
                                             "Toggle glossary translation vs original terms (%s)"),
                                      config.hotkeys.toggle_glossary.c_str());
                } else {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "切换术语词表中文译名与英文原文 (未绑定热键)",
                                                   "Toggle glossary translation vs original terms (unbound)"));
                }
            }
            bx += gloss_w + mod_gap;

            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(settings_id.c_str(), IconId::Settings, settings_lbl, settings_open_,
                                 settings_open_ ? palette.col_accent_primary : 0,
                                 icons, fonts, palette, scale, ImVec2(set_w, btn_h))) {
                setSettingsOpen(!settings_open_);
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_hud.empty()) {
                    ImGui::SetTooltip(uiText(en,
                                             "展开/收起设置与性能遥测抽屉 (按 %s 切换整套 HUD 显隐)",
                                             "Toggle settings & telemetry drawer (press %s to toggle HUD)"),
                                      config.hotkeys.toggle_hud.c_str());
                } else {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "展开/收起设置与性能遥测抽屉 (HUD 显隐热键未绑定)",
                                                   "Toggle settings & telemetry drawer (HUD hotkey unbound)"));
                }
            }
            bx += set_w + mod_gap;

            ImGui::SetCursorScreenPos(ImVec2(bx, btn_y));
            if (iconActionButton(pause_id, pause_icon, pause_lbl, true, pause_accent,
                                 icons, fonts, palette, scale, ImVec2(pause_w, btn_h))) {
                emitTogglePause(out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "切换模拟暂停/继续 (Space)", "Toggle pause (Space)"));
            }
            bx += pause_w;

            const ImVec2 ctrl_p0(ctrl_x0, ctrl_y0);
            const ImVec2 ctrl_p1(std::min(display_size.x - 4.0f * scale, bx + ctrl_pad_x), ctrl_y0 + ctrl_h);
            dl->ChannelsSetCurrent(0);
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
            drawFloatingIsland(dl, ctrl_p0, ctrl_p1, palette, scale);
            dl->PopClipRect();
            dl->ChannelsMerge();
            interactive_rects_.push_back(HudRect{ctrl_p0.x, ctrl_p0.y, ctrl_p1.x, ctrl_p1.y});
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

void M1Hud::renderSubmenuAvoidanceCapsule(const ImVec2& display_size,
                                          float scale,
                                          const FortressSnapshot& snapshot,
                                          const ThemePalette& palette,
                                          bool en,
                                          std::vector<UiCommand>& out_commands) {
    const float pad = 10.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x - pad, pad), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 5.0f * scale));

    if (ImGui::Begin("##ModernUiSubmenuCapsule", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "子菜单避让", "Submenu Mode"));
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(snapshot.survival.drinks <= 0 ? palette.crisis : palette.healthy,
                           uiText(en, "酒:%d", "Drk:%d"), snapshot.survival.drinks);
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(snapshot.survival.food <= 0 ? palette.crisis : palette.healthy,
                           uiText(en, "粮:%d", "Food:%d"), snapshot.survival.food);
        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ImGui::SmallButton(snapshot.calendar.paused
                                   ? uiText(en, "继续", "Resume")
                                   : uiText(en, "暂停", "Pause"))) {
            emitTogglePause(out_commands);
        }

        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             win_pos,
                             ImVec2(win_pos.x + win_sz.x, win_pos.y + win_sz.y),
                             palette,
                             scale,
                             false);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M1Hud::renderDockPreviewPopover(const ImVec2& display_size,
                                     float scale,
                                     const FontManager& fonts,
                                     const ThemePalette& palette,
                                     bool en) {
    const char* title = "";
    const char* phase_tag = "";
    const char* desc = "";
    switch (active_preview_) {
        case PreviewModule::Labor:
            title = uiText(en, "职责矩阵 (Labor Matrix)", "Labor Matrix");
            phase_tag = uiText(en, "Phase 2 即将接入", "Coming in Phase 2");
            desc = uiText(en,
                          "按工种与技能等级批量指派矮人工作优先级，支持按压力与专精快速筛选。",
                          "Batch-assign dwarf labors by skill level with stress and specialty filters.");
            break;
        case PreviewModule::Orders:
            title = uiText(en, "工单管理中心 (Work Orders)", "Work Orders");
            phase_tag = uiText(en, "Phase 2 即将接入", "Coming in Phase 2");
            desc = uiText(en,
                          "可视化查看、搜索并配置条件循环工单，联动实时库存阈值自动补产。",
                          "Inspect, search, and configure conditional recurring work orders linked to stock thresholds.");
            break;
        case PreviewModule::Military:
            title = uiText(en, "军团与驻防调度 (Military)", "Military & Garrison");
            phase_tag = uiText(en, "Phase 3 即将接入", "Coming in Phase 3");
            desc = uiText(en,
                          "小队编成、装备齐备度检查、训练排期与一键紧急征召总览面板。",
                          "Overview of squads, equipment readiness, training schedules, and rapid mobilization.");
            break;
        case PreviewModule::Layers:
            title = uiText(en, "Z轴图层与空间覆层 (Map Layers)", "Z-Axis Map Layers");
            phase_tag = uiText(en, "Phase 4 即将接入", "Coming in Phase 4");
            desc = uiText(en,
                          "快速切换房间/物资堆/陷阱/水流与多 Z 层结构透视指示。",
                          "Toggle rooms, stockpiles, traps, fluids, and multi-Z structural overlays.");
            break;
        case PreviewModule::None:
            return;
    }

    const float card_w = std::min(320.0f * scale, std::max(220.0f, display_size.x - 24.0f * scale));
    const float top_y = topBarHeight(display_size, scale) + 8.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, top_y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(card_w, 0.0f), ImGuiCond_Always);

    if (ImGui::Begin("##ModernUiDockPreview", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "%s", title);
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }
        ImGui::SameLine();
        const float close_x = ImGui::GetWindowContentRegionMax().x - 22.0f * scale;
        if (close_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::SmallButton("×")) {
            active_preview_ = PreviewModule::None;
        }

        const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
        ImVec2 pill_sz{};
        drawStatusPill(ImGui::GetWindowDrawList(), pill_pos, phase_tag, palette.col_info, palette, scale, &pill_sz);
        ImGui::Dummy(pill_sz);

        ImGui::Spacing();
        ImGui::PushTextWrapPos(card_w - 20.0f * scale);
        ImGui::TextColored(palette.text_primary, "%s", desc);
        ImGui::PopTextWrapPos();

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
}

void M1Hud::renderAlertStack(const ImVec2& display_size,
                             float bottom_reserve,
                             float selected_card_min_y,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             GlossaryMode mode,
                             std::vector<UiCommand>& out_commands) {
    std::vector<const AlertItem*> visible;
    visible.reserve(snapshot.alerts.size());
    for (const auto& item : snapshot.alerts) {
        if (dismissed_report_ids_.find(item.report_id) == dismissed_report_ids_.end()) {
            visible.push_back(&item);
        }
    }
    if (visible.empty()) {
        return;
    }

    const float top_bar_h = topBarHeight(display_size, scale);
    const float tile_sz = 44.0f * scale;
    const float card_gap = 6.0f * scale;
    const float clear_h = 26.0f * scale;
    const float clear_gap = 6.0f * scale;
    const float min_needed_h = tile_sz + clear_h + clear_gap;

    float top_y = top_bar_h + (m5_spatial_overlay_.isOpen() ? (46.0f * scale) : (12.0f * scale));
    const float bottom_guard = std::max(0.0f, bottom_reserve) + 12.0f * scale;
    float limit_bottom_y = (selected_card_min_y > 0.0f)
        ? std::min(display_size.y - bottom_guard, selected_card_min_y - 10.0f * scale)
        : (display_size.y - bottom_guard);
    float max_total_h = limit_bottom_y - top_y;

    bool dodge_to_right = false;
    if (max_total_h < min_needed_h && selected_card_min_y > 0.0f && !snapshot.ui_takeover_active) {
        // 极端高缩放窄高屏（如 200% + 左下大卡片 + 左上叠层栏）左列纵深不足时，临时避让至右侧空白列，杜绝遮挡
        dodge_to_right = true;
        top_y = top_bar_h + 12.0f * scale;
        limit_bottom_y = display_size.y - bottom_guard;
        max_total_h = limit_bottom_y - top_y;
    }
    if (max_total_h < min_needed_h) {
        return;
    }

    const float list_max_h = std::max(tile_sz, max_total_h - clear_h - clear_gap);

    const float content_h = static_cast<float>(visible.size()) * tile_sz +
                            static_cast<float>(visible.size() > 0 ? visible.size() - 1 : 0) * card_gap;
    const bool needs_scroll = (content_h > list_max_h + 0.5f);
    const float scroll_w = needs_scroll ? (tile_sz + ImGui::GetStyle().ScrollbarSize + 4.0f * scale) : tile_sz;
    const float child_h = std::min(content_h, list_max_h);

    const float win_x = dodge_to_right
        ? std::max(12.0f * scale, display_size.x - scroll_w - 12.0f * scale)
        : (12.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(win_x, top_y), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(scroll_w, 0.0f), ImVec2(scroll_w, max_total_h));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    // 不记录透明外窗，仅记录实际可见的图标滚动区与底部清空按钮矩形
    if (ImGui::Begin("##ModernUiAlertStack", nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground)) {
        const ImGuiWindowFlags scroll_flags = needs_scroll
            ? ImGuiWindowFlags_AlwaysVerticalScrollbar
            : (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (11.5f * scale);

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, card_gap));
        if (ImGui::BeginChild("##AlertScroll", ImVec2(scroll_w, child_h), ImGuiChildFlags_None, scroll_flags)) {
            recordCurrentWindowRect();
            ImDrawList* dl = ImGui::GetWindowDrawList();

            for (size_t idx = 0; idx < visible.size(); ++idx) {
                const AlertItem& alert = *visible[idx];
                const ImVec4 accent = severityColorVec(alert.severity, palette);
                const ImU32 accent_u32 = ImGui::ColorConvertFloat4ToU32(accent);
                const ImVec4 tint_bg = alertSeverityContainer(alert.severity, palette);

                ImGui::PushID(static_cast<int>(idx));
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1(p0.x + tile_sz, p0.y + tile_sz);

                ImGui::InvisibleButton("##AlertCardBtn", ImVec2(tile_sz, tile_sz));
                const bool hovered = ImGui::IsItemHovered();
                const bool left_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool right_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);

                const float rounding = palette.radius_card;
                const ImVec4 base_bg(
                    palette.surface_container_low.x * 0.64f + tint_bg.x * 0.36f,
                    palette.surface_container_low.y * 0.64f + tint_bg.y * 0.36f,
                    palette.surface_container_low.z * 0.64f + tint_bg.z * 0.36f,
                    hovered ? 0.99f : 0.96f);
                const ImVec4 hover_bg(
                    std::max(0.0f, base_bg.x - 0.06f),
                    std::max(0.0f, base_bg.y - 0.06f),
                    std::max(0.0f, base_bg.z - 0.06f),
                    0.99f);
                const ImVec4 rim_col(accent.x, accent.y, accent.z, hovered ? 0.96f : 0.72f);

                dl->AddRectFilled(ImVec2(p0.x, p0.y + 2.0f * scale),
                                  ImVec2(p1.x, p1.y + 3.0f * scale),
                                  IM_COL32(20, 12, 6, 92),
                                  rounding);
                dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(hovered ? hover_bg : base_bg), rounding);
                dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(rim_col), rounding, 0, hovered ? 1.5f : 1.0f);

                // 居中语义图标
                const float icon_sz = 22.0f * scale;
                const float ix = p0.x + (tile_sz - icon_sz) * 0.5f;
                const float iy = p0.y + (tile_sz - icon_sz) * 0.5f;
                icons.drawIcon(dl,
                               alertSeverityIcon(alert.severity),
                               ImVec2(ix, iy),
                               ImVec2(ix + icon_sz, iy + icon_sz),
                               accent_u32);

                // 右上角定位圆点
                if (alert.pos.valid()) {
                    dl->AddCircleFilled(ImVec2(p1.x - 6.0f * scale, p0.y + 6.0f * scale),
                                        2.6f * scale,
                                        palette.col_text_primary,
                                        10);
                }

                // 右下角 ×N 火漆印章数量徽章
                if (alert.repeat_count > 1) {
                    char cnt_buf[20];
                    std::snprintf(cnt_buf, sizeof(cnt_buf), "×%d", static_cast<int>(alert.repeat_count));
                    const float badge_font_sz = cap_sz * 0.88f;
                    const ImVec2 csz = (cap_f != nullptr)
                        ? cap_f->CalcTextSizeA(badge_font_sz, FLT_MAX, 0.0f, cnt_buf)
                        : ImGui::CalcTextSize(cnt_buf);
                    const ImVec2 b0(p1.x - csz.x - 6.0f * scale, p1.y - csz.y - 3.0f * scale);
                    const ImVec2 b1(p1.x - 2.0f * scale, p1.y - 2.0f * scale);
                    dl->AddRectFilled(b0, b1, accent_u32, 2.0f * scale);
                    if (cap_f != nullptr) {
                        dl->AddText(cap_f, badge_font_sz, ImVec2(b0.x + 2.0f * scale, b0.y + 0.5f * scale),
                                    palette.col_on_seal, cnt_buf);
                    } else {
                        dl->AddText(ImVec2(b0.x + 2.0f * scale, b0.y + 0.5f * scale),
                                    palette.col_on_seal, cnt_buf);
                    }
                }

                if (hovered) {
                    const bool en = i18n.isEnglishUi();
                    const std::string plain_text = plainAnnouncementText(alert.raw_text);
                    const std::string zh_text = en
                        ? plain_text
                        : plainAnnouncementText(i18n.translateTerm(alert.raw_text, GlossaryMode::GlossaryLookup));
                    const std::string display_text = plainAnnouncementText(i18n.translateTerm(alert.raw_text, mode));
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(360.0f * scale);
                    ImGui::TextColored(accent,
                                       uiText(en, "[%s] 第 %d 年", "[%s] Year %d"),
                                       severityLabel(alert.severity, en),
                                       alert.year);
                    if (alert.repeat_count > 1) {
                        ImGui::SameLine();
                        ImGui::TextDisabled(uiText(en, "(累计 ×%d)", "(×%d total)"), alert.repeat_count);
                    }
                    ImGui::Separator();
                    if (en) {
                        ImGui::TextColored(palette.text_primary, "%s", plain_text.c_str());
                    } else if (mode == GlossaryMode::Original) {
                        ImGui::TextColored(palette.text_primary,
                                           uiText(en, "原文: %s", "Original: %s"),
                                           display_text.c_str());
                        if (zh_text != plain_text) {
                            ImGui::TextColored(palette.text_secondary,
                                               uiText(en, "译文: %s", "Translated: %s"),
                                               zh_text.c_str());
                        }
                    } else {
                        ImGui::TextColored(palette.text_primary, "%s: %s",
                                           zh_text != plain_text
                                               ? uiText(en, "译文", "Translated")
                                               : uiText(en, "原文", "Original"),
                                           zh_text.c_str());
                        if (zh_text != plain_text) {
                            ImGui::TextColored(palette.text_secondary,
                                               uiText(en, "原文: %s", "Original: %s"),
                                               plain_text.c_str());
                        }
                    }
                    if (alert.pos.valid()) {
                        ImGui::TextColored(palette.info,
                                           uiText(en, "坐标: (%d, %d, Z:%d)", "Coords: (%d, %d, Z:%d)"),
                                           alert.pos.x, alert.pos.y, alert.pos.z);
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled(uiText(en, "%s右键点击消隐此警报", "%sRight-click to dismiss"),
                                        alert.pos.valid()
                                            ? uiText(en, "左键点击定焦位置 · ", "Left-click to focus · ")
                                            : "");
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }

                if (left_clicked && alert.pos.valid()) {
                    emitFocusCoord(alert.pos, out_commands);
                }
                if (right_clicked) {
                    dismissed_report_ids_.insert(alert.report_id);
                }

                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();

        ImGui::Dummy(ImVec2(0.0f, clear_gap));
        if (iconActionButton("##AlertClearAll", IconId::Clear, "", false, palette.col_warning,
                             icons, fonts, palette, scale, ImVec2(tile_sz, clear_h))) {
            for (const AlertItem* item : visible) {
                dismissed_report_ids_.insert(item->report_id);
            }
        }
        {
            const ImVec2 cp0 = ImGui::GetItemRectMin();
            const ImVec2 cp1 = ImGui::GetItemRectMax();
            interactive_rects_.push_back(HudRect{cp0.x, cp0.y, cp1.x, cp1.y});
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(uiText(i18n,
                                     "一键清空当前可见的 %zu 条警报（可在设置中恢复）",
                                     "Dismiss all %zu visible alerts (restorable in Settings)"),
                              visible.size());
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

float M1Hud::renderSelectedEntityCard(const ImVec2& display_size,
                                      float bottom_reserve,
                                      float scale,
                                      const FortressSnapshot& snapshot,
                                      const I18nManager& i18n,
                                      const FontManager& fonts,
                                      const ThemePalette& palette,
                                      const IconAtlas& icons,
                                      GlossaryMode mode,
                                      std::vector<UiCommand>& out_commands) {
    // 锚定左下角，紧贴底坞或原版底栏上方
    const float card_w = std::min(354.0f * scale, std::max(220.0f, display_size.x - 24.0f * scale));
    const float pad_x = 11.0f * scale;
    const float pad_y = 9.0f * scale;
    const float bottom_offset = std::max(0.0f, bottom_reserve) + 4.0f * scale;
    const ImVec2 anchor(12.0f * scale, display_size.y - bottom_offset);
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(card_w, 0.0f), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    auto skillPillColor = [&](int32_t rating) noexcept -> ImU32 {
        if (rating >= 15) return IM_COL32(0xC2, 0x8A, 0x14, 0xFF); // 传奇鎏金
        if (rating >= 10) return IM_COL32(0xB8, 0x5D, 0x18, 0xFF); // 大师暖赭
        if (rating >= 5)  return IM_COL32(0x24, 0x62, 0x4E, 0xFF); // 熟练松青
        return IM_COL32(0x6C, 0x7A, 0x32, 0xFF);                   // 入门橄榄
    };

    auto drawIconStatusPill = [&](ImDrawList* dl, ImVec2 pos, IconId ic, const char* txt, ImU32 col) -> ImVec2 {
        ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (11.5f * scale);
        const ImVec2 tsz = (cap_f != nullptr) ? cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, txt) : ImGui::CalcTextSize(txt);
        const float ic_sz = 11.0f * scale;
        const float px = 5.5f * scale;
        const float py = 2.0f * scale;
        const float gap = 3.5f * scale;
        const float w = px * 2.0f + ic_sz + gap + tsz.x;
        const float h = std::max(ic_sz, tsz.y) + py * 2.0f;

        const ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
        const ImVec2 p1(std::ceil(pos.x + w), std::ceil(pos.y + h));
        const ImVec4 cf = ImGui::ColorConvertU32ToFloat4(col);
        const ImU32 bg = ImGui::ColorConvertFloat4ToU32(
            ImVec4(palette.surface_container.x * 0.80f + cf.x * 0.20f,
                   palette.surface_container.y * 0.80f + cf.y * 0.20f,
                   palette.surface_container.z * 0.80f + cf.z * 0.20f,
                   0.98f));
        dl->AddRectFilled(p0, p1, bg, palette.radius_chip);
        dl->AddRect(p0, p1, col, palette.radius_chip, 0, 1.0f);
        const float cy = (p0.y + p1.y) * 0.5f;
        icons.drawIcon(dl, ic,
                       ImVec2(p0.x + px, cy - ic_sz * 0.5f),
                       ImVec2(p0.x + px + ic_sz, cy + ic_sz * 0.5f),
                       col);
        if (cap_f != nullptr) {
            dl->AddText(cap_f, cap_sz, ImVec2(p0.x + px + ic_sz + gap, cy - tsz.y * 0.5f),
                        palette.col_text_primary, txt);
        }
        return ImVec2(p1.x - p0.x, p1.y - p0.y);
    };

    float rendered_min_y = 0.0f;
    if (ImGui::Begin("##ModernUiSelectedCard", nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground)) {
        recordCurrentWindowRect();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        const float inner_w = card_w - pad_x * 2.0f;
        const float action_h = 22.0f * scale;
        const float portrait_sz = 62.0f * scale;
        const float right_gap = 10.0f * scale;
        const float right_w = std::max(120.0f * scale, inner_w - portrait_sz - right_gap);
        ImFont* title_f = (fonts.titleFont() != nullptr) ? fonts.titleFont() : ImGui::GetFont();
        ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        const float title_sz = (title_f != nullptr) ? title_f->FontSize : (17.5f * scale);
        const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (11.5f * scale);

        if (snapshot.selected_unit.present) {
            const bool en = i18n.isEnglishUi();
            const auto& u = snapshot.selected_unit;
            const std::string prof = svToStr(i18n.translateTerm(u.raw_profession, mode));
            const std::string job = svToStr(i18n.translateTerm(
                u.current_job.empty() ? std::string_view("No Job") : std::string_view(u.current_job), mode));
            const ImU32 st_col = stressTierColor(u.stress_tier, palette);
            const ImVec4 st_f = ImGui::ColorConvertU32ToFloat4(st_col);

            // 左侧：62x62*scale 古籍淡彩肖像框 + 2px 情绪边框 + 右下 16px 心情微标 + 左上受伤红十字
            const ImVec2 hdr_p0 = ImGui::GetCursorScreenPos();
            const ImVec2 fp0 = hdr_p0;
            const ImVec2 fp1(hdr_p0.x + portrait_sz, hdr_p0.y + portrait_sz);
            dl->AddRectFilled(fp0, fp1, palette.col_surface, palette.radius_control);
            const float art_pad = 3.0f * scale;
            icons.drawPortrait(dl,
                               portraitForUnit(u.race_name, u.raw_profession, u.sex, u.is_animal, u.age_years),
                               ImVec2(fp0.x + art_pad, fp0.y + art_pad),
                               ImVec2(fp1.x - art_pad, fp1.y - art_pad),
                               IM_COL32_WHITE);
            dl->AddRect(fp0, fp1, st_col, palette.radius_control, 0, 2.0f);
            dl->AddRect(ImVec2(fp0.x - 1.0f, fp0.y - 1.0f),
                        ImVec2(fp1.x + 1.0f, fp1.y + 1.0f),
                        palette.col_outline_strong, palette.radius_control + 0.5f, 0, 1.0f);

            // 右下角 16px 心情小徽标
            {
                const float mb_sz = 16.0f * scale;
                const ImVec2 mb1(fp1.x - 2.0f * scale, fp1.y - 2.0f * scale);
                const ImVec2 mb0(mb1.x - mb_sz, mb1.y - mb_sz);
                const ImVec2 mc((mb0.x + mb1.x) * 0.5f, (mb0.y + mb1.y) * 0.5f);
                dl->AddCircleFilled(mc, mb_sz * 0.54f, palette.col_surface_low, 16);
                dl->AddCircle(mc, mb_sz * 0.54f, st_col, 16, 1.4f);
                const float mi_pad = 2.5f * scale;
                icons.drawIcon(dl, stressTierIcon(u.stress_tier),
                               ImVec2(mb0.x + mi_pad, mb0.y + mi_pad),
                               ImVec2(mb1.x - mi_pad, mb1.y - mi_pad),
                               st_col);
            }

            // 左上角受伤朱砂红十字微标
            if (u.injured) {
                const float cr_sz = 14.0f * scale;
                const ImVec2 cr0(fp0.x + 2.0f * scale, fp0.y + 2.0f * scale);
                const ImVec2 cr1(cr0.x + cr_sz, cr0.y + cr_sz);
                dl->AddRectFilled(cr0, cr1, palette.col_crisis, 2.0f * scale);
                dl->AddRect(cr0, cr1, palette.col_outline_strong, 2.0f * scale, 0, 1.0f);
                const ImVec2 cc((cr0.x + cr1.x) * 0.5f, (cr0.y + cr1.y) * 0.5f);
                const float arm = cr_sz * 0.30f;
                const float thick = std::max(2.0f, 2.2f * scale);
                dl->AddLine(ImVec2(cc.x - arm, cc.y), ImVec2(cc.x + arm, cc.y), palette.col_on_seal, thick);
                dl->AddLine(ImVec2(cc.x, cc.y - arm), ImVec2(cc.x, cc.y + arm), palette.col_on_seal, thick);
            }

            // 右侧 L1：姓名 + 职业副标 + 「定位」图标按钮 + 「深度档案」火漆主按钮
            const float right_x0 = fp1.x + right_gap;
            const char* profile_btn_lbl = uiText(en, "深度档案", "Inspect");
            const float focus_w = u.pos.valid() ? (24.0f * scale) : 0.0f;
            const float prof_btn_w = (u.unit_id >= 0) ? calcIconActionButtonWidth(IconId::Population, profile_btn_lbl, fonts, scale) : 0.0f;
            const float right_btns_w = focus_w + ((focus_w > 0.0f && prof_btn_w > 0.0f) ? (4.0f * scale) : 0.0f) + prof_btn_w;
            const float name_max_w = std::max(56.0f * scale, right_w - right_btns_w - 6.0f * scale);

            const std::string disp_name = truncateUtf8ToWidth(
                u.display_name.empty() ? std::string(uiText(en, "未命名单位", "Unnamed Unit")) : u.display_name,
                title_f, title_sz, name_max_w);
            const std::string disp_prof = truncateUtf8ToWidth(prof, cap_f, cap_sz, name_max_w);

            if (title_f != nullptr) {
                dl->AddText(title_f, title_sz, ImVec2(right_x0, hdr_p0.y), palette.col_text_primary, disp_name.c_str());
            }
            if (cap_f != nullptr) {
                dl->AddText(cap_f, cap_sz, ImVec2(right_x0, hdr_p0.y + title_sz + 1.0f * scale),
                            palette.col_accent_primary, disp_prof.c_str());
            }

            if (right_btns_w > 0.0f) {
                float rbx = hdr_p0.x + inner_w - right_btns_w;
                const float rby = hdr_p0.y + 2.0f * scale;
                if (u.pos.valid()) {
                    ImGui::SetCursorScreenPos(ImVec2(rbx, rby));
                    if (iconActionButton(uiText(en, "定焦位置", "Focus"), IconId::Minimap, "", false, 0,
                                         icons, fonts, palette, scale, ImVec2(focus_w, action_h))) {
                        emitFocusCoord(u.pos, out_commands);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(uiText(en, "定焦位置 (%d, %d, Z:%d)", "Focus (%d, %d, Z:%d)"),
                                          u.pos.x, u.pos.y, u.pos.z);
                    }
                    rbx += focus_w + 4.0f * scale;
                }
                if (u.unit_id >= 0) {
                    ImGui::SetCursorScreenPos(ImVec2(rbx, rby));
                    if (iconActionButton(profile_btn_lbl, IconId::Population, profile_btn_lbl, true, palette.col_accent_primary,
                                         icons, fonts, palette, scale, ImVec2(prof_btn_w, action_h))) {
                        openUnitInspector(u.unit_id);
                    }
                }
            }

            // 右侧 L2（上半，与肖像底齐平）：压力状态文字 + 进度条
            const float stress_y = std::max(hdr_p0.y + title_sz + cap_sz + 5.0f * scale,
                                            fp1.y - (cap_sz + 10.0f * scale));
            char st_buf[64];
            std::snprintf(st_buf, sizeof(st_buf), "%s (%d)", stressTierLabel(u.stress_tier, en), static_cast<int>(u.stress));
            if (cap_f != nullptr) {
                dl->AddText(cap_f, cap_sz, ImVec2(right_x0, stress_y),
                            palette.col_text_secondary, uiText(en, "压力", "Stress"));
                const ImVec2 st_sz = cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, st_buf);
                dl->AddText(cap_f, cap_sz, ImVec2(hdr_p0.x + inner_w - st_sz.x, stress_y),
                            ImGui::ColorConvertFloat4ToU32(st_f), st_buf);
            }
            const float gauge_y = stress_y + cap_sz + 3.0f * scale;
            const float gauge_h = 6.5f * scale;
            drawProgressGauge(dl,
                              ImVec2(right_x0, gauge_y),
                              ImVec2(hdr_p0.x + inner_w, gauge_y + gauge_h),
                              stressTierFraction(u.stress_tier),
                              st_col,
                              palette,
                              scale);

            const float top_block_bottom = std::max(fp1.y, gauge_y + gauge_h);
            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, top_block_bottom + 5.0f * scale));
            dl->AddLine(ImVec2(hdr_p0.x, top_block_bottom + 2.5f * scale),
                        ImVec2(hdr_p0.x + inner_w, top_block_bottom + 2.5f * scale),
                        palette.col_outline_subtle, 1.0f);

            // L2 下半：带语义图标的饥渴困伤徽章行
            if (u.hungry || u.thirsty || u.drowsy || u.injured) {
                ImVec2 cursor = ImGui::GetCursorScreenPos();
                float row_h = 0.0f;
                auto addBadge = [&](bool active, IconId ic, const char* txt, ImU32 col) {
                    if (!active) return;
                    const ImVec2 sz = drawIconStatusPill(dl, cursor, ic, txt, col);
                    cursor.x += sz.x + 5.0f * scale;
                    row_h = std::max(row_h, sz.y);
                };
                addBadge(u.injured, IconId::Wounded, uiText(en, "受伤", "Injured"), palette.col_crisis);
                addBadge(u.thirsty, IconId::Drink,   uiText(en, "口渴", "Thirsty"), palette.col_warning);
                addBadge(u.hungry,  IconId::Food,    uiText(en, "饥饿", "Hungry"),  palette.col_warning);
                addBadge(u.drowsy,  IconId::Bed,     uiText(en, "困倦", "Drowsy"),  palette.col_info);
                ImGui::Dummy(ImVec2(inner_w, row_h + 1.0f * scale));
            }

            // L2 当前工作图标行
            {
                const ImVec2 jp = ImGui::GetCursorScreenPos();
                const float j_ic = 13.0f * scale;
                const float line_h = std::max(j_ic, cap_sz + 2.0f * scale);
                icons.drawIcon(dl, IconId::Labor,
                               ImVec2(jp.x, jp.y + (line_h - j_ic) * 0.5f),
                               ImVec2(jp.x + j_ic, jp.y + (line_h + j_ic) * 0.5f),
                               palette.col_accent_primary);
                const char* jlbl = uiText(en, "工作: ", "Job: ");
                const ImVec2 jlbl_sz = (cap_f != nullptr)
                    ? cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, jlbl)
                    : ImGui::CalcTextSize(jlbl);
                const float tx = jp.x + j_ic + 5.0f * scale;
                const float job_max_w = std::max(40.0f * scale, inner_w - (tx - jp.x) - jlbl_sz.x);
                const std::string disp_job = truncateUtf8ToWidth(job, cap_f, cap_sz, job_max_w);
                if (cap_f != nullptr) {
                    dl->AddText(cap_f, cap_sz, ImVec2(tx, jp.y + (line_h - cap_sz) * 0.5f),
                                palette.col_text_secondary, jlbl);
                    dl->AddText(cap_f, cap_sz, ImVec2(tx + jlbl_sz.x, jp.y + (line_h - cap_sz) * 0.5f),
                                palette.col_text_primary, disp_job.c_str());
                }
                ImGui::Dummy(ImVec2(inner_w, line_h));
            }

            // L3：最高 3 项专长按等级色阶着色的胶囊徽章
            if (!u.top_skills.empty()) {
                const size_t count = std::min<size_t>(3, u.top_skills.size());
                ImVec2 pos = ImGui::GetCursorScreenPos();
                const float start_x = pos.x;
                const float max_x = start_x + inner_w;
                float line_h = 0.0f;
                float total_h = 0.0f;

                for (size_t i = 0; i < count; ++i) {
                    const auto& sk = u.top_skills[i];
                    const std::string sk_name = svToStr(i18n.translateTerm(sk.raw_skill_name, mode));
                    char chip[96];
                    std::snprintf(chip, sizeof(chip), "%s Lv.%d", sk_name.c_str(), static_cast<int>(sk.rating));

                    const ImVec2 txt_sz = ImGui::CalcTextSize(chip);
                    const float est_w = txt_sz.x + 14.0f * scale;
                    if (i > 0 && pos.x + est_w > max_x) {
                        pos.x = start_x;
                        pos.y += line_h + 3.0f * scale;
                        total_h += line_h + 3.0f * scale;
                        line_h = 0.0f;
                    }
                    ImVec2 chip_sz{};
                    drawStatusPill(dl, pos, chip, skillPillColor(sk.rating), palette, scale, &chip_sz);
                    pos.x += chip_sz.x + 5.0f * scale;
                    line_h = std::max(line_h, chip_sz.y);
                }
                total_h += line_h;
                ImGui::Dummy(ImVec2(inner_w, total_h));
            }
        } else if (snapshot.selected_building.present) {
            const bool en = i18n.isEnglishUi();
            const auto& b = snapshot.selected_building;
            const std::string b_name = b.raw_name.empty()
                ? svToStr(i18n.translateTerm(b.raw_type_name, mode))
                : svToStr(i18n.translateTerm(b.raw_name, mode));
            const std::string b_type = svToStr(i18n.translateTerm(b.raw_type_name, mode));

            // 左侧：62x62*scale 具体建筑古籍淡彩图框
            const ImVec2 hdr_p0 = ImGui::GetCursorScreenPos();
            const ImVec2 fp0 = hdr_p0;
            const ImVec2 fp1(hdr_p0.x + portrait_sz, hdr_p0.y + portrait_sz);
            const ImU32 frame_col = b.suspended ? palette.col_warning : palette.col_brass_rim;
            dl->AddRectFilled(fp0, fp1, palette.col_surface, palette.radius_control);
            const float art_pad = 4.0f * scale;
            icons.drawBuildingIcon(dl,
                                   buildingSpriteForRawTypeName(b.raw_type_name, b.raw_name),
                                   ImVec2(fp0.x + art_pad, fp0.y + art_pad),
                                   ImVec2(fp1.x - art_pad, fp1.y - art_pad),
                                   IM_COL32_WHITE);
            dl->AddRect(fp0, fp1, frame_col, palette.radius_control, 0, 2.0f);
            dl->AddRect(ImVec2(fp0.x - 1.0f, fp0.y - 1.0f),
                        ImVec2(fp1.x + 1.0f, fp1.y + 1.0f),
                        palette.col_outline_strong, palette.radius_control + 0.5f, 0, 1.0f);

            // 右侧 L1：建筑名 + 类型副标 + 「定位」「设施管理」主按钮
            const float right_x0 = fp1.x + right_gap;
            const char* manage_btn_lbl = uiText(en, "设施管理", "Manage");
            const float focus_w = b.pos.valid() ? (24.0f * scale) : 0.0f;
            const float manage_w = (b.building_id >= 0) ? calcIconActionButtonWidth(IconId::Settings, manage_btn_lbl, fonts, scale) : 0.0f;
            const float right_btns_w = focus_w + ((focus_w > 0.0f && manage_w > 0.0f) ? (4.0f * scale) : 0.0f) + manage_w;
            const float name_max_w = std::max(56.0f * scale, right_w - right_btns_w - 6.0f * scale);

            const std::string disp_bname = truncateUtf8ToWidth(
                b_name.empty() ? std::string(uiText(en, "建筑设施", "Building")) : b_name,
                title_f, title_sz, name_max_w);
            const std::string disp_btype = truncateUtf8ToWidth(
                std::string(uiText(en, "类型: ", "Type: ")) + b_type,
                cap_f, cap_sz, name_max_w);

            if (title_f != nullptr) {
                dl->AddText(title_f, title_sz, ImVec2(right_x0, hdr_p0.y), palette.col_text_primary, disp_bname.c_str());
            }
            if (cap_f != nullptr) {
                dl->AddText(cap_f, cap_sz, ImVec2(right_x0, hdr_p0.y + title_sz + 1.0f * scale),
                            palette.col_accent_primary, disp_btype.c_str());
            }

            if (right_btns_w > 0.0f) {
                float rbx = hdr_p0.x + inner_w - right_btns_w;
                const float rby = hdr_p0.y + 2.0f * scale;
                if (b.pos.valid()) {
                    ImGui::SetCursorScreenPos(ImVec2(rbx, rby));
                    if (iconActionButton(uiText(en, "定焦位置", "Focus"), IconId::Minimap, "", false, 0,
                                         icons, fonts, palette, scale, ImVec2(focus_w, action_h))) {
                        emitFocusCoord(b.pos, out_commands);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(uiText(en, "定焦位置 (%d, %d, Z:%d)", "Focus (%d, %d, Z:%d)"),
                                          b.pos.x, b.pos.y, b.pos.z);
                    }
                    rbx += focus_w + 4.0f * scale;
                }
                if (b.building_id >= 0) {
                    ImGui::SetCursorScreenPos(ImVec2(rbx, rby));
                    if (iconActionButton(manage_btn_lbl, IconId::Settings, manage_btn_lbl, true, palette.col_accent_primary,
                                         icons, fonts, palette, scale, ImVec2(manage_w, action_h))) {
                        openBuildingInspector(b.building_id);
                    }
                }
            }

            // 右侧 L2：运转/暂停状态药丸 + 排队任务数
            const float status_y = std::max(hdr_p0.y + title_sz + cap_sz + 6.0f * scale,
                                            fp1.y - (cap_sz + 8.0f * scale));
            ImVec2 pill_sz{};
            drawStatusPill(dl,
                           ImVec2(right_x0, status_y),
                           b.suspended
                               ? uiText(en, "已暂停施工/运作", "Suspended")
                               : uiText(en, "正常运转中", "Operational"),
                           b.suspended ? palette.col_warning : palette.col_healthy,
                           palette,
                           scale,
                           &pill_sz);

            const float job_x = right_x0 + pill_sz.x + 8.0f * scale;
            const float o_ic = 12.0f * scale;
            icons.drawIcon(dl, IconId::Orders,
                           ImVec2(job_x, status_y + (pill_sz.y - o_ic) * 0.5f),
                           ImVec2(job_x + o_ic, status_y + (pill_sz.y + o_ic) * 0.5f),
                           palette.col_text_secondary);
            char qbuf[48];
            std::snprintf(qbuf, sizeof(qbuf), uiText(en, "任务 %d", "Jobs %d"), static_cast<int>(b.active_jobs));
            if (cap_f != nullptr) {
                dl->AddText(cap_f, cap_sz,
                            ImVec2(job_x + o_ic + 4.0f * scale, status_y + (pill_sz.y - cap_sz) * 0.5f),
                            palette.col_text_secondary, qbuf);
            }

            const float bld_bottom = std::max(fp1.y, status_y + pill_sz.y);
            ImGui::SetCursorScreenPos(ImVec2(hdr_p0.x, bld_bottom));
            ImGui::Dummy(ImVec2(inner_w, 0.0f));
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        rendered_min_y = wp.y;
        dl->ChannelsSetCurrent(0);
        dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
        dl->PopClipRect();
        dl->ChannelsMerge();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    return rendered_min_y;
}

void M1Hud::renderSettingsDrawer(const ImVec2& display_size,
                                 float scale,
                                 bool in_fortress_hud,
                                 bool ui_takeover_active,
                                 float bottom_reserve,
                                 const TelemetryMetrics& telemetry,
                                 double local_render_us,
                                 const FontManager& fonts,
                                 const ThemePalette& palette,
                                 const IconAtlas& icons,
                                 bool en,
                                 const LocalizationStatus& loc_status,
                                 ModConfig& config,
                                 HudUpdateResult& res,
                                 std::vector<UiCommand>& out_commands) {
    const float drawer_w = std::min(404.0f * scale, std::max(260.0f, display_size.x - 24.0f * scale));
    const float top_y = (in_fortress_hud ? topBarHeight(display_size, scale) : 44.0f * scale) + 10.0f * scale;
    const float bottom_guard = in_fortress_hud
        ? (ui_takeover_active ? std::max(0.0f, bottom_reserve) : (std::max(0.0f, bottom_reserve) + 2.0f * scale))
        : (20.0f * scale);
    const float max_h = std::max(100.0f, display_size.y - top_y - bottom_guard);

    ImGui::SetNextWindowPos(ImVec2(display_size.x - 12.0f * scale, top_y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(drawer_w, 0.0f), ImVec2(drawer_w, max_h));

    constexpr ImGuiWindowFlags kSettingsDrawerFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) |
        ImGuiWindowFlags_AlwaysAutoResize;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, palette.radius_island);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette.surface_dim);

    if (ImGui::Begin("##ModernUiSettingsDrawer", nullptr, kSettingsDrawerFlags)) {
        settings_rect_index_ = interactive_rects_.size();
        recordCurrentWindowRect();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float content_w = ImGui::GetContentRegionAvail().x;
        const float card_pad_x = 10.0f * scale;
        const float card_pad_y = 9.0f * scale;

        // 标题行：齿轮图标 + 标题 + 关闭按钮
        {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float h_icon = 18.0f * scale;
            icons.drawIcon(dl, IconId::Settings,
                           ImVec2(hp.x, hp.y + 2.0f * scale),
                           ImVec2(hp.x + h_icon, hp.y + 2.0f * scale + h_icon),
                           palette.col_accent_primary);
            ImGui::Dummy(ImVec2(h_icon, h_icon + 2.0f * scale));
            ImGui::SameLine(0.0f, 7.0f * scale);
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "编年史界面设置", "Chronicle UI Settings"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::SameLine();
            const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
            if (close_x > ImGui::GetCursorPosX()) {
                ImGui::SetCursorPosX(close_x);
            }
            if (ImGui::SmallButton("×")) {
                setSettingsOpen(false);
            }
        }

        ImGui::Spacing();

        auto renderCard = [&](const char* card_title, auto&& body_fn) {
            const ImVec2 card_start = ImGui::GetCursorScreenPos();
            const float card_x0 = card_start.x;
            const float card_x1 = card_x0 + content_w;
            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);

            ImGui::SetCursorScreenPos(ImVec2(card_x0 + card_pad_x, card_start.y + card_pad_y));
            ImGui::BeginGroup();
            if (card_title != nullptr && card_title[0] != '\0') {
                if (fonts.captionFont() != nullptr) {
                    ImGui::PushFont(fonts.captionFont());
                }
                ImGui::TextColored(palette.accent_primary, "%s", card_title);
                if (fonts.captionFont() != nullptr) {
                    ImGui::PopFont();
                }
                ImGui::Spacing();
            }
            const float inner_w = std::max(120.0f, content_w - card_pad_x * 2.0f);
            body_fn(card_x0 + card_pad_x, inner_w);
            ImGui::EndGroup();

            const float card_y1 = std::max(card_start.y + 24.0f * scale, ImGui::GetItemRectMax().y + card_pad_y);
            dl->ChannelsSetCurrent(0);
            drawCardSection(dl, ImVec2(card_x0, card_start.y), ImVec2(card_x1, card_y1), palette, scale, false);
            dl->ChannelsMerge();

            ImGui::SetCursorScreenPos(ImVec2(card_x0, card_y1 + 8.0f * scale));
            ImGui::Dummy(ImVec2(content_w, 0.0f));
        };

        // ==================================================================
        // 卡片 1：外观与布局
        // ==================================================================
        renderCard(uiText(en, "外观与布局", "Appearance & Layout"), [&](float inner_x0, float inner_w) {
            // 界面语言（自动 / 简体中文 / English）
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "界面语言", "UI Language"));
            const char* lang_labels[3] = {
                uiText(en, "自动", "Auto"),
                uiText(en, "简体中文", "简体中文"),
                "English",
            };
            int lang_idx = (config.ui_language == UiLanguage::ZhCn)
                ? 1
                : ((config.ui_language == UiLanguage::EnUs) ? 2 : 0);
            if (segmentedControl("UiLangSeg", lang_labels, 3, &lang_idx, palette, scale)) {
                const UiLanguage next_lang = (lang_idx == 1)
                    ? UiLanguage::ZhCn
                    : ((lang_idx == 2) ? UiLanguage::EnUs : UiLanguage::Auto);
                if (next_lang != config.ui_language) {
                    config.ui_language = next_lang;
                    res.config_changed = true;
                    emitSaveConfig(config, out_commands);
                }
            }

            ImGui::Spacing();

            // 术语本地化模式
            const std::string glossary_heading = formatSuffixHotkeyLabel(
                uiText(en, "术语本地化模式", "Glossary Mode"), config.hotkeys.toggle_glossary, true);
            ImGui::TextColored(palette.text_secondary, "%s", glossary_heading.c_str());
            const char* glossary_labels[2] = {
                uiText(en, "词表中文", "Glossary"),
                uiText(en, "英文原文", "Original"),
            };
            int glossary_idx = (config.glossary_mode == GlossaryMode::Original) ? 1 : 0;
            if (segmentedControl("GlossarySeg", glossary_labels, 2, &glossary_idx, palette, scale)) {
                const GlossaryMode next_mode = (glossary_idx == 1) ? GlossaryMode::Original : GlossaryMode::GlossaryLookup;
                if (next_mode != config.glossary_mode) {
                    config.glossary_mode = next_mode;
                    res.config_changed = true;
                    emitSaveConfig(config, out_commands);
                }
            }

            ImGui::Spacing();

            // UI 缩放滑块 + 胶囊预设
            ImGui::TextColored(palette.text_secondary, "%s", uiText(en, "界面缩放 (80% ~ 200%)", "UI Scale (80% ~ 200%)"));
            float pct_val = FontManager::clampScale(scale_draft_) * 100.0f;
            ImGui::SetNextItemWidth(std::max(120.0f * scale, inner_w));
            if (ImGui::SliderFloat("##UiScaleSlider", &pct_val, 80.0f, 200.0f, "%.0f%%")) {
                scale_draft_ = FontManager::clampScale(pct_val / 100.0f);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                const float committed = FontManager::clampScale(std::round(scale_draft_ * 20.0f) / 20.0f);
                scale_draft_ = committed;
                if (std::fabs(committed - config.ui_scale) > 0.001f) {
                    config.ui_scale = committed;
                    res.config_changed = true;
                    res.theme_dirty = true;
                    res.font_rebuild_needed = true;
                    emitSaveConfig(config, out_commands);
                }
            }

            auto scalePresetChip = [&](const char* lbl, float target) {
                const bool sel = (std::fabs(config.ui_scale - target) < 0.01f);
                if (filterChip(lbl, lbl, sel, palette, scale)) {
                    scale_draft_ = target;
                    if (std::fabs(target - config.ui_scale) > 0.001f) {
                        config.ui_scale = target;
                        res.config_changed = true;
                        res.theme_dirty = true;
                        res.font_rebuild_needed = true;
                        emitSaveConfig(config, out_commands);
                    }
                }
            };
            scalePresetChip("85%", 0.85f);
            ImGui::SameLine(0.0f, 5.0f * scale);
            scalePresetChip("100%", 1.0f);
            ImGui::SameLine(0.0f, 5.0f * scale);
            scalePresetChip("125%", 1.25f);
            ImGui::SameLine(0.0f, 5.0f * scale);
            scalePresetChip("150%", 1.50f);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const float switch_w = 40.0f * scale;
            const float switch_x = inner_x0 + inner_w - switch_w;
            auto toggleRow = [&](const char* label, const char* widget_id, bool* value) -> bool {
                const ImVec2 row_p = ImGui::GetCursorScreenPos();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_primary, "%s", label);
                ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetItemRectMax().x + 8.0f * scale, switch_x),
                                                 row_p.y + 1.0f * scale));
                const bool toggled = toggleSwitch(widget_id, value, palette, scale);
                ImGui::SetCursorScreenPos(ImVec2(inner_x0, std::max(ImGui::GetItemRectMax().y, row_p.y + 24.0f * scale) + 4.0f * scale));
                ImGui::Dummy(ImVec2(inner_w, 0.0f));
                return toggled;
            };

            if (toggleRow(uiText(en, "底栏纯图标紧凑模式", "Compact Icon Bottom Dock"),
                          "##CompactIconDockToggle",
                          &config.compact_icon_dock)) {
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (toggleRow(uiText(en, "右上角实时小地图", "Live Top-Right Minimap"),
                          "##MinimapVisibleToggle",
                          &config.minimap_visible)) {
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }

            const std::string hud_visible_lbl = formatSuffixHotkeyLabel(
                uiText(en, "显示编年史主界面", "Show Chronicle HUD"), config.hotkeys.toggle_hud, true);
            if (toggleRow(hud_visible_lbl.c_str(), uiText(en, "显示编年史主界面", "Show Chronicle HUD"), &config.hud_visible)) {
                if (!config.hud_visible) {
                    setSettingsOpen(false);
                    setSystemMenuOpen(false);
                    active_preview_ = PreviewModule::None;
                    closeAllMainPanels();
                    closeM6All();
                    closeM7All();
                    closeM8All();
                    setOverlayOpen(false);
                }
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }

            if (!dismissed_report_ids_.empty()) {
                char restore_buf[64];
                std::snprintf(restore_buf,
                              sizeof(restore_buf),
                              uiText(en, "恢复已消隐警报(%zu)", "Restore Dismissed Alerts (%zu)"),
                              dismissed_report_ids_.size());
                if (filterChip("##RestoreAlerts", restore_buf, false, palette, scale)) {
                    dismissed_report_ids_.clear();
                }
            }
        });

        // ==================================================================
        // 卡片 2：快捷键自定义
        // ==================================================================
        renderCard("", [&](float inner_x0, float inner_w) {
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary, "%s", uiText(en, "快捷键自定义", "Hotkey Bindings"));
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }

            ImGui::SameLine();
            const char* reset_lbl = uiText(en, "恢复默认热键", "Reset Defaults");
            const float reset_w = ImGui::CalcTextSize(reset_lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
            const float reset_x = inner_x0 + inner_w - reset_w;
            if (reset_x > ImGui::GetCursorScreenPos().x) {
                ImGui::SetCursorScreenPos(ImVec2(reset_x, ImGui::GetCursorScreenPos().y));
            }
            if (ImGui::SmallButton(reset_lbl)) {
                cancelHotkeyCapture();
                const HotkeyBindings defaults{};
                if (config.hotkeys != defaults) {
                    config.hotkeys = defaults;
                    res.config_changed = true;
                    emitSaveConfig(config, out_commands);
                }
            }

            ImGui::Spacing();

            const float trailing_btn_w = std::max(
                ImGui::CalcTextSize(uiText(en, "解绑", "Unbind")).x,
                ImGui::CalcTextSize(uiText(en, "取消", "Cancel")).x) + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
            const float normal_key_w = std::max(
                ImGui::CalcTextSize("Ctrl+Shift+F12").x + ImGui::GetStyle().FramePadding.x * 2.0f,
                92.0f * scale);
            const float right_edge_x = inner_x0 + inner_w;

            for (HotkeyAction action : kAllHotkeyActions) {
                ImGui::PushID(static_cast<int>(action));
                const bool is_recording = (capturing_hotkey_ && capturing_action_ == action);
                const std::string& bound = config.hotkeys.get(action);

                const ImVec2 row_p0 = ImGui::GetCursorScreenPos();
                const float row_h = ImGui::GetFrameHeight() + 6.0f * scale;
                const ImU32 row_bg = is_recording ? palette.col_accent_container : palette.col_surface_low;
                dl->AddRectFilled(ImVec2(inner_x0, row_p0.y),
                                  ImVec2(right_edge_x, row_p0.y + row_h),
                                  row_bg,
                                  palette.radius_control);

                ImGui::SetCursorScreenPos(ImVec2(inner_x0 + 6.0f * scale, row_p0.y + 3.0f * scale));
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(hotkeyActionLabel(action, en));

                if (is_recording) {
                    const char* prompt_lbl = uiText(en,
                                                    "请按键... (Esc取消/退格解绑)###HotkeyBind",
                                                    "Press key... (Esc/Bksp)###HotkeyBind");
                    const float prompt_text_w = ImGui::CalcTextSize(uiText(en,
                                                                           "请按键... (Esc取消/退格解绑)",
                                                                           "Press key... (Esc/Bksp)")).x +
                                                ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
                    const float same_line_needed = prompt_text_w + 4.0f * scale + trailing_btn_w;
                    const float avail_x = right_edge_x - 4.0f * scale - (ImGui::GetItemRectMax().x + 6.0f * scale);
                    if (avail_x >= same_line_needed) {
                        ImGui::SetCursorScreenPos(ImVec2(right_edge_x - 4.0f * scale - same_line_needed,
                                                         row_p0.y + 3.0f * scale));
                    } else {
                        ImGui::SetCursorScreenPos(ImVec2(inner_x0 + 6.0f * scale, row_p0.y + row_h + 2.0f * scale));
                    }

                    ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.bg_active);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.accent_primary);
                    ImGui::SmallButton(prompt_lbl);
                    ImGui::PopStyleColor(4);

                    ImGui::SameLine(0.0f, 4.0f * scale);
                    if (ImGui::SmallButton(uiText(en, "取消###HotkeyCancel", "Cancel###HotkeyCancel"))) {
                        cancelHotkeyCapture();
                    }
                } else {
                    const float pair_w = normal_key_w + 4.0f * scale + trailing_btn_w;
                    const float target_x = right_edge_x - 4.0f * scale - pair_w;
                    ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetItemRectMax().x + 6.0f * scale, target_x),
                                                     row_p0.y + 3.0f * scale));

                    const std::string key_btn_lbl =
                        (bound.empty() ? std::string(uiText(en, "未绑定", "Unbound")) : bound) + "###HotkeyBind";
                    if (bound.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, palette.text_secondary);
                    }
                    if (ImGui::Button(key_btn_lbl.c_str(), ImVec2(normal_key_w, 0.0f))) {
                        capturing_hotkey_ = true;
                        capturing_action_ = action;
                        hotkey_feedback_msg_.clear();
                    }
                    if (bound.empty()) {
                        ImGui::PopStyleColor();
                    }

                    ImGui::SameLine(0.0f, 4.0f * scale);
                    const char* unbind_lbl = uiText(en, "解绑###HotkeyUnbind", "Unbind###HotkeyUnbind");
                    if (bound.empty()) {
                        ImGui::BeginDisabled(true);
                        ImGui::SmallButton(unbind_lbl);
                        ImGui::EndDisabled();
                    } else {
                        if (ImGui::SmallButton(unbind_lbl)) {
                            config.hotkeys.mutableGet(action).clear();
                            hotkey_feedback_msg_.clear();
                            res.config_changed = true;
                            emitSaveConfig(config, out_commands);
                        }
                    }
                }

                const float next_y = std::max(row_p0.y + row_h, ImGui::GetItemRectMax().y + 3.0f * scale) + 4.0f * scale;
                ImGui::SetCursorScreenPos(ImVec2(inner_x0, next_y));
                ImGui::Dummy(ImVec2(inner_w, 0.0f));
                ImGui::PopID();
            }

            if (!hotkey_feedback_msg_.empty()) {
                ImGui::PushTextWrapPos(inner_x0 + inner_w);
                ImGui::TextColored(palette.warning, "%s", hotkey_feedback_msg_.c_str());
                ImGui::PopTextWrapPos();
            }
        });

        // ==================================================================
        // 卡片 3：词库、字体与遥测
        // ==================================================================
        renderCard(uiText(en, "词库、字体与遥测", "Glossary, Font & Telemetry"), [&](float inner_x0, float inner_w) {
            const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
            ImVec2 pill_sz{};
            char dfcn_buf[96];
            if (loc_status.dfcn_detected) {
                std::snprintf(dfcn_buf,
                              sizeof(dfcn_buf),
                              uiText(en,
                                     "DFCN 已挂载 (%zu条/%zu模板)",
                                     "DFCN Mounted (%zu terms / %zu templates)"),
                              loc_status.dfcn_entries,
                              loc_status.dfcn_templates);
            } else {
                std::snprintf(dfcn_buf,
                              sizeof(dfcn_buf),
                              uiText(en, "内置词表模式 (%zu条)", "Built-in Glossary (%zu terms)"),
                              loc_status.builtin_entries);
            }
            drawStatusPill(dl,
                           pill_pos,
                           dfcn_buf,
                           loc_status.dfcn_detected ? palette.col_healthy : palette.col_warning,
                           palette,
                           scale,
                           &pill_sz);
            ImGui::Dummy(pill_sz);

            ImGui::TextColored(palette.text_secondary,
                               uiText(en,
                                      "词条统计: 内置 %zu · DFCN %zu · 模板 %zu · 自定义 %zu",
                                      "Entries: Built-in %zu · DFCN %zu · Templates %zu · User %zu"),
                               loc_status.builtin_entries,
                               loc_status.dfcn_entries,
                               loc_status.dfcn_templates,
                               loc_status.user_entries);

            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::PushTextWrapPos(inner_x0 + inner_w);
            if (!loc_status.dfcn_detected) {
                ImGui::TextColored(
                    palette.text_secondary,
                    "%s",
                    uiText(en,
                           "完整游戏文本汉化请订阅 Steam 创意工坊 DFCN (3811193379)（本MOD与汉化解耦）",
                           "For full Chinese game text, subscribe to Steam Workshop DFCN (3811193379) (decoupled from this mod)."));
            }
            if (!loc_status.dfcn_runtime_dir.empty()) {
                ImGui::TextColored(palette.text_tertiary,
                                   uiText(en, "DFCN 路径: %s", "DFCN Path: %s"),
                                   loc_status.dfcn_runtime_dir.c_str());
            }
            ImGui::TextColored(palette.text_tertiary,
                               uiText(en, "当前字体: %s", "Active Font: %s"),
                               loc_status.active_font_path.c_str());
            ImGui::PopTextWrapPos();
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const double render_us = (telemetry.last_render_us > 0.0) ? telemetry.last_render_us : local_render_us;
            ImGui::Text(uiText(en, "快照采集耗时: %.1f us (%.3f ms)", "Snapshot Time: %.1f us (%.3f ms)"),
                        telemetry.last_snapshot_us, telemetry.last_snapshot_us / 1000.0);
            ImGui::Text(uiText(en, "UI 渲染耗时: %.1f us (%.3f ms)", "UI Render Time: %.1f us (%.3f ms)"),
                        render_us, render_us / 1000.0);
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::TextColored(palette.text_tertiary,
                               uiText(en, "快照序号: %llu · 已渲染帧: %llu", "Snapshot #%llu · Rendered Frames: %llu"),
                               static_cast<unsigned long long>(telemetry.snapshot_seq),
                               static_cast<unsigned long long>(telemetry.rendered_frames));
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
        });

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, false);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void M1Hud::renderMapCursorCanvas(const ImVec2& display_size,
                                  float scale,
                                  const FortressSnapshot& snapshot,
                                  const ThemePalette& palette) const {
    (void)palette;
    if (!snapshot.ui_takeover_active || !snapshot.map_loaded) {
        return;
    }
    const bool has_hover = hovered_map_tile_.valid() && hovered_map_tile_.z == snapshot.viewport.window_z;
    const bool has_sel = snapshot.selected_map_coord.valid() &&
                         snapshot.selected_map_coord.z == snapshot.viewport.window_z;
    if (!has_hover && !has_sel) {
        return;
    }

    constexpr ImGuiWindowFlags kMapCanvasFlags =
        ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##ModernUiMapCursorCanvas", nullptr, kMapCanvasFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto drawTileFrame = [&](const WorldCoord& coord,
                                 const ImVec4& accent,
                                 float fill_alpha,
                                 float border_thick,
                                 bool double_rim) {
            float min_x = 0.0f;
            float min_y = 0.0f;
            float max_x = 0.0f;
            float max_y = 0.0f;
            if (!ViewportProjector::tileSpanToLogicalRect(
                    snapshot.viewport, coord.z, coord.y, coord.x, coord.x, min_x, min_y, max_x, max_y)) {
                return;
            }
            const ImVec2 p0(min_x, min_y);
            const ImVec2 p1(max_x, max_y);
            const ImU32 fill_col = ImGui::ColorConvertFloat4ToU32(
                ImVec4(accent.x, accent.y, accent.z, fill_alpha));
            const ImU32 rim_col = ImGui::ColorConvertFloat4ToU32(
                ImVec4(accent.x, accent.y, accent.z, 0.94f));
            dl->AddRectFilled(p0, p1, fill_col, 1.5f * scale);
            if (double_rim) {
                dl->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f),
                            ImVec2(p1.x + 1.0f, p1.y + 1.0f),
                            IM_COL32(12, 10, 8, 210),
                            2.0f * scale,
                            0,
                            border_thick + 1.5f);
            }
            dl->AddRect(p0, p1, rim_col, 1.5f * scale, 0, border_thick);

            const float tile_w = max_x - min_x;
            const float tile_h = max_y - min_y;
            const float arm = std::clamp(std::min(tile_w, tile_h) * 0.28f, 3.0f * scale, 9.0f * scale);
            const float tick_thick = std::max(border_thick + 0.6f, 2.0f * scale);
            // 四角石刻 L 形高亮卡扣
            dl->AddLine(p0, ImVec2(p0.x + arm, p0.y), rim_col, tick_thick);
            dl->AddLine(p0, ImVec2(p0.x, p0.y + arm), rim_col, tick_thick);
            dl->AddLine(ImVec2(p1.x, p0.y), ImVec2(p1.x - arm, p0.y), rim_col, tick_thick);
            dl->AddLine(ImVec2(p1.x, p0.y), ImVec2(p1.x, p0.y + arm), rim_col, tick_thick);
            dl->AddLine(ImVec2(p0.x, p1.y), ImVec2(p0.x + arm, p1.y), rim_col, tick_thick);
            dl->AddLine(ImVec2(p0.x, p1.y), ImVec2(p0.x, p1.y - arm), rim_col, tick_thick);
            dl->AddLine(p1, ImVec2(p1.x - arm, p1.y), rim_col, tick_thick);
            dl->AddLine(p1, ImVec2(p1.x, p1.y - arm), rim_col, tick_thick);
        };

        if (has_hover) {
            const ImVec4 cyan_accent(0.32f, 0.84f, 0.90f, 1.0f);
            drawTileFrame(hovered_map_tile_, cyan_accent, 0.14f, 1.4f * scale, false);
        }
        if (has_sel) {
            const ImVec4 map_gold_accent(0.92f, 0.76f, 0.36f, 1.0f);
            drawTileFrame(snapshot.selected_map_coord, map_gold_accent, 0.20f, 2.0f * scale, true);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M1Hud::renderSavingBanner(const ImVec2& display_size,
                               float top_bar_h,
                               float scale,
                               const ThemePalette& palette,
                               bool en) const {
    const float banner_y = top_bar_h + 12.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, banner_y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.96f));

    if (ImGui::Begin("##ModernUiSavingBanner",
                     nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs)) {
        const float wave = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
        const ImVec4 pulse_gold(
            palette.border_gold.x * (0.80f + 0.20f * wave),
            palette.border_gold.y * (0.80f + 0.20f * wave),
            palette.border_gold.z * (0.70f + 0.30f * wave),
            1.0f);
        ImGui::TextColored(pulse_gold, "%s", uiText(en, "正在保存要塞进度，请稍候…", "Saving fortress, please wait..."));

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void M1Hud::renderMinimapIsland(const ImVec2& display_size,
                                float top_bar_h,
                                float bottom_reserve,
                                float scale,
                                const FortressSnapshot& snapshot,
                                const FontManager& fonts,
                                const ThemePalette& palette,
                                const IconAtlas& icons,
                                bool en,
                                ModConfig& config,
                                HudUpdateResult& res,
                                std::vector<UiCommand>& out_commands) {
    const float top_y = top_bar_h + 10.0f * scale;
    const float margin_r = 12.0f * scale;
    const float avail_h = display_size.y - top_y - std::max(0.0f, bottom_reserve) - 8.0f * scale;
    if (avail_h < 34.0f * scale) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(display_size.x - margin_r, top_y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    const bool expanded = config.minimap_visible;
    const float card_w = std::min(176.0f * scale, std::max(136.0f * scale, display_size.x - 24.0f * scale));
    if (expanded) {
        ImGui::SetNextWindowSize(ImVec2(card_w, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    } else {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 6.0f * scale));
    }

    if (ImGui::Begin("##ModernUiMinimapIsland", nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground)) {
        recordCurrentWindowRect();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        ImFont* cap_f = (fonts.captionFont() != nullptr) ? fonts.captionFont() : ImGui::GetFont();
        const float cap_sz = (cap_f != nullptr) ? cap_f->FontSize : (11.5f * scale);
        const auto& cal = snapshot.calendar;

        if (expanded) {
            const float inner_w = card_w - 16.0f * scale;

            // 顶部：Minimap 图标 + 海拔 Z %d + 折叠按钮
            const ImVec2 hdr_p = ImGui::GetCursorScreenPos();
            const float icon_sz = 15.0f * scale;
            const float toggle_sz = 22.0f * scale;
            icons.drawIcon(dl, IconId::Minimap,
                           ImVec2(hdr_p.x, hdr_p.y + (toggle_sz - icon_sz) * 0.5f),
                           ImVec2(hdr_p.x + icon_sz, hdr_p.y + (toggle_sz + icon_sz) * 0.5f),
                           palette.col_accent_primary);
            ImGui::Dummy(ImVec2(icon_sz, toggle_sz));
            ImGui::SameLine(0.0f, 5.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "海拔 Z %d", "Elev Z %d"),
                               static_cast<int>(snapshot.viewport.window_z));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uiText(en,
                                         "当前视口海拔 Z = %d (总层数 %d)",
                                         "Current viewport Z = %d (Total levels: %d)"),
                                  static_cast<int>(snapshot.viewport.window_z),
                                  static_cast<int>(snapshot.map_size_z));
            }
            ImGui::SameLine();
            const float toggle_x = hdr_p.x + inner_w - toggle_sz;
            ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetCursorScreenPos().x, toggle_x), hdr_p.y));
            if (iconActionButton("###MinimapToggle", IconId::Count, "—", false, 0,
                                 icons, fonts, palette, scale, ImVec2(toggle_sz, toggle_sz))) {
                config.minimap_visible = false;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "折叠右上实时小地图", "Collapse minimap"));
            }

            ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));

            // 中部：8px 圆角画框绘制实时小地图纹理与当前视口框
            const int32_t map_w = (snapshot.minimap != nullptr && snapshot.minimap->map_size_x > 0)
                ? snapshot.minimap->map_size_x
                : snapshot.map_size_x;
            const int32_t map_h = (snapshot.minimap != nullptr && snapshot.minimap->map_size_y > 0)
                ? snapshot.minimap->map_size_y
                : snapshot.map_size_y;

            const float chrome_h = toggle_sz + 4.0f * scale + 6.0f * scale + 26.0f * scale + 5.0f * scale + cap_sz + 18.0f * scale;
            const float max_canvas_h = std::max(44.0f * scale, avail_h - chrome_h);
            const float canvas_w = inner_w;
            float canvas_h = canvas_w;
            if (map_w > 0 && map_h > 0) {
                canvas_h = std::clamp(canvas_w * (static_cast<float>(map_h) / static_cast<float>(map_w)),
                                      std::min(88.0f * scale, max_canvas_h),
                                      canvas_w);
            }
            canvas_h = std::min(canvas_h, max_canvas_h);

            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            const ImVec2 c1(c0.x + canvas_w, c0.y + canvas_h);
            const float frame_r = 2.0f * scale;

            ImGui::InvisibleButton("##MinimapCanvas", ImVec2(canvas_w, canvas_h));
            const bool canvas_hovered = ImGui::IsItemHovered();
            const bool canvas_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
            const bool canvas_active = ImGui::IsItemActive();
            const bool canvas_dragging = canvas_active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f);
            if (!canvas_active) {
                last_minimap_drag_coord_ = {};
            }

            dl->AddRectFilled(c0, c1, IM_COL32(22, 18, 14, 248), frame_r);
            const ImTextureID mm_tex = icons.minimapTexture();
            if (mm_tex != 0) {
                dl->AddImageRounded(mm_tex, c0, c1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, frame_r);
            } else {
                const ImU32 grid_col = IM_COL32(222, 203, 164, 24);
                const float step = std::max(16.0f * scale, canvas_w * 0.25f);
                for (float gx = c0.x + step; gx < c1.x - 1.0f; gx += step) {
                    dl->AddLine(ImVec2(gx, c0.y + 2.0f), ImVec2(gx, c1.y - 2.0f), grid_col, 1.0f);
                }
                for (float gy = c0.y + step; gy < c1.y - 1.0f; gy += step) {
                    dl->AddLine(ImVec2(c0.x + 2.0f, gy), ImVec2(c1.x - 2.0f, gy), grid_col, 1.0f);
                }
                const char* wait_lbl = uiText(en, "实时地形", "Live Map");
                const ImVec2 wsz = (cap_f != nullptr)
                    ? cap_f->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, wait_lbl)
                    : ImGui::CalcTextSize(wait_lbl);
                const ImVec2 wt_pos(c0.x + (canvas_w - wsz.x) * 0.5f, c0.y + (canvas_h - wsz.y) * 0.5f);
                const ImU32 wait_col = ImGui::ColorConvertFloat4ToU32(
                    ImVec4(palette.on_seal.x, palette.on_seal.y, palette.on_seal.z, 0.72f));
                if (cap_f != nullptr) {
                    dl->AddText(cap_f, cap_sz, wt_pos, wait_col, wait_lbl);
                } else {
                    dl->AddText(wt_pos, wait_col, wait_lbl);
                }
            }

            // 叠加当前视口高亮框（在深色地形底上使用亮金框以确保清晰辨识）
            if (map_w > 0 && map_h > 0 && snapshot.viewport.map_dim_x > 0 && snapshot.viewport.map_dim_y > 0) {
                const float vx0 = std::clamp(static_cast<float>(snapshot.viewport.window_x) / static_cast<float>(map_w), 0.0f, 1.0f);
                const float vy0 = std::clamp(static_cast<float>(snapshot.viewport.window_y) / static_cast<float>(map_h), 0.0f, 1.0f);
                const float vx1 = std::clamp(static_cast<float>(snapshot.viewport.window_x + snapshot.viewport.map_dim_x) / static_cast<float>(map_w), 0.0f, 1.0f);
                const float vy1 = std::clamp(static_cast<float>(snapshot.viewport.window_y + snapshot.viewport.map_dim_y) / static_cast<float>(map_h), 0.0f, 1.0f);
                ImVec2 vp0(c0.x + vx0 * canvas_w, c0.y + vy0 * canvas_h);
                ImVec2 vp1(c0.x + vx1 * canvas_w, c0.y + vy1 * canvas_h);
                const float min_box = 4.0f * scale;
                if (vp1.x - vp0.x < min_box) vp1.x = std::min(c1.x, vp0.x + min_box);
                if (vp1.y - vp0.y < min_box) vp1.y = std::min(c1.y, vp0.y + min_box);
                dl->AddRectFilled(vp0, vp1, IM_COL32(246, 212, 126, 48), 1.5f * scale);
                dl->AddRect(vp0, vp1, IM_COL32(246, 212, 126, 240), 1.5f * scale, 0, 1.5f);
            }
            dl->AddRect(c0, c1, canvas_hovered ? palette.col_accent_primary : palette.col_outline_strong, frame_r, 0, 1.5f);

            // 左键点击或拖拽小地图换算世界坐标并发射 FocusCoord
            if ((canvas_clicked || canvas_dragging) && map_w > 0 && map_h > 0) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const float u = std::clamp((mouse.x - c0.x) / std::max(1.0f, canvas_w), 0.0f, 0.9999f);
                const float v = std::clamp((mouse.y - c0.y) / std::max(1.0f, canvas_h), 0.0f, 0.9999f);
                const int32_t wx = std::clamp(static_cast<int32_t>(u * static_cast<float>(map_w)), 0, map_w - 1);
                const int32_t wy = std::clamp(static_cast<int32_t>(v * static_cast<float>(map_h)), 0, map_h - 1);
                const int32_t wz = (snapshot.minimap != nullptr && snapshot.minimap->z > -30000)
                    ? snapshot.minimap->z
                    : snapshot.viewport.window_z;
                const WorldCoord target{wx, wy, wz};
                if (canvas_clicked ||
                    target.x != last_minimap_drag_coord_.x ||
                    target.y != last_minimap_drag_coord_.y ||
                    target.z != last_minimap_drag_coord_.z) {
                    last_minimap_drag_coord_ = target;
                    emitFocusCoord(target, out_commands);
                }
            }
            if (canvas_hovered && map_w > 0 && map_h > 0) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const float u = std::clamp((mouse.x - c0.x) / std::max(1.0f, canvas_w), 0.0f, 0.9999f);
                const float v = std::clamp((mouse.y - c0.y) / std::max(1.0f, canvas_h), 0.0f, 0.9999f);
                const int32_t hx = std::clamp(static_cast<int32_t>(u * static_cast<float>(map_w)), 0, map_w - 1);
                const int32_t hy = std::clamp(static_cast<int32_t>(v * static_cast<float>(map_h)), 0, map_h - 1);
                const int32_t hz = (snapshot.minimap != nullptr && snapshot.minimap->z > -30000)
                    ? snapshot.minimap->z
                    : snapshot.viewport.window_z;
                ImGui::SetTooltip(uiText(en,
                                         "坐标 (%d, %d, Z:%d)\n左键点击或拖拽快速跳转视角",
                                         "Coords (%d, %d, Z:%d)\nLeft-click or drag to pan camera"),
                                  hx, hy, hz);
            }

            ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));

            // 下方一行 5 枚快捷图标按钮：Z+ / Z- / 缩小 / 放大 / 图层
            const float btn_gap = 3.0f * scale;
            const float btn_w = (inner_w - btn_gap * 4.0f) / 5.0f;
            const float btn_h = 26.0f * scale;

            if (iconActionButton("Z+", IconId::ZUp, "", false, 0, icons, fonts, palette, scale, ImVec2(btn_w, btn_h))) {
                emitStepZLevel(1, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "上升一层 (PageUp / Shift+, / E / Ctrl+上滚轮)",
                                               "Up one Z-level (PageUp / Shift+, / E / Ctrl+WheelUp)"));
            }

            ImGui::SameLine(0.0f, btn_gap);
            if (iconActionButton("Z-", IconId::ZDown, "", false, 0, icons, fonts, palette, scale, ImVec2(btn_w, btn_h))) {
                emitStepZLevel(-1, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "下降一层 (PageDown / Shift+. / C / Ctrl+下滚轮)",
                                               "Down one Z-level (PageDown / Shift+. / C / Ctrl+WheelDown)"));
            }

            ImGui::SameLine(0.0f, btn_gap);
            if (iconActionButton(uiText(en, "缩小", "ZoomOut"), IconId::ZoomOut, "", false, 0, icons, fonts, palette, scale, ImVec2(btn_w, btn_h))) {
                emitZoomViewport(-16, out_commands);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                emitZoomViewport(0, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "缩小地图视口 (- / 下滚 · 右键复位 1:1)",
                                               "Zoom out (- / WheelDown · Right-click reset 1:1)"));
            }

            ImGui::SameLine(0.0f, btn_gap);
            if (iconActionButton(uiText(en, "放大", "ZoomIn"), IconId::ZoomIn, "", false, 0, icons, fonts, palette, scale, ImVec2(btn_w, btn_h))) {
                emitZoomViewport(16, out_commands);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                emitZoomViewport(0, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en,
                                               "放大地图视口 (+ / 上滚 · 右键复位 1:1)",
                                               "Zoom in (+ / WheelUp · Right-click reset 1:1)"));
            }

            ImGui::SameLine(0.0f, btn_gap);
            const bool ov_open = m5_spatial_overlay_.isOpen();
            const bool ov_isolated = (snapshot.overlay != nullptr && snapshot.overlay->isolated_stockpile_count > 0);
            if (iconActionButton(uiText(en, "图层", "Layers"), IconId::Layers, "", ov_open || ov_isolated,
                                 ov_open ? palette.col_accent_primary : (ov_isolated ? palette.col_crisis : 0),
                                 icons, fonts, palette, scale, ImVec2(btn_w, btn_h))) {
                const bool next = !ov_open;
                setOverlayOpen(next);
                if (next) {
                    active_preview_ = PreviewModule::None;
                    closeAllMainPanels();
                }
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_overlay, en);
                ImGui::SetTooltip(uiText(en,
                                         "打开/关闭空间区域与物流供应链叠层 %s",
                                         "Toggle Spatial & Supply Overlay %s"),
                                  hk.c_str());
            }

            ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));

            // 底部极简 SFPS · GFPS 与点击复位缩放
            const int zoom_pct = (snapshot.viewport.viewport_zoom_factor > 0)
                ? static_cast<int>(std::round(static_cast<float>(snapshot.viewport.viewport_zoom_factor) * 100.0f / 128.0f))
                : 100;
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::TextColored(palette.text_tertiary, "SFPS %d · GFPS %d",
                               static_cast<int>(cal.fps), static_cast<int>(cal.gfps));
            char zoom_lbl[32];
            std::snprintf(zoom_lbl, sizeof(zoom_lbl), "%d%%###ResetZoom", zoom_pct);
            const float zw = ImGui::CalcTextSize("100%").x + 6.0f * scale;
            ImGui::SameLine();
            const float zx = c0.x + inner_w - zw;
            if (zx > ImGui::GetCursorScreenPos().x) {
                ImGui::SetCursorScreenPos(ImVec2(zx, ImGui::GetCursorScreenPos().y));
            }
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, palette.text_secondary);
            if (ImGui::SmallButton(zoom_lbl)) {
                emitZoomViewport(0, out_commands);
            }
            ImGui::PopStyleColor(3);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "点击复位默认缩放 1:1 (快捷键 0)", "Reset zoom to 1:1 (0)"));
            }
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
        } else {
            // 折叠态：紧凑单行悬浮胶囊（展开图标 + Z+ / Z %d / Z- + SFPS %d）
            const float btn_sz = 24.0f * scale;
            if (iconActionButton("###MinimapToggle", IconId::Minimap, "", false, palette.col_accent_primary,
                                 icons, fonts, palette, scale, ImVec2(btn_sz, btn_sz))) {
                config.minimap_visible = true;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "展开右上实时小地图", "Expand minimap"));
            }

            ImGui::SameLine(0.0f, 4.0f * scale);
            if (iconActionButton("Z+", IconId::ZUp, "", false, 0,
                                 icons, fonts, palette, scale, ImVec2(btn_sz, btn_sz))) {
                emitStepZLevel(1, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "上升一层 (PageUp / E)", "Up one Z-level (PageUp / E)"));
            }

            ImGui::SameLine(0.0f, 5.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.accent_primary, "Z %d", static_cast<int>(snapshot.viewport.window_z));

            ImGui::SameLine(0.0f, 5.0f * scale);
            if (iconActionButton("Z-", IconId::ZDown, "", false, 0,
                                 icons, fonts, palette, scale, ImVec2(btn_sz, btn_sz))) {
                emitStepZLevel(-1, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", uiText(en, "下降一层 (PageDown / C)", "Down one Z-level (PageDown / C)"));
            }

            ImGui::SameLine(0.0f, 6.0f * scale);
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_tertiary, "SFPS %d", static_cast<int>(cal.fps));
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->ChannelsSetCurrent(0);
        dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
        dl->PopClipRect();
        dl->ChannelsMerge();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void M1Hud::renderSelectedTileCapsule(const ImVec2& display_size,
                                      float bottom_reserve,
                                      float scale,
                                      const FortressSnapshot& snapshot,
                                      const I18nManager& i18n,
                                      const FontManager& fonts,
                                      const ThemePalette& palette,
                                      const IconAtlas& icons,
                                      const ModConfig& config,
                                      std::vector<UiCommand>& out_commands) {
    if (!snapshot.selected_map_coord.valid()) {
        return;
    }
    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
    const std::string tile_desc = formatTileSummaryLocalized(snapshot, i18n, eff_mode);
    char sel_buf[192];
    std::snprintf(sel_buf,
                  sizeof(sel_buf),
                  "(%d,%d,Z:%d) %s",
                  static_cast<int>(snapshot.selected_map_coord.x),
                  static_cast<int>(snapshot.selected_map_coord.y),
                  static_cast<int>(snapshot.selected_map_coord.z),
                  tile_desc.c_str());

    const float cap_y = std::max(0.0f, display_size.y - std::max(0.0f, bottom_reserve) - 6.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, cap_y), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f * scale, 4.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    if (ImGui::Begin("##ModernUiSelectedTileCapsule", nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground)) {
        recordCurrentWindowRect();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        if (iconActionButton(sel_buf, IconId::Minimap, sel_buf, false, palette.col_accent_primary,
                             icons, fonts, palette, scale, ImVec2(0.0f, 26.0f * scale))) {
            emitFocusCoord(snapshot.selected_map_coord, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::TextColored(palette.accent_primary,
                               uiText(en, "已点选地图格 (%d, %d, Z:%d)", "Selected Tile (%d, %d, Z:%d)"),
                               static_cast<int>(snapshot.selected_map_coord.x),
                               static_cast<int>(snapshot.selected_map_coord.y),
                               static_cast<int>(snapshot.selected_map_coord.z));
            if (!snapshot.selected_tile_summary.empty()) {
                ImGui::Text(uiText(en, "地形: %s", "Terrain: %s"), tile_desc.c_str());
                if (tile_desc != snapshot.selected_tile_summary) {
                    ImGui::TextColored(palette.text_secondary,
                                       uiText(en, "原文: %s", "Original: %s"),
                                       snapshot.selected_tile_summary.c_str());
                }
            }
            ImGui::TextDisabled("%s", uiText(en,
                                             "点击定位该坐标 · 右键地图空白处或按 Esc 清除点选",
                                             "Click to focus · Right-click map or press Esc to clear"));
            ImGui::EndTooltip();
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->ChannelsSetCurrent(0);
        dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, palette.radius_chip);
        dl->PopClipRect();
        dl->ChannelsMerge();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void M1Hud::renderBottomDock(const ImVec2& display_size,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             const ModConfig& config,
                             std::vector<UiCommand>& /*out_commands*/) {
    const bool en = i18n.isEnglishUi();
    const float eff_w = display_size.x / scale;
    const bool use_compact = config.compact_icon_dock || (eff_w < 1078.0f);
    const float tile_sz = (use_compact ? 40.0f : 50.0f) * scale;
    const float tile_gap = (use_compact ? 2.0f : 3.0f) * scale;
    const float island_pad_x = (use_compact ? 5.0f : 6.0f) * scale;
    const float island_pad_y = 4.0f * scale;
    const float island_gap = (use_compact ? 8.0f : 10.0f) * scale;

    const float island1_w = 6.0f * tile_sz + 5.0f * tile_gap + island_pad_x * 2.0f;
    const float island2_w = 12.0f * tile_sz + 11.0f * tile_gap + island_pad_x * 2.0f;
    const float island3_w = 1.0f * tile_sz + island_pad_x * 2.0f;
    const float total_w = island1_w + island_gap + island2_w + island_gap + island3_w;
    const float island_h = tile_sz + island_pad_y * 2.0f;

    const float max_win_w = std::max(120.0f, display_size.x - 16.0f * scale);
    const bool needs_hscroll = (total_w > max_win_w + 0.5f);
    const float win_w = needs_hscroll ? max_win_w : total_w;
    const float scroll_h = needs_hscroll ? ImGui::GetStyle().ScrollbarSize : 0.0f;
    const float win_h = island_h + scroll_h;
    const float bottom_gap = 10.0f * scale;
    const float win_x = std::max(8.0f * scale, (display_size.x - win_w) * 0.5f);
    const float win_y = std::max(0.0f, display_size.y - bottom_gap - win_h);

    ImGui::SetNextWindowPos(ImVec2(win_x, win_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    constexpr ImGuiWindowFlags kDockFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) |
        ImGuiWindowFlags_HorizontalScrollbar |
        ImGuiWindowFlags_NoBackground;

    if (ImGui::Begin("##ModernUiBottomDock", nullptr, kDockFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        const float scroll_x = ImGui::GetScrollX();

        auto recordIslandRect = [&](const ImVec2& p0, const ImVec2& p1) {
            const float cx0 = std::max(p0.x, win_pos.x);
            const float cx1 = std::min(p1.x, win_pos.x + win_sz.x);
            if (cx1 > cx0 && p1.y > p0.y) {
                interactive_rects_.push_back(HudRect{cx0, p0.y, cx1, p1.y});
            }
        };

        auto renderTile = [&](const char* widget_id,
                              IconId icon,
                              const char* short_label,
                              std::string_view corner_hk,
                              std::string_view tooltip_hk,
                              bool active,
                              bool has_alert,
                              ImU32 alert_col,
                              const char* tip_title,
                              auto&& on_click) {
            if (iconDockTile(widget_id,
                             icon,
                             short_label,
                             corner_hk,
                             active,
                             has_alert,
                             alert_col,
                             use_compact,
                             icons,
                             fonts,
                             palette,
                             scale)) {
                on_click();
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(tooltip_hk, en);
                ImGui::SetTooltip("%s %s", tip_title, hk.c_str());
            }
        };

        const float i1_x = win_pos.x - scroll_x;
        const float i2_x = i1_x + island1_w + island_gap;
        const float i3_x = i2_x + island2_w + island_gap;
        const ImVec2 i1_p0(i1_x, win_pos.y);
        const ImVec2 i1_p1(i1_x + island1_w, win_pos.y + island_h);
        const ImVec2 i2_p0(i2_x, win_pos.y);
        const ImVec2 i2_p1(i2_x + island2_w, win_pos.y + island_h);
        const ImVec2 i3_p0(i3_x, win_pos.y);
        const ImVec2 i3_p1(i3_x + island3_w, win_pos.y + island_h);

        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(0);
        if (!needs_hscroll) {
            dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        }
        drawFloatingIsland(dl, i1_p0, i1_p1, palette, scale);
        drawFloatingIsland(dl, i2_p0, i2_p1, palette, scale);
        drawFloatingIsland(dl, i3_p0, i3_p1, palette, scale);
        if (!needs_hscroll) {
            dl->PopClipRect();
        }

        // 仅注册 3 座浮岛本体区域，岛间缝隙穿透地图；存在横向滚动条时额外登记滚动条命中区
        recordIslandRect(i1_p0, i1_p1);
        recordIslandRect(i2_p0, i2_p1);
        recordIslandRect(i3_p0, i3_p1);
        if (needs_hscroll || ImGui::GetScrollMaxX() > 0.5f) {
            const float sb_y0 = std::max(
                win_pos.y,
                win_pos.y + win_sz.y - ImGui::GetStyle().ScrollbarSize - 2.0f * scale);
            interactive_rects_.push_back(HudRect{
                win_pos.x,
                sb_y0,
                win_pos.x + win_sz.x,
                win_pos.y + win_sz.y,
            });
        }

        dl->ChannelsSetCurrent(1);

        // ---- 岛 1：建造与空间（6 枚）----
        const bool m6_open = m6_construction_dock_.isDrawerOpen();
        const M6Tab m6_tab = m6_construction_dock_.activeTab();
        const bool m7_open = m7_zones_burrows_.isDrawerOpen();
        const M7Tab m7_tab = m7_zones_burrows_.activeTab();
        const M7BrushTool m7_tool = m7_zones_burrows_.activeTool();
        const bool burrow_emergency =
            (snapshot.zones_burrows != nullptr && snapshot.zones_burrows->active_emergency_burrow_count > 0);

        float tx = island_pad_x;
        const float ty = island_pad_y;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "挖掘 [B]", "Dig [B]"), IconId::Dig, uiText(en, "挖掘", "Dig"), "B", "B",
                   (m6_open && m6_tab == M6Tab::Designation) || m6_construction_dock_.hasActiveDesignationTool(),
                   false, 0,
                   uiText(en, "打开/关闭挖掘、阶梯、打磨与物品标记工具坞", "Toggle Digging, Stairs, Smoothing & Item Designations"),
                   [&]() { toggleM6Tab(M6Tab::Designation); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "建造 [V]", "Build [V]"), IconId::Build, uiText(en, "建造", "Build"), "V", "V",
                   (m6_open && m6_tab == M6Tab::Blueprint) || m6_construction_dock_.hasActiveBlueprintTool(),
                   false, 0,
                   uiText(en, "打开/关闭建筑蓝图目录与选材放置抽屉", "Toggle Construction Blueprints & Material Placement"),
                   [&]() { toggleM6Tab(M6Tab::Blueprint); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "机关 [M]", "Mech [M]"), IconId::Mechanism, uiText(en, "机关", "Mech"), "M", "M",
                   m6_open && m6_tab == M6Tab::Mechanisms,
                   false, 0,
                   uiText(en, "打开/关闭拉杆机关连线与矿车货运路线工作台", "Toggle Lever Linking & Minecart Hauling Routes"),
                   [&]() { toggleM6Tab(M6Tab::Mechanisms); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "储藏 [P]", "Pile [P]"), IconId::Stockpile, uiText(en, "储藏", "Pile"), "P", "P",
                   (m7_open && m7_tab == M7Tab::Stockpiles) ||
                       m7_tool == M7BrushTool::StockpileNew ||
                       m7_tool == M7BrushTool::StockpileExtend ||
                       m7_tool == M7BrushTool::StockpileErase,
                   false, 0,
                   uiText(en, "打开/关闭储藏区涂刷、类别配置与供应链链接抽屉", "Toggle Stockpile Painting, Categories & Supply Links"),
                   [&]() { toggleM7Tab(M7Tab::Stockpiles); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "区域 [Z]", "Zone [Z]"), IconId::Zone, uiText(en, "区域", "Zone"), "Z", "Z",
                   (m7_open && m7_tab == M7Tab::Zones) ||
                       m7_tool == M7BrushTool::CivzoneNew ||
                       m7_tool == M7BrushTool::CivzoneExtend ||
                       m7_tool == M7BrushTool::CivzoneErase,
                   false, 0,
                   uiText(en, "打开/关闭活动区域、场所挂载与医院/牧场/兵营抽屉", "Toggle Zones, Locations, Hospitals, Pastures & Barracks"),
                   [&]() { toggleM7Tab(M7Tab::Zones); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "防区 [U]", "Burrow [U]"), IconId::Burrow, uiText(en, "防区", "Burrow"), "U", "U",
                   (m7_open && m7_tab == M7Tab::Burrows) ||
                       m7_tool == M7BrushTool::BurrowPaint ||
                       m7_tool == M7BrushTool::BurrowErase,
                   burrow_emergency, palette.col_warning,
                   uiText(en, "打开/关闭防区涂刷与战时紧急避难限行抽屉", "Toggle Burrow Painting & Emergency Alerts"),
                   [&]() { toggleM7Tab(M7Tab::Burrows); });

        // ---- 岛 2：运营与政务（12 枚）----
        tx = island1_w + island_gap + island_pad_x;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "职责", "Labor"), IconId::Labor, uiText(en, "职责", "Labor"), "", config.hotkeys.toggle_labor,
                   m2_labor_matrix_.isOpen(), false, 0,
                   uiText(en, "打开/关闭矮人职责调度矩阵", "Toggle Labor Matrix"),
                   [&]() { setLaborMatrixOpen(!m2_labor_matrix_.isOpen()); });
        tx += tile_sz + tile_gap;

        const bool orders_blocked = (snapshot.orders != nullptr && snapshot.orders->blocked_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "工单", "Orders"), IconId::Orders, uiText(en, "工单", "Orders"), "", config.hotkeys.toggle_orders,
                   m3_work_orders_.isOpen(), orders_blocked, palette.col_crisis,
                   uiText(en, "打开/关闭工单与车间流水线看板", "Toggle Work Orders Board"),
                   [&]() { setWorkOrdersOpen(!m3_work_orders_.isOpen()); });
        tx += tile_sz + tile_gap;

        bool mil_missing = false;
        if (snapshot.military != nullptr) {
            for (const auto& sq : snapshot.military->squads) {
                if (sq.missing_slots > 0) {
                    mil_missing = true;
                    break;
                }
            }
        }
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "军团", "Squads"), IconId::Military, uiText(en, "军团", "Squads"), "", config.hotkeys.toggle_military,
                   m4_military_.isOpen(), mil_missing, palette.col_warning,
                   uiText(en, "打开/关闭军团排班与装备缺口矩阵", "Toggle Military Schedule & Equipment Gaps"),
                   [&]() { setMilitaryOpen(!m4_military_.isOpen()); });
        tx += tile_sz + tile_gap;

        const bool ov_isolated = (snapshot.overlay != nullptr && snapshot.overlay->isolated_stockpile_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "图层", "Layers"), IconId::Layers, uiText(en, "图层", "Layers"), "", config.hotkeys.toggle_overlay,
                   m5_spatial_overlay_.isOpen(), ov_isolated, palette.col_crisis,
                   uiText(en, "打开/关闭空间区域与物流供应链叠层", "Toggle Spatial & Supply Overlay"),
                   [&]() {
                       const bool next = !m5_spatial_overlay_.isOpen();
                       setOverlayOpen(next);
                       if (next) {
                           active_preview_ = PreviewModule::None;
                           closeAllMainPanels();
                       }
                   });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "库存", "Stocks"), IconId::Stocks, uiText(en, "库存", "Stocks"), "K", "K",
                   m8_inspector_stocks_.isStocksOpen(), false, 0,
                   uiText(en, "打开/关闭全局库存、厨房禁令与经济石材管理窗口", "Toggle Stocks, Kitchen & Economic Stone"),
                   [&]() { setStocksOpen(!m8_inspector_stocks_.isStocksOpen()); });
        tx += tile_sz + tile_gap;

        const bool m9_open = m9_civic_trade_.isOpen();
        const M9Tab m9_tab = m9_civic_trade_.activeTab();

        const bool nobles_alert =
            (snapshot.nobles != nullptr && snapshot.nobles->unsatisfied_demand_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "内政", "Nobles"), IconId::Nobles, uiText(en, "内政", "Nobles"), "N", "N",
                   m9_open && m9_tab == M9Tab::Nobles, nobles_alert, palette.col_warning,
                   uiText(en, "打开/关闭贵族内政、职位任免与账房精度工作台", "Toggle Nobles, Appointments & Bookkeeping"),
                   [&]() { toggleM9Tab(M9Tab::Nobles); });
        tx += tile_sz + tile_gap;

        const bool trade_alert =
            (snapshot.trade != nullptr && snapshot.trade->at_depot_caravan_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "贸易", "Trade"), IconId::Trade, uiText(en, "贸易", "Trade"), "T", "T",
                   m9_open && m9_tab == M9Tab::Trade, trade_alert, palette.col_accent_primary,
                   uiText(en, "打开/关闭贸易站备货搬运与商队以物易物工作台", "Toggle Trade Depot & Caravan Barter"),
                   [&]() { toggleM9Tab(M9Tab::Trade); });
        tx += tile_sz + tile_gap;

        const bool dip_alert =
            (snapshot.diplomacy != nullptr &&
             (snapshot.diplomacy->active_meeting || snapshot.diplomacy->pending_petition_count > 0));
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "外交", "Diplo"), IconId::Diplomacy, uiText(en, "外交", "Diplo"), "Y", "Y",
                   m9_open && m9_tab == M9Tab::Diplomacy, dip_alert, palette.col_warning,
                   uiText(en, "打开/关闭外交联络官会谈与访客请愿批复工作台", "Toggle Diplomacy & Visitor Petitions"),
                   [&]() { toggleM9Tab(M9Tab::Diplomacy); });
        tx += tile_sz + tile_gap;

        const bool mis_alert =
            (snapshot.missions != nullptr && snapshot.missions->active_mission_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "远征", "World"), IconId::Missions, uiText(en, "远征", "World"), "G", "G",
                   m9_open && m9_tab == M9Tab::Missions, mis_alert, palette.col_accent_primary,
                   uiText(en, "打开/关闭世界地图军团远征与流落神器寻回工作台", "Toggle World Missions & Artifact Recovery"),
                   [&]() { toggleM9Tab(M9Tab::Missions); });
        tx += tile_sz + tile_gap;

        const bool jus_alert =
            (snapshot.justice != nullptr && snapshot.justice->open_case_count > 0);
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "司法", "Justice"), IconId::Justice, uiText(en, "司法", "Justice"), "J", "J",
                   m9_open && m9_tab == M9Tab::Justice, jus_alert, palette.col_crisis,
                   uiText(en, "打开/关闭司法案件审讯、定罪与地牢监禁工作台", "Toggle Justice, Interrogations & Convictions"),
                   [&]() { toggleM9Tab(M9Tab::Justice); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "神器", "Relics"), IconId::Artifacts, uiText(en, "神器", "Relics"), "H", "H",
                   m9_open && m9_tab == M9Tab::Artifacts, false, 0,
                   uiText(en, "打开/关闭传世神器台账与展示台陈列工作台", "Toggle Artifacts Ledger & Display Pedestals"),
                   [&]() { toggleM9Tab(M9Tab::Artifacts); });
        tx += tile_sz + tile_gap;

        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "日志", "Logs"), IconId::Logs, uiText(en, "日志", "Logs"), "L", "L",
                   m9_open && m9_tab == M9Tab::Logs, false, 0,
                   uiText(en, "打开/关闭战报与历史事件编年日志工作台", "Toggle Combat Reports & Announcements Log"),
                   [&]() { toggleM9Tab(M9Tab::Logs); });

        // ---- 岛 3：系统（1 枚）----
        tx = island1_w + island_gap + island2_w + island_gap + island_pad_x;
        ImGui::SetCursorPos(ImVec2(tx, ty));
        renderTile(uiText(en, "系统 [Esc]", "Menu [Esc]"), IconId::SystemMenu, uiText(en, "系统", "Menu"), "Esc", "Esc",
                   system_menu_open_, false, 0,
                   uiText(en, "打开/关闭系统菜单（保存进度、返回标题、退出游戏、设置）", "Toggle System Menu (Save, Title, Quit, Settings)"),
                   [&]() { setSystemMenuOpen(!system_menu_open_); });

        // 确保横向滚动内容宽度精确等于 total_w
        ImGui::SetCursorPos(ImVec2(total_w, 0.0f));
        ImGui::Dummy(ImVec2(0.0f, island_h));

        dl->ChannelsMerge();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

void M1Hud::renderSystemMenu(const ImVec2& display_size,
                             float top_bar_h,
                             float bottom_reserve,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const IconAtlas& icons,
                             const ModConfig& config,
                             std::vector<UiCommand>& out_commands) {
    // 暖褐古籍暗色遮罩（仅绘制于背景层，不创建额外交互窗口）
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        display_size,
        IM_COL32(20, 12, 6, 148));

    const float menu_w = std::min(388.0f * scale, std::max(260.0f, display_size.x - 32.0f * scale));
    const float max_h = std::max(180.0f, display_size.y - top_bar_h - std::max(0.0f, bottom_reserve) - 24.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, display_size.y * 0.5f),
                            ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(menu_w, 0.0f), ImVec2(menu_w, max_h));

    constexpr ImGuiWindowFlags kSystemMenuFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoBackground;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 14.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    if (ImGui::Begin("##ModernUiSystemMenu", nullptr, kSystemMenuFlags)) {
        system_menu_rect_index_ = interactive_rects_.size();
        recordCurrentWindowRect();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);

        const bool en = i18n.isEnglishUi();
        const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
        const float content_w = ImGui::GetContentRegionAvail().x;

        // 标题行：图标 + 展示标题 + 关闭按钮
        {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float h_icon = 20.0f * scale;
            icons.drawIcon(dl, IconId::SystemMenu,
                           ImVec2(hp.x, hp.y + 2.0f * scale),
                           ImVec2(hp.x + h_icon, hp.y + 2.0f * scale + h_icon),
                           palette.col_accent_primary);
            ImGui::Dummy(ImVec2(h_icon, h_icon + 2.0f * scale));
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", uiText(en, "系统菜单", "System Menu"));
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }
            ImGui::SameLine();
            const float close_x = ImGui::GetWindowContentRegionMax().x - 24.0f * scale;
            if (close_x > ImGui::GetCursorPosX()) {
                ImGui::SetCursorPosX(close_x);
            }
            if (ImGui::SmallButton("×")) {
                setSystemMenuOpen(false);
            }
        }

        ImGui::Spacing();

        // MIUIX 状态卡片：纪年、季节、帧率与接管状态徽章
        {
            const ImVec2 card_p0 = ImGui::GetCursorScreenPos();
            const float card_pad = 10.0f * scale;
            const auto& cal = snapshot.calendar;
            const std::string season_text = svToStr(
                i18n.translateTerm(cal.season_key.empty() ? std::string_view("spring") : std::string_view(cal.season_key),
                                   eff_mode));
            const std::string_view skey = cal.season_key.empty()
                ? std::string_view("spring")
                : std::string_view(cal.season_key);

            ImGui::SetCursorScreenPos(ImVec2(card_p0.x + card_pad, card_p0.y + card_pad));
            ImGui::BeginGroup();
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const float s_icon = 16.0f * scale;
            icons.drawIcon(dl, seasonIconId(skey), sp, ImVec2(sp.x + s_icon, sp.y + s_icon), seasonIconColor(skey, palette));
            ImGui::Dummy(ImVec2(s_icon, s_icon));
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::TextColored(palette.text_primary,
                               uiText(en, "第 %d 年 · %s %d/%d", "Year %d · %s %d/%d"),
                               static_cast<int>(cal.year),
                               season_text.c_str(),
                               static_cast<int>(cal.month + 1),
                               static_cast<int>(cal.day));
            if (fonts.captionFont() != nullptr) {
                ImGui::PushFont(fonts.captionFont());
            }
            ImGui::TextColored(palette.text_secondary,
                               uiText(en, "模拟帧率: %d / %d FPS · 渲染 %d GFPS", "Sim: %d / %d FPS · Render %d GFPS"),
                               static_cast<int>(cal.fps),
                               static_cast<int>(snapshot.target_sim_fps > 0 ? snapshot.target_sim_fps : 100),
                               static_cast<int>(cal.gfps));
            if (fonts.captionFont() != nullptr) {
                ImGui::PopFont();
            }

            ImGui::Spacing();
            const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
            ImVec2 pill_sz{};
            if (snapshot.saving_in_progress) {
                drawStatusPill(dl, pill_pos, uiText(en, "保存进行中…", "Saving..."), palette.col_warning, palette, scale, &pill_sz);
            } else if (snapshot.ui_takeover_active) {
                drawStatusPill(dl, pill_pos, uiText(en, "编年史界面已激活", "Chronicle UI Active"), palette.col_healthy, palette, scale, &pill_sz);
            } else {
                drawStatusPill(dl, pill_pos, uiText(en, "原版透传兼容模式", "Vanilla Passthrough Mode"), palette.col_info, palette, scale, &pill_sz);
            }
            ImGui::Dummy(pill_sz);
            ImGui::EndGroup();

            const float card_y1 = ImGui::GetItemRectMax().y + card_pad;
            dl->AddRect(card_p0, ImVec2(card_p0.x + content_w, card_y1), palette.col_outline_subtle, palette.radius_card, 0, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(card_p0.x, card_y1 + 10.0f * scale));
            ImGui::Dummy(ImVec2(content_w, 0.0f));
        }

        const ImVec2 btn_sz(content_w, 36.0f * scale);

        // 1) 继续游戏 [Esc]
        const char* resume_lbl = uiText(en, "继续游戏 [Esc]", "Resume Game [Esc]");
        if (iconActionButton(resume_lbl, IconId::Play, resume_lbl, true, palette.col_healthy,
                             icons, fonts, palette, scale, btn_sz)) {
            setSystemMenuOpen(false);
        }

        ImGui::Spacing();

        // 保存进行中提示与防重复点击禁用
        if (snapshot.saving_in_progress) {
            ImGui::TextColored(palette.warning, "%s", uiText(en, "保存进行中…请等待当前存档写入完成", "Saving in progress... Please wait"));
        }
        ImGui::BeginDisabled(snapshot.saving_in_progress);

        // 2) 保存当前进度
        const char* save_cont_lbl = uiText(en, "保存当前进度", "Save & Continue");
        if (iconActionButton(save_cont_lbl, IconId::Orders, save_cont_lbl, false, 0,
                             icons, fonts, palette, scale, btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndContinue, out_commands);
        }
        ImGui::Spacing();

        // 3) 保存并返回标题
        const char* save_title_lbl = uiText(en, "保存并返回标题", "Save & Return to Title");
        if (iconActionButton(save_title_lbl, IconId::Minimap, save_title_lbl, false, 0,
                             icons, fonts, palette, scale, btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndReturnToTitle, out_commands);
        }
        ImGui::Spacing();

        // 4) 保存并退出游戏
        const char* save_quit_lbl = uiText(en, "保存并退出游戏", "Save & Quit Game");
        if (iconActionButton(save_quit_lbl, IconId::AlertCrisis, save_quit_lbl, true, palette.col_crisis,
                             icons, fonts, palette, scale, btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndQuitGame, out_commands);
        }

        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // 5) 界面、缩放与热键设置
        const char* ui_settings_lbl = uiText(en, "界面、缩放与热键设置", "UI, Scale & Hotkey Settings");
        if (iconActionButton(ui_settings_lbl, IconId::Settings, ui_settings_lbl, false, 0,
                             icons, fonts, palette, scale, btn_sz)) {
            setSystemMenuOpen(false);
            setSettingsOpen(true);
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->ChannelsSetCurrent(0);
        dl->PushClipRect(ImVec2(0.0f, 0.0f), display_size, false);
        drawFloatingIsland(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale);
        dl->PopClipRect();
        dl->ChannelsMerge();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace modern_ui
