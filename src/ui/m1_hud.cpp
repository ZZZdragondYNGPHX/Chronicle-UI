#include "m1_hud.h"

#include "bridge/viewport_projector.h"

#include <algorithm>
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

constexpr float kWideSingleRowMinEffW = 1260.0f;
constexpr float kCompactSingleRowMinEffW = 920.0f;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

const char* hotkeyActionLabel(HotkeyAction action) noexcept {
    switch (action) {
        case HotkeyAction::ToggleHud:      return "显示现代界面";
        case HotkeyAction::ToggleGlossary: return "切换词表/原文";
        case HotkeyAction::ToggleLabor:    return "矮人职责矩阵";
        case HotkeyAction::ToggleOrders:   return "工单流水线看板";
        case HotkeyAction::ToggleMilitary: return "军团排班面板";
        case HotkeyAction::ToggleOverlay:  return "空间物流叠层";
    }
    return "显示现代界面";
}

std::string formatWakeCapsuleLabel(std::string_view chord) {
    if (chord.empty()) {
        return "现代界面";
    }
    std::string out = "现代界面 [";
    out.append(chord.data(), chord.size());
    out.push_back(']');
    return out;
}

std::string formatTooltipHotkeyTag(std::string_view chord) {
    if (chord.empty()) {
        return "[未绑定]";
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

std::string translateHotkeyErrorToChinese(std::string_view err) {
    if (err.find("DFCN") != std::string_view::npos) {
        return "已拒绝：Shift+F1/F5/F6/F8 为 DFCN 汉化保留热键";
    }
    if (err.find("Super/Win") != std::string_view::npos) {
        return "已拒绝：不支持 Win/Super 修饰键";
    }
    if (err.find("Ctrl or Alt") != std::string_view::npos) {
        return "已拒绝：字母与数字热键必须配合 Ctrl 或 Alt 修饰键";
    }
    if (err.find("Escape") != std::string_view::npos) {
        return "已拒绝：Esc 保留用于关闭面板与取消录制";
    }
    if (err.find("Duplicate hotkey") != std::string_view::npos) {
        return "已拒绝：该热键已被其他动作占用";
    }
    return "已拒绝：仅支持 F1-F12 或 Ctrl/Alt + 字母/数字组合键";
}

const char* stressTierLabel(uint8_t tier) noexcept {
    switch (tier) {
        case 0: return "愉悦振奋";
        case 1: return "情绪平稳";
        case 2: return "高压紧绷";
        case 3: return "濒临崩溃";
        default: return "情绪平稳";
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

const char* severityLabel(AlertSeverity sev) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return "危机";
        case AlertSeverity::Warning: return "警告";
        case AlertSeverity::Info:    return "通知";
    }
    return "通知";
}

ImVec4 severityColorVec(AlertSeverity sev, const ThemePalette& palette) noexcept {
    switch (sev) {
        case AlertSeverity::Crisis:  return palette.crisis;
        case AlertSeverity::Warning: return palette.warning;
        case AlertSeverity::Info:    return palette.info;
    }
    return palette.info;
}

void drawTopBarDivider(const ThemePalette& palette, float scale, float gap = 7.0f) {
    ImGui::SameLine(0.0f, gap * scale);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(p.x, p.y + 3.0f * scale),
        ImVec2(p.x, p.y + h - 3.0f * scale),
        palette.col_border_shadow,
        1.0f);
    ImGui::Dummy(ImVec2(1.0f, h));
    ImGui::SameLine(0.0f, gap * scale);
}

void renderMetricChip(const char* label,
                      int32_t value,
                      const ImVec4& value_col,
                      const ThemePalette& palette,
                      float scale,
                      bool pulse_alert = false,
                      bool compact = false) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s %d", label, static_cast<int>(value));

    const ImVec2 text_sz = ImGui::CalcTextSize(buf);
    const ImVec2 pad = compact ? ImVec2(4.5f * scale, 2.0f * scale) : ImVec2(6.0f * scale, 2.5f * scale);
    const ImVec2 sz(text_sz.x + pad.x * 2.0f, text_sz.y + pad.y * 2.0f);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bg = palette.bg_panel;
    ImVec4 border = palette.border_shadow;
    ImVec4 txt = value_col;

    if (pulse_alert) {
        const float wave = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.5f);
        bg = ImVec4(
            palette.crisis.x * (0.28f + 0.25f * wave) + palette.bg_obsidian.x * 0.55f,
            palette.crisis.y * (0.20f + 0.12f * wave) + palette.bg_obsidian.y * 0.55f,
            palette.crisis.z * 0.18f + palette.bg_obsidian.z * 0.55f,
            0.96f);
        border = ImVec4(
            palette.warning.x * (1.0f - wave) + palette.crisis.x * wave,
            palette.warning.y * (1.0f - wave) + palette.crisis.y * wave,
            palette.warning.z * (1.0f - wave) + palette.crisis.z * wave,
            0.95f);
        txt = ImVec4(1.0f, 0.88f - 0.35f * wave, 0.72f - 0.35f * wave, 1.0f);
    }

    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), 3.0f * scale);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(border), 3.0f * scale, 0, 1.0f);

    // 区分标签次要色与数值高亮色
    const ImVec2 label_sz = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(p0.x + pad.x, p0.y + pad.y),
                pulse_alert ? ImGui::ColorConvertFloat4ToU32(txt) : palette.col_text_secondary,
                label);

    char num_buf[32];
    std::snprintf(num_buf, sizeof(num_buf), " %d", static_cast<int>(value));
    dl->AddText(ImVec2(p0.x + pad.x + label_sz.x, p0.y + pad.y),
                ImGui::ColorConvertFloat4ToU32(txt),
                num_buf);

    ImGui::Dummy(sz);
}

} // namespace

float M1Hud::topBarHeight(const ImVec2& display_size, float scale) noexcept {
    const float clamped = FontManager::clampScale(scale);
    const float eff_w = display_size.x / clamped;
    return (eff_w < kCompactSingleRowMinEffW) ? (68.0f * clamped) : (38.0f * clamped);
}

