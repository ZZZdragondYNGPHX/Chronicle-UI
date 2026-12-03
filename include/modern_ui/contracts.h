#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "modern_ui/phase7_construction_contracts.h"
#include "modern_ui/phase8_zones_inspector_contracts.h"
#include "modern_ui/phase9_civic_trade_contracts.h"
#include "modern_ui/phase10_lifecycle_contracts.h"

struct SDL_Window;
struct SDL_Renderer;
union SDL_Event;

namespace modern_ui {

enum class ThemeId : uint8_t { AgedParchment = 0 };

enum class UiLanguage : uint8_t {
    Auto = 0, // 检测到 DFCN 或系统中文环境时使用 zh_CN，否则 en_US
    ZhCn = 1,
    EnUs = 2,
};

enum class GlossaryMode : uint8_t {
    GlossaryLookup = 0,  // 词表译名优先（内置基础词表 + 自动挂载 DFCN 3811193379 词库 + 用户自定义词表，未命中回退原文）
    Original = 1,        // 游戏内动态专有名词保持英文/转写原文
};

enum class AlertSeverity : uint8_t {
    Info = 0,
    Warning = 1,
    Crisis = 2,
};

enum class TakeoverScope : uint8_t {
    None = 0,            // 未接管页面（或已开启 legacy-passthrough 调试透传）
    Fortress = 1,        // 要塞模式全状态接管（viewscreen_dwarfmodest 及其全部子状态/保存态）
    SystemLifecycle = 2, // 标题/读档/出发准备流现代接管
};

enum class SystemSaveAction : uint8_t {
    SaveAndContinue = 0,      // 保存进度并继续游玩
    SaveAndReturnToTitle = 1, // 保存进度并返回标题画面
    SaveAndQuitGame = 2,      // 保存进度并退出游戏进程
};

inline constexpr size_t kUnitLaborCount = 94;
inline constexpr size_t kValidLaborCount = 82;

enum class WorkDetailMode : uint8_t {
    Everybody = 1,    // 全员执行 (EverybodyDoesThis)
    Nobody = 2,       // 全员禁用 (NobodyDoesThis)
    OnlySelected = 3, // 仅选中成员执行 (OnlySelectedDoesThis)
};

struct WorldCoord {
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;

    bool valid() const noexcept {
        return x > -30000 && y > -30000 && z > -30000;
    }
};

enum class HotkeyAction : uint8_t {
    ToggleHud = 0,
    ToggleGlossary = 1,
    ToggleLabor = 2,
    ToggleOrders = 3,
    ToggleMilitary = 4,
    ToggleOverlay = 5,
};

inline constexpr size_t kHotkeyActionCount = 6;

inline constexpr std::array<HotkeyAction, kHotkeyActionCount> kAllHotkeyActions = {
    HotkeyAction::ToggleHud,
    HotkeyAction::ToggleGlossary,
    HotkeyAction::ToggleLabor,
    HotkeyAction::ToggleOrders,
    HotkeyAction::ToggleMilitary,
    HotkeyAction::ToggleOverlay,
};

struct HotkeyBindings {
    std::string toggle_hud = "F10";
    std::string toggle_glossary = "F9";
    std::string toggle_labor = "Ctrl+1";
    std::string toggle_orders = "Ctrl+2";
    std::string toggle_military = "Ctrl+3";
    std::string toggle_overlay = "Ctrl+4";

    const std::string& get(HotkeyAction action) const noexcept {
        switch (action) {
            case HotkeyAction::ToggleHud: return toggle_hud;
            case HotkeyAction::ToggleGlossary: return toggle_glossary;
            case HotkeyAction::ToggleLabor: return toggle_labor;
            case HotkeyAction::ToggleOrders: return toggle_orders;
            case HotkeyAction::ToggleMilitary: return toggle_military;
            case HotkeyAction::ToggleOverlay: return toggle_overlay;
        }
        return toggle_hud;
    }

    std::string& mutableGet(HotkeyAction action) noexcept {
        switch (action) {
            case HotkeyAction::ToggleHud: return toggle_hud;
            case HotkeyAction::ToggleGlossary: return toggle_glossary;
            case HotkeyAction::ToggleLabor: return toggle_labor;
            case HotkeyAction::ToggleOrders: return toggle_orders;
            case HotkeyAction::ToggleMilitary: return toggle_military;
            case HotkeyAction::ToggleOverlay: return toggle_overlay;
        }
        return toggle_hud;
    }

