#!/usr/bin/env python3
"""Phase 3 real SDL/work-order/military/save-reload verification in a disposable sandbox.

Reuses Phase 1's read-only installation, pocket world and RPC/input helpers.
No installed Steam file is writable. All probes, saves and fixture citizens are
removed with the sandbox. This proves synthetic SDL software-rendered behavior,
not physical input or GPU performance. Run after the normal CMake build.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
from itertools import permutations
import hashlib
import json
import os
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
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase3_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for = p1.advance, p1.wait_for

# The input module only queues SDL events. Framebuffer capture and mouse warp
# execute in its render-thread interposer, never in RPC's CoreSuspender.
INPUT_MODULE = p1.INPUT_MODULE.replace('phase1', 'phase3')
INPUT_MODULE = INPUT_MODULE.replace(
    '} else if (!std::strcmp(kind, "motion")) {',
    '''} else if (!std::strcmp(kind, "wheel")) {
        e.type=SDL_MOUSEWHEEL;e.wheel.windowID=window_id;
        e.wheel.y=luaL_checkinteger(L,2);e.wheel.preciseY=e.wheel.y;
        e.wheel.x=luaL_optinteger(L,3,0);e.wheel.preciseX=e.wheel.x;
    } else if (!std::strcmp(kind, "motion")) {''')
INPUT_MODULE = INPUT_MODULE.replace('if(capture_requested.exchange(false)) {',r'if(capture_requested.exchange(false)) { auto r=static_cast<SDL_Renderer*>(this->sdl_renderer);int width,height;SDL_GetRendererOutputSize(r,&width,&height);auto surface=SDL_CreateRGBSurfaceWithFormat(0,width,height,32,SDL_PIXELFORMAT_ARGB8888);if(surface){SDL_RenderReadPixels(r,nullptr,SDL_PIXELFORMAT_ARGB8888,surface->pixels,surface->pitch);std::string path=std::string(std::getenv("P3_WORK"))+"/capture.bmp";SDL_SaveBMP(surface,path.c_str());SDL_FreeSurface(surface);}')


INPUT_MODULE = INPUT_MODULE.replace('static std::atomic<bool> capture_requested{false};',
    'static std::atomic<bool> capture_requested{false},capture_stop_requested{false},capture_stopped{false};')
INPUT_MODULE = INPUT_MODULE.replace('        INTERPOSE_NEXT(render)();',
    '        INTERPOSE_NEXT(render)();\n        if(capture_stop_requested.exchange(false)) { INTERPOSE_HOOK(CaptureProbe,render).remove();capture_stopped.store(true); }')
INPUT_MODULE = INPUT_MODULE.replace('    if (!std::strcmp(kind,"capture_arm")) {',
    '    if (!std::strcmp(kind,"capture_stop")) { capture_stop_requested.store(true);return 0; }\n    if (!std::strcmp(kind,"capture_stopped")) { lua_pushboolean(L,capture_stopped.load());return 1; }\n    if (!std::strcmp(kind,"capture_arm")) {')



def sandbox(work,runtime):
    # Bind the writable subtree AFTER replacing /tmp; otherwise tmpfs hides it.
    return ['bwrap','--ro-bind','/','/','--dev','/dev','--dev-bind','/dev/dri','/dev/dri','--proc','/proc',
            '--tmpfs','/tmp','--perms','1777','--dir','/tmp/.X11-unix','--bind',str(work),str(work),'--chdir',str(runtime)]

# The same zero-inventory ledger runs against synthetic buckets offline and an
# actual Stock(true) scan in the disposable fortress. Map/animal gathering jobs
# have no inventory reagent; every other accepted built-in must report one.
REAGENT_AUDIT = r'''
#include "sim/phase3_orders_military.cpp"
#include <stdexcept>
using namespace modern_ui;
int auditCrossReagents() {
    using I=df::item_type;using J=df::job_type;using M=df::builtin_mats;using P=df::plant_material_def;
    auto& w=*df::global::world;
    int checks=0;
    df::manager_order o;o.mat_type=-1;o.mat_index=-1;o.material_category.whole=0;
    Stock stock(false);
    const auto bucket=[](I type,int mt=-1,int mi=-1){return StockBucket{type,-1,mt,mi,true,false,1,15000,15000};};
    const auto test=[&](bool missing,const char* expected) {
        const auto reason=missingReagent(o,stock,true);
        if(reason.empty()==missing || (missing && reason.find(expected)==std::string::npos))
            throw std::runtime_error(std::string("cross reagent mismatch: ")+ENUM_KEY_STR(job_type,o.job_type)+" reason="+reason);
        ++checks;
    };
    auto* tool=w.raws.itemdefs.tools.at(0);const auto flags=tool->flags;
    for(int state=0;state<4;++state) {
        tool->flags.clear_all();
        if(state==0) tool->flags.set(df::tool_flags::UNIMPROVABLE);
        if(state==1) tool->flags.set(df::tool_flags::INCOMPLETE_ITEM);
        if(state==2) tool->flags.set(df::tool_flags::FURNITURE);
        for(int group=0;group<4;++group) {
            o.mat_type=-1;o.mat_index=-1;o.material_category.whole=0;o.specflag.whole=0;
            o.job_type=group<2 ? J::EncrustWithGems : group==2 ? J::StudWith : J::DecorateWith;
            if(group==0) o.specflag.encrust_flags.bits.furniture=true;
            if(group==1) o.specflag.encrust_flags.bits.finished_goods=true;
            auto target=bucket(I::TOOL);target.subtype=0;
            stock.buckets={bucket(group<2 ? I::SMALLGEM : group==2 ? I::BAR : I::CORPSEPIECE),target};
            test(state<2 || (group<2 && (group==0)!=(state==2)),group<2 ? "缺少可镶嵌目标" : "缺少可装饰目标");
        }
    }
    tool->flags=flags;
    auto* plant=w.raws.plants.all.at(0);const auto idx=plant->material_defs.idx;
    for(auto def:{P::extract_vial,P::extract_still_vial}) {
        plant->material_defs.idx.fill(-1);plant->material_defs.idx[def]=0;
        stock.buckets={bucket(I::PLANT,M::PLANT_1,0),bucket(I::FLASK,M::GLASS_GREEN)};
        for(auto job:{J::ProcessPlantsVial,J::ExtractFromPlants}) {
            o.job_type=job;o.specflag.whole=0;
            test((job==J::ProcessPlantsVial)!=(def==P::extract_vial),"缺少对应可加工植物");
        }
    }
    plant->material_defs.idx=idx;
    int pairs=0;
    for(size_t a=0;a<w.raws.inorganics.all.size();++a) {
        const auto& rp=w.raws.inorganics.all[a]->material.reaction_product;
        for(size_t i=0;i<std::min({rp.id.size(),rp.material.mat_type.size(),rp.material.mat_index.size()});++i) {
            if(!rp.id[i] || *rp.id[i]!="FIRED_MAT") continue;
            o.job_type=J::ConstructDoor;o.mat_type=rp.material.mat_type[i];o.mat_index=rp.material.mat_index[i];
            for(size_t b=0;b<w.raws.inorganics.all.size();++b) {
                const auto& other=w.raws.inorganics.all[b]->material.reaction_product;
                for(size_t k=0;k<std::min({other.id.size(),other.material.mat_type.size(),other.material.mat_index.size()});++k) {
                    if(!other.id[k] || *other.id[k]!="FIRED_MAT") continue;
                    stock.buckets={bucket(I::BOULDER,0,b)};
                    test(other.material.mat_type[k]!=o.mat_type || other.material.mat_index[k]!=o.mat_index,"缺少对应黏土原石");
                }
            }
            ++pairs;
        }
    }
    if(pairs<2) throw std::runtime_error("cross reagent audit needs two clay/ceramic pairs");
    return checks;
}
int auditEmptyStock(const Stock& stock) {
    using J=df::job_type;
    if(!stock.buckets.empty()) throw std::runtime_error("zero-stock audit requires an empty scan");
    int checked=0;
    const auto check=[&](df::manager_order& o,bool empty_allowed) {
        const bool missing=!missingReagent(o,stock,true).empty();
        if(missing==empty_allowed) throw std::runtime_error(std::string("zero-stock mismatch: ")+ENUM_KEY_STR(job_type,o.job_type)+" category="+std::to_string(o.material_category.whole)+" mat="+std::to_string(o.mat_type));
        ++checked;
    };
    const auto accepted=[](const auto& o) {
        for(int i=0;i<=df::enum_traits<df::workshop_type>::last_item_value;++i)
            if(compatible(o,{nullptr,nullptr,df::building_type::Workshop,i,-1,false})) return true;
        for(int i=0;i<=df::enum_traits<df::furnace_type>::last_item_value;++i)
            if(compatible(o,{nullptr,nullptr,df::building_type::Furnace,i,-1,false})) return true;
        return false;
    };
    for(int j=0;j<=df::enum_traits<J>::last_item_value;++j) {
        df::manager_order o;o.job_type=static_cast<J>(j);o.mat_type=-1;o.mat_index=-1;o.item_subtype=-1;o.material_category.whole=0;
        if(o.job_type==J::CustomReaction) continue;
        if(o.job_type!=J::MakeRawGlass && accepted(o))
            check(o,o.job_type==J::CatchLiveFish || o.job_type==J::CollectClay || o.job_type==J::ShearCreature);
        const auto cls=ENUM_ATTR(job_type,type,o.job_type);
        if(cls!=df::job_type_class::Manufacture && cls!=df::job_type_class::Improvement) continue;
        for(uint32_t bit=1;bit<=df::job_material_category::mask_yarn;bit<<=1) {
            if(bit==df::job_material_category::mask_plant || bit==df::job_material_category::mask_soap) continue;
            o.material_category.whole=bit;
            if(accepted(o)) check(o,false);
        }
        o.material_category.whole=0;
        for(auto mt:{df::builtin_mats::GLASS_GREEN,df::builtin_mats::GLASS_CLEAR,df::builtin_mats::GLASS_CRYSTAL}) {
            o.mat_type=mt;
            if(accepted(o)) check(o,false);
        }
    }
    std::set<uint32_t> material_kinds;
    for(size_t i=0;i<df::global::world->raws.inorganics.all.size();++i) {
        const auto& m=df::global::world->raws.inorganics.all[i]->material;
        uint32_t kind=m.flags.is_set(df::material_flags::IS_METAL) ? 1 : m.flags.is_set(df::material_flags::IS_CERAMIC) ? 2 :
            std::any_of(m.reaction_product.id.begin(),m.reaction_product.id.end(),[](auto id){return id && *id=="FIRED_MAT";}) ? 3 : 0;
        if(!kind || !material_kinds.insert(kind).second) continue;
        for(int j=0;j<=df::enum_traits<J>::last_item_value;++j) {
            df::manager_order o;o.job_type=static_cast<J>(j);o.mat_type=0;o.mat_index=i;o.item_subtype=-1;o.material_category.whole=0;
            const auto cls=ENUM_ATTR(job_type,type,o.job_type);
            if(o.job_type==J::CustomReaction || (cls!=df::job_type_class::Manufacture && cls!=df::job_type_class::Improvement)) continue;
            if(accepted(o)) check(o,false);
        }
    }
    return checked+auditCrossReagents();
}
'''

OFFLINE_REAGENT_PROBE = REAGENT_AUDIT + r'''
#include <iostream>
int main() {
    // Construct only the raws used by MaterialInfo; world construction would
    // require unrelated game-only vtables (e.g. job_handler).
    alignas(df::world) static std::byte world_storage[sizeof(df::world)]{};
    auto w=reinterpret_cast<df::world*>(world_storage);
    std::construct_at(&w->raws.inorganics.all);
    std::construct_at(&w->raws.itemdefs.tools);
    alignas(df::itemdef_toolst) static std::byte tool_storage[sizeof(df::itemdef_toolst)]{};
    auto tool=reinterpret_cast<df::itemdef_toolst*>(tool_storage);std::construct_at(&tool->flags);w->raws.itemdefs.tools.push_back(tool);
    std::construct_at(&w->raws.creatures.all);
    std::construct_at(&w->raws.plants.all);
    std::construct_at(&w->raws.reactions.reactions);
    std::construct_at(&w->entities.all);
    auto p=std::make_unique<df::plotinfost>();
    df::global::world=w;df::global::plotinfo=p.get();
    // Minimal raws provide actual MaterialInfo decoding without game virtuals.
    std::vector<std::unique_ptr<df::material>> materials;
    for(auto& m:w->raws.mat_table.builtin) {materials.push_back(std::make_unique<df::material>());m=materials.back().get();}
    for(auto mt:{df::builtin_mats::GLASS_GREEN,df::builtin_mats::GLASS_CLEAR,df::builtin_mats::GLASS_CRYSTAL}) w->raws.mat_table.builtin[mt]->flags.set(df::material_flags::IS_GLASS);
    Stock empty(false);int checks=0;
    const auto test=[&](df::manager_order& o,const Stock& stock,bool missing,bool magma=true) {
        const auto reason=missingReagent(o,stock,magma);
        if(reason.empty()==missing) throw std::runtime_error(std::string("bucket mismatch: ")+ENUM_KEY_STR(job_type,o.job_type)+" reason="+reason);
        ++checks;
    };
    const auto bucket=[](df::item_type type,int mt=-1,int mi=-1){return StockBucket{type,-1,mt,mi,true,false,1,15000,15000};};
    df::manager_order o;o.mat_type=-1;o.mat_index=-1;o.material_category.whole=0;
    Stock stock(false);
    for(auto job:{df::job_type::EngraveSlab,df::job_type::MeltMetalObject,df::job_type::ButcherAnimal,df::job_type::MakeTotem,df::job_type::SpinThread}) {
        o.job_type=job;
        auto b=bucket(job==df::job_type::EngraveSlab ? df::item_type::SLAB : df::item_type::CORPSEPIECE);
        if(job==df::job_type::EngraveSlab) b.engraved_slab=true;
        stock.buckets={b};test(o,stock,true);
        auto& supply=stock.buckets[0];
        if(job==df::job_type::EngraveSlab) {supply.engraved_slab=true;test(o,stock,true);supply.engraved_slab=false;}
        if(job==df::job_type::MeltMetalObject) supply.melt=true;
        if(job==df::job_type::ButcherAnimal) supply.unbutchered=true;
        if(job==df::job_type::MakeTotem) supply.skull=true;
        if(job==df::job_type::SpinThread) supply.spinnable=true;
        test(o,stock,false);
    }
    for(auto job:{df::job_type::MakePotashFromAsh,df::job_type::MakePotashFromLye}) {
        o.job_type=job;stock.buckets={bucket(job==df::job_type::MakePotashFromAsh ? df::item_type::BAR : df::item_type::LIQUID_MISC,job==df::job_type::MakePotashFromAsh ? df::builtin_mats::ASH : df::builtin_mats::LYE)};
        test(o,stock,false,false);
    }
    o.job_type=df::job_type::EncrustWithGems;o.specflag.encrust_flags.whole=0;o.specflag.encrust_flags.bits.ammo=true;
    stock.buckets={bucket(df::item_type::SMALLGEM)};test(o,stock,true);
    stock.buckets.push_back(bucket(df::item_type::DOOR));test(o,stock,true);
    stock.buckets.push_back(bucket(df::item_type::AMMO));test(o,stock,false);

    using I=df::item_type;using J=df::job_type;using F=df::material_flags;using M=df::builtin_mats;
    std::vector<std::unique_ptr<df::inorganic_raw>> raws;
    const auto raw=[&](std::initializer_list<F> flags) {
        auto r=std::make_unique<df::inorganic_raw>();int id=raws.size();
        for(auto f:flags) r->material.flags.set(f);
        w->raws.inorganics.all.push_back(r.get());raws.push_back(std::move(r));return id;
    };
    const int wood=raw({F::WOOD}),leather=raw({F::LEATHER}),cloth=raw({F::THREAD_PLANT}),yarn=raw({F::YARN}),other_yarn=raw({F::YARN});
    const int bone=raw({F::BONE}),sand=raw({}),crystal=raw({F::CRYSTAL_GLASSABLE}),dye=raw({F::IS_DYE}),metal=raw({F::IS_METAL}),clay=raw({}),ceramic=raw({F::IS_CERAMIC});
    const int clay_b=raw({}),ceramic_b=raw({F::IS_CERAMIC});
    raws[sand]->flags.set(df::inorganic_flags::SOIL_SAND);
    std::string fired="FIRED_MAT";auto& product=raws[clay]->material.reaction_product;
    product.id.push_back(&fired);product.material.mat_type.push_back(0);product.material.mat_index.push_back(ceramic);
    auto& product_b=raws[clay_b]->material.reaction_product;product_b.id.push_back(&fired);product_b.material.mat_type.push_back(0);product_b.material.mat_index.push_back(ceramic_b);
    const auto order=[&](J job,int mt=-1,int mi=-1){o.job_type=job;o.mat_type=mt;o.mat_index=mi;o.material_category.whole=0;o.specflag.whole=0;};
    // Every glass-furnace product consumes base glass ingredients. Cutting and
    // encrusting use their own early-return recipe and never require fuel.
    for(auto job:{J::MakeRawGlass,J::MakeWindow,J::ConstructDoor,J::MakeGoblet,J::ConstructChest,J::MakeFlask}) {
        for(auto mt:{M::GLASS_GREEN,M::GLASS_CLEAR,M::GLASS_CRYSTAL}) {
            order(job,mt);stock.buckets={bucket(I::ROUGH,mt)};test(o,stock,true);
            stock.buckets={mt==M::GLASS_CRYSTAL ? bucket(I::ROUGH,0,crystal) : bucket(I::POWDER_MISC,0,sand)};
            if(mt!=M::GLASS_GREEN) {test(o,stock,true);stock.buckets.push_back(bucket(I::BAR,M::PEARLASH));}
            test(o,stock,false);test(o,stock,true,false);
            stock.buckets.push_back(bucket(I::BAR,M::COAL));test(o,stock,false,false);
        }
    }
    order(J::CutGlass,M::GLASS_CLEAR);stock.buckets={bucket(I::ROUGH,M::GLASS_CLEAR)};test(o,stock,false,false);
    order(J::EncrustWithGlass);stock.buckets={bucket(I::SMALLGEM,0,bone),bucket(I::AMMO)};test(o,stock,true,false);
    stock.buckets[0]=bucket(I::SMALLGEM,M::GLASS_CLEAR);test(o,stock,false,false);
    order(J::WeaveCloth,0,yarn);stock.buckets={bucket(I::THREAD,0,other_yarn)};test(o,stock,true);
    stock.buckets[0].mat_index=yarn;test(o,stock,false);
    stock.buckets[0].min_dimension=14999;test(o,stock,true);
    for(auto [job,type,mat]:{std::tuple{J::ConstructBed,I::WOOD,wood},std::tuple{J::MakeBackpack,I::SKIN_TANNED,leather},std::tuple{J::MakeArmor,I::CLOTH,cloth},std::tuple{J::MakeCrafts,I::CORPSEPIECE,bone},std::tuple{J::SpinThread,I::CORPSEPIECE,yarn}}) {
        order(job,0,mat);stock.buckets={bucket(type,0,mat+1)};test(o,stock,true);
        stock.buckets[0].mat_index=mat;test(o,stock,false);
    }
    for(auto job:{J::StudWith,J::DecorateWith}) {
        order(job,0,job==J::StudWith ? metal : bone);
        stock.buckets={bucket(job==J::StudWith ? I::BAR : I::CORPSEPIECE,0,o.mat_index),bucket(I::BAR,M::COAL)};
        test(o,stock,true,false);stock.buckets.push_back(bucket(I::WEAPON));test(o,stock,false,false);
    }
    order(J::SewImage,0,leather);stock.buckets={bucket(I::SKIN_TANNED,0,leather)};test(o,stock,true);
    stock.buckets.push_back(bucket(I::BOX,0,leather));test(o,stock,false);
    stock.buckets[1].has_sewn_image=true;test(o,stock,true);
    stock.buckets[1].has_sewn_image=false;stock.buckets[1].empty=false;test(o,stock,true);
    order(J::CollectSand);stock.buckets={bucket(I::BOX,0,wood)};test(o,stock,true);
    stock.buckets[0].mat_index=cloth;test(o,stock,false);
    for(auto job:{J::ConstructCatapultParts,J::ConstructBallistaParts,J::ConstructBoltThrowerParts,J::AssembleSiegeAmmo,J::MakeBackpack,J::MakeQuiver}) {
        order(job);stock.buckets={bucket(job==J::MakeBackpack || job==J::MakeQuiver ? I::SKIN_TANNED : I::WOOD)};test(o,stock,false);
    }
    for(auto job:{J::MilkCreature,J::CatchLiveLandAnimal}) {
        order(job);stock.buckets={bucket(job==J::MilkCreature ? I::BUCKET : I::ANIMALTRAP)};test(o,stock,false);
        stock.buckets[0].empty=false;test(o,stock,true);
    }
    for(auto job:{J::DyeLeather,J::MixDye}) {
        order(job);stock.buckets={bucket(I::POWDER_MISC,0,dye)};test(o,stock,true);
        if(job==J::MixDye) {stock.buckets[0].count=2;test(o,stock,true);stock.buckets.push_back(bucket(I::BOX,0,cloth));}
        else stock.buckets.push_back(bucket(I::SKIN_TANNED,0,leather));
        test(o,stock,false);
    }
    for(auto mat:{clay,ceramic}) {
        order(J::ConstructDoor,0,mat);stock.buckets={bucket(I::BOULDER,0,ceramic)};test(o,stock,true);
        stock.buckets[0].mat_index=clay;test(o,stock,false);test(o,stock,true,false);
        stock.buckets.push_back(bucket(I::BAR,M::COAL));test(o,stock,false,false);
    }
    auto plant=std::make_unique<df::plant_raw>();auto plantmat=std::make_unique<df::material>();
    plant->material.push_back(plantmat.get());plant->material_defs.idx.fill(-1);w->raws.plants.all.push_back(plant.get());
    for(auto job:{J::MillPlants,J::ProcessPlants,J::ProcessPlantsBarrel,J::ProcessPlantsVial,J::ExtractFromPlants}) {
        order(job);stock.buckets={bucket(I::PLANT,M::PLANT_1,0)};test(o,stock,true);
        using P=df::plant_material_def;
        auto def=job==J::MillPlants ? P::mill : job==J::ProcessPlants ? P::thread : job==J::ProcessPlantsBarrel ? P::extract_barrel : job==J::ProcessPlantsVial ? P::extract_vial : P::extract_still_vial;
        plant->material_defs.idx[def]=0;
        if(job!=J::ProcessPlants) test(o,stock,true);
        if(job==J::MillPlants) stock.buckets.push_back(bucket(I::BOX,0,cloth));
        if(job==J::ProcessPlantsBarrel) {stock.buckets.push_back(bucket(I::BARREL));stock.buckets.back().food_storage=true;}
        if(job==J::ProcessPlantsVial || job==J::ExtractFromPlants) stock.buckets.push_back(bucket(I::FLASK,M::GLASS_GREEN));
        test(o,stock,false);plant->material_defs.idx[def]=-1;
    }
    auto creature=std::make_unique<df::creature_raw>();auto caste=std::make_unique<df::caste_raw>();
    creature->caste.push_back(caste.get());w->raws.creatures.all.push_back(creature.get());
    for(auto job:{J::ExtractFromRawFish,J::ExtractFromLandAnimal}) {
        order(job);stock.buckets={bucket(job==J::ExtractFromRawFish ? I::FISH_RAW : I::VERMIN,0,0),bucket(I::FLASK,M::GLASS_GREEN)};
        test(o,stock,true);caste->extracts.extract_mat.push_back(M::WATER);test(o,stock,false);
        caste->extracts.extract_mat.clear();stock.buckets[0].has_extract=true;test(o,stock,false);
        stock.buckets[1].empty=false;test(o,stock,true);
    }
    checks+=auditEmptyStock(empty);
    std::cout<<"{\"passed\":true,\"checks\":"<<checks<<"}"<<std::endl;
    df::global::world=nullptr;df::global::plotinfo=nullptr;
}
'''


# Temporary probe only reads production value snapshots. Commands are deferred
# through dfhack.timeout to the simulation callback, never the render thread.
PROBE_MODULE = REAGENT_AUDIT + r'''
#include "bridge/renderer_hook.h"
#include "sim/phase3_orders_military.h"
#include "ColorText.h"
#include "LuaTools.h"
#include "df/squad.h"
#include <lua.h>
#include <lauxlib.h>
#include <dlfcn.h>
#include <sstream>
#include <iomanip>
#include <iostream>
using namespace modern_ui;
extern "C" __attribute__((visibility("default"))) int phase3_probe(lua_State* L) {
    if(std::string(luaL_checkstring(L,1))=="reagent_audit") {
        try {Stock stock;lua_pushinteger(L,auditEmptyStock(stock));return 1;}
        catch(const std::exception& e){return luaL_error(L,"%s",e.what());}
    }
    void* handle=dlopen("hack/plugins/chronicle-ui.plug.so",RTLD_NOW|RTLD_NOLOAD);
    if(!handle) return luaL_error(L,"plugin handle unavailable: %s",dlerror());
    auto sample=reinterpret_cast<BridgeStatus(*)()>(dlsym(handle,"_ZN9modern_ui12bridgeStatusEv"));
    auto execute=reinterpret_cast<bool(*)(const UiCommand&,DFHack::color_ostream&)>(dlsym(handle,"_ZN9modern_ui20executePhase3CommandERKNS_9UiCommandERN6DFHack13color_ostreamE"));
    if(!sample||!execute) return luaL_error(L,"probe symbol lookup failed");
    const std::string action=luaL_checkstring(L,1);
    if(action=="squad_hash") {
        auto squad=df::squad::find(luaL_checkinteger(L,2));if(!squad)return luaL_error(L,"missing squad");
        const auto bytes=reinterpret_cast<const unsigned char*>(squad);uint64_t hash=14695981039346656037ull;
        for(size_t i=0;i<sizeof(*squad);++i){hash^=bytes[i];hash*=1099511628211ull;}
        auto str=std::to_string(hash);lua_pushstring(L,str.c_str());dlclose(handle);return 1;
    }
    if(action=="command") {
        UiCommand cmd;cmd.type=static_cast<CommandType>(luaL_checkinteger(L,2));
        cmd.squad_id=luaL_optinteger(L,3,-1);cmd.routine_idx=0;cmd.months_mask=0xfff;
        cmd.schedule_duty=ScheduleDutyType::Train;
        cmd.equip_unit_id=luaL_optinteger(L,4,-1);cmd.equip_slot_kind=luaL_optinteger(L,5,-1);
        DFHack::color_ostream_wrapper fallback(std::cout);
        auto stream=DFHack::Lua::GetOutput(L);bool ok=execute(cmd,stream?*stream:fallback);lua_pushboolean(L,ok);dlclose(handle);return 1;
    }
    auto s=sample().snapshot;std::ostringstream o;o<<"{\"orders\":[";bool first=true;
    if(s.orders) for(const auto& c:s.orders->orders) {
        if(!first)o<<',';first=false;
        o<<"{\"id\":"<<c.order_id<<",\"state\":"<<int(c.board_state)<<",\"blocker\":"<<int(c.blocker_kind)<<",\"reason\":"<<std::quoted(c.blocker_reason)<<",\"compatible\":[";
        for(size_t i=0;i<c.compatible_workshop_ids.size();++i){if(i)o<<',';o<<c.compatible_workshop_ids[i];}o<<"],\"current_stock\":[";
        for(size_t i=0;i<c.item_conditions.size();++i){if(i)o<<',';o<<c.item_conditions[i].current_stock;}o<<"]}";
    }
    o<<"],\"orders_collect_us\":"<<(s.orders?s.orders->last_orders_collect_us:0)<<",\"orders_generation\":"<<(s.orders?s.orders->orders_generation:0)<<",\"manager\":"<<(s.orders&&s.orders->has_appointed_manager?"true":"false")<<",\"office\":"<<(s.orders&&s.orders->manager_has_office?"true":"false")<<",\"squads\":[";first=true;
    if(s.military) for(const auto& q:s.military->squads) {
        if(!first)o<<',';first=false;o<<"{\"id\":"<<q.squad_id<<",\"craftable\":"<<q.craftable_missing_items<<",\"ammo_missing\":"<<q.ammo.total_missing<<",\"ammo_assigned\":"<<q.ammo.total_assigned<<",\"ammo_quota\":"<<q.ammo.total_quota<<",\"ammo_summary\":\""<<q.ammo.summary<<"\",\"ammo_craftable\":"<<(q.ammo.craftable?"true":"false")<<",\"slots\":[";
        bool row_first=true;for(const auto& row:q.soldiers) for(const auto& d:row.slots) {
            if(!row_first)o<<',';row_first=false;o<<"{\"unit\":"<<row.unit_id<<",\"slot\":"<<int(d.slot)<<",\"state\":"<<int(d.state)<<",\"required\":"<<d.required_count<<",\"missing\":"<<d.missing_count<<",\"assigned\":"<<d.assigned_count<<",\"worn\":"<<d.worn_count<<",\"summary\":"<<std::quoted(d.item_summary)<<",\"craftable\":"<<(d.craftable?"true":"false")<<",\"x\":"<<d.pending_item_pos.x<<",\"y\":"<<d.pending_item_pos.y<<",\"z\":"<<d.pending_item_pos.z<<"}";
        }o<<"]}";
    }o<<"]}";auto str=o.str();lua_pushlstring(L,str.data(),str.size());dlclose(handle);return 1;
}
'''

STATE_LUA = r'''
local w=df.global.world;local r={orders={},squads={},patrol_routes={},hauling_routes={}}
for _,v in ipairs(df.global.plotinfo.waypoints.routes) do table.insert(r.patrol_routes,{id=v.id,name=v.name,points=copyall(v.points)}) end
for _,v in ipairs(df.global.plotinfo.hauling.routes) do table.insert(r.hauling_routes,{id=v.id,name=v.name}) end
for _,o in ipairs(w.manager_orders.all) do
    local c={};for _,v in ipairs(o.item_conditions) do table.insert(c,{item=v.item_type,subtype=v.item_subtype,mat=v.mat_type,index=v.mat_index,compare=v.compare_type,value=v.compare_val,flags1=v.flags1.whole,flags2=v.flags2.whole,flags3=v.flags3.whole}) end
    local d={};for _,v in ipairs(o.order_conditions) do table.insert(d,{id=v.order_id,condition=v.condition,flags=v.flags.whole}) end
    local items={};if o.items then for _,v in ipairs(o.items.elements) do table.insert(items,{item=v.item_type,subtype=v.item_subtype,mat=v.mat_type,index=v.mat_index,quantity=v.quantity}) end end
    table.insert(r.orders,{items=items,id=o.id,job=o.job_type,subtype=o.item_subtype,mat=o.mat_type,index=o.mat_index,category=o.material_category.whole,reaction=o.reaction_name,race=o.specdata.race,
        total=o.amount_total,left=o.amount_left,frequency=o.frequency,workshop=o.workshop_id,max_workshops=o.max_workshops,conditions=c,dependencies=d})
end
for _,s in ipairs(w.squads.all) do if s.entity_id==df.global.plotinfo.group_id then
    local routines={};for _,rtn in ipairs(s.schedule.routine) do
        local months={};for _,m in ipairs(rtn.month) do
            local orders={};for _,o in ipairs(m.orders) do
                local v={type=tostring(o.order._type),year=o.order.year,year_tick=o.order.year_tick,min=o.min_count,positions={}}
                for _,p in ipairs(o.positions) do table.insert(v.positions,p) end
                if df.squad_order_defend_burrowsst:is_instance(o.order) then v.burrows={};for _,b in ipairs(o.order.burrows) do table.insert(v.burrows,b) end end
                if df.squad_order_patrol_routest:is_instance(o.order) then v.route=o.order.route_id end
                table.insert(orders,v)
            end
            local assignments={};for _,p in ipairs(m.order_assignments) do table.insert(assignments,p.assigned_order_idx) end
            table.insert(months,{name=m.name,uniform=m.uniform_mode,sleep=m.sleep_mode,orders=orders,assignments=assignments})
        end;table.insert(routines,months)
    end
    table.insert(r.squads,{id=s.id,entity=s.entity_id,routine=s.cur_routine_idx,schedule=routines})
end end
print(require('json').encode(r))
'''

def memory(client): return json.loads(lua(client, STATE_LUA))


def exercise_builtin_reagents(client, record, diagnostic_card, results):
    fixture=json.loads(lua(client,r'''
phase3_r12={items={},orders={},shops={},saved={},labors={}}
for _,i in ipairs(df.global.world.items.all) do phase3_r12.saved[i.id]=i.flags.forbid;i.flags.forbid=true end
for _,name in ipairs({'GLASSMAKER','POTASH_MAKING','ENCRUST_GEM','LEATHER','WEAVER','DISSECT_FISH','MILLER','SMELT','ENGRAVER','METAL_CRAFT','BONE_CARVE','POTTERY','HERBALIST','PROCESS_PLANT'}) do
 assert(df.unit_labor[name]);phase3_r12.labors[name]=phase3_u.status.labors[name];phase3_u.status.labors[name]=true
end
function phase3_r12_item(kind,token,dimension)
 local m=assert(dfhack.matinfo.find(token));local subtype=-1
 if kind=='TOOL' then subtype=0 end
 if kind=='AMMO' then subtype=df.historical_entity.find(df.global.plotinfo.civ_id).resources.ammo_type[0] end
 local i=assert(dfhack.items.createItem(phase3_u,df.item_type[kind],subtype,m.type,m.index,kind=='LIQUID_MISC',1)[1])
 assert(i:getType()==df.item_type[kind],kind..' produced '..df.item_type[i:getType()])
 if kind=='FISH_RAW' then i.race=m.index;i.caste=0 end
 if kind=='LIQUID_MISC' then
  local bucket=phase3_r12_item('BUCKET','PLANT:OAK:WOOD')
  -- Match DFHack createitem's staging before moving an unplaced item.
  i.flags.removed=true;assert(dfhack.items.moveToContainer(i,bucket))
 else assert(dfhack.items.moveToGround(i,phase3_floor(1))) end
 if dimension then i.dimension=dimension end
 table.insert(phase3_r12.items,i);return i
end
function phase3_r12_order(job,type,subtype,token)
 local b=phase3_shop(df.building_type[type],df[type=='Furnace' and 'furnace_type' or 'workshop_type'][subtype]);table.insert(phase3_r12.shops,b)
 local o=phase3_order(df.job_type[job]);o.workshop_id=b.id
 if token then local m=assert(dfhack.matinfo.find(token));o.mat_type=m.type;o.mat_index=m.index end
 table.insert(phase3_r12.orders,o);return o
end
phase3_r12_glass=phase3_r12_order('ConstructDoor','Furnace','MagmaGlassFurnace','GLASS_CLEAR')
print(require('json').encode({glass=phase3_r12_glass.id}))
'''))
    evidence={}
    def check(label, oid, queued=False):
        card=diagnostic_card(record('round12_'+label),oid)
        if (card['state'],card['blocker'])!=((3,0) if queued else (2,6)):
            results['round12_failure_items']=json.loads(lua(client,r'''
local r={};for _,i in ipairs(phase3_r12.items) do
 table.insert(r,{id=i.id,type=df.item_type[i:getType()],mat=i:getMaterial(),index=i:getMaterialIndex(),stack=i:getStackSize(),flags=i.flags.whole,
 flags2=i.flags2.whole,container=dfhack.items.getContainer(i) and dfhack.items.getContainer(i).id or -1,x=i.pos.x,y=i.pos.y,z=i.pos.z})
end;print(require('json').encode(r))
'''))
        require((card['state'],card['blocker'])==((3,0) if queued else (2,6)),str(card))
        evidence[label]=card
        return card
    def create_order(job, kind, shop, token=None, extra=''):
        material='nil' if token is None else json.dumps(token)
        return int(lua(client,f"phase3_r12_o=phase3_r12_order('{job}','{kind}','{shop}',{material});{extra};print(phase3_r12_o.id)"))
    def isolate():
        lua(client,r'''
for _,i in ipairs(phase3_r12.items) do i.flags.forbid=true end
for _,o in ipairs(phase3_r12.orders) do o.amount_left=0 end
for _,b in ipairs(phase3_r12.shops) do b.construction_stage=0;assert(dfhack.buildings.deconstruct(b)) end
phase3_r12.shops={}
''')
    # Check the actual scan before creating any supply.
    evidence['zero_stock_checks']=int(lua(client,"print(phase3_probe('reagent_audit'))"))
    lua(client,"phase3_r12_item('ROUGH','GLASS_CLEAR')")
    check('clear_glass_rough_only',fixture['glass'])
    lua(client,r'''
local sand
for _,m in ipairs(df.global.world.raws.inorganics.all) do if m.flags.SOIL_SAND then sand='INORGANIC:'..m.id;break end end
assert(sand);phase3_r12_sand=phase3_r12_item('POWDER_MISC',sand)
local bag=phase3_r12_item('BOX','CREATURE:COW:LEATHER');assert(dfhack.items.moveToContainer(phase3_r12_sand,bag))
phase3_r12_pearlash=phase3_r12_item('BAR','PEARLASH')
''')
    check('clear_glass_sand_pearlash',fixture['glass'],True)
    lua(client,'phase3_r12_pearlash.flags.forbid=true')
    check('clear_glass_missing_pearlash',fixture['glass'])
    lua(client,r'''
phase3_r12_pearlash.flags.forbid=false;phase3_r12_sand.flags.forbid=true
phase3_r12_glass.mat_type=df.builtin_mats.GLASS_CRYSTAL
local token
for _,m in ipairs(df.global.world.raws.inorganics.all) do if m.material.flags.CRYSTAL_GLASSABLE then token='INORGANIC:'..m.id;break end end
assert(token);phase3_r12_item('ROUGH',token)
''')
    check('crystal_glass_rough_pearlash',fixture['glass'],True)
    isolate()
    for job,kind,token in (('MakePotashFromAsh','BAR','ASH'),('MakePotashFromLye','LIQUID_MISC','LYE')):
        oid=create_order(job,'Workshop','Ashery')
        lua(client,f"phase3_r12_source=phase3_r12_item('{kind}','{token}')")
        check(job+'_zero_coal',oid,True)
        lua(client,'phase3_r12_source.flags.forbid=true')
        check(job+'_source_forbidden',oid)
        isolate()
    oid=create_order('EncrustWithGems','Workshop','Jewelers','INORGANIC:AMETHYST',
                     'phase3_r12_o.specflag.encrust_flags.whole=0;phase3_r12_o.specflag.encrust_flags.ammo=true')
    lua(client,"phase3_r12_item('SMALLGEM','INORGANIC:AMETHYST')")
    check('encrust_gem_only',oid)
    lua(client,"phase3_r12_item('DOOR','INORGANIC:GRANITE')")
    check('encrust_wrong_target_group',oid)
    lua(client,"phase3_r12_item('AMMO','INORGANIC:IRON')")
    check('encrust_ammo_supplied',oid,True)
    isolate()
    # Round 13: real Stock scans with one controlled target and native raws.
    lua(client,"phase3_r13_tool=df.global.world.raws.itemdefs.tools[0];phase3_r13_flags={};for _,f in ipairs({'UNIMPROVABLE','INCOMPLETE_ITEM','FURNITURE'}) do phase3_r13_flags[f]=phase3_r13_tool.flags[f] end")
    for state in ('UNIMPROVABLE','INCOMPLETE_ITEM','FURNITURE','finished'):
        for job,group,shop,token in (
            ('EncrustWithGems','furniture','Jewelers','INORGANIC:AMETHYST'),
            ('EncrustWithGems','finished_goods','Jewelers','INORGANIC:AMETHYST'),
            ('StudWith',None,'MetalsmithsForge','INORGANIC:IRON'),
            ('DecorateWith',None,'MetalsmithsForge','INORGANIC:IRON')):
            oid=create_order(job,'Workshop',shop,token)
            lua(client,"for _,f in ipairs({'UNIMPROVABLE','INCOMPLETE_ITEM','FURNITURE'}) do phase3_r13_tool.flags[f]=false end;"+(f"phase3_r13_tool.flags.{state}=true" if state!='finished' else ''))
            if group:
                lua(client,f"phase3_r12_o.specflag.encrust_flags.whole=0;phase3_r12_o.specflag.encrust_flags.{group}=true;phase3_r12_item('SMALLGEM','INORGANIC:AMETHYST')")
            else:
                lua(client,f"phase3_r12_item('BAR','{token}');phase3_r12_item('BAR','COAL')")
            lua(client,"phase3_r12_item('TOOL','INORGANIC:IRON')")
            check('r13_tool_'+state+'_'+job+'_'+str(group),oid,
                  state in ('FURNITURE','finished') and (group is None or (group=='furniture')==(state=='FURNITURE')))
            isolate()
    lua(client,'for f,v in pairs(phase3_r13_flags) do phase3_r13_tool.flags[f]=v end')
    for ceramic,clay in (('EARTHENWARE','CLAY'),('STONEWARE','FIRE_CLAY'),('PORCELAIN','KAOLINITE')):
        oid=create_order('ConstructDoor','Furnace','MagmaKiln','INORGANIC:CERAMIC_'+ceramic)
        wrong='KAOLINITE' if clay!='KAOLINITE' else 'CLAY'
        lua(client,f"phase3_r12_item('BOULDER','INORGANIC:{wrong}')")
        check('r13_'+ceramic+'_wrong_clay',oid)
        lua(client,f"phase3_r12_item('BOULDER','INORGANIC:{clay}')")
        check('r13_'+ceramic+'_matching_clay',oid,True)
        isolate()
    lua(client,"phase3_r13_plant=df.global.world.raws.plants.all[0];phase3_r13_vial=phase3_r13_plant.material_defs.idx.extract_vial;phase3_r13_still=phase3_r13_plant.material_defs.idx.extract_still_vial")
    for extract in ('extract_vial','extract_still_vial'):
        for job,shop in (('ProcessPlantsVial','Farmers'),('ExtractFromPlants','Still')):
            oid=create_order(job,'Workshop',shop)
            lua(client,f"phase3_r13_plant.material_defs.idx.extract_vial=-1;phase3_r13_plant.material_defs.idx.extract_still_vial=-1;phase3_r13_plant.material_defs.idx.{extract}=0;phase3_r12_item('PLANT','PLANT:'..phase3_r13_plant.id..':'..phase3_r13_plant.material[0].id);phase3_r12_item('FLASK','GLASS_GREEN')")
            check('r13_'+extract+'_'+job,oid,(job=='ProcessPlantsVial')==(extract=='extract_vial'))
            isolate()
    # Correct supplies must not make the other workshop compatible.
    for job,wrong_shop,extract in (('ProcessPlantsVial','Still','extract_vial'),
                                   ('ExtractFromPlants','Farmers','extract_still_vial')):
        oid=create_order(job,'Workshop',wrong_shop)
        shop_id=int(lua(client,'print(phase3_r12_o.workshop_id)'))
        lua(client,f"phase3_r13_plant.material_defs.idx.extract_vial=-1;phase3_r13_plant.material_defs.idx.extract_still_vial=-1;phase3_r13_plant.material_defs.idx.{extract}=0;phase3_r12_item('PLANT','PLANT:'..phase3_r13_plant.id..':'..phase3_r13_plant.material[0].id);phase3_r12_item('FLASK','GLASS_GREEN')")
        card=diagnostic_card(record('round14_'+job+'_wrong_workshop'),oid)
        require((card['state'],card['blocker'])==(2,2),str(card))
        require(shop_id not in card['compatible'],str(card))
        evidence['r14_'+job+'_wrong_workshop']=card
        isolate()
    lua(client,'phase3_r13_plant.material_defs.idx.extract_vial=phase3_r13_vial;phase3_r13_plant.material_defs.idx.extract_still_vial=phase3_r13_still')
    oid=create_order('SewImage','Workshop','Leatherworks','CREATURE:COW:LEATHER')
    lua(client,"phase3_r12_item('SKIN_TANNED','CREATURE:COW:LEATHER')")
    check('sew_leather_only',oid)
    lua(client,"phase3_r12_target=phase3_r12_item('BOX','CREATURE:COW:LEATHER')")
    check('sew_empty_leather_bag',oid,True)
    lua(client,"phase3_r12_improvement=df.itemimprovement_sewn_imagest:new();phase3_r12_target.improvements:insert('#',phase3_r12_improvement)")
    check('sew_already_sewn',oid)
    lua(client,'phase3_r12_target.improvements:erase(#phase3_r12_target.improvements-1);phase3_r12_improvement:delete()')
    check('sew_image_removed',oid,True)
    isolate()
    oid=create_order('WeaveCloth','Workshop','Loom','CREATURE:SHEEP:HAIR')
    lua(client,"phase3_r12_item('THREAD','CREATURE:LLAMA:HAIR',15000)")
    check('weave_wrong_species_yarn',oid)
    lua(client,"phase3_r12_yarn=phase3_r12_item('THREAD','CREATURE:SHEEP:HAIR',14999)")
    check('weave_short_matching_yarn',oid)
    lua(client,'phase3_r12_yarn.dimension=15000')
    check('weave_matching_species_yarn',oid,True)
    isolate()
    oid=create_order('ExtractFromRawFish','Workshop','Fishery')
    check('extract_fish_empty',oid)
    lua(client,r'''
phase3_r12_fish=phase3_r12_item('FISH_RAW','CREATURE:FISH_CARP:MUSCLE')
phase3_r12_fish_caste=df.creature_raw.find(phase3_r12_fish.race).caste[phase3_r12_fish.caste]
assert(#phase3_r12_fish_caste.extracts.extract_mat==0 and #phase3_r12_fish_caste.extracts.extract_matidx==0)
''')
    check('extract_fish_without_vial',oid)
    lua(client,"phase3_r12_item('FLASK','GLASS_GREEN')")
    check('extract_fish_without_extract',oid)
    # Vanilla fish have no EXTRACT token. Add a transient native extract raw,
    # then remove it before saving, to exercise the real fish scan in both states.
    lua(client,r'''
local m=assert(dfhack.matinfo.find('CREATURE:SPIDER_CAVE:VENOM'))
phase3_r12_fish_caste.extracts.extract_mat:insert('#',m.type)
phase3_r12_fish_caste.extracts.extract_matidx:insert('#',m.index)
''')
    check('extract_fish_complete',oid,True)
    lua(client,"phase3_r12_fish_caste.extracts.extract_mat:erase(0);phase3_r12_fish_caste.extracts.extract_matidx:erase(0)")
    isolate()
    oid=create_order('MillPlants','Workshop','Quern')
    check('mill_plants_empty',oid)
    lua(client,"phase3_r12_item('PLANT','PLANT:GRASS_WHEAT_CAVE:STRUCTURAL')")
    check('mill_plants_without_bag',oid)
    lua(client,"phase3_r12_item('BOX','CREATURE:COW:LEATHER')")
    check('mill_plants_complete',oid,True)
    isolate()
    oid=create_order('MeltMetalObject','Furnace','MagmaSmelter')
    check('melt_empty',oid)
    lua(client,"phase3_r12_melt=phase3_r12_item('DOOR','INORGANIC:IRON')")
    check('melt_unmarked_metal',oid)
    lua(client,'phase3_r12_melt.flags.melt=true')
    check('melt_marked_metal',oid,True)
    isolate()
    oid=create_order('EngraveSlab','Workshop','Craftsdwarfs')
    lua(client,"phase3_r12_slab=phase3_r12_item('SLAB','INORGANIC:GRANITE');phase3_r12_slab.engraving_type=df.slab_engraving_type.Memorial")
    check('engrave_already_engraved',oid)
    lua(client,'phase3_r12_slab.engraving_type=df.slab_engraving_type.Slab')
    check('engrave_blank_slab',oid,True)
    lua(client,r'''
for _,i in ipairs(phase3_r12.items) do assert(dfhack.items.remove(i)) end
local orders=df.global.world.manager_orders.all
for _,o in ipairs(phase3_r12.orders) do
 for n=#orders-1,0,-1 do if orders[n].id==o.id then orders:erase(n);break end end
 o:delete()
end
for _,b in ipairs(phase3_r12.shops) do b.construction_stage=0;assert(dfhack.buildings.deconstruct(b)) end
for name,value in pairs(phase3_r12.labors) do phase3_u.status.labors[name]=value end
for _,i in ipairs(df.global.world.items.all) do if phase3_r12.saved[i.id]~=nil then i.flags.forbid=phase3_r12.saved[i.id] end end
phase3_r12=nil
''')
    evidence.update(passed=True,fixtures_restored=True)
    results['round12_builtin_reagents']=evidence


def exercise(client, game, runtime, results):
    def send(kind,*args): lua(client,'phase3_input('+','.join(json.dumps(x) for x in (kind,*args))+')')
    def move(x,y):
        send('warp',int(x),int(y));send('motion',int(x),int(y));advance(client,game,count=3)
    def click(x,y):
        move(x,y);send('button',int(x),int(y),True);advance(client,game,count=3)
        send('button',int(x),int(y),False);advance(client,game,count=4)
    def key(name):
        send('key',name,True);advance(client,game,count=2);send('key',name,False);advance(client,game,count=3)
    def refresh():
        old=status(client)['orders_generation'];wait_for(game,'fresh phase3 snapshot',lambda:status(client)['orders_generation']>old)
        advance(client,game,count=3)
    def probe():
        value=json.loads(lua(client,"print(phase3_probe('snapshot'))"))
        for order in value['orders']:
            order['board_state']=('Unvalidated','WaitingCondition','Blocked','Queued','Executing')[order['state']]
            order['blocker_kind']=('None','MissingManager','MissingWorkshop','WorkshopProfileBlocked','NoAssignedLaborer','JobsSuspended','MissingReagent')[order['blocker']]
        for squad in value['squads']:
            for slot in squad['slots']:
                slot['state_name']=('Unspecified','Equipped','AssignedPending','Missing')[slot['state']]
        return value
    def record(label):
        refresh();send('capture_arm');advance(client,game,count=2);value=probe();results.setdefault('snapshots',{})[label]=value
        results.setdefault('framebuffer_sha256',{})[label]=hashlib.sha256((runtime.parents[2]/'capture.bmp').read_bytes()).hexdigest()
        print(label,{'orders':len(value['orders']),'squads':len(value['squads']),'craftable':[s['craftable'] for s in value['squads']]},flush=True);return value
    results['fixture_method']='Native DFHack constructors and real DF structures inside paused disposable fortress; validation flags explicitly staged to isolate collector diagnoses.'
    setup=json.loads(lua(client,r'''
phase3_u=nil
for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) and not dfhack.units.isChild(u) then phase3_u=u;break end end
assert(phase3_u)
local w=df.global.world;local p=df.global.plotinfo;local e=df.historical_entity.find(p.group_id)
phase3_manager_assignment=nil;phase3_captain_assignment=nil
for _,a in ipairs(e.positions.assignments) do
    for _,pos in ipairs(e.positions.own) do if a.position_id==pos.id then
        if pos.responsibilities.MANAGE_PRODUCTION then phase3_manager_assignment=a;a.histfig=-1 end
        if pos.squad_size>0 and a.squad_id==-1 and not phase3_captain_assignment then phase3_captain_assignment=a end
    end end
end
assert(phase3_manager_assignment);assert(phase3_captain_assignment)
function phase3_floor(width)
    for dx=-18,18 do for dy=-18,18 do
        local pos={x=phase3_u.pos.x+dx,y=phase3_u.pos.y+dy,z=phase3_u.pos.z};local ok=true
        for x=pos.x,pos.x+width-1 do for y=pos.y,pos.y+width-1 do
            local tt=dfhack.maps.getTileType(x,y,pos.z);local block=dfhack.maps.getTileBlock(x,y,pos.z)
            if not tt or not block or df.tiletype.attrs[tt].shape~=df.tiletype_shape.FLOOR or block.occupancy[x%16][y%16].building~=0 then ok=false end
        end end
        if ok then return pos end
    end end;error('no free floor')
end
function phase3_shop(type,subtype)
    local b,err=dfhack.buildings.constructBuilding{pos=phase3_floor(3),type=type,subtype=subtype}
    assert(b,err);for i=#b.jobs-1,0,-1 do dfhack.job.removeJob(b.jobs[i]) end
    b.construction_stage=b:getMaxBuildStage();return b
end
print(require('json').encode({citizen=phase3_u.id,manager_assignment=phase3_manager_assignment.id,captain_assignment=phase3_captain_assignment.id}))
'''))
    results['fixture']=setup
    # SDL coordinates use the verified 1280x800 CJK layout. Every action below
    # checks the resulting native memory, so a missed click fails the test.
    click(593,18) # 工单
    click(180,137) # quick template selector
    # Select wooden beds (fourth template).
    click(190,227)
    click(697,137)
    initial=record('missing_manager')
    require(len(initial['orders'])==1 and initial['orders'][0]['state']==0 and initial['orders'][0]['blocker']==1,str(initial))
    oid=initial['orders'][0]['id']
    lua(client,r'''
phase3_manager_assignment.histfig=phase3_u.hist_figure_id
local office,err=dfhack.buildings.constructBuilding{pos=phase3_floor(1),type=df.building_type.Civzone,abstract=true,width=1,height=1,
    fields={type=df.civzone_type.Office,assigned_unit_id=phase3_u.id}}
assert(office,err)
phase3_o=df.global.world.manager_orders.all[0];phase3_o.status.validated=true;phase3_o.status.active=true
''')
    value=record('missing_workshop');require(value['manager'] and value['office'] and value['orders'][0]['blocker']==2,str(value))
    lua(client,r'''
phase3_carp=phase3_shop(df.building_type.Workshop,df.workshop_type.Carpenters)
phase3_carp.profile.min_level=15;phase3_carp.profile.max_level=3000
for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) then u.status.labors.CARPENTER=true end end
''')
    value=record('workshop_profile');require(value['orders'][0]['blocker']==3,str(value))
    lua(client,'phase3_carp.profile.min_level=0;for _,i in ipairs(df.global.world.items.other.WOOD) do i.flags.forbid=true end')
    value=record('missing_reagent');require(value['orders'][0]['blocker']==6,str(value))
    lua(client,r"local mat=assert(dfhack.matinfo.find('PLANT:OAK:WOOD'));local items=dfhack.items.createItem(phase3_u,df.item_type.WOOD,-1,mat.type,mat.index,false,5);assert(#items>0,'no logs produced')")
    value=record('queued');require(value['orders'][0]['state']==3,str(value))
    lua(client,'phase3_o.status.active=false')
    value=record('waiting_condition');require(value['orders'][0]['state']==1,str(value))
    lua(client,'phase3_o.status.active=true')
    # M3 memory commands are exercised through real SDL and compared below.
    # The compositor capture is used only to track the responsive panel origin;
    # actual command success is always asserted against native game memory.
    def settle_feedback():
        deadline=time.monotonic()+4.2
        wait_for(game,"transient UI feedback expires",lambda:time.monotonic()>=deadline,6)
    def panel_top():
        import collections,struct
        send('capture_arm');advance(client,game,count=3)
        b=(runtime.parents[2]/'capture.bmp').read_bytes()
        offset=struct.unpack_from('<I',b,10)[0];width,height=struct.unpack_from('<ii',b,18);bits=struct.unpack_from('<H',b,28)[0]
        stride=((width*bits+31)//32)*4
        candidates=[]
        for y in range(145,210):
            colors=collections.Counter(tuple(b[offset+(height-1-y)*stride+x*(bits//8):offset+(height-1-y)*stride+x*(bits//8)+3]) for x in range(820,1100))
            (blue,g,r),count=colors.most_common(1)[0]
            if count>200 and r>70 and r>g*1.15 and g>blue*1.3:candidates.append((count,y))
        require(candidates,'M3 pane border missing from real framebuffer')
        return max(candidates)[1]
    def detail_click(x,offset):
        click(x,panel_top()+offset);refresh()
    lua(client,'phase3_o.status.active=false')
    settle_feedback();refresh()
    detail_click(983,152)
    require(memory(client)['orders'][0]['total']==10,'SDL amount +5 missed: '+str(memory(client)['orders']))
    top=panel_top();click(1058,top+152);click(1058,top+264)
    require(memory(client)['orders'][0]['frequency']==4,'SDL yearly frequency missed')
    top=panel_top();click(1027,top+207);click(1027,top+256)
    require(memory(client)['orders'][0]['workshop']==2,'SDL compatible workshop binding missed')
    lua(client,"phase3_o.items=df.job_reqst:new();phase3_o.items.elements:insert('#',{new=df.job_item,item_type=df.item_type.WOOD,quantity=1})")
    detail_click(965,275)
    orders=memory(client)['orders'];require(len(orders)==2 and orders[0]['conditions']==orders[1]['conditions'] and orders[0]['items']==orders[1]['items'],'SDL copy did not deep-copy conditions')
    require(lua(client,"local a=phase3_o.item_conditions[0];local b=df.global.world.manager_orders.all[1].item_conditions[0];local old=a.compare_val;b.compare_val=old+1;assert(a.compare_val==old,'copy shares condition memory');b.compare_val=old;print(true)")=='true','Condition copy aliases original')
    require(lua(client,"local a=phase3_o.items;local b=df.global.world.manager_orders.all[1].items;assert(a and b and a~=b and #b.elements==1);assert(a.elements[0]~=b.elements[0]);b.elements[0].quantity=7;assert(a.elements[0].quantity==1);b.elements[0].quantity=1;print(true)")=='true','DuplicateWorkOrder aliases or drops job_reqst/job_item')
    results['duplicate_job_requests']={'nonempty':True,'independent_job_reqst':True,'independent_job_item':True,'mutation_isolated':True,'passed':True}
    copied=orders[1]['id'];settle_feedback();top=panel_top();click(81,top+76)
    require([o['id'] for o in memory(client)['orders']]==[copied,oid],'SDL queue reorder missed')
    lua(client,f'''
phase3_delete_id={copied}
phase3_o.order_conditions:insert('#',{{new=df.manager_order_condition_order,order_id=phase3_delete_id}})
phase3_job=df.job:new();phase3_job.job_type=df.job_type.ConstructBed;phase3_job.order_id=phase3_delete_id
assert(dfhack.job.linkIntoWorld(phase3_job,true))
''')
    refresh()
    value=record('executing');require(next(o for o in value['orders'] if o['id']==copied)['state']==4,'Linked native workshop job not executing')
    # Executing cards omit the diagnosis box; stop the fixture job temporarily
    # so the delete control retains the same diagnosis layout as the other cases.
    lua(client,'phase3_job.flags.suspend=true');refresh()
    detail_click(1031,275)
    cleaned=json.loads(lua(client,"print(require('json').encode({job_order_id=phase3_job.order_id,dependencies=#phase3_o.order_conditions,orders=#df.global.world.manager_orders.all}))"))
    require(cleaned=={'job_order_id':-1,'dependencies':0,'orders':1},str(cleaned))
    lua(client,'dfhack.job.removeJob(phase3_job);phase3_job=nil')
    results['m3_commands']={'input':'SDL events','reordered_ids':[copied,oid],'deleted_id':copied,'delete_cleanup':cleaned,
        'amount_total':10,'frequency':4,'compatible_workshop_id':2,'deep_copy_conditions':True,'passed':True}

    diagnostics=json.loads(lua(client,r'''
phase3_mechanics=phase3_shop(df.building_type.Workshop,df.workshop_type.Mechanics)
phase3_farmers=phase3_shop(df.building_type.Workshop,df.workshop_type.Farmers)
function phase3_order(job)
 local o=df.manager_order:new();o.id=df.global.world.manager_orders.manager_order_next_id
 df.global.world.manager_orders.manager_order_next_id=o.id+1;o.job_type=job
 o.amount_total=1;o.amount_left=1;o.status.validated=true;o.status.active=true
 df.global.world.manager_orders.all:insert('#',o);return o
end
phase3_traction=phase3_order(df.job_type.ConstructTractionBench)
phase3_spin=phase3_order(df.job_type.SpinThread);phase3_spin.material_category.strand=true
for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) then
 u.status.labors.SPINNER=false;u.status.labors.MECHANIC=false
end end
for _,i in ipairs(df.global.world.items.all) do
 if i:getType()==df.item_type.TABLE or i:getType()==df.item_type.TRAPPARTS or i:getType()==df.item_type.CHAIN then i.flags.forbid=true end
end
print(require('json').encode({traction_id=phase3_traction.id,spin_id=phase3_spin.id,workshop_id=phase3_mechanics.id}))
'''))
    def diagnostic_card(value,order_id): return next(o for o in value['orders'] if o['id']==order_id)
    # General-order labor restrictions do not apply to explicitly bound orders.
    profile_fixture=json.loads(lua(client,r'''
phase3_forge=phase3_shop(df.building_type.Workshop,df.workshop_type.MetalsmithsForge)
phase3_u.status.labors.FORGE_WEAPON=true
phase3_forge.profile.blocked_labors[df.unit_labor.FORGE_WEAPON]=true
phase3_profile_items={}
for _,token in ipairs({'INORGANIC:IRON','COAL:CHARCOAL'}) do
 local m=assert(dfhack.matinfo.find(token))
 for _,i in ipairs(dfhack.items.createItem(phase3_u,df.item_type.BAR,-1,m.type,m.index,false,5)) do
  assert(dfhack.items.moveToGround(i,phase3_floor(1)));table.insert(phase3_profile_items,i)
 end
end
phase3_general=phase3_order(df.job_type.MakeWeapon)
phase3_general.item_subtype=df.historical_entity.find(df.global.plotinfo.civ_id).resources.weapon_type[0]
phase3_general.mat_type=0;phase3_general.mat_index=dfhack.matinfo.find('INORGANIC:IRON').index
phase3_general.workshop_id=-1
phase3_bound=phase3_order(df.job_type.MakeWeapon)
phase3_bound.item_subtype=phase3_general.item_subtype;phase3_bound.mat_type=0;phase3_bound.mat_index=phase3_general.mat_index
phase3_bound.workshop_id=phase3_forge.id
print(require('json').encode({general=phase3_general.id,bound=phase3_bound.id}))
'''))
    profile_value=record('general_vs_bound_blocked_labors')
    general=diagnostic_card(profile_value,profile_fixture['general'])
    bound=diagnostic_card(profile_value,profile_fixture['bound'])
    require((general['state'],general['blocker'])==(2,3),str(general))
    require((bound['state'],bound['blocker'])==(3,0),str(bound))
    results['bound_workshop_blocked_labors']={'general':general,'bound':bound,'passed':True}
    lua(client,'''phase3_forge.profile.blocked_labors[df.unit_labor.FORGE_WEAPON]=false
phase3_general.amount_left=0;phase3_bound.amount_left=0
for _,i in ipairs(phase3_profile_items) do assert(dfhack.items.remove(i)) end''')

    meal_fixture=json.loads(lua(client,r'''
phase3_kitchen=phase3_shop(df.building_type.Workshop,df.workshop_type.Kitchen)
phase3_u.status.labors.COOK=true
phase3_meal=phase3_order(df.job_type.PrepareMeal);phase3_meal.mat_type=4;phase3_meal.workshop_id=phase3_kitchen.id
phase3_meal_saved={};phase3_meat={}
for _,i in ipairs(df.global.world.items.all) do phase3_meal_saved[i.id]=i.flags.forbid;i.flags.forbid=true end
for n,token in ipairs({'CREATURE:COW:MUSCLE','CREATURE:SHEEP:MUSCLE','CREATURE:PIG:MUSCLE','CREATURE:HORSE:MUSCLE'}) do
 local m=assert(dfhack.matinfo.find(token))
 local i=assert(dfhack.items.createItem(phase3_u,df.item_type.MEAT,-1,m.type,m.index,false,1)[1])
 assert(dfhack.items.moveToGround(i,phase3_floor(1)));i.flags.forbid=n>1;i.stack_size=10
 table.insert(phase3_meat,i)
end
print(require('json').encode({order_id=phase3_meal.id}))
'''))
    meals={}
    for count in (1,3,4):
        lua(client,f'for n,i in ipairs(phase3_meat) do i.flags.forbid=n>{count} end')
        card=diagnostic_card(record('lavish_meal_'+str(count)+'_stacks'),meal_fixture['order_id'])
        require((card['state'],card['blocker'])==((3,0) if count==4 else (2,6)),str(card))
        if count<4: require(card['reason']==f'缺少可烹饪食材 (可用 {count} / 需要 4)',str(card))
        meals[str(count)]=card
    lua(client,'''local i=phase3_meat[4];assert(dfhack.kitchen.addExclusion({Cook=true},i:getType(),i:getSubtype(),i:getMaterial(),i:getMaterialIndex()))''')
    excluded=diagnostic_card(record('lavish_meal_kitchen_exclusion'),meal_fixture['order_id'])
    require((excluded['state'],excluded['blocker'])==(2,6),str(excluded))
    lua(client,'''local i=phase3_meat[4];assert(dfhack.kitchen.removeExclusion({Cook=true},i:getType(),i:getSubtype(),i:getMaterial(),i:getMaterialIndex()))''')
    restored=diagnostic_card(record('lavish_meal_exclusion_removed'),meal_fixture['order_id'])
    require((restored['state'],restored['blocker'])==(3,0),str(restored))
    results['lavish_meal_ingredients']={'stacks':meals,'stack_size_each':10,'excluded':excluded,'restored':restored,'passed':True}
    lua(client,'''phase3_meal.amount_left=0
for _,i in ipairs(phase3_meat) do assert(dfhack.items.remove(i)) end
for _,i in ipairs(df.global.world.items.all) do if phase3_meal_saved[i.id]~=nil then i.flags.forbid=phase3_meal_saved[i.id] end end''')

    # Isolate every supply so finished goods cannot mask a missing reagent.
    liquid_fixture=json.loads(lua(client,r'''
phase3_round11_saved={};phase3_round11_items={}
for _,i in ipairs(df.global.world.items.all) do phase3_round11_saved[i.id]=i.flags.forbid;i.flags.forbid=true end
function phase3_round11_item(kind,token,dimension)
 local m=assert(dfhack.matinfo.find(token));local i=assert(dfhack.items.createItem(phase3_u,df.item_type[kind],-1,m.type,m.index,false,1)[1])
 if kind=='FISH_RAW' then i.race=m.index;i.caste=0 end
 assert(dfhack.items.moveToGround(i,phase3_floor(1)))
 if dimension then i.dimension=dimension end
 table.insert(phase3_round11_items,i);return i
end
phase3_drink_mat=assert(dfhack.matinfo.find('PLANT:MUSHROOM_HELMET_PLUMP:DRINK'))
phase3_drink_cookable=phase3_drink_mat.material.flags.EDIBLE_COOKED
phase3_drink_mat.material.flags.EDIBLE_COOKED=true
phase3_drink_excluded=dfhack.kitchen.removeExclusion({Cook=true},df.item_type.DRINK,-1,phase3_drink_mat.type,phase3_drink_mat.index)
phase3_liquids={}
for n=1,4 do
 local barrel=phase3_round11_item('BARREL','PLANT:OAK:WOOD')
 phase3_liquids[n]=phase3_round11_item('DRINK','PLANT:MUSHROOM_HELMET_PLUMP:DRINK')
 assert(dfhack.items.moveToContainer(phase3_liquids[n],barrel))
end
phase3_liquid_order=phase3_order(df.job_type.PrepareMeal);phase3_liquid_order.workshop_id=phase3_kitchen.id
print(require('json').encode({id=phase3_liquid_order.id}))
'''))
    round11={'liquid_meals':{}}
    for count in (2,3,4):
        lua(client,f'phase3_liquid_order.mat_type={count};for n,i in ipairs(phase3_liquids) do i.flags.forbid=n>{count} end')
        card=diagnostic_card(record(f'round11_liquid_meal_{count}'),liquid_fixture['id'])
        require((card['state'],card['blocker'])==(2,6),str(card))
        require(card['reason']=='缺少固体可烹饪食材 (可用 0 / 需要 1)',str(card))
        round11['liquid_meals'][str(count)]=card
    lua(client,"phase3_liquids[4].flags.forbid=true;phase3_round11_item('MEAT','CREATURE:COW:MUSCLE')")
    card=diagnostic_card(record('round11_mixed_lavish_meal'),liquid_fixture['id'])
    require((card['state'],card['blocker'])==(3,0),str(card));round11['mixed_meal']=card
    lua(client, 'phase3_liquid_order.amount_left=0;for _,i in ipairs(phase3_round11_items) do i.flags.forbid=true end')
    for category,token in (('silk','CREATURE:SPIDER_CAVE:SILK'),('yarn','CREATURE:SHEEP:HAIR')):
        fixture=json.loads(lua(client,f'''
phase3_u.status.labors.WEAVER=true
phase3_round11_loom=phase3_round11_loom or phase3_shop(df.building_type.Workshop,df.workshop_type.Loom)
phase3_round11_order=phase3_order(df.job_type.WeaveCloth);phase3_round11_order.material_category.{category}=true;phase3_round11_order.workshop_id=phase3_round11_loom.id
phase3_round11_cloth=phase3_round11_item('CLOTH','{token}',10000)
print(require('json').encode({{id=phase3_round11_order.id}}))
'''))
        blocked=diagnostic_card(record('round11_'+category+'_cloth_only'),fixture['id'])
        require((blocked['state'],blocked['blocker'])==(2,6),str(blocked))
        lua(client,f"phase3_round11_cloth.flags.forbid=true;phase3_round11_thread=phase3_round11_item('THREAD','{token}',15000)")
        queued=diagnostic_card(record('round11_'+category+'_thread_only'),fixture['id'])
        require((queued['state'],queued['blocker'])==(3,0),str(queued))
        round11[category]={'blocked':blocked,'queued':queued}
        lua(client,'phase3_round11_order.amount_left=0;phase3_round11_thread.flags.forbid=true')
    for job,shop,labor,kind,token in (('PrepareRawFish','Fishery','CLEAN_FISH','FISH_RAW','CREATURE:FISH_CARP:MUSCLE'),
                                      ('CutGems','Jewelers','CUT_GEM','ROUGH','INORGANIC:AMETHYST')):
        fixture=json.loads(lua(client,f'''
phase3_u.status.labors.{labor}=true
phase3_round11_order=phase3_order(df.job_type.{job});phase3_round11_order.workshop_id=phase3_shop(df.building_type.Workshop,df.workshop_type.{shop}).id
local m=assert(dfhack.matinfo.find('{token}'))
if '{job}'=='CutGems' then phase3_round11_order.mat_type=m.type;phase3_round11_order.mat_index=m.index end
print(require('json').encode({{id=phase3_round11_order.id}}))
'''))
        blocked=diagnostic_card(record('round11_'+job+'_empty'),fixture['id'])
        require((blocked['state'],blocked['blocker'])==(2,6),str(blocked))
        lua(client,f"phase3_round11_supply=phase3_round11_item('{kind}','{token}')")
        queued=diagnostic_card(record('round11_'+job+'_supplied'),fixture['id'])
        require((queued['state'],queued['blocker'])==(3,0),str(queued))
        round11[job]={'blocked':blocked,'queued':queued}
        lua(client,'phase3_round11_order.amount_left=0;phase3_round11_supply.flags.forbid=true')
    lua(client,'''
for _,i in ipairs(phase3_round11_items) do assert(dfhack.items.remove(i)) end
phase3_drink_mat.material.flags.EDIBLE_COOKED=phase3_drink_cookable
if phase3_drink_excluded then dfhack.kitchen.addExclusion({Cook=true},df.item_type.DRINK,-1,phase3_drink_mat.type,phase3_drink_mat.index) end
for _,i in ipairs(df.global.world.items.all) do if phase3_round11_saved[i.id]~=nil then i.flags.forbid=phase3_round11_saved[i.id] end end
''')
    round11['passed']=True;results['round11_builtin_reagents']=round11
    exercise_builtin_reagents(client,record,diagnostic_card,results)

    value=record('spinning_and_traction_no_labor')
    spin=diagnostic_card(value,diagnostics['spin_id']);traction=diagnostic_card(value,diagnostics['traction_id'])
    require(spin['state']==traction['state']==2 and spin['blocker']==traction['blocker']==4,str(value))
    require(traction['compatible']==[diagnostics['workshop_id']],str(traction))
    lua(client,'phase3_u.status.labors.MECHANIC=true')
    traction_missing=diagnostic_card(record('traction_missing_reagent'),diagnostics['traction_id'])
    require(traction_missing['state']==2 and traction_missing['blocker']==6,str(traction_missing))
    # Add each ingredient separately: the missing-material diagnosis must persist
    # until the table, mechanism and rope/chain are all actually available.
    for label,item_type,material in (('table','TABLE','PLANT:OAK:WOOD'),
                                      ('mechanism','TRAPPARTS','INORGANIC:GRANITE'),
                                      ('chain','CHAIN','INORGANIC:IRON')):
        lua(client,f"local m=assert(dfhack.matinfo.find('{material}'));local i=assert(dfhack.items.createItem(phase3_u,df.item_type.{item_type},-1,m.type,m.index,false,1)[1]);assert(dfhack.items.moveToGround(i,phase3_floor(1)))")
        card=diagnostic_card(record('traction_with_'+label),diagnostics['traction_id'])
        require((card['state'],card['blocker'])==((3,0) if label=='chain' else (2,6)),str(card))
    results['spin_thread_labor']={'order_id':diagnostics['spin_id'],'material_category':'strand','all_spinners_disabled':True,'card':spin,'passed':True}
    results['traction_bench']={**diagnostics,'no_labor':traction,'missing_reagent':traction_missing,'queued':card,'passed':True}

    lua(client,r'''
phase3_u.status.labors.SPINNER=true
for _,i in ipairs(df.global.world.items.all) do
 if i:getType()==df.item_type.CORPSEPIECE or i:getType()==df.item_type.PLANT then i.flags.forbid=true end
end
phase3_farmers.profile.min_level=0
''')
    spin_missing=diagnostic_card(record('spinning_missing_fiber'),diagnostics['spin_id'])
    require(spin_missing['blocker']==6 and spin_missing['reason']=='缺少可纺毛发或羊毛 (可用 0)',str(spin_missing))
    lua(client,r'''
local m=assert(dfhack.matinfo.find('PLANT:MUSHROOM_HELMET_PLUMP:STRUCTURAL'))
local ordinary=assert(dfhack.items.createItem(phase3_u,df.item_type.PLANT,-1,m.type,m.index,false,1)[1])
assert(dfhack.items.moveToGround(ordinary,phase3_floor(1)))
''')
    spin_ordinary=diagnostic_card(record('spinning_ordinary_plant'),diagnostics['spin_id'])
    require(spin_ordinary['blocker']==6,str(spin_ordinary))
    lua(client,r'''
local m=assert(dfhack.matinfo.find('PLANT:GRASS_TAIL_PIG:STRUCTURAL'))
local fiber=assert(dfhack.items.createItem(phase3_u,df.item_type.PLANT,-1,m.type,m.index,false,1)[1])
assert(dfhack.items.moveToGround(fiber,phase3_floor(1)))
''')
    spin_pigtail=diagnostic_card(record('spinning_pigtail_rejected'),diagnostics['spin_id'])
    require(spin_pigtail['blocker']==6,str(spin_pigtail))
    lua(client,r'''
local m=assert(dfhack.matinfo.find('CREATURE:SHEEP:HAIR'))
local wool=df.item_corpsepiecest:new();wool.id=df.global.item_next_id;df.global.item_next_id=wool.id+1
wool.largest_tissue.mat_type=m.type;wool.largest_tissue.mat_index=m.index;wool.race=m.index
wool.largest_unrottable_tissue.mat_type=m.type;wool.largest_unrottable_tissue.mat_index=m.index
wool.material_amount.HairWool=1
wool.corpse_flags.hair_wool=true;wool.world_data_id=-1;wool.flags.removed=true
-- Register the new native piece, then let the engine populate its item indices.
df.global.world.items.all:insert('#',wool);wool:categorize(true)
assert(dfhack.items.moveToGround(wool,phase3_floor(1)))
phase3_farmers.profile.min_level=1;phase3_farmers.profile.max_level=3000
phase3_farmers.profile.permitted_workers:insert('#',phase3_u.id)
local skills=phase3_u.status.current_soul.skills;local found=false
for _,s in ipairs(skills) do if s.id==df.job_skill.SPINNING then s.rating=5;found=true end end
if not found then require('utils').insert_sorted(skills,{new=df.unit_skill,id=df.job_skill.SPINNING,rating=5},'id') end
assert(dfhack.units.getNominalSkill(phase3_u,df.job_skill.SPINNING)==5)
''')
    spin_queued=diagnostic_card(record('spinning_skill_gate_queued'),diagnostics['spin_id'])
    require(spin_queued['state']==3 and spin_queued['blocker']==0,str(spin_queued))
    lua(client,'phase3_farmers.profile.min_level=6')
    spin_blocked=diagnostic_card(record('spinning_skill_gate_blocked'),diagnostics['spin_id'])
    require(spin_blocked['state']==2 and spin_blocked['blocker']==3,str(spin_blocked))
    lua(client,'phase3_farmers.profile.min_level=1')
    results['spin_thread_skill_gate']={'skill':'SPINNING','rating':5,'min_level':1,'queued':spin_queued,
        'min_level_6_blocked':spin_blocked,'passed':True}
    results['spin_thread_reagent']={'missing':spin_missing,'ordinary_plant':spin_ordinary,'pigtail_rejected':spin_pigtail,'wool_queued':spin_queued,'passed':True}

    # Transient native reaction raws exercise the actual collector, then are
    # removed before saving because raw additions are not portable save data.
    reaction_fixture=json.loads(lua(client,r'''
phase3_reaction=df.reaction:new();phase3_reaction.code='PHASE3_MATCH_REAGENTS'
phase3_reaction.name='Phase3 reagent allocation';phase3_reaction.skill=df.job_skill.CARPENTRY
phase3_reaction.building.type:insert('#',df.building_type.Workshop)
phase3_reaction.building.subtype:insert('#',df.workshop_type.Carpenters)
phase3_reaction.building.custom:insert('#',-1)
df.global.world.raws.reactions.reactions:insert('#',phase3_reaction)
phase3_reaction_order=phase3_order(df.job_type.CustomReaction)
phase3_reaction_order.reaction_name=phase3_reaction.code
phase3_reaction_order.workshop_id=phase3_carp.id
function phase3_reagents(type,quantity,reverse)
 local v=phase3_reaction.reagents
 for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 for i=1,2 do
  local r=df.reaction_reagent_itemst:new();r.item_type=type;r.item_subtype=-1
  r.mat_type=-1;r.mat_index=-1;r.quantity=quantity;r.min_dimension=0
  r.metal_ore=-1;r.has_tool_use=df.tool_uses.NONE;r.dye_color=-1
  if (i==2)~=reverse then r.mat_type=0;r.mat_index=assert(dfhack.matinfo.find('INORGANIC:GRANITE')).index end
  v:insert('#',r)
 end
end
function phase3_reagent_item(type,token)
 local m=assert(dfhack.matinfo.find(token));local item=assert(dfhack.items.createItem(phase3_u,type,-1,m.type,m.index,false,1)[1])
 assert(dfhack.items.moveToGround(item,phase3_floor(1)));return item
end
print(require('json').encode({order_id=phase3_reaction_order.id}))
'''))
    results['reaction_reagent_matching']=[]
    for item_type,quantity in (('BOULDER',1),('BAR',150)):
        lua(client,f'''
for _,i in ipairs(df.global.world.items.all) do if i:getType()==df.item_type.{item_type} then i.flags.forbid=true end end
phase3_reagent_a=phase3_reagent_item(df.item_type.{item_type},'INORGANIC:GRANITE')
phase3_reagent_b=phase3_reagent_item(df.item_type.{item_type},'INORGANIC:MARBLE')
''')
        for reverse in (False,True):
            lua(client,f"phase3_reagent_b.flags.forbid=false;phase3_reagents(df.item_type.{item_type},{quantity},{str(reverse).lower()})")
            satisfied=diagnostic_card(record('reaction_'+item_type+'_two_'+str(reverse)),reaction_fixture['order_id'])
            require(satisfied['state']==3 and satisfied['blocker']==0,str(satisfied))
            lua(client,'phase3_reagent_b.flags.forbid=true')
            short=diagnostic_card(record('reaction_'+item_type+'_one_'+str(reverse)),reaction_fixture['order_id'])
            require(short['state']==2 and short['blocker']==6,str(short))
            results['reaction_reagent_matching'].append({'item_type':item_type,'quantity':quantity,'reversed':reverse,
                'two_items':satisfied,'one_item':short,'passed':True})
    results['shared_dimensional_reagents']=[]
    for reverse in (False,True):
        lua(client,f"phase3_reagent_b.flags.forbid=true;phase3_reagents(df.item_type.BAR,75,{str(reverse).lower()})")
        shared=diagnostic_card(record('shared_bar_dimensions_'+str(reverse)),reaction_fixture['order_id'])
        require(shared['state']==3 and shared['blocker']==0,str(shared))
        results['shared_dimensional_reagents'].append({'quantity_each':75,'single_bar_dimension':150,'card':shared,'passed':True})
    # Mixed units must share the same physical items in either reagent order.
    lua(client,r'''
phase3_reaction_saved_flags={}
for _,i in ipairs(df.global.world.items.all) do phase3_reaction_saved_flags[i.id]=i.flags.forbid;i.flags.forbid=true end
phase3_mixed_bar=phase3_reagent_item(df.item_type.BAR,'INORGANIC:IRON')
phase3_mixed_stone=phase3_reagent_item(df.item_type.BOULDER,'INORGANIC:GRANITE')
assert(phase3_mixed_bar:getDimension()==150)
function phase3_mixed_reagents(reverse)
 local v=phase3_reaction.reagents
 for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 for i=1,2 do
  local r=df.reaction_reagent_itemst:new();r.item_subtype=-1;r.mat_type=-1;r.mat_index=-1
  r.min_dimension=0;r.metal_ore=-1;r.has_tool_use=df.tool_uses.NONE;r.dye_color=-1
  if (i==2)~=reverse then r.item_type=df.item_type.BAR;r.quantity=150
  else r.item_type=df.item_type.NONE;r.quantity=1 end
  v:insert('#',r)
 end
end
''')
    results['mixed_reagent_units']=[]
    for reverse in (False,True):
        lua(client,f"phase3_mixed_stone.flags.forbid=false;phase3_mixed_reagents({str(reverse).lower()})")
        mixed=diagnostic_card(record('mixed_reagents_two_'+str(reverse)),reaction_fixture['order_id'])
        require(mixed['state']==3 and mixed['blocker']==0,str(mixed))
        lua(client,'phase3_mixed_stone.flags.forbid=true')
        conflict=diagnostic_card(record('mixed_reagents_one_'+str(reverse)),reaction_fixture['order_id'])
        require(conflict['blocker']==6,str(conflict))
        results['mixed_reagent_units'].append({'reversed':reverse,'two_items':mixed,'one_item':conflict,'passed':True})
    lua(client,r'''
phase3_mixed_extra=phase3_reagent_item(df.item_type.BAR,'INORGANIC:IRON')
assert(phase3_mixed_extra:getDimension()==150)
function phase3_shared_mixed(counted_type,position)
 local v=phase3_reaction.reagents
 for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 for i=1,3 do
  local r=df.reaction_reagent_itemst:new();r.item_subtype=-1;r.mat_type=-1;r.mat_index=-1
  r.min_dimension=0;r.metal_ore=-1;r.has_tool_use=df.tool_uses.NONE;r.dye_color=-1
  r.item_type=i==position and counted_type or df.item_type.BAR;r.quantity=i==position and 1 or 75
  v:insert('#',r)
 end
end
''')
    results['shared_bar_counted_reagents']=[]
    for position in (1,2,3):
        lua(client,f"phase3_mixed_extra.flags.forbid=true;phase3_mixed_stone.flags.forbid=false;phase3_shared_mixed(df.item_type.BOULDER,{position})")
        shared=diagnostic_card(record('shared_bar_stone_'+str(position)),reaction_fixture['order_id'])
        require(shared['state']==3 and shared['blocker']==0,str(shared))
        lua(client,f"phase3_mixed_stone.flags.forbid=true;phase3_mixed_extra.flags.forbid=false;phase3_shared_mixed(df.item_type.NONE,{position})")
        two=diagnostic_card(record('shared_bar_generic_two_'+str(position)),reaction_fixture['order_id'])
        require(two['state']==3 and two['blocker']==0,str(two))
        lua(client,'phase3_mixed_extra.flags.forbid=true')
        one=diagnostic_card(record('shared_bar_generic_one_'+str(position)),reaction_fixture['order_id'])
        require(one['state']==2 and one['blocker']==6,str(one))
        results['shared_bar_counted_reagents'].append({'counted_position':position,'bar_dimensions':[150],
            'quantity_each':75,'boulder_queued':shared,'generic_two_bars':two,'generic_one_bar':one,'passed':True})
    # Counted and dimensional owners must exchange across compatibility buckets.
    lua(client,r'''
phase3_exchange_bars={}
for _,name in ipairs({'IRON','COPPER','BRONZE'}) do
 local item=phase3_reagent_item(df.item_type.BAR,'INORGANIC:'..name)
 assert(item:getStackSize()==1 and item:getDimension()==150)
 phase3_exchange_bars[name]=item
end
function phase3_exchange_reagents(names,copper,bronze,quantities)
 for _,item in ipairs(df.global.world.items.all) do item.flags.forbid=true end
 phase3_exchange_bars.IRON.flags.forbid=false
 phase3_exchange_bars.COPPER.flags.forbid=not copper
 phase3_exchange_bars.BRONZE.flags.forbid=not bronze
 local v=phase3_reaction.reagents
 for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 for index,name in ipairs(names) do
  local r=df.reaction_reagent_itemst:new();r.item_subtype=-1;r.mat_type=-1;r.mat_index=-1
  r.min_dimension=0;r.metal_ore=-1;r.has_tool_use=df.tool_uses.NONE;r.dye_color=-1
  r.item_type=name=='NONE' and df.item_type.NONE or df.item_type.BAR
  r.quantity=quantities and quantities[index] or (name=='NONE' and 1 or 75)
  if name=='AB' or name=='BC' then r.reaction_class='PHASE3_'..name end
  if name=='B' then r.mat_type=0;r.mat_index=assert(dfhack.matinfo.find('INORGANIC:COPPER')).index end
  if name=='IRON_BAR' or name=='COPPER_BAR' then
   local mat=assert(dfhack.matinfo.find('INORGANIC:'..name:gsub('_BAR$','')))
   r.mat_type=mat.type;r.mat_index=mat.index
  end
  v:insert('#',r)
 end
end
''')
    results['bidirectional_reagent_permutations']=[]
    for index,names in enumerate(permutations(('NONE','ANY_BAR','IRON_BAR'))):
        names_lua='{'+','.join(json.dumps(name) for name in names)+'}'
        lua(client,f'phase3_exchange_reagents({names_lua},true,false)')
        queued=diagnostic_card(record(f'bidirectional_reagents_{index}_two'),reaction_fixture['order_id'])
        require(queued['state']==3 and queued['blocker']==0,str((names,queued)))
        lua(client,'phase3_exchange_bars.COPPER.flags.forbid=true')
        blocked=diagnostic_card(record(f'bidirectional_reagents_{index}_one'),reaction_fixture['order_id'])
        require(blocked['state']==2 and blocked['blocker']==6,str((names,blocked)))
        results['bidirectional_reagent_permutations'].append({'reagents':names,'bar_dimension':150,
            'iron_and_copper':queued,'copper_forbidden':blocked,'passed':True})
    lua(client,"phase3_exchange_reagents({'NONE','ANY_BAR','ANY_BAR','IRON_BAR','COPPER_BAR'},true,true)")
    three=diagnostic_card(record('bidirectional_reagents_three_buckets'),reaction_fixture['order_id'])
    require(three['state']==3 and three['blocker']==0,str(three))
    results['bidirectional_reagent_three_buckets']={'materials':['IRON','COPPER','BRONZE'],'bar_dimension':150,
        'reagents':['NONE','ANY_BAR','ANY_BAR','IRON_BAR','COPPER_BAR'],'card':three,'passed':True}
    # Round 8: a recursive dimensional exchange used to reenter the same
    # owner map, creating negative occupancy and a nonterminating augmentation.
    crash_specs=(('ANY_BAR',76),('NONE',1),('ANY_BAR',76),('IRON_BAR',74),('COPPER_BAR',74))
    crash_orders=[]
    for base in (crash_specs,tuple(reversed(crash_specs))):
        for offset in range(len(base)):
            specs=base[offset:]+base[:offset]
            if specs not in crash_orders: crash_orders.append(specs)

    def exchange_specs(specs):
        names='{'+','.join(json.dumps(name) for name,_ in specs)+'}'
        quantities='{'+','.join(str(quantity) for _,quantity in specs)+'}'
        lua(client,f'phase3_exchange_reagents({names},true,true,{quantities})')

    results['round8_reentrant_exchange']=[]
    for index,specs in enumerate(crash_orders):
        exchange_specs(specs)
        sample=record(f'round8_reentrant_{index}_three')
        queued=diagnostic_card(sample,reaction_fixture['order_id'])
        require(queued['state']==3 and queued['blocker']==0,str((specs,queued)))
        require(0<sample['orders_collect_us']<1000,str(sample['orders_collect_us']))
        lua(client,'phase3_exchange_bars.BRONZE.flags.forbid=true')
        blocked=diagnostic_card(record(f'round8_reentrant_{index}_two'),reaction_fixture['order_id'])
        require(blocked['state']==2 and blocked['blocker']==6,str((specs,blocked)))
        results['round8_reentrant_exchange'].append({'reagents':specs,'three_bars':queued,
            'bronze_forbidden':blocked,'orders_collect_us':sample['orders_collect_us'],'passed':True})

    # Add pointer-owned raw strings exactly as DFHack's native Lua bindings
    # require; retain every original pointer and remove only our appended tags.
    lua(client,r'''
phase3_raw_classes={}
for _,name in ipairs({'IRON','COPPER','BRONZE'}) do
 local classes=assert(dfhack.matinfo.find('INORGANIC:'..name)).material.reaction_class
 local entry={classes=classes,original={},added={}}
 for _,value in ipairs(classes) do table.insert(entry.original,value) end
 for _,tag in ipairs({'AB','BC'}) do
  if (tag=='AB' and name~='BRONZE') or (tag=='BC' and name~='IRON') then
   local value=df.new('string');value.value='PHASE3_'..tag
   classes:insert('#',value);table.insert(entry.added,value)
  end
 end
 table.insert(phase3_raw_classes,entry)
end
''')
    results['round8_overlapping_classes']=[]
    overlap_orders=list(permutations((('NONE',1),('B',75),('AB',75),('BC',150))))
    overlap_orders.append((('NONE',1),('AB',75),('BC',75),('BC',75),('B',75)))
    for index,specs in enumerate(overlap_orders):
        exchange_specs(specs)
        sample=record(f'round8_overlap_{index}_three')
        queued=diagnostic_card(sample,reaction_fixture['order_id'])
        require(queued['state']==3 and queued['blocker']==0,str((specs,queued)))
        missing_bars={}
        for material in ('IRON','COPPER','BRONZE'):
            exchange_specs(specs)
            lua(client,f'phase3_exchange_bars.{material}.flags.forbid=true')
            blocked=diagnostic_card(record(f'round8_overlap_{index}_without_{material}'),reaction_fixture['order_id'])
            require(blocked['state']==2 and blocked['blocker']==6,str((specs,material,blocked)))
            missing_bars[material]=blocked
        results['round8_overlapping_classes'].append({'reagents':specs,'three_bars':queued,
            'missing_bars':missing_bars,'orders_collect_us':sample['orders_collect_us'],'passed':True})
    results['round8_raw_classes_restored']=json.loads(lua(client,r'''
local removed=0
for _,entry in ipairs(phase3_raw_classes) do
 local classes=entry.classes
 assert(#classes==#entry.original+#entry.added)
 for i=#entry.added,1,-1 do
  local value=entry.added[i];assert(classes[#classes-1]==value)
  classes:erase(#classes-1);value:delete();removed=removed+1
 end
 assert(#classes==#entry.original)
 for i,value in ipairs(entry.original) do assert(classes[i-1]==value) end
end
phase3_raw_classes=nil
print(require('json').encode({materials=3,removed_tags=removed,original_pointers_preserved=true,passed=true}))
'''))
    # Independent bars must collapse to one compatibility/dimension bucket.
    # The timed value is one real periodic order collection including stock scan.
    lua(client,r'''
phase3_pressure_bars={}
for i=1,300 do table.insert(phase3_pressure_bars,phase3_reagent_item(df.item_type.BAR,'INORGANIC:IRON')) end
function phase3_pressure(count,pieces,dimension,reverse)
 for _,i in ipairs(df.global.world.items.all) do i.flags.forbid=true end
 for i=1,count do phase3_pressure_bars[i].flags.forbid=false end
 phase3_mixed_reagents(reverse)
 for _,r in ipairs(phase3_reaction.reagents) do
  if r.item_type==df.item_type.BAR then r.quantity=dimension else r.quantity=pieces end
 end
end
''')
    results['mixed_reagent_pressure']=[]
    for count,pieces,dimension,limit_us in ((26,13,2100,1000),(30,15,2400,2000),(200,100,15150,1000)):
        for reverse in (False,True):
            lua(client,f"phase3_pressure({count},{pieces},{dimension},{str(reverse).lower()})")
            sample=record(f'mixed_pressure_{count}_{reverse}')
            card=diagnostic_card(sample,reaction_fixture['order_id'])
            require(card['state']==2 and card['blocker']==6,str(card))
            require(0<sample['orders_collect_us']<limit_us,str(sample['orders_collect_us']))
            results['mixed_reagent_pressure'].append({'bars':count,'counted_pieces':pieces,'dimension':dimension,
                'reversed':reverse,'orders_collect_us':sample['orders_collect_us'],'limit_us':limit_us,
                'generation':sample['orders_generation'],'card':card,'passed':True})
    lua(client,r'''
phase3_pressure_copper={}
for i=1,300 do
 local item=phase3_reagent_item(df.item_type.BAR,'INORGANIC:COPPER')
 assert(item:getStackSize()==1 and item:getDimension()==150)
 assert(phase3_pressure_bars[i]:getStackSize()==1 and phase3_pressure_bars[i]:getDimension()==150)
 table.insert(phase3_pressure_copper,item)
end
''')
    results['large_batch_reagent_exchange']=[]
    for index,specs in enumerate(((('NONE',300),('IRON_BAR',45000)),(('IRON_BAR',45000),('NONE',300)))):
        exchange_specs(specs)
        lua(client,'''for _,item in ipairs(df.global.world.items.all) do item.flags.forbid=true end
for _,pool in ipairs({phase3_pressure_bars,phase3_pressure_copper}) do
 for _,item in ipairs(pool) do item.flags.forbid=false end
end''')
        sample=record(f'large_batch_exchange_{index}_600')
        queued=diagnostic_card(sample,reaction_fixture['order_id'])
        require(queued['state']==3 and queued['blocker']==0,str((specs,queued)))
        require(0<sample['orders_collect_us']<1000,str(sample['orders_collect_us']))
        lua(client,'phase3_pressure_copper[1].flags.forbid=true')
        blocked=diagnostic_card(record(f'large_batch_exchange_{index}_599'),reaction_fixture['order_id'])
        require(blocked['state']==2 and blocked['blocker']==6,str((specs,blocked)))
        results['large_batch_reagent_exchange'].append({'reagents':specs,'iron_bars':300,'copper_bars':300,
            'bar_dimension':150,'queued':queued,'copper_forbidden':blocked,
            'orders_collect_us':sample['orders_collect_us'],'passed':True})
    # Eleven distinct metal buckets must reserve one bar each for dimensions.
    metals=json.loads(lua(client,r'''
phase3_eleven_metals={};phase3_eleven_bars={}
for _,raw in ipairs(df.global.world.raws.inorganics.all) do
 if raw.material.flags.IS_METAL and #phase3_eleven_metals<11 then
  table.insert(phase3_eleven_metals,raw.id)
  for i=1,3 do
   local item=phase3_reagent_item(df.item_type.BAR,'INORGANIC:'..raw.id)
   assert(item:getStackSize()==1 and item:getDimension()==150)
   table.insert(phase3_eleven_bars,item)
  end
 end
end
assert(#phase3_eleven_metals==11 and #phase3_eleven_bars==33)
function phase3_eleven_reagents(first,quantity)
 for _,item in ipairs(df.global.world.items.all) do item.flags.forbid=true end
 for _,item in ipairs(phase3_eleven_bars) do item.flags.forbid=false end
 local names={};local quantities={}
 if first then table.insert(names,'NONE');table.insert(quantities,quantity) end
 for i=1,11 do table.insert(names,'ANY_BAR');table.insert(quantities,150) end
 if not first then table.insert(names,'NONE');table.insert(quantities,quantity) end
 phase3_exchange_reagents(names,false,false,quantities)
 -- The helper resets stock; expose only these 33 bars again.
 for _,item in ipairs(df.global.world.items.all) do item.flags.forbid=true end
 for _,item in ipairs(phase3_eleven_bars) do item.flags.forbid=false end
 for i,name in ipairs(phase3_eleven_metals) do
  local r=phase3_reaction.reagents[first and i or i-1]
  local mat=assert(dfhack.matinfo.find('INORGANIC:'..name))
  r.mat_type=mat.type;r.mat_index=mat.index
 end
end
print(require('json').encode(phase3_eleven_metals))
'''))
    results['eleven_metal_reagents']=[]
    for first in (False,True):
        lua(client,f'phase3_eleven_reagents({str(first).lower()},22)')
        sample=record(f'eleven_metals_22_{first}')
        queued=diagnostic_card(sample,reaction_fixture['order_id'])
        require(queued['state']==3 and queued['blocker']==0,str(queued))
        require(0<sample['orders_collect_us']<1000,str(sample['orders_collect_us']))
        lua(client,f'phase3_eleven_reagents({str(first).lower()},23)')
        shortage=record(f'eleven_metals_23_{first}')
        blocked=diagnostic_card(shortage,reaction_fixture['order_id'])
        require(blocked['state']==2 and blocked['blocker']==6,str(blocked))
        results['eleven_metal_reagents'].append({'metals':metals,'bars_per_metal':3,'bar_dimension':150,
            'counted_position':'first' if first else 'last','counted_quantity':22,'queued':queued,
            'orders_collect_us':sample['orders_collect_us'],'shortage_quantity':23,'blocked':blocked,
            'shortage_orders_collect_us':shortage['orders_collect_us'],'passed':True})
    lua(client,'for _,item in ipairs(phase3_eleven_bars) do item.flags.forbid=true end;phase3_eleven_bars=nil;phase3_eleven_metals=nil;phase3_eleven_reagents=nil')
    lua(client,'for _,i in ipairs(phase3_pressure_copper) do i.flags.forbid=true end')
    lua(client,'for _,i in ipairs(phase3_pressure_bars) do i.flags.forbid=true end')
    lua(client,'''for _,i in ipairs(df.global.world.items.all) do
 if phase3_reaction_saved_flags[i.id]~=nil then i.flags.forbid=phase3_reaction_saved_flags[i.id] end
end''')
    lua(client,r'''
local orders=df.global.world.manager_orders.all
for i=#orders-1,0,-1 do if orders[i]==phase3_reaction_order then orders:erase(i);phase3_reaction_order:delete();break end end
local raws=df.global.world.raws.reactions.reactions
assert(raws[#raws-1]==phase3_reaction);raws:erase(#raws-1);phase3_reaction:delete()
phase3_reaction=nil;phase3_reaction_order=nil
''')

    # The same native sand item must remain visible inside portable containers.
    sand_fixture=json.loads(lua(client,r'''
phase3_sand_order=phase3_order(df.job_type.MakeCrafts)
local c=df.manager_order_condition_item:new();c.item_type=df.item_type.POWDER_MISC
c.item_subtype=-1;c.mat_type=0;c.mat_index=assert(dfhack.matinfo.find('INORGANIC:SAND_YELLOW')).index
c.compare_type=df.logic_condition_type.AtLeast;c.compare_val=1
phase3_sand_order.item_conditions:insert('#',c)
local m=assert(dfhack.matinfo.find('INORGANIC:SAND_YELLOW'))
phase3_sand=assert(dfhack.items.createItem(phase3_u,df.item_type.POWDER_MISC,-1,m.type,m.index,true,1)[1])
phase3_sand.flags.removed=true -- no_floor creates an item without a location
phase3_sand_bag=phase3_reagent_item(df.item_type.BAG,'CREATURE:COW:LEATHER')
phase3_sand_box=phase3_reagent_item(df.item_type.BOX,'PLANT:OAK:WOOD')
function phase3_ground_sand()
 -- Native floor placement turns loose powder into spatter and marks the
 -- item for deletion. Stage a loose item in this paused inventory fixture.
 assert(dfhack.items.moveToGround(phase3_sand,phase3_floor(1)))
 phase3_sand.flags.removed=false;phase3_sand.flags.garbage_collect=false
 phase3_sand:categorize(true);phase3_sand.flags.on_ground=true
 local p=phase3_sand.pos;local block=dfhack.maps.getTileBlock(p)
 local found=false;for _,id in ipairs(block.items) do if id==phase3_sand.id then found=true end end
 if not found then require('utils').insert_sorted(block.items,phase3_sand.id) end
 block.occupancy[p.x%16][p.y%16].item=true
end
phase3_ground_sand()
print(require('json').encode({order_id=phase3_sand_order.id,sand_id=phase3_sand.id,
    item_type=phase3_sand:getType(),mat_type=phase3_sand:getMaterial(),mat_index=phase3_sand:getMaterialIndex(),
    stack=phase3_sand:getStackSize(),dimension=phase3_sand:getDimension(),flags=phase3_sand.flags.whole,
    condition={metal_ore=c.metal_ore,reaction_id=c.reaction_id,tool=c.has_tool_use,dye=c.dye_color,flags1=c.flags1.whole,flags2=c.flags2.whole,flags3=c.flags3.whole}}))
'''))
    results['sand_fixture']={**sand_fixture,'ground_scope':'Paused native item with ground flags/map entry staged to prevent powder-to-spatter conversion'}
    results['bagged_sand_stock']=[]
    for container in ('ground','bag','box'):
        lua(client,"phase3_ground_sand()")
        if container!='ground':
            lua(client,f'assert(dfhack.items.moveToContainer(phase3_sand,phase3_sand_{container}))')
        for flag in (None,'forbid','in_building') if container!='ground' else (None,):
            if flag: lua(client,f'phase3_sand_{container}.flags.{flag}=true')
            card=diagnostic_card(record('sand_'+container+'_'+str(flag)),sand_fixture['order_id'])
            stock=card['current_stock'][0]
            require(stock==0 if flag else stock>0,str(card))
            results['bagged_sand_stock'].append({'container':container,'excluded_flag':flag,'current_stock':stock,'passed':True})
            if flag: lua(client,f'phase3_sand_{container}.flags.{flag}=false')
    lua(client,r'''
assert(dfhack.items.moveToGround(phase3_sand,phase3_floor(1)))
phase3_sand.flags.forbid=true;phase3_sand_bag.flags.forbid=true;phase3_sand_box.flags.forbid=true
local orders=df.global.world.manager_orders.all
for i=#orders-1,0,-1 do if orders[i]==phase3_sand_order then
 orders:erase(i);phase3_sand_order:delete();phase3_sand_order=nil;break
end end
''')

    # Military constructors are the existing DFHack services used by native UI.
    military_fixture=json.loads(lua(client,r'''
local w=df.global.world;local p=df.global.plotinfo
phase3_existing_external=0;for _,s in ipairs(w.squads.all) do if s.entity_id~=p.group_id then phase3_existing_external=phase3_existing_external+1 end end
phase3_sq=assert(dfhack.military.makeSquad(phase3_captain_assignment.id));phase3_sq.alias='Phase3 Squad'
assert(dfhack.military.addToSquad(phase3_u.id,phase3_sq.id,1))
phase3_ext=df.squad:new();phase3_ext.id=df.global.squad_next_id;df.global.squad_next_id=df.global.squad_next_id+1
phase3_ext.entity_id=-99;phase3_ext.alias='Foreign fixture';w.squads.all:insert('#',phase3_ext)
phase3_burrow=df.burrow:new();phase3_burrow.id=p.burrows.next_id;p.burrows.next_id=p.burrows.next_id+1
phase3_burrow.name='Phase3 Burrow';p.burrows.list:insert('#',phase3_burrow)
local point=df.pointst:new();point.id=p.waypoints.next_point_id;p.waypoints.next_point_id=point.id+1;point.pos.x=phase3_u.pos.x;point.pos.y=phase3_u.pos.y;point.pos.z=phase3_u.pos.z
p.waypoints.points:insert('#',point)
phase3_route=df.routest:new();phase3_route.id=p.waypoints.next_route_id+37;p.waypoints.next_route_id=phase3_route.id+1
phase3_route.name='Phase3 Military Patrol';phase3_route.points:insert('#',point.id);p.waypoints.routes:insert('#',phase3_route)
local cart=df.hauling_route:new();cart.id=p.hauling.next_id;p.hauling.next_id=cart.id+1;cart.name='Phase3 Minecart'
assert(cart.id~=phase3_route.id);p.hauling.routes:insert('#',cart)
phase3_cart=cart
local civ=df.historical_entity.find(p.civ_id);local iron=dfhack.matinfo.find('INORGANIC:IRON')
local eq=phase3_sq.positions[1].equipment
local function spec(category,subtype)
    local s=df.squad_uniform_spec:new();s.item_subtype=subtype;s.mattype=iron.type;s.matindex=iron.index
    eq.uniform[category]:insert('#',s);return s
end
local weapon=spec(df.uniform_category.weapon,civ.resources.weapon_type[0])
local helm=spec(df.uniform_category.head,civ.resources.helm_type[0])
local metal_armor=nil;for _,id in ipairs(civ.resources.armor_type) do if w.raws.itemdefs.armor[id].props.flags.METAL then metal_armor=id;break end end
assert(metal_armor,'civ has no metal armor');spec(df.uniform_category.body,metal_armor)
local shield=spec(df.uniform_category.shield,civ.resources.shield_type[0])
local worn=assert(dfhack.items.createItem(phase3_u,df.item_type.WEAPON,weapon.item_subtype,iron.type,iron.index,false,1)[1])
assert(dfhack.items.moveToInventory(worn,phase3_u,df.inv_item_role_type.Weapon,0));weapon.assigned:insert('#',worn.id)
local pending=assert(dfhack.items.createItem(phase3_u,df.item_type.HELM,helm.item_subtype,iron.type,iron.index,false,1)[1])
assert(dfhack.items.moveToGround(pending,phase3_floor(1)));helm.assigned:insert('#',pending.id);phase3_pending=pending
local free=assert(dfhack.items.createItem(phase3_u,df.item_type.SHIELD,shield.item_subtype,iron.type,iron.index,false,1)[1])
assert(dfhack.items.moveToGround(free,phase3_floor(1)));phase3_free=free;phase3_worn=worn
local ammo=df.squad_ammo_spec:new();ammo.item_type=df.item_type.AMMO;ammo.item_subtype=civ.resources.ammo_type[0]
ammo.mattype=iron.type;ammo.matindex=iron.index;ammo.amount=25;phase3_sq.ammo.ammunition:insert('#',ammo)
local second=nil;for _,u in ipairs(w.units.active) do if u.id~=phase3_u.id and dfhack.units.isCitizen(u) and not dfhack.units.isChild(u) then second=u;break end end
assert(second);phase3_a=second;assert(dfhack.military.addToSquad(second.id,phase3_sq.id,2))
phase3_sq.positions[2].equipment.uniform[df.uniform_category.weapon]:insert('#',{new=df.squad_uniform_spec,item_subtype=weapon.item_subtype,mattype=iron.type,matindex=iron.index})
local third=nil;for _,u in ipairs(w.units.active) do if u.id~=phase3_u.id and u.id~=second.id and dfhack.units.isCitizen(u) and not dfhack.units.isChild(u) then third=u;break end end
assert(third);phase3_b=third;assert(dfhack.military.addToSquad(third.id,phase3_sq.id,3))
phase3_sq.positions[3].equipment.uniform[df.uniform_category.weapon]:insert('#',{new=df.squad_uniform_spec,item_subtype=weapon.item_subtype,mattype=iron.type,matindex=iron.index})
local leather=assert(dfhack.matinfo.find('CREATURE:COW:LEATHER'))
for _,idx in ipairs({2,3}) do
 local quiver=assert(dfhack.items.createItem(phase3_u,df.item_type.QUIVER,-1,leather.type,leather.index,false,1)[1])
 assert(dfhack.items.moveToGround(quiver,phase3_floor(1)));phase3_sq.positions[idx].equipment.quiver=quiver.id
end
phase3_sq.supplies.carry_food=0;phase3_sq.supplies.carry_water=df.squad_water_level_type.NoWater
print(require('json').encode({existing_external=phase3_existing_external,external_id=phase3_ext.id,squad_id=phase3_sq.id,
    unit_a=phase3_a.id,unit_b=phase3_b.id,weapon_subtype=weapon.item_subtype,iron_index=iron.index,ammo_subtype=ammo.item_subtype,route_id=phase3_route.id,cart_route_id=phase3_cart.id,free_id=free.id,free_pos=copyall(free.pos),
    burrow_id=phase3_burrow.id,pending_id=pending.id,pending_pos=copyall(pending.pos),routine_count=#phase3_sq.schedule.routine}))
'''))
    results['military_fixture']=military_fixture
    value=record('equipment_three_states');require(len(value['squads'])==1,str(value))
    require(value['squads'][0]['ammo_missing']==25,'Fixture must have exactly 25 missing iron bolts')
    states={s['state'] for s in value['squads'][0]['slots']};require({1,2,3}<=states,str(value))
    require(status(client)['fortress_squads']==1 and status(client)['total_world_squads']==military_fixture['existing_external']+2,'External squad leaked into production snapshot')
    def slot(value,unit,kind):
        return next(s for s in value['squads'][0]['slots'] if s['unit']==unit and s['slot']==kind)
    free_slot=slot(value,setup['citizen'],1)
    require(free_slot['state']==2 and free_slot['missing']==0 and not free_slot['craftable'] and
            {k:free_slot[k] for k in ('x','y','z')}==military_fixture['free_pos'],str(free_slot))
    results['free_stock_pending']={'item_id':military_fixture['free_id'],'slot':free_slot,'passed':True}
    lua(client,"for _,v in ipairs(phase3_u.inventory) do if v.item.id==phase3_worn.id then v.mode=df.inv_item_role_type.StuckIn end end")
    stuck=slot(record('stuck_in'),setup['citizen'],0)
    require(stuck['state']==2 and stuck['missing']==0,'StuckIn weapon incorrectly counted as Equipped')
    results['stuck_in_excluded']={'slot':stuck,'passed':True}
    lua(client,"for _,v in ipairs(phase3_u.inventory) do if v.item.id==phase3_worn.id then v.mode=df.inv_item_role_type.Weapon end end")
    def command(cmd,squad_id,unit_id=-1,slot_kind=-1):
        lua(client,f"phase3_cmd_result=nil;dfhack.timeout(1,'frames',function() phase3_cmd_result=phase3_probe('command',{cmd},{squad_id},{unit_id},{slot_kind}) end)")
        advance(client,game,count=4)
        return lua(client,'print(phase3_cmd_result)')
    ext_hash_before=lua(client,f"print(phase3_probe('squad_hash',{military_fixture['external_id']}))")
    ext_before=lua(client,"print(require('json').encode({entity=phase3_ext.entity_id,alias=phase3_ext.alias,routine=phase3_ext.cur_routine_idx,schedule=#phase3_ext.schedule.routine,positions=#phase3_ext.positions}))")
    rejections=[command(c,military_fixture['external_id']) for c in (17,18,19)]
    ext_after=lua(client,"print(require('json').encode({entity=phase3_ext.entity_id,alias=phase3_ext.alias,routine=phase3_ext.cur_routine_idx,schedule=#phase3_ext.schedule.routine,positions=#phase3_ext.positions}))")
    ext_hash_after=lua(client,f"print(phase3_probe('squad_hash',{military_fixture['external_id']}))")
    require(rejections==['false']*3 and ext_before==ext_after and ext_hash_before==ext_hash_after,str(rejections))
    results['external_isolation']={'rejected_commands':rejections,'struct_hash_before':ext_hash_before,'struct_hash_after':ext_hash_after,'external_before':json.loads(ext_before),'external_after':json.loads(ext_after),'passed':True}
    click(633,18)
    record('m4_open')
    # Select Constant training as the active and edited routine.
    click(85,239);click(85,309)
    state=memory(client)['squads'][0];require(state['routine']==2,'SDL SetSquadRoutine missed')
    def brush(button_x,first,last):
        click(button_x,137)
        x0=min(311+88*first,1248);x1=min(311+88*last,1248)
        move(x0,227);send('button',x0,227,True);advance(client,game,count=3)
        move(x1,227);send('button',x1,227,False);advance(client,game,count=4)
    brush(143,0,11) # Train all 12 months in one SDL drag.
    schedule=memory(client)['squads'][0]['schedule'][2]
    require(all(len(m['orders'])==1 and 'trainst' in m['orders'][0]['type'] for m in schedule),'12-month Train brush missed')
    brush(203,3,5) # DefendBurrow.
    brush(323,6,8) # ReadyStandby.
    brush(102,9,11) # OffDuty.
    schedule=memory(client)['squads'][0]['schedule'][2]
    for i,m in enumerate(schedule):
        if i<3: require(len(m['orders'])==1 and 'trainst' in m['orders'][0]['type'],str(m))
        elif i<6: require(len(m['orders'])==1 and m['orders'][0].get('burrows')==[military_fixture.get('burrow_id',0)],str(m))
        elif i<9:
            expected=json.loads(lua(client,"print(require('json').encode({sleep=df.squad_sleep_option_type.InBarracksAtNeed,uniform=df.squad_civilian_uniform_type.Regular}))"))
            require(not m['orders'] and m['sleep']==expected['sleep'] and m['uniform']==expected['uniform'],str(m))
        else:
            expected=int(lua(client,'print(df.squad_civilian_uniform_type.Civilian)'))
            require(not m['orders'] and m['uniform']==expected,str(m))
    brush(263,1,2) # PatrolRoute uses plotinfo.waypoints.routes, not hauling.routes.
    schedule=memory(client)['squads'][0]['schedule'][2]
    require(all(len(schedule[i]['orders'])==1 and 'patrol_routest' in schedule[i]['orders'][0]['type'] and
                schedule[i]['orders'][0]['route']==military_fixture['route_id'] for i in (1,2)),str(schedule))
    results['patrol_route']={'route_id':military_fixture['route_id'],'different_hauling_id':military_fixture['cart_route_id'],
        'months':[1,2],'actual_orders':[schedule[i]['orders'][0] for i in (1,2)],'passed':True}
    results['schedule_brush']={'input':'SDL mouse down, horizontal drag, release','active_routine':2,'routine_months':schedule,'passed':True}
    click(271,100) # Assign & Gaps.
    record('m4_equipment')
    click(459,231) # Ground-assigned helmet.
    focused=json.loads(lua(client,"local c=df.global.cursor;print(require('json').encode({x=c.x,y=c.y,z=c.z}))"))
    require(focused==military_fixture['pending_pos'],str(focused))
    results['pending_item_focus']={'actual':focused,'expected':military_fixture['pending_pos'],'passed':True}
    def soldier_click(row):
        # Scroll the action column into view through real SDL wheel events.
        # The SDL backend reverses wheel X before forwarding it to ImGui.
        move(1100,315);send('wheel',0,100);advance(client,game,count=4)
        import struct
        send('capture_arm');advance(client,game,count=3)
        bitmap=(runtime.parents[2]/'capture.bmp').read_bytes()
        offset=struct.unpack_from('<I',bitmap,10)[0];width,height=struct.unpack_from('<ii',bitmap,18)
        bits=struct.unpack_from('<H',bitmap,28)[0];stride=((width*bits+31)//32)*4
        # M4's feedback banner has a green outer border at x=23..24. The ordinary
        # squad tab at this position has a gold border (red >= green).
        banner=False
        for y in range(119,129):
            for x in (23,24):
                b,g,r=bitmap[offset+(height-1-y)*stride+x*(bits//8):offset+(height-1-y)*stride+x*(bits//8)+3]
                banner|=g>80 and g>r*1.25 and g>b*1.15
        results.setdefault('soldier_clicks',[]).append({'row':row,'banner':banner,'x':1200,'y':231+42*row+(35 if banner else 0)})
        click(1200,231+42*row+(35 if banner else 0))

    # Replenish the later soldier B first, with the whole-soldier SDL button.
    # A and B have identical weapon requirements; each quiver is already assigned.
    before_orders=memory(client)['orders'];before_missing=probe()['squads'][0]['craftable']
    soldier_click(2)
    value=record('later_soldier_b');b_orders=memory(client)['orders'][len(before_orders):]
    make_weapon=int(lua(client,'print(df.job_type.MakeWeapon)'))
    make_ammo=int(lua(client,'print(df.job_type.MakeAmmo)'))
    require(len(b_orders)==1 and b_orders[0]['job']==make_weapon and b_orders[0]['total']==b_orders[0]['left']==1 and
            b_orders[0]['subtype']==military_fixture['weapon_subtype'] and b_orders[0]['mat']==0 and b_orders[0]['index']==military_fixture['iron_index'],str(b_orders))
    require(value['squads'][0]['craftable']==before_missing-1,'Soldier B must reserve exactly its own missing piece')
    require(not slot(value,military_fixture['unit_b'],0)['craftable'] and slot(value,military_fixture['unit_a'],0)['craftable'],str(value))
    soldier_click(2);refresh()
    require(memory(client)['orders']==before_orders+b_orders,'Repeat soldier B click duplicated orders')
    soldier_click(1)
    value=record('earlier_soldier_a');a_orders=memory(client)['orders'][len(before_orders)+1:]
    require(len(a_orders)==1 and a_orders[0]['job']==make_weapon and a_orders[0]['total']==a_orders[0]['left']==1,str(a_orders))
    require(not slot(value,military_fixture['unit_a'],0)['craftable'] and not slot(value,military_fixture['unit_b'],0)['craftable'],str(value))
    require(value['squads'][0]['craftable']==before_missing-2,'Soldier A must retain and fill its own missing piece')
    after_single=memory(client)['orders'];soldier_click(1);refresh()
    require(memory(client)['orders']==after_single,'Repeat soldier A click duplicated orders')
    require(not any(o['job']==make_ammo for o in b_orders+a_orders),'Single-soldier replenishment included squad ammunition')
    results['target_reservations']={'input':'SDL whole-soldier replenish: B, B, A, A','unit_a':military_fixture['unit_a'],
        'unit_b':military_fixture['unit_b'],'b_orders':b_orders,'a_orders':a_orders,'b_net_zero_a_still_missing':True,
        'single_soldier_ammo_orders':0,'duplicate_orders':0,'passed':True}
    before_count=len(memory(client)['orders']);click(1176,100)
    value=record('replenished');after_orders=memory(client)['orders']
    require(len(after_orders)>before_count and value['squads'][0]['craftable']==0 and not value['squads'][0]['ammo_craftable'],str(value))
    ammo_orders=[o for o in after_orders[before_count:] if o['job']==make_ammo]
    require(len(ammo_orders)==1 and ammo_orders[0]['total']==ammo_orders[0]['left']==1 and
            ammo_orders[0]['subtype']==military_fixture['ammo_subtype'] and ammo_orders[0]['mat']==0 and ammo_orders[0]['index']==military_fixture['iron_index'],str(ammo_orders))
    require(not any(o['job']==int(lua(client,'print(df.job_type.MakeShield)')) for o in after_orders[before_count:]),'Free shield was ordered again')
    results['ammo_batch']={'quota':25,'orders':ammo_orders,'passed':True}
    require(command(19,military_fixture['squad_id'])=='false','Second replenish unexpectedly changed world')
    require(memory(client)['orders']==after_orders,'Second replenish added duplicate work orders')
    results['equipment_replenish']={'before_orders':before_count,'after_orders':len(after_orders),'new_orders':after_orders[before_count:],
        'craftable_after':0,'duplicate_orders':0,'passed':True}
    click(495,137) # Forward to M3.
    move(500,300)
    hover=json.loads(lua(client,"print(require('json').encode({tracking=df.global.enabler.tracking_on,x=df.global.gps.precise_mouse_x,y=df.global.gps.precise_mouse_y}))"))
    require(hover['tracking']==0 and hover['x']==-1 and hover['y']==-1,str(hover))
    results['m4_to_m3']={'mouse_after_jump':hover,'passed':True}

    special=json.loads(lua(client,r'''
local civ=df.historical_entity.find(df.global.plotinfo.civ_id)
local training=assert(civ.resources.training_weapon_type[0]);local pick=assert(civ.resources.digger_type[0])
local excluded=0
for _,item in ipairs(df.global.world.items.all) do
 if item:getType()==df.item_type.WEAPON and (item:getSubtype()==training or item:getSubtype()==pick) then
  item.flags.forbid=true;excluded=excluded+1
 end
end
local wood=assert(dfhack.matinfo.find('PLANT:OAK:WOOD'));local iron=assert(dfhack.matinfo.find('INORGANIC:IRON'))
for _,entry in ipairs({{idx=2,subtype=training,mat=wood,class=df.entity_material_category.Wood},{idx=3,subtype=pick,mat=iron,class=df.entity_material_category.Pick}}) do
 local v=phase3_sq.positions[entry.idx].equipment.uniform[df.uniform_category.weapon]
 for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 v:insert('#',{new=df.squad_uniform_spec,item_subtype=entry.subtype,mattype=entry.mat.type,matindex=entry.mat.index,material_class=entry.class})
end
print(require('json').encode({training=training,pick=pick,wood_type=wood.type,wood_index=wood.index,iron_index=iron.index,excluded_existing_weapons=excluded}))
'''))
    value=record('training_and_pick_craftable')
    require(all(slot(value,military_fixture[key],0)['craftable'] for key in ('unit_a','unit_b')),str(value))
    click(633,18);refresh()
    previous=memory(client)['orders'];soldier_click(1);refresh();soldier_click(2);refresh()
    generated=memory(client)['orders'][len(previous):]
    require(len(generated)==2 and all(o['job']==make_weapon and o['total']==o['left']==1 for o in generated),str(generated))
    training_order=next(o for o in generated if o['subtype']==special['training'])
    pick_order=next(o for o in generated if o['subtype']==special['pick'])
    require(training_order['mat']==special['wood_type'] and training_order['index']==special['wood_index'] and
            pick_order['mat']==0 and pick_order['index']==special['iron_index'],str(generated))
    results['training_weapon_and_pick']={'specs':special,'craftable_before':True,'orders':generated,'passed':True}

    # Keep the existing SDL scenarios intact. A second native squad isolates
    # matching/batch boundary fixtures and remains present for disk reload.
    boundary=json.loads(lua(client,r'''
local w=df.global.world;local p=df.global.plotinfo;local e=df.historical_entity.find(p.group_id)
local a=df.entity_position_assignment:new();a.id=e.positions.next_assignment_id;e.positions.next_assignment_id=a.id+1
 a.position_id=phase3_captain_assignment.position_id;a.position_vector_idx=phase3_captain_assignment.position_vector_idx
 e.positions.assignments:insert('#',a)
phase3_sq2=assert(dfhack.military.makeSquad(a.id));phase3_sq2.alias='Phase3 Boundary Squad'
phase3_pair={}
for _,u in ipairs(w.units.active) do
 if dfhack.units.isCitizen(u) and not dfhack.units.isChild(u) and u.military.squad_id==-1 then table.insert(phase3_pair,u) end
end
assert(#phase3_pair>=2)
for i=1,2 do assert(dfhack.military.addToSquad(phase3_pair[i].id,phase3_sq2.id,i)) end
phase3_sq2.supplies.carry_food=0;phase3_sq2.supplies.carry_water=df.squad_water_level_type.NoWater
function phase3_clear_boundary()
 for _,pos in ipairs(phase3_sq2.positions) do for _,v in ipairs(pos.equipment.uniform) do
  for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
 end end
end
function phase3_boundary_spec(idx,category,subtype,matclass,explicit)
 local s=df.squad_uniform_spec:new();s.item_subtype=subtype;s.material_class=matclass
 -- Native constructor initializes matindex to 0, which is an actual filter.
 s.mattype=-1;s.matindex=-1
 if explicit then local m=assert(dfhack.matinfo.find(explicit));s.mattype=m.type;s.matindex=m.index end
 phase3_sq2.positions[idx].equipment.uniform[category]:insert('#',s);return s
end
function phase3_forbid(type)
 for _,item in ipairs(w.items.all) do if item:getType()==type then item.flags.forbid=true end end
end
function phase3_item(type,subtype,token)
 local m=assert(dfhack.matinfo.find(token));local item=assert(dfhack.items.createItem(phase3_u,type,subtype,m.type,m.index,false,1)[1])
 assert(dfhack.items.moveToGround(item,phase3_floor(1)));return item
end
-- Earlier manufacturing scenarios must not supply these isolated demands.
phase3_saved_left={}
for _,o in ipairs(w.manager_orders.all) do phase3_saved_left[o.id]=o.amount_left;o.amount_left=0 end
local civ=df.historical_entity.find(p.civ_id)
local gloves=nil;for _,id in ipairs(civ.resources.gloves_type) do if w.raws.itemdefs.gloves[id].props.flags.METAL then gloves=id;break end end
local armor=nil;for _,id in ipairs(civ.resources.armor_type) do if w.raws.itemdefs.armor[id].props.flags.METAL then armor=id;break end end
assert(gloves and armor)
print(require('json').encode({squad_id=phase3_sq2.id,unit_a=phase3_pair[1].id,unit_b=phase3_pair[2].id,
 shield=civ.resources.shield_type[0],helm=civ.resources.helm_type[0],gloves=gloves,armor=armor,weapon=civ.resources.weapon_type[0]}))
'''))
    results['boundary_fixture']=boundary
    def boundary_squad(value): return next(q for q in value['squads'] if q['id']==boundary['squad_id'])
    def boundary_slot(value,unit,kind): return next(s for s in boundary_squad(value)['slots'] if s['unit']==unit and s['slot']==kind)
    lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
-- Remove the earlier squad's shield demand so only these two soldiers compete.
local v=phase3_sq.positions[1].equipment.uniform[df.uniform_category.shield]
for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor)
phase3_boundary_spec(2,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:IRON')
phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:STEEL')
''')
    matched=record('bipartite_free_shields')
    shields=[boundary_slot(matched,boundary[k],1) for k in ('unit_a','unit_b')]
    require(all(s['state']==2 and s['missing']==0 and not s['craftable'] for s in shields),str(shields))
    previous=memory(client)['orders'];require(command(19,boundary['squad_id'],-1,1)=='false','Matched free shields generated orders')
    require(memory(client)['orders']==previous,'Free-stock matching changed order queue')
    results['bipartite_free_stock']={'inventory':['IRON shield','STEEL shield'],'a_accepts':'any military metal','b_accepts':'IRON',
        'slots':shields,'new_orders':0,'passed':True}

    # All of one soldier's specs stay available to later physical augmentations.
    results['owned_and_free_shields']=[]
    for worn in (True,False):
        lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor)
local specific=phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_owned_iron=phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:IRON')
if {str(worn).lower()} then assert(dfhack.items.moveToInventory(phase3_owned_iron,phase3_pair[1],df.inv_item_role_type.Weapon,0))
else specific.assigned:insert('#',phase3_owned_iron.id) end
phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:STEEL')
''')
        slot=boundary_slot(record('owned_and_free_shields_'+str(worn)),boundary['unit_a'],1)
        require(slot['state']==2 and slot['missing']==0 and slot['assigned']==1 and slot['worn']==int(worn) and not slot['craftable'],str(slot))
        previous=memory(client)['orders']
        require(command(19,boundary['squad_id'],boundary['unit_a'],1)=='false' and memory(client)['orders']==previous,'Owned iron/free steel duplicated orders')
        results['owned_and_free_shields'].append({'worn':worn,'slot':slot,'net_shortage':0,'new_orders':0,'passed':True})
        lua(client,'assert(dfhack.items.moveToGround(phase3_owned_iron,phase3_floor(1)))')

    lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_boundary_spec(2,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor)
phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:IRON')
phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:STEEL')
phase3_spare_iron=phase3_order(df.job_type.MakeShield);phase3_spare_iron.item_subtype={boundary['shield']}
local iron=assert(dfhack.matinfo.find('INORGANIC:IRON'));phase3_spare_iron.mat_type=iron.type;phase3_spare_iron.mat_index=iron.index
''')
    physical=record('physical_shields_before_pending_iron')
    shields=[boundary_slot(physical,boundary[k],1) for k in ('unit_a','unit_b')]
    require(all(s['state']==2 and s['missing']==0 and not s['craftable'] for s in shields),str(shields))
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],-1,1)=='false' and memory(client)['orders']==previous,'Physical stock precedence duplicated orders')
    results['physical_before_pending']={'slots':shields,'assigned_pending':2,'net_shortage':[0,0],'new_orders':0,'passed':True}

    # A giant-made physical helmet and a giant-targeted order both fail a
    # dwarf's armor fit check. Matching-size stock and default orders do fit.
    armor_fit=json.loads(lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.HELM)
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeHelm then o.amount_left=0 end end
phase3_boundary_spec(1,df.uniform_category.head,{boundary['helm']},df.entity_material_category.Armor,'INORGANIC:IRON')
local w=df.global.world;local dwarf=phase3_pair[1].race;local dwarf_size=w.raws.creatures.all[dwarf].adultsize
local giant=nil
for i,r in ipairs(w.raws.creatures.all) do if r.creature_id=='GIANT' and r.adultsize>dwarf_size*2 then giant=i;break end end
assert(giant,'No native giant race')
phase3_giant_race=giant
phase3_big_helm=phase3_item(df.item_type.HELM,{boundary['helm']},'INORGANIC:IRON');phase3_big_helm.maker_race=giant
assert(phase3_big_helm:getMakerRace()==giant)
print(require('json').encode({{soldier_race=dwarf,soldier_size=dwarf_size,maker_race=giant,maker_size=w.raws.creatures.all[giant].adultsize,item=phase3_big_helm.id}}))
'''))
    oversized_item=boundary_slot(record('giant_helmet_stock_rejected'),boundary['unit_a'],2)
    require(oversized_item['missing']==1 and oversized_item['craftable'],str(oversized_item))
    lua(client,'phase3_big_helm.maker_race=-1')
    unknown_maker=boundary_slot(record('unknown_maker_helmet_rejected'),boundary['unit_a'],2)
    require(unknown_maker['missing']==1 and unknown_maker['craftable'],str(unknown_maker))
    lua(client,'phase3_big_helm.maker_race=phase3_giant_race')
    lua(client,f'''
phase3_big_helm_order=phase3_order(df.job_type.MakeHelm);phase3_big_helm_order.item_subtype={boundary['helm']}
local iron=assert(dfhack.matinfo.find('INORGANIC:IRON'))
phase3_big_helm_order.mat_type=iron.type;phase3_big_helm_order.mat_index=iron.index;phase3_big_helm_order.specdata.race=phase3_giant_race
''')
    oversized_order=boundary_slot(record('giant_helmet_order_rejected'),boundary['unit_a'],2)
    require(oversized_order['missing']==1 and oversized_order['craftable'],str(oversized_order))
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],boundary['unit_a'],2)=='true','Dwarf-sized helmet not ordered')
    dwarf_orders=memory(client)['orders'][len(previous):]
    require(len(dwarf_orders)==1 and dwarf_orders[0]['race']==-1 and dwarf_orders[0]['left']==1,str(dwarf_orders))
    dwarf_pending=boundary_slot(record('dwarf_helmet_order_covers'),boundary['unit_a'],2)
    require(dwarf_pending['missing']==1 and not dwarf_pending['craftable'] and '已在途生产' in dwarf_pending['summary'],str(dwarf_pending))
    require(command(19,boundary['squad_id'],boundary['unit_a'],2)=='false','Dwarf helmet duplicated')
    lua(client,'phase3_big_helm.maker_race=phase3_pair[1].race')
    fitted=boundary_slot(record('dwarf_helmet_stock_fits'),boundary['unit_a'],2)
    require(fitted['state']==2 and fitted['missing']==0 and not fitted['craftable'],str(fitted))
    # A nondefault citizen must receive an explicitly sized replacement order.
    lua(client,'''phase3_big_helm.flags.forbid=true
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeHelm then o.amount_left=0 end end
phase3_original_race=phase3_pair[1].race;phase3_pair[1].race=phase3_giant_race''')
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],boundary['unit_a'],2)=='true','Nondefault sized order not generated')
    giant_orders=memory(client)['orders'][len(previous):]
    require(len(giant_orders)==1 and giant_orders[0]['race']==armor_fit['maker_race'],str(giant_orders))
    giant_pending=boundary_slot(record('nondefault_helmet_order_covers'),boundary['unit_a'],2)
    require(giant_pending['missing']==1 and not giant_pending['craftable'],str(giant_pending))
    lua(client,'''phase3_pair[1].race=phase3_original_race
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeHelm then o.amount_left=0 end end''')
    results['armor_size_matching']={'fixture':armor_fit,'oversized_item':oversized_item,'unknown_maker':unknown_maker,'oversized_order':oversized_order,
        'default_orders':dwarf_orders,'in_flight_summary':dwarf_pending['summary'],'fitted_stock':fitted,
        'nondefault_orders':giant_orders,'passed':True}

    lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end
phase3_artifact=phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:IRON');phase3_artifact.flags.artifact=true
phase3_artifact_spec=phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_artifact_spec.item=phase3_artifact.id
phase3_boundary_spec(2,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')
    artifact_view=record('explicit_artifact_in_free_stock')
    specific=boundary_slot(artifact_view,boundary['unit_a'],1);generic=boundary_slot(artifact_view,boundary['unit_b'],1)
    require(specific['state']==2 and specific['required']==1 and specific['missing']==0 and not specific['craftable'],str(specific))
    require(generic['state']==3 and generic['missing']==1 and generic['craftable'],str(generic))
    lua(client,'phase3_artifact.flags.forbid=true')
    forbidden_artifact=boundary_slot(record('explicit_artifact_forbidden'),boundary['unit_a'],1)
    require(forbidden_artifact['missing']==1 and forbidden_artifact['state']==3,str(forbidden_artifact))
    lua(client,'phase3_artifact.flags.forbid=false;phase3_sq2.positions[2].equipment.uniform[df.uniform_category.shield][0].assigned:insert("#",phase3_artifact.id)')
    assigned_artifact=boundary_slot(record('explicit_artifact_assigned_elsewhere'),boundary['unit_a'],1)
    require(assigned_artifact['missing']==1,str(assigned_artifact))
    lua(client,'phase3_artifact.flags.artifact=false;phase3_artifact.flags.forbid=true')
    results['explicit_artifact_stock']={'artifact_flag_staged':True,'specific':specific,'generic':generic,'forbidden':forbidden_artifact,
        'assigned_elsewhere':assigned_artifact,'passed':True}

    lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end
local artifact=phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
artifact.item=1073741824
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')
    mixed_gap=boundary_slot(record('mixed_craftable_and_specific_gap'),boundary['unit_a'],1)
    require(mixed_gap['missing']==2 and mixed_gap['craftable'],str(mixed_gap))
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],boundary['unit_a'],1)=='true','Ordinary shield hidden by specific item gap')
    mixed_orders=memory(client)['orders'][len(previous):]
    require(len(mixed_orders)==1 and mixed_orders[0]['left']==1,str(mixed_orders))
    mixed_pending=boundary_slot(record('mixed_gap_ordinary_pending'),boundary['unit_a'],1)
    require(mixed_pending['missing']==2 and not mixed_pending['craftable'] and '在途' not in mixed_pending['summary'],str(mixed_pending))
    require(command(19,boundary['squad_id'],boundary['unit_a'],1)=='false','Mixed gap duplicated ordinary replacement')
    results['mixed_craftable_gap']={'slot':mixed_gap,'orders':mixed_orders,'covered':mixed_pending,'passed':True}
    lua(client,f'''
phase3_clear_boundary()
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor)
phase3_boundary_spec(2,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')

    # Cross-pool matching must move A from physical iron to pending steel so
    # restrictive B can use the only iron shield. Also exercise target reservations.
    results['joint_stock_and_pending']=[]
    for reserved in (False,True):
        lua(client,f'''
phase3_forbid(df.item_type.SHIELD)
phase3_joint_iron=phase3_item(df.item_type.SHIELD,{boundary['shield']},'INORGANIC:IRON')
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end
''')
        if reserved:
            lua(client,r'''
phase3_joint_iron.flags.forbid=true
local spec=phase3_sq2.positions[1].equipment.uniform[df.uniform_category.shield][0]
local steel=assert(dfhack.matinfo.find('INORGANIC:STEEL'));spec.mattype=steel.type;spec.matindex=steel.index
''')
            require(command(19,boundary['squad_id'],boundary['unit_a'],1)=='true','Target shield reservation missing')
            lua(client,'''local v=df.global.world.manager_orders.all;phase3_joint_order=v[#v-1]
local spec=phase3_sq2.positions[1].equipment.uniform[df.uniform_category.shield][0];spec.mattype=-1;spec.matindex=-1
phase3_joint_iron.flags.forbid=false
''')
        else:
            lua(client,f'''
phase3_joint_order=phase3_order(df.job_type.MakeShield);phase3_joint_order.item_subtype={boundary['shield']}
local m=assert(dfhack.matinfo.find('INORGANIC:STEEL'));phase3_joint_order.mat_type=m.type;phase3_joint_order.mat_index=m.index
''')
        matched=record('joint_free_and_pending_'+str(reserved))
        a=boundary_slot(matched,boundary['unit_a'],1);b=boundary_slot(matched,boundary['unit_b'],1)
        require(a['state']==3 and a['missing']==1 and not a['craftable'] and
                b['state']==2 and b['missing']==0 and not b['craftable'],str((a,b)))
        require(boundary_squad(matched)['craftable']==0,str(matched))
        previous=memory(client)['orders']
        require(command(19,boundary['squad_id'],-1,1)=='false' and memory(client)['orders']==previous,'Joint supply duplicated orders')
        results['joint_stock_and_pending'].append({'reserved':reserved,'slots':[a,b],'net_shortage':[0,0],'new_orders':0,'passed':True})
    # A's iron reservation precedes its steel reservation. After reducing A's
    # uniform, B must displace A from iron onto steel without losing A's coverage.
    results['reserved_cross_target_augmentation']=[]
    for reverse in (False,True):
        lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.SHIELD)
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:STEEL')
''')
        previous=memory(client)['orders']
        require(command(19,boundary['squad_id'],boundary['unit_a'],1)=='true','Two reservations not created')
        reservations=memory(client)['orders'][len(previous):]
        require(len(reservations)==2 and all(o['left']==1 for o in reservations),str(reservations))
        lua(client,f'''
local orders=df.global.world.manager_orders.all
local iron=assert(dfhack.matinfo.find('INORGANIC:IRON')).index
local a,b=#orders-2,#orders-1
if (orders[a].mat_index~=iron)~={str(reverse).lower()} then local tmp=orders[a];orders[a]=orders[b];orders[b]=tmp end
phase3_reserve_steel=orders[a].mat_index==iron and orders[b] or orders[a]
phase3_clear_boundary()
phase3_boundary_spec(1,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor)
phase3_boundary_spec(2,df.uniform_category.shield,{boundary['shield']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')
        matched=record('reserved_cross_target_'+str(reverse))
        shields=[boundary_slot(matched,boundary[k],1) for k in ('unit_a','unit_b')]
        require(all(s['missing']==1 and not s['craftable'] for s in shields) and boundary_squad(matched)['craftable']==0,str(shields))
        previous=memory(client)['orders']
        require(command(19,boundary['squad_id'],-1,1)=='false' and memory(client)['orders']==previous,'Reserved reassignment duplicated orders')
        lua(client,'phase3_reserve_steel.amount_left=0')
        reduced=record('reserved_target_preserved_'+str(reverse))
        protected=boundary_slot(reduced,boundary['unit_a'],1);uncovered=boundary_slot(reduced,boundary['unit_b'],1)
        require(not protected['craftable'] and uncovered['craftable'],str((protected,uncovered)))
        lua(client,'phase3_reserve_steel.amount_left=1')
        results['reserved_cross_target_augmentation'].append({'reversed':reverse,'orders':reservations,'slots':shields,
            'net_shortage':[0,0],'without_alternative':[protected,uncovered],'new_orders':0,'passed':True})
    lua(client,"for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeShield then o.amount_left=0 end end;phase3_joint_order.amount_left=1")
    lua(client,'''
phase3_forbid(df.item_type.SHIELD)
phase3_joint_order.amount_total=0;phase3_joint_order.amount_left=0
local iron=assert(dfhack.matinfo.find('INORGANIC:IRON'));phase3_joint_order.mat_type=iron.type;phase3_joint_order.mat_index=iron.index
''')
    unlimited=record('unlimited_shield_order')
    shields=[boundary_slot(unlimited,boundary[k],1) for k in ('unit_a','unit_b')]
    require(all(s['state']==3 and s['missing']==1 and not s['craftable'] for s in shields),str(shields))
    require(boundary_squad(unlimited)['craftable']==0,str(unlimited))
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],-1,1)=='false' and memory(client)['orders']==previous,'Infinite order duplicated finite orders')
    results['unlimited_pending_order']={'total':0,'left':0,'slots':shields,'net_shortage':[0,0],'new_orders':0,'passed':True}
    lua(client,'phase3_joint_order.amount_total=1;phase3_joint_order.amount_left=0')
    exhausted=record('exhausted_finite_shield_order')
    require(all(boundary_slot(exhausted,boundary[k],1)['craftable'] for k in ('unit_a','unit_b')),str(exhausted))
    results['unlimited_pending_order']['exhausted_finite_not_deducted']=True

    lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.AMMO)
phase3_ammo_specs={{}}
for _,token in ipairs({{'INORGANIC:IRON','INORGANIC:STEEL'}}) do
 local m=assert(dfhack.matinfo.find(token));local spec=df.squad_ammo_spec:new()
 spec.item_type=df.item_type.AMMO;spec.item_subtype={military_fixture['ammo_subtype']};spec.mattype=m.type;spec.matindex=m.index;spec.amount=25
 phase3_sq2.ammo.ammunition:insert('#',spec);table.insert(phase3_ammo_specs,spec)
end
local excess=phase3_item(df.item_type.AMMO,{military_fixture['ammo_subtype']},'INORGANIC:IRON');excess:setStackSize(50)
phase3_ammo_specs[1].assigned:insert('#',excess.id)
local free=phase3_item(df.item_type.AMMO,{military_fixture['ammo_subtype']},'INORGANIC:STEEL');free:setStackSize(25)
''')
    ammo=boundary_squad(record('multi_spec_ammo_free_stock'))
    require(ammo['ammo_assigned']==ammo['ammo_quota']==50 and ammo['ammo_missing']==0 and
            not ammo['ammo_craftable'] and '另有库内待领现货 25 支' in ammo['ammo_summary'],str(ammo))
    previous=memory(client)['orders']
    require(command(19,boundary['squad_id'],-1,10)=='false' and memory(client)['orders']==previous,'Covered ammo duplicated orders')
    results['multi_spec_ammo_pending']={k:ammo[k] for k in ('ammo_assigned','ammo_quota','ammo_missing','ammo_craftable','ammo_summary')}
    results['multi_spec_ammo_pending'].update(new_orders=0,passed=True)
    lua(client,'''
local v=phase3_sq2.ammo.ammunition;for i=#v-1,0,-1 do local old=v[i];v:erase(i);old:delete() end
phase3_forbid(df.item_type.AMMO)
''')

    # Two left gloves cannot cover one left and one right demand, including
    # when both left gloves are worn/assigned to the very same soldier.
    glove_fixture=json.loads(lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.GLOVES)
phase3_boundary_spec(1,df.uniform_category.gloves,{boundary['gloves']},df.entity_material_category.Armor,'INORGANIC:IRON')
phase3_lefts={{}}
for i=1,2 do
 local item=phase3_item(df.item_type.GLOVES,{boundary['gloves']},'INORGANIC:IRON');item:setGloveHandedness(2)
 assert(item:getGloveHandedness()==2);assert(dfhack.items.moveToInventory(item,phase3_pair[1],df.inv_item_role_type.Worn,0))
 table.insert(phase3_lefts,item)
end
print(require('json').encode({{ids={{phase3_lefts[1].id,phase3_lefts[2].id}},handedness={{phase3_lefts[1]:getGloveHandedness(),phase3_lefts[2]:getGloveHandedness()}}}}))
'''))
    same_hand=boundary_slot(record('two_left_gloves_worn'),boundary['unit_a'],5)
    require(same_hand['missing']==1 and same_hand['state']==3,str(same_hand))
    lua(client,f'''
assert(dfhack.items.moveToGround(phase3_lefts[2],phase3_floor(1)))
phase3_boundary_spec(2,df.uniform_category.gloves,{boundary['gloves']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')
    two_right=record('two_soldiers_missing_right_gloves')
    right_slots=[boundary_slot(two_right,boundary[k],5) for k in ('unit_a','unit_b')]
    require(all(s['missing']==1 and s['craftable'] for s in right_slots),str(right_slots))
    previous=memory(client)['orders'];require(command(19,boundary['squad_id'],-1,5)=='true','Right-hand deficits not enqueued')
    refresh();right_orders=memory(client)['orders'][len(previous):]
    make_gloves=int(lua(client,'print(df.job_type.MakeGloves)'))
    require(right_orders and all(o['job']==make_gloves for o in right_orders) and sum(o['left'] for o in right_orders)==2,str(right_orders))
    covered=record('right_glove_batches_reserved')
    require(all(not boundary_slot(covered,boundary[k],5)['craftable'] for k in ('unit_a','unit_b')),str(covered))
    require(command(19,boundary['squad_id'],-1,5)=='false','Repeated right-glove replenish duplicated orders')
    lua(client,f'''
for _,o in ipairs(df.global.world.manager_orders.all) do if o.job_type==df.job_type.MakeGloves then o.amount_left=0 end end
for _,item in ipairs(phase3_lefts) do assert(dfhack.items.moveToGround(item,phase3_floor(1))) end
phase3_clear_boundary();phase3_forbid(df.item_type.GLOVES)
phase3_boundary_spec(1,df.uniform_category.gloves,{boundary['gloves']},df.entity_material_category.Armor,'INORGANIC:IRON')
''')
    empty_pair=boundary_slot(record('one_soldier_missing_glove_pair'),boundary['unit_a'],5)
    require(empty_pair['missing']==2 and empty_pair['craftable'],str(empty_pair))
    previous=memory(client)['orders'];require(command(19,boundary['squad_id'],boundary['unit_a'],5)=='true','Glove pair not enqueued')
    pair_orders=memory(client)['orders'][len(previous):]
    require(len(pair_orders)==1 and pair_orders[0]['job']==make_gloves and pair_orders[0]['total']==pair_orders[0]['left']==1,str(pair_orders))
    refresh();require(not boundary_slot(probe(),boundary['unit_a'],5)['craftable'],'One batch failed to offset both hands')
    require(command(19,boundary['squad_id'],boundary['unit_a'],5)=='false','Repeated glove-pair replenish duplicated orders')
    results['glove_hands']={'fixture':glove_fixture,'same_hand_slot':same_hand,'right_only_slots':right_slots,
        'right_only_orders':right_orders,'right_only_batches':2,'pair_orders':pair_orders,'pair_batches':1,'duplicate_orders':0,'passed':True}

    results['specific_paired_items']=[]
    for category,item_type,subtype,kind in (('gloves','GLOVES',boundary['gloves'],5),
                                           ('shoes','SHOES',int(lua(client,'print(df.historical_entity.find(df.global.plotinfo.civ_id).resources.shoes_type[0])')),6)):
        lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.{item_type})
phase3_specific_items={{}}
for i=1,2 do
 local item=phase3_item(df.item_type.{item_type},{subtype},'INORGANIC:IRON')
 if item:getType()==df.item_type.GLOVES then item:setGloveHandedness(i) end
 local spec=phase3_boundary_spec(1,df.uniform_category.{category},{subtype},df.entity_material_category.Armor,'INORGANIC:IRON');spec.item=item.id
 assert(dfhack.items.moveToInventory(item,phase3_pair[1],df.inv_item_role_type.Worn,0))
 table.insert(phase3_specific_items,item)
end
''')
        specific=boundary_slot(record('specific_worn_'+category),boundary['unit_a'],kind)
        require(specific['required']==2 and specific['missing']==0 and specific['worn']==2 and specific['state']==1,str(specific))
        lua(client,'for _,item in ipairs(phase3_specific_items) do assert(dfhack.items.moveToGround(item,phase3_floor(1)));item.flags.forbid=true end')
        results['specific_paired_items'].append({'type':item_type,'slot':specific,'passed':True})

    results['metal_preference_pending']=[]
    for material_class,category,subtype,kind,item_type in (('Armor','body',boundary['armor'],3,'ARMOR'),
                                                         ('WeaponMelee','weapon',boundary['weapon'],0,'WEAPON')):
        lua(client,f'''
phase3_clear_boundary();phase3_forbid(df.item_type.{item_type})
for _,item in ipairs(df.global.world.items.all) do if item:getType()==df.item_type.BAR then item.flags.forbid=true end end
phase3_boundary_spec(1,df.uniform_category.{category},{subtype},df.entity_material_category.{material_class})
''')
        before_metal=record('metal_'+material_class+'_no_bars')
        require(boundary_slot(before_metal,boundary['unit_a'],kind)['craftable'],str(before_metal))
        previous=memory(client)['orders'];require(command(19,boundary['squad_id'],boundary['unit_a'],kind)=='true','Iron fallback not enqueued')
        iron_orders=memory(client)['orders'][len(previous):]
        require(len(iron_orders)==1 and iron_orders[0]['mat']==0 and iron_orders[0]['index']==military_fixture['iron_index'] and
                iron_orders[0]['total']==iron_orders[0]['left']==1,str(iron_orders))
        lua(client,"phase3_steel_bar=phase3_item(df.item_type.BAR,-1,'INORGANIC:STEEL');assert(not phase3_steel_bar.flags.forbid)")
        with_steel=record('metal_'+material_class+'_steel_added')
        metal_slot=boundary_slot(with_steel,boundary['unit_a'],kind)
        require(not metal_slot['craftable'] and boundary_squad(with_steel)['craftable']==0,
                'Steel stock invalidated a compatible in-flight iron order: '+str(metal_slot))
        previous=memory(client)['orders'];repeat=command(19,boundary['squad_id'],boundary['unit_a'],kind)
        require(repeat=='false' and memory(client)['orders']==previous,'Steel stock caused duplicate order')
        results['metal_preference_pending'].append({'material_class':material_class,'iron_order':iron_orders[0],
            'steel_bar_added':True,'slot':metal_slot,'net_craftable_missing':0,'repeat_result':False,'duplicate_orders':0,'passed':True})
    lua(client,'''for _,o in ipairs(df.global.world.manager_orders.all) do
 if phase3_saved_left[o.id]~=nil then o.amount_left=phase3_saved_left[o.id] end
end''')
    require(command(18,boundary['squad_id'])=='true','Second squad schedule brush failed')
    refresh();require(len(memory(client)['squads'])==2 and status(client)['fortress_squads']==2,'Two fortress squads not present before save')
    require(status(client)['total_world_squads']==military_fixture['existing_external']+3,'External fixture must coexist with two fortress squads')

    lua(client,'local v=df.global.world.squads.all;for i=#v-1,0,-1 do if v[i]==phase3_ext then v:erase(i);phase3_ext:delete();phase3_ext=nil;break end end')
    refresh()
    require(status(client)['total_world_squads']==military_fixture['existing_external']+2,'External fixture was not removed')
    results['external_isolation'].update(fortress_squads_before_save=2,external_fixture_removed=True)
    results['collection_sample_scope']='Four fresh periodic generations. Orders includes the shared inventory scan; military excludes it. last_snapshot_us is the latest frame after refresh and may reuse cached aggregates.'
    results['collection_samples']=[]
    for _ in range(4):
        refresh();s=status(client);results['collection_samples'].append({k:s[k] for k in ('last_orders_collect_us','last_military_collect_us','last_snapshot_us')})
    return memory(client)


def native_shutdown(port,runtime,game):
    work=runtime.parents[2]
    exit_path=work/('reload.exit' if (work/'game.exit').exists() else 'game.exit')
    # The wrapper may exit immediately after the second game; its written
    # exit marker is then the authoritative result of the native process.
    class ExitWatch:
        @property
        def returncode(self): return game.returncode
        def poll(self): return None if exit_path.exists() else game.poll()
    exit_watch=ExitWatch()
    with Client(port=port) as client:
        p1.verify_peer(client,runtime)
        # Use the native pause menu so the engine unloads the world in order.
        # Directly setting a fortress viewscreen's QUIT skips this cleanup.
        rpc(client,'chronicle-ui',['disable']);p1.base_frames(client,game,count=8)
        rpc(client,'unload',['chronicle-ui'])
        lua(client,"require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'OPTIONS')")
        p1.base_frames(client,game,count=4)
        def native_click(x,y):
            lua(client,f"local g=df.global.gps;g.precise_mouse_x={x};g.precise_mouse_y={y};g.mouse_x=math.floor({x}/8);g.mouse_y=math.floor({y}/12);require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'_MOUSE_L')")
        native_click(640,454) # Native Quit without saving, after completed quicksave.
        p1.base_frames(client,game,count=4)
        require(lua(client,'print(df.global.game.main_interface.options.fort_quit_without_saving_confirm)')=='true','Native quit confirmation missing')
        lua(client,"phase3_input('capture_stop')")
        wait_for(game,'Render probe detached on SDL thread',lambda:lua(client,"print(phase3_input('capture_stopped'))")=='true')
        native_click(432,442) # Confirm Quit.
        def terminal_state():
            if exit_path.exists(): return 'process_exited'
            try: return 'title' if 'viewscreen_titlest' in p2.native_state(client)['screen'] else None
            except (OSError,ProtocolError): return None
        state=wait_for(exit_watch,'Native quit or return to title',terminal_state,60)
        if state=='title': native_click(630,658) # Native title menu Quit.
        wait_for(exit_watch,'Normal game exit',lambda:exit_path.exists(),30)
        return {'method':'Native Options -> Quit without saving after quicksave; title Quit if needed',
                'verified_peer':str(runtime),'terminal_state':state,'exit_code':int(exit_path.read_text())}


def run_case(results, work, unit):
    runtime=work/'steamapps/common/Dwarf Fortress';runtime.parent.mkdir(parents=True)
    shutil.copytree(p1.GAME,runtime,symlinks=True);shutil.copytree(p1.HACK/'hack',runtime/'hack',symlinks=True)
    (work/'steamapps/workshop').symlink_to(p1.WORKSHOP,target_is_directory=True)
    for name in ('dfhooks_dfhack.ini','dfhack-config','hack/plugins','data/chronicle-ui','prefs','save'):
        require((runtime/name).resolve().is_relative_to(work),f'Writable path escapes sandbox: {name}')
    (runtime/'dfhooks_dfhack.ini').write_text('./hack/libdfhooks_dfhack.so\n')
    (runtime/'home').mkdir();(runtime/'prefs').mkdir(exist_ok=True)
    (runtime/'prefs/portable.txt').touch();(runtime/'prefs/world_gen.txt').write_text(p1.POCKET_WORLD)
    config=runtime/'dfhack-config';config.mkdir(exist_ok=True)
    for name in ('chronicle-ui.json','chronicle-ui-glossary.json','remote-server.json'): (config/name).unlink(missing_ok=True)
    with socket.socket() as sock: sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    (config/'remote-server.json').write_text(json.dumps({'allow_remote':False,'port':port})+'\n')
    results.update(rpc_port=port,systemd_unit=unit,runtime=str(runtime))
    results['install_output']=checked(sandbox(work,runtime)+['bash',str(ROOT/'scripts/install_mod.sh'),'--install','--game-dir',str(runtime),'--dfhack-dir',str(runtime),'--build-dir',str(ROOT/'build')])
    results['steam_mount_options']=checked(sandbox(work,runtime)+['findmnt','-T',str(p1.STEAM),'-n','-o','OPTIONS']).strip()
    require('ro' in results['steam_mount_options'].split(','),'Steam is writable in sandbox')
    results['artifact_sha256']={name:hashlib.sha256((ROOT/'build'/name).read_bytes()).hexdigest() for name in ('chronicle-ui.plug.so','libdfhooks_chronicle_ui.so','dfhooks_chronicle_ui.ini','modern_ui_frontend_tests','modern_ui_value_tests')}
    flags=shlex.split(checked(['pkg-config','--cflags','--libs','sdl2']))
    source=work/'input.cpp';library=work/'input.so';source.write_text(INPUT_MODULE)
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(library),
        '-I'+str(ROOT/'reference/dfhack/depends/lua/include'),str(runtime/'hack/liblua53.so'),str(runtime/'hack/libdfhack.so'),
        '-I'+str(ROOT/'reference/dfhack/library/include'),'-I'+str(ROOT/'include'),'-I'+str(ROOT/'src'),'-std=c++20','-DLINUX_BUILD','-DUSE_FMTLIB','-lfmt',*flags])
    source=work/'offline.cpp';offline=work/'offline';source.write_text(OFFLINE_REAGENT_PROBE)
    probe_flags=['-std=c++20','-DLINUX_BUILD','-DUSE_FMTLIB','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
        '-I'+str(ROOT/'include'),'-I'+str(ROOT/'src'),'-I'+str(ROOT/'reference/dfhack/library/include'),'-lfmt']
    checked(sandbox(work,runtime)+['g++','-O2',str(source),'-o',str(offline),*probe_flags,str(runtime/'hack/libdfhack.so'),'-Wl,-rpath,'+str(runtime/'hack')])
    results['offline_builtin_reagents']=json.loads(checked(sandbox(work,runtime)+[str(offline)]))
    source=work/'probe.cpp';probe_library=work/'probe.so';source.write_text(PROBE_MODULE)
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-std=c++20','-fvisibility=hidden','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',str(source),'-o',str(probe_library),
        '-I'+str(ROOT/'include'),'-I'+str(ROOT/'src'),'-I'+str(ROOT/'reference/dfhack/depends/lua/include'),
        '-I'+str(ROOT/'reference/dfhack/library/include'),'-DLINUX_BUILD','-DUSE_FMTLIB',str(runtime/'hack/liblua53.so'),str(runtime/'hack/libdfhack.so'),'-lfmt','-ldl',*flags])
    (work/'xdg').mkdir(mode=0o700);(work/'asound.conf').write_text('pcm.!default { type null }\n')
    session=work/'game-session.sh'
    session.write_text('''#!/bin/bash
set -u
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase3-private ]] || exit 1
ulimit -c 0
# Tiny worlds can be rejected by the native generator. Retry only worldgen,
# in this disposable runtime, and keep every attempt's exit code as evidence.
for attempt in 1 2 3; do
    rm -rf save
    ./dwarfort -gen 1 12345 POCKET > "$P3_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    echo "$attempt $code" >> "$P3_WORK/worldgen-attempts.log"
    echo "$code" > "$P3_WORK/worldgen.exit"
    cp "$P3_WORK/worldgen-$attempt.log" "$P3_WORK/worldgen.log"
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P3_WORK/worldgen.done"
set +e
./dwarfort
echo $? > "$P3_WORK/game.exit"
while [[ ! -e "$P3_WORK/reload.request" ]]; do sleep 0.05; done
./dwarfort
echo $? > "$P3_WORK/reload.exit"
''');session.chmod(0o700)
    command=['systemd-run','--user','--scope','--quiet','--collect','--unit='+unit,'-p','MemoryMax=4G','-p','MemorySwapMax=512M',
        *sandbox(work,runtime),'/usr/bin/env','-u','DISPLAY','-u','WAYLAND_DISPLAY','-u','DBUS_SESSION_BUS_ADDRESS','-u','LD_PRELOAD','-u','LD_AUDIT',
        'HOME='+str(runtime/'home'),'XDG_CONFIG_HOME='+str(runtime/'home/.config'),'XDG_DATA_HOME='+str(runtime/'home/.local/share'),
        'XDG_CACHE_HOME='+str(runtime/'home/.cache'),'XDG_RUNTIME_DIR='+str(work/'xdg'),'WAYLAND_DISPLAY=phase3-private','QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11','SDL_RENDER_DRIVER=software','LIBGL_ALWAYS_SOFTWARE=1','SDL_AUDIODRIVER=dummy','ALSA_CONFIG_PATH='+str(work/'asound.conf'),
        'SteamAppId=975370','DFHACK_PORT='+str(port),'P3_WORK='+str(work),
        'LD_LIBRARY_PATH='+':'.join(map(str,[runtime,runtime/'hack',Path('/usr/lib'),p1.STEAM_LIBS,p1.STEAM_LIBS.parents[2]/'lib/x86_64-linux-gnu'])),
        '/usr/bin/dbus-run-session','--','/usr/bin/kwin_wayland','--virtual','--xwayland','--no-lockscreen','--no-global-shortcuts','--no-kactivities',
        '--width','1280','--height','800','--socket','phase3-private','--exit-with-session','/bin/bash "'+str(session)+'"']
    results['launch_command']=command;game=None
    try:
        with (work/'game.log').open('w') as log: game=subprocess.Popen(command,stdout=log,stderr=subprocess.STDOUT)
        def connect():
            if not (work/'worldgen.done').exists(): return None
            try: return Client(port=port,timeout=120)
            except (OSError,ProtocolError): return None
        with wait_for(game,'Worldgen and RPC startup',connect,150) as client:
            results['verified_peer']=p1.verify_peer(client,runtime)
            wait_for(game,'Native plugin startup',lambda:status(client)['rendered_frames']>60,30)
            results['private_display']=json.loads(lua(client,"print(require('json').encode({display=os.getenv('DISPLAY'),wayland=os.getenv('WAYLAND_DISPLAY'),xdg=os.getenv('XDG_RUNTIME_DIR')}))"))
            require(results['private_display']['wayland']=='phase3-private' and results['private_display']['display'] not in (':0',':0.0'),'Not a private display')
            results['game_cgroup']=lua(client,"local f=assert(io.open('/proc/self/cgroup'));print(f:read('*a'));f:close()")
            require(unit+'.scope' in results['game_cgroup'] and 'app-t3code' not in results['game_cgroup'],'Game inherited agent cgroup')
            lua(client,f'phase3_input=assert(package.loadlib({json.dumps(str(library))},"phase3_e2e_input"));phase3_input("window_id");phase3_input("focus");phase3_input("capture_arm")')
            lua(client,f'phase3_probe=assert(package.loadlib({json.dumps(str(probe_library))},"phase3_probe"))')
            p2.embark(client,game,results)
            before=exercise(client,game,runtime,results)
            results['pre_save']=before
            save=runtime/'save'
            require((save/'region1').is_dir(),'Generated region1 missing from portable save directory')
            old={str(p.relative_to(save)):p.stat().st_mtime_ns for p in save.rglob('*') if p.is_file()}
            results['quicksave_command']=rpc(client,'quicksave')
            def saved():
                current={str(p.relative_to(save)):p.stat().st_mtime_ns for p in save.rglob('*') if p.is_file()}
                complete=lua(client,"print(not df.global.plotinfo.main.autosave_request and df.global.plotinfo.main.autosave_timer==0 and df.global.plotinfo.main.save_progress.substage==df.save_substage.Finishing and dfhack.gui.matchFocusString('dwarfmode/Default'))")=='true'
                return current if complete and current!=old and any(p.endswith('.sav') for p in current) else None
            files=wait_for(game,'Real save completed on disk',saved,120)
            results['native_save_state']=json.loads(lua(client,"local m=df.global.plotinfo.main;print(require('json').encode({request=m.autosave_request,timer=m.autosave_timer,stage=m.save_progress.stage,substage=m.save_progress.substage,artifact_count=#df.global.world.artifacts.all}))"))
            results['disk_save']={'directory':'save','world_directory':'save/region1','file_count':len(files),'updated_files':sum(old.get(k)!=v for k,v in files.items()),
                'save_files':[{"path":k,"bytes":(save/k).stat().st_size,"sha256":hashlib.sha256((save/k).read_bytes()).hexdigest()} for k in files if k.endswith('.sav')], 'passed':True}
        results['first_shutdown']=native_shutdown(port,runtime,game)
        wait_for(game,'First game process exited',lambda:(work/'game.exit').exists())
        results['first_exit_code']=int((work/'game.exit').read_text());require(results['first_exit_code']==0,'Unexpected first game exit: '+str(results['first_exit_code']))
        (work/'reload.request').touch()
        with wait_for(game,'Reload RPC reconnect',connect,45) as client:
            p1.verify_peer(client,runtime)
            wait_for(game,'Reload title ready',lambda:status(client)['rendered_frames']>=60,30)
            lua(client,f'phase3_input=assert(package.loadlib({json.dumps(str(library))},"phase3_e2e_input"));phase3_input("window_id");phase3_input("focus");phase3_input("capture_arm")')
            advance(client,game,count=3)
            def continue_click(x,y):
                lua(client,f'phase3_input("warp",{x},{y});phase3_input("motion",{x},{y})')
                advance(client,game,count=3)
                lua(client,f'phase3_input("button",{x},{y},true)')
                advance(client,game,count=3)
                lua(client,f'phase3_input("button",{x},{y},false)')
                advance(client,game,count=8)
                results.setdefault('reload_navigation',[]).append(p2.native_state(client))
                print('reload navigation',results['reload_navigation'][-1],flush=True)
            continue_click(630,406)
            for _ in range(3):
                if 'viewscreen_titlest' in p2.native_state(client)['screen']: continue_click(630,430)
            wait_for(game,'Reload fortress and squad',lambda:status(client)['map_loaded'] and status(client)['fortress_squads']==2,120)
            after=memory(client)
            require(len(before['squads'])==len(after['squads'])==2,'Reload must compare exactly two fortress squads')
            require(before==after,'Disk reload changed work orders or military schedules')
            require(after['patrol_routes']==before['patrol_routes'] and after['hauling_routes']==before['hauling_routes'],'Route namespaces changed on reload')
            results['patrol_route']['persisted_after_reload']=True
            results['save_reload']={'launch':'./dwarfort + native Continue Playing','manager_orders_compared':len(after['orders']),
                'squads_compared':len(after['squads']),'survival_percent':100,'exact_match':True,'passed':True}
            results['post_reload_status']=status(client)
        results['reload_shutdown']=native_shutdown(port,runtime,game)
        results['session_exit_code']=game.wait(timeout=20)
        results['reload_exit_code']=int((work/'reload.exit').read_text());require(results['reload_exit_code']==0,'Unexpected reloaded game exit: '+str(results['reload_exit_code']))
    finally:
        results['native_exit_markers']={name:int((work/name).read_text()) for name in ('game.exit','reload.exit') if (work/name).exists()}
        if game is not None:
            subprocess.run(['systemctl','--user','stop',unit+'.scope'],capture_output=True,timeout=20)
            game.wait(timeout=10)
            results['systemd_unit_active_after_cleanup']=subprocess.run(['systemctl','--user','is-active',unit+'.scope'],capture_output=True,text=True,timeout=10).stdout.strip()
            require(results['systemd_unit_active_after_cleanup'] not in ('active','activating','deactivating'),'Sandbox scope did not stop')
        results['worldgen_attempts']=(work/'worldgen-attempts.log').read_text().splitlines() if (work/'worldgen-attempts.log').exists() else []
        results['worldgen_exit_code']=int((work/'worldgen.exit').read_text()) if (work/'worldgen.exit').exists() else None
        results['logs']={name:(work/name).read_text(errors='replace')[-6000:] for name in ('worldgen.log','game.log') if (work/name).exists()}
        for name in ('stderr.log','errorlog.txt'):
            if (runtime/name).exists(): results['logs'][name]=(runtime/name).read_text(errors='replace')[-6000:]
        results['last_native_screen_log']=(runtime/'stdout.log').read_text(errors='replace')[-2000:] if (runtime/'stdout.log').exists() else ''


def main():
    def interrupted(signum,_frame): raise InterruptedError(f'Received signal {signum}')
    signal.signal(signal.SIGTERM,interrupted)
    require(subprocess.run(['pgrep','-x','dwarfort'],capture_output=True).returncode==1,'Existing game must exit before isolation test')
    free=shutil.disk_usage(ROOT/'build').free;temp_free=shutil.disk_usage('/tmp').free
    require(min(free,temp_free)>=4*1024**3,'Insufficient disk or /tmp headroom')
    results={'timestamp_utc':datetime.now(timezone.utc).isoformat(),'environment':{'video_driver':'x11','renderer':'software','memory_max':'4G',
        'memory_swap_max':'512M','disk_free_bytes':free,'tmp_free_bytes':temp_free,'evidence_scope':'Real fortress, isolated fixtures in native DF memory, synthetic SDL events on private KWin/Xwayland; real save and fresh-process reload; no physical input/GPU claim.'}}
    root=p1.STEAM/'steamapps';before=p1.snapshot(root);failure=None;work=None;started=time.monotonic()
    results['steam_snapshot_root']=str(root);results['steam_snapshot_entries']=len(before)
    try:
        with tempfile.TemporaryDirectory(prefix='phase3-e2e-',dir='/tmp') as temp:
            work=Path(temp);run_case(results,work,f'df-ui-phase3-e2e-{os.getpid()}')
    except BaseException as exc:
        failure=exc;results['error']={'type':type(exc).__name__,'message':str(exc)}
    finally:
        after=p1.snapshot(root);changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
        results['steam_changed_paths']=changed;results['installations_unchanged']=not changed
        results['remaining_dwarfort_processes']=subprocess.run(['pgrep','-ax','dwarfort'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_compositor_processes']=subprocess.run(['pgrep','-af','kwin_wayland.*phase3-private'],capture_output=True,text=True).stdout.splitlines()
        results['temporary_directory_removed']=work is None or not work.exists();results['elapsed_seconds']=round(time.monotonic()-started,3)
        results['success']=failure is None and not changed and not results['remaining_dwarfort_processes'] and not results['remaining_compositor_processes'] and results['temporary_directory_removed']
        results['test_source_sha256']={str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in (Path(__file__),ROOT/'tests/frontend_regression_tests.cpp',ROOT/'src/sim/phase3_orders_military.cpp',ROOT/'src/sim/snapshot_collector.cpp',ROOT/'src/ui/m3_work_orders.cpp',ROOT/'src/ui/m4_military.cpp')}
        RESULTS.write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps({k:results[k] for k in ('success','installations_unchanged','remaining_dwarfort_processes','temporary_directory_removed','elapsed_seconds')},ensure_ascii=False))
    if failure: raise failure
    require(results['success'],'Cleanup or Steam integrity failed')


if __name__=='__main__': main()
