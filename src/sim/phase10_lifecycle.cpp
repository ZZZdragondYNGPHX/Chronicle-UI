#include "phase10_lifecycle.h"
#include "bridge/renderer_hook.h"
#include "ColorText.h"
#include "MiscUtils.h"
#include "modules/Gui.h"
#include "modules/Items.h"
#include "modules/Materials.h"
#include "modules/Maps.h"
#include "modules/Translation.h"
#include "df/viewscreen_titlest.h"
#include "df/viewscreen_loadgamest.h"
#include "df/viewscreen_savegamest.h"
#include "df/viewscreen_adopt_regionst.h"
#include "df/viewscreen_choose_game_typest.h"
#include "df/viewscreen_choose_start_sitest.h"
#include "df/viewscreen_setupdwarfgamest.h"
#include "df/region_headerst.h"
#include "df/region_map_entry.h"
#include "df/world_data.h"
#include "df/world_geo_biome.h"
#include "df/world_geo_layer.h"
#include "df/world_region_details.h"
#include "df/world_region_feature.h"
#include "df/world_underground_region.h"
#include "df/inorganic_raw.h"
#include "df/biome_type.h"
#include "df/world_site.h"
#include "df/world.h"
#include "df/historical_entity.h"
#include "df/historical_figure.h"
#include "df/nemesis_record.h"
#include "df/entity_site_link.h"
#include "df/world_site_inhabitant.h"
#include "df/unit.h"
#include "df/setup_character_info.h"
#include "df/embark_profile.h"
#include "df/itinfost.h"
#include "df/d_init.h"
#include "df/init.h"
#include "df/item_actual.h"
#include "df/caste_raw.h"
#include "df/creature_raw.h"
#include "df/gamest.h"
#include "df/plotinfost.h"
#include "df/graphic.h"
#include "df/enabler.h"
#include "df/interface_key.h"
#include "df/interface_breakdown_types.h"
#include "df/global_objects.h"
#include <array>
#include <chrono>
#include <map>
#include <set>
#include <tuple>

