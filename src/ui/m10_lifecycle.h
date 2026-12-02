#pragma once

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "modern_ui/contracts.h"
#include "theme.h"

#include "imgui.h"

#include <cstdint>
#include <string>
#include <vector>

namespace modern_ui {

// Phase 10 — M10 系统全生命周期现代接管层
// 覆盖：标题主页、读档/存盘/世界展开进度卡、游戏模式选择、交互式世界选址地图、七矮人出发整备工作台
class M10Lifecycle {
public:
    M10Lifecycle() = default;

    // 退出 SystemLifecycle 时清空全部瞬态编辑草稿、搜索过滤与弹窗状态
    void resetSessionState() noexcept;

    void render(const ImVec2& display_size,
                float scale,
                const FortressSnapshot& snapshot,
                const ModConfig& config,
                const I18nManager& i18n,
                const FontManager& fonts,
                const ThemePalette& palette,
                const IconAtlas& icons,
                std::vector<UiCommand>& out_commands,
                bool* out_toggle_settings);

private:
    enum class TitleRightTab : uint8_t {
        ContinueSaves = 0,
        ExistingWorlds = 1,
    };

    enum class EmbarkTab : uint8_t {
        Dwarves = 0,
        Supplies = 1,
        Animals = 2,
    };

    void renderTitleScreen(const ImVec2& display_size,
                           float scale,
                           const Phase10TitleSnapshot& title,
                           const ModConfig& config,
                           const I18nManager& i18n,
                           const FontManager& fonts,
                           const ThemePalette& palette,
                           const IconAtlas& icons,
                           std::vector<UiCommand>& out_commands,
                           bool* out_toggle_settings);

    void renderProgressScreen(const ImVec2& display_size,
                              float scale,
                              LifecycleScreenKind screen_kind,
                              const Phase10ProgressSnapshot& progress,
                              const ModConfig& config,
                              const I18nManager& i18n,
                              const FontManager& fonts,
                              const ThemePalette& palette);

    void renderChooseGameTypeScreen(const ImVec2& display_size,
                                    float scale,
                                    const Phase10ChooseGameTypeSnapshot& choose,
                                    const ModConfig& config,
                                    const I18nManager& i18n,
                                    const FontManager& fonts,
                                    const ThemePalette& palette,
                                    std::vector<UiCommand>& out_commands);

    void renderSiteSelectScreen(const ImVec2& display_size,
                                float scale,
                                const Phase10SiteSelectSnapshot& site,
                                const FontManager& fonts,
                                const ThemePalette& palette,
                                std::vector<UiCommand>& out_commands);

    void renderEmbarkSetupScreen(const ImVec2& display_size,
                                 float scale,
                                 const Phase10EmbarkSetupSnapshot& embark,
                                 const ModConfig& config,
                                 const I18nManager& i18n,
                                 const FontManager& fonts,
                                 const ThemePalette& palette,
                                 std::vector<UiCommand>& out_commands);

    void renderEmbarkDwarvesTab(float scale,
                                const Phase10EmbarkSetupSnapshot& embark,
                                const ModConfig& config,
                                const I18nManager& i18n,
                                const ThemePalette& palette,
                                std::vector<UiCommand>& out_commands);

    void renderEmbarkSuppliesTab(float scale,
                                 const Phase10EmbarkSetupSnapshot& embark,
                                 const ModConfig& config,
                                 const I18nManager& i18n,
                                 const ThemePalette& palette,
                                 std::vector<UiCommand>& out_commands);

    void renderEmbarkAnimalsTab(float scale,
                                const Phase10EmbarkSetupSnapshot& embark,
                                const ModConfig& config,
                                const I18nManager& i18n,
                                const ThemePalette& palette,
                                std::vector<UiCommand>& out_commands);

    void syncEmbarkNameDrafts(const Phase10EmbarkSetupSnapshot& embark);
    void syncSelectedDwarfDrafts(const EmbarkDwarfEntry& dwarf);

    // 视图 A（标题页）瞬态状态
    bool title_tab_initialized_ = false;
    TitleRightTab title_tab_ = TitleRightTab::ContinueSaves;
    int32_t selected_timeline_world_index_ = -1;
    char save_search_[128]{};
    char region_search_[128]{};

    // 视图 D（世界选址）拖拽去重状态
    int32_t site_drag_last_x_ = -1;
    int32_t site_drag_last_y_ = -1;

    // 视图 E（出发准备）瞬态编辑与筛选状态
    EmbarkTab embark_tab_ = EmbarkTab::Dwarves;
    int32_t selected_dwarf_index_ = 0;
    int32_t selected_profile_index_ = 0;
    int32_t skill_tab_filter_ = -1; // -1=全部, 0=核心, 1=劳动, 2=战斗, 3=其他
    int32_t supply_category_filter_ = -1; // -1=全部
    bool supplies_show_catalog_ = false;
    bool animals_chosen_only_ = false;
    bool open_embark_confirm_popup_ = false;

    char skill_search_[128]{};
    char supply_search_[128]{};
    char animal_search_[128]{};

    char fort_name_buf_[64]{};
    char group_name_buf_[64]{};
    std::string synced_fort_name_;
    std::string synced_group_name_;
    bool names_synced_ = false;

    int32_t synced_dwarf_index_ = -1;
    char dwarf_first_buf_[64]{};
    char dwarf_nick_buf_[64]{};
    std::string synced_dwarf_first_;
    std::string synced_dwarf_nick_;
};

} // namespace modern_ui
