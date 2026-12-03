#!/usr/bin/env python3
"""Phase 4 offline and private SDL acceptance. Never writes the Steam installation.

Uses an isolated newly generated pocket world fortress with large native spatial
fixtures, as explicitly authorized. This is not an external player save, physical
mouse input, or a hardware GPU benchmark.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
import hashlib
import json
import os
import resource
from pathlib import Path
import shlex
import shutil
import signal
import socket
import subprocess
import tempfile
import time

import run_phase1_e2e as p1
import run_phase2_e2e as p2
import run_phase3_e2e as p3
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase4_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

OFFLINE_PROBE = r'''
#include "sim/phase4_spatial_overlay.cpp"
#include "df/building_cabinetst.h"
#include "df/item_barrelst.h"
#include "df/item_binst.h"
#include "df/item_toolst.h"
#include "df/world_data.h"
#include "df/map_block.h"
#include <iostream>
#include <dlfcn.h>
#include <typeinfo>
#include <stdexcept>
using namespace modern_ui;
int checks=0;
void check(bool ok,const char* message) {
    ++checks;if(!ok) throw std::runtime_error(message);
}
template<class T> T* allocate() {
    // Register libdfhack's actual generated default-method vtable in this
    // disposable process, without initializing a DF Core or loading dwarfort.
    using Id=DFHack::virtual_identity;
    auto tables=*static_cast<std::unordered_map<const Id*,void*>**>(dlsym(RTLD_DEFAULT,"_ZN6DFHack16virtual_identity14vtable_ptr_mapE"));
    auto known=*static_cast<std::unordered_map<void*,const Id*>**>(dlsym(RTLD_DEFAULT,"_ZN6DFHack16virtual_identity5knownE"));
    auto symbol=std::string("_ZTV")+typeid(T).name();
    auto table=static_cast<void**>(dlsym(RTLD_DEFAULT,symbol.c_str()));
    if(!table)throw std::runtime_error("missing local vtable: "+symbol);
    auto ptr=table+2;(*tables)[&T::_identity]=ptr;(*known)[ptr]=&T::_identity;
    auto object=df::allocate<T>();if(!object)throw std::runtime_error("allocate failed");return object;
}
template<class T> T* make(int id) {auto p=allocate<T>();p->id=id;return p;}
void rectangle(df::building* b,int x,int y,int width=3,int height=3) {
    b->x1=x;b->x2=x+width-1;b->y1=y;b->y2=y+height-1;
    b->centerx=x+width/2;b->centery=y+height/2;b->z=5;
}
void shape(df::building* b,int x,int y,std::initializer_list<int> mask) {
    b->room.x=x;b->room.y=y;b->room.width=3;b->room.height=3;
    b->room.extents=new df::building_extents_type[9];int i=0;
    for(int value:mask)b->room.extents[i++]=static_cast<df::building_extents_type>(value);
}
int main() {try {
    // df::world's constructor needs game-only job_handler vtables. Initialize
    // exactly the containers read by the collector in zeroed aligned storage.
    alignas(df::world) static std::byte storage[sizeof(df::world)]{};
    auto w=reinterpret_cast<df::world*>(storage);
    std::construct_at(&w->items.all);std::construct_at(&w->items.other.IN_PLAY);
    std::construct_at(&w->buildings.all);
    std::construct_at(&w->buildings.other.STOCKPILE);
    std::construct_at(&w->buildings.other.WORKSHOP_ANY);
    std::construct_at(&w->buildings.other.FURNACE_ANY);
    std::construct_at(&w->buildings.other.TRAP);
    std::construct_at(&w->buildings.other.ANY_ZONE);
    std::construct_at(&w->raws.itemdefs.tools);
    auto p=std::make_unique<df::plotinfost>();p->site_id=1;
    auto data=std::make_unique<df::world_data>();w->world_data=data.get();
    auto site=std::make_unique<df::world_site>();site->id=1;data->sites.push_back(site.get());
    df::global::world=w;df::global::plotinfo=p.get();
    auto sp=make<df::building_stockpilest>(10);rectangle(sp,10,10);
    shape(sp,11,10,{1,1,1,1,0,0,1,0,0});sp->stockpile_flag.bits.use_links_only=true;
    auto erased=make<df::building_stockpilest>(11);rectangle(erased,20,10);
    shape(erased,20,10,{0,0,0,0,0,0,0,0,0});
    w->buildings.other.STOCKPILE={sp,erased};
    auto scan=[] {return collectSpatialOverlay(42);};
    auto pile=[&](const auto& s)->const StockpileOverlayItem& {
        auto it=std::find_if(s->stockpiles.begin(),s->stockpiles.end(),[](const auto& v){return v.building_id==10;});
        if(it==s->stockpiles.end())throw std::runtime_error("missing pile 10");return *it;
    };
    auto s=scan();check(s->overlay_generation==42,"generation");
    check(s->stockpiles.size()==1&&pile(s).total_tiles==5,"offset L extents and erased exclusion");
    check(pile(s).x1==10&&pile(s).x2==13&&pile(s).spans.size()==3,"union bounds and spans");
    check(tileInBuilding(sp,pile(s).center.x,pile(s).center.y),"center chooses valid extent");
    check(pile(s).isolated_links_only_warning,"no links warns");
    // Multiple objects on one cell count once. Forbid is still on the ground;
    // building-held, removed, construction and collected objects do not count.
    int item_id=1;
    auto ground=[&](int x,int y) {auto o=make<df::item_barrelst>(item_id++);o->pos=df::coord(x,y,5);o->flags.whole=0;o->flags.bits.on_ground=true;w->items.all.push_back(o);return o;};
    ground(11,10);ground(11,10);ground(12,11);
    ground(11,11)->flags.bits.forbid=true;
    ground(13,10)->flags.bits.in_building=true;
    ground(11,12)->flags.bits.construction=true;
    ground(13,10)->flags.bits.removed=true;
    ground(13,10)->flags.bits.garbage_collect=true;
    ground(13,10)->flags.bits.on_ground=false;
    check(pile(scan()).occupied_tiles==2,"ground occupancy flags holes stacks");
    auto barrel=make<df::item_barrelst>(item_id++);auto bin=make<df::item_binst>(item_id++);
    auto pot=make<df::item_toolst>(item_id++);auto wheel=make<df::item_toolst>(item_id++);
    auto food=allocate<df::itemdef_toolst>();food->tool_use={df::tool_uses::FOOD_STORAGE};
    auto heavy=allocate<df::itemdef_toolst>();heavy->tool_use={df::tool_uses::HEAVY_OBJECT_HAULING};
    pot->subtype=food;wheel->subtype=heavy;w->raws.itemdefs.tools={food,heavy};
    for(df::item* o:std::initializer_list<df::item*>{barrel,bin,pot,wheel}) {o->flags.whole=0;w->items.all.push_back(o);}
    sp->storage.max_barrels=3;sp->storage.max_bins=2;sp->storage.max_wheelbarrows=1;
    sp->storage.container_type={df::item_type::BARREL,df::item_type::BIN,df::item_type::TOOL,df::item_type::TOOL};
    sp->storage.container_item_id={barrel->id,bin->id,pot->id,wheel->id};
    s=scan();check(pile(s).barrel_count==2&&pile(s).bin_count==1&&pile(s).wheelbarrow_count==1,"barrel bin food pot wheelbarrow classification");
    check(pile(s).max_barrels==3&&pile(s).max_bins==2&&pile(s).max_wheelbarrows==1,"container limits");
    sp->links.take_from_pile={erased};s=scan();
    check(pile(s).isolated_links_only_warning&&s->links.empty(),"erased source cannot remove warning or create edge");
    sp->links.take_from_pile.clear();
    auto source=make<df::building_stockpilest>(12);rectangle(source,30,10);w->buildings.other.STOCKPILE.push_back(source);
    sp->links.take_from_pile={source};source->links.give_to_pile={sp};s=scan();
    check(!pile(s).isolated_links_only_warning&&s->links.size()==1,"pile input and edge dedup");
    source->flags.bits.almost_deleted=true;s=scan();
    check(pile(s).isolated_links_only_warning&&s->links.empty(),"almost deleted input excluded");
    source->flags.bits.almost_deleted=false;sp->links.take_from_pile.clear();source->links.give_to_pile.clear();
    sp->stockpile_flag.bits.use_links_only=false;check(!pile(scan()).isolated_links_only_warning,"unrestricted pile never warns");sp->stockpile_flag.bits.use_links_only=true;
    auto ws=make<df::building_workshopst>(40);rectangle(ws,40,10);w->buildings.other.WORKSHOP_ANY={ws};
    ws->profile.links.give_to_pile={sp};s=scan();
    check(!pile(s).isolated_links_only_warning&&s->links.size()==1&&s->links[0].kind==SupplyLinkKind::WorkshopToPile,"workshop profile single-sided input");
    ws->profile.links.give_to_pile.clear();ws->profile.links.take_from_pile={sp};
    check(pile(scan()).isolated_links_only_warning,"pile output to workshop is not input");ws->profile.links.take_from_pile.clear();
    auto furnace=make<df::building_furnacest>(41);rectangle(furnace,44,10);w->buildings.other.FURNACE_ANY={furnace};
    furnace->profile.links.give_to_pile={sp};check(!pile(scan()).isolated_links_only_warning,"furnace profile input");furnace->profile.links.give_to_pile.clear();
    auto stop=std::make_unique<df::hauling_stop>();stop->id=50;stop->pos={9,9,5};
    auto link=std::make_unique<df::route_stockpile_link>();link->building_id=10;stop->stockpiles={link.get()};sp->linked_stops={stop.get()};
    link->mode.whole=0;link->mode.bits.take=true;check(pile(scan()).isolated_links_only_warning,"take hauling does not supply input");
    link->mode.bits.give=true;check(!pile(scan()).isolated_links_only_warning,"give hauling supplies input");
    sp->linked_stops.clear();
    auto trap=make<df::building_trapst>(60);rectangle(trap,10,10,1,1);trap->trap_type=df::trap_type::TrackStop;
    trap->track_stop_info.track_flags.bits.use_dump=true;trap->track_stop_info.dump_x_shift=1;w->buildings.other.TRAP={trap};
    check(!pile(scan()).isolated_links_only_warning,"track stop shifted valid extent input");
    trap->track_stop_info.dump_x_shift=2;trap->track_stop_info.dump_y_shift=1;
    check(pile(scan()).isolated_links_only_warning,"track stop hole cannot supply input");
    trap->centerx=19;trap->centery=10;trap->track_stop_info.dump_x_shift=1;trap->track_stop_info.dump_y_shift=0;s=scan();
    check(s->links.empty(),"track stop erased target has no ghost edge");
    // Three-layer shaft with both occupancy-only and actual dynamic floors.
    auto bottom=make<df::building_stockpilest>(61);rectangle(bottom,1,1,1,1);bottom->z=0;
    bottom->stockpile_flag.bits.use_links_only=true;w->buildings.other.STOCKPILE.push_back(bottom);
    auto middle=make<df::building_stockpilest>(66);rectangle(middle,1,1,1,1);middle->z=1;
    w->buildings.other.STOCKPILE.push_back(middle);
    trap->centerx=0;trap->centery=1;trap->z=2;trap->track_stop_info.dump_x_shift=1;
    df::map_block* levels[3];for(int z=0;z<3;++z) {
        levels[z]=new df::map_block();levels[z]->tiletype[1][1]=z?df::tiletype::OpenSpace:df::tiletype::StoneFloor1;
    }
    df::map_block** columns[]={levels};df::map_block*** rows[]={columns};
    w->map.block_index=rows;w->map.x_count=w->map.y_count=16;w->map.z_count=3;
    auto shaft=[&](int landing) {
        auto v=scan();auto it=std::find_if(v->stockpiles.begin(),v->stockpiles.end(),[](const auto& a){return a.building_id==61;});
        check(it!=v->stockpiles.end()&&it->isolated_links_only_warning==(landing!=0),"shaft bottom isolation");
        check(std::any_of(v->links.begin(),v->links.end(),[&](const auto& e){
            return e.kind==SupplyLinkKind::TrackStopDump&&e.to_id==(landing==0?61:66)&&e.to_pos.z==landing;
        }),"shaft exact landing layer and receiver");
    };
    shaft(0);
    for(auto occ:{df::tile_building_occ::Floored,df::tile_building_occ::Impassable,df::tile_building_occ::Obstacle,df::tile_building_occ::Dynamic}) {
        levels[1]->occupancy[1][1].bits.building=occ;shaft(1);
    }
    levels[1]->occupancy[1][1].bits.building=df::tile_building_occ::None;
    auto bridge=make<df::building_bridgest>(62);rectangle(bridge,1,1,1,1);bridge->z=1;
    bridge->construction_stage=bridge->getMaxBuildStage();w->buildings.all={bridge};
    bridge->gate_flags.bits.raised=false;shaft(1);bridge->gate_flags.bits.raised=true;shaft(0);
    auto hatch=make<df::building_hatchst>(63);rectangle(hatch,1,1,1,1);hatch->z=1;
    hatch->construction_stage=hatch->getMaxBuildStage();w->buildings.all={hatch};
    levels[1]->occupancy[1][1].bits.building=df::tile_building_occ::Dynamic;
    hatch->door_flags.bits.closed=true;shaft(1);hatch->door_flags.bits.closed=false;shaft(0);
    auto grate=make<df::building_grate_floorst>(64);rectangle(grate,1,1,1,1);grate->z=1;
    grate->construction_stage=grate->getMaxBuildStage();w->buildings.all={grate};
    grate->gate_flags.bits.closed=true;shaft(1);grate->gate_flags.bits.closed=false;shaft(0);
    auto bars=make<df::building_bars_floorst>(65);rectangle(bars,1,1,1,1);bars->z=1;
    bars->construction_stage=bars->getMaxBuildStage();w->buildings.all={bars};
    bars->gate_flags.bits.closed=true;shaft(1);bars->gate_flags.bits.closed=false;shaft(0);
    w->buildings.all.clear();w->map.block_index=nullptr;
    w->buildings.other.TRAP.clear();
    auto hosp=make<df::abstract_building_hospitalst>(100);site->buildings={hosp};
    auto a=make<df::building_civzonest>(70),b=make<df::building_civzonest>(71);
    rectangle(a,60,10);shape(a,61,10,{1,1,1,1,0,0,1,0,0});rectangle(b,65,10);
    a->type=b->type=df::civzone_type::MeetingHall;a->location_id=b->location_id=100;
    a->spec_sub_flag.bits.active=true;hosp->contents.building_ids={70,71};
    auto bed=make<df::building_bedst>(80);auto table=make<df::building_tablest>(81);
    auto traction=make<df::building_traction_benchst>(82);auto box=make<df::building_boxst>(83);
    auto cabinet=make<df::building_cabinetst>(84);auto deleted=make<df::building_bedst>(85);deleted->flags.bits.almost_deleted=true;
    a->contained_buildings={bed,table,traction,box,cabinet,deleted};b->contained_buildings={bed,table,traction,box,cabinet};
    auto& c=hosp->contents;
    c.count_splints=2;c.desired_splints=3;c.count_thread=14999;c.desired_thread=15000;
    c.count_cloth=9999;c.desired_cloth=10000;c.count_crutches=4;c.desired_crutches=5;
    c.count_powder=149;c.desired_powder=150;c.count_buckets=6;c.desired_buckets=7;c.count_soap=149;c.desired_soap=150;
    auto hospital=[&](int count) {
        auto v=scan();check(v->hospital_zone_count==count,"hospital zone count");
        for(const auto& z:v->zones) if(z.is_hospital) {
            const auto& h=z.hospital;check(h.beds==1&&h.tables==1&&h.traction_benches==1&&h.containers==1,"hospital furniture RTTI dedup excludes cabinet/deleted");
            const HospitalSupplyItem supplies[]={h.splints,h.thread,h.cloth,h.crutches,h.powder,h.buckets,h.soap};
            const int amounts[]={2,14999,9999,4,149,6,149},desired[]={3,15000,10000,5,150,7,150},scales[]={1,15000,10000,1,150,1,150};
            for(int i=0;i<7;++i)check(supplies[i].current==amounts[i]&&supplies[i].desired==desired[i]&&supplies[i].unit_scale==scales[i],"hospital exact raw supply units");
        }
        check(v->zones[0].total_tiles==5&&tileInBuilding(a,v->zones[0].center.x,v->zones[0].center.y),"zone offset extents center");
    };
    w->buildings.other.ANY_ZONE={a};hospital(1);w->buildings.other.ANY_ZONE={a,b};hospital(2);
    a->location_id=200;hosp->contents.building_ids.clear();w->buildings.other.ANY_ZONE={a};
    auto location=[&](df::abstract_building* loc,const char* key) {loc->id=200;site->buildings={loc};check(scan()->zones[0].location_type_key==key,"location RTTI key");};
    location(allocate<df::abstract_building_inn_tavernst>(),"INN_TAVERN");
    location(allocate<df::abstract_building_templest>(),"TEMPLE");
    location(allocate<df::abstract_building_libraryst>(),"LIBRARY");
    location(allocate<df::abstract_building_guildhallst>(),"GUILDHALL");
    location(allocate<df::abstract_building_tombst>(),"TOMB");
    location(allocate<df::abstract_building_dungeonst>(),"DUNGEON");
    location(allocate<df::abstract_building_mead_hallst>(),"MEAD_HALL");
    location(allocate<df::abstract_building_keepst>(),"KEEP");
    location(allocate<df::abstract_building_counting_housest>(),"COUNTING_HOUSE");
    // Test-process objects are reclaimed by process exit; no DF destructors can
    // invoke absent game virtuals. The executable and source live only in /tmp.
    df::global::world=nullptr;df::global::plotinfo=nullptr;
    std::cout<<"{\"passed\":true,\"assertions\":"<<checks<<",\"dwarfort_loaded\":false}"<<std::endl;
} catch(const std::exception& e) {std::cerr<<e.what()<<std::endl;return 1;}}
'''


def compile_offline(work, results):
    source, binary = work / 'offline.cpp', work / 'offline'
    source.write_text(OFFLINE_PROBE)
    command = ['g++', '-O2', '-std=c++20', '-DLINUX_BUILD', '-DUSE_FMTLIB',
               '-I'+str(ROOT/'include'), '-I'+str(ROOT/'src'),
               '-I'+str(ROOT/'reference/dfhack/library/include'), str(source),
               '-o', str(binary), str(p1.HACK/'hack/libdfhack.so'), '-lfmt', '-ldl',
               '-Wl,-rpath,'+str(p1.HACK/'hack')]
    checked(sandbox(work, work)+command)
    results['offline_matrix'] = json.loads(checked(sandbox(work, work)+[str(binary)]))
    print('offline matrix', results['offline_matrix'], flush=True)


SNAPSHOT_MODULE = r'''
#include "bridge/renderer_hook.h"
#include <lua.h>
#include <lauxlib.h>
#include <dlfcn.h>
#include <iomanip>
#include <sstream>
using namespace modern_ui;
extern "C" int phase4_probe(lua_State* L) {
    void* h=dlopen("hack/plugins/chronicle-ui.plug.so",RTLD_NOW|RTLD_NOLOAD);
    if(!h)return luaL_error(L,"chronicle-ui handle unavailable");
    auto sample=reinterpret_cast<BridgeStatus(*)()>(dlsym(h,"_ZN9modern_ui12bridgeStatusEv"));
    if(!sample){dlclose(h);return luaL_error(L,"bridgeStatus missing");}
    auto s=sample().snapshot;dlclose(h);std::ostringstream o;
    const auto coord=[&](WorldCoord p){o<<'['<<p.x<<','<<p.y<<','<<p.z<<']';};
    auto v=s.viewport;
    o<<"{\"viewport\":{\"x\":"<<v.window_x<<",\"y\":"<<v.window_y<<",\"z\":"<<v.window_z
     <<",\"zoom\":"<<v.viewport_zoom_factor<<",\"origin_x\":"<<v.origin_x<<",\"origin_y\":"<<v.origin_y
     <<",\"width\":"<<v.map_dim_x<<",\"height\":"<<v.map_dim_y<<"},\"piles\":[";
    bool first=true;if(s.overlay)for(const auto& p:s.overlay->stockpiles) {
        if(!first)o<<',';first=false;o<<"{\"id\":"<<p.building_id<<",\"total\":"<<p.total_tiles<<",\"occupied\":"<<p.occupied_tiles
         <<",\"isolated\":"<<(p.isolated_links_only_warning?"true":"false")<<",\"center\":";coord(p.center);
        o<<",\"spans\":[";for(size_t i=0;i<p.spans.size();++i){if(i)o<<',';const auto& r=p.spans[i];o<<'['<<r.y<<','<<r.x1<<','<<r.x2<<']';}o<<"]}";
    }
    o<<"],\"zones\":[";first=true;if(s.overlay)for(const auto& z:s.overlay->zones) {
        if(!first)o<<',';first=false;o<<"{\"id\":"<<z.building_id<<",\"total\":"<<z.total_tiles<<",\"hospital\":"<<(z.is_hospital?"true":"false")<<",\"center\":";coord(z.center);
        const auto& h=z.hospital;o<<",\"furniture\":["<<h.beds<<','<<h.tables<<','<<h.traction_benches<<','<<h.containers<<"],\"supplies\":[";
        const HospitalSupplyItem supplies[]={h.splints,h.thread,h.cloth,h.crutches,h.powder,h.buckets,h.soap};
        for(int i=0;i<7;++i){if(i)o<<',';o<<'['<<supplies[i].current<<','<<supplies[i].desired<<','<<supplies[i].unit_scale<<']';}o<<"]}";
    }
    o<<"],\"links\":[";first=true;if(s.overlay)for(const auto& e:s.overlay->links){
        if(!first)o<<',';first=false;o<<"{\"kind\":"<<int(e.kind)<<",\"from\":"<<e.from_id<<",\"to\":"<<e.to_id<<",\"a\":";coord(e.from_pos);o<<",\"b\":";coord(e.to_pos);o<<'}';}
    o<<"]}";lua_pushstring(L,o.str().c_str());return 1;
}
'''

# Decode glyph quads already submitted by the actual frontend to find visible
# labels. This observes immutable draw data on the SDL thread, never calls UI
# actions or changes the frontend. Synthetic mouse events still traverse the
# real shim, UI hit testing, command queue and native simulation executor.
UI_CAPTURE = r'''
#include "imgui_internal.h"
#include <map>
#include <tuple>
#include <iomanip>
static std::mutex ui_mutex;
static std::string ui_json="{}";
static void captureUi(SDL_Renderer* renderer) {
    void* h=dlopen("hack/plugins/chronicle-ui.plug.so",RTLD_NOW|RTLD_NOLOAD);
    Dl_info info{};auto sample=h?dlsym(h,"_ZN9modern_ui12bridgeStatusEv"):nullptr;
    ImGuiContext* g=nullptr;
    if(sample&&dladdr(sample,&info)) {
        // The frontend restores GImGui after each frame. Resolve its owned
        // context through exact DWARF offsets from this tested artifact.
        auto base=static_cast<char*>(info.dli_fbase);
        auto frontend=*reinterpret_cast<char**>(base+PHASE4_FRONTEND_ADDRESS);
        auto impl=frontend?*reinterpret_cast<char**>(frontend+PHASE4_IMPL_OFFSET):nullptr;
        if(impl)g=*reinterpret_cast<ImGuiContext**>(impl+PHASE4_CONTEXT_OFFSET);
    }
    if(!g){std::lock_guard<std::mutex> lock(ui_mutex);ui_json="{\"error\":\"frontend ImGui context unavailable\"}";if(h)dlclose(h);return;}
    std::map<std::tuple<float,float,float,float>,unsigned> glyphs;
    for(auto font:g->IO.Fonts->Fonts)for(const auto& glyph:font->Glyphs)
        if(glyph.Visible)glyphs[{glyph.U0,glyph.V0,glyph.U1,glyph.V1}]=glyph.Codepoint;
    std::ostringstream out;out<<"{\"labels\":[";bool first=true;
    const std::pair<std::u32string,const char*> labels[]={
        {U"图层","layers"},{U"断链储藏区","isolated"},{U"定位医院","hospital"},
        {U"储藏区","piles"},{U"区域/医院","zones"},{U"物流连线","links"},{U"关闭","close"}};
    for(auto window:g->Windows)if(window->WasActive&&!window->Hidden) {
        struct Letter{unsigned code;ImVec2 a,b;};std::vector<Letter> letters;
        const auto& v=window->DrawList->VtxBuffer;
        for(int i=0;i+3<v.Size;++i) {
            const auto& a=v[i];const auto& b=v[i+1];const auto& c=v[i+2];const auto& d=v[i+3];
            if(a.pos.y!=b.pos.y||b.pos.x!=c.pos.x||c.pos.y!=d.pos.y||a.pos.x!=d.pos.x||a.pos.x>=c.pos.x||a.pos.y>=c.pos.y)continue;
            auto it=glyphs.find({a.uv.x,a.uv.y,c.uv.x,c.uv.y});
            if(it!=glyphs.end()){letters.push_back({it->second,a.pos,c.pos});i+=3;}
        }
        for(const auto& [label,key]:labels)for(size_t i=0;i+label.size()<=letters.size();++i) {
            bool match=true;for(size_t j=0;j<label.size();++j)if(letters[i+j].code!=unsigned(label[j]))match=false;
            if(!match)continue;
            if(std::strcmp(key,"piles")==0&&i>0&&letters[i-1].code==U'链')continue;
            ImVec2 a=letters[i].a,b=letters[i].b;
            for(size_t j=1;j<label.size();++j){a.x=std::min(a.x,letters[i+j].a.x);a.y=std::min(a.y,letters[i+j].a.y);b.x=std::max(b.x,letters[i+j].b.x);b.y=std::max(b.y,letters[i+j].b.y);}
            if(!first)out<<',';first=false;int ax,ay,bx,by;
            SDL_RenderLogicalToWindow(renderer,a.x,a.y,&ax,&ay);SDL_RenderLogicalToWindow(renderer,b.x,b.y,&bx,&by);
            out<<"{\"key\":"<<std::quoted(key)<<",\"window\":"<<std::quoted(window->Name)<<",\"rect\":["<<ax<<','<<ay<<','<<bx<<','<<by<<"]}";
        }
    }
    out<<"],\"badges\":[";first=true;
    for(auto w:g->Windows)if(w->WasActive&&!w->Hidden&&std::strstr(w->Name,"##M5CrossZBadge_")==w->Name){
        if(!first)out<<',';first=false;int x,y,xx,yy;
        SDL_RenderLogicalToWindow(renderer,w->Pos.x,w->Pos.y,&x,&y);SDL_RenderLogicalToWindow(renderer,w->Pos.x+w->Size.x,w->Pos.y+w->Size.y,&xx,&yy);
        out<<'['<<x<<','<<y<<','<<xx<<','<<yy<<']';}
    out<<"]}";{std::lock_guard<std::mutex> lock(ui_mutex);ui_json=out.str();}dlclose(h);
}
'''
INPUT_MODULE = p3.INPUT_MODULE.replace('phase3', 'phase4').replace('P3_WORK', 'P4_WORK')
INPUT_MODULE = INPUT_MODULE.replace('struct CaptureProbe', UI_CAPTURE+'\nstruct CaptureProbe')
INPUT_MODULE = INPUT_MODULE.replace('if(capture_requested.exchange(false)) {',
    'if(capture_requested.exchange(false)) { captureUi(static_cast<SDL_Renderer*>(this->sdl_renderer));')
INPUT_MODULE = INPUT_MODULE.replace('    SDL_Event e{};', '''
    if(!std::strcmp(kind,"ui_read")){std::lock_guard<std::mutex> lock(ui_mutex);lua_pushstring(L,ui_json.c_str());return 1;}
    SDL_Event e{};''')


FIXTURE_LUA = r'''
local w=df.global.world;local p=df.global.plotinfo
df.global.pause_state=true
local u;for _,v in ipairs(w.units.active) do if dfhack.units.isCitizen(v) then u=v;break end end
assert(u);local z=u.pos.z;assert(z+3<w.map.z_count)
local ox,oy=40,40;assert(w.map.x_count>160 and w.map.y_count>160)
function phase4_floor(x,y,zz)
    local b=assert(dfhack.maps.ensureTileBlock(x,y,zz));b.tiletype[x%16][y%16]=df.tiletype.StoneFloor1
    b.designation[x%16][y%16].hidden=false;b.designation[x%16][y%16].flow_size=0
    b.occupancy[x%16][y%16].building=0
end
function phase4_build(t,x,y,zz,width,height)
    width=width or 1;height=height or 1
    for xx=x,x+width-1 do for yy=y,y+height-1 do phase4_floor(xx,yy,zz) end end
    local b,err=dfhack.buildings.constructBuilding{type=t,pos={x=x,y=y,z=zz},width=width,height=height,abstract=(t==df.building_type.Stockpile or t==df.building_type.Civzone),
        subtype=t==df.building_type.Trap and df.trap_type.TrackStop or nil}
    assert(b,err)
    if df.building_actual:is_instance(b) then
        for i=#b.jobs-1,0,-1 do dfhack.job.removeJob(b.jobs[i]) end
        b.construction_stage=b:getMaxBuildStage()
    end
    return b
end
function phase4_pile(x,y,zz,width,height)
    local b=phase4_build(df.building_type.Stockpile,x,y,zz,width or 3,height or 3)
    b.name='Phase4 '..b.id;b.settings.flags.food=true;return b
end
phase4_irregular=phase4_pile(ox,oy,z,7,7)
for yy=1,5 do for xx=1,5 do phase4_irregular.room.extents[xx+yy*7]=0 end end
phase4_isolated=phase4_pile(ox+40,oy,z);phase4_isolated.stockpile_flag.use_links_only=true
phase4_give=phase4_pile(ox+56,oy,z);phase4_give.stockpile_flag.use_links_only=true
phase4_take=phase4_pile(ox+72,oy,z);phase4_take.stockpile_flag.use_links_only=true
local route=df.hauling_route:new();route.id=p.hauling.next_id;p.hauling.next_id=route.id+1;route.name='Phase4 route'
p.hauling.routes:insert('#',route)
local function hauling(sp,give)
    local stop=df.hauling_stop:new();stop.id=#route.stops
    stop.pos={x=sp.centerx-2,y=sp.centery,z=z};route.stops:insert('#',stop)
    local link=df.route_stockpile_link:new();link.building_id=sp.id;link.mode.give=give;link.mode.take=not give
    stop.stockpiles:insert('#',link);sp.linked_stops:insert('#',stop)
end
hauling(phase4_give,true);hauling(phase4_take,false)
local function dump(x,y,zz,target_z,complete)
    local sp=phase4_pile(x+1,y,target_z,1,1);sp.stockpile_flag.use_links_only=true
    for level=target_z+1,zz do
        local block=assert(dfhack.maps.ensureTileBlock(x+1,y,level));block.tiletype[(x+1)%16][y%16]=df.tiletype.OpenSpace
        block.designation[(x+1)%16][y%16].hidden=false
    end
    local trap=phase4_build(df.building_type.Trap,x,y,zz)
    trap.track_stop_info.track_flags.use_dump=true;trap.track_stop_info.dump_x_shift=1;trap.track_stop_info.dump_y_shift=0
    if not complete then trap.construction_stage=0 end
    return sp,trap
end
phase4_same,phase4_same_stop=dump(ox+8,oy+8,z,z,true)
phase4_cross,phase4_cross_stop=dump(ox+16,oy+8,z+2,z,true)
phase4_unfinished,phase4_unfinished_stop=dump(ox+24,oy+8,z,z,false)
phase4_hole=phase4_pile(ox+32,oy+8,z);phase4_hole.stockpile_flag.use_links_only=true;phase4_hole.room.extents[4]=0
phase4_hole_stop=phase4_build(df.building_type.Trap,ox+30,oy+9,z)
phase4_hole_stop.track_stop_info.track_flags.use_dump=true;phase4_hole_stop.track_stop_info.dump_x_shift=3
local hospital=df.abstract_building_hospitalst:new();hospital.id=1000000
local site=dfhack.world.getCurrentSite();assert(site);site.buildings:insert('#',hospital)
phase4_hospital_a=phase4_build(df.building_type.Civzone,ox,oy+16,z,5,5)
phase4_hospital_b=phase4_build(df.building_type.Civzone,ox+6,oy+16,z,5,5)
for _,zone in ipairs{phase4_hospital_a,phase4_hospital_b} do
    zone.type=df.civzone_type.MeetingHall;zone.spec_sub_flag.active=true;zone.location_id=hospital.id
    hospital.contents.building_ids:insert('#',zone.id)
end
for i,t in ipairs{df.building_type.Bed,df.building_type.Table,df.building_type.TractionBench,df.building_type.Box,df.building_type.Cabinet} do
    local furniture=phase4_build(t,ox+i-1,oy+16,z)
    phase4_hospital_a.contained_buildings:insert('#',furniture)
    phase4_hospital_b.contained_buildings:insert('#',furniture)
end
local c=hospital.contents
c.count_splints=1;c.desired_splints=2;c.count_thread=14999;c.desired_thread=15000
c.count_cloth=10000;c.desired_cloth=10000;c.count_crutches=0;c.desired_crutches=2
c.count_powder=149;c.desired_powder=150;c.count_buckets=1;c.desired_buckets=1;c.count_soap=0;c.desired_soap=150
-- Native item creation indexes objects through the game's normal item service.
local created=0
for i=1,200 do
    local ids=dfhack.items.createItem(u,df.item_type.BOULDER,-1,0,0,false,1)
    assert(ids and #ids==1);local item=assert(ids[1])
    local pos={x=ox+(i%3),y=oy+math.floor(i/3)%3,z=z}
    assert(dfhack.items.moveToGround(item,pos));created=created+1
end
local large=0
for row=0,11 do for col=0,11 do phase4_pile(16+col*6,80+row*6,z,3,3);large=large+1 end end
phase4_z=z
print(require('json').encode({origin={ox,oy,z},irregular=phase4_irregular.id,isolated=phase4_isolated.id,give=phase4_give.id,take=phase4_take.id,
    same=phase4_same.id,cross=phase4_cross.id,cross_stop=phase4_cross_stop.id,unfinished=phase4_unfinished.id,hole=phase4_hole.id,
    hospitals={phase4_hospital_a.id,phase4_hospital_b.id},large_piles=large,ground_items=created}))
'''


def bitmap_pixels(path):
    import struct
    data = path.read_bytes()
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    require(bits in (24, 32), f'Unexpected BMP depth {bits}')
    stride = ((width*bits+31)//32)*4
    def pixel(x, y):
        require(0 <= x < width and 0 <= y < abs(height), f'Pixel outside framebuffer: {(x,y)}')
        row = abs(height)-1-y if height > 0 else y
        pos = offset+row*stride+x*(bits//8)
        return tuple(data[pos:pos+3])
    return pixel, hashlib.sha256(data).hexdigest()


def exercise(client, game, runtime, results):
    work = runtime.parents[2]
    def send(kind, *args):
        lua(client, 'phase4_input('+','.join(json.dumps(x) for x in (kind, *args))+')')
    def move(x, y):
        send('warp', int(x), int(y));send('motion', int(x), int(y));advance(client, game, count=3)
    def click(x, y):
        move(x, y);send('button', int(x), int(y), True);advance(client, game, count=3)
        send('button', int(x), int(y), False);advance(client, game, count=4)
    def capture():
        send('capture_arm');advance(client, game, count=3)
        return json.loads(lua(client, 'print(phase4_input("ui_read"))'))
    def click_label(key, window=None):
        ui = capture()
        labels = [v for v in ui['labels'] if v['key'] == key and (window is None or v['window'] == window)]
        require(len(labels) == 1, f'Visible {key} label ambiguous/missing: {ui}')
        x1,y1,x2,y2 = labels[0]['rect'];click((x1+x2)/2, (y1+y2)/2)
        return labels[0]
    def refresh():
        old = status(client)['overlay_generation']
        wait_for(game, 'fresh overlay snapshot', lambda: status(client)['overlay_generation'] > old)
        advance(client, game, count=3)
        return json.loads(lua(client, 'print(phase4_probe())'))
    def native():
        return json.loads(lua(client, "local c=df.global.cursor;local e=df.global.enabler;local g=df.global.gps;print(require('json').encode({x=df.global.window_x,y=df.global.window_y,z=df.global.window_z,cursor={c.x,c.y,c.z},left=e.mouse_lbut,down=e.mouse_lbut_down,tracking=e.tracking_on,mouse={g.precise_mouse_x,g.precise_mouse_y},focus=dfhack.gui.getCurFocus()[1]}))"))
    results['population'] = p2.populate(client)
    fixture = json.loads(lua(client, FIXTURE_LUA));results['fixture'] = fixture
    snap = refresh();results['spatial_snapshot'] = snap
    piles = {p['id']:p for p in snap['piles']}
    require(piles[fixture['irregular']]['total'] == 24 and piles[fixture['irregular']]['occupied'] == 5,
            f'Irregular ground occupancy mismatch: {piles[fixture["irregular"]]}')
    for name, isolated in [('isolated',True),('take',True),('give',False),('same',False),('cross',False),('unfinished',True),('hole',True)]:
        require(piles[fixture[name]]['isolated'] == isolated, f'Native {name} isolation mismatch')
    require(any(e['kind']==5 and e['from']==fixture['cross_stop'] and e['a'][2]-e['b'][2]==2 for e in snap['links']), 'Missing cross Z shaft dump')
    results['native_shaft_obstruction_checks'] = []
    for raised in (False, True):
        lua(client, """if not phase4_bridge then
            phase4_bridge=phase4_build(df.building_type.Bridge,57,48,phase4_z+1)
            local b=dfhack.maps.ensureTileBlock(57,48,phase4_z+1);b.tiletype[57%16][48%16]=df.tiletype.OpenSpace
        end
        phase4_bridge.gate_flags.raised="""+str(raised).lower()+"""
        dfhack.maps.getTileBlock(57,48,phase4_z+1).occupancy[57%16][48%16].building="""+('df.tile_building_occ.Passable' if raised else 'df.tile_building_occ.Floored'))
        blocked = refresh()
        bottom = next(p for p in blocked['piles'] if p['id']==fixture['cross'])
        require(bottom['isolated'] == (not raised), f'Bridge shaft isolation mismatch: {bottom}')
        results['native_shaft_obstruction_checks'].append({'raised':raised,'isolated':bottom['isolated'],'passed':True})
    hospitals = [z for z in snap['zones'] if z['id'] in fixture['hospitals']]
    require(len(hospitals)==2 and all(z['hospital'] and z['furniture']==[1,1,1,1] for z in hospitals), f'Native shared hospital furniture mismatch: {hospitals}')
    expected = [[1,2,1],[14999,15000,15000],[10000,10000,10000],[0,2,1],[149,150,150],[1,1,1],[0,150,150]]
    require(all(z['supplies']==expected for z in hospitals), 'Native hospital supply raw units mismatch')
    results['native_spatial_matrix_passed'] = True
    metrics = []
    for _ in range(15):
        refresh();metrics.append(status(client)['last_overlay_collect_us'])
    results['collector_performance'] = {'samples_us':metrics,'max_us':max(metrics),
        'median_us':sorted(metrics)[len(metrics)//2],'budget_us':500,'stockpiles':len(snap['piles']),
        'citizens':results['population']['count'],'budget_statistic':'median (normal collection; wall-clock outliers retained)','passed':sorted(metrics)[len(metrics)//2]<500}
    require(results['collector_performance']['median_us']<500, f'Normal overlay collector exceeded 500 us: {metrics}')
    z = fixture['origin'][2]
    lua(client, f'df.global.window_x=30;df.global.window_y=34;df.global.window_z={z}')
    refresh()
    results['layers_button'] = click_label('layers')
    require(any(v['key']=='isolated' for v in capture()['labels']), 'Topbar did not open spatial toolbar')
    # Each of the twelve combinations compares actual framebuffer pixels with
    # only the stockpile capsule toggled. The hole and outside border remain
    # unchanged, while valid interior pixels must visibly change.
    results['render_scale_matrix'] = []
    for scale in (1.0, 1.25, 1.5):
        rpc(client, 'chronicle-ui', ['scale',str(scale)])
        for zoom in (80,110,128,160):
            lua(client, f'df.global.gps.viewport_zoom_factor={zoom};df.global.gps.main_thread_requesting_reshape=true;df.global.gps.force_full_display_count=2;df.global.window_x=30;df.global.window_y=30;df.global.window_z={z}')
            advance(client,game,count=8);snap=refresh();v=snap['viewport']
            require(v['zoom']==zoom, f'Native renderer zoom mismatch {v}')
            move(950,750);capture()
            on, on_hash = bitmap_pixels(work/'capture.bmp')
            click_label('piles','##ModernUiSpatialBar');move(950,750);capture()
            off, off_hash = bitmap_pixels(work/'capture.bmp')
            samples=[]
            tile=zoom*32//128
            for dx,dy,valid in [(0,0,True),(1,0,True),(6,0,True),(0,1,True),(1,1,False),(5,1,False),(0,5,True),(6,5,True),(1,6,True)]:
                px=v['origin_x']+(zoom*32*(40+dx-v['x']))//128+tile//2
                py=v['origin_y']+(zoom*32*(40+dy-v['y']))//128+tile//2
                changed=on(px,py)!=off(px,py)
                require(changed==valid, f'Overlay pixel mismatch zoom={zoom} scale={scale} tile={(dx,dy)}: {on(px,py)} {off(px,py)}')
                samples.append({'world':[40+dx,40+dy,z],'pixel':[px,py],'on_bgr':on(px,py),'off_bgr':off(px,py),'changed':changed})
            results['render_scale_matrix'].append({'zoom':zoom,'ui_scale':scale,'viewport':v,
                'on_sha256':on_hash,'off_sha256':off_hash,'samples':samples,'passed':True})
            click_label('piles','##ModernUiSpatialBar')
            print('render scale',zoom,scale,'passed',flush=True)
    rpc(client,'chronicle-ui',['scale','1.0'])
    lua(client,f'df.global.gps.viewport_zoom_factor=128;df.global.gps.main_thread_requesting_reshape=true;df.global.window_x=30;df.global.window_y=34;df.global.window_z={z}')
    advance(client,game,count=8);snap=refresh()
    def check_focus(target,label):
        actual=native();v=json.loads(lua(client,'print(phase4_probe())'))['viewport']
        require(actual['cursor']==target and actual['z']==target[2],f'{label} cursor/Z mismatch: {actual} vs {target}')
        require(actual['x']<=target[0]<actual['x']+v['width'] and actual['y']<=target[1]<actual['y']+v['height'], f'{label} viewport did not reveal target')
        results.setdefault('navigation_checks',[]).append({'action':label,'target':target,'actual':actual,'passed':True})
    click_label('isolated','##ModernUiSpatialBar')
    isolated_targets=[p['center'] for p in snap['piles'] if p['isolated']]
    check_focus(isolated_targets[0],'isolated stockpile')
    click_label('hospital','##ModernUiSpatialBar');check_focus(hospitals[0]['center'],'hospital')
    # Bring the cross-Z source into view using native viewport fields; only
    # the subsequent badge click is credited with the cross-layer navigation.
    lua(client,f'df.global.window_x=46;df.global.window_y=40;df.global.window_z={z+2}')
    refresh();ui=capture();require(len(ui['badges'])==1,f'Cross-Z source badge mismatch: {ui}')
    a,b,c,d=ui['badges'][0];click((a+c)/2,(b+d)/2)
    edge=next(e for e in snap['links'] if e['kind']==5 and e['from']==fixture['cross_stop'])
    check_focus(edge['b'],'outgoing -> Z-2 badge')
    refresh();ui=capture();require(len(ui['badges'])==1,f'Cross-Z receiver badge mismatch: {ui}')
    a,b,c,d=ui['badges'][0];click((a+c)/2,(b+d)/2);check_focus(edge['a'],'incoming <- Z+2 badge')
    lua(client, """phase4_badge_source=phase4_pile(70,70,phase4_z+3,1,1)
        phase4_badge_a=phase4_pile(72,70,phase4_z+1,1,1)
        phase4_badge_b=phase4_pile(74,70,phase4_z+2,1,1)
        phase4_badge_source.links.give_to_pile:insert('#',phase4_badge_a)
        phase4_badge_source.links.give_to_pile:insert('#',phase4_badge_b)""")
    badge_snap=refresh()
    source=next(p for p in badge_snap['piles'] if p['center']==[70,70,z+3])
    targets=[e['b'] for e in badge_snap['links'] if e['from']==source['id']]
    # 1) Live HUD avoidance: at window_x=60, anchor_x=336 overlaps bottom-left SelectedCard,
    #    so both badges must shift above SelectedCard and remain independently clickable.
    hud_clicked=[];hud_rectangles=[]
    for index in range(2):
        lua(client,f'df.global.window_x=60;df.global.window_y=49;df.global.window_z={z+3};df.global.cursor.x={edge["a"][0]};df.global.cursor.y={edge["a"][1]};df.global.cursor.z={edge["a"][2]}')
        refresh();ui=capture();rects=sorted(ui['badges'])
        require(len(rects)==2,f'HUD-avoidance double badge mismatch: {ui}')
        a,b=rects
        require(min(a[2],b[2])<=max(a[0],b[0]) or min(a[3],b[3])<=max(a[1],b[1]),f'Overlapping HUD-avoidance badges: {rects}')
        require(max(r[3] for r in rects)<=640 and min(r[1] for r in rects)>=38,f'Badges collided with SelectedCard or top bar: {rects}')
        hud_rectangles=rects
        l,t,r,b=rects[index];click((l+r)/2,(t+b)/2)
        target=native()['cursor'];require(target in targets and target not in hud_clicked,f'Wrong HUD-avoidance badge target: {target}')
        check_focus(target,f'hud-avoidance badge {index}');hud_clicked.append(target)
    results['hud_avoidance_double_badges']={'rectangles':hud_rectangles,'targets':hud_clicked,'passed':True}
    # 2) Pure safe-bottom clamping: at window_x=52, anchor_x=592 is clear of SelectedCard
    #    and sits at safe_bottom=738, so badges stack upward near safe_bottom without overlap.
    clicked=[];rectangles=[]
    for index in range(2):
        lua(client,f'df.global.window_x=52;df.global.window_y=49;df.global.window_z={z+3};df.global.cursor.x=-30000;df.global.cursor.y=-30000;df.global.cursor.z=-30000')
        refresh();ui=capture();rects=sorted(ui['badges'])
        require(len(rects)==2,f'Double badge mismatch: {ui}')
        a,b=rects
        require(min(a[2],b[2])<=max(a[0],b[0]) or min(a[3],b[3])<=max(a[1],b[1]),f'Overlapping badges: {rects}')
        require(max(r[3] for r in rects)<=738 and max(r[3] for r in rects)>680,f'Badges not near safe bottom: {rects}')
        rectangles=rects
        l,t,r,b=rects[index];click((l+r)/2,(t+b)/2)
        target=native()['cursor'];require(target in targets and target not in clicked,f'Wrong double badge target: {target}')
        check_focus(target,f'bottom-edge badge {index}');clicked.append(target)
    results['bottom_edge_double_badges']={'rectangles':rectangles,'targets':clicked,'passed':True}
    # Held mouse state proves the event reached the base game's input loop.
    # Then release through the same SDL path and require original UI selection.
    lua(client,f'df.global.window_x=30;df.global.window_y=34;df.global.window_z={z}')
    refresh();move(950,750);snap=refresh();v=snap['viewport']
    px=v['origin_x']+(40-v['x'])*32+16;py=v['origin_y']+(40-v['y'])*32+16
    move(px,py);send('button',px,py,True);advance(client,game,count=4)
    held=native();require(held['down']!=0 and held['tracking']==1 and held['mouse'][0]>=0,f'Spatial color swallowed map mouse: {held}')
    send('button',px,py,False);advance(client,game,count=6);released=native()
    require(released['left']==0 and released['down']==0,'Map mouse release stuck')
    require(not status(client)['in_dwarfmode_default'],f'Original map click failed to open native stockpile interaction: {released}')
    results['map_click_passthrough']={'pixel':[px,py],'held':held,'released':released,'passed':True}
    lua(client,"require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'LEAVESCREEN')")
    advance(client,game,count=5)
    results['final_status']=status(client)


def remaining_scope_processes(unit):
    processes=[]
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit(): continue
        try:
            if unit+'.scope' in (proc/'cgroup').read_text():
                processes.append({'pid':int(proc.name),'command':(proc/'cmdline').read_bytes().replace(b'\0',b' ').decode(errors='replace')})
        except (FileNotFoundError,PermissionError,ProcessLookupError): pass
    return processes


def run_case(results, work, unit):
    runtime=work/'steamapps/common/Dwarf Fortress';runtime.parent.mkdir(parents=True)
    shutil.copytree(p1.GAME,runtime,symlinks=True)
    shutil.copytree(p1.HACK/'hack',runtime/'hack',symlinks=True)
    (work/'steamapps/workshop').symlink_to(p1.WORKSHOP,target_is_directory=True)
    for name in ('dfhooks_dfhack.ini','dfhack-config','hack/plugins','data/chronicle-ui','prefs','save'):
        require((runtime/name).resolve().is_relative_to(work),f'Writable path escapes sandbox: {name}')
    (runtime/'dfhooks_dfhack.ini').write_text('./hack/libdfhooks_dfhack.so\n')
    (runtime/'home').mkdir();(runtime/'prefs').mkdir(exist_ok=True)
    (runtime/'prefs/portable.txt').touch();(runtime/'prefs/world_gen.txt').write_text(p1.POCKET_WORLD)
    config=runtime/'dfhack-config';config.mkdir(exist_ok=True)
    for name in ('chronicle-ui.json','chronicle-ui-glossary.json','remote-server.json'): (config/name).unlink(missing_ok=True)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    (config/'remote-server.json').write_text(json.dumps({'allow_remote':False,'port':port})+'\n')
    results.update(rpc_port=port,systemd_unit=unit)
    results['install_output']=checked(sandbox(work,runtime)+['bash',str(ROOT/'scripts/install_mod.sh'),'--install','--game-dir',str(runtime),'--dfhack-dir',str(runtime),'--build-dir',str(ROOT/'build')])
    results['steam_mount_options']=checked(sandbox(work,runtime)+['findmnt','-T',str(p1.STEAM),'-n','-o','OPTIONS']).strip()
    require('ro' in results['steam_mount_options'].split(','),'Steam is writable in sandbox')
    results['artifact_sha256']={name:hashlib.sha256((ROOT/'build'/name).read_bytes()).hexdigest() for name in ('chronicle-ui.plug.so','libdfhooks_chronicle_ui.so')}
    flags=shlex.split(checked(['pkg-config','--cflags','--libs','sdl2']))
    common=['-std=c++20','-DLINUX_BUILD','-DUSE_FMTLIB','-I'+str(ROOT/'include'),'-I'+str(ROOT/'src'),
            '-I'+str(ROOT/'reference/dfhack/library/include'),'-I'+str(ROOT/'reference/dfhack/depends/lua/include')]
    import re
    debug=checked(['gdb','-nx','-batch','-quiet',str(ROOT/'build/chronicle-ui.plug.so'),
        '-ex',"p/x &'modern_ui::(anonymous namespace)::state'.frontend",
        '-ex',"p/x & (('modern_ui::UiFrontend'*)0)->impl_",
        '-ex',"p/x & (('modern_ui::UiFrontend::Impl'*)0)->imgui_ctx"])
    offsets=re.findall(r'= (0x[0-9a-f]+)',debug)
    require(len(offsets)==3,'Missing exact frontend DWARF offsets: '+debug)
    results['read_only_probe_offsets']=dict(zip(('frontend_address','impl_offset','context_offset'),offsets))
    defines=''.join('#define PHASE4_'+key+' '+value+'\n' for key,value in zip(('FRONTEND_ADDRESS','IMPL_OFFSET','CONTEXT_OFFSET'),offsets))
    source=work/'input.cpp';library=work/'input.so';source.write_text(defines+INPUT_MODULE)
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(library),
        *common,'-I'+str(ROOT/'third_party/imgui'),str(runtime/'hack/liblua53.so'),str(runtime/'hack/libdfhack.so'),'-lfmt','-ldl',*flags])
    source=work/'probe.cpp';probe=work/'probe.so';source.write_text(SNAPSHOT_MODULE)
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(probe),
        *common,str(runtime/'hack/liblua53.so'),'-ldl'])
    (work/'xdg').mkdir(mode=0o700);(work/'asound.conf').write_text('pcm.!default { type null }\n')
    session=work/'game-session.sh'
    session.write_text('''#!/bin/bash
set -u
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase4-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    ./dwarfort -gen 1 12345 POCKET > "$P4_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    echo "$attempt $code" >> "$P4_WORK/worldgen-attempts.log"
    cp "$P4_WORK/worldgen-$attempt.log" "$P4_WORK/worldgen.log"
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P4_WORK/worldgen.done"
./dwarfort
echo $? > "$P4_WORK/game.exit"
''');session.chmod(0o700)
    command=['systemd-run','--user','--scope','--quiet','--collect','--unit='+unit,'-p','MemoryMax=4G','-p','MemorySwapMax=512M',
        *sandbox(work,runtime),'/usr/bin/env','-u','DISPLAY','-u','WAYLAND_DISPLAY','-u','DBUS_SESSION_BUS_ADDRESS','-u','LD_PRELOAD','-u','LD_AUDIT',
        'HOME='+str(runtime/'home'),'XDG_CONFIG_HOME='+str(runtime/'home/.config'),'XDG_DATA_HOME='+str(runtime/'home/.local/share'),
        'XDG_CACHE_HOME='+str(runtime/'home/.cache'),'XDG_RUNTIME_DIR='+str(work/'xdg'),'WAYLAND_DISPLAY=phase4-private','QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11','SDL_RENDER_DRIVER=software','LIBGL_ALWAYS_SOFTWARE=1','SDL_AUDIODRIVER=dummy','ALSA_CONFIG_PATH='+str(work/'asound.conf'),
        'SteamAppId=975370','DFHACK_DISABLE_CONSOLE=1','DFHACK_PORT='+str(port),'P4_WORK='+str(work),
        'LD_LIBRARY_PATH='+':'.join(map(str,[runtime,runtime/'hack',Path('/usr/lib'),p1.STEAM_LIBS,p1.STEAM_LIBS.parents[2]/'lib/x86_64-linux-gnu'])),
        '/usr/bin/dbus-run-session','--','/usr/bin/kwin_wayland','--virtual','--xwayland','--no-lockscreen','--no-global-shortcuts','--no-kactivities',
        '--width','1280','--height','800','--socket','phase4-private','--exit-with-session','/bin/bash "'+str(session)+'"']
    results['launch_command']=command;game=None
    try:
        with (work/'game.log').open('w') as log: game=subprocess.Popen(command,stdin=subprocess.DEVNULL,start_new_session=True,stdout=log,stderr=subprocess.STDOUT)
        def connect():
            if not (work/'worldgen.done').exists(): return None
            try: return Client(port=port,timeout=120)
            except (OSError,ProtocolError): return None
        with wait_for(game,'Worldgen and RPC startup',connect,150) as client:
            results['verified_peer']=p1.verify_peer(client,runtime)
            wait_for(game,'Native plugin startup',lambda:status(client)['rendered_frames']>60,30)
            results['private_display']=json.loads(lua(client,"print(require('json').encode({display=os.getenv('DISPLAY'),wayland=os.getenv('WAYLAND_DISPLAY')}))"))
            require(results['private_display']['wayland']=='phase4-private' and results['private_display']['display'] not in (':0',':0.0'),'Not a private display')
            cgroup=lua(client,"local f=assert(io.open('/proc/self/cgroup'));print(f:read('*a'));f:close()")
            require(unit+'.scope' in cgroup and 'app-t3code' not in cgroup,'Game inherited agent cgroup')
            results['game_cgroup']=cgroup
            lua(client,f'phase4_input=assert(package.loadlib({json.dumps(str(library))},"phase4_e2e_input"));phase4_input("window_id");phase4_input("focus");phase4_input("capture_arm")')
            lua(client,f'phase4_probe=assert(package.loadlib({json.dumps(str(probe))},"phase4_probe"))')
            p2.embark(client,game,results)
            exercise(client,game,runtime,results)
        # This task does not test save/reload. Stop the disposable scope after
        # proving the last native frame is alive; do not navigate unrelated
        # title menus or mutate/save the synthetic fortress to exit.
        require(game.poll() is None,'Game exited before sandbox teardown')
        results['sandbox_teardown']={'method':'systemctl --user stop '+unit+'.scope',
            'game_alive_before_cleanup':True,'intentional_process_termination':True}
    finally:
        if game is not None:
            subprocess.run(['systemctl','--user','stop',unit+'.scope'],capture_output=True,timeout=20)
            results['scope_runner_exit_code']=game.wait(timeout=10)
        results['remaining_scope_processes']=remaining_scope_processes(unit)
        require(not results['remaining_scope_processes'],'Sandbox scope left live processes')
        results['worldgen_attempts']=(work/'worldgen-attempts.log').read_text().splitlines() if (work/'worldgen-attempts.log').exists() else []
        results['logs']={name:(work/name).read_text(errors='replace')[-4000:] for name in ('game.log','worldgen.log') if (work/name).exists()}
        for name in ('stderr.log','errorlog.txt'):
            if (runtime/name).exists():results['logs'][name]=(runtime/name).read_text(errors='replace')[-4000:]


def main():
    def interrupted(signum, _frame): raise InterruptedError(f'Received signal {signum}')
    signal.signal(signal.SIGTERM,interrupted)
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    require(subprocess.run(['pgrep','-x','dwarfort'],capture_output=True).returncode==1,'Existing game must exit before isolation test')
    free=shutil.disk_usage(ROOT/'build').free;temp_free=shutil.disk_usage('/tmp').free
    require(min(free,temp_free)>=4*1024**3,'Insufficient disk or /tmp headroom')
    results={'timestamp_utc':datetime.now(timezone.utc).isoformat(),'data_source':'隔离沙盒新生成 pocket world 要塞 + 实机大规模空间夹具',
        'environment':{'video_driver':'x11','renderer':'software','memory_max':'4G','memory_swap_max':'512M',
            'disk_free_bytes':free,'tmp_free_bytes':temp_free,'evidence_scope':'Native generated fortress; 250 citizens and large spatial fixtures; synthetic SDL events and real framebuffer readback on private KWin/Xwayland. No external player save, physical input or hardware GPU claim.'}}
    root=p1.STEAM/'steamapps';before=p1.snapshot(root);failure=None;work=None;started=time.monotonic()
    results['steam_snapshot_entries']=len(before)-1
    results['steam_snapshot_record_count']=len(before)  # Includes steamapps itself.
    try:
        with tempfile.TemporaryDirectory(prefix='phase4-e2e-',dir='/tmp') as temp:
            work=Path(temp);compile_offline(work,results);run_case(results,work,f'df-ui-phase4-e2e-{os.getpid()}')
    except BaseException as exc:
        failure=exc;results['error']={'type':type(exc).__name__,'message':str(exc)}
    finally:
        after=p1.snapshot(root);changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
        results['steam_changed_paths']=changed;results['steam_changed_count']=len(changed)
        results['remaining_dwarfort_processes']=subprocess.run(['pgrep','-ax','dwarfort'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_compositor_processes']=subprocess.run(['pgrep','-af','kwin_wayland.*phase4-private'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_process_count']=len(results['remaining_dwarfort_processes'])+len(results['remaining_compositor_processes'])+len(results.get('remaining_scope_processes',[]))
        results['temporary_directory_removed']=work is None or not work.exists()
        results['elapsed_seconds']=round(time.monotonic()-started,3)
        results['success']=failure is None and not changed and results['remaining_process_count']==0 and results['temporary_directory_removed']
        results['test_source_sha256']={str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in (Path(__file__),ROOT/'src/sim/phase4_spatial_overlay.cpp',ROOT/'src/bridge/viewport_projector.cpp',ROOT/'tests/backend_value_tests.cpp',ROOT/'src/ui/m5_spatial_overlay.cpp',ROOT/'tests/frontend_regression_tests.cpp')}
        RESULTS.write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps({k:results[k] for k in ('success','steam_snapshot_entries','steam_changed_count','remaining_process_count','temporary_directory_removed','elapsed_seconds')},ensure_ascii=False),flush=True)
    if failure: raise failure
    require(results['success'],'Cleanup or Steam integrity failed')


if __name__=='__main__':main()
