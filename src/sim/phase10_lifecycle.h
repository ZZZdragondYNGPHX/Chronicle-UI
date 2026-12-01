#pragma once
#include "modern_ui/contracts.h"
#include <algorithm>
#include <array>
#include <string>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>
namespace DFHack { class color_ostream; }
namespace df { struct viewscreen; }
namespace modern_ui {
inline const char* phase10LifecycleScreenName(LifecycleScreenKind screen) noexcept {
    switch(screen) {
    case LifecycleScreenKind::None: return "none";
    case LifecycleScreenKind::Title: return "title";
    case LifecycleScreenKind::LoadGame: return "load_game";
    case LifecycleScreenKind::SaveGame: return "save_game";
    case LifecycleScreenKind::AdoptRegion: return "adopt_region";
    case LifecycleScreenKind::ChooseGameType: return "choose_game_type";
    case LifecycleScreenKind::ChooseStartSite: return "choose_start_site";
    case LifecycleScreenKind::SetupDwarfGame: return "setup_dwarf_game";
    }
    return "none";
}
inline int64_t phase10PetEmbarkCost(int32_t petvalue,int32_t petvalue_divisor,bool trained_hunter_or_war) noexcept {
    const int64_t raw=int64_t{std::max(0,petvalue)}*(trained_hunter_or_war?2:1);
    int64_t cost=raw/2+1;
    if(petvalue_divisor>1) cost/=petvalue_divisor;
    return std::max<int64_t>(1,cost);
}
inline bool phase10AdjustSkillLevel(int32_t& level,int16_t& picks_left,int32_t delta) noexcept {
    if(delta==1 && picks_left>0 && level>=0 && level<5) {++level;--picks_left;return true;}
    if(delta==-1 && level>0 && level<=5 && picks_left<INT16_MAX) {--level;++picks_left;return true;}
    return false;
}
inline bool phase10AdjustBudget(int32_t& points_remaining,int32_t& count,int32_t min_count,int32_t unit_cost,int32_t delta) noexcept {
    if(unit_cost<=0 || min_count<0 || count<min_count || (delta!=1 && delta!=-1)) return false;
    if(delta==1 && points_remaining>=unit_cost && count<INT32_MAX) {points_remaining-=unit_cost;++count;return true;}
    if(delta==-1 && count>min_count && points_remaining<=INT32_MAX-unit_cost) {points_remaining+=unit_cost;--count;return true;}
    return false;
}
// Coordinates are global embark tiles, not offsets within a region tile.
inline bool phase10PlaceEmbarkBox(int16_t rx,int16_t ry,int32_t world_w,int32_t world_h,int32_t max_dim,
                                  int16_t req_w,int16_t req_h,int16_t& min_x,int16_t& min_y,int16_t& max_x,int16_t& max_y) noexcept {
    if(world_w<=0 || world_h<=0) return false;
    const int32_t limit=std::clamp(max_dim,1,16);
    const int32_t extent_x=static_cast<int32_t>(std::min<int64_t>(int64_t{world_w}*16,int64_t{INT16_MAX}+1));
    const int32_t extent_y=static_cast<int32_t>(std::min<int64_t>(int64_t{world_h}*16,int64_t{INT16_MAX}+1));
    const int32_t w=std::clamp<int32_t>(req_w,1,std::min(limit,extent_x)),h=std::clamp<int32_t>(req_h,1,std::min(limit,extent_y));
    min_x=static_cast<int16_t>(std::clamp<int32_t>(int32_t{rx}*16+(16-w)/2,0,extent_x-w));
    min_y=static_cast<int16_t>(std::clamp<int32_t>(int32_t{ry}*16+(16-h)/2,0,extent_y-h));
    max_x=static_cast<int16_t>(min_x+w-1); max_y=static_cast<int16_t>(min_y+h-1);
    return true;
}
inline bool phase10ClampEmbarkBox(int16_t& min_x,int16_t& min_y,int16_t& max_x,int16_t& max_y,
                                  int16_t req_w,int16_t req_h,int16_t rx,int16_t ry,int32_t world_w,int32_t world_h,int32_t max_dim) noexcept {
    return phase10PlaceEmbarkBox(rx,ry,world_w,world_h,max_dim,req_w,req_h,min_x,min_y,max_x,max_y);
}
inline bool phase10EmbarkBoundsValid(int32_t min_x,int32_t min_y,int32_t max_x,int32_t max_y,
                                     int32_t world_w,int32_t world_h,int32_t max_dim) noexcept {
    return world_w>0 && world_h>0 && min_x>=0 && min_y>=0 && max_x>=min_x && max_y>=min_y &&
        max_x<=INT16_MAX && max_y<=INT16_MAX && max_x<int64_t{world_w}*16 && max_y<int64_t{world_h}*16 &&
        int64_t{max_x}-min_x+1<=std::clamp(max_dim,1,16) && int64_t{max_y}-min_y+1<=std::clamp(max_dim,1,16);
}
inline bool phase10NativeSiteStateNeedsRefresh(const std::array<int32_t,6>& location,
                                              const std::array<int32_t,6>& neighbor_hover,bool all_details_present) noexcept {
    return !all_details_present || location!=neighbor_hover;
}
inline bool phase10SiteOverlaps(int32_t min_x,int32_t min_y,int32_t max_x,int32_t max_y,
                               int32_t site_min_x,int32_t site_min_y,int32_t site_max_x,int32_t site_max_y,
                               int32_t site_type,bool hidden,bool ignored_by_legends) noexcept {
    return !hidden && !ignored_by_legends && site_type>=0 && site_type<=10 && ((0x53bu>>site_type)&1u)!=0 &&
        min_x<=max_x && min_y<=max_y && site_min_x<=site_max_x && site_min_y<=site_max_y &&
        min_x<=site_max_x && max_x>=site_min_x && min_y<=site_max_y && max_y>=site_min_y;
}
inline uint16_t phase10EmbarkWarnFlags(uint16_t flags,int32_t w,int32_t h,int32_t default_w,int32_t default_h) noexcept {
    flags&=~uint16_t{0x30};
    if(int64_t{w}*h>int64_t{default_w}*default_h) flags|=0x10;
    else if(w<=1 || h<=1) flags|=0x20;
    return flags;
}
// Mirrors g_src/init.cpp get_main_interface_dims (MIN_GRID_X = 114).
inline void mainInterfaceDims(int32_t grid_x,int32_t max_pct,int32_t& min_x,int32_t& max_x) noexcept {
    min_x=0; max_x=grid_x-1;
    const int64_t adjusted_width=std::max<int64_t>(114,int64_t{grid_x}*max_pct/100);
    if(grid_x>adjusted_width) {
        const int32_t excess=static_cast<int32_t>(grid_x-adjusted_width);
        min_x=excess-excess/2; max_x-=excess/2;
    }
}
// DF 53.17 setupdwarfgamest::feed has its own inset and centering rules.
inline void phase10SetupMainDims(int32_t grid_x,int32_t max_pct,int32_t& lo,int32_t& hi) noexcept {
    lo=1; hi=grid_x-2;
    const int64_t product=int64_t{grid_x}*max_pct;
    const int64_t target=product>11399?product/100:114;
    const int32_t span=grid_x-3;
    if(span>=target) {
        const int32_t diff=static_cast<int32_t>(span-target),pad=(diff+1)/2;
        lo=(diff+2)-pad; hi-=pad;
    }
}
// Native six-stage panel contraction, followed by independent scrollbar insets.
inline void phase10SupplyPanelRightXs(int32_t grid_x,int32_t grid_y,int32_t max_pct,int32_t left_rows,int32_t right_rows,
                                      int32_t& left_ex,int32_t& right_ex) noexcept {
    int32_t lo,hi; phase10SetupMainDims(grid_x,max_pct,lo,hi);
    const int32_t half=grid_x/2,lw=std::max(40,half-lo-23),rw=std::max(40,hi-half-35);
    const bool wide=grid_x>119;
    const int32_t lsx=lo+(wide?6:3),a=lsx+lw;
    int32_t lex=a-1,msx=a+8,mex=a+42,rsx=a+47,rex=a+rw+(wide?46:49);
    const int32_t total=(lex-lsx)+2*(lo+3)+39+(rex-rsx)+16;
    int32_t ex=total-grid_x;
    while(ex>0 && lex-lsx>59) {
        if(rex-rsx>59) {--rex;--ex;if(!ex) break;}
        --lex;--msx;--mex;--rsx;--rex;--ex;
    }
    while(ex>0 && rex-rsx>59) {--rex;--ex;}
    while(ex>0 && mex-msx>23) {--mex;--rsx;--rex;--ex;}
    while(ex>0 && lex-lsx>39) {
        if(rex-rsx>39) {--rex;--ex;if(!ex) break;}
        --lex;--msx;--mex;--rsx;--rex;--ex;
    }
    while(ex>0 && rex-rsx>39) {--rex;--ex;}
    if(ex>0) {
        if(ex<=5) {--lex;rex-=4;if(ex<5) rex-=ex-5;}
        else {lex-=2;rex-=8;if(ex<10) rex-=ex-10;}
    }
    if(left_rows>grid_y-17) lex-=2;
    if(right_rows>(grid_y-17)/3-1) rex-=2;
    left_ex=lex; right_ex=rex;
}
inline bool phase10EmbarkTileLandable(int32_t elevation,bool is_peak,bool is_lake,bool land_biome=true) noexcept {
    return elevation>=100 && elevation<150 && !is_peak && !is_lake && land_biome;
}
inline std::pair<int32_t,int32_t> phase10ApplyBiomeOffset(int32_t rx,int32_t ry,int32_t offset,int32_t world_w,int32_t world_h) noexcept {
    offset&=0xf; // The upper bits mark an occupied embark tile.
    if(offset>=1 && offset<=9) {
        rx+=(offset-1)%3-1;
        ry+=1-(offset-1)/3; // 1 is southwest, 9 is northeast.
    }
    return {std::clamp(rx,0,std::max(0,world_w-1)),std::clamp(ry,0,std::max(0,world_h-1))};
}
inline bool phase10LayerHasAquifer(int32_t elevation,int32_t top_z,int32_t bottom_z,bool aquifer) noexcept {
    return aquifer && top_z>=bottom_z && bottom_z<=elevation-3;
}
struct Phase10GeoLayerValues {
    int32_t top_height=0,bottom_height=0;
    bool soil=false,aquifer=false;
};
inline bool phase10LayersHaveAquifer(const std::array<Phase10GeoLayerValues,16>& layers,size_t count,
                                     int32_t elevation,int32_t max_soil_depth,int32_t min_z=0) noexcept {
    count=std::min(count,layers.size());
    int32_t soil_size=0;
    for(size_t l=0;l<count;++l) if(layers[l].soil) soil_size+=layers[l].top_height-layers[l].bottom_height+1;
    int32_t soil_erosion=soil_size-std::min(soil_size,max_soil_depth);
    int32_t cur_shift=elevation+soil_erosion-1;
    std::array<int32_t,16> layer_shift{};
    for(size_t l=0;l<count;++l) {
        layer_shift[l]=cur_shift;
        if(layers[l].soil) {
            // Native partial erosion transfers removed levels to the next layer.
            const int32_t size=layers[l].top_height-layers[l].bottom_height-1;
            if(size>soil_erosion) cur_shift-=soil_erosion;
            soil_erosion-=std::min(soil_erosion,size);
        }
    }
    int32_t last_bottom=elevation;
    for(size_t l=0;l<count;++l) {
        const int32_t top_z=last_bottom-1;
        const int32_t bottom_z=l==15?min_z:std::max(layers[l].bottom_height+layer_shift[l],min_z);
        if(top_z>=bottom_z) last_bottom=bottom_z;
        if(phase10LayerHasAquifer(elevation,top_z,bottom_z,layers[l].aquifer)) return true;
    }
    return false;
}
inline uint16_t phase10TileWarnFlags(int32_t salinity,int32_t savagery,int32_t evilness,bool aquifer,bool heavy_aquifer) noexcept {
    return static_cast<uint16_t>((salinity>65?0x008:0)|(savagery>65?0x080:0)|(evilness>65?0x100:0)|
        (aquifer?(heavy_aquifer?0x004:0x002):0));
}
inline uint16_t phase10SiteWarnFlags(uint16_t flags,bool warning_always,bool has_civ,bool has_living_member,bool undead) noexcept {
    flags&=~uint16_t{0x241};
    if(warning_always) flags|=0x001;
    if(has_civ && !has_living_member) flags|=0x040;
    if(undead) flags|=0x200;
    if(flags&0x010) flags&=~uint16_t{0x020};
    return flags;
}
inline int32_t phase10TitleTopRowY(int32_t grid_y) noexcept {return grid_y<60?25:grid_y/2+3;}
inline int32_t phase10TitleMainChoiceY(int32_t grid_y,size_t choice_count,size_t index) noexcept {
    int32_t base=grid_y<=60?25:(grid_y-60)/2+32;
    if(choice_count==7) --base; else if(choice_count>=8) base-=2;
    return base+static_cast<int32_t>(index)*3+1;
}
inline int32_t phase10GameTypeRowY(int32_t grid_y,size_t index) noexcept {return grid_y/3+static_cast<int32_t>(index)*3+1;}
struct Phase10WorldSignature {
    std::string world_name;
    std::array<int32_t,7> world_name_words{};
    size_t sites_count=0;
    int32_t first_site_id=-1,last_site_id=-1;
    std::array<int32_t,5> elevations{}; // Four corners and center.
    bool operator==(const Phase10WorldSignature&) const = default;
};
struct Phase10Cache {
    const void* world_data=nullptr;
    int32_t world_width=0,world_height=0;
    Phase10WorldSignature signature;
    uint64_t generation=0;
    std::vector<uint32_t> world_map_rgba;
    std::vector<WorldSiteMarkerEntry> sites;
};
inline void clearPhase10Cache(Phase10Cache& cache) noexcept {
    cache.world_data=nullptr; cache.world_width=0; cache.world_height=0;
    cache.signature={}; cache.world_map_rgba.clear(); cache.sites.clear();
}
inline bool phase10UpdateCacheSignature(Phase10Cache& cache,const void* data,int32_t width,int32_t height,
                                       const Phase10WorldSignature& signature) {
    if(cache.world_data==data && cache.world_width==width && cache.world_height==height && cache.signature==signature) return false;
    clearPhase10Cache(cache);
    cache.world_data=data; cache.world_width=width; cache.world_height=height; cache.signature=signature;
    return true;
}
LifecycleScreenKind detectPhase10Lifecycle(df::viewscreen* screen);
void collectPhase10Lifecycle(Phase10Cache& cache,FortressSnapshot& snapshot,df::viewscreen* screen,LifecycleScreenKind kind);
bool executePhase10Command(const UiCommand& command,DFHack::color_ostream& out);
}