    bool operator==(const HotkeyBindings&) const noexcept = default;
};

constexpr const char* hotkeyActionKey(HotkeyAction action) noexcept {
    switch (action) {
        case HotkeyAction::ToggleHud: return "toggle_hud";
        case HotkeyAction::ToggleGlossary: return "toggle_glossary";
        case HotkeyAction::ToggleLabor: return "toggle_labor";
        case HotkeyAction::ToggleOrders: return "toggle_orders";
        case HotkeyAction::ToggleMilitary: return "toggle_military";
        case HotkeyAction::ToggleOverlay: return "toggle_overlay";
    }
    return "toggle_hud";
}

inline bool parseHotkeyActionKey(std::string_view key, HotkeyAction& out) noexcept {
    for (HotkeyAction action : kAllHotkeyActions) {
        if (key == hotkeyActionKey(action)) {
            out = action;
            return true;
        }
    }
    return false;
}

inline bool isFunctionKeyChord(std::string_view canonical_chord) noexcept {
    if (canonical_chord.empty()) {
        return false;
    }
    const size_t plus = canonical_chord.rfind('+');
    const std::string_view base = (plus == std::string_view::npos)
        ? canonical_chord
        : canonical_chord.substr(plus + 1);
    if (base.size() == 2 && base[0] == 'F' && base[1] >= '1' && base[1] <= '9') {
        return true;
    }
    return base == "F10" || base == "F11" || base == "F12";
}

inline bool normalizeHotkeyChord(std::string_view raw,
                                 std::string& out_canonical,
                                 std::string& out_error) {
    out_canonical.clear();
    out_error.clear();
    if (raw.empty()) {
        return true;
    }

    auto trimAscii = [](std::string_view sv) noexcept {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
            sv.remove_suffix(1);
        }
        return sv;
    };
    auto toLowerAscii = [](std::string_view sv) {
        std::string s(sv);
        for (char& ch : s) {
            if (ch >= 'A' && ch <= 'Z') {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        return s;
    };

    std::vector<std::string> tokens;
    size_t start = 0;
    while (true) {
        const size_t pos = raw.find('+', start);
        const std::string_view part = (pos == std::string_view::npos)
            ? raw.substr(start)
            : raw.substr(start, pos - start);
        const std::string_view trimmed = trimAscii(part);
        if (trimmed.empty()) {
            out_error = "Invalid empty hotkey token";
            return false;
        }
        tokens.push_back(toLowerAscii(trimmed));
        if (pos == std::string_view::npos) {
            break;
        }
        start = pos + 1;
    }

    bool has_ctrl = false;
    bool has_alt = false;
    bool has_shift = false;
    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        const std::string& mod = tokens[i];
        if (mod == "ctrl" || mod == "control") {
            if (has_ctrl) {
                out_error = "Duplicate Ctrl modifier";
                return false;
            }
            has_ctrl = true;
        } else if (mod == "alt") {
            if (has_alt) {
                out_error = "Duplicate Alt modifier";
                return false;
            }
            has_alt = true;
        } else if (mod == "shift") {
            if (has_shift) {
                out_error = "Duplicate Shift modifier";
                return false;
            }
            has_shift = true;
        } else if (mod == "super" || mod == "gui" || mod == "win" || mod == "meta") {
            out_error = "Super/Win modifier is not supported";
            return false;
        } else {
            out_error = "Unknown hotkey modifier: " + mod;
            return false;
        }
    }

    const std::string& key = tokens.back();
    if (key == "esc" || key == "escape") {
        out_error = "Escape is reserved for closing panels and menus";
        return false;
    }
    if (key == "backspace" || key == "delete" || key == "del" ||
        key == "enter" || key == "return" || key == "tab" || key == "space" ||
        key == "ctrl" || key == "control" || key == "alt" || key == "shift" ||
        key == "super" || key == "gui" || key == "win" || key == "meta") {
        out_error = "Unsupported or reserved base key: " + key;
        return false;
    }

    std::string base;
    bool is_fn_key = false;
    if (key.size() >= 2 && key.size() <= 3 && key[0] == 'f') {
        int fn_num = 0;
        bool digits_ok = true;
        for (size_t i = 1; i < key.size(); ++i) {
            if (key[i] < '0' || key[i] > '9') {
                digits_ok = false;
                break;
            }
            fn_num = fn_num * 10 + (key[i] - '0');
        }
        if (digits_ok && fn_num >= 1 && fn_num <= 12) {
            is_fn_key = true;
            base = "F" + std::to_string(fn_num);
        }
    }

    if (is_fn_key) {
        if (has_shift && (base == "F1" || base == "F5" || base == "F6" || base == "F8")) {
            out_error = "Reserved for DFCN hotkey (Shift+" + base + ")";
            return false;
        }
    } else if (key.size() == 1 && ((key[0] >= 'a' && key[0] <= 'z') || (key[0] >= '0' && key[0] <= '9'))) {
        if (!has_ctrl && !has_alt) {
            out_error = "Letter and digit hotkeys require Ctrl or Alt modifier";
            return false;
        }
        const char ch = (key[0] >= 'a' && key[0] <= 'z')
            ? static_cast<char>(key[0] - 'a' + 'A')
            : key[0];
        base.assign(1, ch);
    } else {
        out_error = "Unsupported hotkey key: " + key;
        return false;
    }

    std::string canonical;
    if (has_ctrl) {
        canonical += "Ctrl+";
    }
    if (has_alt) {
        canonical += "Alt+";
    }
    if (has_shift) {
        canonical += "Shift+";
    }
    canonical += base;
    out_canonical = std::move(canonical);
    return true;
}

inline bool normalizeAndValidateHotkeys(HotkeyBindings& bindings, std::string& out_error) {
    out_error.clear();
    HotkeyBindings normalized;
    for (HotkeyAction action : kAllHotkeyActions) {
        std::string canonical;
        std::string err;
        if (!normalizeHotkeyChord(bindings.get(action), canonical, err)) {
            out_error = std::string(hotkeyActionKey(action)) + ": " + err;
            return false;
        }
        normalized.mutableGet(action) = std::move(canonical);
    }
    for (size_t i = 0; i < kHotkeyActionCount; ++i) {
        const std::string& lhs = normalized.get(kAllHotkeyActions[i]);
        if (lhs.empty()) {
            continue;
        }
        for (size_t j = i + 1; j < kHotkeyActionCount; ++j) {
            const std::string& rhs = normalized.get(kAllHotkeyActions[j]);
            if (lhs == rhs) {
                out_error = "Duplicate hotkey binding '" + lhs + "' between " +
                            hotkeyActionKey(kAllHotkeyActions[i]) + " and " +
                            hotkeyActionKey(kAllHotkeyActions[j]);
                return false;
            }
        }
    }
    bindings = std::move(normalized);
    return true;
}

inline bool validateHotkeyBindings(const HotkeyBindings& bindings, std::string& out_error) {
    HotkeyBindings copy = bindings;
    return normalizeAndValidateHotkeys(copy, out_error) && (copy == bindings);
}

struct ModConfig {
    ThemeId theme = ThemeId::AgedParchment;
    GlossaryMode glossary_mode = GlossaryMode::GlossaryLookup;
    UiLanguage ui_language = UiLanguage::Auto;
    float ui_scale = 1.0f;
    bool hud_visible = true;
    bool compact_icon_dock = false;
    bool minimap_visible = true;
    std::string custom_font_path;
    std::string custom_glossary_path;
    HotkeyBindings hotkeys;
};

struct LocalizationStatus {
    UiLanguage resolved_ui_language = UiLanguage::ZhCn;
    size_t dfcn_templates = 0;
    bool dfcn_detected = false;
    std::string dfcn_runtime_dir;
    size_t builtin_entries = 0;
    size_t dfcn_entries = 0;
    size_t user_entries = 0;
    std::string active_font_path;
};

struct StressSummary {
    int32_t crisis_count = 0;   // 濒临崩溃 / 狂暴高危
    int32_t high_count = 0;     // 高压紧绷
    int32_t neutral_count = 0;  // 平稳正常
    int32_t happy_count = 0;    // 愉悦振奋
};

struct SurvivalMetrics {
    int32_t citizens = 0;
    int32_t children = 0;
    int32_t visitors = 0;
    int32_t pets_livestock = 0;
    int32_t drinks = 0;
    int32_t food = 0;
    int32_t logs = 0;
    int32_t fuel_coal = 0;
    int32_t free_beds = 0;
    int32_t wounded_citizens = 0;
};

struct CalendarState {
    int32_t year = 0;
    int32_t month = 0;            // 0..11
    int32_t day = 1;              // 1..28
    float season_progress = 0.0f; // 0.0..1.0
    std::string season_key;       // "spring" | "summer" | "autumn" | "winter"
    bool paused = false;
    int32_t fps = 0;
    int32_t gfps = 0;
};

struct ViewportState {
    int32_t window_x = 0;
    int32_t window_y = 0;
    int32_t window_z = 0;
    int32_t viewport_zoom_factor = 128;
    int32_t origin_x = 0;
    int32_t origin_y = 0;
    int32_t map_dim_x = 0;
    int32_t map_dim_y = 0;
    int32_t logical_w = 1024;
    int32_t logical_h = 768;
};

struct AlertItem {
    int32_t report_id = -1;
    int32_t report_type = 0;
    AlertSeverity severity = AlertSeverity::Info;
    int32_t repeat_count = 1;
    int32_t year = 0;
    int32_t time = 0;
    std::string raw_text;
    WorldCoord pos;
};

struct SkillBadge {
    std::string raw_skill_name;
    int32_t rating = 0;
};

struct SelectedUnitCard {
    bool present = false;
    int32_t unit_id = -1;
    std::string display_name;
    std::string raw_profession;
    std::string current_job;
    int32_t stress = 0;
    uint8_t stress_tier = 1; // 0=愉悦, 1=平稳, 2=高压, 3=崩溃高危
    bool hungry = false;
    bool thirsty = false;
    bool drowsy = false;
    bool injured = false;
    WorldCoord pos;
    std::vector<SkillBadge> top_skills;
    std::string race_name;
    int8_t sex = -1; // 0=雌, 1=雄, -1=未知
    bool is_animal = false;
    int32_t age_years = 30;
};

struct SelectedBuildingCard {
    bool present = false;
    int32_t building_id = -1;
    std::string raw_name;
    std::string raw_type_name;
    int32_t active_jobs = 0;
    bool suspended = false;
    bool is_track_stop = false;
    int32_t track_stop_friction = 50000;
    TrackDumpDir track_stop_dump = TrackDumpDir::None;
    WorldCoord pos;
};

struct TelemetryMetrics {
    double last_snapshot_us = 0.0;
    double last_render_us = 0.0;
    uint64_t snapshot_seq = 0;
    uint64_t rendered_frames = 0;
    bool legacy_passthrough = false;
    bool vanilla_tiles_suppressed = false;
    uint64_t suppressed_ui_frames = 0;
    uint64_t world_canvas_frames = 0;
};

struct LaborDefInfo {
    int32_t labor_id = -1;       // 0..93（过滤 76 与 83..93 共 12 个 UNUSED_* 保留槽后精确 82 项）
    std::string key;             // ENUM_KEY_STR(unit_labor, l)，如 "MINE"、"CARPENTER"
    std::string caption;         // ENUM_ATTR(unit_labor, caption, l)，如 "Mining"、"Carpentry"
    std::string category_key;    // ENUM_KEY_STR(unit_labor_category, cat)；MINE(0) 归一为 "Mining"
    int32_t skill_id = -1;       // 关联 df::job_skill，无技能工种为 -1
    std::string skill_key;       // ENUM_KEY_STR(job_skill, skill)，无技能工种为空串
    bool requires_tool = false;  // MINE(0) / CUTWOOD(10) / HUNT(44) 为 true
};

struct WorkDetailSnapshot {
    int32_t index = -1;              // 在 plotinfo->labor_info.work_details 中的当前下标
    std::string raw_name;            // 原始 CP437 组名（供写回命令精确核验）
    std::string display_name;        // UTF-8 转换后展示组名
    int32_t icon = -1;               // df::work_detail_icon_type
    WorkDetailMode mode = WorkDetailMode::Everybody;
    bool no_modify = false;          // 原版内置组不可改结构/不可删标志
    bool cannot_be_everybody = false;// 矿工/樵夫/猎人等禁止设为 Everybody
    bool is_autolabor_managed = false;  // 组名以 "auto:" 开头（DFHack labormanager 托管）
    bool is_modern_ui_managed = false;  // 组名以 "chronicle-ui:"（兼容旧 "modern-ui:"）开头（专家矩阵单工种持久化组）
    std::array<bool, kUnitLaborCount> allowed_labors{};
    std::vector<int32_t> assigned_unit_ids; // 升序排列的成员 unit_id 列表
};

struct CitizenLaborRow {
    int32_t unit_id = -1;
    std::string display_name;
    std::string nickname;
    std::string raw_profession;
    std::string current_job;
    bool is_idle = true;
    WorldCoord pos;
    int32_t stress = 0;
    uint8_t stress_tier = 1;         // 0=愉悦, 1=平稳, 2=高压, 3=崩溃高危
    bool only_do_assigned_jobs = false; // u->flags4.bits.only_do_assigned_jobs
    bool in_military = false;
    // 医院岗位覆写位掩码：bit0=DIAGNOSE(18), bit1=SURGERY(19), bit2=BONE_SETTING(20)
    uint8_t medical_occupation_locks = 0;
    bool injured = false;
    bool hungry = false;
    bool thirsty = false;
    bool drowsy = false;
    int32_t top_skill_rating = -1;
    std::string top_skill_key;
    std::array<bool, kUnitLaborCount> active_labors{};
    // -1 = 未习得或无对应技能；0 = Dabbling(初涉)，1..14 = 学徒至大师，15+ = Legendary(传奇)
    std::array<int16_t, kUnitLaborCount> labor_skill_ratings{};
};

struct LaborMatrixSnapshot {
    uint64_t labor_generation = 0;
    double last_labor_collect_us = 0.0;
    bool automatic_professions_disabled = false; // game->external_flag.bits.automatic_professions_disabled
    bool autolabor_active = false;               // automatic_professions_disabled 或存在 "auto:" 托管组
    bool children_do_chores = false;
    int32_t assignable_adult_count = 0;
    int32_t child_count = 0;
    std::vector<LaborDefInfo> valid_labors;      // 精确 82 项有效工种
    std::vector<WorkDetailSnapshot> work_details;
    std::vector<CitizenLaborRow> citizens;       // 可分配职责的本要塞成年市民
};

// ============================================================================
// Phase 3 — M3 工单与车间流水线看板 (Work Orders & Pipeline Diagnostics)
// ============================================================================

enum class OrderBoardState : uint8_t {
    Unvalidated = 0,      // 未审批（缺少管理员或待办公桌核验）
    WaitingCondition = 1, // 等待条件（等待库存阈值、前置工单依赖或下一周期）
    Blocked = 2,          // 生产受阻（缺车间、车间技能门槛拦截、无人开启工种、任务挂起或缺原料）
    Queued = 3,           // 排队待派（已激活且无硬阻塞，等待空闲车间接单）
    Executing = 4,        // 执行中（已有车间关联任务正在制作）
};

enum class OrderBlockerKind : uint8_t {
    None = 0,
    MissingManager = 1,         // 未任命管理员或管理员缺少办公桌椅
    MissingWorkshop = 2,        // 未建造对应完工车间/熔炉，或绑定车间已失效
    WorkshopProfileBlocked = 3, // 同类车间被技能上下限、指定工人名单或禁接通用单拦截
    NoAssignedLaborer = 4,      // 无成年市民开启该工单所需劳动工种
    JobsSuspended = 5,          // 关联车间任务已被挂起
    MissingReagent = 6,         // 关键原料/燃料/空容器库存不足
};

// 与 df::workquota_frequency_type 枚举值保持一致
enum class OrderFrequency : uint8_t {
    OneTime = 0,
    Daily = 1,
    Monthly = 2,
    Seasonally = 3,
    Yearly = 4,
};

enum class OrderQuickTemplate : uint8_t {
    BrewDrinksFromPlants = 0, // 植物酿酒维持库存 (BREW_DRINK_FROM_PLANT)
    PrepareLavishMeals = 1,   // 丰盛熟食维持库存 (PrepareMeal, 4食材)
    MakeCharcoal = 2,         // 烧制木炭维持库存 (MakeCharcoal)
    ConstructWoodenBeds = 3,  // 木床维持库存 (ConstructBed, wood)
    ConstructWoodenBins = 4,  // 木储物箱维持库存 (ConstructBin, wood)
    MakeWoodenBarrels = 5,    // 木桶维持库存 (MakeBarrel, wood)
    ConstructRockBlocks = 6,  // 石砖维持库存 (ConstructBlocks, inorganic)
};

struct OrderItemConditionView {
    std::string summary;        // 结构化条件可读描述（如 "DRINK <= 150"、"WOOD >= 10"）
    std::string compare_key;    // "AtLeast" | "AtMost" | "GreaterThan" | "LessThan" | "Exactly" | "Not"
    std::string item_key;       // 目标物品/反应类别键（供前端词表翻译展示）
    std::string material_key;   // 目标材质键（为空表示不限材质）
    int32_t compare_val = 0;
    int32_t current_stock = -1; // -1 表示未做精确计数；>=0 为当前可用数量
    bool satisfied_hint = true; // 基于当前快照的满足态提示
};

struct OrderDependencyView {
    int32_t target_order_id = -1;
    std::string target_title;
    bool require_completed = false; // true=Completed, false=Activated
    bool satisfied = false;         // manager_order_condition_order::flags.bits.satisfied
};

struct WorkshopOptionInfo {
    int32_t building_id = -1;
    std::string display_name;
    std::string raw_type_key;
    WorldCoord pos;
    int32_t min_skill_level = 0;
    int32_t max_skill_level = 3000;
    int32_t permitted_worker_count = 0;
    bool block_general_orders = false;
};

struct WorkOrderCard {
    int32_t order_id = -1;
    int32_t queue_index = -1; // 在 world->manager_orders.all 中的当前下标
    std::string title;        // DFHack::Job::getManagerOrderName 转换后的 UTF-8 标题
    std::string raw_job_key;  // ENUM_KEY_STR(job_type, order->job_type)
    std::string reaction_name;
    int16_t amount_left = 0;
    int16_t amount_total = 0;
    OrderFrequency frequency = OrderFrequency::OneTime;
    bool validated = false;
    bool active = false;
    int32_t workshop_id = -1; // -1 表示任意同类车间
    std::string workshop_name;
    WorldCoord workshop_pos;
    int32_t max_workshops = 0; // 0 表示不限并发车间数
    int32_t active_job_count = 0;
    int32_t suspended_job_count = 0;
    OrderBoardState board_state = OrderBoardState::Unvalidated;
    OrderBlockerKind blocker_kind = OrderBlockerKind::None;
    std::string blocker_reason; // 直白中文根因诊断摘要
    std::vector<int32_t> compatible_workshop_ids; // 可合法绑定本工单的同类完工车间 ID 列表
    std::vector<OrderItemConditionView> item_conditions;
    std::vector<OrderDependencyView> order_dependencies;
};

struct WorkOrdersSnapshot {
    uint64_t orders_generation = 0;
    double last_orders_collect_us = 0.0;
    bool has_appointed_manager = false;
    bool manager_has_office = false;
    std::string manager_name;
    int32_t total_orders = 0;
    int32_t executing_count = 0;
    int32_t queued_count = 0;
    int32_t blocked_count = 0;
    int32_t waiting_count = 0;
    int32_t unvalidated_count = 0;
    std::vector<WorkshopOptionInfo> workshops;
    std::vector<WorkOrderCard> orders;
};

// ============================================================================
// Phase 3 — M4 军团、12月排班涂刷与装备缺口矩阵 (Squads, Regime & Equipment)
// ============================================================================

inline constexpr size_t kSquadMonthCount = 12;
inline constexpr size_t kEquipSlotCount = 10;

enum class ScheduleDutyType : uint8_t {
    OffDuty = 0,      // 休整待命（无月度命令，便装 Civilian，自由作息）
    Train = 1,        // 兵营训练（squad_order_trainst，着军装 Regular）
    DefendBurrow = 2, // 驻守防区（squad_order_defend_burrowsst，着军装 Regular）
    PatrolRoute = 3,  // 路线巡逻（squad_order_patrol_routest，着军装 Regular）
    ReadyStandby = 4, // 战备执勤（无固定场地命令，着军装 Regular + 兵营待命作息）
    CustomOther = 5,  // 原版其它复合月度命令（只读展示，涂刷时可覆盖）
};

enum class EquipSlotKind : uint8_t {
    Weapon = 0,   // uniform_category::weapon (6)
    Shield = 1,   // uniform_category::shield (5)
    Helm = 2,     // uniform_category::head   (1)
    Armor = 3,    // uniform_category::body   (0)
    Pants = 4,    // uniform_category::pants  (2)
    Gloves = 5,   // uniform_category::gloves (3)
    Shoes = 6,    // uniform_category::shoes  (4)
    Quiver = 7,   // squad_position_equipmentst::quiver
    Backpack = 8, // squad_position_equipmentst::backpack
    Flask = 9,    // squad_position_equipmentst::flask
};

enum class EquipSlotState : uint8_t {
    Unspecified = 0,     // 未要求该槽位
    Equipped = 1,        // 绿色：已分配且全部穿戴/持握在身
    AssignedPending = 2, // 琥珀：已分配具体装备，但士兵尚未拾取穿戴
    Missing = 3,         // 红色：有制服/补给要求但缺少可分配装备（缺货）
};

struct BurrowOptionInfo {
    int32_t burrow_id = -1;
    std::string display_name;
};

struct PatrolRouteOptionInfo {
    int32_t route_id = -1;
    std::string display_name;
};

struct SquadMonthCell {
    ScheduleDutyType duty = ScheduleDutyType::OffDuty;
    int32_t min_count = 0;
    int32_t primary_target_id = -1; // DefendBurrow 对应 burrow_id；PatrolRoute 对应 route_id
    bool wear_uniform_always = false;
    int32_t sleep_mode = 0;
    std::string summary;
};

struct EquipSlotDiag {
    EquipSlotKind slot = EquipSlotKind::Weapon;
    EquipSlotState state = EquipSlotState::Unspecified;
    int32_t required_count = 0;
    int32_t assigned_count = 0;
    int32_t worn_count = 0;
    int32_t missing_count = 0;
    bool craftable = false;      // 是否可自动映射为合法原版制造工单
    std::string spec_summary;    // 装备策略描述（如 "铁制战斧"、"任意金属胸甲"、"皮制水壶"）
    std::string item_summary;    // 已穿戴/待拾取物品名或缺口提示
    WorldCoord pending_item_pos; // 待拾取物品所在坐标（有效时可点击聚焦）
};

struct SoldierEquipRow {
    int32_t position_index = -1;
    int32_t histfig_id = -1;
    int32_t unit_id = -1;
    std::string display_name;
    std::string current_job;
    WorldCoord pos;
    uint8_t stress_tier = 1;
    bool off_site_or_missing = false;
    std::array<EquipSlotDiag, kEquipSlotCount> slots{};
};

struct SquadAmmoSummary {
    int32_t spec_count = 0;
    int32_t total_quota = 0;
    int32_t total_assigned = 0;
    int32_t total_missing = 0;
    bool craftable = false;
    std::string summary;
};

struct SquadSnapshot {
    int32_t squad_id = -1;
    std::string display_name;
    int32_t cur_routine_idx = 0;
    int32_t filled_positions = 0;
    int32_t total_positions = 0;
    int32_t equipped_slots = 0;
    int32_t pending_pickup_slots = 0;
    int32_t missing_slots = 0;
    int32_t craftable_missing_items = 0;
    // 与 MilitarySnapshot::routine_names 等长，每个班次含 12 个月排班单元
    std::vector<std::array<SquadMonthCell, kSquadMonthCount>> routine_months;
    std::vector<SoldierEquipRow> soldiers;
    SquadAmmoSummary ammo;
};

struct MilitarySnapshot {
    uint64_t military_generation = 0;
    double last_military_collect_us = 0.0;
    int32_t fortress_group_id = -1;  // plotinfo->group_id
    int32_t total_world_squads = 0;  // world->squads.all 总数（含外部文明）
    std::vector<std::string> routine_names;
    std::vector<BurrowOptionInfo> burrows;
    std::vector<PatrolRouteOptionInfo> patrol_routes;
    // 严格仅包含 squad->entity_id == plotinfo->group_id 的本要塞军团
    std::vector<SquadSnapshot> squads;
};

// ============================================================================
// Phase 4 — M5 空间区域叠层与物流供应链矢量连线 (Spatial Zones, Stockpiles & Flow)
// ============================================================================

struct TileRowSpan {
    int32_t y = 0;
    int32_t x1 = 0; // 含端点 [x1, x2]
    int32_t x2 = 0;
};

struct StockpileOverlayItem {
    int32_t building_id = -1;
    int32_t stockpile_number = -1;
    std::string display_name;         // UTF-8 储藏区展示名（无自定义名时为 Stockpile #N）
    std::string primary_category_key; // 主启用类别键（如 "food"、"bars_blocks"、"furniture"、"mixed"、"empty"）
    int32_t z = -30000;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;
    WorldCoord center;
    std::vector<TileRowSpan> spans;   // 依据 room.extents 合并后的精确有效格水平区间（剔除挖空擦除格）
    int32_t total_tiles = 0;          // 有效储藏区总格数
    int32_t occupied_tiles = 0;       // 当前地面存在可用物品的有效格数
    int32_t barrel_count = 0;         // 已分配木桶/大陶罐数
    int32_t max_barrels = 0;
    int32_t bin_count = 0;            // 已分配储物箱数
    int32_t max_bins = 0;
    int32_t wheelbarrow_count = 0;    // 已分配独轮车数
    int32_t max_wheelbarrows = 0;
    bool use_links_only = false;      // stockpile_flag.bits.use_links_only
    // 开启 use_links_only 且无上游储藏区/车间输入、无 give 模式货运站、无完工 use_dump 轨道站落点时为 true
    bool isolated_links_only_warning = false;
};

struct HospitalSupplyItem {
    int32_t current = 0;    // 原始精确存量（线 15000/轴、布 10000/匹、石膏粉/肥皂 150/份、其余 1/件）
    int32_t desired = 0;    // 原始精确目标量（current >= desired 即达标，杜绝进位误判）
    int32_t unit_scale = 1; // 展示折算基数（1 / 150 / 10000 / 15000）
};

struct HospitalSummary {
    int32_t location_id = -1;
    std::string display_name;
    int32_t beds = 0;             // 已完工 Bed 数量
    int32_t tables = 0;           // 已完工 Table（手术台）数量
    int32_t traction_benches = 0; // 已完工 TractionBench（牵引床）数量
    int32_t containers = 0;       // 已完工 Box（医疗箱/袋）数量
    HospitalSupplyItem splints;   // unit_scale = 1
    HospitalSupplyItem thread;    // unit_scale = 15000
    HospitalSupplyItem cloth;     // unit_scale = 10000
    HospitalSupplyItem crutches;  // unit_scale = 1
    HospitalSupplyItem powder;    // unit_scale = 150
    HospitalSupplyItem buckets;   // unit_scale = 1
    HospitalSupplyItem soap;      // unit_scale = 150
};

struct CivzoneOverlayItem {
    int32_t building_id = -1;
    int32_t zone_num = -1;
    int32_t location_id = -1;
    std::string display_name;
    std::string zone_type_key;        // ENUM_KEY_STR(civzone_type, zone->type)
    std::string location_type_key;    // 关联场所类型键（如 "HOSPITAL"、"INN_TAVERN"、"TEMPLE"、"LIBRARY"、"GUILDHALL"）
    bool active = true;               // spec_sub_flag.bits.active
    int32_t z = -30000;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;
    WorldCoord center;
    std::vector<TileRowSpan> spans;   // 依据 room.extents 合并后的精确有效格水平区间
    int32_t total_tiles = 0;
    std::string owner_name;           // 归属市民姓名（卧室/办公室/墓室等）
    int32_t assigned_unit_count = 0;  // 牧场/训练区等指派生物/单位数
    int32_t room_furniture_count = 0; // contained_buildings 内已完工建筑数
    bool is_hospital = false;
    HospitalSummary hospital;
};

enum class SupplyLinkKind : uint8_t {
    PileToPile = 0,     // 储藏区 -> 储藏区
    PileToWorkshop = 1, // 储藏区 -> 车间/熔炉
    WorkshopToPile = 2, // 车间/熔炉 -> 储藏区
    HaulingGive = 3,    // 货运路线站点 -> 储藏区 (give)
    HaulingTake = 4,    // 储藏区 -> 货运路线站点 (take)
    TrackStopDump = 5,  // 矿车轨道站倾倒 (use_dump) -> 落点储藏区
};

struct SupplyLinkEdge {
    int32_t from_id = -1;
    int32_t to_id = -1;
    WorldCoord from_pos;
    WorldCoord to_pos;
    std::string from_name;
    std::string to_name;
    SupplyLinkKind kind = SupplyLinkKind::PileToPile;
    int32_t delta_z = 0; // to_pos.z - from_pos.z（非 0 时渲染跨 Z 层跳转徽章）
};

struct OverlaySnapshot {
    uint64_t overlay_generation = 0;
    double last_overlay_collect_us = 0.0;
    int32_t isolated_stockpile_count = 0;
    int32_t hospital_zone_count = 0;
    std::vector<StockpileOverlayItem> stockpiles;
    std::vector<CivzoneOverlayItem> zones;
    std::vector<SupplyLinkEdge> links;
};

struct MinimapSnapshot {
    uint64_t generation = 0;
    int32_t z = -30000;
    int32_t map_size_x = 0;
    int32_t map_size_y = 0;
    int32_t width = 0;   // 下采样宽度 (<= 128)
    int32_t height = 0;  // 下采样高度 (<= 128)
    // width * height * 4 字节 RGBA8888 像素数据（行主序，原点左上）
    std::vector<uint8_t> rgba;
};

struct FortressSnapshot {
    uint64_t sequence = 0;
    bool world_loaded = false;
    bool map_loaded = false;
    bool in_dwarfmode_default = false;
    bool in_fortress_mode = false;
    TakeoverScope takeover_scope = TakeoverScope::None;
    bool ui_takeover_active = false;
    bool native_popup_active = false;
    bool show_world_canvas = true;
    bool saving_in_progress = false;
    std::string fortress_name;
    std::string fortress_translated_name;
    std::string focus_string;
    SurvivalMetrics survival;
    StressSummary stress;
    CalendarState calendar;
    ViewportState viewport;
    int32_t map_size_x = 0;
    int32_t map_size_y = 0;
    int32_t map_size_z = 0;
    int32_t target_sim_fps = 100;
    WorldCoord selected_map_coord;
    std::string selected_tile_summary;
    std::vector<AlertItem> alerts;
    SelectedUnitCard selected_unit;
    SelectedBuildingCard selected_building;
    std::shared_ptr<const LaborMatrixSnapshot> labor;
    std::shared_ptr<const WorkOrdersSnapshot> orders;
    std::shared_ptr<const MilitarySnapshot> military;
    std::shared_ptr<const OverlaySnapshot> overlay;
    std::shared_ptr<const MinimapSnapshot> minimap;
    std::shared_ptr<const Phase7ConstructionSnapshot> construction;
    std::shared_ptr<const Phase8ZonesBurrowsSnapshot> zones_burrows;
    std::shared_ptr<const Phase8UnitInspectorSnapshot> unit_inspector;
    std::shared_ptr<const Phase8BuildingInspectorSnapshot> building_inspector;
    std::shared_ptr<const Phase8StocksKitchenSnapshot> stocks_kitchen;
    std::shared_ptr<const Phase9NoblesSnapshot> nobles;
    std::shared_ptr<const Phase9TradeSnapshot> trade;
    std::shared_ptr<const Phase9DiplomacySnapshot> diplomacy;
    std::shared_ptr<const Phase9MissionsSnapshot> missions;
    std::shared_ptr<const Phase9JusticeSnapshot> justice;
    std::shared_ptr<const Phase9LogsArtifactsSnapshot> logs_artifacts;
    std::shared_ptr<const Phase10LifecycleSnapshot> lifecycle;
    double snapshot_collect_us = 0.0;
};

enum class CommandType : uint8_t {
    TogglePause = 0,
    SetPause = 1,
    FocusCoord = 2,
    SaveConfig = 3,
    SetWorkDetailMembership = 4, // 维护 work_detail.assigned_units 并对受影响市民调 setAutomaticProfessions
    SetWorkDetailMode = 5,       // 切换 work_detail.flags.bits.mode 并遍历全体市民调 setAutomaticProfessions
    SetUnitOnlyAssignedJobs = 6, // 切换 u->flags4.bits.only_do_assigned_jobs 并对受影响市民调 setAutomaticProfessions
    SetExpertLabor = 7,          // 专家82项精细工种修改：维护/拆分 work_details + setAutomaticProfessions 持久化
    SetChildrenDoChores = 8,     // 切换 plotinfo->labor_info.flags.bits.children_do_chores 并重算儿童家务
    ReorderWorkOrder = 9,        // 调整工单在 world->manager_orders.all 中的优先级下标
    SetWorkOrderAmountAndFreq = 10, // 修改工单总数量（同步修正剩余量）与循环周期
    SetWorkOrderWorkshop = 11,   // 绑定工单指定同类车间（-1 为任意）及最大并发车间数
    SetWorkOrderJobsSuspended = 12, // 挂起或恢复关联到该 order_id 的车间进行中任务
    DuplicateWorkOrder = 13,     // 复制指定工单（含物品条件与依赖链）追加至队尾
    RecheckWorkOrder = 14,       // 重新触发带条件工单的条件核验
    DeleteWorkOrder = 15,        // 安全删除指定工单并清理条件/依赖引用与关联任务 order_id
    CreateQuickWorkOrder = 16,   // 按内置常用维持模板创建新工单
    SetSquadRoutine = 17,        // 切换本要塞军团当前激活的排班班次 (cur_routine_idx)
    ApplySquadScheduleBrush = 18,// 批量涂刷本要塞军团指定班次的月份日程（12个月位掩码）
    EnqueueMissingEquipOrders = 19, // 为本要塞军团/士兵缺口装备一键生成补造工单（自动扣减在途同款工单防重复）
    // Phase 6 — 全屏相机控制、地图点选与现代 ESC 进退档系统命令
    PanCamera = 20,              // 平移地图视口 (pan_dx, pan_dy)，自动解除跟随并裁剪至地图边界
    StepZLevel = 21,             // 跨 Z 层翻页 (pan_dz)，裁剪至 [0, map_size_z - 1]
    ZoomViewport = 22,           // 缩放世界地图视口 (zoom_delta，为 0 重置默认 128)，锚定 target_coord 安全触发 reshape
    SelectMapTile = 23,          // 左键点选地图世界格 target_coord（选中该格单位/建筑并刷新地形摘要）
    ClearMapSelection = 24,      // 清除当前地图点选实体与光标
    SetSimSpeed = 25,            // 调整模拟倍速目标帧率 (sim_fps_target)
    TriggerSystemSave = 26,      // 执行现代 ESC 菜单保存动作 (save_action)
    // Phase 7 — M6 挖掘地形指令、建筑蓝图放置、选材与机关连线命令
    ApplyDesignationBox = 27,    // 对 [corner_a..corner_b] 执行挖掘/打磨/雕琢/砍树/采摘/轨道雕凿/交通权重/物品标记/擦除 (phase7)
    PlaceBlueprint = 28,         // 放置地形建造/车间/熔炉/家具/桥梁/陷阱/攻城器/农田/道路/机械动力蓝图并绑定选材 (phase7)
    ConfigureTrackStop = 29,     // 调整既有轨道站摩擦力与倾倒方向 (target_building_id + phase7.blueprint)
    LinkMechanismTrigger = 30,   // 创建拉杆/压力板 -> 受控建筑的双机关 LinkBuildingToTrigger 任务 (phase7)
    PullLever = 31,              // 为拉杆下达/循环/取消 PullLever 任务 (phase7)
    CreateHaulingRoute = 32,     // 新建矿车货运路线并可选自动指派空闲矿车 (phase7)
    AddHaulingStop = 33,         // 在指定货运路线新增站点 target_coord (phase7)
    RemoveHaulingStop = 34,      // 移除货运路线中的指定站点 (phase7)
    DeleteHaulingRoute = 35,     // 删除指定货运路线并释放站点/车辆绑定 (phase7)
    // Phase 8 — M7 储藏区/活动区域/场所/防区 & M8 实体深度检视/车间农田/全局库存厨石命令
    PaintStockpileBox = 36,      // 新建、扩展或擦除储藏区矩形格 (phase8)
    ConfigureStockpile = 37,     // 配置储藏区 17 类开关、有机/无机/品质掩码、桶/箱/独轮车上限与仅限链接 (phase8)
    SetStockpileLink = 38,       // 建立或解除储藏区与其它储藏区/车间/熔炉的双向 Give/Take 链接 (phase8)
    PaintCivzoneBox = 39,        // 新建、扩展或擦除活动区域矩形格（含医院/神殿/酒馆/图书馆/行会自动建所） (phase8)
    ConfigureCivzone = 40,       // 修改活动区域激活态、名称、墓室/水塘/采集标志及医院 7 项补给配额 (phase8)
    AttachCivzoneLocation = 41,  // 为活动区域创建/绑定/解绑医院、神殿、酒馆、图书馆、行会场所 (phase8)
    SetCivzoneAnimal = 42,       // 在牧场/陷坑指派或移除动物/笼内生物 (phase8)
    SetBarracksSquad = 43,       // 配置兵营小队双向绑定及住宿/训练/个人装备/军团装备标志 (phase8)
    CreateBurrow = 44,           // 新建防区 (phase8)
    RenameBurrow = 45,           // 重命名防区及更新限车间标志 (phase8)
    DeleteBurrow = 46,           // 安全删除防区并清理单位、地图块及军团驻守引用 (phase8)
    PaintBurrowBox = 47,         // 涂刷或擦除防区三维框选地块 (phase8)
    SetBurrowUnit = 48,          // 指派或移出防区市民 (phase8)
    SetBurrowPaused = 49,        // 切换防区紧急限行激活/暂停状态并同步市民 burrows/inactive_burrows (phase8)
    SetUnitNickname = 50,        // 设置单位 CP437 安全昵称 (phase8)
    ExpelUnit = 51,              // 驱逐符合条件的市民/访客/动物并清理房间/军团/防区/劳动组绑定 (phase8)
    SetAnimalSlaughter = 52,     // 切换非宠物驯养动物屠宰标记 (phase8)
    SetAnimalGelding = 53,       // 切换可阉割雄性动物阉割任务标记 (phase8)
    SetBuildingSuspended = 54,   // 挂起或恢复建筑施工/车间全部任务 (phase8)
    DeconstructBuilding = 55,    // 拆除建筑、储藏区或活动区域 (Buildings::deconstruct + 清理储藏区链接) (phase8)
    AddWorkshopJob = 56,         // 为完工车间/熔炉直接追加制作任务 (phase8)
    RemoveWorkshopJob = 57,      // 移除车间/熔炉队列中的指定任务 (phase8)
    ReorderWorkshopJob = 58,     // 调整车间/熔炉任务队列顺序 (phase8)
    SetWorkshopJobRepeat = 59,   // 切换车间任务循环标志 (phase8)
    SetWorkshopJobSuspended = 60,// 切换单个车间任务挂起标志 (phase8)
    SetWorkshopProfile = 61,     // 更新车间/熔炉工人名单、技能上下限与通用工单开关 (phase8)
    SetFarmPlotConfig = 62,      // 配置农田春/夏/秋/冬四季作物与季节施肥开关 (phase8)
    SetRoomOwner = 63,           // 指派或解除卧室/办公室/墓室归属市民 (phase8)
    ApplyStockGroupAction = 64,  // 对全局库存分组批量执行禁用/解禁/倾倒/熔炼操作 (phase8)
    SetKitchenPermission = 65,   // 切换厨房食材/种子烹饪或酿造许可 (phase8)
    SetEconomicStone = 66,       // 切换经济石材保护开关 plotinfo->economic_stone (phase8)
    // Phase 9 — M9 贵族内政、贸易商队、外交请愿、世界远征、司法地牢、传世神器与战报日志命令
    AppointNoblePosition = 67,   // 任命、替换或卸任本地可任命的贵族/行政官职位 (phase9)
    SetBookkeeperPrecision = 68, // 设置账房总管库存账本目标精度档位 plotinfo->nobles.bookkeeper_settings (phase9)
    SetTradeDepotFlags = 69,     // 切换贸易站请求贸易官驻场或允许全员交易标志 (phase9)
    SetItemTradeMark = 70,       // 标记本要塞物品运往贸易站或取消搬运/移出待交易区 (phase9)
    ExecuteCaravanTrade = 71,    // 与贸易站驻泊商队执行交易、无偿赠礼或强行扣押 (phase9)
    SetDiplomacyImportPriority = 72, // 调整活跃外交会谈中的进口商品请求优先级 0..4 (phase9)
    ConcludeDiplomacyMeeting = 73,   // 结束活跃外交联络官会谈并安全关闭弹窗态 (phase9)
    ResolvePetition = 74,        // 批准或驳回访客居留/入籍/神殿/行会请愿 plotinfo->petitions (phase9)
    DispatchSquadMission = 75,   // 派遣本要塞军团前往世界据点执行劫掠/突袭/索贡/寻回神器任务 (phase9)
    CancelSquadMission = 76,     // 在军团离图前取消世界地图远征任务并回收未引用 army_controller (phase9)
    ScheduleInterrogation = 77,  // 在未结案件中排队或取消传唤证人/嫌疑人接受审讯 (phase9)
    ConvictCrimeSuspect = 78,    // 对未决案件嫌疑人定罪结案并下达对应杖责/监禁处罚 (phase9)
    AssignArtifactPedestal = 79, // 将本地传世神器绑定至展示台或从展示台解绑 (phase9)
    // Phase 10 — M10 标题、读档、世界加载、游戏模式、选址与七矮人出发准备全生命周期接管命令
    LifecycleTitleLoadSave = 80,      // 从标题页继续指定世界时间线与存档 (phase10)
    LifecycleTitleStartWorld = 81,    // 从标题页在既有世界开启新冒险/要塞 (phase10)
    LifecycleTitleOpenNative = 82,    // 打开标题页原生入口（新建世界/模组管理/原生设置/关于） (phase10)
    LifecycleTitleQuit = 83,          // 从标题页安全退出游戏进程 (phase10)
    LifecycleChooseGameType = 84,     // 在模式选择页进入要塞模式/冒险者/编年史 (phase10)
    LifecycleSiteSetLocation = 85,    // 在选址页移动区域坐标或调整出发地块尺寸 1..16 (phase10)
    LifecycleSiteSelectCiv = 86,      // 在选址页切换母国文明 (phase10)
    LifecycleSiteConfirmEmbark = 87,  // 在选址页校验陆地后触发进入出发准备界面 (phase10)
    LifecycleSiteBackToTitle = 88,    // 从选址/模式页安全返回标题页 (phase10)
    LifecycleEmbarkEnterCustom = 89,  // 从出发引导进入自定义七矮人/补给/牲畜工作台 (phase10)
    LifecycleEmbarkQuickStart = 90,   // 从出发界面直接以默认配置快速启程 (phase10)
    LifecycleEmbarkSetDwarfName = 91, // 修改出发矮人的名与昵称 (phase10)
    LifecycleEmbarkAdjustSkill = 92,  // 增减出发矮人的技能等级 0..5 并同步剩余技能点数 (phase10)
    LifecycleEmbarkAdjustSupply = 93, // 增减出发补给堆叠数量并扣减/返还出发预算点数 (phase10)
    LifecycleEmbarkAdjustAnimal = 94, // 增减出发随行牲畜数量并同步 chosen_pet/availpetrace 与预算点数 (phase10)
    LifecycleEmbarkSetNames = 95,     // 修改出发要塞名与远征队名 (phase10)
    LifecycleEmbarkApplyProfile = 96, // 应用已保存的出发预设档案 (phase10)
    LifecycleEmbarkLaunch = 97,       // 确认预算并触发自定义配置正式出发建寨 (phase10)
    LifecycleEmbarkBackToSite = 98,   // 放弃当前出发整备并返回选址/标题 (phase10)
    LifecycleToggleLegacyPassthrough = 99, // 切换原版界面临时透传 (bool_arg)
};

struct UiCommand {
    CommandType type = CommandType::TogglePause;
    bool bool_arg = false;
    int32_t work_detail_index = -1;
    std::string work_detail_raw_name;
    WorkDetailMode work_detail_mode = WorkDetailMode::OnlySelected;
    int32_t labor_id = -1;
    std::vector<int32_t> unit_ids;
    // Phase 3 M3 工单命令载荷
    int32_t order_id = -1;
    int32_t order_target_index = -1;
    int16_t order_amount_total = 1;
    OrderFrequency order_frequency = OrderFrequency::OneTime;
    int32_t workshop_id = -1;
    int32_t max_workshops = 0;
    OrderQuickTemplate order_template = OrderQuickTemplate::BrewDrinksFromPlants;
    int32_t order_threshold = 50;
    // Phase 3 M4 军团排班与补造命令载荷
    int32_t squad_id = -1;
    int32_t routine_idx = 0;
    uint16_t months_mask = 0; // bit0..bit11 对应第1..12月
    ScheduleDutyType schedule_duty = ScheduleDutyType::OffDuty;
    int32_t schedule_min_count = 0;
    int32_t schedule_target_id = -1; // burrow_id 或 route_id
    int32_t equip_unit_id = -1;      // -1 表示整支军团；>=0 表示指定士兵
    int32_t equip_slot_kind = -1;    // -1 表示全部可制造缺口槽位；0..9 对应 EquipSlotKind；10 表示弹药缺口
    // Phase 6 全屏相机/点选/ESC 进退档命令载荷
    int32_t pan_dx = 0;
    int32_t pan_dy = 0;
    int32_t pan_dz = 0;
    int32_t zoom_delta = 0;
    int32_t sim_fps_target = 100;
    SystemSaveAction save_action = SystemSaveAction::SaveAndContinue;
    WorldCoord target_coord;
    ModConfig config_payload;
    Phase7CommandPayload phase7;
    Phase8CommandPayload phase8;
    Phase9CommandPayload phase9;
    Phase10CommandPayload phase10;
};

// 前端渲染层接口契约（所有方法仅在 SDL 主线程/渲染线程调用，严禁触碰 df::* 或 CoreSuspender）
class UiFrontend {
public:
    UiFrontend();
    ~UiFrontend();

