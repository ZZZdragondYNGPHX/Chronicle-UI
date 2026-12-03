#!/usr/bin/env python3
"""Phase 8 isolated sandbox E2E verification:
- Demand-gated Phase 8 snapshots: zones_burrows / unit_inspector / building_inspector /
  stocks_kitchen generations == 0 & < 500 us median with M7/M8 closed
- M7 Stockpiles (储藏 [P]): Food & Stone presets, drag paint w/ preview canvas, inner settings
  vectors sized, max_barrels/max_wheelbarrows, use_links_only, bidirectional GiveToWorkshop &
  GiveToPile links, and tile erase
- M7 Activity Zones & Locations (区域 [Z]): Bedroom + citizen owner (and location gate hidden on
  non-MeetingHall), Hospital auto-location + quota save, Temple auto-location (with zero dangling
  worldgen_status pointers), Pasture + tame animal assignment, Barracks + fortress squad sleep/train
- M7 Burrows (防区 [U]): CreateBurrow ("SafeVault"), 3D tile paint + canvas highlight, citizen
  assignment, emergency restriction pause/unpause migrating unit.burrows <-> unit.inactive_burrows
- M8 Deep Unit Inspector (深度档案): all 5 internal tabs, CP437 nickname save, tame male animal
  slaughter & gelding toggles, citizen expulsion + history_event_entity_expels_hfst
- M8 Building/Workshop/Farm Inspector (设施管理): Mason's recipe Pinyin search + AddWorkshopJob +
  repeat toggle + worker profile save (0..15 / 0..10), FarmPlot seasonal_fertilize, DeconstructBuilding
- M8 Global Stocks, Kitchen & Economic Stone (库存 [K]): Pinyin/Chinese stock search + batch
  Forbid/Reclaim/Melt, Kitchen cook exclusion toggle, Economic stone restriction toggle
- Modern ESC SaveAndReturnToTitle + Reload persistence across all Phase 8 mutations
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
RESULTS = ROOT / 'tests/phase8_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

UI_CAPTURE = p5.UI_CAPTURE.replace('PHASE5_', 'PHASE8_')
UI_CAPTURE = UI_CAPTURE.replace(
    '{U"设置","settings"},',
    '{U"储藏[P]","dock_stock"},{U"区域[Z]","dock_zone"},{U"防区[U]","dock_burrow"},{U"库存[K]","dock_stocks"},'
    '{U"保存并返回标题","save_title"},'
    '{U"食物酒水","sp_pre_food"},{U"原石矿料","sp_pre_stone"},{U"扩展选中储藏区","sp_extend"},{U"橡皮擦除储藏格","sp_erase"},'
    '{U"格Z:","sp_row"},{U"仅接收链接输入","sp_links_only"},{U"保存储藏配置","sp_save_cfg"},'
    '{U"供给车间","lk_give_ws"},{U"供给储藏区","lk_give_sp"},{U"链接:","lk_add_target"},'
    '{U"卧室","z_bedroom"},{U"公共场所","zg_public"},{U"医院","z_hospital"},{U"神殿","z_temple"},'
    '{U"农牧采集","zg_nature"},{U"牧场围栏","z_pen"},{U"军备司法","zg_mil"},{U"兵营训练场","z_barracks"},'
    '{U"搜索区域","hint_zone_search"},{U"格)","z_row_any"},'
    '{U"场所挂载:","z_loc_header"},{U"指派归属:Uristinspect","z_assign_urist"},'
    '{U"肥皂[块]","hosp_soap_lbl"},{U"保存医院配额","z_save_hosp"},'
    '{U"Bulltest","z_anim_bull"},'
    '{U"住宿","z_sq_sleep"},{U"训练","z_sq_train"},{U"应用场所挂载","z_loc_apply"},{U"应用","z_sq_apply"},'
    '{U"输入新防区名称","hint_new_burrow"},{U"新建防区","btn_new_burrow"},'
    '{U"SafeVault","bur_sel_vault"},{U"解除限行(暂停)","bur_pause"},{U"紧急避难激活(限行)","bur_activate"},'
    '{U"涂刷防区地块","bur_paint"},{U"仅限防区内车间","bur_limit_ws"},{U"保存防区设置","bur_save_cfg"},'
    '{U"Uristinspect","lbl_urist"},'
    '{U"深度档案","card_unit_insp"},{U"设施管理","card_bld_insp"},'
    '{U"输入昵称","hint_unit_nick"},{U"保存昵称","btn_save_nick"},{U"驱逐离境","btn_expel"},'
    '{U"标记屠宰","btn_slaughter"},{U"取消屠宰","btn_unslaughter"},{U"标记阉割","btn_geld"},'
    '{U"伤情与医疗","utab_health"},{U"随身物品","utab_inv"},{U"亲友信仰与房间","utab_rel"},{U"技能与属性","utab_skill"},'
    '{U"拆除设施","btn_deconstruct"},{U"搜索配方","hint_rec_search"},{U"添加任务","btn_add_job"},'
    '{U"循环","chk_job_rep"},{U"拒接通用工单","chk_ws_block"},{U"保存车间配置","btn_save_ws"},'
    '{U"季节性施肥","chk_farm_fert"},{U"应用农田轮作","btn_save_farm"},'
    '{U"搜索物品","hint_stock_search"},{U"禁用","btn_st_forbid"},{U"解禁","btn_st_reclaim"},{U"熔炼","btn_st_melt"},'
    '{U"厨房与酿造","tab_kitchen"},{U"搜索食材","hint_kit_search"},{U"允许烹饪","hdr_allow_cook"},'
    '{U"经济石材","tab_stones"},{U"保护","chk_econ_stone"},'
    '{U"设置","settings"},'
)

INPUT_MODULE = p5.INPUT_MODULE.replace('phase5', 'phase8').replace('P5_WORK', 'P8_WORK').replace(p5.UI_CAPTURE, UI_CAPTURE)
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

PHASE8_CHAMBER_LUA = r'''
local json = require('json')
local w = df.global.world
local p = df.global.plotinfo
df.global.pause_state = true

-- Find an interior subterranean Z level with allocated map blocks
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
local soil_floor_tt = df.tiletype.SoilFloor1

-- Carve clean chamber at tz: x=20..50, y=20..34
for y = 19, 35 do
    for x = 19, 51 do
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
        if x == 19 or x == 51 or y == 19 or y == 35 then
            b.tiletype[x % 16][y % 16] = rough_wall_tt
        else
            b.tiletype[x % 16][y % 16] = rough_floor_tt
        end
    end
end

-- Soil patch at (39..40, 26..27, tz) for subterranean FarmPlot
for y = 26, 27 do
    for x = 39, 40 do
        dfhack.maps.getTileBlock(x, y, tz).tiletype[x % 16][y % 16] = soil_floor_tt
    end
end

-- Citizen u1 ("Uristinspect") at (22, 20, tz), non-noble citizen u_expel at (25, 20, tz)
local u1 = assert(df.unit.find(phase2_ids[1]))
u1.name.first_name = 'uristinspect'
u1.name.has_name = true
if u1.status.current_soul then
    u1.status.current_soul.name.first_name = 'uristinspect'
    u1.status.current_soul.name.has_name = true
    local emo = df.personality_moodst:new()
    emo.type = df.emotion_type.ACCEPTANCE
    emo.thought = df.unit_thought_type.Dream
    emo.strength = 10
    emo.year = df.global.cur_year
    emo.year_tick = df.global.cur_year_tick
    u1.status.current_soul.personality.emotions:insert('#', emo)
end
u1.pos.x = 22; u1.pos.y = 20; u1.pos.z = tz
dfhack.maps.getTileBlock(22, 20, tz).occupancy[22 % 16][20 % 16].unit = true

local function has_relative_blocking_pos(nobles)
    if not nobles then return false end
    for _, np in ipairs(nobles) do
        local pos = np.position
        if pos and (pos.flags.SUCCESSION_BY_HEIR or pos.land_holder > 0 or pos.flags.ELECTED or pos.responsibilities.MEET_WORKERS) then
            return true
        end
    end
    return false
end

local function unit_family_expel_ok(cand)
    if not cand or not dfhack.units.isAdult(cand) or cand.flags1.caged or cand.flags1.chained then
        return false
    end
    local nobles = dfhack.units.getNoblePositions(cand)
    if nobles and #nobles > 0 then return false end
    for _, pun in ipairs(df.global.plotinfo.punishments) do
        if pun and pun.criminal == cand.id then return false end
    end
    local hf = df.historical_figure.find(cand.hist_figure_id)
    if hf then
        for _, link in ipairs(hf.histfig_links) do
            local lt = link:getType()
            if lt == df.histfig_hf_link_type.SPOUSE or lt == df.histfig_hf_link_type.CHILD then
                local rhf = df.historical_figure.find(link.target_hf)
                if rhf and rhf.died_year == -1 then
                    if has_relative_blocking_pos(dfhack.units.getNoblePositions(rhf)) then return false end
                    local ru = df.unit.find(rhf.unit_id)
                    local is_minor_child = (lt == df.histfig_hf_link_type.CHILD) and (
                        (ru and not dfhack.units.isAdult(ru)) or
                        (not ru and (rhf.profession == df.profession.BABY or rhf.profession == df.profession.CHILD))
                    )
                    if lt == df.histfig_hf_link_type.SPOUSE or is_minor_child then
                        if not ru or dfhack.units.isDead(ru) or ru.flags1.inactive or ru.flags1.forest then
                            return false
                        end
                    end
                end
            end
        end
    end
    local su = df.unit.find(cand.relationship_ids.Spouse)
    if su and not dfhack.units.isDead(su) then
        if has_relative_blocking_pos(dfhack.units.getNoblePositions(su)) or su.flags1.inactive or su.flags1.forest then
            return false
        end
    end
    return true
end

local u_expel = nil
for idx = #phase2_ids, 2, -1 do
    local cand = df.unit.find(phase2_ids[idx])
    if unit_family_expel_ok(cand) then
        u_expel = cand
        break
    end
end
assert(u_expel, 'No family/justice eligible citizen found for expel test')
u_expel.pos.x = 25; u_expel.pos.y = 20; u_expel.pos.z = tz
dfhack.maps.getTileBlock(25, 20, tz).occupancy[25 % 16][20 % 16].unit = true

-- Find or configure a tame, fort-controlled, non-pet, male geldable animal ("Bulltest") at (23, 20, tz)
local animal = nil
for pass = 1, 3 do
    for _, u in ipairs(w.units.active) do
        if dfhack.units.isAnimal(u) and not dfhack.units.isDead(u) and
           (pass >= 2 or (u.sex == df.pronoun_type.he and dfhack.units.isGeldable(u) and dfhack.units.isTame(u) and dfhack.units.isFortControlled(u))) and
           (pass == 3 or (dfhack.units.isTame(u) and dfhack.units.isFortControlled(u))) then
            local raw = w.raws.creatures.all[u.race]
            local male_caste = (u.sex == df.pronoun_type.he and dfhack.units.isGeldable(u)) and u.caste or -1
            if male_caste < 0 and raw then
                for ci, cr in ipairs(raw.caste) do
                    if cr.sex == df.pronoun_type.he and cr.flags.GELDABLE then
                        male_caste = ci
                        break
                    end
                end
            end
            if male_caste >= 0 then
                u.caste = male_caste
                u.sex = df.pronoun_type.he
                if u.hist_figure_id >= 0 then
                    local hf = df.historical_figure.find(u.hist_figure_id)
                    if hf then hf.caste = male_caste; hf.sex = df.pronoun_type.he end
                end
                u.civ_id = p.civ_id
                u.flags1.tame = true
                u.flags1.merchant = false
                u.flags1.diplomat = false
                u.flags1.forest = false
                u.flags2.roaming_wilderness_population_source = false
                u.flags2.roaming_wilderness_population_source_not_a_map_feature = false
                u.training_level = df.animal_training_level.Domesticated
                u.relationship_ids.PetOwner = -1
                u.flags2.slaughter = false
                u.flags3.gelded = false
                u.flags3.marked_for_gelding = false
                for _, wd in ipairs(u.body.wounds) do
                    for _, pt in ipairs(wd.parts) do pt.flags2.gelded = false end
                end
                u.name.first_name = 'bulltest'
                u.name.has_name = true
                if u.status.current_soul then
                    u.status.current_soul.name.first_name = 'bulltest'
                    u.status.current_soul.name.has_name = true
                end
                u.pos.x = 23; u.pos.y = 20; u.pos.z = tz
                dfhack.maps.getTileBlock(23, 20, tz).occupancy[23 % 16][20 % 16].unit = true
                animal = u
                break
            end
        end
    end
    if animal then break end
end
assert(animal and dfhack.units.isFortControlled(animal) and dfhack.units.isGeldable(animal) and not dfhack.units.isPet(animal), 'Missing geldable tame animal')

-- Create a fortress squad for Barracks assignment test
local entity = assert(df.historical_entity.find(p.group_id))
local captain = nil
for _, a in ipairs(entity.positions.assignments) do
    for _, pos in ipairs(entity.positions.own) do
        if a.position_id == pos.id and pos.squad_size > 0 and a.squad_id == -1 and not captain then
            captain = a
        end
    end
end
assert(captain, 'Missing militia captain position slot')
local squad = assert(dfhack.military.makeSquad(captain.id))
squad.alias = 'Phase8Guard'
local u_mil = assert(df.unit.find(phase2_ids[2]))
assert(dfhack.military.addToSquad(u_mil.id, squad.id, 1))

-- Create completed Mason's Workshop (3x3 at 39..41, 21..23), completed 2x2 FarmPlot (39..40, 26..27), and disposable Chair (44, 21)
local masons = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.Workshop,
    subtype = df.workshop_type.Masons,
    pos = {x = 39, y = 21, z = tz},
})
for i = #masons.jobs - 1, 0, -1 do dfhack.job.removeJob(masons.jobs[i]) end
masons.construction_stage = masons:getMaxBuildStage()

local farm = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.FarmPlot,
    pos = {x = 39, y = 26, z = tz},
    width = 2,
    height = 2,
})
for i = #farm.jobs - 1, 0, -1 do dfhack.job.removeJob(farm.jobs[i]) end
farm.construction_stage = farm:getMaxBuildStage()

local granite = assert(dfhack.matinfo.find('INORGANIC:GRANITE'))
local iron = assert(dfhack.matinfo.find('INORGANIC:IRON'))
local function spawn(itype, sub, mat, pos)
    local items = dfhack.items.createItem(u1, itype, sub, mat.type, mat.index)
    local it = assert(items[1], 'Failed to spawn item')
    dfhack.items.moveToGround(it, pos)
    it.flags.forbid = false
    return it
end

local chair_item = spawn(df.item_type.CHAIR, -1, granite, {x = 44, y = 21, z = tz})
local chair_bld = assert(dfhack.buildings.constructBuilding{
    type = df.building_type.Chair,
    pos = {x = 44, y = 21, z = tz},
    items = {chair_item},
})
for i = #chair_bld.jobs - 1, 0, -1 do dfhack.job.removeJob(chair_bld.jobs[i]) end
chair_bld.construction_stage = chair_bld:getMaxBuildStage()

-- Spawn iron short sword (for Stocks Forbid/Reclaim/Melt) & boulders on chamber floor
local sword_sub = 0
for i, def in ipairs(w.raws.itemdefs.weapons) do
    if def.id == 'ITEM_WEAPON_SWORD_SHORT' then sword_sub = i; break end
end
local sword = spawn(df.item_type.WEAPON, sword_sub, iron, {x = 33, y = 30, z = tz})
for k = 1, 4 do
    spawn(df.item_type.BOULDER, -1, granite, {x = 28 + k, y = 30, z = tz})
end

-- Find first economic stone index for Economic Stone toggle verification
local econ_idx = -1
local max_econ = math.min(#w.raws.inorganics.all, #p.economic_stone) - 1
for i = 0, max_econ do
    local raw = w.raws.inorganics.all[i]
    local is_flux = false
    for _, cls in ipairs(raw.material.reaction_class) do
        if cls.value == 'FLUX' then is_flux = true; break end
    end
    if #raw.economic_uses > 0 or #raw.metal_ore.mat_index > 0 or is_flux then
        econ_idx = i
        break
    end
end
assert(econ_idx >= 0, 'No economic stone found in raws')

df.global.window_x = 18
df.global.window_y = 18
df.global.window_z = tz
df.global.gps.viewport_zoom_factor = 128
df.global.gps.main_thread_requesting_reshape = true
df.global.enabler.must_do_render_things_before_display = true
df.global.gps.force_full_display_count = 2

phase8_ctx = {
    z = tz,
    u1_id = u1.id,
    expel_id = u_expel.id,
    expel_hf_id = u_expel.hist_figure_id,
    animal_id = animal.id,
    squad_id = squad.id,
    masons_id = masons.id,
    farm_id = farm.id,
    chair_bld_id = chair_bld.id,
    sword_id = sword.id,
    econ_idx = econ_idx,
    econ_initial = p.economic_stone[econ_idx],
}
print(json.encode(phase8_ctx))
'''


class Driver:
    def __init__(self, client, game, runtime, work):
        self.client, self.game, self.runtime, self.work = client, game, runtime, work

    def send(self, kind, *args):
        return lua(self.client, 'local r=phase8_input(' + ','.join(json.dumps(x) for x in (kind, *args)) + ');if r~=nil then print(r) end')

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

    def drag(self, x1, y1, x2, y2, btn=1):
        self.move(x1, y1)
        self.send('button_btn', int(x1), int(y1), True, int(btn))
        self.frames(2)
        self.move(x2, y2)
        self.frames(2)
        ui_mid = self.capture()
        self.send('button_btn', int(x2), int(y2), False, int(btn))
        self.frames(5)
        return ui_mid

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

    def tile_px(self, wx, wy):
        st = status(self.client)
        tpx = (st['viewport_zoom_factor'] * 32) // 128
        return (wx - st['window_x']) * tpx + tpx // 2, (wy - st['window_y']) * tpx + tpx // 2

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
        for attempt in range(24 if scroll else 1):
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


def exercise_phase8(client, game, runtime, work, results):
    d = Driver(client, game, runtime, work)
    results['population'] = p2.populate(client)
    ctx = json.loads(lua(client, PHASE8_CHAMBER_LUA))
    results['chamber_fixture'] = ctx
    tz = ctx['z']

    lua(client, 'df.global.world.reindex_pathfinding=true;df.global.pause_state=false')
    wait_for(
        game,
        'Chamber walkability group recomputed',
        lambda: True if lua(client, f'print(dfhack.maps.canWalkBetween({{x=22,y=20,z={tz}}},{{x=39,y=21,z={tz}}}))').strip() == 'true' else (d.frames(2) and None),
        15,
    )
    lua(client, f'''
df.global.pause_state = true
df.global.window_x = 18; df.global.window_y = 18; df.global.window_z = {tz}; df.global.cursor.x = -30000
local function pin(uid, px, py)
    local u = df.unit.find(uid)
    if u then
        u.pos.x = px; u.pos.y = py; u.pos.z = {tz}
        dfhack.maps.getTileBlock(px, py, {tz}).occupancy[px % 16][py % 16].unit = true
    end
end
pin({ctx["u1_id"]}, 22, 20)
pin({ctx["animal_id"]}, 23, 20)
pin({ctx["expel_id"]}, 25, 20)
local bull = df.unit.find({ctx["animal_id"]})
if bull and not dfhack.units.isGeldable(bull) then
    local raw = df.global.world.raws.creatures.all[bull.race]
    for ci, cr in ipairs(raw.caste) do
        if cr.sex == df.pronoun_type.he and cr.flags.GELDABLE then
            bull.caste = ci; bull.sex = df.pronoun_type.he
            if bull.hist_figure_id >= 0 then
                local hf = df.historical_figure.find(bull.hist_figure_id)
                if hf then hf.caste = ci; hf.sex = df.pronoun_type.he end
            end
            break
        end
    end
end
''')
    d.frames(12)

    st0 = wait_for(
        game,
        'Phase 8 takeover ready with 250 citizens and idle demand gates',
        lambda: s if (s := status(client))['assignable_adults'] == 250 and s['ui_takeover_active'] else None,
        30,
    )
    for gk in ('zones_burrows_generation', 'unit_inspector_generation', 'building_inspector_generation', 'stocks_kitchen_generation'):
        require(st0[gk] == 0, f'Idle fortress must NOT run {gk}: {st0}')

    # 1. Verify 250-citizen regular snapshot budget < 500 us with M7 & M8 closed!
    snap_samples = []
    last_seq = st0['snapshot_seq']
    for _ in range(16):
        nxt = wait_for(game, 'Next snapshot sample', lambda: s if (s := status(client))['snapshot_seq'] > last_seq else None, 15)
        last_seq = nxt['snapshot_seq']
        snap_samples.append(nxt['last_snapshot_us'])
        for gk in ('zones_burrows_generation', 'unit_inspector_generation', 'building_inspector_generation', 'stocks_kitchen_generation'):
            require(nxt[gk] == 0, f'{gk} ran while M7/M8 closed')
        d.frames(1)
    results['snapshot_us_samples'] = snap_samples
    results['snapshot_us_median'] = statistics.median(snap_samples)
    require(results['snapshot_us_median'] < 500.0, f'Snapshot median exceeded 500 us: {snap_samples}')

    # 2. M7 Stockpiles ("储藏 [P]")!
    d.click_label('dock_stock', '##ModernUiBottomDock')
    wait_for(game, 'Zones/Burrows collector active',
             lambda: s if (s := status(client))['zones_burrows_generation'] > 0 else (d.frames(2) and None), 15)
    require('##ModernUiZonesBurrowsDrawer' in d.windows(), 'Clicking 储藏 [P] did not open ##ModernUiZonesBurrowsDrawer')

    # Paint Food stockpile (3x2 = 6 tiles at 22..24, 21..22) and Stone stockpile (2x2 = 4 tiles at 26..27, 21..22):
    d.click_label('sp_pre_food', '##ModernUiZonesBurrowsDrawer')
    ui_mid_sp = d.drag(*d.tile_px(22, 21), *d.tile_px(24, 22))
    require(any(w['name'] == '##ModernUiZonesBurrowsPreviewCanvas' for w in ui_mid_sp['windows']),
            '##ModernUiZonesBurrowsPreviewCanvas missing during stockpile drag')
    d.click_label('sp_pre_stone', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(26, 21), *d.tile_px(27, 22))

    # Select Stone stockpile in ##M7StockpileList (second selectable row), set use_links_only, link to Mason's & Food pile:
    sp_ids = json.loads(lua(client, f'''
local sp_food = dfhack.buildings.findAtTile(22, 21, {tz})
local sp_stone = dfhack.buildings.findAtTile(26, 21, {tz})
print(require('json').encode({{
    food_id = sp_food and sp_food.id or -1,
    stone_id = sp_stone and sp_stone.id or -1,
}}))
'''))
    require(sp_ids['food_id'] >= 0 and sp_ids['stone_id'] >= 0, f'Stockpiles not created: {sp_ids}')

    # Customize Stone stockpile mat[0] = 0 in native DF settings, then save config via UI (must preserve mat[0] == 0!):
    lua(client, f'df.building.find({sp_ids["stone_id"]}).settings.stone.mats[0] = 0')
    d.click_label('sp_row', '##M7StockpileList', scroll=True, idx=1)
    d.frames(4)
    d.click_label('sp_links_only', '##M7StockpileDetail', scroll=True)
    d.click_label('sp_save_cfg', '##M7StockpileDetail', scroll=True)
    d.frames(4)

    # Extend Stone stockpile to (28, 21) via sp_extend, then erase (24, 22) from Food stockpile via sp_erase:
    d.click_label('sp_extend', '##ModernUiZonesBurrowsDrawer')
    d.click(*d.tile_px(28, 21))
    d.frames(4)

    # Link Stone stockpile -> GiveToWorkshop (Mason's Workshop) and -> GiveToPile (Food stockpile):
    d.click_label('lk_give_ws', '##M7StockpileDetail', scroll=True)
    d.click_label('lk_add_target', '##M7StockpileDetail', scroll=True)
    d.frames(4)
    d.click_label('lk_give_sp', '##M7StockpileDetail', scroll=True)
    d.click_label('lk_add_target', '##M7StockpileDetail', scroll=True)
    d.frames(4)

    # Erase corner tile (24, 22) from Food stockpile:
    d.click_label('sp_erase', '##ModernUiZonesBurrowsDrawer')
    d.click(*d.tile_px(24, 22))
    d.frames(4)

    sp_verify = json.loads(lua(client, f'''
local sp1 = df.building.find({sp_ids["food_id"]})
local sp2 = df.building.find({sp_ids["stone_id"]})
local masons = df.building.find({ctx["masons_id"]})
local erased_pile_flag = dfhack.maps.getTileBlock(24, 22, {tz}).designation[24 % 16][22 % 16].pile
local erased_occ_none = (dfhack.maps.getTileBlock(24, 22, {tz}).occupancy[24 % 16][22 % 16].building == df.tile_building_occ.None)
local erased_bld = dfhack.buildings.findAtTile(24, 22, {tz})
local extended_bld = dfhack.buildings.findAtTile(28, 21, {tz})
local kept_pile_flag = dfhack.maps.getTileBlock(22, 21, {tz}).designation[22 % 16][21 % 16].pile
print(require('json').encode({{
    food_plants_vec = #sp1.settings.food.plants,
    food_drinks_vec = #sp1.settings.food.drink_plant,
    food_max_barrels = sp1.storage.max_barrels,
    erased_pile_flag = erased_pile_flag,
    erased_occ_none = erased_occ_none,
    erased_find_nil = (erased_bld == nil),
    extended_find_ok = (extended_bld ~= nil and extended_bld.id == sp2.id),
    kept_pile_flag = kept_pile_flag,
    stone_mats_vec = #sp2.settings.stone.mats,
    stone_mat0_preserved = (sp2.settings.stone.mats[0] == 0),
    stone_wheelbarrows = sp2.storage.max_wheelbarrows,
    stone_links_only = sp2.stockpile_flag.use_links_only,
    give_ws_cnt = #sp2.links.give_to_workshop,
    ws_take_cnt = #masons.profile.links.take_from_pile,
    give_sp_cnt = #sp2.links.give_to_pile,
    sp1_take_cnt = #sp1.links.take_from_pile,
}}))
'''))
    require(sp_verify['food_plants_vec'] > 0 and sp_verify['food_drinks_vec'] > 0 and
            sp_verify['food_max_barrels'] == 5 and not sp_verify['erased_pile_flag'] and
            sp_verify['erased_occ_none'] and sp_verify['erased_find_nil'] and
            sp_verify['extended_find_ok'] and sp_verify['kept_pile_flag'] and
            sp_verify['stone_mats_vec'] > 0 and sp_verify['stone_mat0_preserved'] and
            sp_verify['stone_wheelbarrows'] == 1 and sp_verify['stone_links_only'] and
            sp_verify['give_ws_cnt'] == 1 and sp_verify['ws_take_cnt'] == 1 and
            sp_verify['give_sp_cnt'] == 1 and sp_verify['sp1_take_cnt'] == 1,
            f'Stockpile verification failed: {sp_verify}')
    results['stockpiles'] = sp_verify

    # 3. M7 Activity Zones & Locations ("区域 [Z]")!
    d.click_label('dock_zone', '##ModernUiBottomDock')
    d.frames(4)

    # 3a. Bedroom (22..23, 24..25) + owner assignment + verify 场所挂载 is hidden on Bedroom:
    d.click_label('z_bedroom', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(22, 24), *d.tile_px(23, 25))
    d.click_label('z_row_any', '##M7ZoneList', idx=0)
    d.frames(4)
    require(d.find_label('z_loc_header', '##M7ZoneDetail') is None,
            '场所挂载 must NOT be shown on a Bedroom zone!')
    d.click_label('z_assign_urist', '##M7ZoneDetail', scroll=True)
    d.frames(4)

    # 3b. Hospital (25..27, 24..25) + Temple (29..30, 24..25) + Pasture (32..33, 24..25) + Barracks (35..36, 24..25):
    d.click_label('zg_public', '##ModernUiZonesBurrowsDrawer')
    d.click_label('z_hospital', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(25, 24), *d.tile_px(27, 25))
    d.click_label('z_temple', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(29, 24), *d.tile_px(30, 25))
    d.click_label('zg_nature', '##ModernUiZonesBurrowsDrawer')
    d.click_label('z_pen', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(32, 24), *d.tile_px(33, 25))
    d.click_label('zg_mil', '##ModernUiZonesBurrowsDrawer')
    d.click_label('z_barracks', '##ModernUiZonesBurrowsDrawer')
    d.drag(*d.tile_px(35, 24), *d.tile_px(36, 25))

    # Select Hospital (idx=1 in ##M7ZoneList) -> verify 场所挂载 & save quotas!
    d.click_label('z_row_any', '##M7ZoneList', scroll=True, idx=1)
    d.frames(4)
    require(d.find_label('z_loc_header', '##M7ZoneDetail') is not None,
            '场所挂载 header missing on Hospital MeetingHall!')
    d.click_label('z_save_hosp', '##M7ZoneDetail', scroll=True)
    d.frames(4)

    # Select Pasture (idx=3 in ##M7ZoneList) -> assign Phase8Bull!
    d.click_label('z_row_any', '##M7ZoneList', scroll=True, idx=3)
    d.frames(4)
    d.click_label('z_anim_bull', '##M7ZoneDetail', scroll=True)
    d.frames(4)

    # Select Barracks (idx=4 in ##M7ZoneList) -> check 住宿 + 训练 + 应用!
    d.click_label('z_row_any', '##M7ZoneList', scroll=True, idx=4)
    d.frames(4)
    d.click_label('z_sq_sleep', '##M7ZoneDetail', scroll=True)
    d.click_label('z_sq_train', '##M7ZoneDetail', scroll=True)
    d.click_label('z_sq_apply', '##M7ZoneDetail', scroll=True)
    d.frames(4)

    zones_verify = json.loads(lua(client, f'''
local bed_z = (dfhack.buildings.findCivzonesAt({{x=22, y=24, z={tz}}}) or {{}})[1]
local hosp_z = (dfhack.buildings.findCivzonesAt({{x=25, y=24, z={tz}}}) or {{}})[1]
local temp_z = (dfhack.buildings.findCivzonesAt({{x=29, y=24, z={tz}}}) or {{}})[1]
local pen_z = (dfhack.buildings.findCivzonesAt({{x=32, y=24, z={tz}}}) or {{}})[1]
local bar_z = (dfhack.buildings.findCivzonesAt({{x=35, y=24, z={tz}}}) or {{}})[1]
local sq = df.squad.find({ctx["squad_id"]})
local bull = df.unit.find({ctx["animal_id"]})
local bull_ref = false
for _, r in ipairs(bull.general_refs) do
    if df.general_ref_building_civzone_assignedst:is_instance(r) and r.building_id == pen_z.id then
        bull_ref = true
    end
end
print(require('json').encode({{
    bed_id = bed_z and bed_z.id or -1,
    bed_owner = bed_z and bed_z.assigned_unit_id or -1,
    hosp_id = hosp_z and hosp_z.id or -1,
    hosp_loc_id = hosp_z and hosp_z.location_id or -1,
    temp_id = temp_z and temp_z.id or -1,
    temp_loc_id = temp_z and temp_z.location_id or -1,
    worldgen_temples = #df.global.world.worldgen_status.temples,
    pen_id = pen_z and pen_z.id or -1,
    pen_units = pen_z and #pen_z.assigned_units or 0,
    bull_ref = bull_ref,
    bar_id = bar_z and bar_z.id or -1,
    bar_squads = bar_z and #bar_z.squad_room_info or 0,
    sq_rooms = sq and #sq.rooms or 0,
}}))
'''))
    require(zones_verify['bed_owner'] == ctx['u1_id'] and
            zones_verify['hosp_loc_id'] >= 0 and zones_verify['temp_loc_id'] >= 0 and
            zones_verify['worldgen_temples'] == 0 and
            zones_verify['pen_units'] == 1 and zones_verify['bull_ref'] and
            zones_verify['bar_squads'] == 1 and zones_verify['sq_rooms'] == 1,
            f'Zones & Locations verification failed: {zones_verify}')
    results['zones_locations'] = zones_verify

    # 4. M7 Burrows ("防区 [U]")!
    d.click_label('dock_burrow', '##ModernUiBottomDock')
    d.frames(4)
    d.click_label('hint_new_burrow', '##ModernUiZonesBurrowsDrawer')
    d.text('SafeVault')
    d.click_label('btn_new_burrow', '##ModernUiZonesBurrowsDrawer')
    wait_for(game, 'SafeVault burrow created',
             lambda: s if (s := status(client))['burrows'] >= 1 else (d.frames(2) and None), 15)
    d.click_label('bur_sel_vault', '##M7BurrowList')
    d.frames(4)
    d.click_label('bur_paint', '##M7BurrowDetail')
    d.drag(*d.tile_px(22, 28), *d.tile_px(24, 29))
    require('##ModernUiZonesBurrowsPreviewCanvas' in d.windows(),
            'Burrow span highlight canvas missing while Burrows tab active')
    d.click_label('lbl_urist', '##M7BurrowDetail', scroll=True)
    d.frames(4)
    d.click_label('bur_limit_ws', '##M7BurrowDetail')
    d.click_label('bur_save_cfg', '##M7BurrowDetail')
    d.frames(4)

    # Toggle emergency pause -> active restriction!
    d.click_label('bur_pause', '##M7BurrowList')
    d.frames(4)
    bur_paused_check = json.loads(lua(client, f'''
local b = df.global.plotinfo.burrows.list[0]
local u1 = df.unit.find({ctx["u1_id"]})
print(require('json').encode({{
    paused = b.flags.suspended,
    active_cnt = #u1.burrows,
    inactive_cnt = #u1.inactive_burrows,
}}))
'''))
    require(bur_paused_check['paused'] and bur_paused_check['active_cnt'] == 0 and bur_paused_check['inactive_cnt'] == 1,
            f'Burrow pause migration failed: {bur_paused_check}')

    d.click_label('bur_activate', '##M7BurrowList')
    d.frames(4)
    bur_active_check = json.loads(lua(client, f'''
local b = df.global.plotinfo.burrows.list[0]
local u1 = df.unit.find({ctx["u1_id"]})
print(require('json').encode({{
    id = b.id,
    name = b.name,
    limit_ws = b.flags.limit_workshops,
    paused = b.flags.suspended,
    active_cnt = #u1.burrows,
    inactive_cnt = #u1.inactive_burrows,
    tile_22_28 = dfhack.burrows.isAssignedTile(b, {{x=22, y=28, z={tz}}}),
}}))
'''))
    require(not bur_active_check['paused'] and bur_active_check['limit_ws'] and
            bur_active_check['active_cnt'] == 1 and bur_active_check['inactive_cnt'] == 0 and
            bur_active_check['tile_22_28'] and bur_active_check['name'] == 'SafeVault',
            f'Burrow re-activation failed: {bur_active_check}')
    results['burrows'] = bur_active_check

    # Close M7 tool & drawer with Escape x2
    d.key('Escape')
    d.key('Escape')
    d.frames(4)

    # 5. M8 Deep Unit Inspector ("深度档案")!
    # 5a. Citizen u1 at (22, 20): open 深度档案, cycle all 5 tabs, set nickname "Ironbeard"
    d.click(*d.tile_px(22, 20))
    d.frames(4)
    d.click_label('card_unit_insp', '##ModernUiSelectedCard')
    wait_for(game, 'Unit inspector snapshot populated',
             lambda: s if (s := status(client))['unit_inspector_generation'] > 0 else (d.frames(2) and None), 15)
    require('##ModernUiUnitInspector' in d.windows(), '##ModernUiUnitInspector did not open')
    for tab_key in ('utab_health', 'utab_inv', 'utab_rel', 'utab_skill'):
        d.click_label(tab_key, '##ModernUiUnitInspector')
    d.click_label('hint_unit_nick', '##ModernUiUnitInspector')
    d.text('Ironbeard')
    d.click_label('btn_save_nick', '##ModernUiUnitInspector')
    d.frames(4)

    # 5b. Tame male animal at (23, 20): toggle slaughter on -> off, toggle gelding on!
    d.key('Escape')  # close unit inspector
    d.click(*d.tile_px(23, 20))
    d.frames(4)
    d.click_label('card_unit_insp', '##ModernUiSelectedCard')
    d.frames(6)
    d.click_label('btn_slaughter', '##ModernUiUnitInspector')
    d.frames(4)
    require(lua(client, f'print(df.unit.find({ctx["animal_id"]}).flags2.slaughter)') == 'true', 'Animal slaughter mark failed')
    d.click_label('btn_unslaughter', '##ModernUiUnitInspector')
    d.frames(4)
    geld_btn_lbl = d.click_label('btn_geld', '##ModernUiUnitInspector')
    d.frames(6)

    # 5c. Non-noble citizen u_expel at (25, 20): expel from fortress!
    d.key('Escape')
    d.click(*d.tile_px(25, 20))
    d.frames(4)
    d.click_label('card_unit_insp', '##ModernUiSelectedCard')
    d.frames(6)
    d.click_label('btn_expel', '##ModernUiUnitInspector')
    d.frames(4)

    unit_insp_verify = json.loads(lua(client, f'''
local u1 = df.unit.find({ctx["u1_id"]})
local bull = df.unit.find({ctx["animal_id"]})
local exp = df.unit.find({ctx["expel_id"]})
local has_expel_event = false
for i = #df.global.world.history.events - 1, math.max(0, #df.global.world.history.events - 20), -1 do
    local ev = df.global.world.history.events[i]
    if df.history_event_entity_expels_hfst:is_instance(ev) and ev.expelled == {ctx["expel_hf_id"]} then
        has_expel_event = true
        break
    end
end
print(require('json').encode({{
    u1_nick = u1.name.nickname,
    bull_slaughter = bull.flags2.slaughter,
    bull_gelding = bull.flags3.marked_for_gelding,
    bull_sex = bull.sex,
    bull_caste = bull.caste,
    bull_geldable = dfhack.units.isGeldable(bull),
    bull_gelded = dfhack.units.isGelded(bull),
    bull_tame = dfhack.units.isTame(bull),
    bull_ctrl = dfhack.units.isFortControlled(bull),
    bull_anim = dfhack.units.isAnimal(bull),
    expel_forest = exp.flags1.forest,
    has_expel_event = has_expel_event,
}}))
'''))
    unit_insp_verify['geld_btn_rect'] = geld_btn_lbl['rect']
    require(unit_insp_verify['u1_nick'] == 'Ironbeard' and
            not unit_insp_verify['bull_slaughter'] and unit_insp_verify['bull_gelding'] and
            unit_insp_verify['expel_forest'] and unit_insp_verify['has_expel_event'],
            f'Unit inspector verification failed: {unit_insp_verify}')
    results['unit_inspector'] = unit_insp_verify
    d.key('Escape')

    # 6. M8 Building / Workshop / Farm Inspector ("设施管理")!
    # 6a. Completed Mason's Workshop at (39, 21): Pinyin search "men" -> add ConstructDoor -> repeat -> save profile!
    d.click(*d.tile_px(39, 21))
    d.frames(4)
    d.click_label('card_bld_insp', '##ModernUiSelectedCard')
    wait_for(game, 'Building inspector snapshot populated',
             lambda: s if (s := status(client))['building_inspector_generation'] > 0 else (d.frames(2) and None), 15)
    require('##ModernUiBuildingInspector' in d.windows(), '##ModernUiBuildingInspector did not open')
    d.click_label('hint_rec_search', '##M8BldBody')
    d.text('men')
    d.click_label('btn_add_job', '##M8RecipeList')
    d.frames(4)
    d.click_label('chk_job_rep', '##M8BldBody')
    d.click_label('chk_ws_block', '##M8BldBody', scroll=True)
    d.click_label('btn_save_ws', '##M8BldBody', scroll=True)
    d.frames(4)

    # 6b. FarmPlot at (39, 26): toggle 季节性施肥 + 应用农田轮作!
    d.key('Escape')
    d.click(*d.tile_px(39, 26))
    d.frames(4)
    d.click_label('card_bld_insp', '##ModernUiSelectedCard')
    d.frames(6)
    d.click_label('chk_farm_fert', '##M8BldBody')
    d.click_label('btn_save_farm', '##M8BldBody')
    d.frames(4)

    # 6c. Disposable Chair at (44, 21): DeconstructBuilding!
    d.key('Escape')
    d.click(*d.tile_px(44, 21))
    d.frames(4)
    d.click_label('card_bld_insp', '##ModernUiSelectedCard')
    d.frames(6)
    d.click_label('btn_deconstruct', '##ModernUiBuildingInspector')
    d.frames(4)

    bld_insp_verify = json.loads(lua(client, f'''
local masons = df.building.find({ctx["masons_id"]})
local farm = df.building.find({ctx["farm_id"]})
local chair = df.building.find({ctx["chair_bld_id"]})
local chair_removing = (not chair) or dfhack.buildings.markedForRemoval(chair)
print(require('json').encode({{
    masons_jobs = #masons.jobs,
    job0_repeat = (#masons.jobs > 0) and masons.jobs[0].flags['repeat'] or false,
    ws_block_orders = masons.profile.flags.block_general_orders,
    ws_min_skill = masons.profile.min_level,
    ws_max_skill = masons.profile.max_level,
    farm_fertilize = farm.farm_flags.seasonal_fertilize,
    chair_removing = chair_removing,
}}))
'''))
    require(bld_insp_verify['masons_jobs'] == 1 and bld_insp_verify['job0_repeat'] and
            bld_insp_verify['ws_block_orders'] and bld_insp_verify['ws_min_skill'] <= bld_insp_verify['ws_max_skill'] and
            bld_insp_verify['farm_fertilize'] and bld_insp_verify['chair_removing'],
            f'Building inspector verification failed: {bld_insp_verify}')
    results['building_inspector'] = bld_insp_verify
    d.key('Escape')

    # 7. M8 Global Stocks, Kitchen & Economic Stone ("库存 [K]")!
    d.click_label('dock_stocks', '##ModernUiBottomDock')
    wait_for(game, 'Stocks/Kitchen collector active',
             lambda: s if (s := status(client))['stocks_kitchen_generation'] > 0 else (d.frames(2) and None), 15)
    require('##ModernUiStocksKitchen' in d.windows(), '##ModernUiStocksKitchen did not open')

    # 7a. Search iron short sword ("iron" or "铁") -> Forbid -> Reclaim -> Melt!
    d.click_label('hint_stock_search', '##ModernUiStocksKitchen')
    d.text('iron')
    d.frames(3)
    d.click_label('btn_st_forbid', '##ModernUiStocksKitchen')
    require(lua(client, f'print(df.item.find({ctx["sword_id"]}).flags.forbid)') == 'true', 'Batch Forbid failed')
    d.click_label('btn_st_reclaim', '##ModernUiStocksKitchen')
    require(lua(client, f'print(df.item.find({ctx["sword_id"]}).flags.forbid)') == 'false', 'Batch Reclaim failed')
    d.click_label('btn_st_melt', '##ModernUiStocksKitchen')

    # 7b. Kitchen & Brewing sub-tab: filter plump helmet -> toggle ##AllowCook on first row!
    d.click_label('tab_kitchen', '##ModernUiStocksKitchen')
    d.frames(4)
    d.click_label('hint_kit_search', '##ModernUiStocksKitchen')
    d.text('plump')
    d.frames(3)
    hdr_cook = d.find_label('hdr_allow_cook', '##ModernUiStocksKitchen')
    require(hdr_cook is not None, 'Kitchen header 允许烹饪 missing')
    d.click(hdr_cook['rect'][0] + 12, hdr_cook['rect'][3] + 18)
    d.frames(4)

    # 7c. Economic Stone sub-tab: toggle first economic stone checkbox (idx=1 skips header "保护为经济石材")!
    d.click_label('tab_stones', '##ModernUiStocksKitchen')
    d.frames(4)
    d.click_label('chk_econ_stone', '##ModernUiStocksKitchen', idx=1)
    d.frames(4)

    stocks_verify = json.loads(lua(client, f'''
local sw = df.item.find({ctx["sword_id"]})
local in_melt_vec = false
for _, m in ipairs(df.global.world.items.other.ANY_MELT_DESIGNATED) do
    if m.id == sw.id then in_melt_vec = true; break end
end
local plump_mt = -1
local plump_mi = -1
for _, raw in ipairs(df.global.world.raws.plants.all) do
    if raw.id == 'MUSHROOM_HELMET_PLUMP' then
        plump_mt = raw.material_defs.type.basic_mat
        plump_mi = raw.material_defs.idx.basic_mat
        break
    end
end
local plump_cook_excluded = false
local kit = df.global.plotinfo.kitchen
for k = 0, #kit.item_types - 1 do
    if kit.item_types[k] == df.item_type.PLANT and kit.mat_types[k] == plump_mt and kit.mat_indices[k] == plump_mi and kit.exc_types[k].Cook then
        plump_cook_excluded = true
        break
    end
end
local econ_now = df.global.plotinfo.economic_stone[{ctx["econ_idx"]}]
print(require('json').encode({{
    sword_melt = sw.flags.melt,
    in_melt_vec = in_melt_vec,
    plump_mt = plump_mt,
    plump_mi = plump_mi,
    plump_cook_excluded = plump_cook_excluded,
    econ_before = {ctx["econ_initial"]},
    econ_now = econ_now,
}}))
'''))
    require(stocks_verify['sword_melt'] and stocks_verify['in_melt_vec'] and
            stocks_verify['plump_mt'] >= 0 and stocks_verify['plump_cook_excluded'] and
            stocks_verify['econ_now'] != stocks_verify['econ_before'],
            f'Stocks/Kitchen/EconomicStone verification failed: {stocks_verify}')
    results['stocks_kitchen'] = stocks_verify

    # 8. Save via Modern ESC SaveAndReturnToTitle & Reload — verify full Phase 8 persistence!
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
        'Reloaded fortress from title after Phase 8 mutations',
        lambda: s if (s := status(client))['map_loaded'] and s['ui_takeover_active'] else None,
        120,
    )
    reload_verify = json.loads(lua(client, f'''
local sp1 = df.building.find({sp_ids["food_id"]})
local sp2 = df.building.find({sp_ids["stone_id"]})
local masons = df.building.find({ctx["masons_id"]})
local farm = df.building.find({ctx["farm_id"]})
local bed_z = df.building.find({zones_verify["bed_id"]})
local hosp_z = df.building.find({zones_verify["hosp_id"]})
local temp_z = df.building.find({zones_verify["temp_id"]})
local pen_z = df.building.find({zones_verify["pen_id"]})
local bar_z = df.building.find({zones_verify["bar_id"]})
local sq = df.squad.find({ctx["squad_id"]})
local b = #df.global.plotinfo.burrows.list > 0 and df.global.plotinfo.burrows.list[0] or nil
local u1 = df.unit.find({ctx["u1_id"]})
local bull = df.unit.find({ctx["animal_id"]})
local sw = df.item.find({ctx["sword_id"]})
local kit = df.global.plotinfo.kitchen
local plump_excl = false
for k = 0, #kit.item_types - 1 do
    if kit.item_types[k] == df.item_type.PLANT and kit.mat_types[k] == {stocks_verify["plump_mt"]} and kit.mat_indices[k] == {stocks_verify["plump_mi"]} and kit.exc_types[k].Cook then
        plump_excl = true
        break
    end
end
print(require('json').encode({{
    sp_links_ok = sp1 ~= nil and sp2 ~= nil and sp2.stockpile_flag.use_links_only and sp2.settings.stone.mats[0] == 0 and #sp2.links.give_to_workshop == 1 and #sp2.links.give_to_pile == 1,
    bed_owner_ok = bed_z ~= nil and bed_z.assigned_unit_id == {ctx["u1_id"]},
    hosp_ok = hosp_z ~= nil and hosp_z.location_id == {zones_verify["hosp_loc_id"]},
    temp_ok = temp_z ~= nil and temp_z.location_id == {zones_verify["temp_loc_id"]},
    pen_ok = pen_z ~= nil and #pen_z.assigned_units == 1,
    bar_ok = bar_z ~= nil and #bar_z.squad_room_info == 1 and sq ~= nil and #sq.rooms == 1,
    burrow_ok = b ~= nil and b.name == 'SafeVault' and b.flags.limit_workshops and not b.flags.suspended and #u1.burrows == 1,
    nick_ok = u1 ~= nil and u1.name.nickname == 'Ironbeard',
    geld_ok = bull ~= nil and bull.flags3.marked_for_gelding,
    masons_ok = masons ~= nil and #masons.jobs == 1 and masons.jobs[0].flags['repeat'] and masons.profile.flags.block_general_orders,
    farm_ok = farm ~= nil and farm.farm_flags.seasonal_fertilize,
    melt_ok = sw ~= nil and sw.flags.melt,
    kitchen_ok = plump_excl,
    econ_ok = df.global.plotinfo.economic_stone[{ctx["econ_idx"]}] == {stocks_verify["econ_now"]},
}}))
'''))
    require(all(reload_verify.values()), f'Post-reload Phase 8 persistence verification failed: {reload_verify}')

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
    defines = ''.join('#define PHASE8_' + k + ' ' + v + '\n' for k, v in zip(('FRONTEND_ADDRESS', 'IMPL_OFFSET', 'CONTEXT_OFFSET'), offsets))
    source = work / 'input.cpp'
    library = work / 'phase8_input.so'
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
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase8-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P8_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P8_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P8_WORK/game.exit"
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
        'WAYLAND_DISPLAY=phase8-private', 'QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH=' + str(work / 'asound.conf'),
        'SteamAppId=975370', 'DFHACK_DISABLE_CONSOLE=1', 'DFHACK_PORT=' + str(port), 'P8_WORK=' + str(work),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland',
        '--no-lockscreen', '--no-global-shortcuts', '--no-kactivities',
        '--width', '1920', '--height', '1080', '--socket', 'phase8-private',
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
            lua(client, f'phase8_input=assert(package.loadlib({json.dumps(str(library))},"phase8_e2e_input"));phase8_input("window_id");phase8_input("focus");phase8_input("capture_arm")')
            p2.embark(client, game, results)
            exercise_phase8(client, game, runtime, work, results)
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
        with tempfile.TemporaryDirectory(prefix='phase8-e2e-', dir='/tmp') as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase8-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        apps_after = p1.snapshot(p1.STEAM / 'steamapps')
        changed = sorted(k for k in apps_before.keys() | apps_after.keys() if apps_before.get(k) != apps_after.get(k))
        results['steam_changed_paths'] = changed
        results['steam_changed_count'] = len(changed)
        results['remaining_dwarfort_processes'] = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_compositor_processes'] = subprocess.run(['pgrep', '-af', 'kwin_wayland.*phase8-private'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_process_count'] = (
            len(results['remaining_dwarfort_processes']) +
            len(results['remaining_compositor_processes']) +
            len(results.get('remaining_scope_processes', []))
        )
        results['temporary_directory_removed'] = work is None or not work.exists()
        results['elapsed_seconds'] = round(time.monotonic() - started, 3)
        results['success'] = (
            failure is None and results['steam_changed_count'] == 0 and
            results['remaining_process_count'] == 0 and results['temporary_directory_removed']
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
    require(results['success'], 'Phase 8 E2E integrity check failed')


if __name__ == '__main__':
    main()
