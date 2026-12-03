#include "config/config_store.h"
#include "bridge/viewport_projector.h"
#include "sim/command_executor.h"
#include "sim/phase7_construction.h"
#include "sim/phase8_zones_inspector_stocks.h"
#include "sim/phase9_civic_trade_ledgers.h"
#include "sim/phase10_lifecycle.h"
#include "shim/dfhooks_chronicle_ui.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#if defined(_WIN32)
#include <random>
#else
#include <unistd.h>
#endif

namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
bool consume(const SDL_Event*) { return true; }
int loop_calls=0;
void tick() { ++loop_calls; }
struct TempDirectory {
    std::filesystem::path path;
    TempDirectory() {
#if defined(_WIN32)
        std::random_device random;
        for(int attempt=0;attempt<128;++attempt) {
            path=std::filesystem::temp_directory_path()/("chronicle-ui-values-"+std::to_string(random()));
            if(std::filesystem::create_directory(path)) return;
        }
        throw std::runtime_error("Cannot create test directory");
#else
        char pattern[]="/tmp/chronicle-ui-values-XXXXXX"; auto p=mkdtemp(pattern); if(!p) throw std::runtime_error("mkdtemp failed"); path=p;
#endif
    }
    ~TempDirectory() { std::error_code ignored; std::filesystem::remove_all(path,ignored); }
};
}
int main() {
    using namespace modern_ui;
    try {
        {
            const char* names[]={"none","title","load_game","save_game","adopt_region","choose_game_type","choose_start_site","setup_dwarf_game"};
            for(int i=0;i<8;++i) require(std::string_view(phase10LifecycleScreenName(static_cast<LifecycleScreenKind>(i)))==names[i],"Phase 10 screen keys");
            require(std::string_view(phase10LifecycleScreenName(static_cast<LifecycleScreenKind>(255)))=="none","unknown screen remains inactive");
            require(phase10PetEmbarkCost(50,1,false)==26 && phase10PetEmbarkCost(50,1,true)==51,"pet cost includes native half-value plus one");
            require(phase10PetEmbarkCost(51,2,false)==13 && phase10PetEmbarkCost(51,2,true)==26,"pet training precedes division and truncation");
            require(phase10PetEmbarkCost(-50,1,false)==1 && phase10PetEmbarkCost(0,100,true)==1 && phase10PetEmbarkCost(10,0,false)==6 && phase10PetEmbarkCost(10,-2,true)==11,"nonpositive pet inputs and divisors");
            require(phase10PetEmbarkCost(INT32_MAX,1,true)==int64_t{INT32_MAX}+1,"pet arithmetic cannot overflow before division");
            int32_t level=0;int16_t picks=5;
            require(!phase10AdjustSkillLevel(level,picks,-1) && level==0 && picks==5,"skill lower bound preserves both values");
            for(int i=0;i<5;++i) require(phase10AdjustSkillLevel(level,picks,1),"skill points can be spent to proficient");
            require(level==5 && picks==0 && !phase10AdjustSkillLevel(level,picks,1),"skill upper bound and exhaustion");
            require(!phase10AdjustSkillLevel(level,picks,0) && !phase10AdjustSkillLevel(level,picks,2),"skill delta must be one step");
            for(int i=0;i<5;++i) require(phase10AdjustSkillLevel(level,picks,-1),"skill points refund symmetrically");
            require(level==0 && picks==5,"all skill picks refunded");
            picks=0; require(!phase10AdjustSkillLevel(level,picks,1),"zero remaining picks prevents increase");
            level=-1;picks=1;require(!phase10AdjustSkillLevel(level,picks,1),"negative skill rating rejected");
            level=6;require(!phase10AdjustSkillLevel(level,picks,-1),"invalid high rating rejected");
            level=1;picks=INT16_MAX;require(!phase10AdjustSkillLevel(level,picks,-1),"skill pick refund cannot overflow");
            int32_t points=5,count=0;
            require(!phase10AdjustBudget(points,count,0,6,1) && points==5 && count==0,"insufficient budget changes neither value");
            require(phase10AdjustBudget(points,count,0,5,1) && points==0 && count==1,"exact budget is spendable");
            require(phase10AdjustBudget(points,count,0,5,-1) && points==5 && count==0,"animal count can return to zero");
            require(!phase10AdjustBudget(points,count,0,5,-1),"animal zero lower bound");
            count=1;require(!phase10AdjustBudget(points,count,1,5,-1),"supplies retain at least one item");
            require(!phase10AdjustBudget(points,count,0,0,1) && !phase10AdjustBudget(points,count,0,-1,1) && !phase10AdjustBudget(points,count,-1,1,1) && !phase10AdjustBudget(points,count,2,1,1) && !phase10AdjustBudget(points,count,0,1,2),"invalid budget inputs rejected");
            points=INT32_MAX;count=1;require(!phase10AdjustBudget(points,count,0,1,-1) && points==INT32_MAX && count==1,"refund overflow prevented");
            points=INT32_MAX-1;require(phase10AdjustBudget(points,count,0,1,-1) && points==INT32_MAX && count==0,"refund up to maximum accepted");
            count=INT32_MAX;require(!phase10AdjustBudget(points,count,0,1,1) && points==INT32_MAX,"count increment overflow prevented");
            count=1;points=5;
            require(phase10AdjustBudget(points,count,0,5,-1) && count==0 && points==10,"catalog supplies can return to zero and refund their cost");
            require(!phase10AdjustBudget(points,count,0,5,-1),"catalog supplies cannot fall below zero");
            int16_t min_x=15,min_y=14,max_x=15,max_y=15;
            require(phase10PlaceEmbarkBox(20,30,65,65,6,4,6,min_x,min_y,max_x,max_y),"valid world accepts a global box");
            require(min_x==326 && min_y==485 && max_x==329 && max_y==490,"embark box centers in target region using global coordinates");
            require(phase10ClampEmbarkBox(min_x,min_y,max_x,max_y,99,0,64,64,65,65,6) && min_x==1029 && max_x==1034 && min_y==1031 && max_y==1031,"last region respects configured maximum and minimum dimensions");
            require(phase10PlaceEmbarkBox(-1,99,1,1,99,99,99,min_x,min_y,max_x,max_y) && min_x==0 && min_y==0 && max_x==15 && max_y==15,"out of range region and max dimension clamp to world bounds");
            require(phase10PlaceEmbarkBox(INT16_MAX,INT16_MAX,INT32_MAX,INT32_MAX,16,16,16,min_x,min_y,max_x,max_y) && min_x==INT16_MAX-15 && max_x==INT16_MAX && max_y==INT16_MAX,"global coordinate arithmetic cannot overflow int16");
            const int16_t previous_x=min_x;
            require(!phase10PlaceEmbarkBox(0,0,0,65,6,4,4,min_x,min_y,max_x,max_y) && min_x==previous_x,"invalid world preserves the current box");
            for(int w=1;w<=16;++w) for(int h=1;h<=16;++h) {
                require(phase10PlaceEmbarkBox(3,4,65,65,16,w,h,min_x,min_y,max_x,max_y),"every supported box can be placed");
                require(min_x>=48 && min_y>=64 && max_x<64 && max_y<80 && max_x-min_x+1==w && max_y-min_y+1==h,"every supported embark dimension fits its global region");
            }
            require(phase10PlaceEmbarkBox(0,0,1,1,-5,16,16,min_x,min_y,max_x,max_y) && min_x==7 && min_y==7 && max_x==7 && max_y==7,"nonpositive maximum clamps to one");
            require(phase10EmbarkBoundsValid(326,485,329,490,65,65,6) && phase10EmbarkBoundsValid(14,14,17,17,2,2,6),"global bounds permit rectangles crossing region edges");
            require(!phase10EmbarkBoundsValid(-1,0,2,2,65,65,6) && !phase10EmbarkBoundsValid(0,0,16,3,1,1,16) && !phase10EmbarkBoundsValid(3,0,2,2,65,65,6) && !phase10EmbarkBoundsValid(0,0,6,3,65,65,6),"invalid bounds and oversized rectangles cannot embark");
            const std::array<int32_t,6> site_location{{0,0,14,14,17,17}};
            require(!phase10NativeSiteStateNeedsRefresh(site_location,site_location,true),"idle site with complete cross-region details needs no native render");
            require(phase10NativeSiteStateNeedsRefresh(site_location,site_location,false),"missing details force refresh even when native neighbor key still matches");
            for(size_t field=0;field<site_location.size();++field) {
                auto stale=site_location; ++stale[field];
                require(phase10NativeSiteStateNeedsRefresh(site_location,stale,true),"moving region or resizing any embark edge invalidates native site state");
            }
            for(int type=-1;type<=32;++type) {
                const bool expected=type==0 || type==1 || type==3 || type==4 || type==5 || type==8 || type==10;
                require(phase10SiteOverlaps(320,480,325,485,325,485,340,500,type,false,false)==expected,"overlap uses native site type mask and inclusive edges");
            }
            require(!phase10SiteOverlaps(320,480,325,485,326,480,330,490,0,false,false) && !phase10SiteOverlaps(320,480,325,485,320,486,330,490,0,false,false),"disjoint x or y ranges do not overlap");
            require(phase10SiteOverlaps(320,480,325,485,321,481,322,482,0,false,false) && phase10SiteOverlaps(320,480,325,485,300,460,340,500,0,false,false),"contained AABBs overlap in either direction");
            require(!phase10SiteOverlaps(0,0,3,3,0,0,3,3,0,true,false) && !phase10SiteOverlaps(0,0,3,3,0,0,3,3,0,false,true),"hidden and legends-ignored sites never block embark");
            require(!phase10SiteOverlaps(3,0,2,3,0,0,3,3,0,false,false),"inverted boxes cannot overlap");
            require(phase10EmbarkWarnFlags(0x3cf,6,6,4,4)==0x3df,"large warning preserves environmental flags");
            require(phase10EmbarkWarnFlags(0x3ff,1,4,4,4)==0x3ef,"small warning replaces stale large bit");
            require(phase10EmbarkWarnFlags(0x30,4,4,4,4)==0 && phase10EmbarkWarnFlags(0,1,16,2,2)==0x10,"default area clears size flags and large takes precedence over small");
            int32_t interface_min=0,interface_max=0;
            mainInterfaceDims(170,100,interface_min,interface_max); require(interface_min==0 && interface_max==169,"full interface width");
            mainInterfaceDims(170,80,interface_min,interface_max); require(interface_min==17 && interface_max==152,"interface percentage centers native width");
            mainInterfaceDims(171,50,interface_min,interface_max); require(interface_min==29 && interface_max==142,"native minimum width and odd excess rounding");
            mainInterfaceDims(80,50,interface_min,interface_max); require(interface_min==0 && interface_max==79,"small grids are never expanded");
            mainInterfaceDims(200,0,interface_min,interface_max); require(interface_min==43 && interface_max==156,"zero percentage retains native minimum");
            mainInterfaceDims(200,150,interface_min,interface_max); require(interface_min==0 && interface_max==199,"oversized percentage keeps grid dimensions");
            phase10SetupMainDims(120,100,interface_min,interface_max);
            require(interface_min==1 && interface_max==118,"setup uses inset borders even at full width");
            phase10SetupMainDims(171,50,interface_min,interface_max);
            require(interface_min==29 && interface_max==142,"setup minimum width uses native padding");
            phase10SetupMainDims(170,80,interface_min,interface_max);
            require(interface_min==17 && interface_max==152,"setup percentage uses its own span");
            int32_t left_ex=0,right_ex=0;
            phase10SupplyPanelRightXs(120,66,100,0,5,left_ex,right_ex);
            require(left_ex==44 && right_ex==114,"120x66 panels contract to native narrow-grid edges");
            phase10SupplyPanelRightXs(160,66,100,49,15,left_ex,right_ex);
            require(left_ex==62 && right_ex==152,"160x66 panel edges without scrollbars at row limits");
            phase10SupplyPanelRightXs(160,66,100,50,16,left_ex,right_ex);
            require(left_ex==60 && right_ex==150,"160x66 panel edges with both scrollbars");
            phase10SupplyPanelRightXs(240,90,100,73,23,left_ex,right_ex);
            require(left_ex==102 && right_ex==232,"240x90 panel edges without scrollbars at row limits");
            phase10SupplyPanelRightXs(240,90,100,74,24,left_ex,right_ex);
            require(left_ex==100 && right_ex==230,"240x90 panel edges with both scrollbars");
            phase10SupplyPanelRightXs(160,66,100,50,15,left_ex,right_ex);
            require(left_ex==60 && right_ex==152,"left scrollbar does not shift catalog edge");
            phase10SupplyPanelRightXs(160,66,100,49,16,left_ex,right_ex);
            require(left_ex==62 && right_ex==150,"catalog scrollbar does not shift left edge");
            require(phase10EmbarkTileLandable(100,false,false) && phase10EmbarkTileLandable(149,false,false),"land elevation range includes both boundaries");
            require(!phase10EmbarkTileLandable(150,false,false) && !phase10EmbarkTileLandable(200,false,false) &&
                !phase10EmbarkTileLandable(120,true,false) && !phase10EmbarkTileLandable(99,false,false) &&
                !phase10EmbarkTileLandable(120,false,true) && !phase10EmbarkTileLandable(120,false,false,false),
                "mountains peaks oceans lakes and nonland biomes cannot be sole landing terrain");
            const std::array<bool,3> mountain_tiles{{phase10EmbarkTileLandable(150,false,false),
                phase10EmbarkTileLandable(170,false,false),phase10EmbarkTileLandable(140,true,false)}};
            require(std::none_of(mountain_tiles.begin(),mountain_tiles.end(),[](bool landable) {return landable;}),"pure mountain selection has no landing tile");
            require(phase10TileWarnFlags(65,65,65,false,true)==0,"environment thresholds are strictly greater than 65 and heavy requires aquifer");
            const std::array<std::pair<int32_t,int32_t>,9> biome_offsets{{{4,6},{5,6},{6,6},{4,5},{5,5},{6,5},{4,4},{5,4},{6,4}}};
            for(int offset=1;offset<=9;++offset) {
                require(phase10ApplyBiomeOffset(5,5,offset,10,10)==biome_offsets[offset-1],"all nine native biome offsets resolve southwest to northeast");
                const auto [dx,dy]=biome_offsets[offset-1];
                require(phase10ApplyBiomeOffset(0,0,offset,10,10)==std::pair{std::max(0,dx-5),std::max(0,dy-5)},"biome offsets clamp at north and west map borders");
                require(phase10ApplyBiomeOffset(9,9,offset,10,10)==std::pair{std::min(9,dx+4),std::min(9,dy+4)},"biome offsets clamp at south and east map borders");
            }
            require(phase10ApplyBiomeOffset(5,5,0x31,10,10)==biome_offsets[0],"biome lookup masks native fort marker bits");
            require(phase10ApplyBiomeOffset(0,0,9,1,1)==std::pair{0,0},"single region world clamps both biome coordinates");
            require(phase10TileWarnFlags(0,0,0,true,true)==0x004,"one heavy aquifer tile excludes the light flag");
            require(phase10TileWarnFlags(0,0,0,true,false)==0x002,"one light aquifer tile excludes the heavy flag");
            require((phase10TileWarnFlags(0,0,0,true,true)|phase10TileWarnFlags(0,0,0,true,false))==0x006,"different heavy and light aquifer tiles combine flags");
            require(phase10LayerHasAquifer(120,119,117,true),"aquifer bottom exactly three levels below surface is effective");
            require(!phase10LayerHasAquifer(120,119,118,true),"aquifer only two levels below surface is ineffective");
            require(!phase10LayerHasAquifer(120,116,117,true) && !phase10LayerHasAquifer(120,119,117,false),"eroded and nonaquifer layers cannot warn");
            std::array<Phase10GeoLayerValues,16> geo_layers{};
            geo_layers[0]={0,-1,false,true};
            require(!phase10LayersHaveAquifer(geo_layers,1,120,6),"shallow aquifer layer does not reach the depth threshold");
            geo_layers[0].bottom_height=-2;
            require(phase10LayersHaveAquifer(geo_layers,1,120,6),"layer shifts preserve the exact aquifer depth boundary");
            require(!phase10LayersHaveAquifer(geo_layers,1,120,6,118),"magma core floor can truncate the aquifer above the threshold");
            geo_layers[0]={0,-4,true,true};
            geo_layers[1]={-5,-7,false,false};
            require(!phase10LayersHaveAquifer(geo_layers,2,120,0),"mountain soil erosion removes the aquifer layer");
            geo_layers[1].aquifer=true;
            require(phase10LayersHaveAquifer(geo_layers,2,120,0),"effective underlying rock aquifer survives soil erosion");
            require(phase10SiteWarnFlags(0x030,true,true,false,true)==0x251,"site warnings include generic dead civilization and undead while large clears small");
            require(phase10SiteWarnFlags(0,true,true,true,false)==0x001,"living nemesis member suppresses dead civilization warning");
            require(phase10SiteWarnFlags(0,false,true,false,false)==0x040,"civilization without living nemesis members warns even for an empty list");
            require(phase10SiteWarnFlags(0x241,false,false,false,false)==0,"null civilization does not warn and stale site warnings clear");
            uint16_t selection_warn=phase10EmbarkWarnFlags(0,4,4,4,4);
            selection_warn|=phase10TileWarnFlags(66,66,66,true,true);
            require(selection_warn==0x18c,"new hostile salty savage region includes only the heavy aquifer warning");
            selection_warn=phase10EmbarkWarnFlags(0,4,4,4,4);
            selection_warn|=phase10TileWarnFlags(0,0,0,false,false);
            require(selection_warn==0,"moving back to normal land clears every stale environmental warning");
            selection_warn=phase10EmbarkWarnFlags(0,6,6,4,4);
            selection_warn|=phase10TileWarnFlags(0,66,0,false,false);
            selection_warn|=phase10TileWarnFlags(66,0,66,true,false);
            require(selection_warn==0x19a,"warnings combine every covered region with current size");
            Phase10Cache map_cache; Phase10WorldSignature signature; int world_token=0;
            signature.world_name="A"; signature.world_name_words[0]=12; signature.sites_count=2;
            signature.first_site_id=3; signature.last_site_id=7; signature.elevations={100,110,120,130,140};
            require(phase10UpdateCacheSignature(map_cache,&world_token,65,65,signature),"first world initializes cache identity");
            map_cache.world_map_rgba={123}; map_cache.sites.push_back({}); map_cache.generation=9;
            require(!phase10UpdateCacheSignature(map_cache,&world_token,65,65,signature) && map_cache.world_map_rgba.size()==1,"unchanged signature reuses the map");
            auto changed=signature; changed.world_name="B";
            require(phase10UpdateCacheSignature(map_cache,&world_token,65,65,changed) && map_cache.world_map_rgba.empty() && map_cache.sites.empty(),"same pointer and dimensions with different world name invalidate map and sites");
            for(int field=0;field<10;++field) {
                changed=map_cache.signature;
                if(field==0) ++changed.world_name_words[0];
                else if(field==1) ++changed.sites_count;
                else if(field==2) ++changed.first_site_id;
                else if(field==3) ++changed.last_site_id;
                else if(field<9) ++changed.elevations[field-4];
                else changed.world_name.clear();
                map_cache.world_map_rgba={123}; map_cache.sites.push_back({});
                require(phase10UpdateCacheSignature(map_cache,&world_token,65,65,changed) && map_cache.world_map_rgba.empty() && map_cache.sites.empty(),"each content signature field invalidates cached values");
            }
            map_cache.world_map_rgba={123}; map_cache.sites.push_back({}); clearPhase10Cache(map_cache);
            require(!map_cache.world_data && map_cache.world_width==0 && map_cache.world_height==0 && map_cache.signature==Phase10WorldSignature{} && map_cache.world_map_rgba.empty() && map_cache.sites.empty() && map_cache.generation==9,"unload clears identity and data while preserving snapshot generations");
            require(phase10UpdateCacheSignature(map_cache,&world_token,65,65,changed),"explicit invalidation rebuilds even when address dimensions and content are reused");
            require(phase10TitleMainChoiceY(50,6,0)==25 && phase10TitleMainChoiceY(59,6,0)==25 && phase10TitleMainChoiceY(60,6,0)==33,"title choices and lists follow native sixty-row boundary");
            require(phase10TitleMainChoiceY(66,6,0)==36 && phase10TitleMainChoiceY(66,7,0)==35 && phase10TitleMainChoiceY(66,8,0)==34,"single-save title list stays below sort header when Start is absent");
            require(phase10TitleMainChoiceY(60,7,0)==32 && phase10TitleMainChoiceY(60,8,0)==31 && phase10TitleMainChoiceY(80,8,2)==47,"main menu centering and choice spacing");
            require(phase10TitleMainChoiceY(61,6,0)==33 && phase10GameTypeRowY(60,0)==21 && phase10GameTypeRowY(80,2)==33,"game type grid row calculation");
            const CommandType commands[]={CommandType::LifecycleTitleLoadSave,CommandType::LifecycleTitleStartWorld,CommandType::LifecycleTitleOpenNative,CommandType::LifecycleTitleQuit,CommandType::LifecycleChooseGameType,CommandType::LifecycleSiteSetLocation,CommandType::LifecycleSiteSelectCiv,CommandType::LifecycleSiteConfirmEmbark,CommandType::LifecycleSiteBackToTitle,CommandType::LifecycleEmbarkEnterCustom,CommandType::LifecycleEmbarkQuickStart,CommandType::LifecycleEmbarkSetDwarfName,CommandType::LifecycleEmbarkAdjustSkill,CommandType::LifecycleEmbarkAdjustSupply,CommandType::LifecycleEmbarkAdjustAnimal,CommandType::LifecycleEmbarkSetNames,CommandType::LifecycleEmbarkApplyProfile,CommandType::LifecycleEmbarkLaunch,CommandType::LifecycleEmbarkBackToSite,CommandType::LifecycleToggleLegacyPassthrough};
            for(int i=0;i<20;++i) require(int(commands[i])==80+i,"all Phase 10 command numbers are stable");
            const FortressSnapshot snapshot;const Phase10LifecycleSnapshot lifecycle;const Phase10CommandPayload payload;const Phase10Cache cache;
            require(!snapshot.lifecycle && snapshot.takeover_scope==TakeoverScope::None && lifecycle.screen==LifecycleScreenKind::None && lifecycle.generation==0,"lifecycle snapshots begin absent and inactive");
            require(payload.world_index==-1 && payload.region_index==-1 && payload.title_choice_id==-1 && payload.game_type_index==-1 && payload.save_folder.empty(),"title commands require explicit targets");
            require(payload.region_x==-1 && payload.region_y==-1 && payload.embark_w==0 && payload.embark_h==0 && payload.civ_index==-1,"site command defaults are unset");
            require(payload.dwarf_index==-1 && payload.skill_id==-1 && payload.category_id==-1 && payload.item_index==-1 && payload.animal_etl_index==-1 && payload.profile_index==-1 && payload.delta==0 && payload.text_primary.empty() && payload.text_secondary.empty(),"embark defaults cannot select or adjust a target");
            require(lifecycle.embark_setup.initial_selection && !lifecycle.embark_setup.preparing_embark && lifecycle.embark_setup.points_remaining==0 && lifecycle.embark_setup.dwarves.empty() && lifecycle.embark_setup.supplies.empty() && lifecycle.embark_setup.animals.empty(),"empty embark setup is safe");
            require(!lifecycle.site_select.embark_location_valid && lifecycle.site_select.world_map_rgba.empty() && !lifecycle.site_select.setting_up_embark && !lifecycle.title.can_continue && !lifecycle.title.can_start_world,"empty lifecycle cannot launch a game");
            require(!cache.world_data && cache.world_width==0 && cache.world_height==0 && cache.world_map_rgba.empty() && cache.sites.empty(),"world map cache starts without engine references");
        }
        // Phase 9 values must remain safe without any loaded DF objects.
        const Phase9CommandPayload phase9_command;
        require(phase9_command.entity_id==-1 && phase9_command.assignment_id==-1 && phase9_command.unit_id==-1 && phase9_command.precision_level==4,"Phase 9 noble command defaults");
        require(phase9_command.caravan_entity_id==-1 && phase9_command.mark_for_trade && phase9_command.trade_action==CaravanTradeAction::Trade && phase9_command.merchant_item_ids.empty() && phase9_command.fortress_item_ids.empty(),"Phase 9 trade command defaults require explicit caravan identity");
        require(phase9_command.approve_petition && phase9_command.queue_interrogation && phase9_command.pedestal_building_id==-1 && phase9_command.mission_kind==SquadMissionKind::Raid,"Phase 9 civic command defaults");
        require(int(CommandType::AppointNoblePosition)==67 && int(CommandType::AssignArtifactPedestal)==79,"Phase 9 stable command identifiers");
        {
            Phase9CaravanVisitTracker visits;
            Phase9CaravanProbe caravan{0x1000,7,0x2000,0x3000,1000};
            visits.sync({caravan});
            const auto token_a=visits.tokenFor(caravan.ptr);
            require(token_a==1 && visits.tokenFor(0x9999)==0,"visit tokens start at one and unknown caravans have no token");
            caravan.time_remaining=900;visits.sync({caravan});
            require(visits.tokenFor(caravan.ptr)==token_a,"decreasing caravan timer preserves visit token");
            visits.sync({});
            require(visits.tokenFor(caravan.ptr)==0,"departed caravan token expires immediately");
            visits.sync({caravan});
            const auto token_b=visits.tokenFor(caravan.ptr);
            require(token_b>token_a,"same civilization and reused pointer receive a new token after departure");
            caravan.time_remaining=1000;visits.sync({caravan});
            const auto token_c=visits.tokenFor(caravan.ptr);
            require(token_c>token_b,"timer reset detects address reuse between syncs");
            caravan.time_remaining=999;visits.sync({caravan});
            require(visits.tokenFor(caravan.ptr)==token_c,"new visit keeps token as timer decreases");
            ++caravan.entity_id;visits.sync({caravan});
            const auto token_d=visits.tokenFor(caravan.ptr);
            require(token_d>token_c,"civilization change invalidates the visit");
            caravan.sell_prices=0;visits.sync({caravan});
            const auto token_e=visits.tokenFor(caravan.ptr);
            require(token_e>token_d,"sell price pointer change invalidates the visit");
            caravan.buy_prices=0x4000;visits.sync({caravan});
            require(visits.tokenFor(caravan.ptr)>token_e,"buy price pointer change invalidates the visit");
        }
        const Phase9Cache phase9_cache;
        require(!phase9_cache.nobles && !phase9_cache.trade && !phase9_cache.diplomacy && !phase9_cache.missions && !phase9_cache.justice && !phase9_cache.logs && phase9_cache.selected_trade_depot_id==-1,"Phase 9 cache begins empty");
        FrontendDemandState phase9_demand;
        require(!phase9Demanded(phase9_demand) && phase9_demand.selected_trade_depot_id==-1,"Phase 9 demand defaults closed");
        for(uint32_t flag:{kDemandPhase9Nobles,kDemandPhase9Trade,kDemandPhase9Diplomacy,kDemandPhase9Missions,kDemandPhase9Justice,kDemandPhase9LogsArtifacts}) {
            phase9_demand.flags=flag;require(phase9Demanded(phase9_demand),"each Phase 9 panel independently enables collection");
        }
        phase9_demand.flags=kDemandPhase8StocksKitchen;
        require(!phase9Demanded(phase9_demand) && (kPhase9DemandMask & kPhase8DemandMask)==0,"Phase 9 demand excludes other panel scans");
        for(int v:{0,1,2,3,4}) require(phase9PrecisionValid(v),"all bookkeeper precision levels accepted");
        for(int v:{INT32_MIN,-1,5,INT32_MAX}) require(!phase9PrecisionValid(v),"invalid precision rejected before enum narrowing");
        require(!phase9IndexValid(-1,4) && !phase9IndexValid(0,0) && phase9IndexValid(3,4) && !phase9IndexValid(4,4),"diplomacy and caravan indexes checked before access");
        for(int32_t counter:{INT32_MIN,-1,0}) require(phase9PrisonDays(counter)==0,"nonpositive prison counters have no remaining days");
        require(phase9PrisonDays(1)==1 && phase9PrisonDays(119)==1 && phase9PrisonDays(120)==1 && phase9PrisonDays(121)==2,"prison days round up at 120 counter units per day");
        require(phase9PrisonDays(120*30)==30 && phase9PrisonDays(120*120)==120,"default prison terms use counter units rather than game ticks");
        require(phase9PrisonDays(INT32_MAX)==17895698,"maximum prison counter rounds up without integer overflow");
        for(int64_t value:{0LL,10LL,1000000LL}) {auto a=phase9Appraise(value,-1);require(a.value==0 && a.display=="???" && !a.exact,"unlearned appraisal redacts all values");}
        require(phase9Appraise(1,0).display=="~10" && !phase9Appraise(1,0).exact,"dabbling skill is present but approximate");
        require(phase9Appraise(9,1).exact && phase9Appraise(9,1).value==9 && !phase9Appraise(10,1).exact,"threshold comparison is strict");
        require(phase9Appraise(50,0).display=="~50" && phase9Appraise(51,0).display=="~100" && phase9Appraise(150,0).display=="~200" && phase9Appraise(151,0).display=="~1000","estimate rounding tier boundaries");
        require(phase9Appraise(1500,0).display=="~2000" && phase9Appraise(1501,0).display=="2000?" && phase9Appraise(1501,0).value==2000,"large guesses expose only estimated values");
        require(phase9Appraise(INT32_MAX,15).exact && phase9Appraise(INT32_MAX,15).value==INT32_MAX,"legendary appraisal is exact");
        require(phase9UnitFallbackMassMg(-1)==0 && phase9UnitFallbackMassMg(INT32_MIN)==0 && phase9UnitFallbackMassMg(0)==0,"unit fallback mass clamps nonpositive sizes");
        require(phase9UnitFallbackMassMg(6000)==60000000,"dwarf size 6000 gives 60 kg fallback mass");
        require(phase9UnitFallbackMassMg(INT32_MAX)==int64_t{INT32_MAX}*10000,"unit fallback mass uses 64-bit multiplication");
        require(phase9MassMg(2,500000)==2500000 && phase9MassKg(2500000)==2,"DF mass kilograms and milligrams use consistent units");
        require(phase9MassMg(-1,0)==0 && phase9MassKg(-1)==0 && phase9MassMg(INT32_MAX,INT32_MAX)>INT32_MAX,"mass handles invalid and large values without overflow");
        require(phase9CapacityAllows(2500000,500000,1000000,3000000),"trade at exact capacity accepted");
        require(!phase9CapacityAllows(2500000,500000,1000001,3000000),"trade one milligram over capacity rejected");
        require(!phase9CapacityAllows(10,11,0,100) && !phase9CapacityAllows(-1,0,0,100) && !phase9CapacityAllows(10,0,-1,100),"invalid transfer mass rejected");
        require(!phase9RefreshDue(true,4,4,true,131,100) && phase9RefreshDue(true,4,4,true,132,100),"open panels refresh every 32 frames");
        require(phase9RefreshDue(false,4,4,true,100,100) && phase9RefreshDue(true,3,4,true,100,100) && phase9RefreshDue(true,4,4,false,100,100),"first open dirty and reopened panels refresh immediately");
        require(phase9LogCategory("UNIT_COMBAT_REPORT")=="Combat" && phase9LogCategory("ARTIFACT_CREATED")=="MoodArtifact" && phase9LogCategory("CARAVAN_ARRIVAL")=="TradeDiplomacy" && phase9LogCategory("DIG_CANCEL_WARM")=="General","report category boundaries");
        for(const auto* key:{"CITIZEN_DEATH","PET_DEATH","CITIZEN_MISSING","PET_MISSING"})
            require(phase9LogCategory(key)=="DeathMissing","death and missing reports are not routine notices");
        const NoblePositionEntry noble_slot;
        const CaravanSummaryEntry caravan;
        const BarterGoodEntry barter_good;
        const PetitionEntry petition;
        const MissionSquadStatusEntry mission;
        const Phase9JusticeSnapshot justice;
        const ArtifactLedgerEntry artifact;
        require(!noble_slot.can_appoint && noble_slot.holder_hf_id==-1 && noble_slot.demands_satisfied,"noble empty-slot defaults");
        require(!caravan.ready_to_barter && caravan.mood==50 && caravan.merchant_goods.empty(),"caravan begins non-interactable");
        require(caravan.total_capacity_mg==0 && caravan.current_load_mg==0 && barter_good.weight_mg==0,"trade mass defaults retain milligram precision");
        require(!petition.can_approve && !petition.can_reject && !mission.can_dispatch && !mission.can_cancel_pre_departure,"pending actions require engine validation");
        require(!justice.justice_active && justice.open_case_count==0 && !artifact.on_local_map && artifact.assigned_pedestal_id==-1,"justice and artifact empty defaults");
        const FortressSnapshot empty_snapshot;
        require(!empty_snapshot.nobles && !empty_snapshot.trade && !empty_snapshot.diplomacy && !empty_snapshot.missions && !empty_snapshot.justice && !empty_snapshot.logs_artifacts,"FortressSnapshot has no stale Phase 9 references by default");
        require(!empty_snapshot.in_fortress_mode && empty_snapshot.takeover_scope==TakeoverScope::None && !empty_snapshot.ui_takeover_active,"takeover defaults to inactive");
        require(empty_snapshot.show_world_canvas && !empty_snapshot.saving_in_progress && empty_snapshot.target_sim_fps==100,"canvas and simulation defaults");
        require(empty_snapshot.map_size_x==0 && empty_snapshot.map_size_y==0 && empty_snapshot.map_size_z==0 && !empty_snapshot.selected_map_coord.valid() && empty_snapshot.selected_tile_summary.empty(),"empty map and selection defaults");
        {
            require(!empty_snapshot.zones_burrows && !empty_snapshot.unit_inspector && !empty_snapshot.building_inspector && !empty_snapshot.stocks_kitchen,"phase 8 defaults allocate no panel data");
            FrontendDemandState demand;
            require(!phase8Demanded(demand) && demand.inspected_unit_id==-1 && demand.inspected_building_id==-1,"phase 8 starts with no demand or target");
            for(auto bit:{kDemandPhase8ZonesBurrows,kDemandPhase8UnitInspector,kDemandPhase8BldInspector,kDemandPhase8StocksKitchen}) {
                demand.flags=bit; require(phase8Demanded(demand),"each phase 8 panel requests data");
                require((bit&(bit-1))==0 && (bit&kPhase8DemandMask)==bit,"phase 8 demand flags are distinct bits");
            }
            demand.flags=kDemandPhase7Construction; require(!phase8Demanded(demand),"construction demand does not scan phase 8 data");
            demand.flags=1u<<31; require(!phase8Demanded(demand),"unknown demand does not scan phase 8 data");
            Phase8CommandPayload p;
            require(p.stockpile_category_mask==0x1ffffu && p.core_quality_mask==0x7f && p.total_quality_mask==0x7f,"all 17 stockpile groups and 7 quality grades enabled by default");
            require(kStockpileCatAllMask==(kStockpileCatAnimals|kStockpileCatFood|kStockpileCatFurniture|kStockpileCatCorpses|kStockpileCatRefuse|kStockpileCatStone|kStockpileCatAmmo|kStockpileCatCoins|kStockpileCatBarsBlocks|kStockpileCatGems|kStockpileCatFinishedGoods|kStockpileCatLeather|kStockpileCatCloth|kStockpileCatWood|kStockpileCatWeapons|kStockpileCatArmor|kStockpileCatSheet),"stockpile mask includes all contract groups");
            require(!phase8ClipBox(p,100,100,20,false).valid(),"unset paint coordinates cannot mutate map");
            p.corner_ax=9; p.corner_ay=7; p.corner_az=5; p.corner_bx=2; p.corner_by=-8; p.corner_bz=1;
            auto box=phase8ClipBox(p,8,6,4,true);
            require(box.valid() && box.x1==2 && box.x2==7 && box.y1==0 && box.y2==5 && box.z1==1 && box.z2==3,"burrow volume reverses and clips each map axis");
            require(!phase8ClipBox(p,8,6,4,false).valid(),"area paint keeps anchor Z and rejects an out-of-map anchor");
            p.corner_az=2; box=phase8ClipBox(p,8,6,4,false);
            require(box.valid() && box.z1==2 && box.z2==2,"area paint ignores other corner Z");
            p.corner_ax=p.corner_ay=p.corner_az=INT32_MIN; p.corner_bx=p.corner_by=p.corner_bz=INT32_MAX;
            box=phase8ClipBox(p,144,160,80,true);
            require(box.valid() && box.x1==0 && box.x2==143 && box.y2==159 && box.z2==79,"extreme command coordinates are clipped before DF narrowing");
            require(!phase8ClipBox(p,0,0,0,true).valid(),"empty maps have no paintable box");
            require(phase8ContainerLimit(-4,20)==0 && phase8ContainerLimit(100,20)==20 && phase8ContainerLimit(5,20)==5 && phase8ContainerLimit(3,0)==0,"stockpile container limits follow valid footprint size");
            require(phase8ContainerLimit(INT32_MAX,INT32_MAX)==32767,"container limits cannot overflow engine int16 storage");
            require(p.season_plant_ids==std::array<int16_t,4>{-1,-1,-1,-1},"farm configuration defaults to fallow all year");
            const BurrowDetailEntry burrow;
            const Phase8UnitInspectorSnapshot unit;
            const Phase8BuildingInspectorSnapshot building;
            require(!burrow.paused && burrow.center_z==-30000 && !unit.valid && !unit.can_expel && !building.valid,"inspector and burrow defaults cannot expose stale targets");
            require(static_cast<int>(CommandType::PaintStockpileBox)==36 && static_cast<int>(CommandType::SetEconomicStone)==66,"phase 8 command range stays stable");
        }
        {
            int32_t min_x,min_y,min_z,max_x,max_y,max_z;
            normalizeBoxBounds(9,2,7,-4,8,-2,min_x,min_y,min_z,max_x,max_y,max_z);
            require(min_x==-4 && min_y==2 && min_z==-2 && max_x==9 && max_y==8 && max_z==7,"normalize independent reversed box axes");
            normalizeBoxBounds(INT32_MIN,INT32_MAX,0,INT32_MAX,INT32_MIN,0,min_x,min_y,min_z,max_x,max_y,max_z);
            require(min_x==INT32_MIN && max_x==INT32_MAX && min_y==INT32_MIN && max_y==INT32_MAX && min_z==0 && max_z==0,"normalize extrema without overflow");
            require(computeTrackConnectivityMask(1,1,1,1,1,1)==3,"single tile track defaults north/south");
            require(computeTrackConnectivityMask(2,2,1,1,3,3)==15,"interior track connects four ways");
            require(computeTrackConnectivityMask(1,1,1,1,3,3)==6 && computeTrackConnectivityMask(3,3,1,1,3,3)==9,"track rectangle corner connectivity");
            require(computeTrackConnectivityMask(2,1,1,1,3,1)==12 && computeTrackConnectivityMask(1,2,1,1,1,3)==3,"track line connectivity");
            require(computeTrackConnectivityMask(1,1,1,1,3,1)==4 && computeTrackConnectivityMask(3,1,1,1,3,1)==8,"horizontal track endpoints retain only inward connections");
            require(computeTrackConnectivityMask(1,1,1,1,1,3)==2 && computeTrackConnectivityMask(1,3,1,1,1,3)==1,"vertical track endpoints retain only inward connections");
            const auto horizontal=computeTrackConnectivityMask(2,2,1,2,3,2);
            const auto vertical=computeTrackConnectivityMask(2,2,2,1,2,3);
            require((horizontal|vertical)==15 && (horizontal|horizontal)==horizontal,"overlapping track masks compose into a cross and are idempotent");
            require((horizontal|computeTrackConnectivityMask(2,2,2,2,2,3))==14,"track endpoint overlapping a line composes into a T junction");
            // A pre-existing track job must retain every arm as later strokes arrive.
            const uint8_t arms[]={computeTrackConnectivityMask(2,2,2,1,2,2),
                                  computeTrackConnectivityMask(2,2,2,2,2,3),
                                  computeTrackConnectivityMask(2,2,2,2,3,2),
                                  computeTrackConnectivityMask(2,2,1,2,2,2)};
            for(int first=0;first<4;++first) {
                uint8_t pending=arms[first];
                for(int step=1;step<4;++step) pending|=arms[(first+step)%4];
                require(pending==15,"pending track direction mask preserves four successive arms in every starting order");
                pending|=horizontal; pending|=vertical;
                require(pending==15,"repeated crossing strokes preserve complete pending track junction");
            }
            FrontendDemandState demand;
            require(demand.flags==kDemandNone && !demand.blueprint_query.active && demand.selected_trigger_building_id==-1 && !phase7Demanded(demand) && !empty_snapshot.construction,"default demand bypasses construction entirely");
            for(auto flag:{kDemandPhase7Construction,kDemandPhase7Mechanisms,kDemandPhase7Hauling}) { demand.flags=flag; require(phase7Demanded(demand),"each phase 7 panel requests simulation data"); }
            demand={}; demand.flags=1u<<31; require(!phase7Demanded(demand),"unrelated demand does not trigger phase 7");
            demand.blueprint_query.active=true; require(phase7Demanded(demand),"active blueprint query requests data without panel flags");
            auto same_demand=demand;
            require(same_demand==demand,"identical blueprint queries share a cache key");
            same_demand.blueprint_query.spec.direction=1;
            require(same_demand!=demand,"rotating a blueprint invalidates the demand cache key");
            same_demand=demand; same_demand.blueprint_query.spec.custom_type=4;
            require(same_demand!=demand,"custom building identity invalidates the demand cache key");
            same_demand=demand; same_demand.blueprint_query.spec.subtype=3;
            require(same_demand!=demand,"building subtype invalidates the demand cache key");
            same_demand=demand; same_demand.blueprint_query.anchor_z=0;
            require(same_demand!=demand,"blueprint elevation invalidates the demand cache key");
            const BlueprintFootprintPreview empty_preview;
            require(!empty_preview.valid_query && !empty_preview.can_place && empty_preview.queried_kind==BlueprintKind::None &&
                    empty_preview.queried_subtype==-1 && empty_preview.queried_custom_type==-1 && empty_preview.queried_direction==0,
                    "empty footprint carries no queried building identity");
            const SelectedBuildingCard empty_building;
            require(!empty_building.is_track_stop && empty_building.track_stop_friction==50000 && empty_building.track_stop_dump==TrackDumpDir::None,
                    "unselected building does not expose an active track stop configuration");
            BlueprintSpec blueprint;
            require(!validBlueprintSpecBounds(blueprint),"empty blueprint is not placeable");
            blueprint.kind=BlueprintKind::Bridge;
            for(int direction=-1;direction<=3;++direction) { blueprint.direction=direction; require(validBlueprintSpecBounds(blueprint),"all bridge directions allowed"); }
            blueprint.direction=4; require(!validBlueprintSpecBounds(blueprint),"invalid bridge direction rejected");
            blueprint.direction=0;
            for(int dimension:{0,-1,32768,INT32_MAX}) { blueprint.width=dimension; require(!validBlueprintSpecBounds(blueprint),"blueprint dimension checked before DF coordinate conversion"); }
            blueprint.width=32767; blueprint.height=32767; require(validBlueprintSpecBounds(blueprint),"maximum coordinate dimensions fit area arithmetic");
            blueprint.width=1; blueprint.height=0; require(!validBlueprintSpecBounds(blueprint),"zero height rejected"); blueprint.height=1;
            for(int friction:{10,50,500,10000,50000}) { blueprint.track_stop_friction=friction; require(validBlueprintSpecBounds(blueprint),"track stop friction tiers accepted"); }
            blueprint.track_stop_friction=499; require(!validBlueprintSpecBounds(blueprint),"invalid track stop friction rejected"); blueprint.track_stop_friction=50000;
            blueprint.track_stop_dump=static_cast<TrackDumpDir>(5); require(!validBlueprintSpecBounds(blueprint),"invalid dump direction rejected");
            blueprint.track_stop_dump=TrackDumpDir::West; blueprint.kind=BlueprintKind::Mechanical; blueprint.direction=-1; require(!validBlueprintSpecBounds(blueprint),"negative direction reserved for bridge");
            blueprint.kind=BlueprintKind::SiegeEngine;
            for(int direction:{0,1,2,3}) { blueprint.direction=direction; require(validBlueprintSpecBounds(blueprint),"siege engines accept all four contract directions"); }
            for(int direction:{-1,4,INT32_MIN,INT32_MAX}) { blueprint.direction=direction; require(!validBlueprintSpecBounds(blueprint),"siege engine direction checked before enum conversion"); }
            blueprint.kind=BlueprintKind::Trap; blueprint.direction=0;
            for(auto dump:{TrackDumpDir::None,TrackDumpDir::North,TrackDumpDir::South,TrackDumpDir::East,TrackDumpDir::West}) {
                blueprint.track_stop_dump=dump;
                require(validBlueprintSpecBounds(blueprint),"all track stop dump directions accepted");
            }
            blueprint.track_stop_dump=static_cast<TrackDumpDir>(255);
            require(!validBlueprintSpecBounds(blueprint),"maximum invalid dump direction rejected");
        }
        const TelemetryMetrics empty_metrics;
        require(!empty_metrics.legacy_passthrough && !empty_metrics.vanilla_tiles_suppressed && empty_metrics.suppressed_ui_frames==0 && empty_metrics.world_canvas_frames==0,"takeover telemetry defaults");
        const UiCommand empty_command;
        require(empty_command.pan_dx==0 && empty_command.pan_dy==0 && empty_command.pan_dz==0 && empty_command.zoom_delta==0 && empty_command.sim_fps_target==100 && empty_command.save_action==SystemSaveAction::SaveAndContinue,"camera and save command defaults");
        require(static_cast<int>(CommandType::PanCamera)==20 && static_cast<int>(CommandType::TriggerSystemSave)==26,"phase 6 command identifiers");
        const MapSelectionState empty_selection;
        const SystemSaveState empty_save;
        require(!empty_selection.selected_coord.valid() && empty_selection.selected_unit_id==-1 && empty_selection.selected_building_id==-1 && !empty_save.pending && !empty_save.previous_request,"simulation interaction state defaults");
        std::string canonical, hot_error;
        require(normalizeHotkeyChord(" shift + ALT + control + a ",canonical,hot_error)&&canonical=="Ctrl+Alt+Shift+A","modifier and key normalization");
        require(normalizeHotkeyChord("f10",canonical,hot_error)&&canonical=="F10","function key normalization");
        require(normalizeHotkeyChord("",canonical,hot_error)&&canonical.empty(),"empty chord unbinds");
        for(const char* chord:{"Shift+F1","Shift+F5","Shift+F6","Shift+F8","Ctrl+Shift+F1","Alt+Shift+F5","Ctrl+Alt+Shift+F6","Ctrl+Shift+F8","a","1","Shift+A","Shift+1","Escape","Ctrl+Escape","Super+F2","Win+A","Ctrl+Ctrl+A","Ctrl++A"})
            require(!normalizeHotkeyChord(chord,canonical,hot_error)&&!hot_error.empty(),"reserved or invalid chord rejected");
        HotkeyBindings hotkeys;
        require(validateHotkeyBindings(hotkeys,hot_error),"default hotkeys valid");
        hotkeys.toggle_labor=" ctrl + a ";
        require(!validateHotkeyBindings(hotkeys,hot_error),"validation requires canonical bindings");
        require(normalizeAndValidateHotkeys(hotkeys,hot_error)&&hotkeys.toggle_labor=="Ctrl+A","normalize bindings");
        hotkeys.toggle_orders="CTRL+a"; const auto before_hotkeys=hotkeys;
        require(!normalizeAndValidateHotkeys(hotkeys,hot_error)&&hotkeys==before_hotkeys,"duplicate bindings reject transactionally");
        hotkeys.toggle_orders=""; hotkeys.toggle_labor="";
        require(normalizeAndValidateHotkeys(hotkeys,hot_error),"multiple unbound actions valid");
        TempDirectory tmp; ConfigStore store(tmp.path); ModConfig config; std::string error;
        require(store.path()==tmp.path/"dfhack-config"/"chronicle-ui.json","Chronicle UI config path");
        require(store.load(config,error),"missing config must use defaults");
        require(config.theme==ThemeId::AgedParchment && !config.compact_icon_dock && config.minimap_visible,
                "default theme and dock/minimap preferences");
        config.theme=ThemeId::AgedParchment; config.glossary_mode=GlossaryMode::Original; config.ui_scale=1.5f; config.hud_visible=false; config.compact_icon_dock=true; config.minimap_visible=false;
        config.custom_font_path="/字体/a\"b\\c\nfont.ttc"; config.custom_glossary_path="/词表/lookup.json";
        config.hotkeys.toggle_hud="alt+f12"; config.hotkeys.toggle_glossary="";
        require(store.save(config,error),"config save"); ModConfig loaded;
        {
            std::ifstream saved(store.path());
            const std::string json((std::istreambuf_iterator<char>(saved)),std::istreambuf_iterator<char>{});
            require(json.find("\"theme\": \"parchment\"")!=std::string::npos,"saved theme uses canonical parchment name");
        }
        require(store.load(loaded,error),"config round trip");
        require(loaded.theme==config.theme&&loaded.glossary_mode==config.glossary_mode&&loaded.ui_scale==1.5f&&!loaded.hud_visible&&loaded.custom_font_path==config.custom_font_path&&loaded.custom_glossary_path==config.custom_glossary_path,"config round trip fields");
        require(loaded.compact_icon_dock && !loaded.minimap_visible,"dock/minimap preferences round trip");
        auto expected_hotkeys=config.hotkeys;
        require(normalizeAndValidateHotkeys(expected_hotkeys,error)&&loaded.hotkeys==expected_hotkeys,"all six hotkeys round trip");
        require(config.hotkeys.toggle_hud=="alt+f12","save does not mutate input");
        require(loaded.hotkeys.toggle_hud=="Alt+F12"&&loaded.hotkeys.toggle_glossary.empty()&&loaded.hotkeys.toggle_labor=="Ctrl+1","hotkey normalized round trip");
        const auto write=[&](const std::string& json) { std::ofstream out(store.path()); out<<json; };
        for(const auto language:{UiLanguage::Auto,UiLanguage::ZhCn,UiLanguage::EnUs}) {
            config.ui_language=language;
            require(store.save(config,error),"UI language save");
            std::ifstream saved(store.path());
            const std::string json((std::istreambuf_iterator<char>(saved)),std::istreambuf_iterator<char>{});
            const std::string name=language==UiLanguage::ZhCn?"zh_CN":language==UiLanguage::EnUs?"en_US":"auto";
            require(json.find("\"ui_language\": \""+name+"\"")!=std::string::npos,"UI language uses canonical spelling");
            require(store.load(loaded,error)&&loaded.ui_language==language,"UI language round trip");
        }
        config.ui_language=UiLanguage::Auto;
        write("{}"); ModConfig legacy_language;
        require(store.load(legacy_language,error)&&legacy_language.ui_language==UiLanguage::Auto,"missing UI language defaults to auto");
        require(store.load(loaded,error)&&loaded.ui_language==UiLanguage::EnUs,"missing UI language preserves supplied value");
        for(const char* value:{"\"invalid\"","\"zh\"","\"en_us\"","null","false","3","[]","{}"}) {
            write(std::string("{\"ui_language\":")+value+",\"hud_visible\":true,\"ui_scale\":1.25}");
            const auto before=loaded;
            require(!store.load(loaded,error)&&!error.empty(),"invalid UI language rejected");
            require(loaded.ui_language==before.ui_language&&loaded.hud_visible==before.hud_visible&&
                    loaded.ui_scale==before.ui_scale&&loaded.hotkeys==before.hotkeys&&
                    loaded.custom_font_path==before.custom_font_path,"invalid UI language preserves config transactionally");
        }
        const auto prior_hotkeys=loaded.hotkeys;
        for(const char* theme:{"parchment","warm","slate"}) {
            write(std::string("{\"theme\":\"")+theme+"\"}");
            require(store.load(loaded,error)&&loaded.theme==ThemeId::AgedParchment,"current and legacy themes normalize to parchment");
        }
        for(const char* value:{"\"invalid\"","null","false","3","[]","{}"}) {
            write(std::string("{\"theme\":")+value+",\"hud_visible\":true,\"ui_scale\":1.25}");
            const auto before=loaded;
            require(!store.load(loaded,error)&&!error.empty(),"invalid theme rejected");
            require(loaded.theme==before.theme&&loaded.hud_visible==before.hud_visible&&loaded.ui_scale==before.ui_scale&&
                    loaded.hotkeys==before.hotkeys&&loaded.custom_font_path==before.custom_font_path,"invalid theme preserves config transactionally");
        }
        write(R"({"theme":"warm"})");
        require(store.load(loaded,error)&&loaded.hotkeys==prior_hotkeys,"legacy config preserves supplied hotkey defaults");
        require(loaded.compact_icon_dock && !loaded.minimap_visible,"missing preferences preserve supplied values");
        ModConfig legacy_defaults;
        require(store.load(legacy_defaults,error) && !legacy_defaults.compact_icon_dock && legacy_defaults.minimap_visible,
                "legacy config keeps default dock/minimap preferences");
        write(R"({"compact_icon_dock":false,"minimap_visible":true})");
        require(store.load(loaded,error) && !loaded.compact_icon_dock && loaded.minimap_visible,"both preference booleans decode");
        for(const char* field:{"compact_icon_dock","minimap_visible"}) for(const char* value:{"0","1","null","\"true\"","[]","{}"}) {
            write(std::string("{\"theme\":\"slate\",\"")+field+"\":"+value+"}");
            const auto before=loaded;
            require(!store.load(loaded,error) && error==std::string("Invalid type: ")+field,"invalid preference type rejected");
            require(loaded.theme==before.theme && loaded.compact_icon_dock==before.compact_icon_dock &&
                    loaded.minimap_visible==before.minimap_visible,"preference failure preserves config transactionally");
        }
        write(R"({"hotkeys":{"toggle_labor":"alt+shift+b"}})");
        require(store.load(loaded,error)&&loaded.hotkeys.toggle_labor=="Alt+Shift+B"&&loaded.hotkeys.toggle_hud==prior_hotkeys.toggle_hud,"partial hotkey override");
        for(const char* json:{R"({"theme":"slate","hotkeys":null})",R"({"hotkeys":true})",R"({"hotkeys":3})",R"({"hotkeys":[]})",R"({"hotkeys":"F2"})",R"({"hotkeys":{"toggle_hud":"F2","toggle_hud":"F3"}})",R"({"hotkeys":{"unknown":"F2"}})",R"({"hotkeys":{"toggle_hud":false}})",R"({"hotkeys":{"toggle_hud":{}}})",R"({"hotkeys":{"toggle_hud":"F9","toggle_glossary":"f9"}})",R"({"hotkeys":{"toggle_hud":"Ctrl+Shift+F1"}})"}) {
            write(json); const auto before=loaded;
            require(!store.load(loaded,error)&&!error.empty(),"invalid hotkey JSON rejected");
            require(loaded.hotkeys==before.hotkeys&&loaded.theme==before.theme&&loaded.custom_font_path==before.custom_font_path&&loaded.ui_scale==before.ui_scale,"hotkey failure preserves config");
        }
        // Root + unknown field nesting is bounded at 32.
        write("{\"future\":"+std::string(32,'[')+"0"+std::string(32,']')+"}");
        require(!store.load(loaded,error),"excess JSON depth rejected");
        write("{\"future\":"+std::string(31,'[')+"0"+std::string(31,']')+"}");
        require(store.load(loaded,error),"bounded unknown arrays skipped");
        write(R"({"custom_font_path":"\u4e2d\u6587\ud83d\ude00","unknown":{"v":[null,true,1.2e3]}})");
        require(store.load(loaded,error)&&loaded.custom_font_path=="中文😀","Unicode escapes and unknown nested fields");
        for(const char* json:{R"({"ui_scale":NaN})",R"({"ui_scale":01})",R"({"ui_scale":1.})",R"({"ui_scale":2.1})",R"({"hud_visible":0})",R"({"theme":"invalid"})",R"({"theme":"warm","theme":"slate"})",R"({"custom_font_path":"\ud800"})",R"({"custom_font_path":"\udc00"})",R"({} trailing)",R"({"theme":null})"}) {
            write(json); const auto before=loaded;
            require(!store.load(loaded,error)&&!error.empty(),"malformed config must fail");
            require(loaded.custom_font_path==before.custom_font_path&&loaded.ui_scale==before.ui_scale,"parse failure must preserve current config");
        }
        require(store.save(config,error),"replace malformed file atomically");
        auto invalid=config; invalid.hotkeys.toggle_labor="F9"; invalid.hotkeys.toggle_orders="f9";
        require(!store.save(invalid,error),"invalid hotkeys must not be written");
        invalid=config; invalid.ui_scale=std::numeric_limits<float>::infinity();
        require(!store.save(invalid,error),"nonfinite scale must not be written");
        require(store.load(loaded,error)&&loaded.custom_font_path==config.custom_font_path,"failed save preserves original file");
        for(const auto& entry:std::filesystem::directory_iterator(store.path().parent_path())) require(entry.path()==store.path(),"no temporary config residue");
        ViewportState v; v.window_x=100; v.window_y=200; v.window_z=5; v.origin_x=11; v.origin_y=19; v.map_dim_x=80; v.map_dim_y=40; v.viewport_zoom_factor=120;
        float x=0,y=0; require(ViewportProjector::worldToLogical(v,{103,202,5},x,y),"project visible tile");
        require(x==116&&y==94,"tile center projection"); auto p=ViewportProjector::logicalToWorld(v,x,y);
        require(p.x==103&&p.y==202&&p.z==5,"projection round trip");
        require(!ViewportProjector::worldToLogical(v,{103,202,6},x,y),"reject other Z");
        require(!ViewportProjector::logicalToWorld(v,10.9f,19).valid(),"reject left edge");
        require(!ViewportProjector::logicalToWorld(v,2411,19).valid(),"reject right edge");
        require(!ViewportProjector::logicalToWorld(v,std::numeric_limits<float>::quiet_NaN(),19).valid(),"reject nonfinite coordinate");
        // renderer_2d.hpp computes each origin and tile size with integer division.
        v.viewport_zoom_factor=110; v.map_dim_x=8; v.map_dim_y=4;
        float min_x=0,min_y=0,max_x=0,max_y=0;
        const auto pixel=[&](int32_t offset,int32_t origin) {
            return static_cast<float>((int64_t{110}*32*offset)/128+origin);
        };
        constexpr float tile_px=27;
        for(int32_t row=0;row<v.map_dim_y;++row) for(int32_t col=0;col<v.map_dim_x;++col) {
            require(ViewportProjector::tileSpanToLogicalRect(v,5,200+row,100+col,100+col,min_x,min_y,max_x,max_y),"project fractional-zoom single tile");
            require(min_x==pixel(col,11)&&min_y==pixel(row,19)&&max_x==min_x+tile_px&&max_y==min_y+tile_px,"single tile matches renderer integer origins and sizes");
            bool in_bounds=false;
            require(ViewportProjector::worldXYToLogicalCenter(v,100+col,200+row,x,y,&in_bounds)&&in_bounds,"project visible XY center");
            require(x==min_x+tile_px/2&&y==min_y+tile_px/2,"XY center matches renderer tile rectangle");
            float world_x=0,world_y=0;
            require(ViewportProjector::worldToLogical(v,{100+col,200+row,5},world_x,world_y)&&world_x==x&&world_y==y,"world center matches integer renderer rectangle");
            for(int py=static_cast<int>(min_y);py<max_y;++py)
                for(int px=static_cast<int>(min_x);px<max_x;++px) {
                    const auto tile=ViewportProjector::logicalToWorld(v,static_cast<float>(px),static_cast<float>(py));
                    require(tile.x==100+col&&tile.y==200+row&&tile.z==5,"fractional zoom tile rectangle pixel inverse");
                }
            const auto next_x=static_cast<int>((int64_t{110}*32*(col+1))/128+11);
            const auto next_y=static_cast<int>((int64_t{110}*32*(row+1))/128+19);
            for(int py=static_cast<int>(min_y);py<next_y;++py)
                for(int px=static_cast<int>(min_x);px<next_x;++px) {
                    const auto tile=ViewportProjector::logicalToWorld(v,static_cast<float>(px),static_cast<float>(py));
                    require(tile.x==100+col&&tile.y==200+row,"fractional zoom origins partition every viewport pixel");
                }
        }
        require(ViewportProjector::tileSpanToLogicalRect(v,5,201,97,102,min_x,min_y,max_x,max_y),"clip span across left viewport boundary");
        require(min_x==11&&max_x==pixel(3,11)&&min_y==pixel(1,19)&&max_y==min_y+tile_px,"left clipping keeps integer pixel span");
        require(ViewportProjector::tileSpanToLogicalRect(v,5,203,106,112,min_x,min_y,max_x,max_y),"clip span across right viewport boundary");
        require(min_x==pixel(6,11)&&max_x==pixel(8,11)&&min_y==pixel(3,19),"right clipping ends at viewport boundary");
        require(ViewportProjector::tileSpanToLogicalRect(v,5,200,98,109,min_x,min_y,max_x,max_y),"clip span across both viewport boundaries");
        require(min_x==11&&max_x==pixel(8,11),"full-width clipped span");
        require(ViewportProjector::tileSpanToLogicalRect(v,5,200,107,112,min_x,min_y,max_x,max_y),"clip down to a single edge tile");
        require(min_x==pixel(7,11)&&max_x==min_x+tile_px,"clipped single tile retains renderer width");
        require(!ViewportProjector::tileSpanToLogicalRect(v,6,200,100,102,min_x,min_y,max_x,max_y),"span rejects another Z level");
        require(!ViewportProjector::tileSpanToLogicalRect(v,5,199,100,102,min_x,min_y,max_x,max_y),"span rejects row above viewport");
        require(!ViewportProjector::tileSpanToLogicalRect(v,5,204,100,102,min_x,min_y,max_x,max_y),"span rejects row below viewport");
        require(!ViewportProjector::tileSpanToLogicalRect(v,5,200,96,99,min_x,min_y,max_x,max_y),"span rejects fully left interval");
        require(!ViewportProjector::tileSpanToLogicalRect(v,5,200,108,110,min_x,min_y,max_x,max_y),"span rejects fully right interval");
        require(!ViewportProjector::tileSpanToLogicalRect(v,5,200,102,101,min_x,min_y,max_x,max_y),"span rejects reversed interval");
        bool in_bounds=true;
        require(ViewportProjector::worldXYToLogicalCenter(v,99,199,x,y,&in_bounds)&&!in_bounds,"offscreen XY center remains projectable");
        require(x==pixel(-1,11)+tile_px/2&&y==pixel(-1,19)+tile_px/2,"negative offsets use C++ integer division");
        require(ViewportProjector::worldXYToLogicalCenter(v,108,204,x,y,&in_bounds)&&!in_bounds,"far viewport edge is outside bounds");
        require(x==pixel(8,11)+tile_px/2&&y==pixel(4,19)+tile_px/2,"offscreen center retains integer pixel projection");
        WorldCoord upper{103,202,6},lower{103,202,2};
        float upper_x=0,upper_y=0;
        require(!ViewportProjector::worldToLogical(v,upper,x,y),"regular projection rejects cross-Z link endpoint");
        require(ViewportProjector::worldXYToLogicalCenter(v,upper.x,upper.y,upper_x,upper_y),"project upper-Z link endpoint by XY");
        require(ViewportProjector::worldXYToLogicalCenter(v,lower.x,lower.y,x,y)&&x==upper_x&&y==upper_y,"cross-Z endpoints share XY projection");
        for(const auto zoom:{0,-1,3}) {
            auto invalid_v=v; invalid_v.viewport_zoom_factor=zoom;
            require(!ViewportProjector::tileSpanToLogicalRect(invalid_v,5,200,100,101,min_x,min_y,max_x,max_y),"span rejects nonpositive pixel tile size");
            in_bounds=true;
            require(!ViewportProjector::worldXYToLogicalCenter(invalid_v,100,200,x,y,&in_bounds)&&!in_bounds,"center rejects nonpositive pixel tile size");
        }
        for(const bool empty_width:{true,false}) {
            auto invalid_v=v;
            if(empty_width) invalid_v.map_dim_x=0; else invalid_v.map_dim_y=0;
            require(!ViewportProjector::tileSpanToLogicalRect(invalid_v,5,200,100,101,min_x,min_y,max_x,max_y),"span rejects empty viewport");
            in_bounds=true;
            require(!ViewportProjector::worldXYToLogicalCenter(invalid_v,100,200,x,y,&in_bounds)&&!in_bounds,"center rejects empty viewport");
        }
        // The chosen integer camera must minimize anchored tile-center movement.
        for(const int old_zoom : {32,64,110,128,191,256}) for(const int new_zoom : {32,64,110,128,191,256}) {
            ViewportState before; before.window_x=200; before.window_y=300;
            before.map_dim_x=100; before.map_dim_y=80; before.viewport_zoom_factor=old_zoom;
            const WorldCoord anchor{211,307,0};
            ViewportState after=before; after.viewport_zoom_factor=new_zoom;
            after.window_x=zoomAnchoredWindow(before.window_x,anchor.x,old_zoom,new_zoom,1000);
            after.window_y=zoomAnchoredWindow(before.window_y,anchor.y,old_zoom,new_zoom,1000);
            float bx=0,by=0,ax=0,ay=0;
            require(ViewportProjector::worldXYToLogicalCenter(before,anchor.x,anchor.y,bx,by) && ViewportProjector::worldXYToLogicalCenter(after,anchor.x,anchor.y,ax,ay),"zoom anchor remains projectable");
            const float tolerance=new_zoom/8.0f+1;
            require(std::abs(ax-bx)<=tolerance && std::abs(ay-by)<=tolerance,"anchor error stays within half a new tile plus integer rounding");
            if(old_zoom==new_zoom) require(after.window_x==before.window_x && after.window_y==before.window_y,"unchanged zoom keeps camera fixed");
            for(const int offset : {-1,1}) {
                auto neighbor=after; neighbor.window_x+=offset; neighbor.window_y+=offset;
                float nx=0,ny=0;
                require(ViewportProjector::worldXYToLogicalCenter(neighbor,anchor.x,anchor.y,nx,ny),"neighbor camera projects");
                require(std::abs(ax-bx)<=std::abs(nx-bx)+1 && std::abs(ay-by)<=std::abs(ny-by)+1,"rounded camera minimizes anchor displacement");
            }
        }
        require(zoomAnchoredWindow(0,20,256,32,100)==0,"zoom clamps at map origin");
        require(zoomAnchoredWindow(90,99,256,32,100)==24,"zoom out anchors near far edge");
        require(zoomAnchoredWindow(90,99,32,256,80)==80,"zoom clamps at map far edge");
        require(zoomAnchoredWindow(90,99,128,128,-1)==0,"viewport larger than map clamps to origin");
        require(zoomAnchoredWindow(90,99,0,128,80)==80,"invalid previous zoom clamps safely");
        require(dfhooks_priority==200,"shim priority");
        // The shim treats SDL_Event as opaque and must never dereference it.
        auto event=reinterpret_cast<SDL_Event*>(&v);
        require(!dfhooks_sdl_event(event),"unregistered callback");
        chronicle_ui_register_sdl_event_callback(consume);
        require(dfhooks_sdl_event(event)&&!dfhooks_sdl_event(nullptr),"event forwarding and null guard");
        chronicle_ui_register_sdl_event_callback(nullptr); require(!dfhooks_sdl_event(event),"callback unregister");
        dfhooks_sdl_loop(); require(loop_calls==0,"unregistered SDL loop is a no-op");
        chronicle_ui_register_sdl_loop_callback(tick);
        dfhooks_sdl_loop(); dfhooks_sdl_loop();
        require(loop_calls==2,"registered SDL loop fires exactly once per call");
        chronicle_ui_register_sdl_loop_callback(nullptr);
        loop_calls=0; dfhooks_sdl_loop();
        require(loop_calls==0,"unregistered SDL loop clears the callback");
        dfhooks_update(); require(loop_calls==0,"unregistered sim update is a no-op");
        chronicle_ui_register_sim_update_callback(tick);
        dfhooks_update(); dfhooks_update();
        require(loop_calls==2,"registered sim update fires once per call");
        chronicle_ui_register_sim_update_callback(nullptr);
        loop_calls=0; dfhooks_update();
        require(loop_calls==0,"unregistered sim update clears the callback");
        std::cout<<"backend value boundaries passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
