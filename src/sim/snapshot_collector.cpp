#include "snapshot_collector.h"
#include "command_executor.h"
#include "modules/Maps.h"
#include "df/game_mode.h"
#include "df/init.h"
#include "df/init_display_flags.h"
#include "df/viewscreen_dwarfmodest.h"
#include "df/viewscreen_export_regionst.h"
#include "df/viewscreen_game_cleanerst.h"
#include "df/viewscreen_savegamest.h"
#include "df/tile_designation.h"
#include "df/tiletype.h"
#include "df/map_block.h"
#include "df/world_data.h"
#include "df/world_site.h"
#include "df/historical_entity.h"
#include "df/building_stockpilest.h"
#include "df/building_workshopst.h"
#include "df/building_furnacest.h"
#include <cmath>
#include "phase3_orders_military.h"
#include "phase4_spatial_overlay.h"
#include "Core.h"
#include "DataDefs.h"
#include "modules/Buildings.h"
#include "modules/Gui.h"
#include "modules/Job.h"
#include "modules/Materials.h"
#include "modules/Translation.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/global_objects.h"
#include "df/graphic.h"
#include "df/graphic_viewportst.h"
#include "df/world.h"
#include "df/enabler.h"
#include "df/unit.h"
#include "df/unit_soul.h"
#include "df/unit_skill.h"
#include "df/building.h"
#include "df/building_bedst.h"
#include "df/building_trapst.h"
#include "df/job.h"
#include "df/item_drinkst.h"
#include "df/item_foodst.h"
#include "df/item_meatst.h"
#include "df/item_fishst.h"
#include "df/item_cheesest.h"
#include "df/item_eggst.h"
#include "df/item_plantst.h"
#include "df/item_plant_growthst.h"
#include "df/material.h"
#include "df/material_flags.h"
#include "df/item_woodst.h"
#include "df/item_barst.h"
#include "df/builtin_mats.h"
#include "df/report.h"
#include "df/occupation.h"
#include "MiscUtils.h"
#include "df/gamest.h"
#include "df/plotinfost.h"
#include "df/work_detail.h"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <tuple>