namespace modern_ui {
namespace {
using namespace DFHack;
using namespace df::global;
bool indexValid(int32_t index,size_t size) {return index>=0 && static_cast<size_t>(index)<size;}
std::string translated(df::language_name& name) {return DF2UTF(Translation::translateName(&name,false));}
int titleWorldIndex(df::viewscreen_titlest* title,const df::savegame_headerst* save) {
    if(!save) return -1;
    const auto& header=save->world_header;
    for(size_t i=0;i<title->savegame_header_world.size();++i) {
        const auto* candidate=title->savegame_header_world[i];
        if(candidate && (header.id1 || header.id2) && header.id1==candidate->world_header.id1 && header.id2==candidate->world_header.id2)
            return static_cast<int>(i);
    }
    int match=-1;
    for(size_t i=0;i<title->savegame_header_world.size();++i) {
        const auto* candidate=title->savegame_header_world[i];
        if(candidate && (!(header.id1 || header.id2) || !(candidate->world_header.id1 || candidate->world_header.id2)) &&
           !save->world_name.empty() && save->world_name==candidate->world_name) {
            if(match>=0) return -1; // Ambiguous names never select a different timeline.
            match=static_cast<int>(i);
        }
    }
    return match;
}
bool titleChoice(df::viewscreen_titlest* screen,df::main_choice_type choice) {
    return std::find(screen->menu_line_id.begin(),screen->menu_line_id.end(),choice)!=screen->menu_line_id.end();
}
void collectTitle(Phase10TitleSnapshot& result,df::viewscreen_titlest* screen) {
    result.version_text=DF2UTF(screen->str_version); result.copyright_text=DF2UTF(screen->str_copyright);
    result.raw_title_mode=screen->mode;
    result.can_continue=titleChoice(screen,df::main_choice_type::Continue);
    result.can_start_world=titleChoice(screen,df::main_choice_type::Start);
    result.can_new_world=titleChoice(screen,df::main_choice_type::NewWorld);
    result.can_mods=titleChoice(screen,df::main_choice_type::Mods);
    result.can_settings=titleChoice(screen,df::main_choice_type::Settings);
    for(size_t i=0;i<screen->savegame_header_world.size();++i) if(const auto* header=screen->savegame_header_world[i]) {
        result.timelines.push_back({static_cast<int32_t>(i),DF2UTF(header->world_name),header->filename_noext,header->year,0});
    }
    for(size_t i=0;i<screen->savegame_header.size();++i) if(const auto* header=screen->savegame_header[i]) {
        const int wi=titleWorldIndex(screen,header);
        result.saves.push_back({static_cast<int32_t>(i),wi,DF2UTF(header->fort_name),DF2UTF(header->world_name),header->filename_noext,header->year,static_cast<int16_t>(header->gametype)});
        for(auto& timeline:result.timelines) if(timeline.world_index==wi) {++timeline.save_count;break;}
    }
    std::stable_sort(result.saves.begin(),result.saves.end(),[&](const auto& a,const auto& b) {
        return screen->savegame_header[a.flat_index]->timestamp > screen->savegame_header[b.flat_index]->timestamp;
    });
    if(screen->mode==df::title_mode_type::CONTINUE_ACTIVE && !screen->savegame_header_game.empty())
        result.active_timeline_index=titleWorldIndex(screen,screen->savegame_header_game.front());
    for(size_t i=0;i<screen->region_choice.size();++i) if(auto* region=screen->region_choice[i]) {
        auto name=DF2UTF(region->display_name);
        if(name.empty()) name=translated(region->name);
        if(name.empty()) name=region->filename_noext;
        result.regions.push_back({static_cast<int32_t>(i),std::move(name),region->filename_noext});
    }
}
uint32_t terrainColor(const df::region_map_entry& tile) {
    auto rgba=[](int r,int g,int b) {return uint32_t(r)|(uint32_t(g)<<8)|(uint32_t(b)<<16)|0xff000000u;};
    if(tile.elevation<100) return rgba(27,70,125);
    if(tile.flags.is_set(df::region_map_entry_flags::is_lake)) return rgba(48,119,173);
    if(tile.elevation>=150 || tile.flags.is_set(df::region_map_entry_flags::is_peak)) return rgba(132,134,141);
    // Maps::getBiomeTypeWithRef uses -4 here; this is the world climate scale,
    // not the map block's absolute Urist temperature despite the XML comment.
    if(tile.temperature < -4) return tile.drainage>=75?rgba(213,230,233):rgba(169,185,158);
    if(tile.volcanism>=90) return rgba(140,78,59);
    if(tile.flags.is_set(df::region_map_entry_flags::has_river)) return rgba(65,146,180);
    if(tile.rainfall<10) return rgba(204,177,113);
    if(tile.elevation>=140) return rgba(141,144,86);
    if(tile.drainage<33 && tile.rainfall>=66) return rgba(73,119,101);
    if(tile.rainfall>=66) return rgba(40,97,63);
    return rgba(120,157,78);
}
bool validRegion(const df::world_data* data,int x,int y) {
    return data && data->region_map && x>=0 && y>=0 && x<data->world_width && y<data->world_height && data->region_map[x];
}
int maximumEmbarkDim() {return std::clamp(d_init?d_init->dwarf.maximum_embark_dim:6,1,16);}
bool tileHasAquifer(const df::world_data* data,const df::region_map_entry& tile,
                    const df::world_region_details* details,int lx,int ly,int elevation) {
    if(!world || !indexValid(tile.geo_index,data->geo_biomes.size())) return false;
    const auto* geo=data->geo_biomes[tile.geo_index]; if(!geo) return false;
    int max_soil_depth=std::max((154-elevation)/5,1),min_z=0;
    if(!tile.flags.is_set(df::region_map_entry_flags::is_lake) &&
       (tile.elevation>=150 || (tile.elevation<100 && details &&
        (geo->type==df::geo_biome_type::OCEAN_SHALLOW_STANDARD || geo->type==df::geo_biome_type::OCEAN_SHALLOW_VOLCANIC) &&
        details->ocean_beach_comp.soil_freq<500))) max_soil_depth=0;
    if(details) for(const auto* feature:details->features[lx][ly])
        if(feature && feature->feature_idx==-1 && feature->min_z!=-30000 && indexValid(feature->layer,data->underground_regions.size()))
            if(const auto* layer=data->underground_regions[feature->layer];layer && layer->type==df::feature_layer_type::MAGMA_CORE)
                min_z=feature->min_z;
    std::array<Phase10GeoLayerValues,16> layers{};
    const size_t count=std::min(geo->layers.size(),layers.size());
    for(size_t l=0;l<count;++l) {
        const auto* layer=geo->layers[l]; if(!layer) return false;
        const auto* raw=indexValid(layer->mat_index,world->raws.inorganics.all.size())?world->raws.inorganics.all[layer->mat_index]:nullptr;
        layers[l]={layer->top_height,layer->bottom_height,
            layer->type==df::geo_layer_type::SOIL || layer->type==df::geo_layer_type::SOIL_SAND,
            raw && raw->flags.is_set(df::inorganic_flags::AQUIFER)};
    }
    return phase10LayersHaveAquifer(layers,count,elevation,max_soil_depth,min_z);
}
bool undeadSiteWarning(const df::world_data* data) {
    if(!world || !data) return false;
    for(const auto* entity:world->entities.all) {
        if(!entity || entity->flags.bits.dead || entity->type!=df::historical_entity_type::SiteGovernment) continue;
        int64_t distance=-1;
        bool has_distance=false,has_undead_fortress=false;
        for(const auto* link:entity->site_links) {
            if(!link || !(link->flags.bits.residence || link->flags.bits.capital || link->flags.bits.fortress)) continue;
            const auto* site=df::world_site::find(link->target); if(!site) continue;
            if(site->type==df::world_site_type::Fortress) for(const auto* inhabitant:site->populace.inhabitants)
                if(inhabitant && inhabitant->pop_spec.special_controlling_enid==-1 && inhabitant->pop_spec.interaction_index!=-1) {
                    has_undead_fortress=true; break;
                }
            if(!validRegion(data,site->pos.x,site->pos.y)) continue;
            const int32_t path=data->region_map[site->pos.x][site->pos.y].path_map;
            if(path<data->path_start) continue;
            const int64_t current=int64_t{path}-data->path_start;
            if(!has_distance || current<distance) distance=current;
            has_distance=true;
        }
        if(has_distance && distance<=10 && has_undead_fortress) return true;
    }
    return false;
}
const df::world_region_details* siteRegionDetails(const df::world_data* data,int rx,int ry) {
    for(const auto* details:data->midmap_data.region_details)
        if(details && details->pos.x==rx && details->pos.y==ry) return details;
    return nullptr;
}
bool siteDetailsPresent(const df::viewscreen_choose_start_sitest* screen,const df::world_data* data) {
    const auto& min=screen->location.embark_pos_min; const auto& max=screen->location.embark_pos_max;
    for(int rx=min.x/16;rx<=max.x/16;++rx) for(int ry=min.y/16;ry<=max.y/16;++ry)
        if(!siteRegionDetails(data,rx,ry)) return false;
    return true;
}
bool nativeSiteStateNeedsRefresh(const df::viewscreen_choose_start_sitest* screen,const df::world_data* data) {
    const auto& location=screen->location;
    return phase10NativeSiteStateNeedsRefresh(
        {location.region_pos.x,location.region_pos.y,location.embark_pos_min.x,location.embark_pos_min.y,
            location.embark_pos_max.x,location.embark_pos_max.y},
        {screen->neighbor_hover_ax,screen->neighbor_hover_ay,screen->neighbor_hover_mm_sx,screen->neighbor_hover_mm_sy,
            screen->neighbor_hover_mm_ex,screen->neighbor_hover_mm_ey},siteDetailsPresent(screen,data));
}
// Simulation ownership only. Native render refreshes neighbors/pathfinding and
// generates details for every embark tile, including all crossed region tiles.
bool refreshNativeSiteState(df::viewscreen_choose_start_sitest* screen,const df::world_data* data) {
    const auto& location=screen->location;
    if(!world || world->world_data!=data || !gps || !enabler || !init || !gps->screen ||
       gps->dimx<=0 || gps->dimy<=0 || screen->setting_up_map_timer!=0 ||
       !validRegion(data,location.region_pos.x,location.region_pos.y) ||
       !phase10EmbarkBoundsValid(location.embark_pos_min.x,location.embark_pos_min.y,
           location.embark_pos_max.x,location.embark_pos_max.y,data->world_width,data->world_height,maximumEmbarkDim())) return false;
    auto browsing=std::tie(screen->choosing_embark,screen->zoomed_in,screen->zoom_cent_x,screen->zoom_cent_y,
        screen->choosing_civilization,screen->choosing_reclaim,screen->doing_site_finder,screen->animating_quick_start_timer,
        screen->mouse_scrolling_map,screen->mouse_anchor_mx,screen->mouse_anchor_my,screen->mouse_anchor_pmx,screen->mouse_anchor_pmy,
        screen->warn_flags.whole,screen->warn_mm_startx,screen->warn_mm_endx,screen->warn_mm_starty,screen->warn_mm_endy);
    const auto previous_browsing=std::make_tuple(screen->choosing_embark,screen->zoomed_in,screen->zoom_cent_x,screen->zoom_cent_y,
        screen->choosing_civilization,screen->choosing_reclaim,screen->doing_site_finder,screen->animating_quick_start_timer,
        screen->mouse_scrolling_map,screen->mouse_anchor_mx,screen->mouse_anchor_my,screen->mouse_anchor_pmx,screen->mouse_anchor_pmy,
        screen->warn_flags.whole,screen->warn_mm_startx,screen->warn_mm_endx,screen->warn_mm_starty,screen->warn_mm_endy);
    auto mouse=std::tie(gps->mouse_x,gps->mouse_y,gps->precise_mouse_x,gps->precise_mouse_y,enabler->tracking_on,
        enabler->mouse_lbut,enabler->mouse_rbut,enabler->mouse_mbut,enabler->mouse_lbut_down,enabler->mouse_rbut_down,
        enabler->mouse_mbut_down,enabler->mouse_lbut_lift,enabler->mouse_rbut_lift,enabler->mouse_mbut_lift);
    const auto previous_mouse=std::make_tuple(gps->mouse_x,gps->mouse_y,gps->precise_mouse_x,gps->precise_mouse_y,enabler->tracking_on,
        enabler->mouse_lbut,enabler->mouse_rbut,enabler->mouse_mbut,enabler->mouse_lbut_down,enabler->mouse_rbut_down,
        enabler->mouse_mbut_down,enabler->mouse_lbut_lift,enabler->mouse_rbut_lift,enabler->mouse_mbut_lift);
    auto paint=std::tie(gps->screenx,gps->screeny,gps->screenf,gps->screenb,gps->screenbright,gps->use_old_16_colors,
        gps->screen_color_r,gps->screen_color_g,gps->screen_color_b,gps->screen_color_br,gps->screen_color_bg,gps->screen_color_bb,
        gps->clipx,gps->clipy,gps->display_title,gps->display_background,gps->top_in_use,gps->refresh_buffer_val);
    const auto previous_paint=std::make_tuple(gps->screenx,gps->screeny,gps->screenf,gps->screenb,gps->screenbright,gps->use_old_16_colors,
        gps->screen_color_r,gps->screen_color_g,gps->screen_color_b,gps->screen_color_br,gps->screen_color_bg,gps->screen_color_bb,
        gps->clipx,gps->clipy,gps->display_title,gps->display_background,gps->top_in_use,gps->refresh_buffer_val);
    auto neighbor_key=std::tie(screen->neighbor_hover_ax,screen->neighbor_hover_ay,screen->neighbor_hover_mm_sx,
        screen->neighbor_hover_mm_sy,screen->neighbor_hover_mm_ex,screen->neighbor_hover_mm_ey);
    const auto previous_neighbor_key=std::make_tuple(screen->neighbor_hover_ax,screen->neighbor_hover_ay,screen->neighbor_hover_mm_sx,
        screen->neighbor_hover_mm_sy,screen->neighbor_hover_mm_ex,screen->neighbor_hover_mm_ey);
    screen->choosing_embark=true; screen->zoomed_in=true;
    screen->zoom_cent_x=location.region_pos.x*16+8; screen->zoom_cent_y=location.region_pos.y*16+8;
    screen->choosing_civilization=false; screen->choosing_reclaim=false; screen->doing_site_finder=false;
    screen->animating_quick_start_timer=0; screen->mouse_scrolling_map=false;
    screen->warn_flags.whole=0;
    screen->warn_mm_startx=location.embark_pos_min.x; screen->warn_mm_endx=location.embark_pos_max.x;
    screen->warn_mm_starty=location.embark_pos_min.y; screen->warn_mm_endy=location.embark_pos_max.y;
    // Native zoomed hover requires tracking. Negative precise coordinates select
    // its tile-coordinate path: zoom center - grid/2 + mouse = zoom center.
    // This avoids map-port dimensions and keeps the hover in the chosen region
    // at every window size; render only reads location, with all buttons clear.
    gps->mouse_x=init->display.grid_x/2; gps->mouse_y=init->display.grid_y/2;
    gps->precise_mouse_x=-1; gps->precise_mouse_y=-1;
    enabler->tracking_on=1;
    enabler->mouse_lbut=0; enabler->mouse_rbut=0; enabler->mouse_mbut=0;
    enabler->mouse_lbut_down=0; enabler->mouse_rbut_down=0; enabler->mouse_mbut_down=0;
    enabler->mouse_lbut_lift=0; enabler->mouse_rbut_lift=0; enabler->mouse_mbut_lift=0;
    // Force the native cache-key comparison to miss even if only details expired.
    screen->neighbor_hover_ax=-1;
    // Calls only the native viewscreen virtual, not DFHack's render/update hooks.
    // Tile-buffer writes are covered by the Phase 10 fullscreen canvas.
    screen->render(enabler->clock);
    browsing=previous_browsing; mouse=previous_mouse; paint=previous_paint;
    // Keep the refreshed neighbor key/vectors and world caches, not the UI state.
    const bool refreshed=!nativeSiteStateNeedsRefresh(screen,data);
    if(!refreshed) neighbor_key=previous_neighbor_key;
    return refreshed;
}
// Shared by snapshots and launch commands so stale/invalid boxes cannot embark.
void validateSite(Phase10SiteSelectSnapshot& result,df::viewscreen_choose_start_sitest* screen,const df::world_data* data) {
    const auto& min=screen->location.embark_pos_min; const auto& max=screen->location.embark_pos_max;
    const int w=int{max.x}-min.x+1,h=int{max.y}-min.y+1;
    result.max_embark_dim=maximumEmbarkDim();
    bool valid_bounds=data && phase10EmbarkBoundsValid(min.x,min.y,max.x,max.y,data->world_width,data->world_height,result.max_embark_dim);
    if(valid_bounds && nativeSiteStateNeedsRefresh(screen,data) && !refreshNativeSiteState(screen,data)) valid_bounds=false;
    result.is_ocean=false; result.is_mountain=false; result.has_site_overlap=false;
    bool has_embarkable_tile=false,all_ocean=valid_bounds,all_mountain=valid_bounds;
    uint16_t warn_flags=phase10EmbarkWarnFlags(0,w,h,
        d_init?d_init->dwarf.embark_rect[0]:4,d_init?d_init->dwarf.embark_rect[1]:4);
    std::map<std::pair<int,int>,const df::world_region_details*> region_details;
    if(valid_bounds) for(int ex=min.x;ex<=max.x;++ex) for(int ey=min.y;ey<=max.y;++ey) {
        const int rx=ex/16,ry=ey/16,lx=ex%16,ly=ey%16;
        auto [cached,inserted]=region_details.try_emplace({rx,ry},nullptr);
        if(inserted) cached->second=siteRegionDetails(data,rx,ry);
        const auto* details=cached->second;
        if(!details) {valid_bounds=false;all_ocean=false;all_mountain=false;continue;}
        const auto [bx,by]=phase10ApplyBiomeOffset(rx,ry,details->biome[lx][ly],data->world_width,data->world_height);
        if(!validRegion(data,bx,by)) {valid_bounds=false;all_ocean=false;all_mountain=false;continue;}
        const auto& tile=data->region_map[bx][by];
        const bool lake=tile.flags.is_set(df::region_map_entry_flags::is_lake);
        all_ocean=all_ocean && !lake && tile.elevation<100;
        all_mountain=all_mountain && !lake && tile.elevation>=150;
        has_embarkable_tile=has_embarkable_tile || phase10EmbarkTileLandable(tile.elevation,false,lake);
        int elevation=details->elevation[lx][ly];
        if(!lake && tile.elevation<100 && elevation==99) elevation=98;
        const bool aquifer=tileHasAquifer(data,tile,details,lx,ly,elevation);
        // DF's regional drainage determines light versus heavy aquifers.
        warn_flags|=phase10TileWarnFlags(tile.salinity,tile.savagery,tile.evilness,aquifer,tile.drainage%20==7);
    }
    result.is_ocean=all_ocean; result.is_mountain=all_mountain;
    const auto* civ=indexValid(screen->selected_civ,screen->start_civ.size())?screen->start_civ[screen->selected_civ]:nullptr;
    bool has_living_member=false;
    if(civ) for(const auto* nem:civ->nemesis) if(nem && nem->figure && nem->figure->died_year==-1) {has_living_member=true;break;}
    warn_flags=phase10SiteWarnFlags(warn_flags,d_init && d_init->feature.flags.is_set(df::d_init_flags4::EMBARK_WARNING_ALWAYS),
        civ!=nullptr,has_living_member,undeadSiteWarning(data));
    if(data) for(const auto* site:data->sites) if(site && phase10SiteOverlaps(min.x,min.y,max.x,max.y,
        site->global_min_x,site->global_min_y,site->global_max_x,site->global_max_y,site->type,
        site->flag.is_set(df::site_flag_type::HIDDEN),site->flag.is_set(df::site_flag_type::IGNORED_BY_LEGENDS))) {
        result.has_site_overlap=true; break;
    }
    result.warn_flags=warn_flags;
    result.embark_location_valid=valid_bounds && has_embarkable_tile && !result.has_site_overlap &&
        phase10EmbarkBoundsValid(min.x,min.y,max.x,max.y,data->world_width,data->world_height,result.max_embark_dim);
}
Phase10WorldSignature worldSignature(const df::world_data* data) {
    Phase10WorldSignature signature;
    signature.world_name=data->name.first_name; signature.world_name_words=data->name.words;
    signature.sites_count=data->sites.size();
    if(!data->sites.empty()) {
        if(data->sites.front()) signature.first_site_id=data->sites.front()->id;
        if(data->sites.back()) signature.last_site_id=data->sites.back()->id;
    }
    const std::array<std::pair<int,int>,5> points{{{0,0},{data->world_width-1,0},{0,data->world_height-1},
        {data->world_width-1,data->world_height-1},{data->world_width/2,data->world_height/2}}};
    for(size_t i=0;i<points.size();++i) {
        const auto [x,y]=points[i]; signature.elevations[i]=validRegion(data,x,y)?data->region_map[x][y].elevation:INT32_MIN;
    }
    return signature;
}
void collectSite(Phase10Cache& cache,Phase10SiteSelectSnapshot& result,df::viewscreen_choose_start_sitest* screen) {
    auto* data=world?world->world_data:nullptr;
    if(!data || !data->region_map || data->world_width<=0 || data->world_height<=0) {clearPhase10Cache(cache);return;}
    if(phase10UpdateCacheSignature(cache,data,data->world_width,data->world_height,worldSignature(data))) {
        cache.world_map_rgba.assign(size_t(data->world_width)*data->world_height,0xff000000u); cache.sites.clear();
        for(int x=0;x<data->world_width;++x) if(data->region_map[x]) for(int y=0;y<data->world_height;++y)
            cache.world_map_rgba[size_t(y)*data->world_width+x]=terrainColor(data->region_map[x][y]);
        for(auto* site:data->sites) if(site) cache.sites.push_back({site->id,site->pos.x,site->pos.y,translated(site->name),site->civ_id,false});
    }
    result.world_width=cache.world_width; result.world_height=cache.world_height;
    result.world_map_rgba=cache.world_map_rgba; result.sites=cache.sites;
    result.region_x=screen->location.region_pos.x; result.region_y=screen->location.region_pos.y;
    result.embark_min_x=screen->location.embark_pos_min.x; result.embark_min_y=screen->location.embark_pos_min.y;
    result.embark_max_x=screen->location.embark_pos_max.x; result.embark_max_y=screen->location.embark_pos_max.y;
    result.selected_civ_index=screen->selected_civ;
    for(size_t i=0;i<screen->start_civ.size();++i) if(auto* civ=screen->start_civ[i]) {
        const int pop=i<screen->start_civ_entpop_num.size()?screen->start_civ_entpop_num[i]:0;
        const int sites=i<screen->start_civ_site_num.size()?screen->start_civ_site_num[i]:0;
        result.start_civs.push_back({static_cast<int32_t>(i),civ->id,translated(civ->name),pop,sites});
        if(static_cast<int32_t>(i)==screen->selected_civ) for(auto& marker:result.sites) marker.is_own_civ=marker.civ_id==civ->id;
    }
    if(validRegion(data,result.region_x,result.region_y)) {
        const auto& tile=data->region_map[result.region_x][result.region_y];
        result.elevation=tile.elevation; result.rainfall=tile.rainfall; result.temperature=tile.temperature;
        result.drainage=tile.drainage; result.volcanism=tile.volcanism; result.savagery=tile.savagery; result.evilness=tile.evilness;
        result.has_river=tile.flags.is_set(df::region_map_entry_flags::has_river);
        result.is_mountain=tile.elevation>=150;
    }
    validateSite(result,screen,data); result.setting_up_embark=screen->setting_up_map_timer>0;
}
df::caste_raw* animalCaste(const df::viewscreen_setupdwarfgamest* screen,int index) {
    if(!world || !indexValid(index,screen->etl.race.size()) || !indexValid(index,screen->etl.caste.size()) || !indexValid(index,screen->etl.profession.size())) return nullptr;
    const int race=screen->etl.race[index],caste=screen->etl.caste[index];
    if(!indexValid(race,world->raws.creatures.all.size())) return nullptr;
    auto* raw=world->raws.creatures.all[race];
    return raw && indexValid(caste,raw->caste.size())?raw->caste[caste]:nullptr;
}
int animalCost(const df::viewscreen_setupdwarfgamest* screen,int index) {
    auto* caste=animalCaste(screen,index); if(!caste) return 0;
    const auto profession=screen->etl.profession[index];
    const int64_t cost=phase10PetEmbarkCost(caste->misc.petvalue,caste->misc.petvalue_divisor,
        profession==df::profession::TRAINED_HUNTER || profession==df::profession::TRAINED_WAR);
    return cost<=INT32_MAX?static_cast<int32_t>(cost):0;
}
int supplyCost(df::item* item) {
    return std::max(1,Items::getItemBaseValue(item->getType(),item->getSubtype(),item->getMaterial(),item->getMaterialIndex()));
}
bool matchesSupply(df::item* item,const df::itinfost* info) {
    return item && info && item->getType()==info->item_type && item->getSubtype()==info->item_subtype &&
        item->getMaterial()==info->mattype && item->getMaterialIndex()==info->matindex;
}
int catalogListIndex(const df::viewscreen_setupdwarfgamest* screen,int cat,df::item* item) {
    for(size_t i=0;i<screen->etl.list[cat].size();++i) {
        const auto* info=screen->etl.list[cat][i];
        if(info && info->on>0 && matchesSupply(item,info)) return static_cast<int>(i);
    }
    return -1;
}
int64_t supplyCount(const df::viewscreen_setupdwarfgamest* screen,int cat,const df::itinfost* info) {
    int64_t count=0;
    for(auto* item:screen->s_item[cat]) if(matchesSupply(item,info)) count+=item->getStackSize();
    return count;
}
void collectEmbark(Phase10EmbarkSetupSnapshot& result,df::viewscreen_setupdwarfgamest* screen) {
    result.initial_selection=screen->initial_selection!=0; result.preparing_embark=screen->preparing_map_timer>0;
    result.points_remaining=screen->points_remaining;
    result.fort_name=DF2UTF(screen->fort_name.first_name); result.fort_translated_name=translated(screen->fort_name);
    result.group_name=DF2UTF(screen->group_name.first_name); result.group_translated_name=translated(screen->group_name);
    std::set<int> seen;
    for(size_t tab=0;tab<screen->embark_skills.size();++tab) for(auto skill:screen->embark_skills[tab])
        if(skill>=0 && seen.insert(skill).second) result.available_skills.push_back({int32_t(skill),ENUM_KEY_STR(job_skill,skill),DF2UTF(ENUM_ATTR(job_skill,caption,skill)),static_cast<int32_t>(tab)});
    for(size_t i=0;i<screen->dwarf_info.size();++i) if(auto* dwarf=screen->dwarf_info[i]) {
        EmbarkDwarfEntry entry; entry.index=static_cast<int32_t>(i);
        auto& name=i<screen->s_unit.size() && screen->s_unit[i]?screen->s_unit[i]->name:dwarf->name;
        entry.first_name=DF2UTF(name.first_name); entry.nickname=DF2UTF(name.nickname); entry.display_name=translated(name);
        entry.skill_picks_left=dwarf->skill_picks_left; result.total_skill_picks_left+=entry.skill_picks_left;
        for(size_t sk=0;sk<dwarf->skilllevel.size();++sk) if(dwarf->skilllevel[sk]>0) entry.skills.emplace_back(static_cast<int32_t>(sk),int32_t(dwarf->skilllevel[sk]));
        result.dwarves.push_back(std::move(entry));
    }
    for(size_t cat=0;cat<screen->s_item.size();++cat) for(size_t i=0;i<screen->s_item[cat].size();++i) if(auto* item=screen->s_item[cat][i]) {
        EmbarkSupplyEntry entry; entry.category_id=static_cast<int32_t>(cat); entry.item_index=static_cast<int32_t>(i);
        entry.item_id=item->id;
        entry.category_key=ENUM_KEY_STR(entity_sell_category,static_cast<df::entity_sell_category>(cat));
        entry.raw_name=DF2UTF(Items::getDescription(item,0,false)); entry.display_name=entry.raw_name;
        entry.catalog_list_index=catalogListIndex(screen,static_cast<int>(cat),item);
        entry.stack_size=item->getStackSize(); entry.unit_cost=supplyCost(item); result.supplies.push_back(std::move(entry));
    }
    for(size_t cat=0;cat<screen->etl.list.size();++cat) for(size_t i=0;i<screen->etl.list[cat].size();++i) {
        const auto* info=screen->etl.list[cat][i]; if(!info || info->on<=0) continue;
        EmbarkCatalogEntry entry; entry.category_id=static_cast<int32_t>(cat); entry.list_index=static_cast<int32_t>(i);
        entry.category_key=ENUM_KEY_STR(entity_sell_category,static_cast<df::entity_sell_category>(cat));
        const auto material=MaterialInfo(info->mattype,info->matindex).toString();
        const auto item_type=ItemTypeInfo(info->item_type,info->item_subtype).toString();
        entry.raw_name=DF2UTF(material.empty()?item_type:material+" "+item_type); entry.display_name=entry.raw_name;
        entry.unit_cost=std::max(1,Items::getItemBaseValue(info->item_type,info->item_subtype,info->mattype,info->matindex));
        entry.chosen_count=static_cast<int32_t>(std::clamp<int64_t>(supplyCount(screen,static_cast<int>(cat),info),0,INT32_MAX));
        result.supply_catalog.push_back(std::move(entry));
    }
    for(size_t i=0;i<screen->etl.race.size();++i) if(auto* caste=animalCaste(screen,static_cast<int>(i))) {
        EmbarkAnimalEntry entry; entry.etl_index=static_cast<int32_t>(i); entry.race_id=screen->etl.race[i]; entry.caste_id=screen->etl.caste[i]; entry.profession_id=screen->etl.profession[i];
        entry.raw_name=DF2UTF(caste->caste_name[0]); entry.display_name=entry.raw_name;
        if(screen->etl.profession[i]==df::profession::TRAINED_HUNTER) entry.display_name+=" (hunting)";
        if(screen->etl.profession[i]==df::profession::TRAINED_WAR) entry.display_name+=" (war)";
        entry.sex_label=caste->sex==df::pronoun_type::she?"female":caste->sex==df::pronoun_type::he?"male":"sexless";
        entry.unit_cost=animalCost(screen,static_cast<int>(i));
        for(size_t chosen=0;chosen<screen->chosen_pet_index.size() && chosen<screen->chosen_pet_num.size();++chosen)
            if(screen->chosen_pet_index[chosen]==static_cast<int32_t>(i)) {entry.chosen_count=screen->chosen_pet_num[chosen];break;}
        result.animals.push_back(std::move(entry));
    }
    for(size_t i=0;i<screen->embark_profile.size();++i) if(auto* profile=screen->embark_profile[i]) result.profiles.push_back({static_cast<int32_t>(i),DF2UTF(profile->name)});
    for(auto* objection:screen->objection) if(objection) result.objections.push_back(DF2UTF(*objection));
}
// feed may consume mouse state; restore all injected values before returning.
bool simulateTitleGridClick(df::viewscreen* screen,int mx,int my) {
    if(!screen || !gps || !enabler || mx<0 || my<0 || mx>=gps->dimx || my>=gps->dimy) return false;
    const auto old_x=gps->mouse_x,old_y=gps->mouse_y,old_px=gps->precise_mouse_x,old_py=gps->precise_mouse_y;
    const auto old_button=enabler->mouse_lbut,old_tracking=enabler->tracking_on;
    gps->mouse_x=mx; gps->mouse_y=my; gps->precise_mouse_x=mx*gps->tile_pixel_x; gps->precise_mouse_y=my*gps->tile_pixel_y;
    enabler->mouse_lbut=1; enabler->tracking_on=1;
    std::set<df::interface_key> keys; screen->feed(&keys);
    gps->mouse_x=old_x; gps->mouse_y=old_y; gps->precise_mouse_x=old_px; gps->precise_mouse_y=old_py;
    enabler->mouse_lbut=old_button; enabler->tracking_on=old_tracking;
    return true;
}
bool clickMainChoice(df::viewscreen_titlest* screen,df::main_choice_type choice) {
    const auto it=std::find(screen->menu_line_id.begin(),screen->menu_line_id.end(),choice);
    if(it==screen->menu_line_id.end() || !gps || !init) return false;
    screen->mode=df::title_mode_type::MAIN_MENU;
    return simulateTitleGridClick(screen,init->display.grid_x/2,phase10TitleMainChoiceY(init->display.grid_y,screen->menu_line_id.size(),it-screen->menu_line_id.begin()));
}
void leaveScreen(df::viewscreen* screen) {std::set<df::interface_key> keys{df::interface_key::LEAVESCREEN};screen->feed(&keys);}
std::string dfName(const std::string& text) {auto result=UTF2DF(text);if(result.size()>63) result.resize(63);return result;}
bool availableSkill(const df::viewscreen_setupdwarfgamest* screen,int skill) {
    if(skill<0 || skill>df::enum_traits<df::job_skill>::last_item_value) return false;
    for(const auto& tab:screen->embark_skills) if(std::find(tab.begin(),tab.end(),static_cast<df::job_skill>(skill))!=tab.end()) return true;
    return false;
}
// Validate the three native animal count arrays before any budget mutation.
bool animalCounts(const df::viewscreen_setupdwarfgamest* screen,std::vector<int32_t>& counts) {
    if(screen->etl.race.size()!=screen->availpetrace_num.size() || screen->chosen_pet_index.size()!=screen->chosen_pet_num.size()) return false;
    counts.assign(screen->etl.race.size(),0);
    for(size_t i=0;i<screen->chosen_pet_index.size();++i) {
        const int index=screen->chosen_pet_index[i],count=screen->chosen_pet_num[i];
        if(!indexValid(index,counts.size()) || counts[index]!=0 || count<=0 || count>INT16_MAX) return false;
        counts[index]=count;
    }
    for(size_t i=0;i<counts.size();++i) if(counts[i]!=screen->availpetrace_num[i]) return false;
    return true;
}
// Only browsing/modal state is restored; native item, skill, pet and budget changes survive.
struct EmbarkBrowseState {
    int8_t initial_selection,viewing_objections,saving_profile;
    int32_t mode,scroll_position_initial_selection,scroll_position_category_item;
    bool embark_confirmation,entering_item_filter,scrolling_initial_selection,scrolling_category_item;
    df::entity_sell_category current_category;
    std::string item_filter;
    explicit EmbarkBrowseState(const df::viewscreen_setupdwarfgamest* screen):
        initial_selection(screen->initial_selection),viewing_objections(screen->viewing_objections),saving_profile(screen->saving_profile),
        mode(screen->mode),scroll_position_initial_selection(screen->scroll_position_initial_selection),
        scroll_position_category_item(screen->scroll_position_category_item),embark_confirmation(screen->embark_confirmation),
        entering_item_filter(screen->entering_item_filter),scrolling_initial_selection(screen->scrolling_initial_selection),
        scrolling_category_item(screen->scrolling_category_item),current_category(screen->current_category),item_filter(screen->item_filter) {}
    void restore(df::viewscreen_setupdwarfgamest* screen) const {
        screen->initial_selection=initial_selection; screen->viewing_objections=viewing_objections; screen->saving_profile=saving_profile;
        screen->mode=mode; screen->scroll_position_initial_selection=scroll_position_initial_selection;
        screen->scroll_position_category_item=scroll_position_category_item; screen->embark_confirmation=embark_confirmation;
        screen->entering_item_filter=entering_item_filter; screen->scrolling_initial_selection=scrolling_initial_selection;
        screen->scrolling_category_item=scrolling_category_item; screen->current_category=current_category; screen->item_filter=item_filter;
    }
};
bool applyProfile(df::viewscreen_setupdwarfgamest* screen,int index) {
    if(!indexValid(index,screen->embark_profile.size()) || !screen->embark_profile[index] || !gps || !enabler || !init) return false;
    const int visible_rows=(init->display.grid_y-31)/3;
    if(visible_rows<=0) return false;
    int32_t min_x,max_x; phase10SetupMainDims(init->display.grid_x,init->display.max_interface_percentage,min_x,max_x);
    const EmbarkBrowseState previous(screen);
    std::vector<std::pair<decltype(df::setup_character_info::skilllevel),int16_t>> skills(screen->dwarf_info.size());
    for(size_t i=0;i<screen->dwarf_info.size();++i) if(auto* dwarf=screen->dwarf_info[i]) {
        skills[i]={dwarf->skilllevel,dwarf->skill_picks_left};
        int total=dwarf->skill_picks_left;
        for(const auto level:dwarf->skilllevel) total+=static_cast<int>(level);
        dwarf->skilllevel.fill(df::skill_rating::Dabbling);
        dwarf->skill_picks_left=static_cast<int16_t>(std::clamp(total,0,10));
    }
    const auto pet_index=screen->chosen_pet_index,pet_num=screen->chosen_pet_num;
    screen->chosen_pet_index.clear(); screen->chosen_pet_num.clear();
    screen->initial_selection=1; screen->embark_confirmation=false; screen->viewing_objections=0; screen->saving_profile=0;
    screen->scroll_position_initial_selection=index; screen->scrolling_initial_selection=false;
    const int count=static_cast<int>(screen->embark_profile.size());
    const int start=std::clamp(index,0,std::max(0,count-visible_rows));
    const bool clicked=simulateTitleGridClick(screen,min_x+12,27+3*(index-start));
    if(clicked && screen->initial_selection==0) return true;
    for(size_t i=0;i<screen->dwarf_info.size();++i) if(auto* dwarf=screen->dwarf_info[i]) {
        dwarf->skilllevel=skills[i].first; dwarf->skill_picks_left=skills[i].second;
    }
    screen->chosen_pet_index=pet_index; screen->chosen_pet_num=pet_num;
    previous.restore(screen); return false;
}
bool adjustSupply(df::viewscreen_setupdwarfgamest* screen,const Phase10CommandPayload& p) {
    const int cat=p.category_id;
    if(!indexValid(cat,screen->s_item.size()) || !indexValid(cat,screen->etl.list.size()) || (p.delta!=1 && p.delta!=-1)) return false;
    int list_index=p.catalog_list_index;
    int item_index=p.item_index;
    df::item_actual* item=nullptr;
    if(list_index<0) {
        if(p.item_id>=0) {
            const auto& items=screen->s_item[cat];
            const auto found=std::find_if(items.begin(),items.end(),[&](const auto* it) {return it && it->id==p.item_id;});
            if(found==items.end()) return false;
            item_index=static_cast<int>(found-items.begin()); item=*found;
        } else {
            if(!indexValid(item_index,screen->s_item[cat].size()) || !(item=screen->s_item[cat][item_index])) return false;
        }
        list_index=catalogListIndex(screen,cat,item);
    }
    if(list_index>=0) {
        if(!indexValid(list_index,screen->etl.list[cat].size()) || !gps || !enabler || !init) return false;
        const auto* info=screen->etl.list[cat][list_index]; if(!info || info->on<=0) return false;
        int visible_idx=0,visible_count=0;
        for(size_t i=0;i<screen->etl.list[cat].size();++i) {
            if(const auto* candidate=screen->etl.list[cat][i];candidate && candidate->on>0) {
                ++visible_count;
                if(i<static_cast<size_t>(list_index)) ++visible_idx;
            }
        }
        int32_t left_x,right_x;
        phase10SupplyPanelRightXs(init->display.grid_x,init->display.grid_y,init->display.max_interface_percentage,0,visible_count,left_x,right_x);
        const int points=screen->points_remaining; const int64_t count=supplyCount(screen,cat,info);
        const EmbarkBrowseState previous(screen);
        screen->initial_selection=0; screen->mode=1; screen->embark_confirmation=false; screen->viewing_objections=0; screen->saving_profile=0;
        screen->entering_item_filter=false; screen->item_filter.clear(); screen->current_category=static_cast<df::entity_sell_category>(cat);
        screen->scroll_position_category_item=visible_idx; screen->scrolling_category_item=false;
        const bool clicked=simulateTitleGridClick(screen,p.delta>0?right_x-5:right_x-1,12);
        previous.restore(screen);
        const int64_t new_count=supplyCount(screen,cat,info);
        return clicked && (p.delta>0?(new_count>count && screen->points_remaining<points):
            (new_count<count && screen->points_remaining>points));
    }
    if(!item || !gps || !enabler || !init) return false;
    const EmbarkBrowseState previous(screen);
    const auto expanders=screen->item_expander_on;
    const int scroll=screen->scroll_position_item;
    const bool scrolling=screen->scrolling_item;
    int preceding=0,nonempty=0;
    for(size_t i=0;i<screen->s_item.size();++i) if(!screen->s_item[i].empty()) {
        ++nonempty; if(i<static_cast<size_t>(cat)) ++preceding;
    }
    const int target_row=2*preceding+2+3*item_index;
    const int left_rows=2*nonempty+3*static_cast<int>(screen->s_item[cat].size());
    const auto stack_count=[&]() {
        int64_t count=0;
        for(auto* selected:screen->s_item[cat]) if(selected) count+=selected->getStackSize();
        return count;
    };
    const int64_t old_count=stack_count(); const auto old_rows=screen->s_item[cat].size();
    const int old_points=screen->points_remaining;
    screen->initial_selection=0; screen->mode=1; screen->embark_confirmation=false; screen->viewing_objections=0; screen->saving_profile=0;
    screen->entering_item_filter=false; screen->item_filter.clear(); screen->scrolling_item=false;
    screen->item_expander_on.fill(false); screen->item_expander_on[cat]=true;
    screen->scroll_position_item=target_row;
    int32_t left_x,right_x;
    phase10SupplyPanelRightXs(init->display.grid_x,init->display.grid_y,init->display.max_interface_percentage,left_rows,0,left_x,right_x);
    const bool clicked=simulateTitleGridClick(screen,p.delta>0?left_x-5:left_x-2,9);
    previous.restore(screen); screen->item_expander_on=expanders;
    screen->scroll_position_item=scroll; screen->scrolling_item=scrolling;
    const int64_t new_count=stack_count();
    return clicked && (p.delta>0?(new_count>old_count && screen->points_remaining<old_points):
        ((new_count<old_count || screen->s_item[cat].size()<old_rows) && screen->points_remaining>old_points));
}
} // namespace

LifecycleScreenKind detectPhase10Lifecycle(df::viewscreen* screen) {
    using namespace DFHack;
    if(auto* title=strict_virtual_cast<df::viewscreen_titlest>(screen)) {
        if(!title->managing_mods && !title->uploading_mods && !(game && game->main_interface.settings.open) &&
           !title->game_start_arena && !title->game_start_tutorial && !title->game_start_dungeon && title->mode!=df::title_mode_type::ABOUT) return LifecycleScreenKind::Title;
    } else if(strict_virtual_cast<df::viewscreen_loadgamest>(screen)) {
        // In DFHack 53.17 these modal flags belong to world.rod_loader.
        if(!world || (!world->rod_loader.asking_about_update && !world->rod_loader.notifying_about_failure)) return LifecycleScreenKind::LoadGame;
    } else if(strict_virtual_cast<df::viewscreen_savegamest>(screen)) return LifecycleScreenKind::SaveGame;
    else if(strict_virtual_cast<df::viewscreen_adopt_regionst>(screen)) return LifecycleScreenKind::AdoptRegion;
    else if(strict_virtual_cast<df::viewscreen_choose_game_typest>(screen)) return LifecycleScreenKind::ChooseGameType;
    else if(auto* site=strict_virtual_cast<df::viewscreen_choose_start_sitest>(screen)) {
        // DF 53.17 leaves notes_entering_text uninitialized in the constructor.
        if(!site->doing_site_finder && !site->choosing_reclaim && !(game && game->main_interface.options.open)) return LifecycleScreenKind::ChooseStartSite;
    } else if(auto* setup=strict_virtual_cast<df::viewscreen_setupdwarfgamest>(screen)) {
        if(!setup->doing_custom_settings && !(game && (game->main_interface.options.open || game->main_interface.name_creator.open || game->main_interface.image_creator.open))) return LifecycleScreenKind::SetupDwarfGame;
    }
    return LifecycleScreenKind::None;
}
void collectPhase10Lifecycle(Phase10Cache& cache,FortressSnapshot& snapshot,df::viewscreen* screen,LifecycleScreenKind kind) {
    const auto start=std::chrono::steady_clock::now();
    auto result=std::make_shared<Phase10LifecycleSnapshot>(); result->screen=kind; result->generation=++cache.generation;
    if(kind==LifecycleScreenKind::Title) collectTitle(result->title,static_cast<df::viewscreen_titlest*>(screen));
    else if(kind==LifecycleScreenKind::ChooseGameType) {
        const auto& types=static_cast<df::viewscreen_choose_game_typest*>(screen)->gametypes;
        for(size_t i=0;i<types.size();++i) result->choose_game_type.options.push_back({static_cast<int32_t>(i),int32_t(types[i]),ENUM_KEY_STR(game_type,types[i])});
    } else if(kind==LifecycleScreenKind::ChooseStartSite) collectSite(cache,result->site_select,static_cast<df::viewscreen_choose_start_sitest*>(screen));
    else if(kind==LifecycleScreenKind::SetupDwarfGame) collectEmbark(result->embark_setup,static_cast<df::viewscreen_setupdwarfgamest*>(screen));
    else {
        auto& progress=result->progress;progress.kind=kind;
        if(kind==LifecycleScreenKind::LoadGame) {
            auto* load=static_cast<df::viewscreen_loadgamest*>(screen);progress.title="Load game";
            progress.stage_key=ENUM_KEY_STR(load_game_stage_type,load->cur_step);progress.progress_current=load->progress;
            progress.target_name=DF2UTF(load->cur_save.fort_name.empty()?load->cur_save.world_name:load->cur_save.fort_name);
        } else if(kind==LifecycleScreenKind::SaveGame) {
            auto* save=static_cast<df::viewscreen_savegamest*>(screen);progress.title="Save game";
            progress.stage_key=ENUM_KEY_STR(save_substage,save->saver.substage);progress.progress_current=save->saver.stage;
            progress.progress_max=df::enum_traits<df::save_substage>::last_item_value+1;
            progress.target_name=DF2UTF(save->timeline_name.empty()?save->folder_name:save->timeline_name);
        } else if(kind==LifecycleScreenKind::AdoptRegion) {
            auto* adopt=static_cast<df::viewscreen_adopt_regionst*>(screen);progress.title="Load world";
            progress.stage_key=ENUM_KEY_STR(adopt_region_stage_type,adopt->cur_step);progress.progress_current=adopt->progress;progress.progress_max=35;
            progress.target_name=DF2UTF(adopt->cur_save.display_name);
            if(progress.target_name.empty()) progress.target_name=translated(adopt->cur_save.name);
            if(progress.target_name.empty()) progress.target_name=adopt->cur_save.filename_noext;
        }
    }
    if(!world || !world->world_data) clearPhase10Cache(cache);
    result->collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    snapshot.lifecycle=std::move(result);
}

bool executePhase10Command(const UiCommand& command,DFHack::color_ostream& out) {
    if(command.type==CommandType::LifecycleToggleLegacyPassthrough) return setLegacyPassthrough(command.bool_arg,out);
    auto reject=[&]() {out.printerr("chronicle-ui: lifecycle command {} rejected: screen, target, or budget is no longer valid.\n",static_cast<int>(command.type));return false;};
    auto* top=Gui::getCurViewscreen(true); const auto kind=detectPhase10Lifecycle(top); const auto& p=command.phase10;
    if(kind==LifecycleScreenKind::None) return reject();
    if(command.type>=CommandType::LifecycleTitleLoadSave && command.type<=CommandType::LifecycleTitleQuit) {
        if(kind!=LifecycleScreenKind::Title) return reject();
        auto* title=static_cast<df::viewscreen_titlest*>(top);
        if(command.type==CommandType::LifecycleTitleQuit) {title->breakdown_level=df::interface_breakdown_types::QUIT;return true;}
        if(!gps || !enabler || !init) return reject();
        const int title_x=init->display.grid_x/2;
        const int title_row=phase10TitleMainChoiceY(init->display.grid_y,title->menu_line_id.size(),0);
        if(command.type==CommandType::LifecycleTitleLoadSave) {
            if(!indexValid(p.world_index,title->savegame_header_world.size()) || !title->savegame_header_world[p.world_index] || p.save_folder.empty()) return reject();
            bool found=false;
            for(auto* header:title->savegame_header) if(header && header->filename_noext==p.save_folder && titleWorldIndex(title,header)==p.world_index) {found=true;break;}
            if(!found || !titleChoice(title,df::main_choice_type::Continue)) return reject();
            if(title->mode!=df::title_mode_type::CONTINUE_ACTIVE_WORLD && !clickMainChoice(title,df::main_choice_type::Continue)) return reject();
            if(Gui::getCurViewscreen(true)!=title || title->mode!=df::title_mode_type::CONTINUE_ACTIVE_WORLD) return reject();
            title->scroll_position_world_choice=p.world_index;
            if(!simulateTitleGridClick(title,title_x,title_row) || Gui::getCurViewscreen(true)!=title || title->mode!=df::title_mode_type::CONTINUE_ACTIVE) return reject();
            for(size_t i=0;i<title->savegame_header_game.size();++i) if(auto* header=title->savegame_header_game[i];header && header->filename_noext==p.save_folder && titleWorldIndex(title,header)==p.world_index) {
                title->scroll_position_game_choice=static_cast<int32_t>(i);
                return simulateTitleGridClick(title,title_x,title_row);
            }
            return reject();
        }
        if(command.type==CommandType::LifecycleTitleStartWorld) {
            if(!indexValid(p.region_index,title->region_choice.size()) || !title->region_choice[p.region_index] || !titleChoice(title,df::main_choice_type::Start)) return reject();
            if(title->mode!=df::title_mode_type::CONTINUE_INACTIVE && !clickMainChoice(title,df::main_choice_type::Start)) return reject();
            if(Gui::getCurViewscreen(true)!=title || title->mode!=df::title_mode_type::CONTINUE_INACTIVE) return reject();
            title->scroll_position_region_choice=p.region_index;
            return simulateTitleGridClick(title,title_x,title_row);
        }
        const auto choice=static_cast<df::main_choice_type>(p.title_choice_id);
        if(choice!=df::main_choice_type::NewWorld && choice!=df::main_choice_type::TestingArena && choice!=df::main_choice_type::Mods && choice!=df::main_choice_type::Settings && choice!=df::main_choice_type::AboutDF) return reject();
        return clickMainChoice(title,choice) || reject();
    }
    if(command.type==CommandType::LifecycleChooseGameType) {
        if(kind!=LifecycleScreenKind::ChooseGameType || !gps || !indexValid(p.game_type_index,static_cast<df::viewscreen_choose_game_typest*>(top)->gametypes.size())) return reject();
        return simulateTitleGridClick(top,gps->dimx/2,phase10GameTypeRowY(gps->dimy,p.game_type_index)) || reject();
    }
    if(command.type==CommandType::LifecycleSiteBackToTitle) {
        if(kind!=LifecycleScreenKind::ChooseStartSite && kind!=LifecycleScreenKind::ChooseGameType) return reject();
        leaveScreen(top);return true;
    }
    if(command.type>=CommandType::LifecycleSiteSetLocation && command.type<=CommandType::LifecycleSiteConfirmEmbark) {
        if(kind!=LifecycleScreenKind::ChooseStartSite) return reject();
        auto* site=static_cast<df::viewscreen_choose_start_sitest*>(top);auto* data=world?world->world_data:nullptr;
        if(site->setting_up_map_timer!=0) return reject();
        if(command.type==CommandType::LifecycleSiteSetLocation) {
            if(!data || !data->region_map || data->world_width<=0 || data->world_height<=0) return reject();
            const auto previous_location=site->location;
            const auto previous_cent_x=site->region_cent_x,previous_cent_y=site->region_cent_y;
            const int16_t rx=static_cast<int16_t>(std::clamp<int>(p.region_x,0,std::min(data->world_width-1,int(INT16_MAX)/16)));
            const int16_t ry=static_cast<int16_t>(std::clamp<int>(p.region_y,0,std::min(data->world_height-1,int(INT16_MAX)/16)));
            auto& min=site->location.embark_pos_min; auto& max=site->location.embark_pos_max;
            const auto w=static_cast<int16_t>(p.embark_w>0?p.embark_w:std::clamp(int{max.x}-min.x+1,1,16));
            const auto h=static_cast<int16_t>(p.embark_h>0?p.embark_h:std::clamp(int{max.y}-min.y+1,1,16));
            if(!phase10PlaceEmbarkBox(rx,ry,data->world_width,data->world_height,maximumEmbarkDim(),w,h,min.x,min.y,max.x,max.y)) return reject();
            site->location.region_pos.x=rx; site->location.region_pos.y=ry;
            site->region_cent_x=rx; site->region_cent_y=ry;
            if(nativeSiteStateNeedsRefresh(site,data) && !refreshNativeSiteState(site,data)) {
                site->location=previous_location; site->region_cent_x=previous_cent_x; site->region_cent_y=previous_cent_y;
                return reject();
            }
            site->warn_flags.whole=0;
            site->warn_mm_startx=-1; site->warn_mm_endx=-1;
            site->warn_mm_starty=-1; site->warn_mm_endy=-1;
            site->embark_dx=static_cast<int32_t>(max.x)-min.x+1;
            site->embark_dy=static_cast<int32_t>(max.y)-min.y+1;
            return true;
        }
        if(command.type==CommandType::LifecycleSiteSelectCiv) {
            if(!indexValid(p.civ_index,site->start_civ.size()) || !site->start_civ[p.civ_index]) return reject();
            site->selected_civ=p.civ_index;if(plotinfo) plotinfo->civ_id=site->start_civ[p.civ_index]->id;return true;
        }
        Phase10SiteSelectSnapshot validation; validateSite(validation,site,data);
        if(!validation.embark_location_valid) return reject();
        if(plotinfo) {
            if(!indexValid(site->selected_civ,site->start_civ.size()) || !site->start_civ[site->selected_civ]) return reject();
            plotinfo->civ_id=site->start_civ[site->selected_civ]->id;
        }
        if(game) game->main_interface.help.open=false;
        site->setting_up_map_timer=1;return true;
    }
    if(kind!=LifecycleScreenKind::SetupDwarfGame) return reject();
    auto* setup=static_cast<df::viewscreen_setupdwarfgamest*>(top);
    if(setup->preparing_map_timer!=0) return reject();
    switch(command.type) {
    case CommandType::LifecycleEmbarkEnterCustom:setup->initial_selection=0;setup->mode=0;return true;
    case CommandType::LifecycleEmbarkQuickStart:
        if(game) game->main_interface.help.open=false;
        setup->preparing_map_timer_quick_start=true;setup->preparing_map_timer=1;return true;
    case CommandType::LifecycleEmbarkSetDwarfName: {
        if(!indexValid(p.dwarf_index,setup->dwarf_info.size()) || !setup->dwarf_info[p.dwarf_index]) return reject();
        const auto first=dfName(p.text_primary),nickname=dfName(p.text_secondary);
        const auto updateName=[&](df::language_name& name) {
            if(!first.empty()) name.first_name=first;
            name.nickname=nickname;name.has_name=true;
        };
        updateName(setup->dwarf_info[p.dwarf_index]->name);
        if(indexValid(p.dwarf_index,setup->s_unit.size()) && setup->s_unit[p.dwarf_index]) {
            auto* unit=setup->s_unit[p.dwarf_index];updateName(unit->name);
            if(unit->hist_figure_id>=0) if(auto* hf=df::historical_figure::find(unit->hist_figure_id)) updateName(hf->name);
        }
        return true;
    }
    case CommandType::LifecycleEmbarkAdjustSkill: {
        if(!indexValid(p.dwarf_index,setup->dwarf_info.size()) || !setup->dwarf_info[p.dwarf_index] || !availableSkill(setup,p.skill_id)) return reject();
        auto* dwarf=setup->dwarf_info[p.dwarf_index];int32_t level=dwarf->skilllevel[p.skill_id];
        if(!phase10AdjustSkillLevel(level,dwarf->skill_picks_left,p.delta)) return reject();
        dwarf->skilllevel[p.skill_id]=static_cast<df::skill_rating>(level);return true;
    }
    case CommandType::LifecycleEmbarkAdjustSupply:return adjustSupply(setup,p) || reject();
    case CommandType::LifecycleEmbarkAdjustAnimal: {
        const int cost=animalCost(setup,p.animal_etl_index);std::vector<int32_t> counts;
        if(cost<=0 || !animalCounts(setup,counts) || !indexValid(p.animal_etl_index,counts.size())) return reject();
        auto& count=counts[p.animal_etl_index];if(p.delta==1 && count==INT16_MAX) return reject();
        if(!phase10AdjustBudget(setup->points_remaining,count,0,cost,p.delta)) return reject();
        const auto found=std::find(setup->chosen_pet_index.begin(),setup->chosen_pet_index.end(),p.animal_etl_index);
        if(found==setup->chosen_pet_index.end()) {
            setup->chosen_pet_index.push_back(p.animal_etl_index);setup->chosen_pet_num.push_back(count);
        } else {
            const auto offset=found-setup->chosen_pet_index.begin();
            if(count==0) {setup->chosen_pet_index.erase(found);setup->chosen_pet_num.erase(setup->chosen_pet_num.begin()+offset);}
            else setup->chosen_pet_num[offset]=count;
        }
        setup->availpetrace_num[p.animal_etl_index]=static_cast<int16_t>(count);return true;
    }
    case CommandType::LifecycleEmbarkSetNames:
        setup->fort_name.first_name=dfName(p.text_primary);setup->fort_name.has_name=true;
        setup->group_name.first_name=dfName(p.text_secondary);setup->group_name.has_name=true;setup->update_header=true;return true;
    case CommandType::LifecycleEmbarkApplyProfile:return applyProfile(setup,p.profile_index) || reject();
    case CommandType::LifecycleEmbarkLaunch:
        if(setup->points_remaining<0) return reject();
        if(game) game->main_interface.help.open=false;
        setup->embark_confirmation=false;setup->viewing_objections=0;setup->initial_selection=0;
        setup->preparing_map_timer_quick_start=false;setup->preparing_map_timer=1;return true;
    case CommandType::LifecycleEmbarkBackToSite:leaveScreen(setup);return true;
    default:return reject();
    }
}
} // namespace modern_ui
