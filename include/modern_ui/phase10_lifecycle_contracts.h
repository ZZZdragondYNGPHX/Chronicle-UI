#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace modern_ui {

enum class LifecycleScreenKind : uint8_t {
    None = 0,
    Title = 1,
    LoadGame = 2,
    SaveGame = 3,
    AdoptRegion = 4,
    ChooseGameType = 5,
    ChooseStartSite = 6,
    SetupDwarfGame = 7,
};

struct SaveTimelineEntry {
    int32_t world_index = -1;
    std::string world_name;
    std::string folder_name;
    int32_t year = 0;
    int32_t save_count = 0;
};

struct SaveSlotEntry {
    int32_t flat_index = -1;
    int32_t world_index = -1;
    std::string fort_name;
    std::string world_name;
    std::string folder_name;
    int32_t year = 0;
    int16_t game_type = 0;
};

struct WorldRegionEntry {
    int32_t region_index = -1;
    std::string display_name;
    std::string folder_name;
};

struct Phase10TitleSnapshot {
    std::string version_text;
    std::string copyright_text;
    int16_t raw_title_mode = 0;
    bool can_continue = false;
    bool can_start_world = false;
    bool can_new_world = false;
    bool can_mods = false;
    bool can_settings = false;
    int32_t active_timeline_index = -1;
    std::vector<SaveTimelineEntry> timelines;
    std::vector<SaveSlotEntry> saves;
    std::vector<WorldRegionEntry> regions;
    std::string status_message;
};

struct Phase10ProgressSnapshot {
    LifecycleScreenKind kind = LifecycleScreenKind::None;
    std::string title;
    std::string stage_key;
    std::string target_name;
    int32_t progress_current = 0;
    int32_t progress_max = 100;
};

struct GameTypeOptionEntry {
    int32_t index = 0;
    int32_t game_type = 0;
    std::string key;
};

struct Phase10ChooseGameTypeSnapshot {
    std::vector<GameTypeOptionEntry> options;
};

struct WorldSiteMarkerEntry {
    int32_t site_id = -1;
    int16_t x = 0;
    int16_t y = 0;
    std::string name;
    int32_t civ_id = -1;
    bool is_own_civ = false;
};

struct EmbarkStartCivEntry {
    int32_t index = 0;
    int32_t entity_id = -1;
    std::string name;
    int32_t population = 0;
    int32_t site_count = 0;
};

struct Phase10SiteSelectSnapshot {
    int32_t world_width = 0;
    int32_t world_height = 0;
    // Packed RGBA8888 (R | G<<8 | B<<16 | A<<24, matching IM_COL32) row-major y * world_width + x.
    std::vector<uint32_t> world_map_rgba;
    std::vector<WorldSiteMarkerEntry> sites;
    int16_t region_x = 0;
    int16_t region_y = 0;
    int16_t embark_min_x = 0;
    int16_t embark_min_y = 0;
    int16_t embark_max_x = 3;
    int16_t embark_max_y = 3;
    int32_t selected_civ_index = 0;
    std::vector<EmbarkStartCivEntry> start_civs;
    int32_t elevation = 0;
    int32_t rainfall = 0;
    int32_t temperature = 0;
    int32_t drainage = 0;
    int32_t volcanism = 0;
    int32_t savagery = 0;
    int32_t evilness = 0;
    bool has_river = false;
    bool is_ocean = false;
    bool is_mountain = false;
    bool has_site_overlap = false;
    int32_t max_embark_dim = 6;
    uint16_t warn_flags = 0;
    bool setting_up_embark = false;
    bool embark_location_valid = false;
};

struct EmbarkSkillDefEntry {
    int32_t skill_id = -1;
    std::string key;
    std::string caption;
    int32_t tab = 0; // 0=Crucial, 1=Labor, 2=Combat, 3=Other
};

struct EmbarkDwarfEntry {
    int32_t index = 0;
    std::string first_name;
    std::string nickname;
    std::string display_name;
    int16_t skill_picks_left = 0;
    // (job_skill id, rating 1..5) for all assigned skills.
    std::vector<std::pair<int32_t, int32_t>> skills;
};

struct EmbarkSupplyEntry {
    int32_t category_id = -1;
    int32_t item_index = -1;
    int32_t item_id = -1;
    int32_t catalog_list_index = -1;
    std::string category_key;
    std::string raw_name;
    std::string display_name;
    int32_t stack_size = 0;
    int32_t unit_cost = 0;
};

struct EmbarkCatalogEntry {
    int32_t category_id = -1;
    int32_t list_index = -1;
    std::string category_key;
    std::string raw_name;
    std::string display_name;
    int32_t unit_cost = 0;
    int32_t chosen_count = 0;
};

struct EmbarkAnimalEntry {
    int32_t etl_index = -1;
    int32_t race_id = -1;
    int16_t caste_id = -1;
    int32_t profession_id = -1;
    std::string raw_name;
    std::string display_name;
    std::string sex_label;
    int32_t unit_cost = 0;
    int32_t chosen_count = 0;
};

struct EmbarkProfileEntry {
    int32_t index = 0;
    std::string name;
};

struct Phase10EmbarkSetupSnapshot {
    bool initial_selection = true;
    bool preparing_embark = false;
    int32_t points_remaining = 0;
    int32_t total_skill_picks_left = 0;
    std::string fort_name;
    std::string fort_translated_name;
    std::string group_name;
    std::string group_translated_name;
    std::vector<EmbarkSkillDefEntry> available_skills;
    std::vector<EmbarkDwarfEntry> dwarves;
    std::vector<EmbarkSupplyEntry> supplies;
    std::vector<EmbarkCatalogEntry> supply_catalog;
    std::vector<EmbarkAnimalEntry> animals;
    std::vector<EmbarkProfileEntry> profiles;
    std::vector<std::string> objections;
};

struct Phase10LifecycleSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    LifecycleScreenKind screen = LifecycleScreenKind::None;
    Phase10TitleSnapshot title;
    Phase10ProgressSnapshot progress;
    Phase10ChooseGameTypeSnapshot choose_game_type;
    Phase10SiteSelectSnapshot site_select;
    Phase10EmbarkSetupSnapshot embark_setup;
};

struct Phase10CommandPayload {
    int32_t world_index = -1;
    int32_t region_index = -1;
    int32_t title_choice_id = -1;
    int32_t game_type_index = -1;
    std::string save_folder;
    int16_t region_x = -1;
    int16_t region_y = -1;
    int16_t embark_w = 0;
    int16_t embark_h = 0;
    int32_t civ_index = -1;
    int32_t dwarf_index = -1;
    int32_t skill_id = -1;
    int32_t category_id = -1;
    int32_t item_index = -1;
    int32_t item_id = -1;
    int32_t catalog_list_index = -1;
    int32_t animal_etl_index = -1;
    int32_t profile_index = -1;
    int32_t delta = 0;
    std::string text_primary;
    std::string text_secondary;
};

} // namespace modern_ui
