#!/usr/bin/env python3
"""Phase 9 isolated sandbox E2E verification:
- Demand-gated Phase 9 snapshots: nobles / trade / diplomacy / missions / justice / logs_artifacts
  generations == 0 & < 500 us median with M9 closed
- M9 Tab 0 Nobles (贵族内政 [N]): Bookkeeper precision (all_accurate) + eligible citizen noble
  appointment (Broker & Bookkeeper) with histfig_entity_link_positionst & history event verification
- M9 Tab 1 Trade & Barter (贸易商队 [T]): Trade Depot flags (trader_requested + anyone_can_trade),
  item haul mark (BringItemToDepot), and live Caravan Barter (Trade + OfferGift) with ownership &
  weight/value verification
- M9 Tab 2 Diplomacy & Petitions (外交请愿 [Y]): Active diplomat liaison import priority (0..4) +
  conclude meeting, plus Temple location petition & Visitor Residency petition approval
- M9 Tab 3 World Map Missions (世界远征 [G]): Squad Pillage mission dispatch (army_controller in both
  world & govt entity + squad_order_raid_sitest), pre-departure CancelSquadMission cleanup, and
  re-dispatch for save/reload persistence
- M9 Tab 4 Justice & Dungeon (司法地牢 [J]): Dungeon cage/chain capacity, witness interrogation
  scheduling (crime.reports), and suspect conviction (crime.sentenced + plotinfo.punishments)
- M9 Tab 5 & 6 Artifacts & Combat Logs (传世神器 [H] & 战报日志 [L]): Local artifact assignment to
  constructed DisplayFurniture pedestal, multi-line continuation report joining, search & zoom
- Modern ESC SaveAndReturnToTitle + Reload persistence across all Phase 9 mutations
- Host Steam immutability (steam_changed_count == 0) and zero residual processes/files.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import resource
import shlex
import shutil
import signal
import socket
import statistics
import subprocess
import tempfile
import time

import run_phase1_e2e as p1
import run_phase2_e2e as p2
import run_phase3_e2e as p3
import run_phase5_e2e as p5
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase9_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

UI_CAPTURE = p5.UI_CAPTURE.replace('PHASE5_', 'PHASE9_')
UI_CAPTURE = UI_CAPTURE.replace(
    '{U"设置","settings"},',
    '{U"内政","dock_nobles"},{U"贸易","dock_trade"},{U"外交","dock_dip"},'
    '{U"远征","dock_mis"},{U"司法","dock_jus"},{U"神器","dock_art"},{U"日志","dock_logs"},'
    '{U"保存并返回标题","save_title"},'
    '{U"最高精确","bk_prec_max"},{U"任命","btn_appoint"},{U"更换","btn_replace"},'
    '{U"交易员","pos_broker"},{U"贸易总管","pos_broker"},{U"簿记员","pos_bookkeeper"},{U"记账员","pos_bookkeeper"},{U"账房总管","pos_bookkeeper"},'
    '{U"搜索市民","hint_cand_search"},'
    '{U"Uristbroker","cand_broker"},{U"Uristkeeper","cand_bookkeeper"},'
    '{U"请求贸易总管驻场","chk_req_trader"},{U"允许任意市民交易","chk_any_trade"},'
    '{U"搜索货物","hint_haul_search"},{U"全选当前可运项","btn_haul_all"},{U"商队以物易物","btn_sub_barter"},'
    '{U"驻站待命","btn_caravan_ready"},{U"达成交易","btn_exec_trade"},'
    '{U"无偿赠礼","btn_exec_gift"},{U"强行扣押","btn_exec_seize"},'
    '{U"结束外交会谈","btn_end_meeting"},{U"4","btn_pri4"},'
    '{U"批准","btn_pet_approve"},{U"驳回","btn_pet_reject"},'
    '{U"劫掠物资","btn_kind_pillage"},{U"派遣远征","btn_dispatch_site"},{U"取消远征","btn_cancel_mis"},'
    '{U"传唤审讯","btn_interrogate"},{U"宣判定罪","btn_convict"},'
    '{U"本塞在场","btn_art_local"},{U"不陈列/未绑定","cmb_ped_none"},{U"Phase9Pedestal","opt_ped_target"},'
    '{U"检索战报与通告","hint_log_search"},{U"定位","btn_focus_loc"},'
    '{U"设置","settings"},'
)

UI_CAPTURE = UI_CAPTURE.replace(
    'if(std::strcmp(key,"piles")==0&&i>0&&letters[i-1].code==U\'链\')continue;',
    'if(std::strcmp(key,"piles")==0&&i>0&&letters[i-1].code==U\'链\')continue;\n'
    '            if((std::strcmp(key,"btn_appoint")==0||std::strcmp(key,"btn_pri4")==0||'
    'std::strcmp(key,"btn_interrogate")==0||std::strcmp(key,"btn_convict")==0)&&'
    '((i>0&&std::abs(letters[i-1].a.y-letters[i].a.y)<4&&letters[i].a.x-letters[i-1].b.x<12)||'
    '(i+label.size()<letters.size()&&std::abs(letters[i+label.size()].a.y-letters[i].a.y)<4&&'
    'letters[i+label.size()].a.x-letters[i+label.size()-1].b.x<12)))continue;'
)

INPUT_MODULE = p5.INPUT_MODULE.replace('phase5', 'phase9').replace('P5_WORK', 'P9_WORK').replace(p5.UI_CAPTURE, UI_CAPTURE)
INPUT_MODULE = INPUT_MODULE.replace(
    'static std::atomic<int> warp_x{-1},warp_y{-1};',
    'static std::atomic<int> warp_x{-1},warp_y{-1};\n'
    'static std::mutex pending_text_mtx;\n'
    'static std::vector<std::string> pending_texts;'
)
INPUT_MODULE = INPUT_MODULE.replace(
    'DEFINE_VMETHOD_INTERPOSE(void,render,()) {',
    '''DEFINE_VMETHOD_INTERPOSE(void,tidy_tile_cache,()) {
        INTERPOSE_NEXT(tidy_tile_cache)();
        std::vector<std::string> texts;
        { std::lock_guard<std::mutex> lk(pending_text_mtx); texts.swap(pending_texts); }
        if (!texts.empty()) {
            void* shim = dlopen("./hack/libdfhooks_chronicle_ui.so", RTLD_NOLOAD | RTLD_LAZY);
            using HooksEventFn = bool(*)(SDL_Event*);
            auto hooks_ev = shim ? reinterpret_cast<HooksEventFn>(dlsym(shim, "dfhooks_sdl_event")) : nullptr;
            const Uint32 wid = this->window ? SDL_GetWindowID(static_cast<SDL_Window*>(this->window)) : 0;
            if (hooks_ev) {
                for (const auto& txt : texts) {
                    SDL_Event ev{};
                    ev.type = SDL_TEXTINPUT;
                    ev.text.windowID = wid;
                    std::snprintf(ev.text.text, sizeof(ev.text.text), "%s", txt.c_str());
                    hooks_ev(&ev);
                }
            }
            if (shim) dlclose(shim);
        }
    }
    DEFINE_VMETHOD_INTERPOSE(void,render,()) {'''
)
INPUT_MODULE = INPUT_MODULE.replace(
    'INTERPOSE_HOOK(CaptureProbe,render).remove();capture_stopped.store(true);',
    'INTERPOSE_HOOK(CaptureProbe,tidy_tile_cache).remove();INTERPOSE_HOOK(CaptureProbe,render).remove();capture_stopped.store(true);'
)
INPUT_MODULE = INPUT_MODULE.replace(
    'IMPLEMENT_VMETHOD_INTERPOSE_PRIO(CaptureProbe,render,-100);',
    'IMPLEMENT_VMETHOD_INTERPOSE_PRIO(CaptureProbe,tidy_tile_cache,-100);\nIMPLEMENT_VMETHOD_INTERPOSE_PRIO(CaptureProbe,render,-100);'
)
INPUT_MODULE = INPUT_MODULE.replace(
    'if(!INTERPOSE_HOOK(CaptureProbe,render).apply()) return luaL_error(L,"capture hook failed");',
    'if(!INTERPOSE_HOOK(CaptureProbe,render).apply()||!INTERPOSE_HOOK(CaptureProbe,tidy_tile_cache).apply()) return luaL_error(L,"capture hook failed");'
)
INPUT_MODULE = INPUT_MODULE.replace(
    '    if (!std::strcmp(kind,"capture_arm")) {',
    r'''    if (!std::strcmp(kind,"button_btn")) {
        const int x = luaL_checkinteger(L, 2), y = luaL_checkinteger(L, 3);
        const bool down = lua_toboolean(L, 4);
        const int btn = luaL_optinteger(L, 5, SDL_BUTTON_LEFT);
        SDL_Event ev{};
        ev.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        ev.button.windowID = window_id;
        ev.button.x = x; ev.button.y = y;
        ev.button.button = static_cast<Uint8>(btn);
        ev.button.state = down ? SDL_PRESSED : SDL_RELEASED;
        ev.button.clicks = 1;
        if (SDL_PushEvent(&ev) != 1) return luaL_error(L, "button_btn push failed");
        return 0;
    }
    if (!std::strcmp(kind,"text_utf8")) {
        const char* txt = luaL_checkstring(L, 2);
        std::lock_guard<std::mutex> lk(pending_text_mtx);
        pending_texts.emplace_back(txt);
        return 0;
    }
    if (!std::strcmp(kind,"capture_arm")) {'''
)

PHASE9_CHAMBER_LUA = r'''
local json = require('json')
local utils = require('utils')
local w = df.global.world
local p = df.global.plotinfo
df.global.pause_state = true

-- Find subterranean Z with allocated map blocks
local tz = math.max(10, df.global.window_z - 5)
for cand_z = math.max(8, df.global.window_z - 6), 4, -1 do
    local ok = true
    for bx = 1, 3 do
        for by = 1, 2 do
            if not dfhack.maps.getTileBlock(bx * 16, by * 16, cand_z) or
               not dfhack.maps.getTileBlock(bx * 16, by * 16, cand_z - 1) then
                ok = false
            end
        end
    end
    if ok then tz = cand_z; break end
end

local rough_wall_tt = df.tiletype.StoneWall
local rough_floor_tt = df.tiletype.StoneFloor1
for y = 19, 36 do
    for x = 19, 52 do
        local b_below = assert(dfhack.maps.ensureTileBlock(x, y, tz - 1))
        b_below.tiletype[x % 16][y % 16] = rough_wall_tt
        local b = assert(dfhack.maps.ensureTileBlock(x, y, tz))
        local des = b.designation[x % 16][y % 16]
        local occ = b.occupancy[x % 16][y % 16]
        des.dig = df.tile_dig_designation.No
        des.smooth = 0
        des.flow_size = 0
        des.pile = false
        des.hidden = false
        des.subterranean = true
        occ.building = df.tile_building_occ.None
        occ.unit = false
        occ.unit_grounded = false
        occ.item = false
        if x == 19 or x == 52 or y == 19 or y == 36 then
            b.tiletype[x % 16][y % 16] = rough_wall_tt
        else
            b.tiletype[x % 16][y % 16] = rough_floor_tt
        end
    end
end

-- Ensure a walkable surface map-edge exit corridor exists for World Map Squad Missions
local surf_z = math.max(1, math.min(w.map.z_count - 2, df.global.window_z))
for ex = 0, 4 do
    local eb_below = assert(dfhack.maps.ensureTileBlock(ex, 20, surf_z - 1))
    eb_below.tiletype[ex % 16][20 % 16] = rough_wall_tt
    local eb = assert(dfhack.maps.ensureTileBlock(ex, 20, surf_z))
    eb.tiletype[ex % 16][20 % 16] = rough_floor_tt
    eb.designation[ex % 16][20 % 16].hidden = false
    eb.designation[ex % 16][20 % 16].outside = true
    eb.designation[ex % 16][20 % 16].flow_size = 0
    eb.occupancy[ex % 16][20 % 16].building = df.tile_building_occ.None
end
p.map_edge.surface_x:insert(0, 0)
p.map_edge.surface_y:insert(0, 20)
p.map_edge.surface_z:insert(0, surf_z)

local function set_first_name(u, nm)
    u.name.first_name = nm
    u.name.has_name = true
    if u.status.current_soul then
        u.status.current_soul.name.first_name = nm
        u.status.current_soul.name.has_name = true
    end
    local hf = df.historical_figure.find(u.hist_figure_id)
    if hf then
        hf.name.first_name = nm
        hf.name.has_name = true
    end
end

local function grant_skill(u, sk_id, rating)
    local soul = assert(u.status.current_soul)
    for _, sk in ipairs(soul.skills) do
        if sk.id == sk_id then sk.rating = rating; return end
    end
    local nsk = df.unit_skill:new()
    nsk.id = sk_id
    nsk.rating = rating
    utils.insert_sorted(soul.skills, nsk, 'id')
end

-- 1) Citizens for Nobles, Trade, Military, and Justice
local u_broker = assert(df.unit.find(phase2_ids[1]))
set_first_name(u_broker, 'uristbroker')
grant_skill(u_broker, df.job_skill.APPRAISAL, 8)
grant_skill(u_broker, df.job_skill.NEGOTIATION, 6)
grant_skill(u_broker, df.job_skill.RECORD_KEEPING, 6)

local u_keeper = assert(df.unit.find(phase2_ids[2]))
set_first_name(u_keeper, 'uristkeeper')
grant_skill(u_keeper, df.job_skill.RECORD_KEEPING, 7)

local u_soldier = assert(df.unit.find(phase2_ids[3]))
set_first_name(u_soldier, 'uristsoldier')

local u_witness = assert(df.unit.find(phase2_ids[4]))
set_first_name(u_witness, 'uristwitness')

local u_culprit = assert(df.unit.find(phase2_ids[5]))
set_first_name(u_culprit, 'uristculprit')

-- Ensure Expedition Leader / IS_LEADER is held locally on group_id so appointments are authorized
local govt = assert(df.historical_entity.find(p.group_id))
local broker_pos_id = -1
local bookkeeper_pos_id = -1
local broker_asgn_id = -1
for _, pos in ipairs(govt.positions.own) do
    if pos.responsibilities.TRADE and not pos.flags.ELECTED and pos.squad_size <= 0 and not pos.flags.HAS_BEEN_REPLACED then
        broker_pos_id = pos.id
        pos.requires_population = 0
        pos.flags.REQUIRES_MARKET = false
    elseif pos.responsibilities.ACCOUNTING and not pos.flags.ELECTED and pos.squad_size <= 0 and not pos.flags.HAS_BEEN_REPLACED then
        bookkeeper_pos_id = pos.id
        pos.requires_population = 0
    end
end
for _, a in ipairs(govt.positions.assignments) do
    if a.position_id == broker_pos_id then
        a.histfig = -1
        broker_asgn_id = a.id
    elseif a.position_id == bookkeeper_pos_id then
        a.histfig = -1
    end
end
-- Ensure local leader holds an active IS_LEADER position so appointed_by checks pass
local leader_assigned = false
for _, a in ipairs(govt.positions.assignments) do
    for _, pos in ipairs(govt.positions.own) do
        if a.position_id == pos.id and pos.flags.IS_LEADER and not pos.flags.HAS_BEEN_REPLACED then
            if a.histfig < 0 then a.histfig = assert(df.unit.find(phase2_ids[6])).hist_figure_id end
            leader_assigned = true
        end
    end
end
assert(broker_pos_id >= 0 and bookkeeper_pos_id >= 0, 'Missing appointable Broker or Bookkeeper position')

-- 2) Construct Trade Depot (5x5 at 22..26, 21..25, tz) + Display Pedestal (30, 22, tz) + Dungeon Cage & Chain
local granite = assert(dfhack.matinfo.find('INORGANIC:GRANITE'))
local iron = assert(dfhack.matinfo.find('INORGANIC:IRON'))
local gold = dfhack.matinfo.find('INORGANIC:GOLD') or iron

local function spawn(itype, sub, mat, pos, quality)
    local items = dfhack.items.createItem(u_broker, itype, sub, mat.type, mat.index)
    local it = assert(items[1], 'Failed to spawn item')
    if quality then it:setQuality(quality) end
    dfhack.items.moveToGround(it, pos)
    it.flags.forbid = false
    return it
end

local function finish_building(bld, items)
    for i = #bld.jobs - 1, 0, -1 do dfhack.job.removeJob(bld.jobs[i]) end
    for _, it in ipairs(items) do
        dfhack.items.moveToBuilding(it, bld, 2)
    end
    bld.construction_stage = bld:getMaxBuildStage()
end

local b1 = spawn(df.item_type.BOULDER, -1, granite, {x = 22, y = 21, z = tz})
local b2 = spawn(df.item_type.BOULDER, -1, granite, {x = 23, y = 21, z = tz})
local b3 = spawn(df.item_type.BOULDER, -1, granite, {x = 24, y = 21, z = tz})
local depot = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.TradeDepot,
    pos = {x = 22, y = 21, z = tz},
    items = {b1, b2, b3},
})
finish_building(depot, {b1, b2, b3})
depot.trade_flags.trader_requested = false
depot.trade_flags.anyone_can_trade = false

-- Place u_broker at depot & assign TradeAtDepot job once requested (or pre-position at depot)
u_broker.pos.x = 24; u_broker.pos.y = 23; u_broker.pos.z = tz
dfhack.maps.getTileBlock(24, 23, tz).occupancy[24 % 16][23 % 16].unit = true
u_keeper.pos.x = 28; u_keeper.pos.y = 20; u_keeper.pos.z = tz
u_soldier.pos.x = 2; u_soldier.pos.y = 20; u_soldier.pos.z = surf_z
u_witness.pos.x = 30; u_witness.pos.y = 20; u_witness.pos.z = tz
u_culprit.pos.x = 31; u_culprit.pos.y = 20; u_culprit.pos.z = tz

-- Loose craft item on floor for SetItemTradeMark ("ring" / AMULET)
local haul_amulet = spawn(df.item_type.AMULET, -1, gold, {x = 34, y = 26, z = tz}, 3)

-- Foreign civilization entity for non-mountainhome Caravan + Diplomacy + War site
local foreign_civ_id = -1
for _, e in ipairs(w.entities.all) do
    if e.type == df.historical_entity_type.Civilization and e.id ~= p.civ_id then
        foreign_civ_id = e.id
        e.flags.discovered = true
        e.flags.neighbor = true
        break
    end
end
if foreign_civ_id < 0 then
    local fe = df.historical_entity:new()
    fe.id = df.global.entity_next_id
    df.global.entity_next_id = fe.id + 1
    fe.type = df.historical_entity_type.Civilization
    fe.race = p.race_id
    fe.name.first_name = 'ironrealm'
    fe.name.has_name = true
    fe.flags.discovered = true
    fe.flags.neighbor = true
    fe.entity_raw = df.historical_entity.find(p.civ_id).entity_raw
    w.entities.all:insert('#', fe)
    foreign_civ_id = fe.id
end

-- Create Caravan at Depot with 1 merchant item (merch_bar) & 2 fortress depot items (fort_crown, fort_gift)
local caravan = df.caravan_state:new()
caravan.entity = foreign_civ_id
caravan.trade_state = df.caravan_state.T_trade_state.AtDepot
caravan.time_remaining = 840
caravan.total_capacity.whole = 2000
caravan.total_capacity.fraction = 0
caravan.mood = 55
p.caravans:insert('#', caravan)
local caravan_idx = #p.caravans - 1

local function put_in_depot(it, is_merchant)
    dfhack.items.moveToBuilding(it, depot, 0)
    it.flags.in_building = true
    it.flags.forbid = false
    it.flags.trader = is_merchant
    if is_merchant then
        local ref = df.general_ref_entity_itemownerst:new()
        ref.entity_id = foreign_civ_id
        it.general_refs:insert('#', ref)
    end
end

local merch_bar = spawn(df.item_type.BAR, -1, iron, {x = 24, y = 23, z = tz}, 0)
merch_bar:setDimension(150)
put_in_depot(merch_bar, true)

local fort_crown = spawn(df.item_type.CROWN, -1, gold, {x = 24, y = 24, z = tz}, 5)
put_in_depot(fort_crown, false)

local fort_gift = spawn(df.item_type.BRACELET, -1, gold, {x = 25, y = 24, z = tz}, 4)
put_in_depot(fort_gift, false)

-- Attach active TradeAtDepot job to u_broker on depot AFTER idle test; clear any embark job first
if u_broker.job.current_job then
    dfhack.job.removeJob(u_broker.job.current_job)
end

-- 3) Active Diplomat Meeting + Pending Guildhall Petition + Pending Visitor Residency Petition
local dip = df.meeting_diplomat_info:new()
dip.civ_id = p.civ_id
dip.diplomat_id = u_witness.hist_figure_id
dip.associate_id = -1
if #p.dipscripts > 0 then
    dip.dipscript = p.dipscripts[0]
    dip.cur_step = #p.dipscripts[0].script.steps
else
    dip.dipscript = df.dipscript_info:new()
    dip.flags.dynamic_load = true
    dip.cur_step = 0
end
dip.sell_requests = df.entity_sell_requests:new()
local own_civ = assert(df.historical_entity.find(p.civ_id))
local n_metals = math.max(1, #own_civ.resources.metals)
for _ = 1, n_metals do
    dip.sell_requests.priority[df.entity_sell_category.MetalBars]:insert('#', 1)
end
dip.buy_requests = df.entity_buy_requests:new()
dip.buy_requests.item_type:insert('#', df.item_type.CROWN)
dip.buy_requests.item_subtype:insert('#', -1)
dip.buy_requests.mat_types:insert('#', gold.type)
dip.buy_requests.mat_indices:insert('#', gold.index)
dip.buy_requests.mat_cats:resize(1)
dip.buy_requests.priority:insert('#', 2)
p.dip_meeting_info:insert('#', dip)

-- Guildhall location petition
local agr_temple = df.agreement:new()
agr_temple.id = df.global.agreement_next_id
df.global.agreement_next_id = agr_temple.id + 1
agr_temple.next_party_id = 1
agr_temple.next_details_id = 1
agr_temple.flags.petition_not_accepted = true
local pt0 = df.agreement_party:new()
pt0.id = 0; pt0.entity_ids:insert('#', p.group_id)
agr_temple.parties:insert('#', pt0)
local det_t = df.agreement_details:new()
det_t.id = 0; det_t.year = df.global.cur_year; det_t.year_tick = df.global.cur_year_tick
det_t.type = df.agreement_details_type.Location
det_t.data.Location = df.agreement_details_data_location:new()
det_t.data.Location.applicant = 0
det_t.data.Location.government = 0
det_t.data.Location.site = p.site_id
det_t.data.Location.type = df.abstract_building_type.GUILDHALL
det_t.data.Location.profession = df.profession.MASON
det_t.data.Location.tier = 1
agr_temple.details:insert('#', det_t)
utils.insert_sorted(w.agreements.all, agr_temple, 'id')
p.petitions:insert('#', agr_temple.id)

-- Convert last phase2 unit into a non-citizen foreign visitor for Residency Petition test!
local u_visitor = assert(df.unit.find(phase2_ids[#phase2_ids]))
set_first_name(u_visitor, 'visitorbard')
u_visitor.pos.x = 32; u_visitor.pos.y = 20; u_visitor.pos.z = tz
u_visitor.civ_id = foreign_civ_id
u_visitor.flags2.visitor = true
u_visitor.flags3.guest = true
local vhf = assert(df.historical_figure.find(u_visitor.hist_figure_id))
vhf.civ_id = foreign_civ_id
for idx = #vhf.entity_links - 1, 0, -1 do
    local el = vhf.entity_links[idx]
    if el:getType() == df.histfig_entity_link_type.MEMBER and (el.entity_id == p.group_id or el.entity_id == p.civ_id) then
        local ent_rem = df.historical_entity.find(el.entity_id)
        if ent_rem then
            utils.erase_sorted(ent_rem.histfig_ids, vhf.id)
            utils.erase_sorted(ent_rem.hist_figures, vhf, 'id')
        end
        vhf.entity_links:erase(idx)
        el:delete()
    end
end
assert(not dfhack.units.isCitizen(u_visitor) and not dfhack.units.isResident(u_visitor), 'Visitor prep failed')

local agr_res = df.agreement:new()
agr_res.id = df.global.agreement_next_id
df.global.agreement_next_id = agr_res.id + 1
agr_res.next_party_id = 2
agr_res.next_details_id = 1
agr_res.flags.petition_not_accepted = true
local pv0 = df.agreement_party:new()
pv0.id = 0; pv0.histfig_ids:insert('#', vhf.id)
local pv1 = df.agreement_party:new()
pv1.id = 1; pv1.entity_ids:insert('#', p.group_id)
agr_res.parties:insert('#', pv0)
agr_res.parties:insert('#', pv1)
local det_r = df.agreement_details:new()
det_r.id = 0; det_r.year = df.global.cur_year; det_r.year_tick = df.global.cur_year_tick
det_r.type = df.agreement_details_type.Residency
det_r.data.Residency = df.agreement_details_data_residency:new()
det_r.data.Residency.applicant = 0
det_r.data.Residency.government = 1
det_r.data.Residency.site = p.site_id
agr_res.details:insert('#', det_r)
utils.insert_sorted(w.agreements.all, agr_res, 'id')
p.petitions:insert('#', agr_res.id)

-- 4) Fortress Squad & Known External World Site for Missions
local captain = nil
for _, a in ipairs(govt.positions.assignments) do
    for _, pos in ipairs(govt.positions.own) do
        if a.position_id == pos.id and pos.squad_size > 0 and a.squad_id == -1 and not captain then
            captain = a
        end
    end
end
assert(captain, 'Missing militia commander slot')
local squad = assert(dfhack.military.makeSquad(captain.id))
squad.alias = 'Phase9Raiders'
assert(dfhack.military.addToSquad(u_soldier.id, squad.id, 1))

local target_site_id = -1
for _, site in ipairs(w.world_data.sites) do
    if site.id ~= p.site_id then
        target_site_id = site.id
        utils.insert_sorted(govt.relations.known_sites, site.id)
        break
    end
end
assert(target_site_id >= 0, 'No external world site found in pocket world')

-- 5) Dungeon Zone + Cage + Chain + Open Crime Case for Justice
local cage_it = spawn(df.item_type.CAGE, -1, iron, {x = 36, y = 22, z = tz})
local cage_bld = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.Cage,
    pos = {x = 36, y = 22, z = tz},
    items = {cage_it},
})
finish_building(cage_bld, {cage_it})

local chain_it = spawn(df.item_type.CHAIN, -1, iron, {x = 38, y = 22, z = tz})
local chain_bld = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.Chain,
    pos = {x = 38, y = 22, z = tz},
    items = {chain_it},
})
finish_building(chain_bld, {chain_it})

local dungeon_zone = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.Civzone,
    subtype = df.civzone_type.Dungeon,
    pos = {x = 35, y = 21, z = tz},
    width = 5,
    height = 3,
    abstract = true,
})
dungeon_zone.spec_sub_flag.active = true
dungeon_zone.contained_buildings:insert('#', cage_bld)
dungeon_zone.contained_buildings:insert('#', chain_bld)
p.justice_active = true

local crime = df.crime:new()
crime.id = df.global.crime_next_id
df.global.crime_next_id = crime.id + 1
crime.mode = df.crime_type.Theft
crime.site = p.site_id
crime.entity = p.group_id
crime.flags.discovered = true
crime.flags.needs_trial = true
crime.flags.sentenced = false
crime.event_year = df.global.cur_year
crime.discovered_year = df.global.cur_year
crime.victim = u_broker.id
crime.victim_hf.hfid = u_broker.hist_figure_id
crime.accused = u_culprit.id
crime.accused_hf.hfid = u_culprit.hist_figure_id
crime.item_id = fort_crown.id
crime.punishment.flags.beating = true
crime.punishment.hammerstrikes = 5
crime.punishment.prison_time = 120 * 10
local wit = df.witness_reportst:new()
wit.crime_id = crime.id
wit.witness_id = u_witness.id
wit.witness_ihf.hfid = u_witness.hist_figure_id
wit.accused_id = u_culprit.id
wit.accused_ihf.hfid = u_culprit.hist_figure_id
wit.reported_year = df.global.cur_year
crime.witnesses:insert('#', wit)
w.crimes.all:insert('#', crime)

-- 6) Local Artifact + Constructed Display Pedestal + Multi-Line Combat Report
local ped_sub = -1
for i, def in ipairs(w.raws.itemdefs.tools) do
    if def.id == 'ITEM_TOOL_PEDESTAL' then ped_sub = i; break end
end
assert(ped_sub >= 0, 'Missing ITEM_TOOL_PEDESTAL in raws')
local ped_item = spawn(df.item_type.TOOL, ped_sub, granite, {x = 42, y = 22, z = tz})
local pedestal = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.DisplayFurniture,
    pos = {x = 42, y = 22, z = tz},
    items = {ped_item},
})
finish_building(pedestal, {ped_item})
pedestal.name = 'Phase9Pedestal'

local art_item = spawn(df.item_type.STATUE, -1, gold, {x = 44, y = 22, z = tz}, 6)
art_item.flags.artifact = true
art_item.flags.artifact_mood = true
local art_rec = df.artifact_record:new()
art_rec.id = df.global.artifact_next_id
df.global.artifact_next_id = art_rec.id + 1
art_rec.name.first_name = 'gleamspire'
art_rec.name.has_name = true
art_rec.item = art_item
art_rec.site = p.site_id
art_rec.owner_hf = u_broker.hist_figure_id
art_rec.entity_claims:insert('#', p.group_id)
local gen_art = df.general_ref_is_artifactst:new()
gen_art.artifact_id = art_rec.id
art_item.general_refs:insert('#', gen_art)
w.artifacts.all:insert('#', art_rec)

local rep1 = df.report:new()
rep1.id = w.status.next_report_id; w.status.next_report_id = rep1.id + 1
rep1.type = df.announcement_type.COMBAT_COUNTERSTRIKE
rep1.text = 'Phase9Hero strikes the bronze colossus'
rep1.year = df.global.cur_year; rep1.time = df.global.cur_year_tick
rep1.repeat_count = 2
rep1.pos.x = 34; rep1.pos.y = 28; rep1.pos.z = tz
w.status.reports:insert('#', rep1)

local rep2 = df.report:new()
rep2.id = w.status.next_report_id; w.status.next_report_id = rep2.id + 1
rep2.type = df.announcement_type.COMBAT_COUNTERSTRIKE
rep2.text = 'shattering its left arm!'
rep2.flags.continuation = true
rep2.year = df.global.cur_year; rep2.time = df.global.cur_year_tick
w.status.reports:insert('#', rep2)

df.global.window_x = 18
df.global.window_y = 18
df.global.window_z = tz
df.global.gps.viewport_zoom_factor = 128
df.global.gps.main_thread_requesting_reshape = true
df.global.enabler.must_do_render_things_before_display = true
df.global.gps.force_full_display_count = 2

print(json.encode({
    z = tz,
    surf_z = surf_z,
    broker_unit_id = u_broker.id,
    broker_hf_id = u_broker.hist_figure_id,
    broker_pos_id = broker_pos_id,
    bookkeeper_unit_id = u_keeper.id,
    bookkeeper_hf_id = u_keeper.hist_figure_id,
    bookkeeper_pos_id = bookkeeper_pos_id,
    soldier_unit_id = u_soldier.id,
    witness_hf_id = u_witness.hist_figure_id,
    culprit_unit_id = u_culprit.id,
    visitor_unit_id = u_visitor.id,
    depot_id = depot.id,
    caravan_idx = caravan_idx,
    haul_amulet_id = haul_amulet.id,
    merch_bar_id = merch_bar.id,
    fort_crown_id = fort_crown.id,
    fort_gift_id = fort_gift.id,
    agr_temple_id = agr_temple.id,
    agr_res_id = agr_res.id,
    squad_id = squad.id,
    target_site_id = target_site_id,
    crime_id = crime.id,
    pedestal_id = pedestal.id,
    artifact_id = art_rec.id,
    artifact_item_id = art_item.id,
}))
'''


class Driver:
    def __init__(self, client, game, runtime, work):
        self.client, self.game, self.runtime, self.work = client, game, runtime, work

    def send(self, kind, *args):
        return lua(self.client, 'local r=phase9_input(' + ','.join(json.dumps(x) for x in (kind, *args)) + ');if r~=nil then print(r) end')

    def frames(self, count=4):
        return advance(self.client, self.game, count=count)

    def move(self, x, y):
        self.send('warp', int(x), int(y))
        self.send('motion', int(x), int(y))
        self.frames(2)

    def click(self, x, y, btn=1):
        self.move(x, y)
        self.send('button_btn', int(x), int(y), True, int(btn))
        self.frames(2)
        self.send('button_btn', int(x), int(y), False, int(btn))
        self.frames(4)

    def wheel(self, x, y, dy):
        self.move(x, y)
        self.send('wheel', int(dy))
        self.frames(3)

    def key(self, name, mod=0):
        if isinstance(name, str) and len(name) == 1 and name.isdigit():
            name = ord(name)
        self.send('key', name, True, mod)
        self.frames(2)
        self.send('key', name, False, mod)
        self.frames(3)

    def text(self, s):
        self.send('text_utf8', s)
        self.frames(5)

    def capture(self):
        self.send('capture_arm')
        self.frames(2)
        ui = json.loads(self.send('ui_read'))
        require('windows' in ui, 'ImGui capture failed: ' + repr(ui))
        return ui

    def windows(self):
        return {w['name']: w for w in self.capture()['windows']}

    def find_label(self, key, window=None, ui=None):
        if ui is None:
            ui = self.capture()
        factor = min(ui['window'][0] / ui['display'][0], ui['window'][1] / ui['display'][1])
        ox = (ui['window'][0] - ui['display'][0] * factor) / 2
        oy = (ui['window'][1] - ui['display'][1] * factor) / 2
        items = [
            v for v in ui['labels']
            if v['key'] == key and (
                window is None or v['window'] == window or
                v['window'].startswith(window + '/') or ('/' + window + '_') in v['window']
            )
        ]
        for item in items:
            x1, y1, x2, y2 = item['rect']
            win = next(w for w in ui['windows'] if w['name'] == item['window'])
            if (y1 >= oy + win['clip'][1] * factor - 2 and y2 <= oy + win['clip'][3] * factor + 2 and
                    x1 >= ox + win['clip'][0] * factor - 2 and x2 <= ox + win['clip'][2] * factor + 2 and x2 > x1):
                return item
        return None

    def click_label(self, key, window=None, scroll=False, idx=0):
        scroll_dir = -4
        for _ in range(24 if scroll else 1):
            ui = self.capture()
            factor = min(ui['window'][0] / ui['display'][0], ui['window'][1] / ui['display'][1])
            ox = (ui['window'][0] - ui['display'][0] * factor) / 2
            oy = (ui['window'][1] - ui['display'][1] * factor) / 2
            items = [
                v for v in ui['labels']
                if v['key'] == key and (
                    window is None or v['window'] == window or
                    v['window'].startswith(window + '/') or ('/' + window + '_') in v['window']
                )
            ]
            visible = []
            for item in items:
                x1, y1, x2, y2 = item['rect']
                win = next(w for w in ui['windows'] if w['name'] == item['window'])
                if (y1 >= oy + win['clip'][1] * factor - 2 and y2 <= oy + win['clip'][3] * factor + 2 and
                        x1 >= ox + win['clip'][0] * factor - 2 and x2 <= ox + win['clip'][2] * factor + 2 and x2 > x1):
                    visible.append(item)
            if len(visible) > idx:
                x1, y1, x2, y2 = visible[idx]['rect']
                self.click((x1 + x2) / 2, (y1 + y2) / 2)
                return visible[idx]
            if scroll and window is not None:
                target_win = next(
                    (w for w in ui['windows'] if w['name'] == window or ('/' + window + '_') in w['name']),
                    None,
                )
                if target_win is not None:
                    if scroll_dir < 0 and target_win['scroll'] >= max(0, target_win['scroll_max'] - 1):
                        scroll_dir = 4
                    elif scroll_dir > 0 and target_win['scroll'] <= 1:
                        scroll_dir = -4
                    wx = ox + (target_win['rect'][0] + target_win['rect'][2]) * 0.5 * factor
                    wy = oy + (target_win['rect'][1] + target_win['rect'][3]) * 0.5 * factor
                    self.wheel(wx, wy, scroll_dir)
                    continue
        raise AssertionError(f'Label {key} (idx={idx}) not visible in {window}: {ui}')


def exercise_phase9(client, game, runtime, work, results):
    d = Driver(client, game, runtime, work)
    results['population'] = p2.populate(client)
    ctx = json.loads(lua(client, PHASE9_CHAMBER_LUA))
    results['chamber_fixture'] = ctx
    tz = ctx['z']
    surf_z = ctx['surf_z']

    lua(client, 'df.global.world.reindex_pathfinding=true;df.global.pause_state=false')
    wait_for(
        game,
        'Chamber and surface exit walkability groups recomputed',
        lambda: True if (
            lua(client, f'print(dfhack.maps.canWalkBetween({{x=24,y=23,z={tz}}},{{x=34,y=26,z={tz}}}) and dfhack.maps.canWalkBetween({{x=2,y=20,z={surf_z}}},{{x=0,y=20,z={surf_z}}}))').strip() == 'true'
        ) else (d.frames(2) and None),
        15,
    )
    lua(client, f'df.global.pause_state = true; df.global.window_x = 18; df.global.window_y = 18; df.global.window_z = {tz}')
    d.frames(4)

    # 1) Idle demand-gating & < 500 us regular snapshot budget
    st0 = status(client)
    for k in ('nobles_generation', 'trade_generation', 'diplomacy_generation', 'missions_generation', 'justice_generation', 'logs_artifacts_generation'):
        require(st0[k] == 0, f'Expected {k} == 0 before opening M9: {st0}')

    lua(client, 'df.global.pause_state = false')
    samples = []
    for _ in range(20):
        d.frames(2)
        samples.append(status(client)['last_snapshot_us'])
    lua(client, 'df.global.pause_state = true')
    median_us = statistics.median(samples)
    require(median_us < 500.0, f'Regular idle snapshot exceeded 500 us budget: median={median_us:.1f} us, samples={samples}')
    results['idle_budget'] = {'median_snapshot_us': round(median_us, 2), 'samples': [round(x, 2) for x in samples], 'passed': True}

    # Re-pin units onto chamber tiles after brief unpause, seat broker at depot, and keep fixture crime unsentenced
    lua(client, f'''
local function pin(uid, px, py)
    local u = df.unit.find(uid)
    if u then u.pos.x = px; u.pos.y = py; u.pos.z = {tz} end
end
pin({ctx["broker_unit_id"]}, 24, 23)
pin({ctx["bookkeeper_unit_id"]}, 28, 20)
pin({ctx["culprit_unit_id"]}, 31, 20)
pin({ctx["visitor_unit_id"]}, 32, 20)
local u_sol = df.unit.find({ctx["soldier_unit_id"]})
if u_sol then u_sol.pos.x = 2; u_sol.pos.y = 20; u_sol.pos.z = {surf_z} end
local c = df.crime.find({ctx["crime_id"]})
if c then
    c.flags.discovered = true
    c.flags.needs_trial = true
    c.flags.sentenced = false
    c.criminal = -1
    c.criminal_hf.hfid = -1
    for i = #c.reports - 1, 0, -1 do c.reports[i]:delete() end
    c.reports:resize(0)
    for i = #c.counterintelligence - 1, 0, -1 do c.counterintelligence[i]:delete() end
    c.counterintelligence:resize(0)
end
local puns = df.global.plotinfo.punishments
for i = #puns - 1, 0, -1 do puns[i]:delete() end
puns:resize(0)
local depot = df.building.find({ctx["depot_id"]})
local u_broker = df.unit.find({ctx["broker_unit_id"]})
if u_broker.job.current_job then dfhack.job.removeJob(u_broker.job.current_job) end
local trade_job = df.job:new()
trade_job.job_type = df.job_type.TradeAtDepot
trade_job.pos.x = depot.centerx; trade_job.pos.y = depot.centery; trade_job.pos.z = depot.z
dfhack.job.linkIntoWorld(trade_job, true)
local j_bld_ref = df.general_ref_building_holderst:new()
j_bld_ref.building_id = depot.id
trade_job.general_refs:insert('#', j_bld_ref)
depot.jobs:insert('#', trade_job)
dfhack.job.addWorker(trade_job, u_broker)
''')

    # 2) M9 Tab 0: Nobles & Administrators ([N])
    d.key('n')
    d.frames(4)
    require('##ModernUiM9CivicTrade' in d.windows(), f'Key N did not open M9: {list(d.windows())}')
    st_nob = status(client)
    require(st_nob['nobles_generation'] > 0 and st_nob['trade_generation'] == 0, f'Nobles demand isolation failed: {st_nob}')

    d.click_label('bk_prec_max', '##ModernUiM9CivicTrade')
    d.frames(3)

    # Helper: scroll ##M9NoblesPosTable to a specific position title label and click the btn_appoint on that exact row
    def appoint_position(pos_key, search_query, cand_key):
        scroll_dir = -4
        clicked_row = False
        for _ in range(24):
            ui_t = d.capture()
            factor_t = min(ui_t['window'][0] / ui_t['display'][0], ui_t['window'][1] / ui_t['display'][1])
            ox_t = (ui_t['window'][0] - ui_t['display'][0] * factor_t) / 2
            oy_t = (ui_t['window'][1] - ui_t['display'][1] * factor_t) / 2
            pos_lbl = d.find_label(pos_key, '##M9NoblesPosTable', ui=ui_t)
            if pos_lbl is not None:
                py = (pos_lbl['rect'][1] + pos_lbl['rect'][3]) * 0.5
                row_btns = [
                    v for v in ui_t['labels']
                    if v['key'] == 'btn_appoint' and '/##M9NoblesPosTable_' in v['window']
                    and abs(((v['rect'][1] + v['rect'][3]) * 0.5) - py) < 24 * factor_t
                ]
                if row_btns:
                    br = row_btns[0]['rect']
                    d.click((br[0] + br[2]) * 0.5, (br[1] + br[3]) * 0.5)
                    clicked_row = True
                    break
            tbl_win = next((w for w in ui_t['windows'] if '/##M9NoblesPosTable_' in w['name']), None)
            if tbl_win is not None:
                if scroll_dir < 0 and tbl_win['scroll'] >= max(0, tbl_win['scroll_max'] - 1):
                    scroll_dir = 4
                elif scroll_dir > 0 and tbl_win['scroll'] <= 1:
                    scroll_dir = -4
                d.wheel(
                    ox_t + (tbl_win['rect'][0] + tbl_win['rect'][2]) * 0.5 * factor_t,
                    oy_t + (tbl_win['rect'][1] + tbl_win['rect'][3]) * 0.5 * factor_t,
                    scroll_dir,
                )
        require(clicked_row, f'Could not find vacant appoint button on row for {pos_key}')
        d.frames(3)
        ui_pop = d.capture()
        pop_win = next((w['name'] for w in ui_pop['windows'] if w['name'].startswith('##Popup_') and '/' not in w['name']), None)
        require(pop_win is not None, f'##NobleAppointPopup did not open for {pos_key}: {list(d.windows())}')
        d.click_label('hint_cand_search', pop_win)
        d.text(search_query)
        cand_item = d.find_label(cand_key, pop_win)
        require(cand_item is not None, f'{cand_key} not listed in ##NobleAppointPopup after search')
        d.click_label('btn_appoint', pop_win, idx=0)
        d.frames(4)

    # Record history event ID boundary BEFORE noble appointments so exact new event IDs are verified across reload
    pre_noble_event_next_id = int(lua(client, 'print(df.global.hist_event_next_id)').strip())

    # Explicitly appoint Uristbroker to Broker and Uristkeeper to Bookkeeper
    appoint_position('pos_broker', 'uristbroker', 'cand_broker')
    appoint_position('pos_bookkeeper', 'uristkeeper', 'cand_bookkeeper')

    nobles_verify = json.loads(lua(client, f'''
local p = df.global.plotinfo
local w = df.global.world
local govt = df.historical_entity.find(p.group_id)
local min_ev_id = {pre_noble_event_next_id}
local function check_noble(pos_id, hf_id)
    local asgn_id = -1
    for _, a in ipairs(govt.positions.assignments) do
        if a.position_id == pos_id and a.histfig == hf_id then asgn_id = a.id; break end
    end
    local link_ok = false
    local hf = df.historical_figure.find(hf_id)
    if hf and asgn_id >= 0 then
        for _, l in ipairs(hf.entity_links) do
            if l:getType() == df.histfig_entity_link_type.POSITION and l.entity_id == govt.id and l.assignment_id == asgn_id then
                link_ok = true; break
            end
        end
    end
    local ev_id = -1
    for i = #w.history.events - 1, 0, -1 do
        local ev = w.history.events[i]
        if ev.id < min_ev_id then break end
        if df.history_event_add_hf_entity_linkst:is_instance(ev) and ev.civ == govt.id and ev.histfig == hf_id and
           ev.link_type == df.histfig_entity_link_type.POSITION and ev.position_id == pos_id then
            ev_id = ev.id; break
        end
    end
    return asgn_id >= 0, link_ok, ev_id
end
local b_asgn, b_link, b_ev_id = check_noble({ctx["broker_pos_id"]}, {ctx["broker_hf_id"]})
local k_asgn, k_link, k_ev_id = check_noble({ctx["bookkeeper_pos_id"]}, {ctx["bookkeeper_hf_id"]})
print(require('json').encode({{
    bookkeeper_settings = p.nobles.bookkeeper_settings,
    broker_assigned = b_asgn,
    broker_link = b_link,
    broker_event_id = b_ev_id,
    bookkeeper_assigned = k_asgn,
    bookkeeper_link = k_link,
    bookkeeper_event_id = k_ev_id,
}}))
'''))
    require(nobles_verify['bookkeeper_settings'] == 4 and
            nobles_verify['broker_assigned'] and nobles_verify['broker_link'] and nobles_verify['broker_event_id'] >= pre_noble_event_next_id and
            nobles_verify['bookkeeper_assigned'] and nobles_verify['bookkeeper_link'] and nobles_verify['bookkeeper_event_id'] >= pre_noble_event_next_id and
            nobles_verify['broker_event_id'] != nobles_verify['bookkeeper_event_id'],
            f'Nobles verification failed: {nobles_verify}')
    results['nobles'] = nobles_verify

    # 3) M9 Tab 1: Trade Depot & Caravan Barter ([T])
    d.key('t')
    d.frames(4)
    st_tr = status(client)
    require(st_tr['trade_generation'] > 0, f'Trade generation did not advance: {st_tr}')

    # Enable trader_requested & anyone_can_trade
    d.click_label('chk_req_trader', '##ModernUiM9CivicTrade')
    d.click_label('chk_any_trade', '##ModernUiM9CivicTrade')
    d.frames(4)

    # Mark loose amulet for hauling to depot via search + batch select button
    d.click_label('hint_haul_search', '##ModernUiM9CivicTrade')
    d.text('amulet')
    d.click_label('btn_haul_all', '##ModernUiM9CivicTrade')
    d.frames(4)

    # Switch to Caravan Barter subview
    d.click_label('btn_sub_barter', '##ModernUiM9CivicTrade')
    d.frames(4)
    ui_barter = d.capture()
    factor = min(ui_barter['window'][0] / ui_barter['display'][0], ui_barter['window'][1] / ui_barter['display'][1])
    ox = (ui_barter['window'][0] - ui_barter['display'][0] * factor) / 2
    oy = (ui_barter['window'][1] - ui_barter['display'][1] * factor) / 2
    merch_win = next(w for w in ui_barter['windows'] if 'M9BarterMerchTable' in w['name'])
    fort_win = next(w for w in ui_barter['windows'] if 'M9BarterFortTable' in w['name'])
    # Check row 0 of merchant goods (merch_bar) and row 0 of fortress goods (fort_crown / fort_gift)
    d.click(ox + (merch_win['rect'][0] + 16) * factor, oy + (merch_win['rect'][1] + 34) * factor)
    d.click(ox + (fort_win['rect'][0] + 16) * factor, oy + (fort_win['rect'][1] + 34) * factor)
    d.frames(3)
    d.click_label('btn_exec_trade', '##ModernUiM9CivicTrade')
    d.frames(5)

    # Select remaining fortress item in M9BarterFortTable and click OfferGift!
    ui_barter2 = d.capture()
    fort_win2 = next(w for w in ui_barter2['windows'] if 'M9BarterFortTable' in w['name'])
    d.click(ox + (fort_win2['rect'][0] + 16) * factor, oy + (fort_win2['rect'][1] + 34) * factor)
    d.frames(3)
    d.click_label('btn_exec_gift', '##ModernUiM9CivicTrade')
    d.frames(5)

    trade_verify = json.loads(lua(client, f'''
local depot = df.building.find({ctx["depot_id"]})
local car = df.global.plotinfo.caravans[{ctx["caravan_idx"]}]
local mbar = df.item.find({ctx["merch_bar_id"]})
local fcrown = df.item.find({ctx["fort_crown_id"]})
local fgift = df.item.find({ctx["fort_gift_id"]})
local amulet = df.item.find({ctx["haul_amulet_id"]})
local amulet_job = dfhack.items.getSpecificRef(amulet, df.specific_ref_type.JOB)
print(require('json').encode({{
    trader_req = depot.trade_flags.trader_requested,
    anyone_trade = depot.trade_flags.anyone_can_trade,
    amulet_marked = amulet_job ~= nil and amulet_job.data.job.job_type == df.job_type.BringItemToDepot,
    mbar_acquired = not mbar.flags.trader and not mbar.flags.in_building,
    fcrown_sold = fcrown.flags.trader and fcrown.flags.in_building,
    fgift_gifted = fgift.flags.trader and fgift.flags.in_building,
    import_val = car.import_value,
    export_val = car.export_value_total,
    offer_val = car.offer_value,
}}))
'''))
    require(trade_verify['trader_req'] and trade_verify['anyone_trade'] and trade_verify['amulet_marked'] and
            trade_verify['mbar_acquired'] and trade_verify['fcrown_sold'] and trade_verify['fgift_gifted'] and
            trade_verify['import_val'] > 0 and trade_verify['export_val'] > 0 and trade_verify['offer_val'] > 0,
            f'Trade/Barter verification failed: {trade_verify}')
    results['trade_barter'] = trade_verify

    # 4) M9 Tab 2: Diplomacy & Petitions ([Y])
    d.key('y')
    d.frames(4)
    require(status(client)['diplomacy_generation'] > 0, 'Diplomacy generation did not advance')
    ui_dip = d.capture()
    imp_win = next(w for w in ui_dip['windows'] if 'M9DipImportsTable' in w['name'])
    imp_factor = min(ui_dip['window'][0] / ui_dip['display'][0], ui_dip['window'][1] / ui_dip['display'][1])
    imp_oy = (ui_dip['window'][1] - ui_dip['display'][1] * imp_factor) / 2
    header_cutoff_y = imp_oy + (imp_win['rect'][1] + 22) * imp_factor
    pri4_btns = [
        v for v in ui_dip['labels']
        if v['key'] == 'btn_pri4' and v['window'] == imp_win['name'] and v['rect'][1] > header_cutoff_y
    ]
    require(len(pri4_btns) > 0, f'Priority 4 button not found below table header in M9DipImportsTable: {ui_dip["labels"]}')
    # Sort by row y ascending, then x descending (rightmost '4' on row 0 is the priority 4 pill)
    pri4_btns.sort(key=lambda v: (v['rect'][1] // 16, -v['rect'][0]))
    p4r = pri4_btns[0]['rect']
    d.click((p4r[0] + p4r[2]) * 0.5, (p4r[1] + p4r[3]) * 0.5)
    d.frames(3)
    d.click_label('btn_end_meeting', '##ModernUiM9CivicTrade')
    d.frames(4)

    # Approve both pending petitions (Temple & Visitor Residency)
    d.click_label('btn_pet_approve', '##ModernUiM9CivicTrade', idx=0)
    d.frames(4)
    d.click_label('btn_pet_approve', '##ModernUiM9CivicTrade', idx=0)
    d.frames(4)

    dip_verify = json.loads(lua(client, f'''
local p = df.global.plotinfo
local m = p.dip_meeting_info[0]
local u_vis = df.unit.find({ctx["visitor_unit_id"]})
local temple_cont = false
for _, id in ipairs(p.continuing_agreement_id) do
    if id == {ctx["agr_temple_id"]} then temple_cont = true end
end
print(require('json').encode({{
    pri_val = m.sell_requests.priority[df.entity_sell_category.MetalBars][0],
    meeting_concluded = m.flags.success,
    petitions_left = #p.petitions,
    temple_continuing = temple_cont,
    visitor_is_resident = dfhack.units.isResident(u_vis),
}}))
'''))
    require(dip_verify['pri_val'] == 4 and dip_verify['meeting_concluded'] and dip_verify['petitions_left'] == 0 and
            dip_verify['temple_continuing'] and dip_verify['visitor_is_resident'],
            f'Diplomacy/Petitions verification failed: {dip_verify}')
    results['diplomacy_petitions'] = dip_verify

    # 5) M9 Tab 3: World Map Squad Missions ([G])
    d.key('g')
    d.frames(4)
    require(status(client)['missions_generation'] > 0, 'Missions generation did not advance')
    d.click_label('btn_kind_pillage', '##ModernUiM9CivicTrade')
    d.click_label('btn_dispatch_site', '##ModernUiM9CivicTrade', idx=0)
    d.frames(4)

    # Verify dispatched, then cancel pre-departure, then re-dispatch for save/reload persistence!
    mis_step1 = json.loads(lua(client, f'''
local sq = df.squad.find({ctx["squad_id"]})
local ac = df.army_controller.find(sq.assigned_army_controller_id)
local govt = df.historical_entity.find(df.global.plotinfo.group_id)
local in_govt = false
for _, gac in ipairs(govt.army_controllers) do if gac == ac then in_govt = true end end
local exit_ok = false
if #sq.orders > 0 then
    local o = sq.orders[0]
    if df.squad_order_raid_sitest:is_instance(o) then
        exit_ok = dfhack.maps.canWalkBetween({{x=2,y=20,z={surf_z}}}, o.exit_point)
    end
end
print(require('json').encode({{
    ac_id = sq.assigned_army_controller_id,
    ac_valid = ac ~= nil and in_govt,
    orders_count = #sq.orders,
    exit_reachable = exit_ok,
}}))
'''))
    require(mis_step1['ac_id'] >= 0 and mis_step1['ac_valid'] and mis_step1['orders_count'] >= 1 and mis_step1['exit_reachable'],
            f'Squad mission dispatch failed: {mis_step1}')

    d.click_label('btn_cancel_mis', '##ModernUiM9CivicTrade')
    d.frames(4)
    mis_cancel = json.loads(lua(client, f'''
local sq = df.squad.find({ctx["squad_id"]})
print(require('json').encode({{
    ac_id = sq.assigned_army_controller_id,
    old_ac_gone = df.army_controller.find({mis_step1["ac_id"]}) == nil,
    orders_count = #sq.orders,
}}))
'''))
    require(mis_cancel['ac_id'] == -1 and mis_cancel['old_ac_gone'] and mis_cancel['orders_count'] == 0,
            f'Squad mission pre-departure cancel failed: {mis_cancel}')

    # Re-dispatch so active mission is persisted across Save & Reload
    d.click_label('btn_dispatch_site', '##ModernUiM9CivicTrade', idx=0)
    d.frames(4)
    mis_final_ac = int(lua(client, f'print(df.squad.find({ctx["squad_id"]}).assigned_army_controller_id)').strip())
    require(mis_final_ac >= 0, 'Squad mission re-dispatch failed')
    results['world_missions'] = {'first_ac': mis_step1, 'cancelled': mis_cancel, 'persisted_ac_id': mis_final_ac}

    # 6) M9 Tab 4: Justice, Interrogation & Dungeon ([J])
    d.key('j')
    d.frames(4)
    st_jus = status(client)
    require(st_jus['justice_generation'] > 0, f'Justice generation did not advance: {st_jus}')
    clicked_int = d.click_label('btn_interrogate', '##ModernUiM9CivicTrade', idx=0)
    d.frames(4)
    interrog_diag = json.loads(lua(client, f'''
local c = df.crime.find({ctx["crime_id"]})
local hf = df.historical_figure.find({ctx["witness_hf_id"]})
local u = hf and df.unit.find(hf.unit_id) or nil
print(require('json').encode({{
    reports = #c.reports,
    discovered = c.flags.discovered,
    sentenced = c.flags.sentenced,
    needs_trial = c.flags.needs_trial,
    site = c.site,
    plot_site = df.global.plotinfo.site_id,
    hf_unit_id = hf and hf.unit_id or -999,
    unit_found = u ~= nil,
    unit_inactive = u and u.flags1.inactive or false,
}}))
'''))
    require(interrog_diag['reports'] >= 1,
            f'Witness interrogation was not queued: clicked={clicked_int}, st_jus={st_jus}, diag={interrog_diag}')

    d.click_label('btn_convict', '##ModernUiM9CivicTrade')
    d.frames(4)
    jus_verify = json.loads(lua(client, f'''
local c = df.crime.find({ctx["crime_id"]})
local pun_found = false
for _, pun in ipairs(df.global.plotinfo.punishments) do
    if pun.criminal == {ctx["culprit_unit_id"]} then pun_found = true end
end
print(require('json').encode({{
    sentenced = c.flags.sentenced,
    criminal = c.criminal,
    punishment_created = pun_found,
}}))
'''))
    require(jus_verify['sentenced'] and jus_verify['criminal'] == ctx['culprit_unit_id'] and jus_verify['punishment_created'],
            f'Justice conviction verification failed: {jus_verify}')
    results['justice'] = jus_verify

    # 7) M9 Tab 5 & 6: Artifacts ([H]) & Combat/Event Logs ([L])
    d.key('h')
    d.frames(4)
    require(status(client)['logs_artifacts_generation'] > 0, 'Logs/Artifacts generation did not advance')
    d.click_label('btn_art_local', '##ModernUiM9CivicTrade')
    d.frames(3)
    d.click_label('cmb_ped_none', '##ModernUiM9CivicTrade')
    d.frames(3)
    d.click_label('opt_ped_target')
    d.frames(4)

    art_verify = json.loads(lua(client, f'''
local ped = df.building.find({ctx["pedestal_id"]})
local it = df.item.find({ctx["artifact_item_id"]})
local ref = dfhack.items.getGeneralRef(it, df.general_ref_type.BUILDING_DISPLAY_FURNITURE)
print(require('json').encode({{
    ped_count = #ped.displayed_items,
    ped_item = #ped.displayed_items > 0 and ped.displayed_items[0] or -1,
    ref_bld = ref and ref.building_id or -1,
}}))
'''))
    require(art_verify['ped_count'] == 1 and art_verify['ped_item'] == ctx['artifact_item_id'] and art_verify['ref_bld'] == ctx['pedestal_id'],
            f'Artifact pedestal assignment failed: {art_verify}')
    results['artifacts'] = art_verify

    lua(client, f'df.global.window_z = {tz + 1}')
    d.key('l')
    d.frames(4)
    d.click_label('hint_log_search', '##ModernUiM9CivicTrade')
    d.text('shattering')
    ui_log = d.capture()
    log_win = next(w for w in ui_log['windows'] if 'M9LogsTable' in w['name'])
    log_factor = min(ui_log['window'][0] / ui_log['display'][0], ui_log['window'][1] / ui_log['display'][1])
    log_oy = (ui_log['window'][1] - ui_log['display'][1] * log_factor) / 2
    log_header_y = log_oy + (log_win['rect'][1] + 22) * log_factor
    log_btns = [
        v for v in ui_log['labels']
        if v['key'] == 'btn_focus_loc' and v['window'] == log_win['name'] and v['rect'][1] > log_header_y
    ]
    require(len(log_btns) > 0, f'Focus button not found below table header in M9LogsTable: {ui_log["labels"]}')
    lr = log_btns[0]['rect']
    d.click((lr[0] + lr[2]) * 0.5, (lr[1] + lr[3]) * 0.5)
    d.frames(4)
    st_log = status(client)
    require(st_log['window_z'] == tz, f'Combat log continuation search + focus failed: {st_log}')
    results['combat_logs'] = {'continuation_matched_and_focused': True}

    # 8) Modern ESC SaveAndReturnToTitle + Reload persistence across all Phase 9 mutations
    save_dir = runtime / 'save'
    def sav_hashes():
        return {
            str(p.relative_to(save_dir)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in save_dir.rglob('*.sav') if p.is_file()
        }
    before_sav = sav_hashes()

    for _ in range(5):
        if '##ModernUiSystemMenu' in d.windows():
            break
        d.key('Escape')
    require('##ModernUiSystemMenu' in d.windows(), f'Escape did not open ##ModernUiSystemMenu: {list(d.windows())}')
    d.click_label('save_title', '##ModernUiSystemMenu')

    def returned_to_title():
        d.frames(8)
        st_now = status(client)
        scr = p2.native_state(client)['screen']
        return scr if (not st_now['in_fortress_mode'] and not st_now['map_loaded'] and 'viewscreen_titlest' in scr) else None

    wait_for(game, 'Modern ESC SaveAndReturnToTitle completed', returned_to_title, 120)
    after_sav = sav_hashes()
    require(after_sav != before_sav, 'SaveAndReturnToTitle did not update .sav')

    d.click(630, 406)
    d.frames(8)
    for _ in range(3):
        if 'viewscreen_titlest' in p2.native_state(client)['screen']:
            d.click(630, 430)
            d.frames(8)

    reloaded = wait_for(
        game,
        'Reloaded fortress from title after Phase 9 mutations',
        lambda: s if (s := status(client))['map_loaded'] and s['ui_takeover_active'] and s['citizens'] > 0 else None,
        120,
    )
    reload_verify = json.loads(lua(client, f'''
local p = df.global.plotinfo
local govt = df.historical_entity.find(p.group_id)
local depot = df.building.find({ctx["depot_id"]})
local mbar = df.item.find({ctx["merch_bar_id"]})
local fcrown = df.item.find({ctx["fort_crown_id"]})
local fgift = df.item.find({ctx["fort_gift_id"]})
local u_vis = df.unit.find({ctx["visitor_unit_id"]})
local sq = df.squad.find({ctx["squad_id"]})
local ac = df.army_controller.find({mis_final_ac})
local crime = df.crime.find({ctx["crime_id"]})
local ped = df.building.find({ctx["pedestal_id"]})
local function check_persisted_noble(pos_id, hf_id, expected_ev_id)
    local asgn_id = -1
    for _, a in ipairs(govt.positions.assignments) do
        if a.position_id == pos_id and a.histfig == hf_id then asgn_id = a.id; break end
    end
    local link_ok = false
    local hf = df.historical_figure.find(hf_id)
    if hf and asgn_id >= 0 then
        for _, l in ipairs(hf.entity_links) do
            if l:getType() == df.histfig_entity_link_type.POSITION and l.entity_id == govt.id and l.assignment_id == asgn_id then
                link_ok = true; break
            end
        end
    end
    local ev = df.history_event.find(expected_ev_id)
    local ev_ok = ev ~= nil and df.history_event_add_hf_entity_linkst:is_instance(ev) and
        ev.civ == govt.id and ev.histfig == hf_id and
        ev.link_type == df.histfig_entity_link_type.POSITION and ev.position_id == pos_id
    return asgn_id >= 0 and link_ok and ev_ok
end
local broker_ok = check_persisted_noble({ctx["broker_pos_id"]}, {ctx["broker_hf_id"]}, {nobles_verify["broker_event_id"]})
local bookkeeper_ok = check_persisted_noble({ctx["bookkeeper_pos_id"]}, {ctx["bookkeeper_hf_id"]}, {nobles_verify["bookkeeper_event_id"]})
local temple_cont = false
for _, id in ipairs(p.continuing_agreement_id) do
    if id == {ctx["agr_temple_id"]} then temple_cont = true end
end
local pun_ok = false
for _, pun in ipairs(p.punishments) do
    if pun.criminal == {ctx["culprit_unit_id"]} then pun_ok = true end
end
print(require('json').encode({{
    bk_ok = p.nobles.bookkeeper_settings == 4,
    broker_ok = broker_ok,
    bookkeeper_ok = bookkeeper_ok,
    depot_ok = depot ~= nil and depot.trade_flags.trader_requested and depot.trade_flags.anyone_can_trade,
    trade_ok = mbar ~= nil and not mbar.flags.trader and fcrown ~= nil and fcrown.flags.trader and fgift ~= nil and fgift.flags.trader,
    pet_ok = temple_cont and u_vis ~= nil and dfhack.units.isResident(u_vis),
    mission_ok = sq ~= nil and sq.assigned_army_controller_id == {mis_final_ac} and ac ~= nil and #sq.orders >= 1,
    justice_ok = crime ~= nil and crime.flags.sentenced and crime.criminal == {ctx["culprit_unit_id"]} and pun_ok,
    pedestal_ok = ped ~= nil and #ped.displayed_items == 1 and ped.displayed_items[0] == {ctx["artifact_item_id"]},
}}))
'''))
    require(all(reload_verify.values()), f'Post-reload Phase 9 persistence verification failed: {reload_verify}')

    d.send('capture_stop')
    wait_for(game, 'Capture probe detached cleanly', lambda: d.send('capture_stopped').strip() == 'true', 15)
    results['save_reload_persistence'] = {
        'reloaded_citizens': reloaded['citizens'],
        'persisted_entities': reload_verify,
        'passed': True,
    }


def run_case(results, work, unit):
    release = p5.packages(work, results)
    runtime = work / 'steamapps/common/Dwarf Fortress'
    runtime.parent.mkdir(parents=True)
    shutil.copytree(p1.GAME, runtime, symlinks=True)
    shutil.copytree(p1.HACK / 'hack', runtime / 'hack', symlinks=True)
    (work / 'steamapps/workshop').symlink_to(p1.WORKSHOP, target_is_directory=True)
    (runtime / 'dfhooks_dfhack.ini').write_text('./hack/libdfhooks_dfhack.so\n')
    (runtime / 'home').mkdir()
    (runtime / 'prefs').mkdir(exist_ok=True)
    (runtime / 'prefs/portable.txt').touch()
    (runtime / 'prefs/world_gen.txt').write_text(p1.POCKET_WORLD)
    defaults = (runtime / 'data/init/init_default.txt').read_text()
    defaults = re.sub(r'\[WINDOWED:[^]]+\]', '[WINDOWED:YES]', defaults)
    defaults = re.sub(r'\[WINDOWEDX:[^]]+\]', '[WINDOWEDX:1280]', defaults)
    defaults = re.sub(r'\[WINDOWEDY:[^]]+\]', '[WINDOWEDY:800]', defaults)
    (runtime / 'prefs/init.txt').write_text(defaults)
    config = runtime / 'dfhack-config'
    config.mkdir(exist_ok=True)
    for name in ('chronicle-ui.json', 'chronicle-ui-glossary.json', 'remote-server.json'):
        (config / name).unlink(missing_ok=True)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    (config / 'remote-server.json').write_text(json.dumps({'allow_remote': False, 'port': port}) + '\n')
    results.update(rpc_port=port, systemd_unit=unit)
    p5.installation(work, runtime, release, results)
    loader, library_paths = p5.runtime_libraries(work, runtime, results)

    flags = shlex.split(checked(['pkg-config', '--cflags', '--libs', 'sdl2']))
    common = [
        '-std=c++20', '-DLINUX_BUILD', '-DUSE_FMTLIB',
        '-I' + str(ROOT / 'include'), '-I' + str(ROOT / 'src'),
        '-I' + str(ROOT / 'reference/dfhack/library/include'),
        '-I' + str(ROOT / 'reference/dfhack/depends/lua/include'),
        '-DFMT_HEADER_ONLY', str(ROOT / 'src/bridge/linux_glibc_compat.cpp'),
        *['-Wl,--wrap=' + sym for sym in (
            'acosf', 'atan2f', 'sqrtf', 'fmodf', 'hypotf', '__isoc23_sscanf',
            'dlopen', 'dlsym', 'dlclose', '_ZSt21ios_base_library_initv',
            '_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE15_M_replace_coldEPcmPKcmm',
            '__cxa_call_terminate',
        )],
    ]
    debug = checked([
        'gdb', '-nx', '-batch', '-quiet', str(ROOT / 'build/chronicle-ui.plug.so'),
        '-ex', "p/x &'modern_ui::(anonymous namespace)::state'.frontend",
        '-ex', "p/x & (('modern_ui::UiFrontend'*)0)->impl_",
        '-ex', "p/x & (('modern_ui::UiFrontend::Impl'*)0)->imgui_ctx",
    ])
    offsets = re.findall(r'= (0x[0-9a-f]+)', debug)
    require(len(offsets) == 3, 'Missing frontend DWARF offsets (build with RelWithDebInfo or -g1): ' + debug)
    defines = ''.join('#define PHASE9_' + k + ' ' + v + '\n' for k, v in zip(('FRONTEND_ADDRESS', 'IMPL_OFFSET', 'CONTEXT_OFFSET'), offsets))
    source = work / 'input.cpp'
    library = work / 'phase9_input.so'
    source.write_text(defines + INPUT_MODULE)
    checked(sandbox(work, runtime) + [
        'g++', '-shared', '-fPIC', '-O2', '-Wl,--no-undefined',
        '-Wl,-rpath,' + str(runtime / 'hack'),
        str(source), '-o', str(library),
        *common, '-I' + str(ROOT / 'third_party/imgui'),
        str(runtime / 'hack/liblua53.so'), str(runtime / 'hack/libdfhack.so'), '-ldl', *flags,
    ])
    (work / 'xdg').mkdir(mode=0o700)
    (work / 'asound.conf').write_text('pcm.!default { type null }\n')
    game_command = shlex.join([
        'bwrap', '--ro-bind', '/', '/', '--bind', str(work), str(work),
        '--tmpfs', '/usr/lib', '--ro-bind', str(loader), '/usr/lib/ld-linux-x86-64.so.2',
        '--ro-bind', '/usr/lib/locale', '/usr/lib/locale',
        '--ro-bind', '/dev/null', '/etc/ld.so.cache',
        '--setenv', 'LD_LIBRARY_PATH', ':'.join(map(str, library_paths)),
        '--setenv', 'LC_ALL', 'C',
        '--setenv', 'LIBGL_DRIVERS_PATH', str(loader.parent / 'dri'),
        '--setenv', '__GLX_VENDOR_LIBRARY_NAME', 'mesa', './dwarfort',
    ])
    session = work / 'game-session.sh'
    session.write_text('''#!/bin/bash
set -u
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase9-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P9_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P9_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P9_WORK/game.exit"
'''.replace('GAME_COMMAND', game_command))
    session.chmod(0o700)

    command = [
        'systemd-run', '--user', '--scope', '--quiet', '--collect', '--unit=' + unit,
        '-p', 'MemoryMax=5G', '-p', 'MemorySwapMax=512M',
        *sandbox(work, runtime), '/usr/bin/env',
        '-u', 'DISPLAY', '-u', 'WAYLAND_DISPLAY', '-u', 'DBUS_SESSION_BUS_ADDRESS', '-u', 'LD_PRELOAD', '-u', 'LD_AUDIT',
        'HOME=' + str(runtime / 'home'),
        'XDG_CONFIG_HOME=' + str(runtime / 'home/.config'),
        'XDG_DATA_HOME=' + str(runtime / 'home/.local/share'),
        'XDG_CACHE_HOME=' + str(runtime / 'home/.cache'),
        'XDG_RUNTIME_DIR=' + str(work / 'xdg'),
        'WAYLAND_DISPLAY=phase9-private', 'QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH=' + str(work / 'asound.conf'),
        'SteamAppId=975370', 'DFHACK_DISABLE_CONSOLE=1', 'DFHACK_PORT=' + str(port), 'P9_WORK=' + str(work),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland',
        '--no-lockscreen', '--no-global-shortcuts', '--no-kactivities',
        '--width', '1920', '--height', '1080', '--socket', 'phase9-private',
        '--exit-with-session', '/bin/bash "' + str(session) + '"',
    ]
    game = None
    try:
        with (work / 'game.log').open('w') as log:
            game = subprocess.Popen(command, stdin=subprocess.DEVNULL, start_new_session=True, stdout=log, stderr=subprocess.STDOUT)

        def connect():
            if not (work / 'worldgen.done').exists():
                return None
            try:
                return Client(port=port, timeout=120)
            except (OSError, ProtocolError):
                return None

        with wait_for(game, 'Worldgen and RPC startup', connect, 150) as client:
            p1.verify_peer(client, runtime)
            results['dwarfort_pid'] = int(lua(client, "local f=assert(io.open('/proc/self/stat'));print(f:read('*n'));f:close()"))
            wait_for(game, 'Plugin startup', lambda: status(client)['rendered_frames'] > 40, 30)
            lua(client, f'phase9_input=assert(package.loadlib({json.dumps(str(library))},"phase9_e2e_input"));phase9_input("window_id");phase9_input("focus");phase9_input("capture_arm")')
            p2.embark(client, game, results)
            exercise_phase9(client, game, runtime, work, results)
            try:
                rpc(client, 'die')
            except (OSError, ProtocolError):
                pass
            try:
                game.wait(timeout=15)
            except subprocess.TimeoutExpired:
                pass
    finally:
        if game is not None:
            subprocess.run(['systemctl', '--user', 'stop', unit + '.scope'], capture_output=True, timeout=20)
            results['scope_runner_exit_code'] = game.wait(timeout=10)
        if (work / 'game.log').is_file():
            results['game_log_tail'] = (work / 'game.log').read_text(errors='replace').splitlines()[-40:]
        if (work / 'game.exit').is_file():
            results['raw_game_exit'] = (work / 'game.exit').read_text(errors='replace').strip()
        if (runtime / 'stderr.log').is_file():
            results['stderr_tail'] = (runtime / 'stderr.log').read_text(errors='replace').splitlines()[-30:]
        if (runtime / 'crashlog').is_dir():
            results['crashlogs'] = {
                p.name: p.read_text(errors='replace').splitlines()[:80]
                for p in sorted((runtime / 'crashlog').glob('*')) if p.is_file()
            }
        results['remaining_scope_processes'] = p5.remaining_scope_processes(unit)
        require(not results['remaining_scope_processes'], 'Sandbox scope left live processes')


def main():
    def interrupted(signum, _frame):
        raise InterruptedError(f'Received signal {signum}')
    signal.signal(signal.SIGTERM, interrupted)
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    require(subprocess.run(['pgrep', '-x', 'dwarfort'], capture_output=True).returncode == 1, 'Existing game must exit first')
    apps_before = p1.snapshot(p1.STEAM / 'steamapps')
    results = {'timestamp_utc': datetime.now(timezone.utc).isoformat(), 'steam_snapshot_entries': len(apps_before) - 1}
    failure = None
    work = None
    started = time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix='phase9-e2e-', dir='/tmp') as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase9-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        apps_after = p1.snapshot(p1.STEAM / 'steamapps')
        changed = sorted(k for k in apps_before.keys() | apps_after.keys() if apps_before.get(k) != apps_after.get(k))
        results['steam_changed_paths'] = changed
        results['steam_changed_count'] = len(changed)
        results['remaining_dwarfort_processes'] = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_compositor_processes'] = subprocess.run(['pgrep', '-af', 'kwin_wayland.*phase9-private'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_process_count'] = (
            len(results['remaining_dwarfort_processes']) +
            len(results['remaining_compositor_processes']) +
            len(results.get('remaining_scope_processes', []))
        )
        results['temporary_directory_removed'] = work is None or not work.exists()
        results['elapsed_seconds'] = round(time.monotonic() - started, 3)
        results['success'] = (
            failure is None and results['steam_changed_count'] == 0 and
            results['remaining_process_count'] == 0 and results['temporary_directory_removed'] and
            not results.get('crashlogs')
        )
        RESULTS.write_text(json.dumps(results, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps({
        k: results[k] for k in (
            'success', 'steam_snapshot_entries', 'steam_changed_count',
            'remaining_process_count', 'temporary_directory_removed', 'elapsed_seconds',
        )
    }, ensure_ascii=False), flush=True)
    if failure:
        raise failure
    require(results['success'], 'Phase 9 E2E integrity check failed')


if __name__ == '__main__':
    main()
