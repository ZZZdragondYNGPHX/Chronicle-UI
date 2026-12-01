#include "m3_work_orders.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace modern_ui {

namespace {

constexpr int32_t kMaxOrderAmount = static_cast<int32_t>(std::numeric_limits<int16_t>::max());

constexpr ImGuiWindowFlags kOrdersWindowFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoScrollbar |
    ImGuiWindowFlags_NoScrollWithMouse;

constexpr ImGuiTableFlags kOrdersTableFlags =
    ImGuiTableFlags_Borders |
    ImGuiTableFlags_RowBg |
    ImGuiTableFlags_ScrollY |
    ImGuiTableFlags_Resizable |
    ImGuiTableFlags_SizingStretchProp;

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

const char* frequencyLabel(OrderFrequency freq) noexcept {
    switch (freq) {
        case OrderFrequency::OneTime:    return "单次";
        case OrderFrequency::Daily:      return "每日";
        case OrderFrequency::Monthly:    return "每月";
        case OrderFrequency::Seasonally: return "每季";
        case OrderFrequency::Yearly:     return "每年";
    }
    return "单次";
}

const char* boardStateLabel(OrderBoardState st) noexcept {
    switch (st) {
        case OrderBoardState::Executing:        return "执行中";
        case OrderBoardState::Queued:           return "排队中";
        case OrderBoardState::Blocked:          return "生产受阻";
        case OrderBoardState::WaitingCondition: return "等待条件";
        case OrderBoardState::Unvalidated:      return "未审批";
    }
    return "未审批";
}

ImU32 boardStateColorU32(OrderBoardState st, const ThemePalette& palette) noexcept {
    switch (st) {
        case OrderBoardState::Executing:        return palette.col_healthy;
        case OrderBoardState::Queued:           return palette.col_info;
        case OrderBoardState::Blocked:          return palette.col_crisis;
        case OrderBoardState::WaitingCondition: return IM_COL32(74, 174, 178, 255); // 青金等待态
        case OrderBoardState::Unvalidated:      return palette.col_warning;
    }
    return palette.col_warning;
}

const char* blockerKindLabel(OrderBlockerKind kind) noexcept {
    switch (kind) {
        case OrderBlockerKind::None:                   return "正常";
        case OrderBlockerKind::MissingManager:         return "缺少管理员/办公桌";
        case OrderBlockerKind::MissingWorkshop:        return "缺少可用车间";
        case OrderBlockerKind::WorkshopProfileBlocked: return "车间门槛/名单拦截";
        case OrderBlockerKind::NoAssignedLaborer:      return "无人开启所需工种";
        case OrderBlockerKind::JobsSuspended:          return "车间任务已挂起";
        case OrderBlockerKind::MissingReagent:         return "原料或容器不足";
    }
    return "未知阻塞";
}

struct QuickTemplateSpec {
    OrderQuickTemplate tpl;
    const char* label;
    int32_t default_amount;
    int32_t default_threshold;
    OrderFrequency default_freq;
};

constexpr QuickTemplateSpec kQuickTemplates[] = {
    {OrderQuickTemplate::BrewDrinksFromPlants, "植物酿酒 (维持酒水)", 20, 80, OrderFrequency::Daily},
    {OrderQuickTemplate::PrepareLavishMeals,   "丰盛熟食 (维持食物)", 15, 60, OrderFrequency::Daily},
    {OrderQuickTemplate::MakeCharcoal,         "烧制木炭 (维持燃料)", 10, 30, OrderFrequency::Daily},
    {OrderQuickTemplate::ConstructWoodenBeds,  "木床维持 (保障床位)", 5,  5,  OrderFrequency::Monthly},
    {OrderQuickTemplate::ConstructWoodenBins,  "木储物箱 (保障收纳)", 5,  10, OrderFrequency::Monthly},
    {OrderQuickTemplate::MakeWoodenBarrels,    "木桶维持 (保障容器)", 5,  10, OrderFrequency::Monthly},
    {OrderQuickTemplate::ConstructRockBlocks,  "石砖维持 (保障建材)", 20, 40, OrderFrequency::Daily},
};

const QuickTemplateSpec& getQuickTemplateSpec(OrderQuickTemplate tpl) noexcept {
    for (const auto& sp : kQuickTemplates) {
        if (sp.tpl == tpl) {
            return sp;
        }
    }
    return kQuickTemplates[0];
}

const char* compareOpPhrase(std::string_view compare_key) noexcept {
    if (compare_key == "AtLeast")     return "至少为";
    if (compare_key == "AtMost")      return "至多为";
    if (compare_key == "GreaterThan") return "多于";
    if (compare_key == "LessThan")    return "少于";
    if (compare_key == "Exactly")     return "恰好等于";
    if (compare_key == "Not")         return "不等于";
    return "满足";
}

std::string formatConditionNatural(const OrderItemConditionView& cond,
                                   const I18nManager& i18n,
                                   GlossaryMode mode) {
    if (mode == GlossaryMode::Original && !cond.summary.empty()) {
        return cond.summary;
    }
    std::string mat_str;
    if (!cond.material_key.empty()) {
        mat_str = svToStr(i18n.translateTerm(cond.material_key, mode));
    }
    std::string item_str;
    if (!cond.item_key.empty()) {
        item_str = svToStr(i18n.translateTerm(cond.item_key, mode));
    }
    if (item_str.empty() && !cond.summary.empty()) {
        return svToStr(i18n.translateTerm(cond.summary, mode));
    }
    std::string out = "当可用 ";
    if (!mat_str.empty()) {
        out += mat_str;
        out += " ";
    }
    out += item_str.empty() ? "物品" : item_str;
    out += " ";
    out += compareOpPhrase(cond.compare_key);
    out += " ";
    out += std::to_string(cond.compare_val);
    out += " 时触发";
    return out;
}

std::string translateWorkshopName(const WorkshopOptionInfo& ws,
                                  const I18nManager& i18n,
                                  GlossaryMode mode) {
    if (!ws.display_name.empty()) {
        return svToStr(i18n.translateTerm(ws.display_name, mode));
    }
    if (!ws.raw_type_key.empty()) {
        return svToStr(i18n.translateTerm(ws.raw_type_key, mode));
    }
    return "未命名车间 #" + std::to_string(ws.building_id);
}

std::string formatWorkshopOptionLabel(const WorkshopOptionInfo& ws,
                                      const I18nManager& i18n,
                                      GlossaryMode mode) {
    std::string label = translateWorkshopName(ws, i18n, mode);
    label += " (#" + std::to_string(ws.building_id) + ")";
    if (ws.min_skill_level > 0 || ws.max_skill_level < 3000) {
        char buf[48];
        if (ws.max_skill_level < 3000) {
            std::snprintf(buf, sizeof(buf), " [技Lv.%d-%d]", ws.min_skill_level, ws.max_skill_level);
        } else {
            std::snprintf(buf, sizeof(buf), " [技>=Lv.%d]", ws.min_skill_level);
        }
        label += buf;
    }
    if (ws.permitted_worker_count > 0) {
        label += " [限" + std::to_string(ws.permitted_worker_count) + "人]";
    }
    if (ws.block_general_orders) {
        label += " [禁通用单]";
    }
    return label;
}

void drawVectorCheck(ImDrawList* dl, ImVec2 center, float size, ImU32 color, float thickness) {
    const ImVec2 p0(center.x - size * 0.42f, center.y + size * 0.04f);
    const ImVec2 p1(center.x - size * 0.10f, center.y + size * 0.36f);
    const ImVec2 p2(center.x + size * 0.46f, center.y - size * 0.34f);
    dl->AddLine(p0, p1, color, thickness);
    dl->AddLine(p1, p2, color, thickness);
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

void M3WorkOrders::setOpen(bool open) {
    if (open_ == open) {
        return;
    }
    if (!open) {
        cancelDrag();
    }
    open_ = open;
}

void M3WorkOrders::resetSessionState() noexcept {
    cancelDrag();
    clearOptimisticState();
    selected_order_id_ = -1;
    draft_order_id_ = -1;
    draft_order_gen_ = 0;
    pending_focus_latest_ = false;
    highlight_min_order_id_ = -1;
    max_seen_order_id_ = -1;
    scroll_to_selected_ = false;
    feedback_msg_.clear();
    feedback_expire_time_ = 0.0;
}

void M3WorkOrders::focusExternal(int32_t order_id, bool highlight_latest) {
    state_filter_ = StateFilter::All;
    search_buf_[0] = '\0';
    if (order_id >= 0) {
        selected_order_id_ = order_id;
        scroll_to_selected_ = true;
        pending_focus_latest_ = false;
    } else if (highlight_latest) {
        pending_focus_latest_ = true;
        highlight_min_order_id_ = max_seen_order_id_;
    }
}

void M3WorkOrders::syncOptimisticGeneration(uint64_t generation, const WorkOrdersSnapshot& orders) {
    if (optimistic_gen_ != generation) {
        clearOptimisticState();
        optimistic_gen_ = generation;

        int32_t cur_max_id = max_seen_order_id_;
        int32_t newest_id = -1;
        for (const auto& o : orders.orders) {
            if (o.order_id > cur_max_id) {
                cur_max_id = o.order_id;
            }
            if (o.order_id > newest_id) {
                newest_id = o.order_id;
            }
        }
        max_seen_order_id_ = cur_max_id;

        if (pending_focus_latest_ && newest_id >= 0) {
            selected_order_id_ = newest_id;
            scroll_to_selected_ = true;
            if (newest_id > highlight_min_order_id_) {
                pending_focus_latest_ = false;
            }
        }
    }
}

void M3WorkOrders::clearOptimisticState() noexcept {
    optimistic_order_ids_.clear();
    pending_amount_freq_.clear();
    pending_workshop_.clear();
    pending_suspended_.clear();
    pending_deleted_ids_.clear();
}

void M3WorkOrders::cancelDrag() noexcept {
    drag_active_ = false;
    drag_order_id_ = -1;
    drag_start_queue_idx_ = -1;
    drag_hover_queue_idx_ = -1;
}

int16_t M3WorkOrders::effectiveAmountTotal(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_amount_freq_.find(order.order_id); it != pending_amount_freq_.end()) {
        return it->second.amount_total;
    }
    return order.amount_total;
}

OrderFrequency M3WorkOrders::effectiveFrequency(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_amount_freq_.find(order.order_id); it != pending_amount_freq_.end()) {
        return it->second.frequency;
    }
    return order.frequency;
}