float M1Hud::bottomDockHeight(float scale, bool ui_takeover_active, bool hud_visible) noexcept {
    const float clamped = FontManager::clampScale(scale);
    if (ui_takeover_active) {
        return hud_visible ? (42.0f * clamped) : 0.0f;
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

bool M1Hud::applyCapturedHotkeyChord(std::string_view raw_chord, ModConfig& config) {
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
        hotkey_feedback_msg_ = translateHotkeyErrorToChinese(err);
        return false;
    }

    for (HotkeyAction other : kAllHotkeyActions) {
        if (other == capturing_action_) {
            continue;
        }
        if (config.hotkeys.get(other) == canonical) {
            hotkey_feedback_msg_ = "已拒绝：" + canonical + " 已被「" +
                                   hotkeyActionLabel(other) + "」占用，请先解绑或换用其他按键";
            return false;
        }
    }

    HotkeyBindings candidate = config.hotkeys;
    candidate.mutableGet(capturing_action_) = canonical;
    if (!normalizeAndValidateHotkeys(candidate, err)) {
        hotkey_feedback_msg_ = translateHotkeyErrorToChinese(err);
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
                                               std::string_view toggle_hud_chord) {
    clearInteractiveRects();
    if (display_size.x <= 0.0f || display_size.y <= 0.0f) {
        return;
    }

    const float clamped = FontManager::clampScale(scale);
    const float pad = 10.0f * clamped;
    const std::string wake_lbl = formatWakeCapsuleLabel(toggle_hud_chord);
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
                              const LocalizationStatus& loc_status,
                              std::vector<UiCommand>& out_commands) {
    HudUpdateResult res{};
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
    const float bottom_reserve = bottomDockHeight(scale, snapshot.ui_takeover_active, config.hud_visible);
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
            renderWakeCapsule(display_size, scale, palette, config, res, out_commands);
        } else if (snapshot.saving_in_progress) {
            renderSavingBanner(display_size, 0.0f, scale, palette);
        }
        return res;
    }

    if (config.hud_visible) {
        if (!snapshot.world_loaded) {
            active_preview_ = PreviewModule::None;
            renderMainMenuBadge(display_size, scale, palette, loc_status, config, res, out_commands);
        } else if (show_full_fortress_hud) {
            if (snapshot.ui_takeover_active) {
                renderMapCursorCanvas(display_size, scale, snapshot, palette);
                m6_construction_dock_.renderPreviewCanvas(display_size, scale, snapshot, hovered_map_tile_, palette);
                m7_zones_burrows_.renderPreviewCanvas(display_size, scale, snapshot, hovered_map_tile_, palette);
            }
            renderFortressTopBar(display_size, scale, snapshot, i18n, palette, config, res, out_commands);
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
                renderDockPreviewPopover(display_size, scale, fonts, palette);
            }
            if (!snapshot.alerts.empty() &&
                !hasActiveMainPanel() &&
                !hasActiveM8Inspector() &&
                !settings_open_ &&
                !system_menu_open_) {
                renderAlertStack(display_size, bottom_reserve, scale, snapshot, i18n, palette, config.glossary_mode, out_commands);
            }
            if (snapshot.selected_unit.present || snapshot.selected_building.present) {
                renderSelectedEntityCard(display_size, bottom_reserve, scale, snapshot, i18n, fonts, palette, config.glossary_mode, out_commands);
            }
            if (snapshot.ui_takeover_active) {
                renderBottomDock(display_size, scale, snapshot, i18n, palette, config, out_commands);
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
                                                               &mp_sz) &&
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
                                                   &inspect_bld_id) &&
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
                                                             &u_sz) &&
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
                                                                 &open_zone_drawer_id) &&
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
                                        &jump_to_orders)) {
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
                                            &m2_sz) &&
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
                                           &m3_sz) &&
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
                                                             &sk_sz) &&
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
                                           &inspect_unit_id) &&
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
                renderSavingBanner(display_size, bar_h, scale, palette);
            }
        } else {
            // 原版子菜单下仅显示右上角避让胶囊，不绘制警报栈与左下速查卡
            active_preview_ = PreviewModule::None;
            renderSubmenuAvoidanceCapsule(display_size, scale, snapshot, palette, out_commands);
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
        const std::string wake_lbl = formatWakeCapsuleLabel(config.hotkeys.toggle_hud);
        if (ImGui::SmallButton(wake_lbl.c_str())) {
            config.hud_visible = true;
            res.config_changed = true;
            emitSaveConfig(config, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            if (!config.hotkeys.toggle_hud.empty()) {
                ImGui::SetTooltip("点击或按 %s 恢复现代矢量界面", config.hotkeys.toggle_hud.c_str());
            } else {
                ImGui::SetTooltip("点击恢复现代矢量界面 (热键未绑定)");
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
                                const LocalizationStatus& loc_status,
                                ModConfig& config,
                                HudUpdateResult& res,
                                std::vector<UiCommand>& out_commands) {
    const float pad = 12.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x - pad, pad), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(11.0f * scale, 7.0f * scale));

    if (ImGui::Begin("##ModernUiMainMenuBadge", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        ImGui::TextColored(palette.border_gold, "矮人要塞 · 现代界面重制 v0.1");
        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::TextDisabled("|");
        ImGui::SameLine(0.0f, 8.0f * scale);

        if (loc_status.dfcn_detected) {
            ImGui::TextColored(palette.healthy,
                               "DFCN词库: 已挂载(%zu条)",
                               loc_status.dfcn_entries);
        } else {
            ImGui::TextColored(palette.warning,
                               "DFCN词库: 未检测到(内置%zu条)",
                               loc_status.builtin_entries);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::TextDisabled("|");
        ImGui::SameLine(0.0f, 8.0f * scale);

        const std::string mode_btn = formatPrefixHotkeyLabel(
            config.hotkeys.toggle_glossary,
            (config.glossary_mode == GlossaryMode::GlossaryLookup) ? "词表模式" : "原文模式");
        if (ImGui::SmallButton(mode_btn.c_str())) {
            config.glossary_mode = (config.glossary_mode == GlossaryMode::GlossaryLookup)
                ? GlossaryMode::Original
                : GlossaryMode::GlossaryLookup;
            res.config_changed = true;
            emitSaveConfig(config, out_commands);
        }

        ImGui::SameLine(0.0f, 6.0f * scale);
        const std::string settings_btn = formatPrefixHotkeyLabel(config.hotkeys.toggle_hud, "设置");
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
                                 const ThemePalette& palette,
                                 ModConfig& config,
                                 HudUpdateResult& res,
                                 std::vector<UiCommand>& out_commands) {
    const float eff_w = display_size.x / scale;
    const bool double_row = (eff_w < kCompactSingleRowMinEffW);
    const bool compact_single = (!double_row && eff_w < kWideSingleRowMinEffW);
    const float bar_h = topBarHeight(display_size, scale);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(display_size.x, bar_h), ImGuiCond_Always);

    const ImVec2 win_pad = double_row
        ? ImVec2(6.0f * scale, 4.0f * scale)
        : (compact_single ? ImVec2(8.0f * scale, 5.0f * scale) : ImVec2(10.0f * scale, 6.0f * scale));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, win_pad);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    if (ImGui::Begin("##ModernUiTopBar", nullptr, kHudBaseFlags | ImGuiWindowFlags_HorizontalScrollbar)) {
        recordCurrentWindowRect();
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();

        const auto& surv = snapshot.survival;
        const auto& cal = snapshot.calendar;

        const bool drink_zero = (surv.drinks <= 0);
        const bool food_zero = (surv.food <= 0);
        const ImVec4 drink_col = drink_zero
            ? palette.crisis
            : (surv.drinks < std::max(10, surv.citizens) ? palette.warning : palette.healthy);
        const ImVec4 food_col = food_zero
            ? palette.crisis
            : (surv.food < std::max(10, surv.citizens) ? palette.warning : palette.healthy);
        const ImVec4 bed_col = (surv.free_beds <= 0) ? palette.warning : palette.text_primary;
        const ImVec4 wound_col = (surv.wounded_citizens > 0) ? palette.crisis : palette.text_secondary;

        const std::string season_text = svToStr(
            i18n.translateTerm(cal.season_key.empty() ? std::string_view("spring") : std::string_view(cal.season_key),
                               config.glossary_mode));

        auto showPopulationTooltip = [&]() {
            ImGui::BeginTooltip();
            ImGui::TextColored(palette.border_gold, "要塞人口概览");
            ImGui::Separator();
            ImGui::Text("成年市民: %d", surv.citizens);
            ImGui::Text("儿童数量: %d", surv.children);
            ImGui::Text("外来访客: %d", surv.visitors);
            ImGui::Text("牲畜宠物: %d", surv.pets_livestock);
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
            ImGui::TextColored(palette.border_gold, "市民情绪分布 (共 %d 人)", total);
            ImGui::Separator();
            ImGui::TextColored(palette.crisis,  "崩溃高危: %d (%.1f%%)", st.crisis_count, pct(st.crisis_count));
            ImGui::TextColored(palette.warning, "高压紧绷: %d (%.1f%%)", st.high_count, pct(st.high_count));
            ImGui::TextColored(palette.text_secondary, "平稳正常: %d (%.1f%%)", st.neutral_count, pct(st.neutral_count));
            ImGui::TextColored(palette.healthy, "愉悦振奋: %d (%.1f%%)", st.happy_count, pct(st.happy_count));
            ImGui::EndTooltip();
        };

        auto showSurvivalTooltip = [&](bool include_population) {
            ImGui::BeginTooltip();
            if (include_population) {
                ImGui::TextColored(palette.border_gold, "要塞人口与生存物资");
                ImGui::Separator();
                ImGui::Text("成年市民: %d | 儿童: %d | 访客: %d | 牲畜: %d",
                            surv.citizens, surv.children, surv.visitors, surv.pets_livestock);
                ImGui::Separator();
            } else {
                ImGui::TextColored(palette.border_gold, "核心生存物资");
                ImGui::Separator();
            }
            ImGui::Text("酒水储备: %d%s", surv.drinks, drink_zero ? " [告急]" : "");
            ImGui::Text("食物储备: %d%s", surv.food, food_zero ? " [告急]" : "");
            ImGui::Text("原木库存: %d", surv.logs);
            ImGui::Text("燃料焦炭: %d", surv.fuel_coal);
            ImGui::Text("空闲床铺: %d", surv.free_beds);
            ImGui::Text("受伤市民: %d", surv.wounded_citizens);
            ImGui::EndTooltip();
        };

        auto renderLaborButton = [&]() {
            const bool active = m2_labor_matrix_.isOpen();
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            }
            if (ImGui::Button("职责")) {
                setLaborMatrixOpen(!active);
            }
            if (active) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_labor);
                ImGui::SetTooltip("打开/关闭矮人职责调度矩阵 (支持劳动组与82项精细工种) %s", hk.c_str());
            }
        };

        auto renderOrdersButton = [&]() {
            const bool active = m3_work_orders_.isOpen();
            const bool has_blocked = (snapshot.orders != nullptr && snapshot.orders->blocked_count > 0);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            } else if (has_blocked) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
            }
            if (ImGui::Button("工单")) {
                setWorkOrdersOpen(!active);
            }
            if (active || has_blocked) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_orders);
                if (snapshot.orders != nullptr) {
                    const auto& o = *snapshot.orders;
                    ImGui::SetTooltip("打开/关闭工单与车间流水线看板 %s\n总工单 %d · 执行 %d · 排队 %d · 受阻 %d · 等待 %d",
                                      hk.c_str(), o.total_orders, o.executing_count, o.queued_count, o.blocked_count, o.waiting_count);
                } else {
                    ImGui::SetTooltip("打开/关闭工单与车间流水线看板 %s", hk.c_str());
                }
            }
        };

        auto renderMilitaryButton = [&]() {
            const bool active = m4_military_.isOpen();
            bool has_missing = false;
            int32_t total_missing = 0;
            if (snapshot.military != nullptr) {
                for (const auto& sq : snapshot.military->squads) {
                    total_missing += sq.missing_slots;
                }
                has_missing = (total_missing > 0);
            }
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            } else if (has_missing) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.warning);
            }
            if (ImGui::Button("军团")) {
                setMilitaryOpen(!active);
            }
            if (active || has_missing) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_military);
                if (snapshot.military != nullptr) {
                    ImGui::SetTooltip("打开/关闭军团排班与装备缺口矩阵 %s\n本要塞军团 %zu 支 · 装备缺口 %d 项",
                                      hk.c_str(), snapshot.military->squads.size(), total_missing);
                } else {
                    ImGui::SetTooltip("打开/关闭军团排班与装备缺口矩阵 %s", hk.c_str());
                }
            }
        };

        auto renderLayersButton = [&]() {
            const bool active = m5_spatial_overlay_.isOpen();
            const bool has_isolated =
                (snapshot.overlay != nullptr && snapshot.overlay->isolated_stockpile_count > 0);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            } else if (has_isolated) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
            }
            if (ImGui::Button("图层")) {
                const bool next = !active;
                setOverlayOpen(next);
                if (next) {
                    active_preview_ = PreviewModule::None;
                    closeAllMainPanels();
                }
            }
            if (active || has_isolated) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(config.hotkeys.toggle_overlay);
                if (snapshot.overlay != nullptr) {
                    const auto& ov = *snapshot.overlay;
                    ImGui::SetTooltip(
                        "打开/关闭空间区域与物流供应链叠层 %s\n储藏区 %zu · 活动区 %zu (医院 %d) · 物流连线 %zu · 断链告警 %d",
                        hk.c_str(),
                        ov.stockpiles.size(),
                        ov.zones.size(),
                        ov.hospital_zone_count,
                        ov.links.size(),
                        ov.isolated_stockpile_count);
                } else {
                    ImGui::SetTooltip("打开/关闭空间区域与物流供应链叠层 %s", hk.c_str());
                }
            }
        };

        auto renderStocksButton = [&]() {
            const bool active = m8_inspector_stocks_.isStocksOpen();
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            }
            if (ImGui::Button("库存")) {
                setStocksOpen(!active);
            }
            if (active) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("打开/关闭全局库存、厨房禁令与经济石材管理窗口 [K]");
            }
        };

        auto renderCivicButton = [&]() {
            if (snapshot.ui_takeover_active) {
                return;
            }
            const bool active = m9_civic_trade_.isOpen();
            const bool has_crisis = (snapshot.justice != nullptr && snapshot.justice->open_case_count > 0);
            const bool has_warn =
                (snapshot.nobles != nullptr && snapshot.nobles->unsatisfied_demand_count > 0) ||
                (snapshot.diplomacy != nullptr && (snapshot.diplomacy->active_meeting || snapshot.diplomacy->pending_petition_count > 0));
            const bool has_gold = (snapshot.trade != nullptr && snapshot.trade->at_depot_caravan_count > 0);
            const bool alert = !active && (has_crisis || has_warn || has_gold);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            } else if (alert) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, has_crisis ? palette.crisis : (has_warn ? palette.warning : palette.border_gold));
            }
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::Button("政务")) {
                if (active) {
                    closeM9();
                } else {
                    openM9Tab(m9_civic_trade_.activeTab());
                }
            }
            if (active || alert) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("打开/关闭贵族内政、贸易商队、外交请愿、远征、司法、神器与战报总账 [N/T/Y/G/J/H/L]");
            }
        };

        auto renderGlossaryBtn = [&](bool short_label) {
            const std::string_view base = (config.glossary_mode == GlossaryMode::GlossaryLookup)
                ? (short_label ? std::string_view("译") : std::string_view("词表"))
                : (short_label ? std::string_view("原") : std::string_view("原文"));
            const std::string lbl = formatSuffixHotkeyLabel(base, config.hotkeys.toggle_glossary, false);
            if (ImGui::Button(lbl.c_str())) {
                config.glossary_mode = (config.glossary_mode == GlossaryMode::GlossaryLookup)
                    ? GlossaryMode::Original
                    : GlossaryMode::GlossaryLookup;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_glossary.empty()) {
                    ImGui::SetTooltip("切换术语词表中文译名与英文原文 (快捷键 %s)",
                                      config.hotkeys.toggle_glossary.c_str());
                } else {
                    ImGui::SetTooltip("切换术语词表中文译名与英文原文 (未绑定热键)");
                }
            }
        };

        auto renderSettingsBtn = [&](bool short_label) {
            const bool was_open = settings_open_;
            if (was_open) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
            }
            const std::string lbl = formatSuffixHotkeyLabel(
                short_label ? std::string_view("设") : std::string_view("设置"),
                config.hotkeys.toggle_hud,
                false);
            if (ImGui::Button(lbl.c_str())) {
                setSettingsOpen(!settings_open_);
            }
            if (was_open) {
                ImGui::PopStyleColor();
            }
            if (ImGui::IsItemHovered()) {
                if (!config.hotkeys.toggle_hud.empty()) {
                    ImGui::SetTooltip("展开/收起设置与性能遥测抽屉 (按 %s 切换整套 HUD 显隐)",
                                      config.hotkeys.toggle_hud.c_str());
                } else {
                    ImGui::SetTooltip("展开/收起设置与性能遥测抽屉 (HUD 显隐热键未绑定)");
                }
            }
        };

        auto renderPauseBtn = [&](const char* label, float width) {
            const ImVec4 pause_accent = cal.paused ? palette.warning : palette.healthy;
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(pause_accent.x * 0.34f + palette.bg_obsidian.x * 0.66f,
                                         pause_accent.y * 0.34f + palette.bg_obsidian.y * 0.66f,
                                         pause_accent.z * 0.34f + palette.bg_obsidian.z * 0.66f,
                                         1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                  ImVec4(pause_accent.x * 0.48f + palette.bg_obsidian.x * 0.52f,
                                         pause_accent.y * 0.48f + palette.bg_obsidian.y * 0.52f,
                                         pause_accent.z * 0.48f + palette.bg_obsidian.z * 0.52f,
                                         1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, pause_accent);
            if (ImGui::Button(label, ImVec2(width, 0.0f))) {
                emitTogglePause(out_commands);
            }
            ImGui::PopStyleColor(3);
        };

        if (double_row) {
            // 3) 高倍率双行石刻顶栏模式 (eff_w < 920)
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.5f * scale, 2.5f * scale));
            const float frame_h = ImGui::GetFrameHeight();

            // 第一行：态势与时间
            ImGui::SetCursorPosY(4.0f * scale);
            ImGui::BeginGroup();
            renderMetricChip("民", surv.citizens, palette.text_primary, palette, scale, false, true);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showSurvivalTooltip(true);
            }

            drawTopBarDivider(palette, scale, 4.0f);

            ImGui::BeginGroup();
            const float stress_w = 40.0f * scale;
            const float stress_h = 13.0f * scale;
            const ImVec2 bar_pos = ImGui::GetCursorScreenPos();
            const float bar_y_off = (frame_h - stress_h) * 0.5f;
            drawSegmentedStressBar(ImGui::GetWindowDrawList(),
                                   ImVec2(bar_pos.x, bar_pos.y + bar_y_off),
                                   ImVec2(bar_pos.x + stress_w, bar_pos.y + bar_y_off + stress_h),
                                   snapshot.stress,
                                   palette,
                                   scale);
            ImGui::Dummy(ImVec2(stress_w, frame_h));
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showStressTooltip();
            }

            drawTopBarDivider(palette, scale, 4.0f);

            ImGui::BeginGroup();
            renderMetricChip("酒", surv.drinks, drink_col, palette, scale, drink_zero, true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMetricChip("粮", surv.food, food_col, palette, scale, food_zero, true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMetricChip("伤", surv.wounded_citizens, wound_col, palette, scale, surv.wounded_citizens > 0, true);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showSurvivalTooltip(true);
            }

            char compact_date[64];
            std::snprintf(compact_date, sizeof(compact_date), "%sY%d",
                          season_text.c_str(), static_cast<int>(cal.year));
            const char* pause_lbl = cal.paused ? "暂停" : "运行";
            const float pause_w = ImGui::CalcTextSize(pause_lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
            const float row1_right_w = ImGui::CalcTextSize(compact_date).x + 6.0f * scale + pause_w;

            ImGui::SameLine();
            const float row1_min_x = ImGui::GetCursorPosX() + 6.0f * scale;
            const float row1_desired_x = display_size.x - row1_right_w - win_pad.x;
            ImGui::SetCursorPosX(std::max(row1_min_x, row1_desired_x));

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_primary, "%s", compact_date);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s 第 %d 年 %d/%d | 季节进度: %.0f%% | FPS: %d | GFPS: %d",
                                  season_text.c_str(),
                                  static_cast<int>(cal.year),
                                  static_cast<int>(cal.month + 1),
                                  static_cast<int>(cal.day),
                                  std::clamp(cal.season_progress, 0.0f, 1.0f) * 100.0f,
                                  cal.fps,
                                  cal.gfps);
            }

            ImGui::SameLine(0.0f, 6.0f * scale);
            renderPauseBtn(pause_lbl, pause_w);

            // 行间石刻分隔细线
            const float sep_y = win_pos.y + 33.5f * scale;
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(win_pos.x + 6.0f * scale, sep_y),
                ImVec2(win_pos.x + win_sz.x - 6.0f * scale, sep_y),
                palette.col_border_shadow,
                1.0f);

            // 第二行：功能坞与控制
            ImGui::SetCursorPos(ImVec2(win_pad.x, 37.5f * scale));
            renderLaborButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderOrdersButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMilitaryButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderLayersButton();
            ImGui::SameLine(0.0f, 5.0f * scale);
            renderGlossaryBtn(false);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderSettingsBtn(false);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderStocksButton();
            renderCivicButton();

            char fps_buf[32];
            std::snprintf(fps_buf, sizeof(fps_buf), "%d FPS", static_cast<int>(cal.fps));
            const float fps_w = ImGui::CalcTextSize(fps_buf).x;

            ImGui::SameLine();
            const float row2_min_x = ImGui::GetCursorPosX() + 6.0f * scale;
            const float row2_desired_x = display_size.x - fps_w - win_pad.x;
            ImGui::SetCursorPosX(std::max(row2_min_x, row2_desired_x));
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", fps_buf);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("模拟帧率 FPS: %d | 渲染帧率 GFPS: %d", cal.fps, cal.gfps);
            }

            ImGui::PopStyleVar();
        } else if (compact_single) {
            // 2) 标准紧凑单行模式 (920 <= eff_w < 1260)
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f * scale, 3.0f * scale));
            const float frame_h = ImGui::GetFrameHeight();
            const float top_y = std::max(2.0f * scale, (bar_h - frame_h) * 0.5f - 1.0f);
            ImGui::SetCursorPosY(top_y);

            ImGui::BeginGroup();
            renderMetricChip("民", surv.citizens, palette.text_primary, palette, scale, false, true);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showPopulationTooltip();
            }

            drawTopBarDivider(palette, scale, 5.0f);

            ImGui::BeginGroup();
            const float stress_w = 52.0f * scale;
            const float stress_h = 14.0f * scale;
            const ImVec2 bar_pos = ImGui::GetCursorScreenPos();
            const float bar_y_off = (frame_h - stress_h) * 0.5f;
            drawSegmentedStressBar(ImGui::GetWindowDrawList(),
                                   ImVec2(bar_pos.x, bar_pos.y + bar_y_off),
                                   ImVec2(bar_pos.x + stress_w, bar_pos.y + bar_y_off + stress_h),
                                   snapshot.stress,
                                   palette,
                                   scale);
            ImGui::Dummy(ImVec2(stress_w, frame_h));
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showStressTooltip();
            }

            drawTopBarDivider(palette, scale, 5.0f);

            ImGui::BeginGroup();
            renderMetricChip("酒", surv.drinks, drink_col, palette, scale, drink_zero, true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMetricChip("粮", surv.food, food_col, palette, scale, food_zero, true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMetricChip("床", surv.free_beds, bed_col, palette, scale, false, true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMetricChip("伤", surv.wounded_citizens, wound_col, palette, scale, surv.wounded_citizens > 0, true);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showSurvivalTooltip(false);
            }

            drawTopBarDivider(palette, scale, 5.0f);

            renderLaborButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderOrdersButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderMilitaryButton();
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderLayersButton();
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderGlossaryBtn(true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderSettingsBtn(true);
            ImGui::SameLine(0.0f, 3.0f * scale);
            renderStocksButton();
            renderCivicButton();

            char compact_date[64];
            std::snprintf(compact_date, sizeof(compact_date), "%sY%d",
                          season_text.c_str(), static_cast<int>(cal.year));
            const char* pause_lbl = cal.paused ? "暂停" : "运行";
            const float pause_w = ImGui::CalcTextSize(pause_lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
            const float right_group_w = ImGui::CalcTextSize(compact_date).x + 6.0f * scale + pause_w;

            ImGui::SameLine();
            const float min_right_x = ImGui::GetCursorPosX() + 6.0f * scale;
            const float desired_right_x = display_size.x - right_group_w - win_pad.x;
            ImGui::SetCursorPosX(std::max(min_right_x, desired_right_x));

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_primary, "%s", compact_date);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s 第 %d 年 %d/%d | 季节进度: %.0f%% | FPS: %d | GFPS: %d",
                                  season_text.c_str(),
                                  static_cast<int>(cal.year),
                                  static_cast<int>(cal.month + 1),
                                  static_cast<int>(cal.day),
                                  std::clamp(cal.season_progress, 0.0f, 1.0f) * 100.0f,
                                  cal.fps,
                                  cal.gfps);
            }

            ImGui::SameLine(0.0f, 6.0f * scale);
            renderPauseBtn(pause_lbl, pause_w);

            ImGui::PopStyleVar();
        } else {
            // 1) 宽屏单行模式 (eff_w >= 1260)
            const float frame_h = ImGui::GetFrameHeight();
            const float top_y = std::max(2.0f * scale, (bar_h - frame_h) * 0.5f - 1.0f);
            ImGui::SetCursorPosY(top_y);

            // 人口组
            ImGui::BeginGroup();
            renderMetricChip("市民", surv.citizens, palette.text_primary, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("儿", surv.children, palette.text_secondary, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("访", surv.visitors, palette.info, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("畜", surv.pets_livestock, palette.text_secondary, palette, scale);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showPopulationTooltip();
            }

            drawTopBarDivider(palette, scale);

            // 四段式可悬停市民情绪分布条
            ImGui::BeginGroup();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "情绪");
            ImGui::SameLine(0.0f, 5.0f * scale);
            const float bar_w = 88.0f * scale;
            const float stress_h = 14.0f * scale;
            const ImVec2 bar_pos = ImGui::GetCursorScreenPos();
            const float bar_y_off = (frame_h - stress_h) * 0.5f;
            drawSegmentedStressBar(ImGui::GetWindowDrawList(),
                                   ImVec2(bar_pos.x, bar_pos.y + bar_y_off),
                                   ImVec2(bar_pos.x + bar_w, bar_pos.y + bar_y_off + stress_h),
                                   snapshot.stress,
                                   palette,
                                   scale);
            ImGui::Dummy(ImVec2(bar_w, frame_h));
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showStressTooltip();
            }

            drawTopBarDivider(palette, scale);

            // 核心生存物资组
            ImGui::BeginGroup();
            renderMetricChip("酒", surv.drinks, drink_col, palette, scale, drink_zero);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("粮", surv.food, food_col, palette, scale, food_zero);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("木", surv.logs, palette.text_primary, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("炭", surv.fuel_coal, palette.text_primary, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("床", surv.free_beds, bed_col, palette, scale);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMetricChip("伤", surv.wounded_citizens, wound_col, palette, scale, surv.wounded_citizens > 0);
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                showSurvivalTooltip(false);
            }

            drawTopBarDivider(palette, scale);

            // 中右功能坞按钮组
            renderLaborButton();
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderOrdersButton();
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderMilitaryButton();
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderLayersButton();
            ImGui::SameLine(0.0f, 6.0f * scale);
            renderGlossaryBtn(false);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderSettingsBtn(false);
            ImGui::SameLine(0.0f, 4.0f * scale);
            renderStocksButton();
            renderCivicButton();

            // 右端季节日历进度条、FPS 与暂停/运行按钮
            char date_buf[96];
            std::snprintf(date_buf, sizeof(date_buf), "%s Y%d %d/%d",
                          season_text.c_str(),
                          static_cast<int>(cal.year),
                          static_cast<int>(cal.month + 1),
                          static_cast<int>(cal.day));

            char fps_buf[32];
            std::snprintf(fps_buf, sizeof(fps_buf), "%d FPS", static_cast<int>(cal.fps));

            const char* pause_label = cal.paused ? "已暂停" : "运行中";
            const float season_bar_w = 46.0f * scale;
            const float pause_btn_w = ImGui::CalcTextSize(pause_label).x + ImGui::GetStyle().FramePadding.x * 2.0f + 6.0f * scale;
            const float right_group_w =
                ImGui::CalcTextSize(date_buf).x + 6.0f * scale +
                season_bar_w + 8.0f * scale +
                ImGui::CalcTextSize(fps_buf).x + 8.0f * scale +
                pause_btn_w;

            ImGui::SameLine();
            const float min_right_x = ImGui::GetCursorPosX() + 8.0f * scale;
            const float desired_right_x = display_size.x - right_group_w - win_pad.x;
            ImGui::SetCursorPosX(std::max(min_right_x, desired_right_x));

            ImGui::BeginGroup();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_primary, "%s", date_buf);
            ImGui::SameLine(0.0f, 6.0f * scale);

            const ImVec2 sb_pos = ImGui::GetCursorScreenPos();
            const float sb_h = 10.0f * scale;
            const float sb_y = sb_pos.y + (frame_h - sb_h) * 0.5f;
            drawProgressGauge(ImGui::GetWindowDrawList(),
                              ImVec2(sb_pos.x, sb_y),
                              ImVec2(sb_pos.x + season_bar_w, sb_y + sb_h),
                              cal.season_progress,
                              palette.col_border_gold,
                              palette,
                              scale);
            ImGui::Dummy(ImVec2(season_bar_w, frame_h));
            ImGui::EndGroup();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("当前季节进度: %.0f%%", std::clamp(cal.season_progress, 0.0f, 1.0f) * 100.0f);
            }

            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "%s", fps_buf);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("模拟帧率 FPS: %d | 渲染帧率 GFPS: %d", cal.fps, cal.gfps);
            }

            ImGui::SameLine(0.0f, 8.0f * scale);
            renderPauseBtn(pause_label, pause_btn_w);
        }

        drawTopBarRim(ImGui::GetWindowDrawList(),
                      win_pos,
                      ImVec2(win_pos.x + win_sz.x, win_pos.y + win_sz.y),
                      palette,
                      scale);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void M1Hud::renderSubmenuAvoidanceCapsule(const ImVec2& display_size,
                                          float scale,
                                          const FortressSnapshot& snapshot,
                                          const ThemePalette& palette,
                                          std::vector<UiCommand>& out_commands) {
    const float pad = 10.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(display_size.x - pad, pad), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 5.0f * scale));

    if (ImGui::Begin("##ModernUiSubmenuCapsule", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        ImGui::TextColored(palette.text_secondary, "子菜单避让");
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(snapshot.survival.drinks <= 0 ? palette.crisis : palette.healthy,
                           "酒:%d", snapshot.survival.drinks);
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::TextColored(snapshot.survival.food <= 0 ? palette.crisis : palette.healthy,
                           "粮:%d", snapshot.survival.food);
        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ImGui::SmallButton(snapshot.calendar.paused ? "继续" : "暂停")) {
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
                                     const ThemePalette& palette) {
    const char* title = "";
    const char* phase_tag = "";
    const char* desc = "";
    switch (active_preview_) {
        case PreviewModule::Labor:
            title = "职责矩阵 (Labor Matrix)";
            phase_tag = "Phase 2 即将接入";
            desc = "按工种与技能等级批量指派矮人工作优先级，支持按压力与专精快速筛选。";
            break;
        case PreviewModule::Orders:
            title = "工单管理中心 (Work Orders)";
            phase_tag = "Phase 2 即将接入";
            desc = "可视化查看、搜索并配置条件循环工单，联动实时库存阈值自动补产。";
            break;
        case PreviewModule::Military:
            title = "军团与驻防调度 (Military)";
            phase_tag = "Phase 3 即将接入";
            desc = "小队编成、装备齐备度检查、训练排期与一键紧急征召总览面板。";
            break;
        case PreviewModule::Layers:
            title = "Z轴图层与空间覆层 (Map Layers)";
            phase_tag = "Phase 4 即将接入";
            desc = "快速切换房间/物资堆/陷阱/水流与多 Z 层结构透视指示。";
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
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const ThemePalette& palette,
                             GlossaryMode mode,
                             std::vector<UiCommand>& out_commands) {
    // 统计未被本地消隐的有效警报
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

    const float top_y = topBarHeight(display_size, scale) + 10.0f * scale;
    const float bottom_guard = std::max(0.0f, bottom_reserve) + 10.0f * scale;
    const float max_h = std::max(72.0f * scale, display_size.y - top_y - bottom_guard);
    const float stack_w = 296.0f * scale;

    ImGui::SetNextWindowPos(ImVec2(display_size.x - 10.0f * scale, top_y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(stack_w, 0.0f), ImVec2(stack_w, max_h));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    // 注意：不记录透明父窗 ##ModernUiAlertStack 外框，仅记录可见交互子区 ##AlertHeader 与 ##AlertScroll
    if (ImGui::Begin("##ModernUiAlertStack", nullptr,
                     kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBringToFrontOnFocus)) {
        // 顶部折叠控制条
        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.bg_obsidian);
        const float header_h = 26.0f * scale;
        if (ImGui::BeginChild("##AlertHeader", ImVec2(stack_w, header_h), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar)) {
            recordCurrentWindowRect();
            ImGui::SetCursorPosY(3.0f * scale);
            ImGui::TextColored(palette.border_gold, "要塞警报 (%zu)", visible.size());
            ImGui::SameLine();
            const char* toggle_lbl = alerts_collapsed_ ? "展开" : "折叠";
            const float btn_w = ImGui::CalcTextSize(toggle_lbl).x + 14.0f * scale;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), stack_w - btn_w - 8.0f * scale));
            if (ImGui::SmallButton(toggle_lbl)) {
                alerts_collapsed_ = !alerts_collapsed_;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        if (!alerts_collapsed_) {
            const float list_max_h = std::max(44.0f * scale, max_h - header_h - 6.0f * scale);
            const float inner_pad = 8.0f * scale;
            const float stripe_w = 4.0f * scale;
            const float card_gap = 4.0f * scale;

            std::vector<std::string> display_texts;
            display_texts.reserve(visible.size());
            for (const AlertItem* item : visible) {
                display_texts.push_back(svToStr(i18n.translateTerm(item->raw_text, mode)));
            }

            std::vector<float> card_heights(visible.size(), 0.0f);
            auto computeContentHeight = [&](float cw) -> float {
                const float text_w = std::max(80.0f * scale, cw - stripe_w - inner_pad * 2.0f - 42.0f * scale);
                float total_h = 0.0f;
                for (size_t i = 0; i < display_texts.size(); ++i) {
                    const ImVec2 wrapped_sz = ImGui::CalcTextSize(display_texts[i].c_str(), nullptr, false, text_w);
                    const float ch = std::max(38.0f * scale, wrapped_sz.y + inner_pad * 2.0f + 2.0f * scale);
                    card_heights[i] = ch;
                    total_h += ch;
                    if (i + 1 < display_texts.size()) {
                        total_h += card_gap;
                    }
                }
                return total_h;
            };

            // 先按无滚动条宽度测算精确总高度；若超出上限再扣滚动条宽度重算一次
            float card_w = stack_w - 2.0f * scale;
            float content_h = computeContentHeight(card_w);
            const bool needs_scroll = (content_h > list_max_h + 0.5f);
            if (needs_scroll) {
                card_w = std::max(120.0f * scale, stack_w - ImGui::GetStyle().ScrollbarSize - 4.0f * scale);
                content_h = computeContentHeight(card_w);
            }

            const float child_h = std::min(content_h, list_max_h);
            const ImGuiWindowFlags scroll_flags = needs_scroll
                ? ImGuiWindowFlags_AlwaysVerticalScrollbar
                : (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, card_gap));
            if (ImGui::BeginChild("##AlertScroll", ImVec2(stack_w, child_h), ImGuiChildFlags_None, scroll_flags)) {
                recordCurrentWindowRect();
                const float text_w = std::max(80.0f * scale, card_w - stripe_w - inner_pad * 2.0f - 42.0f * scale);

                for (size_t idx = 0; idx < visible.size(); ++idx) {
                    const AlertItem& alert = *visible[idx];
                    const ImVec4 accent = severityColorVec(alert.severity, palette);
                    const ImU32 accent_u32 = ImGui::ColorConvertFloat4ToU32(accent);
                    const std::string& display_text = display_texts[idx];
                    const float card_h = card_heights[idx];

                    ImGui::PushID(static_cast<int>(idx));
                    const ImVec2 card_pos = ImGui::GetCursorScreenPos();

                    ImGui::InvisibleButton("##AlertCardBtn", ImVec2(card_w, card_h));
                    const bool hovered = ImGui::IsItemHovered();
                    const bool left_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                    const bool right_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);

                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const ImVec2 card_max(card_pos.x + card_w, card_pos.y + card_h);
                    const ImVec4 bg_base = hovered ? palette.bg_hover : palette.bg_obsidian;
                    const ImU32 fill_col = ImGui::ColorConvertFloat4ToU32(
                        ImVec4(bg_base.x * 0.88f + accent.x * 0.12f,
                               bg_base.y * 0.88f + accent.y * 0.12f,
                               bg_base.z * 0.88f + accent.z * 0.12f,
                               0.95f));

                    const float rounding = 4.0f * scale;
                    dl->AddRectFilled(card_pos, card_max, fill_col, rounding);
                    // 左侧三色信封脊线
                    dl->AddRectFilled(ImVec2(card_pos.x + 1.0f, card_pos.y + 1.0f),
                                      ImVec2(card_pos.x + stripe_w + 1.0f, card_max.y - 1.0f),
                                      accent_u32,
                                      rounding,
                                      ImDrawFlags_RoundCornersLeft);
                    dl->AddRect(card_pos,
                                card_max,
                                hovered ? accent_u32 : palette.col_border_gold,
                                rounding,
                                0,
                                hovered ? 1.5f : 1.0f);

                    // 摘要文本
                    dl->AddText(ImGui::GetFont(),
                                ImGui::GetFontSize(),
                                ImVec2(card_pos.x + stripe_w + inner_pad, card_pos.y + inner_pad),
                                palette.col_text_primary,
                                display_text.c_str(),
                                nullptr,
                                text_w);

                    // 右上角合并计数 ×N 与坐标指示
                    if (alert.repeat_count > 1) {
                        char cnt_buf[24];
                        std::snprintf(cnt_buf, sizeof(cnt_buf), "×%d", static_cast<int>(alert.repeat_count));
                        const ImVec2 cnt_sz = ImGui::CalcTextSize(cnt_buf);
                        const ImVec2 badge_min(card_max.x - cnt_sz.x - 10.0f * scale, card_pos.y + 5.0f * scale);
                        const ImVec2 badge_max(card_max.x - 5.0f * scale, badge_min.y + cnt_sz.y + 4.0f * scale);
                        dl->AddRectFilled(badge_min, badge_max, accent_u32, 3.0f * scale);
                        dl->AddText(ImVec2(badge_min.x + 2.5f * scale, badge_min.y + 2.0f * scale),
                                    palette.col_text_primary,
                                    cnt_buf);
                    }
                    if (alert.pos.valid()) {
                        const char* loc_tag = "定位";
                        const ImVec2 loc_sz = ImGui::CalcTextSize(loc_tag);
                        dl->AddText(ImVec2(card_max.x - loc_sz.x - 6.0f * scale,
                                           card_max.y - loc_sz.y - 4.0f * scale),
                                    palette.col_text_secondary,
                                    loc_tag);
                    }

                    if (hovered) {
                        const std::string zh_text = svToStr(i18n.translateTerm(alert.raw_text, GlossaryMode::GlossaryLookup));
                        ImGui::BeginTooltip();
                        ImGui::PushTextWrapPos(360.0f * scale);
                        ImGui::TextColored(accent, "[%s] 第 %d 年", severityLabel(alert.severity), alert.year);
                        if (alert.repeat_count > 1) {
                            ImGui::SameLine();
                            ImGui::TextDisabled("(累计 ×%d)", alert.repeat_count);
                        }
                        ImGui::Separator();
                        ImGui::TextColored(palette.text_primary, "中文: %s", zh_text.c_str());
                        if (zh_text != alert.raw_text) {
                            ImGui::TextColored(palette.text_secondary, "原文: %s", alert.raw_text.c_str());
                        }
                        if (alert.pos.valid()) {
                            ImGui::TextColored(palette.info, "坐标: (%d, %d, Z:%d)",
                                               alert.pos.x, alert.pos.y, alert.pos.z);
                        }
                        ImGui::Separator();
                        ImGui::TextDisabled("%s右键点击消隐此警报",
                                            alert.pos.valid() ? "左键点击定焦位置 · " : "");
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
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void M1Hud::renderSelectedEntityCard(const ImVec2& display_size,
                                     float bottom_reserve,
                                     float scale,
                                     const FortressSnapshot& snapshot,
                                     const I18nManager& i18n,
                                     const FontManager& fonts,
                                     const ThemePalette& palette,
                                     GlossaryMode mode,
                                     std::vector<UiCommand>& out_commands) {
    // 严格锚定左下角，紧贴现代底坞或原版底栏上方 2*scale
    const float card_w = 336.0f * scale;
    const float bottom_offset = std::max(0.0f, bottom_reserve) + 2.0f * scale;
    const ImVec2 anchor(12.0f * scale, display_size.y - bottom_offset);
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(card_w, 0.0f), ImGuiCond_Always);

    if (ImGui::Begin("##ModernUiSelectedCard", nullptr, kHudBaseFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        recordCurrentWindowRect();
        if (snapshot.selected_unit.present) {
            const auto& u = snapshot.selected_unit;
            const std::string prof = svToStr(i18n.translateTerm(u.raw_profession, mode));
            const std::string job = svToStr(i18n.translateTerm(
                u.current_job.empty() ? std::string_view("No Job") : std::string_view(u.current_job), mode));

            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s",
                               u.display_name.empty() ? "未命名单位" : u.display_name.c_str());
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }

            if (u.pos.valid()) {
                ImGui::SameLine();
                const float btn_w = 78.0f * scale;
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), card_w - btn_w - 14.0f * scale));
                if (ImGui::SmallButton("定焦位置")) {
                    emitFocusCoord(u.pos, out_commands);
                }
            }

            ImGui::TextColored(palette.border_gold, "%s", prof.c_str());
            if (u.unit_id >= 0) {
                ImGui::SameLine();
                const float btn_w = 78.0f * scale;
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), card_w - btn_w - 14.0f * scale));
                if (ImGui::SmallButton("深度档案")) {
                    openUnitInspector(u.unit_id);
                }
            }
            ImGui::Separator();

            // 压力等级色条
            const ImU32 st_col = stressTierColor(u.stress_tier, palette);
            ImGui::TextColored(palette.text_secondary, "压力:");
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(st_col),
                               "%s (%d)", stressTierLabel(u.stress_tier), u.stress);

            const ImVec2 gauge_p0 = ImGui::GetCursorScreenPos();
            const float gauge_w = card_w - 22.0f * scale;
            const float gauge_h = 8.0f * scale;
            drawProgressGauge(ImGui::GetWindowDrawList(),
                              gauge_p0,
                              ImVec2(gauge_p0.x + gauge_w, gauge_p0.y + gauge_h),
                              stressTierFraction(u.stress_tier),
                              st_col,
                              palette,
                              scale);
            ImGui::Dummy(ImVec2(gauge_w, gauge_h + 2.0f * scale));

            // 饥渴困伤状态徽章
            if (u.hungry || u.thirsty || u.drowsy || u.injured) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 cursor = ImGui::GetCursorScreenPos();
                float row_h = 0.0f;
                auto addBadge = [&](bool active, const char* txt, ImU32 col) {
                    if (!active) {
                        return;
                    }
                    ImVec2 sz{};
                    drawStatusPill(dl, cursor, txt, col, palette, scale, &sz);
                    cursor.x += sz.x + 5.0f * scale;
                    row_h = std::max(row_h, sz.y);
                };
                addBadge(u.injured, "受伤", palette.col_crisis);
                addBadge(u.thirsty, "口渴", palette.col_warning);
                addBadge(u.hungry,  "饥饿", palette.col_warning);
                addBadge(u.drowsy,  "困倦", palette.col_info);
                ImGui::Dummy(ImVec2(gauge_w, row_h + 2.0f * scale));
            }

            // 当前工作
            ImGui::PushTextWrapPos(card_w - 16.0f * scale);
            ImGui::TextColored(palette.text_secondary, "当前工作:");
            ImGui::SameLine(0.0f, 5.0f * scale);
            ImGui::TextColored(palette.text_primary, "%s", job.c_str());
            ImGui::PopTextWrapPos();

            // 最高 3 项技能等级
            if (!u.top_skills.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(palette.text_secondary, "核心专精:");
                const size_t count = std::min<size_t>(3, u.top_skills.size());
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 pos = ImGui::GetCursorScreenPos();
                const float max_x = pos.x + gauge_w;
                float line_h = 0.0f;
                float total_h = 0.0f;

                for (size_t i = 0; i < count; ++i) {
                    const auto& sk = u.top_skills[i];
                    const std::string sk_name = svToStr(i18n.translateTerm(sk.raw_skill_name, mode));
                    char chip[96];
                    std::snprintf(chip, sizeof(chip), "%s Lv.%d", sk_name.c_str(), static_cast<int>(sk.rating));

                    const ImVec2 txt_sz = ImGui::CalcTextSize(chip);
                    const float est_w = txt_sz.x + 12.0f * scale;
                    if (i > 0 && pos.x + est_w > max_x) {
                        pos.x = ImGui::GetCursorScreenPos().x;
                        pos.y += line_h + 4.0f * scale;
                        total_h += line_h + 4.0f * scale;
                        line_h = 0.0f;
                    }
                    ImVec2 chip_sz{};
                    drawStatusPill(dl, pos, chip, palette.col_border_gold, palette, scale, &chip_sz);
                    pos.x += chip_sz.x + 5.0f * scale;
                    line_h = std::max(line_h, chip_sz.y);
                }
                total_h += line_h;
                ImGui::Dummy(ImVec2(gauge_w, total_h + 2.0f * scale));
            }
        } else if (snapshot.selected_building.present) {
            const auto& b = snapshot.selected_building;
            const std::string b_name = b.raw_name.empty()
                ? svToStr(i18n.translateTerm(b.raw_type_name, mode))
                : svToStr(i18n.translateTerm(b.raw_name, mode));
            const std::string b_type = svToStr(i18n.translateTerm(b.raw_type_name, mode));

            if (fonts.titleFont() != nullptr) {
                ImGui::PushFont(fonts.titleFont());
            }
            ImGui::TextColored(palette.text_primary, "%s", b_name.empty() ? "建筑设施" : b_name.c_str());
            if (fonts.titleFont() != nullptr) {
                ImGui::PopFont();
            }

            if (b.pos.valid()) {
                ImGui::SameLine();
                const float btn_w = 78.0f * scale;
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), card_w - btn_w - 14.0f * scale));
                if (ImGui::SmallButton("定焦位置")) {
                    emitFocusCoord(b.pos, out_commands);
                }
            }

            ImGui::TextColored(palette.border_gold, "类型: %s", b_type.c_str());
            if (b.building_id >= 0) {
                ImGui::SameLine();
                const float btn_w = 78.0f * scale;
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), card_w - btn_w - 14.0f * scale));
                if (ImGui::SmallButton("设施管理")) {
                    openBuildingInspector(b.building_id);
                }
            }
            ImGui::Separator();

            const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
            ImVec2 pill_sz{};
            drawStatusPill(ImGui::GetWindowDrawList(),
                           pill_pos,
                           b.suspended ? "已暂停施工/运作" : "正常运转中",
                           b.suspended ? palette.col_warning : palette.col_healthy,
                           palette,
                           scale,
                           &pill_sz);
            ImGui::Dummy(pill_sz);

            ImGui::SameLine(0.0f, 10.0f * scale);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "排程任务: %d", b.active_jobs);
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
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
                                 const LocalizationStatus& loc_status,
                                 ModConfig& config,
                                 HudUpdateResult& res,
                                 std::vector<UiCommand>& out_commands) {
    const float drawer_w = std::min(388.0f * scale, std::max(240.0f, display_size.x - 24.0f * scale));
    const float top_y = (in_fortress_hud ? topBarHeight(display_size, scale) : 38.0f * scale) + 10.0f * scale;
    const float bottom_guard = in_fortress_hud
        ? (ui_takeover_active ? std::max(0.0f, bottom_reserve) : (std::max(0.0f, bottom_reserve) + 2.0f * scale))
        : (20.0f * scale);
    const float max_h = std::max(80.0f, display_size.y - top_y - bottom_guard);

    ImGui::SetNextWindowPos(ImVec2(display_size.x - 12.0f * scale, top_y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(drawer_w, 0.0f), ImVec2(drawer_w, max_h));

    constexpr ImGuiWindowFlags kSettingsDrawerFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) |
        ImGuiWindowFlags_AlwaysAutoResize;

    if (ImGui::Begin("##ModernUiSettingsDrawer", nullptr, kSettingsDrawerFlags)) {
        settings_rect_index_ = interactive_rects_.size();
        recordCurrentWindowRect();
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "现代界面设置与遥测");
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

        ImGui::Separator();

        // 1) 主题切换
        ImGui::TextColored(palette.text_secondary, "视觉主题");
        const bool is_warm = (config.theme == ThemeId::CarvedStoneWarm);
        if (ImGui::RadioButton("奇幻石刻暖色", is_warm)) {
            if (!is_warm) {
                config.theme = ThemeId::CarvedStoneWarm;
                res.config_changed = true;
                res.theme_dirty = true;
                emitSaveConfig(config, out_commands);
            }
        }
        ImGui::SameLine(0.0f, 12.0f * scale);
        if (ImGui::RadioButton("现代深色石板", !is_warm)) {
            if (is_warm) {
                config.theme = ThemeId::DarkSlate;
                res.config_changed = true;
                res.theme_dirty = true;
                emitSaveConfig(config, out_commands);
            }
        }

        ImGui::Spacing();

        // 2) 术语词表模式
        const std::string glossary_heading = formatSuffixHotkeyLabel(
            "术语本地化模式", config.hotkeys.toggle_glossary, true);
        ImGui::TextColored(palette.text_secondary, "%s", glossary_heading.c_str());
        const bool is_glossary = (config.glossary_mode == GlossaryMode::GlossaryLookup);
        if (ImGui::RadioButton("词表中文优先", is_glossary)) {
            if (!is_glossary) {
                config.glossary_mode = GlossaryMode::GlossaryLookup;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
        }
        ImGui::SameLine(0.0f, 12.0f * scale);
        if (ImGui::RadioButton("保持英文原文", !is_glossary)) {
            if (is_glossary) {
                config.glossary_mode = GlossaryMode::Original;
                res.config_changed = true;
                emitSaveConfig(config, out_commands);
            }
        }

        ImGui::Spacing();

        // 3) UI 缩放（拖动释放或点预设时才重建字体图集，保证 60fps 流畅）
        ImGui::TextColored(palette.text_secondary, "界面缩放 (80%% ~ 200%%)");
        float pct_val = FontManager::clampScale(scale_draft_) * 100.0f;
        ImGui::SetNextItemWidth(std::max(120.0f * scale, ImGui::GetContentRegionAvail().x - 4.0f * scale));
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

        auto scalePreset = [&](const char* lbl, float target) {
            if (ImGui::SmallButton(lbl)) {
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
        scalePreset("85%", 0.85f);
        ImGui::SameLine();
        scalePreset("100%", 1.0f);
        ImGui::SameLine();
        scalePreset("125%", 1.25f);
        ImGui::SameLine();
        scalePreset("150%", 1.50f);

        ImGui::Spacing();
        const std::string hud_visible_lbl = formatSuffixHotkeyLabel(
            "显示现代主界面", config.hotkeys.toggle_hud, true);
        if (ImGui::Checkbox(hud_visible_lbl.c_str(), &config.hud_visible)) {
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
            ImGui::SameLine();
            char restore_buf[48];
            std::snprintf(restore_buf, sizeof(restore_buf), "恢复已消隐警报(%zu)", dismissed_report_ids_.size());
            if (ImGui::SmallButton(restore_buf)) {
                dismissed_report_ids_.clear();
            }
        }

        ImGui::Separator();

        // 4) 快捷键自定义
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.border_gold, "快捷键自定义");
        ImGui::SameLine();
        const char* reset_lbl = "恢复默认热键";
        const float reset_w = ImGui::CalcTextSize(reset_lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float reset_x = ImGui::GetWindowContentRegionMax().x - reset_w;
        if (reset_x > ImGui::GetCursorPosX()) {
            ImGui::SetCursorPosX(reset_x);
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

        const float trailing_btn_w = std::max(
            ImGui::CalcTextSize("解绑").x,
            ImGui::CalcTextSize("取消").x) + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
        const float normal_key_w = std::max(
            ImGui::CalcTextSize("Ctrl+Shift+F12").x + ImGui::GetStyle().FramePadding.x * 2.0f,
            96.0f * scale);
        const float content_max_x = ImGui::GetWindowContentRegionMax().x;

        for (HotkeyAction action : kAllHotkeyActions) {
            ImGui::PushID(static_cast<int>(action));
            const bool is_recording = (capturing_hotkey_ && capturing_action_ == action);
            const std::string& bound = config.hotkeys.get(action);

            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(hotkeyActionLabel(action));

            if (is_recording) {
                const char* prompt_lbl = "请按键... (Esc取消/退格解绑)###HotkeyBind";
                const float prompt_text_w = ImGui::CalcTextSize("请按键... (Esc取消/退格解绑)").x +
                                            ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
                const float same_line_needed = prompt_text_w + 4.0f * scale + trailing_btn_w;
                const float right_edge_avail = content_max_x - (ImGui::GetItemRectSize().x + 8.0f * scale);
                if (right_edge_avail >= same_line_needed) {
                    ImGui::SameLine();
                    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), content_max_x - same_line_needed));
                }

                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
                ImGui::PushStyleColor(ImGuiCol_Text, palette.border_gold);
                ImGui::SmallButton(prompt_lbl);
                ImGui::PopStyleColor(4);

                ImGui::SameLine(0.0f, 4.0f * scale);
                if (ImGui::SmallButton("取消###HotkeyCancel")) {
                    cancelHotkeyCapture();
                }
            } else {
                const float pair_w = normal_key_w + 4.0f * scale + trailing_btn_w;
                ImGui::SameLine();
                const float target_x = content_max_x - pair_w;
                if (target_x > ImGui::GetCursorPosX()) {
                    ImGui::SetCursorPosX(target_x);
                }

                const std::string key_btn_lbl = (bound.empty() ? std::string("未绑定") : bound) + "###HotkeyBind";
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
                if (bound.empty()) {
                    ImGui::BeginDisabled(true);
                    ImGui::SmallButton("解绑###HotkeyUnbind");
                    ImGui::EndDisabled();
                } else {
                    if (ImGui::SmallButton("解绑###HotkeyUnbind")) {
                        config.hotkeys.mutableGet(action).clear();
                        hotkey_feedback_msg_.clear();
                        res.config_changed = true;
                        emitSaveConfig(config, out_commands);
                    }
                }
            }

            ImGui::PopID();
        }

        if (!hotkey_feedback_msg_.empty()) {
            ImGui::PushTextWrapPos(std::max(120.0f * scale, ImGui::GetWindowContentRegionMax().x - 4.0f * scale));
            ImGui::TextColored(palette.warning, "%s", hotkey_feedback_msg_.c_str());
            ImGui::PopTextWrapPos();
        }

        ImGui::Separator();

        // 5) 词库与字体诊断信息
        ImGui::TextColored(palette.border_gold, "词库与字体状态");
        ImGui::Text("DFCN 词库: ");
        ImGui::SameLine(0.0f, 0.0f);
        if (loc_status.dfcn_detected) {
            ImGui::TextColored(palette.healthy, "已自动挂载 (%zu 条)", loc_status.dfcn_entries);
        } else {
            ImGui::TextColored(palette.warning, "未检测到 (使用内置词表)");
        }
        ImGui::Text("词条统计: 内置 %zu | DFCN %zu | 自定义 %zu",
                    loc_status.builtin_entries,
                    loc_status.dfcn_entries,
                    loc_status.user_entries);

        ImGui::PushTextWrapPos(drawer_w - 20.0f * scale);
        if (!loc_status.dfcn_runtime_dir.empty()) {
            ImGui::TextColored(palette.text_secondary, "DFCN 路径: %s", loc_status.dfcn_runtime_dir.c_str());
        }
        ImGui::TextColored(palette.text_secondary, "当前字体: %s", loc_status.active_font_path.c_str());
        ImGui::PopTextWrapPos();

        ImGui::Separator();

        // 5) 性能遥测
        ImGui::TextColored(palette.border_gold, "实时性能遥测");
        const double render_us = (telemetry.last_render_us > 0.0) ? telemetry.last_render_us : local_render_us;
        ImGui::Text("快照采集耗时: %.1f us (%.3f ms)", telemetry.last_snapshot_us, telemetry.last_snapshot_us / 1000.0);
        ImGui::Text("UI 渲染耗时: %.1f us (%.3f ms)", render_us, render_us / 1000.0);
        ImGui::TextColored(palette.text_secondary,
                           "快照序号: %llu | 已渲染帧: %llu",
                           static_cast<unsigned long long>(telemetry.snapshot_seq),
                           static_cast<unsigned long long>(telemetry.rendered_frames));

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
}

void M1Hud::renderMapCursorCanvas(const ImVec2& display_size,
                                  float scale,
                                  const FortressSnapshot& snapshot,
                                  const ThemePalette& palette) const {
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
            drawTileFrame(snapshot.selected_map_coord, palette.border_gold, 0.20f, 2.0f * scale, true);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M1Hud::renderSavingBanner(const ImVec2& display_size,
                               float top_bar_h,
                               float scale,
                               const ThemePalette& palette) const {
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
        ImGui::TextColored(pulse_gold, "正在保存要塞进度，请稍候…");

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void M1Hud::renderBottomDock(const ImVec2& display_size,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const ThemePalette& palette,
                             const ModConfig& config,
                             std::vector<UiCommand>& out_commands) {
    const float dock_h = bottomDockHeight(scale, true, true);
    ImGui::SetNextWindowPos(ImVec2(0.0f, display_size.y - dock_h), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(display_size.x, dock_h), ImGuiCond_Always);

    const float eff_w = display_size.x / scale;
    const bool compact_dock = (eff_w < 1480.0f);
    const float btn_gap = (compact_dock ? 1.0f : 2.0f) * scale;
    const float div_gap = compact_dock ? 1.5f : 3.0f;
    const ImVec2 win_pad((compact_dock ? 2.0f : 4.0f) * scale, 5.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, win_pad);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2((compact_dock ? 2.0f : 3.5f) * scale, 3.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    constexpr ImGuiWindowFlags kDockFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) | ImGuiWindowFlags_HorizontalScrollbar;
    if (ImGui::Begin("##ModernUiBottomDock", nullptr, kDockFlags)) {
        recordCurrentWindowRect();
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        const float frame_h = ImGui::GetFrameHeight();
        const float row_y = std::max(3.0f * scale, (dock_h - frame_h) * 0.5f);
        ImGui::SetCursorPosY(row_y);

        // 1) 核心工作台切换组：挖掘 / 建造 / 机关 + 职责 / 工单 / 军团 / 图层
        auto renderModuleBtn = [&](const char* label,
                                   bool active,
                                   bool alert_border,
                                   const ImVec4& alert_col,
                                   std::string_view chord,
                                   const char* tip_title,
                                   auto&& on_click) {
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            } else if (alert_border) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, alert_col);
            }
            if (ImGui::Button(label)) {
                on_click();
            }
            if (active || alert_border) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                const std::string hk = formatTooltipHotkeyTag(chord);
                ImGui::SetTooltip("%s %s", tip_title, hk.c_str());
            }
        };

        const bool m6_open = m6_construction_dock_.isDrawerOpen();
        const M6Tab m6_tab = m6_construction_dock_.activeTab();
        renderModuleBtn("挖掘 [B]",
                        (m6_open && m6_tab == M6Tab::Designation) || m6_construction_dock_.hasActiveDesignationTool(),
                        false,
                        palette.border_gold,
                        "B",
                        "打开/关闭挖掘、阶梯、打磨与物品标记工具坞",
                        [&]() { toggleM6Tab(M6Tab::Designation); });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn("建造 [V]",
                        (m6_open && m6_tab == M6Tab::Blueprint) || m6_construction_dock_.hasActiveBlueprintTool(),
                        false,
                        palette.border_gold,
                        "V",
                        "打开/关闭建筑蓝图目录与选材放置抽屉",
                        [&]() { toggleM6Tab(M6Tab::Blueprint); });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn("机关 [M]",
                        m6_open && m6_tab == M6Tab::Mechanisms,
                        false,
                        palette.border_gold,
                        "M",
                        "打开/关闭拉杆机关连线与矿车货运路线工作台",
                        [&]() { toggleM6Tab(M6Tab::Mechanisms); });

        const bool m7_open = m7_zones_burrows_.isDrawerOpen();
        const M7Tab m7_tab = m7_zones_burrows_.activeTab();
        const M7BrushTool m7_tool = m7_zones_burrows_.activeTool();
        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn(compact_dock ? "储藏" : "储藏 [P]",
                        (m7_open && m7_tab == M7Tab::Stockpiles) ||
                            m7_tool == M7BrushTool::StockpileNew ||
                            m7_tool == M7BrushTool::StockpileExtend ||
                            m7_tool == M7BrushTool::StockpileErase,
                        false,
                        palette.border_gold,
                        "P",
                        "打开/关闭储藏区涂刷、类别配置与供应链链接抽屉",
                        [&]() { toggleM7Tab(M7Tab::Stockpiles); });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn(compact_dock ? "区域" : "区域 [Z]",
                        (m7_open && m7_tab == M7Tab::Zones) ||
                            m7_tool == M7BrushTool::CivzoneNew ||
                            m7_tool == M7BrushTool::CivzoneExtend ||
                            m7_tool == M7BrushTool::CivzoneErase,
                        false,
                        palette.border_gold,
                        "Z",
                        "打开/关闭活动区域、场所挂载与医院/牧场/兵营抽屉",
                        [&]() { toggleM7Tab(M7Tab::Zones); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool burrow_emergency =
            (snapshot.zones_burrows != nullptr && snapshot.zones_burrows->active_emergency_burrow_count > 0);
        renderModuleBtn(compact_dock ? "防区" : "防区 [U]",
                        (m7_open && m7_tab == M7Tab::Burrows) ||
                            m7_tool == M7BrushTool::BurrowPaint ||
                            m7_tool == M7BrushTool::BurrowErase,
                        burrow_emergency,
                        palette.warning,
                        "U",
                        "打开/关闭防区涂刷与战时紧急避难限行抽屉",
                        [&]() { toggleM7Tab(M7Tab::Burrows); });

        drawTopBarDivider(palette, scale, div_gap);

        renderModuleBtn("职责",
                        m2_labor_matrix_.isOpen(),
                        false,
                        palette.border_gold,
                        config.hotkeys.toggle_labor,
                        "打开/关闭矮人职责调度矩阵",
                        [&]() { setLaborMatrixOpen(!m2_labor_matrix_.isOpen()); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool orders_blocked = (snapshot.orders != nullptr && snapshot.orders->blocked_count > 0);
        renderModuleBtn("工单",
                        m3_work_orders_.isOpen(),
                        orders_blocked,
                        palette.crisis,
                        config.hotkeys.toggle_orders,
                        "打开/关闭工单与车间流水线看板",
                        [&]() { setWorkOrdersOpen(!m3_work_orders_.isOpen()); });

        ImGui::SameLine(0.0f, btn_gap);
        bool mil_missing = false;
        if (snapshot.military != nullptr) {
            for (const auto& sq : snapshot.military->squads) {
                if (sq.missing_slots > 0) {
                    mil_missing = true;
                    break;
                }
            }
        }
        renderModuleBtn("军团",
                        m4_military_.isOpen(),
                        mil_missing,
                        palette.warning,
                        config.hotkeys.toggle_military,
                        "打开/关闭军团排班与装备缺口矩阵",
                        [&]() { setMilitaryOpen(!m4_military_.isOpen()); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool ov_isolated = (snapshot.overlay != nullptr && snapshot.overlay->isolated_stockpile_count > 0);
        renderModuleBtn("图层",
                        m5_spatial_overlay_.isOpen(),
                        ov_isolated,
                        palette.crisis,
                        config.hotkeys.toggle_overlay,
                        "打开/关闭空间区域与物流供应链叠层",
                        [&]() {
                            const bool next = !m5_spatial_overlay_.isOpen();
                            setOverlayOpen(next);
                            if (next) {
                                active_preview_ = PreviewModule::None;
                                closeAllMainPanels();
                            }
                        });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn(compact_dock ? "库存" : "库存 [K]",
                        m8_inspector_stocks_.isStocksOpen(),
                        false,
                        palette.border_gold,
                        "K",
                        "打开/关闭全局库存、厨房禁令与经济石材管理窗口",
                        [&]() { setStocksOpen(!m8_inspector_stocks_.isStocksOpen()); });

        const bool m9_open = m9_civic_trade_.isOpen();
        const M9Tab m9_tab = m9_civic_trade_.activeTab();

        ImGui::SameLine(0.0f, btn_gap);
        const bool nobles_alert =
            (snapshot.nobles != nullptr && snapshot.nobles->unsatisfied_demand_count > 0);
        renderModuleBtn("内政",
                        m9_open && m9_tab == M9Tab::Nobles,
                        nobles_alert,
                        palette.warning,
                        "N",
                        "打开/关闭贵族内政、职位任免与账房精度工作台",
                        [&]() { toggleM9Tab(M9Tab::Nobles); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool trade_alert =
            (snapshot.trade != nullptr && snapshot.trade->at_depot_caravan_count > 0);
        renderModuleBtn("贸易",
                        m9_open && m9_tab == M9Tab::Trade,
                        trade_alert,
                        palette.border_gold,
                        "T",
                        "打开/关闭贸易站备货搬运与商队以物易物工作台",
                        [&]() { toggleM9Tab(M9Tab::Trade); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool dip_alert =
            (snapshot.diplomacy != nullptr &&
             (snapshot.diplomacy->active_meeting || snapshot.diplomacy->pending_petition_count > 0));
        renderModuleBtn("外交",
                        m9_open && m9_tab == M9Tab::Diplomacy,
                        dip_alert,
                        palette.warning,
                        "Y",
                        "打开/关闭外交联络官会谈与访客请愿批复工作台",
                        [&]() { toggleM9Tab(M9Tab::Diplomacy); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool mis_alert =
            (snapshot.missions != nullptr && snapshot.missions->active_mission_count > 0);
        renderModuleBtn("远征",
                        m9_open && m9_tab == M9Tab::Missions,
                        mis_alert,
                        palette.border_gold,
                        "G",
                        "打开/关闭世界地图军团远征与流落神器寻回工作台",
                        [&]() { toggleM9Tab(M9Tab::Missions); });

        ImGui::SameLine(0.0f, btn_gap);
        const bool jus_alert =
            (snapshot.justice != nullptr && snapshot.justice->open_case_count > 0);
        renderModuleBtn("司法",
                        m9_open && m9_tab == M9Tab::Justice,
                        jus_alert,
                        palette.crisis,
                        "J",
                        "打开/关闭司法案件审讯、定罪与地牢监禁工作台",
                        [&]() { toggleM9Tab(M9Tab::Justice); });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn("神器",
                        m9_open && m9_tab == M9Tab::Artifacts,
                        false,
                        palette.border_gold,
                        "H",
                        "打开/关闭传世神器台账与展示台陈列工作台",
                        [&]() { toggleM9Tab(M9Tab::Artifacts); });

        ImGui::SameLine(0.0f, btn_gap);
        renderModuleBtn("日志",
                        m9_open && m9_tab == M9Tab::Logs,
                        false,
                        palette.border_gold,
                        "L",
                        "打开/关闭战报与历史事件编年日志工作台",
                        [&]() { toggleM9Tab(M9Tab::Logs); });

        drawTopBarDivider(palette, scale, div_gap);

        // 2) 跨 Z 层与缩放控制组
        if (ImGui::Button("Z+")) {
            emitStepZLevel(1, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("上升一层 (PageUp / Shift+, / E / Ctrl+上滚轮)");
        }

        ImGui::SameLine(0.0f, btn_gap);
        char z_buf[32];
        std::snprintf(z_buf, sizeof(z_buf), "Z %d", static_cast<int>(snapshot.viewport.window_z));
        {
            const ImVec2 z_sz = ImGui::CalcTextSize(z_buf);
            const ImVec2 pad((compact_dock ? 2.5f : 4.5f) * scale, 2.5f * scale);
            const ImVec2 chip_sz(z_sz.x + pad.x * 2.0f, frame_h);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + chip_sz.x, p0.y + chip_sz.y);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, palette.col_bg_panel, 3.0f * scale);
            dl->AddRect(p0, p1, palette.col_border_gold, 3.0f * scale, 0, 1.0f);
            dl->AddText(ImVec2(p0.x + pad.x, p0.y + (chip_sz.y - z_sz.y) * 0.5f),
                        palette.col_border_gold,
                        z_buf);
            ImGui::Dummy(chip_sz);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("当前视口海拔 Z = %d (总层数 %d)",
                                  static_cast<int>(snapshot.viewport.window_z),
                                  static_cast<int>(snapshot.map_size_z));
            }
        }

        ImGui::SameLine(0.0f, btn_gap);
        if (ImGui::Button("Z-")) {
            emitStepZLevel(-1, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("下降一层 (PageDown / Shift+. / C / Ctrl+下滚轮)");
        }

        ImGui::SameLine(0.0f, (compact_dock ? 2.0f : 4.0f) * scale);
        if (ImGui::Button("缩小")) {
            emitZoomViewport(-16, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("缩小地图视口 (- / 鼠标下滚)");
        }

        ImGui::SameLine(0.0f, btn_gap);
        if (ImGui::Button(compact_dock ? "1:1###ResetZoom" : "重置缩放###ResetZoom")) {
            emitZoomViewport(0, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            const int zoom_pct = (snapshot.viewport.viewport_zoom_factor > 0)
                ? static_cast<int>(std::round(static_cast<float>(snapshot.viewport.viewport_zoom_factor) * 100.0f / 128.0f))
                : 100;
            ImGui::SetTooltip("重置默认缩放比例 (快捷键 0 · 当前 %d%%)", zoom_pct);
        }

        ImGui::SameLine(0.0f, btn_gap);
        if (ImGui::Button("放大")) {
            emitZoomViewport(16, out_commands);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("放大地图视口 (+ / 鼠标上滚)");
        }

        drawTopBarDivider(palette, scale, div_gap);

        // 3) 模拟倍速控制组：暂停/继续 + 0.5x / 1x / 2x / 极速
        {
            const bool paused = snapshot.calendar.paused;
            const ImVec4 accent = paused ? palette.warning : palette.healthy;
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(accent.x * 0.34f + palette.bg_obsidian.x * 0.66f,
                                         accent.y * 0.34f + palette.bg_obsidian.y * 0.66f,
                                         accent.z * 0.34f + palette.bg_obsidian.z * 0.66f,
                                         1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, accent);
            if (ImGui::Button(paused ? "继续" : "暂停")) {
                emitTogglePause(out_commands);
            }
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("切换模拟暂停/继续 (快捷键 Space)");
            }
        }

        struct SpeedTier {
            const char* label;
            int32_t target_fps;
            int32_t min_fps;
            int32_t max_fps;
        };
        static constexpr SpeedTier kSpeedTiers[] = {
            {"0.5x", 50,  0,   65},
            {"1x",   100, 66,  150},
            {"2x",   200, 151, 350},
            {"极速", 500, 351, 100000},
        };
        const int32_t cur_target = (snapshot.target_sim_fps > 0) ? snapshot.target_sim_fps : 100;
        for (const auto& tier : kSpeedTiers) {
            ImGui::SameLine(0.0f, btn_gap);
            const bool active = (cur_target >= tier.min_fps && cur_target <= tier.max_fps);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            }
            if (ImGui::Button(tier.label)) {
                emitSetSimSpeed(tier.target_fps, out_commands);
            }
            if (active) {
                ImGui::PopStyleColor(2);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("设置目标模拟速度: %s (%d FPS)", tier.label, static_cast<int>(tier.target_fps));
            }
        }

        // 4) 当前点选格摘要胶囊（点击可 FocusCoord）
        if (snapshot.selected_map_coord.valid()) {
            drawTopBarDivider(palette, scale, div_gap);
            auto formatTileSummary = [&]() -> std::string {
                if (snapshot.selected_tile_summary.empty()) {
                    return "地块";
                }
                if (config.glossary_mode == GlossaryMode::Original) {
                    return snapshot.selected_tile_summary;
                }
                std::string out;
                size_t pos = 0;
                bool first = true;
                while (pos <= snapshot.selected_tile_summary.size()) {
                    const size_t sep = snapshot.selected_tile_summary.find(" | ", pos);
                    const std::string_view part = (sep == std::string::npos)
                        ? std::string_view(snapshot.selected_tile_summary).substr(pos)
                        : std::string_view(snapshot.selected_tile_summary).substr(pos, sep - pos);
                    if (!first) {
                        out += " · ";
                    }
                    first = false;
                    if (part.rfind("Magma ", 0) == 0) {
                        out += "岩浆 ";
                        out.append(part.substr(6));
                    } else if (part.rfind("Water ", 0) == 0) {
                        out += "积水 ";
                        out.append(part.substr(6));
                    } else if (part == "Stockpile") {
                        out += "储藏区";
                    } else if (part.rfind("Dig: ", 0) == 0) {
                        const std::string_view dig_kind = part.substr(5);
                        if (dig_kind == "Default") out += "挖掘";
                        else if (dig_kind == "Channel") out += "挖沟渠";
                        else if (dig_kind == "UpStair") out += "上行阶梯";
                        else if (dig_kind == "DownStair") out += "下行阶梯";
                        else if (dig_kind == "UpDownStair") out += "双向阶梯";
                        else if (dig_kind == "Ramp") out += "挖坡道";
                        else out += "挖掘标记";
                    } else {
                        out += svToStr(i18n.translateTerm(part, config.glossary_mode));
                    }
                    if (sep == std::string::npos) {
                        break;
                    }
                    pos = sep + 3;
                }
                return out;
            };
            const std::string tile_desc = formatTileSummary();
            char sel_buf[160];
            std::snprintf(sel_buf,
                          sizeof(sel_buf),
                          "(%d,%d,Z:%d) %s",
                          static_cast<int>(snapshot.selected_map_coord.x),
                          static_cast<int>(snapshot.selected_map_coord.y),
                          static_cast<int>(snapshot.selected_map_coord.z),
                          tile_desc.c_str());
            ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
            if (ImGui::Button(sel_buf)) {
                emitFocusCoord(snapshot.selected_map_coord, out_commands);
            }
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(palette.border_gold, "已点选地图格 (%d, %d, Z:%d)",
                                   static_cast<int>(snapshot.selected_map_coord.x),
                                   static_cast<int>(snapshot.selected_map_coord.y),
                                   static_cast<int>(snapshot.selected_map_coord.z));
                if (!snapshot.selected_tile_summary.empty()) {
                    ImGui::Text("地形: %s", tile_desc.c_str());
                    if (tile_desc != snapshot.selected_tile_summary) {
                        ImGui::TextColored(palette.text_secondary, "原文: %s", snapshot.selected_tile_summary.c_str());
                    }
                }
                ImGui::TextDisabled("点击定位该坐标 · 右键地图空白处或按 Esc 清除点选");
                ImGui::EndTooltip();
            }
        }

        // 5) 右侧「系统 [Esc]」按钮
        const char* sys_label = "系统 [Esc]";
        const float sys_btn_w =
            ImGui::CalcTextSize(sys_label).x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * scale;
        ImGui::SameLine();
        const float min_sys_x = ImGui::GetCursorPosX() + 8.0f * scale;
        const float desired_sys_x = display_size.x - sys_btn_w - win_pad.x;
        ImGui::SetCursorPosX(std::max(min_sys_x, desired_sys_x));
        const bool sys_open_before = system_menu_open_;
        if (sys_open_before) {
            ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
            ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
        }
        if (ImGui::Button(sys_label, ImVec2(sys_btn_w, 0.0f))) {
            setSystemMenuOpen(!system_menu_open_);
        }
        if (sys_open_before) {
            ImGui::PopStyleColor(2);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("打开/关闭现代 ESC 系统菜单（保存进度、返回标题、退出游戏、设置）");
        }

        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             win_pos,
                             ImVec2(win_pos.x + win_sz.x, win_pos.y + win_sz.y),
                             palette,
                             scale,
                             false);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}

void M1Hud::renderSystemMenu(const ImVec2& display_size,
                             float top_bar_h,
                             float bottom_reserve,
                             float scale,
                             const FortressSnapshot& snapshot,
                             const I18nManager& i18n,
                             const FontManager& fonts,
                             const ThemePalette& palette,
                             const ModConfig& config,
                             std::vector<UiCommand>& out_commands) {
    // 柔暗石板背景遮罩（仅绘制于背景层，不创建额外交互窗口）
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        display_size,
        IM_COL32(8, 7, 6, 120));

    const float menu_w = std::min(380.0f * scale, std::max(260.0f, display_size.x - 32.0f * scale));
    const float max_h = std::max(180.0f, display_size.y - top_bar_h - std::max(0.0f, bottom_reserve) - 24.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(display_size.x * 0.5f, display_size.y * 0.5f),
                            ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(menu_w, 0.0f), ImVec2(menu_w, max_h));

    constexpr ImGuiWindowFlags kSystemMenuFlags =
        (kHudBaseFlags & ~ImGuiWindowFlags_NoScrollbar) |
        ImGuiWindowFlags_AlwaysAutoResize;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 14.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.98f));

    if (ImGui::Begin("##ModernUiSystemMenu", nullptr, kSystemMenuFlags)) {
        system_menu_rect_index_ = interactive_rects_.size();
        recordCurrentWindowRect();

        // 标题与关闭按钮
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "系统菜单");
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

        ImGui::Separator();

        // 要塞纪年、季节、帧率与接管状态徽章
        const auto& cal = snapshot.calendar;
        const std::string season_text = svToStr(
            i18n.translateTerm(cal.season_key.empty() ? std::string_view("spring") : std::string_view(cal.season_key),
                               config.glossary_mode));
        ImGui::TextColored(palette.text_primary,
                           "第 %d 年 · %s %d/%d",
                           static_cast<int>(cal.year),
                           season_text.c_str(),
                           static_cast<int>(cal.month + 1),
                           static_cast<int>(cal.day));
        ImGui::TextColored(palette.text_secondary,
                           "模拟帧率: %d / %d FPS · 渲染 %d GFPS",
                           static_cast<int>(cal.fps),
                           static_cast<int>(snapshot.target_sim_fps > 0 ? snapshot.target_sim_fps : 100),
                           static_cast<int>(cal.gfps));

        const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
        ImVec2 pill_sz{};
        if (snapshot.saving_in_progress) {
            drawStatusPill(ImGui::GetWindowDrawList(),
                           pill_pos,
                           "保存进行中…",
                           palette.col_warning,
                           palette,
                           scale,
                           &pill_sz);
        } else if (snapshot.ui_takeover_active) {
            drawStatusPill(ImGui::GetWindowDrawList(),
                           pill_pos,
                           "全屏现代接管已激活",
                           palette.col_healthy,
                           palette,
                           scale,
                           &pill_sz);
        } else {
            drawStatusPill(ImGui::GetWindowDrawList(),
                           pill_pos,
                           "原版透传兼容模式",
                           palette.col_info,
                           palette,
                           scale,
                           &pill_sz);
        }
        ImGui::Dummy(pill_sz);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const ImVec2 btn_sz(-1.0f, 34.0f * scale);

        // 1) 继续游戏 [Esc]
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(palette.healthy.x * 0.28f + palette.bg_panel.x * 0.72f,
                                     palette.healthy.y * 0.28f + palette.bg_panel.y * 0.72f,
                                     palette.healthy.z * 0.28f + palette.bg_panel.z * 0.72f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
        if (ImGui::Button("继续游戏 [Esc]", btn_sz)) {
            setSystemMenuOpen(false);
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();

        // 保存进行中提示与防重复点击禁用
        if (snapshot.saving_in_progress) {
            ImGui::TextColored(palette.warning, "保存进行中…请等待当前存档写入完成");
        }
        ImGui::BeginDisabled(snapshot.saving_in_progress);

        // 2) 保存当前进度
        if (ImGui::Button("保存当前进度", btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndContinue, out_commands);
        }
        ImGui::Spacing();

        // 3) 保存并返回标题
        if (ImGui::Button("保存并返回标题", btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndReturnToTitle, out_commands);
        }
        ImGui::Spacing();

        // 4) 保存并退出游戏
        ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        if (ImGui::Button("保存并退出游戏", btn_sz)) {
            emitTriggerSystemSave(SystemSaveAction::SaveAndQuitGame, out_commands);
        }
        ImGui::PopStyleColor();

        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // 5) 界面、缩放与热键设置
        if (ImGui::Button("界面、缩放与热键设置", btn_sz)) {
            setSystemMenuOpen(false);
            setSettingsOpen(true);
        }

        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        drawCarvedPanelDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), palette, scale, true);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

} // namespace modern_ui