    UiFrontend(const UiFrontend&) = delete;
    UiFrontend& operator=(const UiFrontend&) = delete;

    bool init(SDL_Window* window,
              SDL_Renderer* renderer,
              const std::string& game_root_path,
              const std::string& hack_root_path,
              const ModConfig& initial_config);
    void shutdown();
    // 宿主已先行销毁 SDL_Renderer 时的安全清理入口：跳过对失效纹理的 SDL_DestroyTexture 调用
    void shutdownDetached();

    // 在 dfhooks_sdl_event 阶段调用；返回 true 表示事件已被现代 UI 消费（含 F10 显隐切换、F9 词表/原文切换，避让 Shift+F1/F5/F6/F8）
    bool processSdlEvent(const SDL_Event& event);

    // 供 renderer::get_precise_mouse_coords 虚表钩子查询是否需要屏蔽底层地图/原版界面鼠标悬停
    bool wantCaptureMouse() const noexcept;
    bool wantCaptureKeyboard() const noexcept;
    bool wantTextInput() const noexcept;

    void applyConfig(const ModConfig& config);
    ModConfig currentConfig() const;
    LocalizationStatus localizationStatus() const;
    FrontendDemandState demandState() const noexcept;

    // 在 renderer::render() 翻页前调用：消费只读快照绘制全部现代 UI，并将本帧产生的用户操作追加到 out_commands
    void renderFrame(SDL_Window* window,
                     SDL_Renderer* renderer,
                     const FortressSnapshot& snapshot,
                     const TelemetryMetrics& telemetry,
                     std::vector<UiCommand>& out_commands);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace modern_ui