int32_t M3WorkOrders::effectiveWorkshopId(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_workshop_.find(order.order_id); it != pending_workshop_.end()) {
        return it->second.workshop_id;
    }
    return order.workshop_id;
}

int32_t M3WorkOrders::effectiveMaxWorkshops(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_workshop_.find(order.order_id); it != pending_workshop_.end()) {
        return it->second.max_workshops;
    }
    return order.max_workshops;
}

bool M3WorkOrders::effectiveSuspended(const WorkOrderCard& order) const noexcept {
    if (auto it = pending_suspended_.find(order.order_id); it != pending_suspended_.end()) {
        return it->second;
    }
    return order.active_job_count == 0 && order.suspended_job_count > 0;
}

void M3WorkOrders::applyOptimisticReorder(const WorkOrdersSnapshot& orders,
                                          int32_t moving_order_id,
                                          int32_t target_queue_index) {
    if (optimistic_order_ids_.empty()) {
        optimistic_order_ids_.reserve(orders.orders.size());
        for (const auto& o : orders.orders) {
            optimistic_order_ids_.push_back(o.order_id);
        }
    }
    auto it = std::find(optimistic_order_ids_.begin(), optimistic_order_ids_.end(), moving_order_id);
    if (it == optimistic_order_ids_.end()) {
        return;
    }
    optimistic_order_ids_.erase(it);
    const size_t clamped_idx = static_cast<size_t>(
        std::clamp<int32_t>(target_queue_index, 0, static_cast<int32_t>(optimistic_order_ids_.size())));
    optimistic_order_ids_.insert(optimistic_order_ids_.begin() + static_cast<std::ptrdiff_t>(clamped_idx),
                                 moving_order_id);
}

