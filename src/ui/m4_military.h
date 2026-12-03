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

// M4 军团、12月排班涂刷与装备缺口矩阵视图层
class M4Military {
public:
    M4Military() = default;

    bool isOpen() const noexcept { return open_; }
    void setOpen(bool open);
    void resetSessionState() noexcept;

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
                bool* out_jump_to_orders = nullptr,
                const IconAtlas* icons = nullptr);

private:
    enum class ViewMode : uint8_t {
        ScheduleRegime = 0, // 12月排班涂刷矩阵 (Regime)
        EquipmentGaps = 1,  // 士兵装备缺口矩阵 (Assign & Gaps)
    };

    struct PendingCellOverride {
        ScheduleDutyType duty = ScheduleDutyType::OffDuty;
        int32_t min_count = 0;
        int32_t target_id = -1;
    };

    static uint64_t makeScheduleKey(int32_t squad_id, int32_t routine_idx, int32_t month) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(squad_id)) << 24) |
               ((static_cast<uint64_t>(static_cast<uint32_t>(routine_idx)) & 0xFFFFu) << 8) |
               (static_cast<uint64_t>(static_cast<uint32_t>(month)) & 0xFFu);
    }

    static uint64_t makeEquipOrderKey(int32_t squad_id, int32_t unit_id, int32_t slot_kind) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(squad_id)) << 36) ^
               (static_cast<uint64_t>(static_cast<uint32_t>(unit_id)) << 8) ^
               static_cast<uint64_t>(static_cast<uint32_t>(slot_kind & 0xFF));
    }

    void syncOptimisticGeneration(uint64_t generation);
    void clearOptimisticState() noexcept;
    void cancelBrush() noexcept;

    int32_t effectiveCurRoutine(const SquadSnapshot& sq) const noexcept;
    int32_t getEditRoutine(const SquadSnapshot& sq, int32_t routine_count) const noexcept;
    SquadMonthCell effectiveMonthCell(const SquadSnapshot& sq,
                                      int32_t routine_idx,
                                      int32_t month) const;

    void emitReplenishOrder(int32_t squad_id,
                            int32_t unit_id,
                            int32_t slot_kind,
                            const std::string& feedback_desc,
                            std::vector<UiCommand>& out_commands);

    void renderScheduleRegimeView(float scale,
                                  const FortressSnapshot& snapshot,
                                  const MilitarySnapshot& mil,
                                  const ModConfig& config,
                                  const I18nManager& i18n,
                                  const FontManager& fonts,
                                  const ThemePalette& palette,
                                  const IconAtlas* icons,
                                  std::vector<UiCommand>& out_commands);

    void renderEquipmentGapsView(float scale,
                                 const MilitarySnapshot& mil,
                                 const ModConfig& config,
                                 const I18nManager& i18n,
                                 const FontManager& fonts,
                                 const ThemePalette& palette,
                                 const IconAtlas* icons,
                                 std::vector<UiCommand>& out_commands);

    bool open_ = false;
    ViewMode view_mode_ = ViewMode::ScheduleRegime;
    int32_t selected_squad_id_ = -1;

    // 12月排班画笔状态
    ScheduleDutyType brush_duty_ = ScheduleDutyType::Train;
    int32_t brush_min_count_ = 2;
    int32_t selected_burrow_id_ = -1;
    int32_t selected_route_id_ = -1;

    // 每个军团当前正在编辑的班次索引（默认跟随 cur_routine_idx）
    std::unordered_map<int32_t, int32_t> squad_edit_routine_;

    // 左键拖拽连刷状态
    bool brush_active_ = false;
    int32_t brush_squad_id_ = -1;
    int32_t brush_routine_idx_ = 0;
    int32_t brush_last_month_ = -1;
    uint16_t brush_months_mask_ = 0;

    // 装备单元格右键快捷菜单状态
    bool open_slot_menu_ = false;
    int32_t slot_menu_squad_id_ = -1;
    int32_t slot_menu_unit_id_ = -1;
    int32_t slot_menu_slot_idx_ = -1;
    std::string slot_menu_soldier_name_;

    // 补造工单提交反馈条
    bool show_replenish_banner_ = false;
    std::string replenish_banner_text_;
    double replenish_banner_expire_ = 0.0;

    // 乐观本地覆盖状态（military_generation 递增后自动清空）
    uint64_t optimistic_gen_ = 0;
    std::unordered_map<int32_t, int32_t> pending_cur_routine_;
    std::unordered_map<uint64_t, PendingCellOverride> pending_month_cells_;
    std::unordered_set<uint64_t> pending_replenish_keys_;
};

} // namespace modern_ui
