#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "modern_ui/contracts.h"
#include "theme.h"

#include "imgui.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace modern_ui {

// M3 工单与车间流水线看板视图层（状态筛选 / 快速维持模板 / 优先级拖拽重排 / 根因诊断与车间绑定）
class M3WorkOrders {
public:
    M3WorkOrders() = default;

    bool isOpen() const noexcept { return open_; }
    void setOpen(bool open);
    void resetSessionState() noexcept;

    // 外部跳转聚焦接口（如从 M4 一键补造缺口装备后直达查看新入队工单）
    void focusExternal(int32_t order_id = -1, bool highlight_latest = true);

    bool render(const ImVec2& display_size,
                float top_bar_h,
                float bottom_reserve,
                float scale,
                const FortressSnapshot& snapshot,
                const ModConfig& config,
                const I18nManager& i18n,
                const FontManager& fonts,
                const ThemePalette& palette,
                std::vector<UiCommand>& out_commands,
                ImVec2* out_win_pos = nullptr,
                ImVec2* out_win_size = nullptr,
                const IconAtlas* icons = nullptr);

private:
    enum class StateFilter : uint8_t {
        All = 0,
        Executing = 1,
        Queued = 2,
        Blocked = 3,
        WaitingCondition = 4,
        Unvalidated = 5,
    };

    struct PendingAmountFreq {
        int16_t amount_total = 1;
        OrderFrequency frequency = OrderFrequency::OneTime;
    };

    struct PendingWorkshopBind {
        int32_t workshop_id = -1;
        int32_t max_workshops = 0;
    };

    void syncOptimisticGeneration(uint64_t generation, const WorkOrdersSnapshot& orders);
    void clearOptimisticState() noexcept;
    void cancelDrag() noexcept;

    int16_t effectiveAmountTotal(const WorkOrderCard& order) const noexcept;
    OrderFrequency effectiveFrequency(const WorkOrderCard& order) const noexcept;
    int32_t effectiveWorkshopId(const WorkOrderCard& order) const noexcept;
    int32_t effectiveMaxWorkshops(const WorkOrderCard& order) const noexcept;
    bool effectiveSuspended(const WorkOrderCard& order) const noexcept;

    void applyOptimisticReorder(const WorkOrdersSnapshot& orders,
                                int32_t moving_order_id,
                                int32_t target_queue_index);

    void renderQuickCreateBar(float scale,
                              const WorkOrdersSnapshot& orders,
                              const FontManager& fonts,
                              const ThemePalette& palette,
                              const IconAtlas* icons,
                              std::vector<UiCommand>& out_commands);

    void renderQueuePane(float width,
                         float height,
                         float scale,
                         const WorkOrdersSnapshot& orders,
                         const ModConfig& config,
                         const I18nManager& i18n,
                         const ThemePalette& palette,
                         const IconAtlas* icons,
                         std::vector<UiCommand>& out_commands);

    void renderDetailPane(float width,
                          float height,
                          float scale,
                          const WorkOrdersSnapshot& orders,
                          const ModConfig& config,
                          const I18nManager& i18n,
                          const FontManager& fonts,
                          const ThemePalette& palette,
                          const IconAtlas* icons,
                          std::vector<UiCommand>& out_commands);

    bool open_ = false;
    StateFilter state_filter_ = StateFilter::All;
    char search_buf_[128] = {};
    int32_t selected_order_id_ = -1;

    // 快速维持模板创建条状态
    OrderQuickTemplate quick_template_ = OrderQuickTemplate::BrewDrinksFromPlants;
    int32_t quick_amount_ = 20;
    int32_t quick_threshold_ = 80;
    OrderFrequency quick_freq_ = OrderFrequency::Daily;

    // 选中工单数量输入框草稿（随选中工单与 generation 同步）
    int32_t draft_order_id_ = -1;
    uint64_t draft_order_gen_ = 0;
    int32_t draft_amount_ = 1;

    // 外部跳转聚焦与最新工单高亮
    bool pending_focus_latest_ = false;
    int32_t highlight_min_order_id_ = -1;
    int32_t max_seen_order_id_ = -1;
    bool scroll_to_selected_ = false;

    // 即时操作反馈条
    std::string feedback_msg_;
    double feedback_expire_time_ = 0.0;

    // 乐观本地覆盖状态（orders_generation 刷新后自动清空）
    uint64_t optimistic_gen_ = 0;
    std::vector<int32_t> optimistic_order_ids_;
    std::unordered_map<int32_t, PendingAmountFreq> pending_amount_freq_;
    std::unordered_map<int32_t, PendingWorkshopBind> pending_workshop_;
    std::unordered_map<int32_t, bool> pending_suspended_;
    std::unordered_set<int32_t> pending_deleted_ids_;

    // 左键拖拽排序状态
    bool drag_active_ = false;
    int32_t drag_order_id_ = -1;
    int32_t drag_start_queue_idx_ = -1;
    int32_t drag_hover_queue_idx_ = -1;

    // 帧内复用缓冲
    std::vector<const WorkOrderCard*> ordered_cards_;
    std::vector<const WorkOrderCard*> visible_cards_;
};

} // namespace modern_ui
