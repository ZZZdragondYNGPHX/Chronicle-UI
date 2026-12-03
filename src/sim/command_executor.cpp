#include "command_executor.h"
#include "bridge/renderer_hook.h"
#include "phase3_orders_military.h"
#include "phase7_construction.h"
#include "phase8_zones_inspector_stocks.h"
#include "phase9_civic_trade_ledgers.h"
#include "phase10_lifecycle.h"
#include "config/config_store.h"
#include "ColorText.h"
#include "modules/Gui.h"
#include "modules/Buildings.h"
#include "df/building.h"
#include "df/building_civzonest.h"
#include "df/graphic.h"
#include "df/enabler.h"
#include "df/game_mode.h"
#include "df/interface_breakdown_types.h"
#include "df/interface_key.h"
#include "df/tile_designation.h"
#include "df/viewscreen.h"
#include "df/viewscreen_dwarfmodest.h"
#include "df/viewscreen_export_regionst.h"
#include "df/viewscreen_game_cleanerst.h"
#include "df/viewscreen_savegamest.h"
#include "df/viewscreen_titlest.h"
#include <SDL.h>
#include <set>
#include "modules/Maps.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/gamest.h"
#include "df/occupation.h"
#include "df/plotinfost.h"
#include "df/unit.h"
#include "df/work_detail.h"
#include "df/world.h"
#include "df/global_objects.h"
#include <algorithm>
#include <iterator>
namespace modern_ui {
namespace {
bool saveScreenActive() {
    return DFHack::Gui::getViewscreenByType<df::viewscreen_savegamest>(0) != nullptr ||
           DFHack::Gui::getViewscreenByType<df::viewscreen_export_regionst>(0) != nullptr ||
           DFHack::Gui::getViewscreenByType<df::viewscreen_game_cleanerst>(0) != nullptr;
}
bool fortressLoaded() {
    using namespace df::global;
    return DFHack::World::IsSiteLoaded() && world && plotinfo && gamemode && *gamemode == df::game_mode::DWARF;
}
void requestRedraw(int16_t count = 1) {
    if(df::global::gps) df::global::gps->force_full_display_count = std::max(df::global::gps->force_full_display_count, count);
    if(df::global::enabler) df::global::enabler->flag.whole |= 1;
}
bool isValidLabor(int labor) { return labor >= 0 && labor < 83 && labor != 76; }
bool isToolLabor(int labor) { return labor == 0 || labor == 10 || labor == 44; }
bool isLaborLockedByOccupation(const df::unit* u, int labor) {
    if(!u || labor < 18 || labor > 20) return false;
    uint8_t locks = 0;
    for(const auto occupation : u->occupations) {
        if(!occupation) continue;
        switch(occupation->type) {
        case df::occupation_type::DOCTOR: locks |= 0x7u; break;
        case df::occupation_type::DIAGNOSTICIAN: locks |= 0x1u; break;
        case df::occupation_type::SURGEON: locks |= 0x2u; break;
        case df::occupation_type::BONE_DOCTOR: locks |= 0x4u; break;
        default: break;
        }
    }
    return (locks & (1u << (labor - 18))) != 0;
}
bool isAssignableAdultCitizen(df::unit* u) {
    using namespace DFHack;
    return u && Units::isOwnCiv(u) && Units::isOwnGroup(u) && Units::isActive(u) &&
           !Units::isDead(u) && !u->flags2.bits.visitor && !u->flags3.bits.ghostly &&
           ENUM_ATTR(profession, can_assign_labor, u->profession) &&
           !Units::isBaby(u) && !Units::isChild(u) && u->profession != df::profession::DRUNK;
}
bool isAutolaborManaged(const df::work_detail* wd) { return wd->name.rfind("auto:", 0) == 0; }
bool normalizeIds(std::vector<int32_t>& ids) {
    const bool changed = !std::is_sorted(ids.begin(), ids.end()) || std::adjacent_find(ids.begin(), ids.end()) != ids.end();
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return changed;
}
bool setMembership(std::vector<int32_t>& ids, int32_t id, bool enabled) {
    const auto it = std::lower_bound(ids.begin(), ids.end(), id);
    const bool present = it != ids.end() && *it == id;
    if(present == enabled) return false;
    if(enabled) ids.insert(it, id); else ids.erase(it);
    return true;
}
df::work_detail* findWorkDetail(const UiCommand& command, DFHack::color_ostream& out) {
    const auto& details = df::global::plotinfo->labor_info.work_details;
    df::work_detail* result = nullptr;
    if(command.work_detail_index >= 0 && static_cast<size_t>(command.work_detail_index) < details.size() &&
       details[command.work_detail_index] && details[command.work_detail_index]->name == command.work_detail_raw_name) {
        result = details[command.work_detail_index];
    } else {
        for(auto wd : details) if(wd && wd->name == command.work_detail_raw_name) {
            if(result) {
                out.printerr("chronicle-ui: work detail name is ambiguous; refresh and retry.\n");
                return nullptr;
            }
            result = wd;
        }
    }
    if(!result) out.printerr("chronicle-ui: work detail no longer exists; refresh and retry.\n");
    else if(isAutolaborManaged(result)) {
        out.printerr("chronicle-ui: auto: work details are managed by autolabor.\n");
        return nullptr;
    }
    return result;
}
void recomputeCitizens(bool children_only = false) {
    for(auto unit : df::global::world->units.active)
        if(unit && !DFHack::Units::isDead(unit) && DFHack::Units::isCitizen(unit) &&
           (!children_only || DFHack::Units::isChild(unit))) DFHack::Units::setAutomaticProfessions(unit);
}
size_t validLaborCount(const df::work_detail* wd) {
    size_t count = 0;
    for(int i = 0; i < static_cast<int>(kUnitLaborCount); ++i)
        if(isValidLabor(i) && wd->allowed_labors[i]) ++count;
    return count;
}
std::string managedName(int labor) {
    return "chronicle-ui:" + std::string(ENUM_KEY_STR(unit_labor, static_cast<df::unit_labor>(labor)));
}
bool setExpertLabor(const UiCommand& command, DFHack::color_ostream& out) {
    using namespace DFHack;
    const int labor = command.labor_id;
    if(!isValidLabor(labor)) {
        out.printerr("chronicle-ui: invalid or reserved labor id {}.\n", command.labor_id);
        return false;
    }
    auto& details = df::global::plotinfo->labor_info.work_details;
    for(auto wd : details) if(wd && isAutolaborManaged(wd) && wd->allowed_labors[labor]) {
        out.printerr("chronicle-ui: labor is managed by an auto: work detail.\n");
        return false;
    }
    std::vector<int32_t> targets;
    bool requested_assignable = false;
    for(int32_t id : command.unit_ids) {
        const auto unit = df::unit::find(id);
        if(!isAssignableAdultCitizen(unit)) continue;
        requested_assignable = true;
        if(!isLaborLockedByOccupation(unit, labor)) targets.push_back(id);
    }
    normalizeIds(targets);
    if(targets.empty()) {
        if(requested_assignable) out.printerr("chronicle-ui: labor is locked by hospital occupation.\n");
        return false;
    }

    struct AdultLabors { df::unit* unit; std::array<bool, kUnitLaborCount> active; };
    std::vector<AdultLabors> adults;
    for(auto unit : df::global::world->units.active)
        if(isAssignableAdultCitizen(unit)) adults.push_back({unit, unit->status.labors});
    const auto membersBefore = [&adults](int labor) {
        std::vector<int32_t> ids;
        ids.reserve(adults.size());
        for(const auto& adult : adults) if(adult.active[labor]) ids.push_back(adult.unit->id);
        normalizeIds(ids);
        return ids;
    };
    const std::string target_name = managedName(labor);
    const auto builtinSingle = [&details](int id) -> df::work_detail* {
        for(auto wd : details)
            if(wd && !isAutolaborManaged(wd) && wd->flags.bits.no_modify &&
               wd->allowed_labors[id] && validLaborCount(wd) == 1) return wd;
        return nullptr;
    };
    df::work_detail* authoritative = builtinSingle(labor);
    std::array<bool, kUnitLaborCount> needs_preservation{};
    std::array<df::work_detail_icon_type, kUnitLaborCount> sibling_icons{};
    std::array<bool, kUnitLaborCount> needs_managed{};
    const auto loses_siblings = [labor, &target_name](const df::work_detail* wd) {
        return !isAutolaborManaged(wd) && (wd->flags.bits.no_modify ?
            wd->allowed_labors[labor] && wd->flags.bits.mode != df::work_detail_mode::NobodyDoesThis : wd->name == target_name);
    };
    for(auto wd : details) {
        if(!wd) continue;
        if(loses_siblings(wd)) {
            for(int i = 0; i < static_cast<int>(kUnitLaborCount); ++i) {
                if(i == labor || !isValidLabor(i) || !wd->allowed_labors[i]) continue;
                needs_preservation[i] = true;
                sibling_icons[i] = wd->icon;
                needs_managed[i] = builtinSingle(i) == nullptr;
            }
        }
    }
    needs_managed[labor] = authoritative == nullptr;
    // A user-renamed protected detail must never be repurposed as our own detail.
    for(size_t i = 0; i < kUnitLaborCount; ++i) if(needs_managed[i]) {
        const auto name = managedName(static_cast<int>(i));
        for(auto wd : details) if(wd && wd->name == name && wd->flags.bits.no_modify) {
            out.printerr("chronicle-ui: protected work detail conflicts with {}.\n", name);
            return false;
        }
    }
    const auto ensureManaged = [&details, &builtinSingle, labor](int id, df::work_detail_icon_type icon) {
        if(id != labor) if(auto builtin = builtinSingle(id)) return builtin;
        const auto name = managedName(id);
        df::work_detail* result = nullptr;
        for(auto it = details.begin(); it != details.end();) {
            auto wd = *it;
            if(!wd || wd->name != name || wd->flags.bits.no_modify) { ++it; continue; }
            const auto count = validLaborCount(wd);
            if(!result && (id == labor || count == 0 || (count == 1 && wd->allowed_labors[id]))) {
                result = wd;
            } else if(id != labor) {
                // Preserve the custom remainder without colliding with the single-labor authority.
                wd->allowed_labors[id] = false;
                if(std::none_of(wd->allowed_labors.begin(), wd->allowed_labors.end(), [](bool on) { return on; })) {
                    it = details.erase(it);
                    delete wd;
                    continue;
                }
                std::string custom_name = "custom:" + name;
                while(std::any_of(details.begin(), details.end(), [&](const auto other) {
                    return other && other->name == custom_name;
                })) custom_name = "custom:" + custom_name;
                wd->name = custom_name;
            }
            ++it;
        }
        if(!result) {
            result = df::allocate<df::work_detail>();
            result->name = name;
            result->flags.whole = 0;
            details.push_back(result);
        }
        result->icon = icon;
        result->flags.bits.no_modify = false;
        result->flags.bits.cannot_be_everybody = isToolLabor(id);
        result->flags.bits.mode = df::work_detail_mode::OnlySelectedDoesThis;
        result->allowed_labors.fill(false);
        result->allowed_labors[id] = true;
        return result;
    };
    // Iterate a pointer copy: sibling creation can reallocate the original vector.
    const auto original_details = details;
    // Capture only coverage being replaced; untouched details retain their own grants and suppression.
    std::array<bool, kUnitLaborCount> sib_everybody{};
    std::array<bool, kUnitLaborCount> sib_only_selected{};
    std::array<std::vector<int32_t>, kUnitLaborCount> sib_everybody_units;
    std::array<std::vector<int32_t>, kUnitLaborCount> sib_selected_units;
    for(int i = 0; i < static_cast<int>(kUnitLaborCount); ++i) if(needs_preservation[i]) {
        const auto builtin = builtinSingle(i);
        const auto name = managedName(i);
        for(auto wd : original_details) {
            if(!wd) continue;
            const bool merged_into_sibling = builtin ? (wd == builtin) : (!wd->flags.bits.no_modify && wd->name == name);
            if(!wd->allowed_labors[i] || !(loses_siblings(wd) || merged_into_sibling)) continue;
            const auto mode = wd->flags.bits.mode;
            sib_everybody[i] = sib_everybody[i] || (mode == df::work_detail_mode::EverybodyDoesThis && !isToolLabor(i));
            sib_only_selected[i] = sib_only_selected[i] || mode == df::work_detail_mode::OnlySelectedDoesThis;
            if(mode == df::work_detail_mode::EverybodyDoesThis || mode == df::work_detail_mode::OnlySelectedDoesThis) {
                auto& everybody = sib_everybody_units[i];
                everybody.insert(everybody.end(), wd->assigned_units.begin(), wd->assigned_units.end());
            }
            if(mode == df::work_detail_mode::OnlySelectedDoesThis) {
                auto& selected = sib_selected_units[i];
                selected.insert(selected.end(), wd->assigned_units.begin(), wd->assigned_units.end());
            }
        }
        normalizeIds(sib_everybody_units[i]);
        normalizeIds(sib_selected_units[i]);
    }
    for(int i = 0; i < static_cast<int>(kUnitLaborCount); ++i) if(needs_preservation[i]) {
        auto sibling = ensureManaged(i, sibling_icons[i]);
        if(sib_everybody[i] && !sibling->flags.bits.cannot_be_everybody && !isToolLabor(i)) {
            sibling->flags.bits.mode = df::work_detail_mode::EverybodyDoesThis;
            sibling->assigned_units = sib_everybody_units[i];
        } else if(sib_only_selected[i]) {
            sibling->flags.bits.mode = df::work_detail_mode::OnlySelectedDoesThis;
            sibling->assigned_units = sib_selected_units[i];
        } else {
            sibling->flags.bits.mode = df::work_detail_mode::NobodyDoesThis;
            sibling->assigned_units.clear();
        }
    }
    const auto remaining_details = details;
    for(auto wd : remaining_details) {
        if(!wd || isAutolaborManaged(wd) || !wd->allowed_labors[labor]) continue;
        normalizeIds(wd->assigned_units);
        if(wd->flags.bits.no_modify) {
            if(wd != authoritative) wd->flags.bits.mode = df::work_detail_mode::NobodyDoesThis;
        } else if(wd->name != target_name) {
            wd->allowed_labors[labor] = false;
            if((wd->name.rfind("chronicle-ui:", 0) == 0 || wd->name.rfind("modern-ui:", 0) == 0) &&
               std::none_of(wd->allowed_labors.begin(), wd->allowed_labors.end(), [](bool on) { return on; })) {
                details.erase(std::find(details.begin(), details.end(), wd));
                delete wd;
            }
        }
    }
    if(!authoritative) authoritative = ensureManaged(labor, df::work_detail_icon_type::CUSTOM_1);
    // The builtin, when present, is the sole authority; also discard duplicate managed details.
    for(auto it = details.begin(); it != details.end();) {
        auto wd = *it;
        if(wd && wd != authoritative && wd->name == target_name && !wd->flags.bits.no_modify) {
            it = details.erase(it);
            delete wd;
        } else ++it;
    }
    authoritative->flags.bits.mode = df::work_detail_mode::OnlySelectedDoesThis;
    authoritative->assigned_units = membersBefore(labor);
    for(int32_t id : targets) setMembership(authoritative->assigned_units, id, command.bool_arg);
    recomputeCitizens();
    return true;
}
}
void CommandQueue::push(std::vector<UiCommand> commands) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.insert(pending_.end(),std::make_move_iterator(commands.begin()),std::make_move_iterator(commands.end()));
}
std::vector<UiCommand> CommandQueue::drain() { std::lock_guard<std::mutex> lock(mutex_); std::vector<UiCommand> result; result.swap(pending_); return result; }
void CommandQueue::clear() { std::lock_guard<std::mutex> lock(mutex_); pending_.clear(); }
void CommandExecutor::preUpdateSystemSave(SystemSaveState& save) {
    using namespace df::global;
    if(!save.arm_autosave_before_core) return;
    save.arm_autosave_before_core = false;
    if(!fortressLoaded() || !plotinfo) {
        save.pending = false;
        save.quit_after_title = false;
        return;
    }
    auto& main = plotinfo->main;
    main.autosave_request = true; main.autosave_timer = 5;
    main.save_progress.substage = static_cast<df::save_substage>(0); main.save_progress.stage = 0;
    auto& info = main.save_progress.info;
    info.nemesis_save_file_id.clear(); info.nemesis_member_idx.clear(); info.units.clear();
    info.cur_unit_chunk = nullptr; info.cur_unit_chunk_num = -1; info.units_offloaded = -1;
    if(game) game->main_interface.options.open = false;
    save.previous_request = true;
}
void CommandExecutor::updateSystemSave(MapSelectionState& selection, SystemSaveState& save, DFHack::color_ostream& out) {
    using namespace df::global;
    const auto identity = fortressLoaded() ? world : nullptr;
    if(save.quit_after_title && !identity) {
        if(auto* scr = DFHack::Gui::getCurViewscreen(true); strict_virtual_cast<df::viewscreen_titlest>(scr) != nullptr) {
            save.quit_after_title = false;
            scr->breakdown_level = df::interface_breakdown_types::QUIT;
        }
    }
    const int32_t site = identity ? DFHack::World::GetCurrentSiteId() : -1;
    if(save.world_identity != identity || save.site_id != site) {
        const bool keep_quit_after_title = save.quit_after_title;
        selection = {}; save = {}; save.world_identity = identity; save.site_id = site;
        save.quit_after_title = keep_quit_after_title;
        return;
    }
    const bool still_saving = identity && (
        save.arm_autosave_before_core ||
        plotinfo->main.autosave_request ||
        saveScreenActive() ||
        (game && game->main_interface.options.do_manual_save));
    if(save.pending && save.previous_request && !still_saving) {
        if(save.action == SystemSaveAction::SaveAndContinue) {
            save.pending = false;
        } else if(save.action == SystemSaveAction::SaveAndReturnToTitle || save.action == SystemSaveAction::SaveAndQuitGame) {
            auto* dwarf_vs = strict_virtual_cast<df::viewscreen_dwarfmodest>(DFHack::Gui::getCurViewscreen(true));
            if(!dwarf_vs) {
                // Wait until any transient modal child screen closes so feed() targets viewscreen_dwarfmodest.
                save.previous_request = true;
                return;
            }
            const auto action = save.action;
            save.pending = false;
            if(game && gps && enabler) {
                if(action == SystemSaveAction::SaveAndQuitGame) save.quit_after_title = true;
                auto& opt = game->main_interface.options;
                opt.open = true;
                opt.context = df::options_context_type::MAIN_DWARF;
                opt.fort_quit_without_saving_confirm = true;
                const int32_t gx = std::max(0, gps->dimx / 2 - 26);
                const int32_t gy = std::max(0, gps->dimy / 2 + 3);
                const int32_t tw = std::max(1, gps->tile_pixel_x);
                const int32_t th = std::max(1, gps->tile_pixel_y);
                gps->mouse_x = gx;
                gps->mouse_y = gy;
                gps->precise_mouse_x = gx * tw + tw / 2;
                gps->precise_mouse_y = gy * th + th / 2;
                enabler->tracking_on = 1;
                enabler->mouse_lbut = 1;
                enabler->mouse_lbut_down = 0;
                std::set<df::interface_key> keys;
                game->main_interface.help.open = false;
                // Bypass native popup input interception without transferring ownership.
                std::vector<df::popup_message*> popups;
                if(world) world->status.popups.swap(popups);
                dwarf_vs->feed(&keys);
                if(world) world->status.popups.swap(popups);
                enabler->mouse_lbut = 0;
                enabler->tracking_on = 0;
                gps->precise_mouse_x = -1;
                gps->precise_mouse_y = -1;
            } else {
                save.quit_after_title = false;
                out.printerr("chronicle-ui: save completed but engine state unavailable for unloading fortress.\n");
            }
        } else {
            save.pending = false;
        }
    }
    save.previous_request = still_saving;
}
bool CommandExecutor::execute(const std::vector<UiCommand>& commands,const ViewportState& viewport,ConfigStore& store,ModConfig& config,
                              MapSelectionState& selection,SystemSaveState& save,DFHack::color_ostream& out) {
    using namespace df::global;
    bool mutated = false;
    for(const auto& command:commands) {
        if(command.type >= CommandType::SetWorkDetailMembership && command.type <= CommandType::SetChildrenDoChores) {
            if(!DFHack::World::IsSiteLoaded() || !world || !plotinfo) {
                out.printerr("chronicle-ui: labor commands require a loaded fortress site.\n");
                continue;
            }
            if(game && game->external_flag.bits.automatic_professions_disabled) {
                out.printerr("chronicle-ui: labor changes unavailable while automatic professions are disabled.\n");
                continue;
            }
        }
        if(command.type >= CommandType::PanCamera && command.type <= CommandType::TriggerSystemSave && !fortressLoaded()) {
            out.printerr("chronicle-ui: map and system commands require a loaded fortress site.\n");
            continue;
        }
        switch(command.type) {
        case CommandType::LifecycleTitleLoadSave:
        case CommandType::LifecycleTitleStartWorld:
        case CommandType::LifecycleTitleOpenNative:
        case CommandType::LifecycleTitleQuit:
        case CommandType::LifecycleChooseGameType:
        case CommandType::LifecycleSiteSetLocation:
        case CommandType::LifecycleSiteSelectCiv:
        case CommandType::LifecycleSiteConfirmEmbark:
        case CommandType::LifecycleSiteBackToTitle:
        case CommandType::LifecycleEmbarkEnterCustom:
        case CommandType::LifecycleEmbarkQuickStart:
        case CommandType::LifecycleEmbarkSetDwarfName:
        case CommandType::LifecycleEmbarkAdjustSkill:
        case CommandType::LifecycleEmbarkAdjustSupply:
        case CommandType::LifecycleEmbarkAdjustAnimal:
        case CommandType::LifecycleEmbarkSetNames:
        case CommandType::LifecycleEmbarkApplyProfile:
        case CommandType::LifecycleEmbarkLaunch:
        case CommandType::LifecycleEmbarkBackToSite:
        case CommandType::LifecycleToggleLegacyPassthrough:
            mutated |= executePhase10Command(command,out);
            break;
        case CommandType::AppointNoblePosition:
        case CommandType::SetBookkeeperPrecision:
        case CommandType::SetTradeDepotFlags:
        case CommandType::SetItemTradeMark:
        case CommandType::ExecuteCaravanTrade:
        case CommandType::SetDiplomacyImportPriority:
        case CommandType::ConcludeDiplomacyMeeting:
        case CommandType::ResolvePetition:
        case CommandType::DispatchSquadMission:
        case CommandType::CancelSquadMission:
        case CommandType::ScheduleInterrogation:
        case CommandType::ConvictCrimeSuspect:
        case CommandType::AssignArtifactPedestal:
            mutated |= executePhase9Command(command,out);
            break;
        case CommandType::PaintStockpileBox:
        case CommandType::ConfigureStockpile:
        case CommandType::SetStockpileLink:
        case CommandType::PaintCivzoneBox:
        case CommandType::ConfigureCivzone:
        case CommandType::AttachCivzoneLocation:
        case CommandType::SetCivzoneAnimal:
        case CommandType::SetBarracksSquad:
        case CommandType::CreateBurrow:
        case CommandType::RenameBurrow:
        case CommandType::DeleteBurrow:
        case CommandType::PaintBurrowBox:
        case CommandType::SetBurrowUnit:
        case CommandType::SetBurrowPaused:
        case CommandType::SetUnitNickname:
        case CommandType::ExpelUnit:
        case CommandType::SetAnimalSlaughter:
        case CommandType::SetAnimalGelding:
        case CommandType::SetBuildingSuspended:
        case CommandType::DeconstructBuilding:
        case CommandType::AddWorkshopJob:
        case CommandType::RemoveWorkshopJob:
        case CommandType::ReorderWorkshopJob:
        case CommandType::SetWorkshopJobRepeat:
        case CommandType::SetWorkshopJobSuspended:
        case CommandType::SetWorkshopProfile:
        case CommandType::SetFarmPlotConfig:
        case CommandType::SetRoomOwner:
        case CommandType::ApplyStockGroupAction:
        case CommandType::SetKitchenPermission:
        case CommandType::SetEconomicStone:
            mutated |= executePhase8Command(command,selection,out);
            break;
        case CommandType::ApplyDesignationBox:
        case CommandType::PlaceBlueprint:
        case CommandType::ConfigureTrackStop:
        case CommandType::LinkMechanismTrigger:
        case CommandType::PullLever:
        case CommandType::CreateHaulingRoute:
        case CommandType::AddHaulingStop:
        case CommandType::RemoveHaulingStop:
        case CommandType::DeleteHaulingRoute:
            mutated |= executePhase7Command(command,out);
            break;
        case CommandType::PanCamera: {
            if(!window_x || !window_y) { out.printerr("chronicle-ui: camera globals unavailable.\n"); break; }
            plotinfo->follow_unit = -1; plotinfo->follow_item = -1;
            const int32_t max_x = std::max(0, world->map.x_count - std::max(1, viewport.map_dim_x));
            const int32_t max_y = std::max(0, world->map.y_count - std::max(1, viewport.map_dim_y));
            *window_x = static_cast<int32_t>(std::clamp<int64_t>(int64_t{*window_x} + command.pan_dx, 0, max_x));
            *window_y = static_cast<int32_t>(std::clamp<int64_t>(int64_t{*window_y} + command.pan_dy, 0, max_y));
            requestRedraw(); break;
        }
        case CommandType::StepZLevel:
            if(window_z) {
                *window_z = static_cast<int32_t>(std::clamp<int64_t>(int64_t{*window_z} + command.pan_dz, 0, std::max(0, world->map.z_count - 1)));
                requestRedraw();
            } else out.printerr("chronicle-ui: Z camera global unavailable.\n");
            break;
        case CommandType::ZoomViewport: {
            if(!gps || !enabler || !window_x || !window_y) { out.printerr("chronicle-ui: viewport globals unavailable.\n"); break; }
            const int32_t old_zoom = (!gps->main_thread_requesting_reshape && viewport.viewport_zoom_factor > 0)
                ? viewport.viewport_zoom_factor
                : gps->viewport_zoom_factor;
            const int32_t new_zoom = command.zoom_delta == 0 ? 128 : static_cast<int32_t>(std::clamp<int64_t>(int64_t{old_zoom} + command.zoom_delta, 32, 256));
            if(new_zoom == old_zoom) break;
            if(command.target_coord.valid() && DFHack::Maps::isValidTilePos(command.target_coord.x, command.target_coord.y, command.target_coord.z)) {
                // Dimensions belong to the last rendered viewport; several wheel
                // commands can arrive before the pending reshape is performed.
                const int32_t dimension_zoom = std::max(1, viewport.viewport_zoom_factor);
                const int32_t new_dim_x = std::max(1, static_cast<int32_t>(int64_t{viewport.map_dim_x} * dimension_zoom / new_zoom));
                const int32_t new_dim_y = std::max(1, static_cast<int32_t>(int64_t{viewport.map_dim_y} * dimension_zoom / new_zoom));
                *window_x = zoomAnchoredWindow(*window_x, command.target_coord.x, old_zoom, new_zoom, std::max(0, world->map.x_count - new_dim_x));
                *window_y = zoomAnchoredWindow(*window_y, command.target_coord.y, old_zoom, new_zoom, std::max(0, world->map.y_count - new_dim_y));
            }
            gps->viewport_zoom_factor = new_zoom;
            gps->main_thread_requesting_reshape = true;
            enabler->must_do_render_things_before_display = true;
            requestRedraw(2); break;
        }
        case CommandType::SelectMapTile: {
            const auto p = command.target_coord;
            if(!p.valid() || !DFHack::Maps::isValidTilePos(p.x, p.y, p.z)) { out.printerr("chronicle-ui: invalid map selection.\n"); break; }
            DFHack::Gui::setCursorCoords(-30000, -30000, -30000);
            plotinfo->follow_unit = -1; plotinfo->follow_item = -1;
            world->selected_building = nullptr;
            if(game) {
                auto& vs = game->main_interface.view_sheets;
                vs.open = false; vs.active_id = -1; vs.viewing_bldid = -1;
                vs.viewing_unid.clear(); vs.viewing_itid.clear();
            }
            selection = {}; selection.selected_coord = p;
            const auto des = DFHack::Maps::getTileDesignation(df::coord(p.x, p.y, p.z));
            if(des && !des->bits.hidden) {
                for(auto unit : world->units.active) {
                    if(!unit || DFHack::Units::isDead(unit) || DFHack::Units::isHidden(unit) ||
                       DFHack::Units::getPosition(unit) != df::coord(p.x, p.y, p.z)) continue;
                    selection.selected_unit_id = unit->id;
                    if(DFHack::Units::isCitizen(unit)) break;
                }
                auto building = DFHack::Buildings::findAtTile(df::coord(p.x, p.y, p.z));
                if(!building) {
                    std::vector<df::building_civzonest*> zones;
                    DFHack::Buildings::findCivzonesAt(&zones, df::coord(p.x, p.y, p.z));
                    if(!zones.empty()) building = zones.front();
                }
                if(building) selection.selected_building_id = building->id;
            }
            requestRedraw(); break;
        }
        case CommandType::ClearMapSelection:
            selection = {};
            plotinfo->follow_unit = -1; plotinfo->follow_item = -1;
            world->selected_building = nullptr;
            if(game) {
                auto& vs = game->main_interface.view_sheets;
                vs.open = false; vs.active_id = -1; vs.viewing_bldid = -1;
                vs.viewing_unid.clear(); vs.viewing_itid.clear();
            }
            DFHack::Gui::setCursorCoords(-30000, -30000, -30000);
            requestRedraw(); break;
        case CommandType::SetSimSpeed: {
            if(!enabler) { out.printerr("chronicle-ui: simulation clock unavailable.\n"); break; }
            const auto fps = std::clamp(command.sim_fps_target, 10, 1000);
            requestBridgeSimSpeed(enabler, fps);
            enabler->frame_timings.clear(); enabler->frame_sum = 0;
            enabler->frame_last = static_cast<int32_t>(SDL_GetTicks()); enabler->calculated_fps = fps;
            break;
        }
        case CommandType::TriggerSystemSave: {
            const bool active_save = save.pending || save.arm_autosave_before_core || plotinfo->main.autosave_request ||
                saveScreenActive() ||
                (game && game->main_interface.options.do_manual_save);
            if(active_save) {
                out.printerr("chronicle-ui: a save is already in progress.\n"); break;
            }
            if(command.save_action != SystemSaveAction::SaveAndContinue && command.save_action != SystemSaveAction::SaveAndReturnToTitle &&
               command.save_action != SystemSaveAction::SaveAndQuitGame) { out.printerr("chronicle-ui: invalid save action.\n"); break; }
            if(game) game->main_interface.options.open = false;
            save.arm_autosave_before_core = true;
            save.pending = true; save.previous_request = false; save.action = command.save_action;
            requestRedraw(2); break;
        }
        case CommandType::ReorderWorkOrder:
        case CommandType::SetWorkOrderAmountAndFreq:
        case CommandType::SetWorkOrderWorkshop:
        case CommandType::SetWorkOrderJobsSuspended:
        case CommandType::DuplicateWorkOrder:
        case CommandType::RecheckWorkOrder:
        case CommandType::DeleteWorkOrder:
        case CommandType::CreateQuickWorkOrder:
        case CommandType::SetSquadRoutine:
        case CommandType::ApplySquadScheduleBrush:
        case CommandType::EnqueueMissingEquipOrders:
            mutated |= executePhase3Command(command,out);
            break;
        case CommandType::TogglePause: if(pause_state) { *pause_state=!*pause_state; mutated=true; } break;
        case CommandType::SetPause: if(pause_state) { mutated |= *pause_state!=command.bool_arg; *pause_state=command.bool_arg; } break;
        case CommandType::FocusCoord: {
            auto p=command.target_coord;
            if(!DFHack::World::IsSiteLoaded()||!world||!p.valid()||!DFHack::Maps::isValidTilePos(p.x,p.y,p.z)||!window_x||!window_y||!window_z) break;
            DFHack::Gui::revealInDwarfmodeMap(p.x,p.y,p.z,true,true);
            DFHack::Gui::setCursorCoords(p.x,p.y,p.z); mutated=true; break;
        }
        case CommandType::SaveConfig: {
            std::string error;
            if(store.save(command.config_payload,error)) config=command.config_payload;
            else out.printerr("chronicle-ui: config save failed: {}\n",error);
            break;
        }
        case CommandType::SetWorkDetailMembership: {
            auto wd = findWorkDetail(command, out);
            if(!wd) break;
            mutated |= normalizeIds(wd->assigned_units);
            for(int32_t id : command.unit_ids) {
                auto unit = df::unit::find(id);
                if(isAssignableAdultCitizen(unit) && setMembership(wd->assigned_units, id, command.bool_arg)) {
                    DFHack::Units::setAutomaticProfessions(unit);
                    mutated = true;
                }
            }
            break;
        }
        case CommandType::SetWorkDetailMode: {
            auto wd = findWorkDetail(command, out);
            if(!wd) break;
            df::work_detail_mode mode;
            switch(command.work_detail_mode) {
            case WorkDetailMode::Everybody: mode = df::work_detail_mode::EverybodyDoesThis; break;
            case WorkDetailMode::Nobody: mode = df::work_detail_mode::NobodyDoesThis; break;
            case WorkDetailMode::OnlySelected: mode = df::work_detail_mode::OnlySelectedDoesThis; break;
            default: out.printerr("chronicle-ui: invalid work detail mode.\n"); continue;
            }
            if(mode == df::work_detail_mode::EverybodyDoesThis && wd->flags.bits.cannot_be_everybody) {
                out.printerr("chronicle-ui: this work detail cannot be set to Everybody.\n");
                break;
            }
            const bool ids_changed = normalizeIds(wd->assigned_units);
            if(wd->flags.bits.mode != mode || ids_changed) {
                wd->flags.bits.mode = mode;
                recomputeCitizens();
                mutated = true;
            }
            break;
        }
        case CommandType::SetUnitOnlyAssignedJobs:
            for(int32_t id : command.unit_ids) {
                auto unit = df::unit::find(id);
                if(isAssignableAdultCitizen(unit) && unit->flags4.bits.only_do_assigned_jobs != command.bool_arg) {
                    unit->flags4.bits.only_do_assigned_jobs = command.bool_arg;
                    DFHack::Units::setAutomaticProfessions(unit);
                    mutated = true;
                }
            }
            break;
        case CommandType::SetExpertLabor:
            mutated |= setExpertLabor(command, out);
            break;
        case CommandType::SetChildrenDoChores:
            if(plotinfo->labor_info.flags.bits.children_do_chores != command.bool_arg) {
                plotinfo->labor_info.flags.bits.children_do_chores = command.bool_arg;
                recomputeCitizens(true);
                mutated = true;
            }
            break;
        }
    }
    return mutated;
}
}
