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

// M2 矮人职责调度矩阵视图层（双视图：劳动组矩阵 + 82项精细工种矩阵）
class M2LaborMatrix {
public:
    M2LaborMatrix() = default;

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
                const IconAtlas* icons = nullptr);

private:
    enum class ViewMode : uint8_t {
        WorkDetails = 0,  // 劳动组矩阵（默认）
        ExpertLabors = 1, // 82项精细工种矩阵
    };

    enum class CitizenFilter : uint8_t {
        All = 0,
        Idle = 1,
        OnlyAssigned = 2,
        Military = 3,
        WoundedOrStress = 4,
    };

    enum class ExpertCategory : uint8_t {
        All = 0,
        MiningStone = 1,
        Woodworking = 2,
        FarmingHunt = 3,
        Healthcare = 4,
        Metalsmithing = 5,
        CraftsJewelry = 6,
        Engineering = 7,
        HaulingOther = 8,
    };

    enum class SortKind : uint8_t {
        Name = 0,
        Stress = 1,
        WorkDetailSkill = 2,
        ExpertLaborSkill = 3,
    };

    static uint64_t makeCellKey(int32_t col_id, int32_t unit_id) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(col_id)) << 32) |
               static_cast<uint64_t>(static_cast<uint32_t>(unit_id));
    }

    void syncOptimisticGeneration(uint64_t generation);
    void clearOptimisticState() noexcept;

    bool effectiveWorkDetailMember(const WorkDetailSnapshot& wd, int32_t unit_id) const noexcept;
    WorkDetailMode effectiveWorkDetailMode(const WorkDetailSnapshot& wd) const noexcept;
    bool effectiveExpertLabor(const CitizenLaborRow& row, int32_t labor_id) const noexcept;
    bool effectiveOnlyAssigned(const CitizenLaborRow& row) const noexcept;
    bool effectiveChildrenDoChores(const LaborMatrixSnapshot& labor) const noexcept;

    void beginBrush(bool is_expert, bool target_val, uint64_t generation);
    void applyBrushCell(int32_t col_id,
                        const std::string& wd_raw_name,
                        int32_t unit_id,
                        uint64_t generation);
    void commitBrush(std::vector<UiCommand>& out_commands, uint64_t current_generation = 0);
    void cancelBrush() noexcept;

    void emitBatchTopKWorkDetail(const LaborMatrixSnapshot& labor,
                                 const WorkDetailSnapshot& wd,
                                 const std::vector<size_t>& candidate_indices,
                                 size_t top_k,
                                 std::vector<UiCommand>& out_commands);
    void emitBatchTopKExpertLabor(const LaborMatrixSnapshot& labor,
                                  int32_t labor_id,
                                  const std::vector<size_t>& candidate_indices,
                                  size_t top_k,
                                  std::vector<UiCommand>& out_commands);
    void emitBatchSetWorkDetail(const WorkDetailSnapshot& wd,
                                const LaborMatrixSnapshot& labor,
                                const std::vector<size_t>& target_indices,
                                bool enable,
                                std::vector<UiCommand>& out_commands);
    void emitBatchSetExpertLabor(int32_t labor_id,
                                 const LaborMatrixSnapshot& labor,
                                 const std::vector<size_t>& target_indices,
                                 bool enable,
                                 std::vector<UiCommand>& out_commands);

    bool open_ = false;
    ViewMode view_mode_ = ViewMode::WorkDetails;
    CitizenFilter citizen_filter_ = CitizenFilter::All;
    ExpertCategory expert_category_ = ExpertCategory::All;
    bool show_modern_ui_groups_ = false;
    char search_buf_[128] = {};

    SortKind sort_kind_ = SortKind::Name;
    int32_t sort_col_id_ = -1;
    bool sort_ascending_ = true;

    // 乐观本地覆盖状态（当 snapshot->labor_generation 递增时自动清空）
    uint64_t optimistic_gen_ = 0;
    std::unordered_map<uint64_t, bool> pending_wd_members_;
    std::unordered_map<uint64_t, bool> pending_expert_labors_;
    std::unordered_map<int32_t, WorkDetailMode> pending_wd_modes_;
    std::unordered_map<int32_t, bool> pending_only_assigned_;
    bool has_pending_children_chores_ = false;
    bool pending_children_chores_ = false;

    // 左键拖拽涂刷批选状态
    bool brush_active_ = false;
    bool brush_is_expert_ = false;
    bool brush_target_val_ = false;
    uint64_t brush_generation_ = 0;
    std::unordered_set<uint64_t> brush_visited_;
    std::unordered_map<int32_t, std::vector<int32_t>> brush_touched_;
    std::unordered_map<int32_t, std::string> brush_wd_raw_names_;

    // 列头右键批量操作上下文菜单状态
    bool open_col_menu_ = false;
    bool col_menu_is_expert_ = false;
    int32_t col_menu_target_id_ = -1;

    // 帧内复用索引缓冲（避免每帧重复分配）
    std::vector<size_t> filtered_indices_;
    std::vector<const WorkDetailSnapshot*> visible_wds_;
    std::vector<const LaborDefInfo*> visible_labors_;
};

} // namespace modern_ui