void M3WorkOrders::renderQuickCreateBar(float scale,
                                        const WorkOrdersSnapshot& orders,
                                        const ThemePalette& palette,
                                        std::vector<UiCommand>& out_commands) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool compact = (avail_w < 840.0f * scale);

    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(palette.bg_panel.x, palette.bg_panel.y, palette.bg_panel.z, 0.88f));
    const float bar_h = compact ? (62.0f * scale) : (34.0f * scale);
    if (ImGui::BeginChild("##M3QuickCreateBar",
                          ImVec2(0.0f, bar_h),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.border_gold, "快速维持:");

        ImGui::SameLine(0.0f, 6.0f * scale);
        const QuickTemplateSpec& cur_spec = getQuickTemplateSpec(quick_template_);
        ImGui::SetNextItemWidth(std::min(210.0f * scale, std::max(140.0f * scale, avail_w * 0.24f)));
        if (ImGui::BeginCombo("##QuickTplCombo", cur_spec.label)) {
            for (const auto& sp : kQuickTemplates) {
                const bool sel = (sp.tpl == quick_template_);
                if (ImGui::Selectable(sp.label, sel)) {
                    quick_template_ = sp.tpl;
                    quick_amount_ = sp.default_amount;
                    quick_threshold_ = sp.default_threshold;
                    quick_freq_ = sp.default_freq;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        if (!compact) {
            ImGui::SameLine(0.0f, 8.0f * scale);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "单批");
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(76.0f * scale);
        if (ImGui::InputInt("##QuickAmt", &quick_amount_, 1, 5)) {
            quick_amount_ = std::clamp(quick_amount_, 1, kMaxOrderAmount);
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "至多 (<=)");
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(78.0f * scale);
        if (ImGui::InputInt("##QuickThreshold", &quick_threshold_, 5, 20)) {
            quick_threshold_ = std::clamp(quick_threshold_, 0, 99999);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("当成品可用库存至多 (<=) 该阈值时自动触发；设为 0 表示不附加库存上限条件");
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "周期");
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(74.0f * scale);
        if (ImGui::BeginCombo("##QuickFreqCombo", frequencyLabel(quick_freq_))) {
            constexpr OrderFrequency kFreqs[] = {
                OrderFrequency::OneTime,
                OrderFrequency::Daily,
                OrderFrequency::Monthly,
                OrderFrequency::Seasonally,
                OrderFrequency::Yearly,
            };
            for (OrderFrequency f : kFreqs) {
                const bool sel = (f == quick_freq_);
                if (ImGui::Selectable(frequencyLabel(f), sel)) {
                    quick_freq_ = f;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine(0.0f, 10.0f * scale);
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(palette.healthy.x * 0.34f + palette.bg_obsidian.x * 0.66f,
                                     palette.healthy.y * 0.34f + palette.bg_obsidian.y * 0.66f,
                                     palette.healthy.z * 0.34f + palette.bg_obsidian.z * 0.66f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImVec4(palette.healthy.x * 0.48f + palette.bg_obsidian.x * 0.52f,
                                     palette.healthy.y * 0.48f + palette.bg_obsidian.y * 0.52f,
                                     palette.healthy.z * 0.48f + palette.bg_obsidian.z * 0.52f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
        if (ImGui::Button("＋ 创建维持工单")) {
            UiCommand cmd{};
            cmd.type = CommandType::CreateQuickWorkOrder;
            cmd.order_template = quick_template_;
            cmd.order_amount_total = static_cast<int16_t>(std::clamp(quick_amount_, 1, kMaxOrderAmount));
            cmd.order_threshold = std::clamp(quick_threshold_, 0, 99999);
            cmd.order_frequency = quick_freq_;
            out_commands.push_back(std::move(cmd));

            pending_focus_latest_ = true;
            highlight_min_order_id_ = max_seen_order_id_;
            feedback_msg_ = std::string("已提交创建维持工单: ") + cur_spec.label;
            feedback_expire_time_ = ImGui::GetTime() + 4.0;
        }
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered() && !orders.has_appointed_manager) {
            ImGui::SetTooltip("提示：工单可先入队，但任命总管并配置办公桌后才会自动审批执行");
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M3WorkOrders::renderQueuePane(float width,
                                   float height,
                                   float scale,
                                   const WorkOrdersSnapshot& orders,
                                   const ModConfig& config,
                                   const I18nManager& i18n,
                                   const ThemePalette& palette,
                                   std::vector<UiCommand>& out_commands) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.92f));
    if (ImGui::BeginChild("##M3QueuePane",
                          ImVec2(width, height),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (visible_cards_.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary,
                               orders.orders.empty()
                                   ? "当前要塞尚无工单，可使用上方「快速维持」模板一键创建。"
                                   : "当前筛选条件下没有匹配的工单。");
            ImGui::EndChild();
            ImGui::PopStyleColor();
            return;
        }

        // 建立车间 ID 查表映射与乐观队列位置映射
        std::unordered_map<int32_t, const WorkshopOptionInfo*> ws_map;
        ws_map.reserve(orders.workshops.size() * 2 + 1);
        for (const auto& ws : orders.workshops) {
            ws_map[ws.building_id] = &ws;
        }
        std::unordered_map<int32_t, int32_t> ordered_pos_map;
        ordered_pos_map.reserve(ordered_cards_.size() * 2 + 1);
        for (size_t i = 0; i < ordered_cards_.size(); ++i) {
            ordered_pos_map[ordered_cards_[i]->order_id] = static_cast<int32_t>(i);
        }

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * scale, 4.0f * scale));
        if (ImGui::BeginTable("##M3OrdersTable", 6, kOrdersTableFlags, ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("序 / 调序", ImGuiTableColumnFlags_WidthFixed, 86.0f * scale);
            ImGui::TableSetupColumn("工单标题", ImGuiTableColumnFlags_WidthStretch, 2.2f);
            ImGui::TableSetupColumn("进度", ImGuiTableColumnFlags_WidthFixed, 112.0f * scale);
            ImGui::TableSetupColumn("周期", ImGuiTableColumnFlags_WidthFixed, 52.0f * scale);
            ImGui::TableSetupColumn("状态与诊断", ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableSetupColumn("绑定车间", ImGuiTableColumnFlags_WidthFixed, 118.0f * scale);
            ImGui::TableHeadersRow();

            const int32_t total_queue_len = static_cast<int32_t>(ordered_cards_.size());

            for (size_t row_idx = 0; row_idx < visible_cards_.size(); ++row_idx) {
                const WorkOrderCard& order = *visible_cards_[row_idx];
                const bool is_selected = (order.order_id == selected_order_id_);
                const bool is_newly_highlighted =
                    (highlight_min_order_id_ >= 0 && order.order_id > highlight_min_order_id_);
                const bool is_drag_source = (drag_active_ && drag_order_id_ == order.order_id);

                ImGui::PushID(order.order_id);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, 28.0f * scale);

                if (is_selected) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                                           ImGui::ColorConvertFloat4ToU32(
                                               ImVec4(palette.bg_active.x,
                                                      palette.bg_active.y,
                                                      palette.bg_active.z,
                                                      0.82f)));
                } else if (is_newly_highlighted) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                                           ImGui::ColorConvertFloat4ToU32(
                                               ImVec4(palette.border_gold.x * 0.24f + palette.bg_panel.x * 0.76f,
                                                      palette.border_gold.y * 0.24f + palette.bg_panel.y * 0.76f,
                                                      palette.border_gold.z * 0.24f + palette.bg_panel.z * 0.76f,
                                                      0.78f)));
                }

                // 列 0: 优先级序号 + 拖拽抓手 + 上移/下移
                ImGui::TableSetColumnIndex(0);
                const int32_t display_pos = static_cast<int32_t>(row_idx);
                int32_t queue_idx = (order.queue_index >= 0) ? order.queue_index : display_pos;
                if (auto it = ordered_pos_map.find(order.order_id); it != ordered_pos_map.end()) {
                    queue_idx = it->second;
                }

                char idx_buf[24];
                std::snprintf(idx_buf, sizeof(idx_buf), "::%2d", queue_idx + 1);
                if (is_drag_source) {
                    ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_active);
                    ImGui::PushStyleColor(ImGuiCol_Border, palette.border_gold);
                }
                ImGui::SmallButton(idx_buf);
                if (is_drag_source) {
                    ImGui::PopStyleColor(2);
                }
                if (ImGui::IsItemHovered() && !drag_active_) {
                    ImGui::SetTooltip("按住左键上下拖拽调整工单优先级");
                }
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f * scale) && !drag_active_) {
                    drag_active_ = true;
                    drag_order_id_ = order.order_id;
                    drag_start_queue_idx_ = queue_idx;
                    drag_hover_queue_idx_ = queue_idx;
                    selected_order_id_ = order.order_id;
                }

                ImGui::SameLine(0.0f, 3.0f * scale);
                ImGui::BeginDisabled(queue_idx <= 0);
                if (ImGui::SmallButton("↑")) {
                    const int32_t target = std::max(0, queue_idx - 1);
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = order.order_id;
                    cmd.order_target_index = target;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, order.order_id, target);
                    selected_order_id_ = order.order_id;
                }
                ImGui::EndDisabled();

                ImGui::SameLine(0.0f, 2.0f * scale);
                ImGui::BeginDisabled(queue_idx + 1 >= total_queue_len);
                if (ImGui::SmallButton("↓")) {
                    const int32_t target = std::min(total_queue_len - 1, queue_idx + 1);
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = order.order_id;
                    cmd.order_target_index = target;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, order.order_id, target);
                    selected_order_id_ = order.order_id;
                }
                ImGui::EndDisabled();

                // 列 1: 工单标题（整行点击选中 + 拖拽目标探测）
                ImGui::TableSetColumnIndex(1);
                const std::string title_str = svToStr(
                    i18n.translateTerm(order.title.empty() ? std::string_view(order.raw_job_key)
                                                           : std::string_view(order.title),
                                       config.glossary_mode));

                const ImVec2 row_min_screen = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable(title_str.c_str(),
                                      is_selected,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                                      ImVec2(0.0f, 22.0f * scale))) {
                    selected_order_id_ = order.order_id;
                }
                if (scroll_to_selected_ && is_selected) {
                    ImGui::SetScrollHereY(0.35f);
                    scroll_to_selected_ = false;
                }

                // 在标题列检测左键拖拽启动或悬停目标
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f * scale) && !drag_active_) {
                    drag_active_ = true;
                    drag_order_id_ = order.order_id;
                    drag_start_queue_idx_ = queue_idx;
                    drag_hover_queue_idx_ = queue_idx;
                }
                if (drag_active_ && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                    drag_hover_queue_idx_ = queue_idx;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const float line_y = (queue_idx < drag_start_queue_idx_)
                        ? (row_min_screen.y - 2.0f * scale)
                        : (row_min_screen.y + 24.0f * scale);
                    dl->AddLine(ImVec2(row_min_screen.x - 86.0f * scale, line_y),
                                ImVec2(row_min_screen.x + width, line_y),
                                palette.col_border_gold,
                                2.5f * scale);
                }

                if (ImGui::IsItemHovered() && !drag_active_) {
                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.border_gold, "#%d %s", order.order_id, title_str.c_str());
                    if (!order.reaction_name.empty()) {
                        const std::string react_tr = svToStr(i18n.translateTerm(order.reaction_name, config.glossary_mode));
                        ImGui::TextColored(palette.text_secondary, "反应配方: %s", react_tr.c_str());
                    }
                    if (!order.blocker_reason.empty()) {
                        ImGui::TextColored(palette.crisis, "根因: %s", order.blocker_reason.c_str());
                    }
                    ImGui::TextDisabled("左键点击查看详情 · 上下拖拽调整队列优先级");
                    ImGui::EndTooltip();
                }

                // 列 2: 进度条
                ImGui::TableSetColumnIndex(2);
                const int32_t eff_total = std::max<int32_t>(1, effectiveAmountTotal(order));
                const int32_t left = std::clamp<int32_t>(order.amount_left, 0, eff_total);
                const int32_t done = std::max<int32_t>(0, eff_total - left);
                const float frac = static_cast<float>(done) / static_cast<float>(eff_total);

                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float bar_w = std::max(46.0f * scale, ImGui::GetContentRegionAvail().x - 4.0f * scale);
                const float bar_h = 16.0f * scale;
                const ImU32 bar_col = (order.board_state == OrderBoardState::Blocked)
                    ? palette.col_crisis
                    : ((order.board_state == OrderBoardState::Executing) ? palette.col_healthy : palette.col_border_gold);
                drawProgressGauge(ImGui::GetWindowDrawList(),
                                  ImVec2(p0.x, p0.y + 3.0f * scale),
                                  ImVec2(p0.x + bar_w, p0.y + 3.0f * scale + bar_h),
                                  frac,
                                  bar_col,
                                  palette,
                                  scale);
                char prog_buf[32];
                std::snprintf(prog_buf, sizeof(prog_buf), "%d / %d", done, eff_total);
                const ImVec2 psz = ImGui::CalcTextSize(prog_buf);
                ImGui::GetWindowDrawList()->AddText(
                    ImVec2(p0.x + (bar_w - psz.x) * 0.5f, p0.y + 3.0f * scale + (bar_h - psz.y) * 0.5f),
                    palette.col_text_primary,
                    prog_buf);
                ImGui::Dummy(ImVec2(bar_w, bar_h + 4.0f * scale));

                // 列 3: 周期
                ImGui::TableSetColumnIndex(3);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(palette.text_secondary, "%s", frequencyLabel(effectiveFrequency(order)));

                // 列 4: 五态药丸 + 根因徽章
                ImGui::TableSetColumnIndex(4);
                const ImU32 st_col = boardStateColorU32(order.board_state, palette);
                const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
                ImVec2 pill_sz{};
                drawStatusPill(ImGui::GetWindowDrawList(),
                               ImVec2(pill_pos.x, pill_pos.y + 1.0f * scale),
                               boardStateLabel(order.board_state),
                               st_col,
                               palette,
                               scale,
                               &pill_sz);
                ImGui::Dummy(ImVec2(pill_sz.x, pill_sz.y + 2.0f * scale));

                if (!order.blocker_reason.empty()) {
                    ImGui::SameLine(0.0f, 5.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    const ImVec4 reason_col = (order.board_state == OrderBoardState::Blocked)
                        ? palette.crisis
                        : palette.warning;
                    ImGui::TextColored(reason_col, "%s", order.blocker_reason.c_str());
                } else if (order.active_job_count > 0) {
                    ImGui::SameLine(0.0f, 5.0f * scale);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(palette.healthy, "%d 项制作中", order.active_job_count);
                }

                // 列 5: 绑定车间
                ImGui::TableSetColumnIndex(5);
                ImGui::AlignTextToFramePadding();
                const int32_t eff_ws_id = effectiveWorkshopId(order);
                if (eff_ws_id < 0) {
                    ImGui::TextColored(palette.text_secondary, "任意同类");
                } else {
                    std::string ws_lbl;
                    if (auto it = ws_map.find(eff_ws_id); it != ws_map.end()) {
                        ws_lbl = translateWorkshopName(*it->second, i18n, config.glossary_mode);
                    } else if (!order.workshop_name.empty()) {
                        ws_lbl = svToStr(i18n.translateTerm(order.workshop_name, config.glossary_mode));
                    } else {
                        ws_lbl = "车间 #" + std::to_string(eff_ws_id);
                    }
                    ImGui::TextColored(palette.text_primary, "%s", ws_lbl.c_str());
                }

                ImGui::PopID();
            }

            ImGui::EndTable();
        }
        ImGui::PopStyleVar();

        // 拖拽松手提交 ReorderWorkOrder；右键取消拖拽
        if (drag_active_) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                cancelDrag();
            } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (drag_order_id_ >= 0 &&
                    drag_hover_queue_idx_ >= 0 &&
                    drag_hover_queue_idx_ != drag_start_queue_idx_) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ReorderWorkOrder;
                    cmd.order_id = drag_order_id_;
                    cmd.order_target_index = drag_hover_queue_idx_;
                    out_commands.push_back(std::move(cmd));
                    applyOptimisticReorder(orders, drag_order_id_, drag_hover_queue_idx_);
                }
                cancelDrag();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void M3WorkOrders::renderDetailPane(float width,
                                    float height,
                                    float scale,
                                    const WorkOrdersSnapshot& orders,
                                    const ModConfig& config,
                                    const I18nManager& i18n,
                                    const FontManager& fonts,
                                    const ThemePalette& palette,
                                    std::vector<UiCommand>& out_commands) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(palette.bg_panel.x, palette.bg_panel.y, palette.bg_panel.z, 0.94f));
    if (ImGui::BeginChild("##M3DetailPane",
                          ImVec2(width, height),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_None)) {
        const WorkOrderCard* sel = nullptr;
        for (const WorkOrderCard* card : ordered_cards_) {
            if (card->order_id == selected_order_id_) {
                sel = card;
                break;
            }
        }
        if (sel == nullptr && !visible_cards_.empty()) {
            sel = visible_cards_.front();
            selected_order_id_ = sel->order_id;
        }

        if (sel == nullptr) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "请从左侧选择一条工单，查看根因诊断、条件依赖与车间绑定配置。");
            ImGui::EndChild();
            ImGui::PopStyleColor();
            return;
        }

        const WorkOrderCard& order = *sel;
        const int16_t eff_total = effectiveAmountTotal(order);
        const OrderFrequency eff_freq = effectiveFrequency(order);
        const int32_t eff_ws_id = effectiveWorkshopId(order);
        const int32_t eff_max_ws = effectiveMaxWorkshops(order);
        const bool eff_susp = effectiveSuspended(order);

        if (draft_order_id_ != order.order_id || draft_order_gen_ != orders.orders_generation) {
            draft_order_id_ = order.order_id;
            draft_order_gen_ = orders.orders_generation;
            draft_amount_ = eff_total;
        }

        const std::string title_str = svToStr(
            i18n.translateTerm(order.title.empty() ? std::string_view(order.raw_job_key)
                                                   : std::string_view(order.title),
                               config.glossary_mode));

        // 1) 工单标题与状态徽章
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextWrapped("#%d  %s", order.order_id, title_str.c_str());
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        const ImVec2 pill_pos = ImGui::GetCursorScreenPos();
        ImVec2 pill_sz{};
        drawStatusPill(ImGui::GetWindowDrawList(),
                       pill_pos,
                       boardStateLabel(order.board_state),
                       boardStateColorU32(order.board_state, palette),
                       palette,
                       scale,
                       &pill_sz);
        ImGui::Dummy(pill_sz);

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary,
                           "进行中: %d · 挂起: %d · 剩余: %d",
                           order.active_job_count,
                           order.suspended_job_count,
                           static_cast<int>(order.amount_left));

        if (!order.reaction_name.empty()) {
            const std::string react_tr = svToStr(i18n.translateTerm(order.reaction_name, config.glossary_mode));
            ImGui::TextColored(palette.text_secondary, "反应配方: %s", react_tr.c_str());
        }

        // 2) 根因诊断卡片（只要存在阻塞或未审批即醒目呈现）
        if (order.board_state == OrderBoardState::Blocked ||
            order.board_state == OrderBoardState::Unvalidated ||
            !order.blocker_reason.empty()) {
            ImGui::Spacing();
            const ImVec4 accent = (order.board_state == OrderBoardState::Blocked) ? palette.crisis : palette.warning;
            const ImU32 accent_u32 = ImGui::ColorConvertFloat4ToU32(accent);
            const ImVec2 box_p0 = ImGui::GetCursorScreenPos();
            const float box_w = std::max(120.0f * scale, ImGui::GetContentRegionAvail().x);
            const std::string diag_text = !order.blocker_reason.empty()
                ? order.blocker_reason
                : std::string(blockerKindLabel(order.blocker_kind));
            const ImVec2 txt_sz = ImGui::CalcTextSize(diag_text.c_str(), nullptr, false, box_w - 22.0f * scale);
            const float box_h = std::max(40.0f * scale, txt_sz.y + 26.0f * scale);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 box_p1(box_p0.x + box_w, box_p0.y + box_h);
            dl->AddRectFilled(box_p0,
                              box_p1,
                              ImGui::ColorConvertFloat4ToU32(
                                  ImVec4(accent.x * 0.18f + palette.bg_obsidian.x * 0.82f,
                                         accent.y * 0.18f + palette.bg_obsidian.y * 0.82f,
                                         accent.z * 0.18f + palette.bg_obsidian.z * 0.82f,
                                         0.95f)),
                              3.5f * scale);
            dl->AddRectFilled(box_p0,
                              ImVec2(box_p0.x + 4.0f * scale, box_p1.y),
                              accent_u32,
                              3.5f * scale,
                              ImDrawFlags_RoundCornersLeft);
            dl->AddRect(box_p0, box_p1, accent_u32, 3.5f * scale, 0, 1.0f);

            dl->AddText(ImVec2(box_p0.x + 10.0f * scale, box_p0.y + 4.0f * scale),
                        accent_u32,
                        blockerKindLabel(order.blocker_kind));
            dl->AddText(ImGui::GetFont(),
                        ImGui::GetFontSize(),
                        ImVec2(box_p0.x + 10.0f * scale, box_p0.y + 20.0f * scale),
                        palette.col_text_primary,
                        diag_text.c_str(),
                        nullptr,
                        box_w - 18.0f * scale);
            ImGui::Dummy(ImVec2(box_w, box_h + 2.0f * scale));
        }

        ImGui::Separator();

        // 3) 数量与周期调整 (SetWorkOrderAmountAndFreq)
        auto emitAmountFreq = [&](int32_t new_amt, OrderFrequency new_freq, bool allow_zero = false) {
            const int32_t min_amt = allow_zero ? 0 : 1;
            const int16_t clamped = static_cast<int16_t>(std::clamp(new_amt, min_amt, kMaxOrderAmount));
            draft_amount_ = clamped;
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderAmountAndFreq;
            cmd.order_id = order.order_id;
            cmd.order_amount_total = clamped;
            cmd.order_frequency = new_freq;
            out_commands.push_back(std::move(cmd));
            pending_amount_freq_[order.order_id] = PendingAmountFreq{clamped, new_freq};
        };

        ImGui::TextColored(palette.border_gold, "批量与循环周期");
        ImGui::BeginDisabled(eff_total <= 0);
        if (ImGui::SmallButton("-5")) { emitAmountFreq(eff_total - 5, eff_freq); }
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("-1")) { emitAmountFreq(eff_total - 1, eff_freq); }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 4.0f * scale);
        ImGui::SetNextItemWidth(72.0f * scale);
        ImGui::InputInt("##DetailAmt", &draft_amount_, 0, 0);
        if (ImGui::IsItemDeactivatedAfterEdit() && draft_amount_ != eff_total) {
            emitAmountFreq(draft_amount_, eff_freq);
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("+1")) { emitAmountFreq(eff_total + 1, eff_freq); }
        ImGui::SameLine(0.0f, 3.0f * scale);
        if (ImGui::SmallButton("+5")) { emitAmountFreq(eff_total + 5, eff_freq); }

        const float same_line_rem =
            (ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) - ImGui::GetItemRectMax().x - 8.0f * scale;
        if (same_line_rem >= 80.0f * scale) {
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::SetNextItemWidth(std::min(108.0f * scale, same_line_rem));
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette.text_secondary, "周期:");
            ImGui::SameLine(0.0f, 6.0f * scale);
            ImGui::SetNextItemWidth(108.0f * scale);
        }
        if (ImGui::BeginCombo("##DetailFreq", frequencyLabel(eff_freq))) {
            constexpr OrderFrequency kFreqs[] = {
                OrderFrequency::OneTime,
                OrderFrequency::Daily,
                OrderFrequency::Monthly,
                OrderFrequency::Seasonally,
                OrderFrequency::Yearly,
            };
            for (OrderFrequency f : kFreqs) {
                const bool s = (f == eff_freq);
                if (ImGui::Selectable(frequencyLabel(f), s)) {
                    if (f != eff_freq) {
                        emitAmountFreq(eff_total, f, true);
                    }
                }
                if (s) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        ImGui::Spacing();

        // 4) 车间绑定与并发上限 (SetWorkOrderWorkshop + FocusCoord)
        ImGui::TextColored(palette.border_gold, "车间绑定与并发上限");

        std::unordered_map<int32_t, const WorkshopOptionInfo*> ws_by_id;
        ws_by_id.reserve(orders.workshops.size() * 2 + 1);
        for (const auto& ws : orders.workshops) {
            ws_by_id[ws.building_id] = &ws;
        }

        auto emitWorkshopBind = [&](int32_t ws_id, int32_t max_ws) {
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderWorkshop;
            cmd.order_id = order.order_id;
            cmd.workshop_id = ws_id;
            cmd.max_workshops = std::clamp(max_ws, 0, 50);
            out_commands.push_back(std::move(cmd));
            pending_workshop_[order.order_id] = PendingWorkshopBind{ws_id, cmd.max_workshops};
        };

        std::string current_ws_preview = "任意同类车间 (-1)";
        WorldCoord bound_ws_coord = order.workshop_pos;
        if (eff_ws_id >= 0) {
            if (auto it = ws_by_id.find(eff_ws_id); it != ws_by_id.end()) {
                current_ws_preview = formatWorkshopOptionLabel(*it->second, i18n, config.glossary_mode);
                if (it->second->pos.valid()) {
                    bound_ws_coord = it->second->pos;
                }
            } else if (!order.workshop_name.empty()) {
                current_ws_preview = svToStr(i18n.translateTerm(order.workshop_name, config.glossary_mode)) +
                                     " (#" + std::to_string(eff_ws_id) + ")";
            } else {
                current_ws_preview = "已绑定车间 #" + std::to_string(eff_ws_id) + " (已失效)";
            }
        }

        const bool can_focus_ws = (eff_ws_id >= 0 && bound_ws_coord.valid());
        const float focus_btn_w = can_focus_ws ? (66.0f * scale) : 0.0f;
        ImGui::SetNextItemWidth(std::max(120.0f * scale, ImGui::GetContentRegionAvail().x - focus_btn_w - (can_focus_ws ? 6.0f * scale : 0.0f)));
        if (ImGui::BeginCombo("##DetailWorkshop", current_ws_preview.c_str())) {
            const bool any_sel = (eff_ws_id < 0);
            if (ImGui::Selectable("任意同类车间 (-1)", any_sel)) {
                if (eff_ws_id != -1) {
                    emitWorkshopBind(-1, eff_max_ws);
                }
            }
            if (any_sel) {
                ImGui::SetItemDefaultFocus();
            }

            if (order.compatible_workshop_ids.empty()) {
                ImGui::TextDisabled("  (当前未建造同类完工车间)");
            } else {
                for (int32_t cid : order.compatible_workshop_ids) {
                    auto it = ws_by_id.find(cid);
                    if (it == ws_by_id.end()) {
                        continue;
                    }
                    const std::string opt_lbl = formatWorkshopOptionLabel(*it->second, i18n, config.glossary_mode);
                    const bool is_cur = (eff_ws_id == cid);
                    if (ImGui::Selectable(opt_lbl.c_str(), is_cur)) {
                        if (eff_ws_id != cid) {
                            emitWorkshopBind(cid, eff_max_ws);
                        }
                    }
                    if (is_cur) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
            }
            ImGui::EndCombo();
        }
        if (can_focus_ws) {
            ImGui::SameLine(0.0f, 6.0f * scale);
            if (ImGui::Button("定位车间", ImVec2(focus_btn_w, 0.0f))) {
                emitFocusCoord(bound_ws_coord, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("跳转视角至该车间 (%d, %d, Z:%d)",
                                  bound_ws_coord.x, bound_ws_coord.y, bound_ws_coord.z);
            }
        }

        // 并发上限控制
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_secondary, "并发上限:");
        ImGui::SameLine(0.0f, 6.0f * scale);
        ImGui::BeginDisabled(eff_max_ws <= 0);
        if (ImGui::SmallButton("-##MaxWs")) {
            emitWorkshopBind(eff_ws_id, std::max(0, eff_max_ws - 1));
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (eff_max_ws <= 0) {
            ImGui::TextColored(palette.text_primary, "不限 (0)");
        } else {
            ImGui::TextColored(palette.text_primary, "%d 座车间", eff_max_ws);
        }
        ImGui::SameLine(0.0f, 4.0f * scale);
        if (ImGui::SmallButton("+##MaxWs")) {
            emitWorkshopBind(eff_ws_id, std::min(50, eff_max_ws + 1));
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("限制同时承接本工单的最大车间数；0 表示不限制");
        }

        ImGui::Spacing();
        ImGui::Separator();

        // 5) 快捷操作按钮行
        const bool has_jobs = (order.active_job_count + order.suspended_job_count > 0);
        ImGui::BeginDisabled(!has_jobs);
        if (ImGui::Button(eff_susp ? "恢复任务" : "挂起任务")) {
            const bool next_susp = !eff_susp;
            UiCommand cmd{};
            cmd.type = CommandType::SetWorkOrderJobsSuspended;
            cmd.order_id = order.order_id;
            cmd.bool_arg = next_susp;
            out_commands.push_back(std::move(cmd));
            pending_suspended_[order.order_id] = next_susp;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip(has_jobs
                                  ? "挂起或恢复该工单当前关联到车间的进行中任务"
                                  : "当前尚无关联车间任务可挂起/恢复");
        }

        ImGui::SameLine(0.0f, 5.0f * scale);
        if (ImGui::Button("重验条件")) {
            UiCommand cmd{};
            cmd.type = CommandType::RecheckWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            feedback_msg_ = "已触发工单 #" + std::to_string(order.order_id) + " 重新核验条件";
            feedback_expire_time_ = ImGui::GetTime() + 3.0;
        }

        ImGui::SameLine(0.0f, 5.0f * scale);
        if (ImGui::Button("复制工单")) {
            UiCommand cmd{};
            cmd.type = CommandType::DuplicateWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            pending_focus_latest_ = true;
            highlight_min_order_id_ = max_seen_order_id_;
            feedback_msg_ = "已复制工单 #" + std::to_string(order.order_id) + " 至队列末尾";
            feedback_expire_time_ = ImGui::GetTime() + 3.0;
        }

        ImGui::SameLine(0.0f, 8.0f * scale);
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(palette.crisis.x * 0.28f + palette.bg_obsidian.x * 0.72f,
                                     palette.crisis.y * 0.28f + palette.bg_obsidian.y * 0.72f,
                                     palette.crisis.z * 0.28f + palette.bg_obsidian.z * 0.72f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImVec4(palette.crisis.x * 0.45f + palette.bg_obsidian.x * 0.55f,
                                     palette.crisis.y * 0.45f + palette.bg_obsidian.y * 0.55f,
                                     palette.crisis.z * 0.45f + palette.bg_obsidian.z * 0.55f,
                                     1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
        if (ImGui::Button("删除工单")) {
            UiCommand cmd{};
            cmd.type = CommandType::DeleteWorkOrder;
            cmd.order_id = order.order_id;
            out_commands.push_back(std::move(cmd));
            pending_deleted_ids_.insert(order.order_id);
            selected_order_id_ = -1;
        }
        ImGui::PopStyleColor(3);

        ImGui::Spacing();
        ImGui::Separator();

        // 6) 物品库存条件自然语言卡片
        ImGui::TextColored(palette.border_gold, "物品库存条件 (%zu)", order.item_conditions.size());
        if (order.item_conditions.empty()) {
            ImGui::TextColored(palette.text_secondary, "  无物品库存条件（满足周期即直接派单）");
        } else {
            for (size_t i = 0; i < order.item_conditions.size(); ++i) {
                const auto& cond = order.item_conditions[i];
                const std::string desc = formatConditionNatural(cond, i18n, config.glossary_mode);
                const bool evaluated = (cond.current_stock >= 0);
                const ImU32 cond_col = !evaluated
                    ? palette.col_info
                    : (cond.satisfied_hint ? palette.col_healthy : palette.col_warning);

                const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                const float cw = std::max(100.0f * scale, ImGui::GetContentRegionAvail().x);
                const float ch = 26.0f * scale;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(cp0,
                                  ImVec2(cp0.x + cw, cp0.y + ch),
                                  ImGui::ColorConvertFloat4ToU32(
                                      ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.85f)),
                                  3.0f * scale);
                dl->AddRect(cp0, ImVec2(cp0.x + cw, cp0.y + ch), cond_col, 3.0f * scale, 0, 1.0f);

                const ImVec2 icon_center(cp0.x + 12.0f * scale, cp0.y + ch * 0.5f);
                if (!evaluated) {
                    dl->AddCircleFilled(icon_center, 4.0f * scale, palette.col_info);
                } else if (cond.satisfied_hint) {
                    drawVectorCheck(dl, icon_center, 9.0f * scale, palette.col_healthy, 2.0f * scale);
                } else {
                    dl->AddCircleFilled(icon_center, 4.0f * scale, palette.col_warning);
                }

                char stock_buf[64];
                if (evaluated) {
                    std::snprintf(stock_buf,
                                  sizeof(stock_buf),
                                  "现存 %d · %s",
                                  cond.current_stock,
                                  cond.satisfied_hint ? "已满足" : "等待中");
                } else {
                    std::snprintf(stock_buf, sizeof(stock_buf), "待核验");
                }
                const ImVec2 ssz = ImGui::CalcTextSize(stock_buf);
                dl->AddText(ImVec2(cp0.x + cw - ssz.x - 8.0f * scale, cp0.y + (ch - ssz.y) * 0.5f),
                            cond_col,
                            stock_buf);

                const float text_max_w = std::max(40.0f * scale, cw - ssz.x - 36.0f * scale);
                dl->PushClipRect(ImVec2(cp0.x + 22.0f * scale, cp0.y),
                                 ImVec2(cp0.x + 22.0f * scale + text_max_w, cp0.y + ch),
                                 true);
                const ImVec2 dsz = ImGui::CalcTextSize(desc.c_str());
                dl->AddText(ImVec2(cp0.x + 22.0f * scale, cp0.y + (ch - dsz.y) * 0.5f),
                            palette.col_text_primary,
                            desc.c_str());
                dl->PopClipRect();

                ImGui::InvisibleButton((std::string("##CondCard") + std::to_string(i)).c_str(), ImVec2(cw, ch));
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::TextColored(palette.border_gold, "%s", desc.c_str());
                    if (!cond.summary.empty()) {
                        ImGui::TextColored(palette.text_secondary, "规则摘要: %s", cond.summary.c_str());
                    }
                    if (evaluated) {
                        ImGui::Text("当前快照可用存量: %d", cond.current_stock);
                        ImGui::Text("判定状态: %s", cond.satisfied_hint ? "已满足" : "等待中");
                    } else {
                        ImGui::TextColored(palette.info, "判定状态: 待核验");
                        ImGui::TextColored(palette.text_secondary, "复杂条件由游戏引擎在周期核验时判定");
                    }
                    ImGui::EndTooltip();
                }
            }
        }

        ImGui::Spacing();

        // 7) 前置工单依赖链
        ImGui::TextColored(palette.border_gold, "前置工单依赖链 (%zu)", order.order_dependencies.size());
        if (order.order_dependencies.empty()) {
            ImGui::TextColored(palette.text_secondary, "  无前置工单依赖");
        } else {
            for (size_t i = 0; i < order.order_dependencies.size(); ++i) {
                const auto& dep = order.order_dependencies[i];
                const std::string target_tr = svToStr(i18n.translateTerm(dep.target_title, config.glossary_mode));
                const ImVec4 dep_col = dep.satisfied ? palette.healthy : palette.warning;
                char dep_buf[192];
                std::snprintf(dep_buf, sizeof(dep_buf),
                              "└─ #%d %s [%s · %s]##Dep%zu",
                              dep.target_order_id,
                              target_tr.empty() ? "前置工单" : target_tr.c_str(),
                              dep.require_completed ? "需完成" : "需激活",
                              dep.satisfied ? "已满足" : "等待中",
                              i);
                ImGui::PushStyleColor(ImGuiCol_Text, dep_col);
                if (ImGui::Selectable(dep_buf, false)) {
                    if (dep.target_order_id >= 0) {
                        selected_order_id_ = dep.target_order_id;
                        scroll_to_selected_ = true;
                    }
                }
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("点击跳转选中前置工单 #%d", dep.target_order_id);
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

bool M3WorkOrders::render(const ImVec2& display_size,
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
                          ImVec2* out_win_size) {
    if (!open_) {
        return false;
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

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,
                          ImVec4(palette.bg_obsidian.x, palette.bg_obsidian.y, palette.bg_obsidian.z, 0.97f));

    bool rendered = false;
    if (ImGui::Begin("##ModernUiWorkOrders", nullptr, kOrdersWindowFlags)) {
        rendered = true;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (out_win_pos != nullptr) {
            *out_win_pos = wp;
        }
        if (out_win_size != nullptr) {
            *out_win_size = ws;
        }

        const auto& orders_ptr = snapshot.orders;

        // 1) 顶部标题 + 管理员状态徽章 + 关闭按钮
        if (fonts.titleFont() != nullptr) {
            ImGui::PushFont(fonts.titleFont());
        }
        ImGui::TextColored(palette.border_gold, "工单与车间流水线");
        if (fonts.titleFont() != nullptr) {
            ImGui::PopFont();
        }

        if (orders_ptr != nullptr) {
            const WorkOrdersSnapshot& orders = *orders_ptr;
            syncOptimisticGeneration(orders.orders_generation, orders);

            ImGui::SameLine(0.0f, 12.0f * scale);
            const ImVec2 badge_pos = ImGui::GetCursorScreenPos();
            ImVec2 badge_sz{};
            if (!orders.has_appointed_manager) {
                drawStatusPill(ImGui::GetWindowDrawList(),
                               badge_pos,
                               "未任命总管（管理员）— 工单无法自动审批",
                               palette.col_crisis,
                               palette,
                               scale,
                               &badge_sz);
            } else if (!orders.manager_has_office) {
                std::string mgr_tr = orders.manager_name.empty()
                    ? std::string("总管")
                    : svToStr(i18n.translateTerm(orders.manager_name, config.glossary_mode));
                std::string lbl = mgr_tr + " 缺少办公桌椅（审批受限）";
                drawStatusPill(ImGui::GetWindowDrawList(),
                               badge_pos,
                               lbl.c_str(),
                               palette.col_warning,
                               palette,
                               scale,
                               &badge_sz);
            } else {
                std::string mgr_tr = orders.manager_name.empty()
                    ? std::string("总管")
                    : svToStr(i18n.translateTerm(orders.manager_name, config.glossary_mode));
                std::string lbl = "总管: " + mgr_tr + " · 办公桌就绪";
                drawStatusPill(ImGui::GetWindowDrawList(),
                               badge_pos,
                               lbl.c_str(),
                               palette.col_healthy,
                               palette,
                               scale,
                               &badge_sz);
            }
            ImGui::Dummy(badge_sz);
        }

        // 右上角关闭按钮
        ImGui::SameLine();
        const char* close_label = "× 关闭";
        const float close_w = ImGui::CalcTextSize(close_label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float close_x = ImGui::GetWindowContentRegionMax().x - close_w;
        if (close_x > ImGui::GetCursorPosX() + 6.0f * scale) {
            ImGui::SetCursorPosX(close_x);
        }
        if (ImGui::Button(close_label)) {
            setOpen(false);
        }

        ImGui::Separator();

        if (orders_ptr == nullptr) {
            ImGui::Spacing();
            ImGui::TextColored(palette.text_secondary, "正在同步要塞工单与车间快照...");
            drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                                 wp,
                                 ImVec2(wp.x + ws.x, wp.y + ws.y),
                                 palette,
                                 scale,
                                 true);
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            return rendered;
        }

        const WorkOrdersSnapshot& orders = *orders_ptr;

        // 2) 五态药丸计数筛选器 + 搜索框
        auto stateFilterPill = [&](const char* name, int32_t count, StateFilter target, ImU32 accent) {
            const bool active = (state_filter_ == target);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s %d", name, static_cast<int>(count));
            ImVec4 af = ImGui::ColorConvertU32ToFloat4(accent);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(af.x * 0.36f + palette.bg_obsidian.x * 0.64f,
                                             af.y * 0.36f + palette.bg_obsidian.y * 0.64f,
                                             af.z * 0.36f + palette.bg_obsidian.z * 0.64f,
                                             1.0f));
                ImGui::PushStyleColor(ImGuiCol_Border, af);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, palette.bg_panel);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.border_shadow);
            }
            if (ImGui::Button(buf)) {
                state_filter_ = target;
            }
            ImGui::PopStyleColor(2);
        };

        stateFilterPill("全部", orders.total_orders, StateFilter::All, palette.col_border_gold);
        ImGui::SameLine(0.0f, 4.0f * scale);
        stateFilterPill("执行中", orders.executing_count, StateFilter::Executing, palette.col_healthy);
        ImGui::SameLine(0.0f, 4.0f * scale);
        stateFilterPill("排队中", orders.queued_count, StateFilter::Queued, palette.col_info);
        ImGui::SameLine(0.0f, 4.0f * scale);
        stateFilterPill("生产受阻", orders.blocked_count, StateFilter::Blocked, palette.col_crisis);
        ImGui::SameLine(0.0f, 4.0f * scale);
        stateFilterPill("等待条件", orders.waiting_count, StateFilter::WaitingCondition, IM_COL32(74, 174, 178, 255));
        ImGui::SameLine(0.0f, 4.0f * scale);
        stateFilterPill("未审批", orders.unvalidated_count, StateFilter::Unvalidated, palette.col_warning);

        // 搜索框靠右或折行
        const float search_w = std::min(200.0f * scale, std::max(120.0f * scale, win_w * 0.18f));
        const float rem_x = ImGui::GetContentRegionAvail().x;
        if (rem_x > search_w + 30.0f * scale) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - search_w -
                                 (search_buf_[0] != '\0' ? 24.0f * scale : 0.0f));
        }
        ImGui::SetNextItemWidth(search_w);
        ImGui::InputTextWithHint("##M3Search", "搜索工单/车间/根因/拼音...", search_buf_, sizeof(search_buf_));
        if (search_buf_[0] != '\0') {
            ImGui::SameLine(0.0f, 3.0f * scale);
            if (ImGui::SmallButton("×##ClearSearch")) {
                search_buf_[0] = '\0';
            }
        }

        // 3) 快速维持模板创建条
        renderQuickCreateBar(scale, orders, palette, out_commands);

        // 即时操作反馈条
        if (!feedback_msg_.empty() && ImGui::GetTime() < feedback_expire_time_) {
            ImGui::TextColored(palette.healthy, "● %s", feedback_msg_.c_str());
        } else if (!feedback_msg_.empty()) {
            feedback_msg_.clear();
        }

        // 4) 构建按乐观顺序排列的工单列表与筛选结果
        ordered_cards_.clear();
        ordered_cards_.reserve(orders.orders.size());
        if (optimistic_order_ids_.empty()) {
            for (const auto& o : orders.orders) {
                if (pending_deleted_ids_.find(o.order_id) == pending_deleted_ids_.end()) {
                    ordered_cards_.push_back(&o);
                }
            }
        } else {
            std::unordered_map<int32_t, const WorkOrderCard*> by_id;
            by_id.reserve(orders.orders.size() * 2 + 1);
            for (const auto& o : orders.orders) {
                if (pending_deleted_ids_.find(o.order_id) == pending_deleted_ids_.end()) {
                    by_id[o.order_id] = &o;
                }
            }
            for (int32_t oid : optimistic_order_ids_) {
                if (auto it = by_id.find(oid); it != by_id.end()) {
                    ordered_cards_.push_back(it->second);
                    by_id.erase(it);
                }
            }
            for (const auto& o : orders.orders) {
                if (auto it = by_id.find(o.order_id); it != by_id.end()) {
                    ordered_cards_.push_back(it->second);
                }
            }
        }

        visible_cards_.clear();
        visible_cards_.reserve(ordered_cards_.size());
        const std::string_view needle(search_buf_);
        for (const WorkOrderCard* card : ordered_cards_) {
            bool match_state = true;
            switch (state_filter_) {
                case StateFilter::All:              match_state = true; break;
                case StateFilter::Executing:        match_state = (card->board_state == OrderBoardState::Executing); break;
                case StateFilter::Queued:           match_state = (card->board_state == OrderBoardState::Queued); break;
                case StateFilter::Blocked:          match_state = (card->board_state == OrderBoardState::Blocked); break;
                case StateFilter::WaitingCondition: match_state = (card->board_state == OrderBoardState::WaitingCondition); break;
                case StateFilter::Unvalidated:      match_state = (card->board_state == OrderBoardState::Unvalidated); break;
            }
            if (!match_state) {
                continue;
            }
            if (!needle.empty()) {
                const std::string_view title_src =
                    card->title.empty() ? std::string_view(card->raw_job_key)
                                        : std::string_view(card->title);
                const std::string_view title_tr = i18n.translateTerm(title_src, config.glossary_mode);
                const std::string_view react_tr = i18n.translateTerm(card->reaction_name, config.glossary_mode);
                const std::string_view ws_tr = i18n.translateTerm(card->workshop_name, config.glossary_mode);
                const bool hit = matchesTextOrPinyin(title_tr, needle) ||
                                 matchesTextOrPinyin(card->title, needle) ||
                                 matchesTextOrPinyin(card->raw_job_key, needle) ||
                                 matchesTextOrPinyin(react_tr, needle) ||
                                 matchesTextOrPinyin(card->reaction_name, needle) ||
                                 matchesTextOrPinyin(ws_tr, needle) ||
                                 matchesTextOrPinyin(card->workshop_name, needle) ||
                                 matchesTextOrPinyin(card->blocker_reason, needle);
                if (!hit) {
                    continue;
                }
            }
            visible_cards_.push_back(card);
        }

        // 5) 响应式分栏：宽屏左右分栏，窄屏上下分栏
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float body_h = std::max(100.0f * scale, avail.y - 4.0f * scale);
        const bool side_by_side = (avail.x >= 860.0f * scale);

        if (side_by_side) {
            const float gap = 8.0f * scale;
            const float detail_w = std::clamp(avail.x * 0.37f, 320.0f * scale, 480.0f * scale);
            const float queue_w = std::max(260.0f * scale, avail.x - detail_w - gap);
            renderQueuePane(queue_w, body_h, scale, orders, config, i18n, palette, out_commands);
            ImGui::SameLine(0.0f, gap);
            renderDetailPane(detail_w, body_h, scale, orders, config, i18n, fonts, palette, out_commands);
        } else {
            const float gap = 6.0f * scale;
            const float queue_h = std::max(90.0f * scale, (body_h - gap) * 0.54f);
            const float detail_h = std::max(80.0f * scale, body_h - gap - queue_h);
            renderQueuePane(avail.x, queue_h, scale, orders, config, i18n, palette, out_commands);
            renderDetailPane(avail.x, detail_h, scale, orders, config, i18n, fonts, palette, out_commands);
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

} // namespace modern_ui