namespace modern_ui {
namespace {
uint8_t stressTier(int32_t stress) { return stress>=50000?3:stress>=10000?2:stress<-10000?0:1; }
bool isAssignableAdultCitizen(df::unit* u) {
    using namespace DFHack;
    return u && Units::isOwnCiv(u) && Units::isOwnGroup(u) && Units::isActive(u) &&
           !Units::isDead(u) && !u->flags2.bits.visitor && !u->flags3.bits.ghostly &&
           ENUM_ATTR(profession, can_assign_labor, u->profession) &&
           !Units::isBaby(u) && !Units::isChild(u) && u->profession != df::profession::DRUNK;
}
WorldCoord coord(df::coord p) { return {p.x,p.y,p.z}; }
bool available(df::item* item, bool include_job_items = false) {
    return item&&!item->flags.bits.garbage_collect&&!item->flags.bits.removed&&!item->flags.bits.forbid&&
           !item->flags.bits.trader&&(include_job_items||!item->flags.bits.in_job)&&!item->flags.bits.owned&&!item->flags.bits.in_building&&
           !item->flags.bits.rotten&&!item->flags.bits.on_fire&&!item->flags.bits.hostile;
}
template<class T> int32_t count(const std::vector<T*>& items, bool include_job_items = false) {
    int32_t result=0; for(auto item:items) if(available(item,include_job_items)) result+=item->getStackSize(); return result;
}
template<class T> int32_t countEdiblePlants(const std::vector<T*>& items) {
    int32_t result=0;
    for(auto item:items) if(available(item,true)) {
        DFHack::MaterialInfo mat(item);
        if(mat.material&&(mat.material->flags.is_set(df::material_flags::EDIBLE_RAW)||
                         mat.material->flags.is_set(df::material_flags::EDIBLE_COOKED))) result+=item->getStackSize();
    }
    return result;
}
AlertSeverity severity(df::announcement_type type) {
    // Classification follows the official enum identifiers, never localized text.
    std::string key=ENUM_KEY_STR(announcement_type,type);
    if(key=="CITIZEN_MISSING"||key=="PET_MISSING") return AlertSeverity::Crisis;
    for(const char* token:{"MEGABEAST","AMBUSH","SIEGE","BERSERK","INSANE","DEATH","DROWN","CAVE_COLLAPSE","UNDEAD_ATTACK"})
        if(key.find(token)!=std::string::npos) return AlertSeverity::Crisis;
    for(const char* token:{"CANCEL","STARV","THIRST","TANTRUM","INJUR","FIRE","WARNING","UNHAPPY"})
        if(key.find(token)!=std::string::npos) return AlertSeverity::Warning;
    return AlertSeverity::Info;
}
void unitCard(SelectedUnitCard& card,df::unit* unit) {
    if(!unit) return;
    card.present=true; card.unit_id=unit->id; card.pos=coord(DFHack::Units::getPosition(unit));
    card.display_name=DF2UTF(DFHack::Translation::translateName(&unit->name));
    card.race_name=DF2UTF(DFHack::Units::getRaceName(unit));
    card.sex=static_cast<int8_t>(unit->sex); card.is_animal=DFHack::Units::isAnimal(unit);
    if(df::global::cur_year && unit->birth_year>=0)
        card.age_years=std::max(0,*df::global::cur_year-unit->birth_year);
    card.raw_profession=DF2UTF(DFHack::Units::getProfessionName(unit));
    card.current_job=unit->job.current_job?DF2UTF(DFHack::Job::getName(unit->job.current_job)):"Idle";
    card.hungry=unit->counters2.hunger_timer>=50000; card.thirsty=unit->counters2.thirst_timer>=25000;
    card.drowsy=unit->counters2.sleepiness_timer>=57600; card.injured=!unit->body.wounds.empty();
    if(auto soul=unit->status.current_soul) {
        card.stress=soul->personality.stress; card.stress_tier=stressTier(card.stress);
        auto skills=soul->skills;
        std::partial_sort(skills.begin(),skills.begin()+std::min<size_t>(3,skills.size()),skills.end(),
            [](auto a,auto b) { return a&&(!b||a->rating>b->rating); });
        for(size_t i=0;i<std::min<size_t>(3,skills.size());++i) if(auto skill=skills[i])
            card.top_skills.push_back({ENUM_KEY_STR(job_skill,skill->id),static_cast<int32_t>(skill->rating)});
    }
}
}
const SnapshotCollector::UnitTextCache& SnapshotCollector::unitText(df::unit* unit) {
    const auto* vname = DFHack::Units::getVisibleName(unit);
    if(!vname) vname = &unit->name;
    auto [it, inserted] = unit_text_cache_.try_emplace(unit->id);
    auto& cached = it->second;
    if(inserted || cached.hist_figure_id != unit->hist_figure_id || cached.profession != unit->profession ||
       cached.custom_profession != unit->custom_profession || cached.first_name != vname->first_name ||
       cached.nickname != vname->nickname || cached.words != vname->words) {
        cached.hist_figure_id = unit->hist_figure_id;
        cached.profession = unit->profession;
        cached.custom_profession = unit->custom_profession;
        cached.first_name = vname->first_name;
        cached.nickname = vname->nickname;
        cached.words = vname->words;
        cached.display_name = DF2UTF(DFHack::Translation::translateName(vname));
        cached.display_nickname = DF2UTF(vname->nickname);
        cached.raw_profession = DF2UTF(DFHack::Units::getProfessionName(unit));
    }
    if(const auto job = unit->job.current_job) {
        const std::array<int64_t, 11> signature = {job->id, job->job_type, job->item_type, job->item_subtype,
            job->mat_type, job->mat_index, job->specflag.whole, job->material_category.whole,
            job->specdata.hist_figure_id, job->art_spec.id, job->art_spec.subid};
        if(!cached.job_present || cached.job_signature != signature || cached.job_reaction != job->reaction_name) {
            cached.job_signature = signature;
            cached.job_reaction = job->reaction_name;
            cached.current_job = DF2UTF(DFHack::Job::getName(job));
        }
        cached.job_present = true;
    } else {
        cached.job_present = false;
        cached.job_reaction.clear();
        cached.current_job = "Idle";
    }
    cached.last_seen_generation = labor_generation_;
    return cached;
}
void SnapshotCollector::collectLabor() {
    const auto start = std::chrono::steady_clock::now();
    using namespace DFHack;
    using namespace df::global;
    if(valid_labors_.empty()) {
        labor_to_skill_.fill(-1);
        FOR_ENUM_ITEMS(job_skill, skill) {
            const int labor = ENUM_ATTR(job_skill, labor, skill);
            if(labor >= 0 && labor < static_cast<int>(kUnitLaborCount)) labor_to_skill_[labor] = skill;
        }
        valid_labors_.reserve(kValidLaborCount);
        for(int i = 0; i < static_cast<int>(kUnitLaborCount); ++i) {
            if(i == 76 || i >= 83) continue;
            const auto labor = static_cast<df::unit_labor>(i);
            const auto category = ENUM_ATTR(unit_labor, category, labor);
            const auto skill = static_cast<df::job_skill>(labor_to_skill_[i]);
            valid_labors_.push_back({i, ENUM_KEY_STR(unit_labor, labor), ENUM_ATTR(unit_labor, caption, labor),
                i == 0 ? "Mining" : ENUM_KEY_STR(unit_labor_category, category), skill,
                skill >= 0 ? ENUM_KEY_STR(job_skill, skill) : "", i == 0 || i == 10 || i == 44});
        }
    }
    auto labor = std::make_shared<LaborMatrixSnapshot>();
    labor->labor_generation = ++labor_generation_;
    labor->automatic_professions_disabled = game && game->external_flag.bits.automatic_professions_disabled;
    labor->autolabor_active = labor->automatic_professions_disabled;
    labor->children_do_chores = plotinfo->labor_info.flags.bits.children_do_chores;
    labor->valid_labors = valid_labors_;
    const auto& details = plotinfo->labor_info.work_details;
    labor->work_details.reserve(details.size());
    for(size_t i = 0; i < details.size(); ++i) {
        const auto wd = details[i];
        if(!wd) continue;
        WorkDetailSnapshot detail;
        detail.index = static_cast<int32_t>(i);
        detail.raw_name = wd->name;
        detail.display_name = DF2UTF(wd->name);
        detail.icon = wd->icon;
        detail.mode = wd->flags.bits.mode == df::work_detail_mode::EverybodyDoesThis ? WorkDetailMode::Everybody :
                      wd->flags.bits.mode == df::work_detail_mode::OnlySelectedDoesThis ? WorkDetailMode::OnlySelected : WorkDetailMode::Nobody;
        detail.no_modify = wd->flags.bits.no_modify;
        detail.cannot_be_everybody = wd->flags.bits.cannot_be_everybody;
        detail.is_autolabor_managed = wd->name.rfind("auto:", 0) == 0;
        detail.is_modern_ui_managed = wd->name.rfind("chronicle-ui:", 0) == 0 || wd->name.rfind("modern-ui:", 0) == 0;
        detail.allowed_labors = wd->allowed_labors;
        detail.assigned_unit_ids = wd->assigned_units;
        std::sort(detail.assigned_unit_ids.begin(), detail.assigned_unit_ids.end());
        detail.assigned_unit_ids.erase(std::unique(detail.assigned_unit_ids.begin(), detail.assigned_unit_ids.end()), detail.assigned_unit_ids.end());
        labor->autolabor_active |= detail.is_autolabor_managed;
        labor->work_details.push_back(std::move(detail));
    }
    labor->citizens.reserve(static_cast<size_t>(survival_.citizens));
    constexpr size_t kJobSkillArray = df::enum_traits<df::job_skill>::last_item_value + 1;
    for(auto unit : world->units.active) {
        if(unit && !Units::isDead(unit) && Units::isCitizen(unit) && Units::isChild(unit)) ++labor->child_count;
        if(!isAssignableAdultCitizen(unit)) continue;
        auto& row = labor->citizens.emplace_back();
        const auto& text = unitText(unit);
        row.unit_id = unit->id;
        row.display_name = text.display_name;
        row.nickname = text.display_nickname;
        row.raw_profession = text.raw_profession;
        row.is_idle = unit->job.current_job == nullptr;
        row.current_job = text.current_job;
        row.pos = coord(Units::getPosition(unit));
        row.only_do_assigned_jobs = unit->flags4.bits.only_do_assigned_jobs;
        row.in_military = unit->military.squad_id != -1 || ENUM_ATTR(profession, military, unit->profession);
        for(const auto occupation : unit->occupations) {
            if(!occupation) continue;
            switch(occupation->type) {
            case df::occupation_type::DOCTOR: row.medical_occupation_locks |= 0x7u; break;
            case df::occupation_type::DIAGNOSTICIAN: row.medical_occupation_locks |= 0x1u; break;
            case df::occupation_type::SURGEON: row.medical_occupation_locks |= 0x2u; break;
            case df::occupation_type::BONE_DOCTOR: row.medical_occupation_locks |= 0x4u; break;
            default: break;
            }
        }
        row.injured = !unit->body.wounds.empty();
        row.hungry = unit->counters2.hunger_timer >= 50000;
        row.thirsty = unit->counters2.thirst_timer >= 25000;
        row.drowsy = unit->counters2.sleepiness_timer >= 57600;
        row.active_labors = unit->status.labors;
        row.labor_skill_ratings.fill(-1);
        int16_t skill_lut[kJobSkillArray];
        std::fill(std::begin(skill_lut), std::end(skill_lut), -1);
        auto top_skill = df::job_skill::NONE;
        if(const auto soul = unit->status.current_soul) {
            row.stress = soul->personality.stress;
            for(const auto skill : soul->skills) {
                if(!skill || skill->id < 0 || static_cast<size_t>(skill->id) >= kJobSkillArray) continue;
                skill_lut[skill->id] = static_cast<int16_t>(skill->rating);
                const auto type = ENUM_ATTR(job_skill, type, skill->id);
                if((type == df::job_skill_class::Normal || type == df::job_skill_class::Medical) && skill->rating > row.top_skill_rating) {
                    row.top_skill_rating = skill->rating;
                    top_skill = skill->id;
                }
            }
        }
        if(top_skill >= 0) row.top_skill_key = ENUM_KEY_STR(job_skill, top_skill);
        row.stress_tier = stressTier(row.stress);
        for(size_t i = 0; i < kUnitLaborCount; ++i)
            if(labor_to_skill_[i] >= 0) row.labor_skill_ratings[i] = skill_lut[labor_to_skill_[i]];
    }
    labor->assignable_adult_count = static_cast<int32_t>(labor->citizens.size());
    std::erase_if(unit_text_cache_, [this](const auto& entry) { return entry.second.last_seen_generation != labor_generation_; });
    labor->last_labor_collect_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    labor_ = std::move(labor);
}
std::shared_ptr<const FortressSnapshot> SnapshotCollector::collect(const RenderViewportMetrics& render_vp,const FrontendDemandState& demand,bool legacy_passthrough,bool local_save_pending,MapSelectionState& selection,DFHack::color_ostream& out) {
    using namespace DFHack; using namespace df::global;
    const auto start=std::chrono::steady_clock::now();
    auto snapshot=std::make_shared<FortressSnapshot>(); auto& s=*snapshot;
    s.sequence=++sequence_; s.map_loaded=World::IsSiteLoaded();
    auto* top_vs = Gui::getCurViewscreen(true);
    const bool save_screen = Gui::getViewscreenByType<df::viewscreen_savegamest>(0) != nullptr ||
        Gui::getViewscreenByType<df::viewscreen_export_regionst>(0) != nullptr ||
        Gui::getViewscreenByType<df::viewscreen_game_cleanerst>(0) != nullptr;
    const bool top_save_screen = strict_virtual_cast<df::viewscreen_savegamest>(top_vs) != nullptr ||
        strict_virtual_cast<df::viewscreen_export_regionst>(top_vs) != nullptr ||
        strict_virtual_cast<df::viewscreen_game_cleanerst>(top_vs) != nullptr;
    s.world_loaded = Core::getInstance().isWorldLoaded() || (save_screen && s.map_loaded && world != nullptr);
    const bool top_fortress = strict_virtual_cast<df::viewscreen_dwarfmodest>(top_vs) != nullptr || top_save_screen;
    const bool graphics_enabled = init && init->display.flag.is_set(df::init_display_flags::USE_GRAPHICS);
    s.in_fortress_mode = s.map_loaded && world && plotinfo && gamemode && *gamemode == df::game_mode::DWARF && top_fortress;
    s.native_popup_active = s.in_fortress_mode && !world->status.popups.empty();
    s.takeover_scope = (s.in_fortress_mode && graphics_enabled && !legacy_passthrough && !s.native_popup_active) ? TakeoverScope::Fortress : TakeoverScope::None;
    s.ui_takeover_active = s.takeover_scope != TakeoverScope::None;
    s.show_world_canvas = s.ui_takeover_active;
    s.lifecycle.reset();
    if(!s.in_fortress_mode && graphics_enabled && !legacy_passthrough) {
        const auto lifecycle_screen=detectPhase10Lifecycle(top_vs);
        if(lifecycle_screen!=LifecycleScreenKind::None) {
            s.takeover_scope=TakeoverScope::SystemLifecycle;
            s.ui_takeover_active=true;
            s.show_world_canvas=false;
            collectPhase10Lifecycle(phase10_,s,top_vs,lifecycle_screen);
        }
    }
    s.saving_in_progress = local_save_pending || (plotinfo && plotinfo->main.autosave_request) ||
        save_screen || (game && game->main_interface.options.do_manual_save);
    s.target_sim_fps = render_vp.fps_write_in_flight
        ? render_vp.in_flight_sim_fps
        : (enabler ? std::max(1, static_cast<int32_t>(std::lround(enabler->fps))) : 100);
    if(world && s.map_loaded) {
        s.map_size_x = world->map.x_count; s.map_size_y = world->map.y_count; s.map_size_z = world->map.z_count;
    }
    auto focus=Gui::getCurFocus(true); if(!focus.empty()) s.focus_string=focus.front();
    s.in_dwarfmode_default=Gui::matchFocusString("dwarfmode/Default");
    auto& c=s.calendar; c.year=cur_year?*cur_year:0;
    constexpr int month_ticks=1200*28,season_ticks=month_ticks*3;
    const int tick=cur_year_tick?std::max(0,*cur_year_tick)%(month_ticks*12):0;
    c.month=tick/month_ticks; c.day=(tick%month_ticks)/1200+1;
    c.season_progress=static_cast<float>(tick%season_ticks)/season_ticks;
    constexpr const char* seasons[]={"spring","summer","autumn","winter"}; c.season_key=seasons[c.month/3];
    c.paused=pause_state&&*pause_state;
    if(enabler) { c.fps=enabler->calculated_fps; c.gfps=enabler->calculated_gfps; }
    auto& v=s.viewport;
    if(window_x) v.window_x=*window_x;
    if(window_y) v.window_y=*window_y;
    if(window_z) v.window_z=*window_z;
    v.viewport_zoom_factor=render_vp.viewport_zoom_factor; v.origin_x=render_vp.origin_x; v.origin_y=render_vp.origin_y;
    v.logical_w=render_vp.logical_w; v.logical_h=render_vp.logical_h;
    if(gps && gps->main_viewport) {
        v.map_dim_x=gps->main_viewport->dim_x; v.map_dim_y=gps->main_viewport->dim_y;
    }
    if(!s.world_loaded||!s.map_loaded||!world||!plotinfo) {
        selection = {};
        clearPhase3EquipmentReservations();
        previous_world_=nullptr; previous_site_=-1; aggregate_age_=15; survival_={}; stress_={}; alerts_.clear();
        fortress_name_.clear(); fortress_translated_name_.clear();
        minimap_.reset(); minimap_age_=15; minimap_generation_=0;
        dirty_=true; labor_.reset(); unit_text_cache_.clear();
        orders_.reset(); military_.reset(); orders_generation_=0; military_generation_=0;
        overlay_.reset(); overlay_generation_=0; construction_={}; phase7_dirty_=true; phase8_={}; phase8_dirty_=true; phase9_={}; phase9_dirty_=true;
    } else {
        const int32_t site=World::GetCurrentSiteId();
        auto collectHudAggregates = [&]() {
            survival_={}; stress_={}; alerts_.clear();
            for(auto unit:world->units.active) {
                if(!unit||Units::isDead(unit)) continue;
                if(Units::isCitizen(unit)) {
                    ++survival_.citizens;
                    if(Units::isChild(unit)||Units::isBaby(unit)) ++survival_.children;
                    if(!unit->body.wounds.empty()) ++survival_.wounded_citizens;
                    const auto tier=stressTier(unit->status.current_soul?unit->status.current_soul->personality.stress:0);
                    if(tier==3) ++stress_.crisis_count; else if(tier==2) ++stress_.high_count;
                    else if(tier==0) ++stress_.happy_count; else ++stress_.neutral_count;
                } else if(Units::isVisitor(unit)) ++survival_.visitors;
                else if(Units::isAnimal(unit)&&Units::isTame(unit)&&Units::isFortControlled(unit)) ++survival_.pets_livestock;
            }
            // Eating/drinking jobs reserve whole stacks; the remaining contents are still reserves.
            survival_.drinks=count(world->items.other.DRINK,true);
            survival_.food=count(world->items.other.FOOD,true)+count(world->items.other.MEAT,true)+count(world->items.other.FISH,true)+
                           count(world->items.other.CHEESE,true)+count(world->items.other.EGG,true)+
                           countEdiblePlants(world->items.other.PLANT)+countEdiblePlants(world->items.other.PLANT_GROWTH);
            survival_.logs=count(world->items.other.WOOD);
            for(auto item:world->items.other.BAR) if(available(item)&&item->getMaterial()==df::builtin_mats::COAL) survival_.fuel_coal+=item->getStackSize();
            for(auto bed:world->buildings.other.BED) if(bed&&bed->users.unit.empty()&&!bed->isAssigned()&&bed->getBuildStage()==bed->getMaxBuildStage()) ++survival_.free_beds;
            // The native announcement stream excludes per-strike combat/training
            // reports, which otherwise crowd deaths and other alerts out of the HUD.
            const auto& reports=world->status.announcements;
            for(auto it=reports.rbegin();it!=reports.rend()&&alerts_.size()<12;++it) {
                auto report=*it; if(!report||report->text.empty()) continue;
                if(!alerts_.empty()&&alerts_.back().raw_text==DF2UTF(report->text)&&alerts_.back().report_type==report->type) { alerts_.back().repeat_count+=std::max(1,report->repeat_count+1); continue; }
                alerts_.push_back({report->id,static_cast<int32_t>(report->type),severity(report->type),std::max(1,report->repeat_count+1),report->year,report->time,DF2UTF(report->text),coord(report->pos)});
            }
        };
        const bool site_changed = previous_world_ != world || previous_site_ != site;
        if(site_changed) {
            fortress_name_.clear(); fortress_translated_name_.clear();
            df::language_name* name = nullptr;
            if(world->world_data) for(auto active_site : world->world_data->active_site) {
                if(active_site && active_site->id == site && active_site->name.has_name) {
                    name = &active_site->name;
                    break;
                }
            }
            if(!name) if(auto entity = df::historical_entity::find(plotinfo->group_id)) name = &entity->name;
            if(name) {
                fortress_name_ = DF2UTF(Translation::translateName(name, false));
                fortress_translated_name_ = DF2UTF(Translation::translateName(name, true));
            }
            minimap_.reset(); minimap_age_=15;
        }
        s.fortress_name=fortress_name_;
        s.fortress_translated_name=fortress_translated_name_;
        minimap_age_=std::min(15u,minimap_age_+1);
        if((demand.flags & kDemandMinimap) != 0 &&
           (!minimap_ || minimap_->z != v.window_z || minimap_age_ >= 15 || dirty_)) {
            auto minimap=std::make_shared<MinimapSnapshot>();
            minimap->generation=++minimap_generation_;
            minimap->z=v.window_z;
            minimap->map_size_x=s.map_size_x; minimap->map_size_y=s.map_size_y;
            const int32_t step=std::max(1,(std::max(s.map_size_x,s.map_size_y)+127)/128);
            minimap->width=(s.map_size_x+step-1)/step;
            minimap->height=(s.map_size_y+step-1)/step;
            minimap->rgba.resize(static_cast<size_t>(minimap->width)*minimap->height*4);
            auto paint = [&](int32_t x,int32_t y,uint32_t color) {
                const size_t offset=(static_cast<size_t>(y)*minimap->width+x)*4;
                minimap->rgba[offset]=static_cast<uint8_t>(color>>16);
                minimap->rgba[offset+1]=static_cast<uint8_t>(color>>8);
                minimap->rgba[offset+2]=static_cast<uint8_t>(color);
                minimap->rgba[offset+3]=255;
            };
            for(int32_t y=0;y<minimap->height;++y) for(int32_t x=0;x<minimap->width;++x) {
                const int32_t tx=x*step,ty=y*step;
                uint32_t color=0x171B22;
                // getTileBlock takes tile coordinates and performs the block shift internally.
                if(auto block=Maps::getTileBlock(tx,ty,v.window_z)) {
                    const auto des=block->designation[tx&15][ty&15];
                    const auto tile=block->tiletype[tx&15][ty&15];
                    const auto shape=ENUM_ATTR(tiletype,shape,tile);
                    const auto material=ENUM_ATTR(tiletype,material,tile);
                    if(des.bits.hidden) color=0x101318;
                    else if(des.bits.flow_size>0) color=des.bits.liquid_type==df::tile_liquid::Magma?0xE85A2A:0x2D82D6;
                    else if(shape==df::tiletype_shape::WALL || shape==df::tiletype_shape::FORTIFICATION)
                        color=material==df::tiletype_material::CONSTRUCTION?0x7A8599:
                            material==df::tiletype_material::TREE?0x3D6B47:0x57606F;
                    else if(shape==df::tiletype_shape::STAIR_UP || shape==df::tiletype_shape::STAIR_DOWN ||
                            shape==df::tiletype_shape::STAIR_UPDOWN || shape==df::tiletype_shape::RAMP) color=0xB08D57;
                    else if(shape==df::tiletype_shape::EMPTY || shape==df::tiletype_shape::ENDLESS_PIT ||
                            shape==df::tiletype_shape::RAMP_TOP) color=0x171B22;
                    else if(material==df::tiletype_material::TREE || material==df::tiletype_material::PLANT ||
                            material==df::tiletype_material::ROOT || material==df::tiletype_material::MUSHROOM ||
                            shape==df::tiletype_shape::SHRUB || shape==df::tiletype_shape::SAPLING ||
                            shape==df::tiletype_shape::BRANCH || shape==df::tiletype_shape::TRUNK_BRANCH ||
                            shape==df::tiletype_shape::TWIG) color=0x3D6B47;
                    else if(des.bits.outside && (material==df::tiletype_material::SOIL ||
                            material==df::tiletype_material::GRASS_LIGHT || material==df::tiletype_material::GRASS_DARK ||
                            material==df::tiletype_material::GRASS_DRY || material==df::tiletype_material::GRASS_DEAD)) color=0x2B3E33;
                    else color=0x262C36;
                }
                paint(x,y,color);
            }
            auto paintBuilding = [&](df::building* building,uint32_t color,bool frame) {
                if(!building || building->z!=v.window_z) return;
                const int32_t x1=std::max(0,building->x1),y1=std::max(0,building->y1);
                const int32_t x2=std::min(s.map_size_x-1,building->x2),y2=std::min(s.map_size_y-1,building->y2);
                for(int32_t ty=y1;ty<=y2;++ty) for(int32_t tx=x1;tx<=x2;++tx) {
                    if(frame && tx!=building->x1 && tx!=building->x2 && ty!=building->y1 && ty!=building->y2) continue;
                    if(!Buildings::containsTile(building,df::coord2d(tx,ty))) continue;
                    auto block=Maps::getTileBlock(tx,ty,v.window_z);
                    if(!block || block->designation[tx&15][ty&15].bits.hidden) continue;
                    // Never let an overlay disclose an unexplored representative tile.
                    const int32_t px=tx/step,py=ty/step;
                    auto sample_block=Maps::getTileBlock(px*step,py*step,v.window_z);
                    if(!sample_block || sample_block->designation[(px*step)&15][(py*step)&15].bits.hidden) continue;
                    paint(px,py,color);
                }
            };
            for(auto building:world->buildings.other.STOCKPILE) paintBuilding(building,0xDBA63D,false);
            for(auto building:world->buildings.other.WORKSHOP_ANY) paintBuilding(building,0x46A8C9,true);
            for(auto building:world->buildings.other.FURNACE_ANY) paintBuilding(building,0x46A8C9,true);
            minimap_=std::move(minimap); minimap_age_=0;
        }
        s.minimap=minimap_;
        if(site_changed || dirty_ || !labor_ || !orders_ || !military_ || !overlay_) {
            if(site_changed) {
                unit_text_cache_.clear(); orders_.reset(); military_.reset(); orders_generation_=0; military_generation_=0;
                overlay_.reset(); overlay_generation_=0; construction_={}; phase7_dirty_=true; phase8_={}; phase8_dirty_=true; phase9_={}; phase9_dirty_=true;
            }
            previous_world_=world; previous_site_=site; aggregate_age_=0; dirty_=false;
            collectHudAggregates();
            collectLabor();
            std::tie(orders_,military_)=collectOrdersAndMilitary(++orders_generation_,++military_generation_);
            overlay_=collectSpatialOverlay(++overlay_generation_);
        } else {
            switch(++aggregate_age_) {
            case 4: collectHudAggregates(); break;
            case 8: collectLabor(); break;
            case 12: std::tie(orders_,military_)=collectOrdersAndMilitary(++orders_generation_,++military_generation_); break;
            case 16:
                overlay_=collectSpatialOverlay(++overlay_generation_);
                aggregate_age_=0;
                break;
            default: break;
            }
        }
        if(phase7Demanded(demand)) {
            s.construction=collectPhase7Construction(construction_,demand,v,s.sequence,phase7_dirty_);
            phase7_dirty_=false;
        } else s.construction.reset();
        collectPhase8(phase8_,s,demand,s.sequence,phase8_dirty_);
        phase8_dirty_=false;
        collectPhase9(phase9_,s,demand,s.sequence,phase9_dirty_);
        phase9_dirty_=false;
        s.survival=survival_; s.stress=stress_; s.alerts=alerts_; s.labor=labor_; s.orders=orders_; s.military=military_; s.overlay=overlay_;
        df::unit* unit = nullptr;
        df::building* building = nullptr;
        const bool explicit_selection = selection.selected_coord.valid();
        df::coord cursor;
        if(explicit_selection) {
            const auto p = selection.selected_coord;
            cursor = df::coord(p.x, p.y, p.z);
            if(!Maps::isValidTilePos(cursor)) { selection = {}; cursor = df::coord(); }
            if(selection.selected_unit_id >= 0) {
                unit = df::unit::find(selection.selected_unit_id);
                if(!unit || Units::isDead(unit) || !Units::isActive(unit) || Units::isHidden(unit)) {
                    unit = nullptr; selection.selected_unit_id = -1;
                }
            }
            if(selection.selected_building_id >= 0) {
                building = df::building::find(selection.selected_building_id);
                if(!building) selection.selected_building_id = -1;
            }
        } else {
            unit = Gui::getSelectedUnit(out,true);
            if(unit && Units::isHidden(unit)) unit = nullptr;
            building = Gui::getSelectedBuilding(out,true);
            cursor = Gui::getCursorPos();
            if(!unit && cursor.isValid()) for(auto candidate : world->units.active)
                if(candidate && !Units::isDead(candidate) && !Units::isHidden(candidate) &&
                   Units::getPosition(candidate) == cursor) { unit = candidate; break; }
            if(!building && cursor.isValid()) building = Buildings::findAtTile(cursor);
        }
        if(cursor.isValid() && Maps::isValidTilePos(cursor)) {
            s.selected_map_coord = coord(cursor);
            const auto des = Maps::getTileDesignation(cursor);
            if(!des || des->bits.hidden) {
                s.selected_tile_summary = "unexplored";
                unit = nullptr;
                building = nullptr;
            } else {
                if(const auto tt = Maps::getTileType(cursor)) {
                    const auto cap = ENUM_ATTR(tiletype, caption, *tt);
                    s.selected_tile_summary = cap && *cap ? DF2UTF(cap) : ENUM_KEY_STR(tiletype, *tt);
                }
                if(des->bits.dig != df::tile_dig_designation::No) s.selected_tile_summary += " | Dig: " + std::string(ENUM_KEY_STR(tile_dig_designation, des->bits.dig));
                if(des->bits.flow_size) s.selected_tile_summary += std::string(" | ") + (des->bits.liquid_type == df::tile_liquid::Magma ? "Magma " : "Water ") + std::to_string(des->bits.flow_size) + "/7";
                if(des->bits.pile) s.selected_tile_summary += " | Stockpile";
            }
        }
        unitCard(s.selected_unit,unit);
        if(building) {
            auto& card=s.selected_building; card.present=true; card.building_id=building->id;
            card.raw_name=DF2UTF(Buildings::getName(building)); card.raw_type_name=ENUM_KEY_STR(building_type,building->getType());
            card.active_jobs=static_cast<int32_t>(building->jobs.size()); card.pos={building->centerx,building->centery,building->z};
            for(auto job:building->jobs) if(job&&job->flags.bits.suspend) card.suspended=true;
            if(auto trap=virtual_cast<df::building_trapst>(building); trap && trap->trap_type==df::trap_type::TrackStop) {
                card.is_track_stop=true; card.track_stop_friction=trap->track_stop_info.friction;
                const auto& info=trap->track_stop_info;
                card.track_stop_dump=TrackDumpDir::None;
                if(info.track_flags.bits.use_dump) {
                    if(info.dump_y_shift<0) card.track_stop_dump=TrackDumpDir::North;
                    else if(info.dump_y_shift>0) card.track_stop_dump=TrackDumpDir::South;
                    else if(info.dump_x_shift>0) card.track_stop_dump=TrackDumpDir::East;
                    else if(info.dump_x_shift<0) card.track_stop_dump=TrackDumpDir::West;
                }
            }
        }
    }
    s.snapshot_collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    return snapshot;
}
}
