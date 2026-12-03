#include "PluginManager.h"
#include "df/plotinfost.h"
#include "df/global_objects.h"
#include "bridge/renderer_hook.h"
#include "config/config_store.h"
#include "sim/phase10_lifecycle.h"
#include <cmath>
#include <iomanip>
#include <sstream>

// Metadata is pinned to the installed runtime and checked at configure time.
extern "C" {
DFhackDataExport const char* plugin_name="chronicle-ui";
DFhackDataExport const char* plugin_version=MODERN_UI_DFHACK_VERSION;
DFhackDataExport const char* plugin_git_description=MODERN_UI_DFHACK_DESCRIPTION;
DFhackDataExport int plugin_abi_version=MODERN_UI_DFHACK_ABI;
DFhackDataExport DFHack::Plugin* plugin_self=nullptr;
std::vector<std::string> plugin_globals_storage;
DFhackDataExport std::vector<std::string>* plugin_globals=&plugin_globals_storage;
DFhackDataExport bool plugin_dev=false;
}
DFHACK_PLUGIN_IS_ENABLED(enabled);
using namespace DFHack;
namespace {
const char* languageName(modern_ui::UiLanguage language) noexcept {
    return language==modern_ui::UiLanguage::ZhCn?"zh_CN":language==modern_ui::UiLanguage::EnUs?"en_US":"auto";
}

command_result command(color_ostream& out,std::vector<std::string>& args) {
    CoreSuspender suspend;
    const std::string action=args.empty()?"status":args[0];
    if(action=="input" || action=="capture")
        return modern_ui::requestBridgeAutomation(args,out)?CR_OK:CR_WRONG_USAGE;
    if(action=="status") {
        if(args.size()>2||(args.size()==2&&args[1]!="--json")) return CR_WRONG_USAGE;
        const auto status=modern_ui::bridgeStatus(); const auto& c=status.config; const auto& l=status.localization; const auto& t=status.telemetry;
        if(args.size()==2) {
            std::ostringstream json; json.imbue(std::locale::classic()); json<<std::setprecision(12);
            json<<"{\"enabled\":"<<(status.enabled?"true":"false")<<",\"rendered_frames\":"<<t.rendered_frames<<",\"snapshot_seq\":"<<t.snapshot_seq
                <<",\"last_snapshot_us\":"<<t.last_snapshot_us<<",\"last_render_us\":"<<t.last_render_us
                <<",\"theme\":"<<modern_ui::jsonQuote("parchment")
                <<",\"compact_icon_dock\":"<<(c.compact_icon_dock?"true":"false")
                <<",\"minimap_visible\":"<<(c.minimap_visible?"true":"false")
                <<",\"glossary_mode\":"<<modern_ui::jsonQuote(c.glossary_mode==modern_ui::GlossaryMode::Original?"original":"lookup")
                <<",\"ui_language\":"<<modern_ui::jsonQuote(languageName(c.ui_language))
                <<",\"resolved_ui_language\":"<<modern_ui::jsonQuote(languageName(l.resolved_ui_language))
                <<",\"dfcn_templates\":"<<l.dfcn_templates
                <<",\"hud_visible\":"<<(c.hud_visible?"true":"false")<<",\"dfcn_detected\":"<<(l.dfcn_detected?"true":"false")
                <<",\"dfcn_entries\":"<<l.dfcn_entries<<",\"builtin_entries\":"<<l.builtin_entries<<",\"active_font_path\":"<<modern_ui::jsonQuote(l.active_font_path)
                <<",\"event_shim_connected\":"<<(status.event_shim_connected?"true":"false")<<",\"ui_scale\":"<<c.ui_scale
                <<",\"world_loaded\":"<<(status.snapshot.world_loaded?"true":"false")
                <<",\"legacy_passthrough\":"<<(status.legacy_passthrough?"true":"false")
                <<",\"in_fortress_mode\":"<<(status.snapshot.in_fortress_mode?"true":"false")
                <<",\"takeover_scope\":"<<modern_ui::jsonQuote(status.snapshot.takeover_scope==modern_ui::TakeoverScope::Fortress?"fortress":status.snapshot.takeover_scope==modern_ui::TakeoverScope::SystemLifecycle?"lifecycle":"none")
                <<",\"lifecycle_screen\":"<<modern_ui::jsonQuote(modern_ui::phase10LifecycleScreenName(status.snapshot.lifecycle?status.snapshot.lifecycle->screen:modern_ui::LifecycleScreenKind::None))
                <<",\"embark_points_remaining\":"<<(status.snapshot.lifecycle && status.snapshot.lifecycle->screen==modern_ui::LifecycleScreenKind::SetupDwarfGame?status.snapshot.lifecycle->embark_setup.points_remaining:-1)
                <<",\"ui_takeover_active\":"<<(status.snapshot.ui_takeover_active?"true":"false")
                <<",\"saving_in_progress\":"<<(status.snapshot.saving_in_progress?"true":"false")
                <<",\"vanilla_tiles_suppressed\":"<<(t.vanilla_tiles_suppressed?"true":"false")
                <<",\"suppressed_ui_frames\":"<<t.suppressed_ui_frames
                <<",\"world_canvas_frames\":"<<t.world_canvas_frames
                <<",\"window_x\":"<<status.snapshot.viewport.window_x
                <<",\"window_y\":"<<status.snapshot.viewport.window_y
                <<",\"viewport_zoom_factor\":"<<status.snapshot.viewport.viewport_zoom_factor
                <<",\"target_sim_fps\":"<<status.snapshot.target_sim_fps
                <<",\"selected_map_coord\":";
            if(status.snapshot.selected_map_coord.valid()) {
                json<<"["<<status.snapshot.selected_map_coord.x<<","<<status.snapshot.selected_map_coord.y<<","<<status.snapshot.selected_map_coord.z<<"]";
            } else {
                json<<"null";
            }
            json<<",\"selected_tile_summary\":"<<modern_ui::jsonQuote(status.snapshot.selected_tile_summary)
                <<",\"map_loaded\":"<<(status.snapshot.map_loaded?"true":"false")
                <<",\"in_dwarfmode_default\":"<<(status.snapshot.in_dwarfmode_default?"true":"false")
                <<",\"citizens\":"<<status.snapshot.survival.citizens
                <<",\"food\":"<<status.snapshot.survival.food<<",\"drinks\":"<<status.snapshot.survival.drinks
                <<",\"window_z\":"<<status.snapshot.viewport.window_z
                <<",\"labor_generation\":"<<(status.snapshot.labor?status.snapshot.labor->labor_generation:0)
                <<",\"last_labor_collect_us\":"<<(status.snapshot.labor?status.snapshot.labor->last_labor_collect_us:0.0)
                <<",\"orders_generation\":"<<(status.snapshot.orders?status.snapshot.orders->orders_generation:0)
                <<",\"last_orders_collect_us\":"<<(status.snapshot.orders?status.snapshot.orders->last_orders_collect_us:0.0)
                <<",\"total_orders\":"<<(status.snapshot.orders?status.snapshot.orders->total_orders:0)
                <<",\"military_generation\":"<<(status.snapshot.military?status.snapshot.military->military_generation:0)
                <<",\"last_military_collect_us\":"<<(status.snapshot.military?status.snapshot.military->last_military_collect_us:0.0)
                <<",\"fortress_squads\":"<<(status.snapshot.military?status.snapshot.military->squads.size():0)
                <<",\"total_world_squads\":"<<(status.snapshot.military?status.snapshot.military->total_world_squads:0)
                <<",\"overlay_generation\":"<<(status.snapshot.overlay?status.snapshot.overlay->overlay_generation:0)
                <<",\"last_overlay_collect_us\":"<<(status.snapshot.overlay?status.snapshot.overlay->last_overlay_collect_us:0.0)
                <<",\"stockpiles\":"<<(status.snapshot.overlay?status.snapshot.overlay->stockpiles.size():0)
                <<",\"civzones\":"<<(status.snapshot.overlay?status.snapshot.overlay->zones.size():0)
                <<",\"supply_links\":"<<(status.snapshot.overlay?status.snapshot.overlay->links.size():0)
                <<",\"isolated_stockpiles\":"<<(status.snapshot.overlay?status.snapshot.overlay->isolated_stockpile_count:0)
                <<",\"hospital_zones\":"<<(status.snapshot.overlay?status.snapshot.overlay->hospital_zone_count:0)
                <<",\"construction_generation\":"<<(status.snapshot.construction?status.snapshot.construction->generation:0)
                <<",\"last_construction_collect_us\":"<<(status.snapshot.construction?status.snapshot.construction->collect_us:0.0)
                <<",\"free_mechanisms\":"<<(status.snapshot.construction?status.snapshot.construction->free_mechanism_count:0)
                <<",\"lever_triggers\":"<<(status.snapshot.construction?status.snapshot.construction->triggers.size():0)
                <<",\"hauling_routes\":"<<(status.snapshot.construction?status.snapshot.construction->hauling_routes.size():0)
                <<",\"zones_burrows_generation\":"<<(status.snapshot.zones_burrows?status.snapshot.zones_burrows->generation:0)
                <<",\"unit_inspector_generation\":"<<(status.snapshot.unit_inspector?status.snapshot.unit_inspector->generation:0)
                <<",\"building_inspector_generation\":"<<(status.snapshot.building_inspector?status.snapshot.building_inspector->generation:0)
                <<",\"stocks_kitchen_generation\":"<<(status.snapshot.stocks_kitchen?status.snapshot.stocks_kitchen->generation:0)
                <<",\"nobles_generation\":"<<(status.snapshot.nobles?status.snapshot.nobles->generation:0)
                <<",\"trade_generation\":"<<(status.snapshot.trade?status.snapshot.trade->generation:0)
                <<",\"diplomacy_generation\":"<<(status.snapshot.diplomacy?status.snapshot.diplomacy->generation:0)
                <<",\"missions_generation\":"<<(status.snapshot.missions?status.snapshot.missions->generation:0)
                <<",\"justice_generation\":"<<(status.snapshot.justice?status.snapshot.justice->generation:0)
                <<",\"logs_artifacts_generation\":"<<(status.snapshot.logs_artifacts?status.snapshot.logs_artifacts->generation:0)
                <<",\"bookkeeper_settings\":"<<(status.snapshot.nobles?status.snapshot.nobles->bookkeeper_precision_level:-1)
                <<",\"active_missions\":"<<(status.snapshot.missions?status.snapshot.missions->active_mission_count:0)
                <<",\"open_crimes\":"<<(status.snapshot.justice?status.snapshot.justice->open_case_count:0)
                <<",\"burrows\":"<<(df::global::plotinfo?df::global::plotinfo->burrows.list.size():0)
                <<",\"stock_groups\":"<<(status.snapshot.stocks_kitchen?status.snapshot.stocks_kitchen->stock_groups.size():0)
                <<",\"assignable_adults\":"<<(status.snapshot.labor?status.snapshot.labor->assignable_adult_count:0)
                <<",\"work_details\":"<<(status.snapshot.labor?status.snapshot.labor->work_details.size():0)<<",\"hotkeys\":{";
            bool first=true;
            for(auto hotkey:modern_ui::kAllHotkeyActions) {
                if(!first) json<<',';
                first=false;
                json<<modern_ui::jsonQuote(modern_ui::hotkeyActionKey(hotkey))<<":"<<modern_ui::jsonQuote(c.hotkeys.get(hotkey));
            }
            json<<"}}\n";
            out.print("{}",json.str());
        } else out.print("chronicle-ui: {}, frames={}, snapshot={}, snapshot_us={:.1f}, render_us={:.1f}, theme={}, glossary={}, hud={}, shim={}, lang={}\n",
            status.enabled?"enabled":"disabled",t.rendered_frames,t.snapshot_seq,t.last_snapshot_us,t.last_render_us,
            "parchment",c.glossary_mode==modern_ui::GlossaryMode::Original?"original":"lookup",c.hud_visible,status.event_shim_connected,languageName(c.ui_language));
        return CR_OK;
    }
    if((action=="enable"||action=="disable")&&args.size()==1) {
        if(!modern_ui::setBridgeEnabled(action=="enable",out)) return CR_FAILURE;
        enabled=action=="enable"; return CR_OK;
    }
    if(action=="legacy-passthrough") {
        if(args.size()!=2 || (args[1]!="on" && args[1]!="off")) return CR_WRONG_USAGE;
        return modern_ui::setLegacyPassthrough(args[1]=="on",out)?CR_OK:CR_FAILURE;
    }
    auto config=modern_ui::bridgeStatus().config;
    if(action=="hotkey") {
        std::string error;
        if(args.size()==2&&args[1]=="reset") config.hotkeys=modern_ui::HotkeyBindings{};
        else if(args.size()==3) {
            modern_ui::HotkeyAction hotkey;
            if(!modern_ui::parseHotkeyActionKey(args[1],hotkey)) error="Unknown hotkey action: "+args[1];
            else {
                auto chord=args[2];
                for(char& c:chord) if(c>='A'&&c<='Z') c=static_cast<char>(c-'A'+'a');
                std::string canonical;
                if(chord=="none"||modern_ui::normalizeHotkeyChord(args[2],canonical,error)) {
                    config.hotkeys.mutableGet(hotkey)=canonical;
                    modern_ui::normalizeAndValidateHotkeys(config.hotkeys,error);
                }
            }
        } else error="Usage: chronicle-ui hotkey reset | chronicle-ui hotkey <action> <chord|none>";
        if(!error.empty()) { out.printerr("chronicle-ui: {}\n",error); return CR_WRONG_USAGE; }
        return modern_ui::saveBridgeConfig(config,out)?CR_OK:CR_FAILURE;
    }
    if(args.size()!=2) return CR_WRONG_USAGE;
    if(action=="theme") {
        if(args[1]!="parchment"&&args[1]!="warm") return CR_WRONG_USAGE;
        config.theme=modern_ui::ThemeId::AgedParchment;
    } else if(action=="lang") {
        if(args[1]!="auto"&&args[1]!="zh_CN"&&args[1]!="en_US") return CR_WRONG_USAGE;
        config.ui_language=args[1]=="zh_CN"?modern_ui::UiLanguage::ZhCn:args[1]=="en_US"?modern_ui::UiLanguage::EnUs:modern_ui::UiLanguage::Auto;
    } else if(action=="glossary") {
        if(args[1]!="lookup"&&args[1]!="original") return CR_WRONG_USAGE;
        config.glossary_mode=args[1]=="original"?modern_ui::GlossaryMode::Original:modern_ui::GlossaryMode::GlossaryLookup;
    } else if(action=="scale") {
        try { size_t end=0; float value=std::stof(args[1],&end); if(end!=args[1].size()||!std::isfinite(value)||value<0.8f||value>2.f) return CR_WRONG_USAGE; config.ui_scale=value; }
        catch(...) { return CR_WRONG_USAGE; }
    } else return CR_WRONG_USAGE;
    return modern_ui::saveBridgeConfig(config,out)?CR_OK:CR_FAILURE;
}
}
DFhackCExport command_result plugin_init(color_ostream& out,std::vector<PluginCommand>& commands) {
    commands.emplace_back("chronicle-ui","Chronicle UI — Illuminated fortress interface overhaul and status telemetry.",command,false,false,
        "chronicle-ui [status [--json]|enable|disable|legacy-passthrough <on|off>|theme <parchment>|lang <auto|zh_CN|en_US>|glossary <lookup|original>|scale <0.8..2.0>|hotkey reset|hotkey <action> <chord|none>]");
    const auto hack=Core::getInstance().getHackPath();
    // DFHack can live in a separate Steam app; DF runs with its game root as cwd.
    enabled=modern_ui::initializeBridge(std::filesystem::current_path(),hack,out);
    return enabled?CR_OK:CR_FAILURE;
}
DFhackCExport command_result plugin_enable(color_ostream& out,bool enable) {
    if(!modern_ui::setBridgeEnabled(enable,out)) return CR_FAILURE;
    enabled=enable; return CR_OK;
}
DFhackCExport command_result plugin_onupdate(color_ostream& out) {
    modern_ui::updateBridge(out); return CR_OK;
}
DFhackCExport command_result plugin_onstatechange(color_ostream& out,state_change_event event) {
    if(event==SC_MAP_LOADED||event==SC_MAP_UNLOADED||event==SC_WORLD_UNLOADED) modern_ui::resetBridgeSimulationState();
    if(event==SC_BEGIN_UNLOAD&&!modern_ui::prepareBridgeUnload()) {
        enabled=false;
        out.printerr("chronicle-ui: SDL cleanup requested. Retry unload after the next rendered frame (or disable before unloading).\n");
        return CR_FAILURE;
    }
    return CR_OK;
}
DFhackCExport command_result plugin_shutdown(color_ostream&) {
    modern_ui::shutdownBridge(); enabled=false; return CR_OK;
}
