#!/usr/bin/env python3
"""Phase 7 isolated sandbox E2E verification:
- Demand-gated Phase 7 snapshot: construction_generation == 0 & < 500 us median with M6 closed
- Bottom dock 挖掘 [B] / 建造 [V] / 机关 [M] + 25-tool designations (Mine w/ priority 2 & dig_auto,
  hidden rock non-spoiler mining, SmoothStone, EngraveStone, CarveFortification, CarveTrack connectivity,
  TrafficHigh, ItemForbid/Reclaim, ItemMelt/Unmelt, EraseDesignation cancelling posted jobs)
- Blueprint catalog Pinyin search + ##ModernUiBlueprintPreviewCanvas + ##ModernUiMaterialPicker Pinyin
  filtering (including binned stockpile BLOCKS!), FarmPlot zero-material placement, Bridge rotation,
  Wall drag-construction, Custom SOAP_MAKER workshop, TrackStop friction/dump & ConfigureTrackStop
- Mechanism Workbench: LinkMechanismTrigger (2 TRAPPARTS + LinkToTarget/LinkToTrigger + refs) & PullLever
- Minecart Hauling Routes: CreateHaulingRoute + AddHaulingStop + automatic free minecart assignment
- Modern ESC SaveAndReturnToTitle + Reload persistence of designations, blueprints, mechanism jobs & routes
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
RESULTS = ROOT / 'tests/phase7_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

UI_CAPTURE = p5.UI_CAPTURE.replace('PHASE5_', 'PHASE7_')
UI_CAPTURE = UI_CAPTURE.replace(
    '{U"设置","settings"},',
    '{U"挖掘[B]","dock_dig"},{U"建造[V]","dock_build"},{U"机关[M]","dock_mech"},'
    '{U"保存并返回标题","save_title"},'
    '{U"自动追踪矿脉","auto_vein"},{U"挖矿","tool_mine"},'
    '{U"采集修饰","cat_modify"},{U"打磨石面","tool_smooth"},{U"雕琢石面","tool_engrave"},'
    '{U"凿刻垛口","tool_fort"},{U"雕凿轨道","tool_track"},'
    '{U"通道权重","cat_traffic"},{U"高频通道","tool_traffic_hi"},'
    '{U"物品标记","cat_items"},{U"禁用物品","tool_forbid"},{U"解禁回收","tool_reclaim"},'
    '{U"标记熔炼","tool_melt"},{U"取消熔炼","tool_unmelt"},'
    '{U"擦除标记","cat_erase"},'
    '{U"就近自动选材","auto_mat"},{U"农田道路桥梁","bp_cat_farm"},{U"农田","bp_farm"},'
    '{U"吊桥","bp_bridge"},{U"砌筑墙体","bp_wall"},{U"地形墙地","bp_cat_terrain"},'
    '{U"生产车间","bp_cat_workshop"},{U"石匠坊","bp_masons"},{U"皂匠工坊","bp_soap"},'
    '{U"搜索蓝图","hint_bp_search"},{U"搜索材料","hint_mat_search"},'
    '{U"陷阱攻城","bp_cat_trap"},{U"拉杆","bp_lever"},{U"压力板","bp_plate"},{U"轨道站","bp_trackstop"},{U"投石机","bp_catapult"},'
    '{U"摩擦:50000","ts_fric_50000"},{U"不倾倒","ts_dump_none"},'
    '{U"轨道站摩擦:50000","cfg_fric_50000"},{U"轨道站摩擦:10","cfg_fric_10"},{U"轨道站摩擦:50","cfg_fric_50"},{U"应用轨道站配置","cfg_ts_apply"},'
    '{U"花岗岩","mat_granite"},'
    '{U"连线绑定","btn_link"},{U"拉动拉杆","btn_pull"},'
    '{U"矿车货运路线","sub_hauling"},{U"新建路线","btn_new_route"},{U"添加当前格站点","btn_add_stop"},'
    '{U"设置","settings"},'
)

INPUT_MODULE = p5.INPUT_MODULE.replace('phase5', 'phase7').replace('P5_WORK', 'P7_WORK').replace(p5.UI_CAPTURE, UI_CAPTURE)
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

PHASE7_CHAMBER_LUA = r'''
local json = require('json')
local w = df.global.world
df.global.pause_state = true

-- Find an interior Z level with allocated map blocks around (24..56, 24..48)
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
local smooth_wall_tt = df.tiletype.StoneWallSmoothLR
local rough_floor_tt = df.tiletype.StoneFloor1
local smooth_floor_tt = df.tiletype.StoneFloorSmooth
local soil_floor_tt = df.tiletype.SoilFloor1
local track_ns_tt = df.tiletype.StoneFloorTrackNS

-- Solid rock floor support at tz-1, clean chamber at tz: x=20..52, y=20..35
for y = 19, 36 do
    for x = 19, 53 do
        local b_below = assert(dfhack.maps.ensureTileBlock(x, y, tz - 1))
        b_below.tiletype[x % 16][y % 16] = rough_wall_tt
        local b = assert(dfhack.maps.ensureTileBlock(x, y, tz))
        local des = b.designation[x % 16][y % 16]
        local occ = b.occupancy[x % 16][y % 16]
        des.dig = df.tile_dig_designation.No
        des.smooth = 0
        des.flow_size = 0
        des.pile = false
        occ.building = df.tile_building_occ.None
        occ.dig_auto = false
        occ.carve_track_north = false; occ.carve_track_south = false
        occ.carve_track_east = false; occ.carve_track_west = false
        if x == 19 or x == 53 or y == 19 or y == 36 then
            b.tiletype[x % 16][y % 16] = rough_wall_tt
            des.hidden = false
        else
            b.tiletype[x % 16][y % 16] = rough_floor_tt
            des.hidden = false
        end
    end
end

-- Place citizen #1 inside chamber at (22, 22, tz) so walkability / reachability is connected!
local u1 = df.unit.find(phase2_ids[1])
u1.pos.x = 22; u1.pos.y = 22; u1.pos.z = tz

-- 1) Rough rock walls at (24..26, 21..22, tz), with (26, 21..22) marked hidden AND cavern floor under (26,22) to test non-spoiler hidden mining!
for y = 21, 22 do
    for x = 24, 26 do
        local b = dfhack.maps.getTileBlock(x, y, tz)
        b.tiletype[x % 16][y % 16] = (x == 26 and y == 22) and rough_floor_tt or rough_wall_tt
        b.designation[x % 16][y % 16].hidden = (x == 26)
    end
end

-- 2) Smooth/Engrave/Fortification/Track test tiles on row y=24:
-- (24,24): rough rock floor -> SmoothStone
-- (26,24): smooth rock floor -> EngraveStone
-- (28,24): smooth rock wall -> CarveFortification
-- (30..32,24): rough rock floor -> CarveTrack (3x1 horizontal line -> E, EW, W)
dfhack.maps.getTileBlock(26, 24, tz).tiletype[26 % 16][24 % 16] = smooth_floor_tt
dfhack.maps.getTileBlock(28, 24, tz).tiletype[28 % 16][24 % 16] = smooth_wall_tt

-- 3) Pre-carved NS track at (46, 22..24, tz) for HaulingStop test:
for y = 22, 24 do
    dfhack.maps.getTileBlock(46, y, tz).tiletype[46 % 16][y % 16] = track_ns_tt
end

-- 4) Soil floor patch at (35..37, 21..23, tz) for FarmPlot placement:
for y = 21, 23 do
    for x = 35, 37 do
        dfhack.maps.getTileBlock(x, y, tz).tiletype[x % 16][y % 16] = soil_floor_tt
    end
end

-- Helper to spawn ground item via createItem:
local granite = dfhack.matinfo.find('INORGANIC:GRANITE')
local iron = dfhack.matinfo.find('INORGANIC:IRON')
local oak = dfhack.matinfo.find('PLANT:OAK:WOOD') or dfhack.matinfo.find('PLANT:TOWER_CAP:WOOD')
assert(granite and iron, 'Missing GRANITE or IRON matinfo')

local function spawn(itype, sub, mat, pos)
    local items = dfhack.items.createItem(u1, itype, sub, mat.type, mat.index)
    local it = items[1]
    assert(it, 'Failed to spawn item')
    dfhack.items.moveToGround(it, pos)
    it.flags.forbid = false
    return it
end

-- Ground iron short sword at (33, 24, tz) for Forbid/Reclaim & Melt/Unmelt:
local sword_sub = 0
for i, def in ipairs(w.raws.itemdefs.weapons) do
    if def.id == 'ITEM_WEAPON_SWORD_SHORT' then sword_sub = i; break end
end
local sword = spawn(df.item_type.WEAPON, sword_sub, iron, {x=33, y=24, z=tz})

-- Put 4 granite BLOCKS inside a wooden BIN at (23, 26, tz) to prove binned stockpile items work!
local bin = spawn(df.item_type.BIN, -1, oak or granite, {x=23, y=26, z=tz})
local binned_block_ids = {}
for k = 1, 4 do
    local blk = spawn(df.item_type.BLOCKS, -1, granite, {x=23, y=26, z=tz})
    assert(dfhack.items.moveToContainer(blk, bin), 'Failed to move block into bin')
    table.insert(binned_block_ids, blk.id)
end

-- Spawn boulders, mechanisms, catapult parts & empty buckets (for SOAP_MAKER) on chamber floor:
for k = 1, 8 do
    spawn(df.item_type.BOULDER, -1, granite, {x=22 + (k % 4), y=27, z=tz})
    spawn(df.item_type.TRAPPARTS, -1, granite, {x=22 + (k % 4), y=28, z=tz})
end
for k = 1, 3 do
    spawn(df.item_type.CATAPULTPARTS, -1, oak or granite, {x=23 + k, y=29, z=tz})
end
spawn(df.item_type.BUCKET, -1, oak or granite, {x=22, y=29, z=tz})
spawn(df.item_type.BUCKET, -1, oak or granite, {x=23, y=29, z=tz})

-- Isolated split-bank alcove (x=27..32, y=28..33) sealed by rock wall at x=27,32 & y=28,33,
-- split by 1-wide OpenSpace trench at x=29 so West bank (x=28) and East bank (x=30..31) have distinct walkable_groups:
for y = 28, 33 do
    for x = 27, 32 do
        local b = dfhack.maps.getTileBlock(x, y, tz)
        if x == 27 or x == 32 or y == 28 or y == 33 then
            b.tiletype[x % 16][y % 16] = rough_wall_tt
        elseif x == 29 then
            b.tiletype[x % 16][y % 16] = df.tiletype.OpenSpace
        else
            b.tiletype[x % 16][y % 16] = rough_floor_tt
        end
    end
end
-- East boulder A at (30, 30) has dist 2 to trench (29, 31); West boulder B at (28, 29) has dist 3 to (29, 31):
local trench_east_boulder = spawn(df.item_type.BOULDER, -1, granite, {x=30, y=30, z=tz})
local trench_west_boulder = spawn(df.item_type.BOULDER, -1, granite, {x=28, y=29, z=tz})

local minecart_sub = -1
for i, def in ipairs(w.raws.itemdefs.tools) do
    for _, u in ipairs(def.tool_use) do
        if u == df.tool_uses.TRACK_CART then minecart_sub = i; break end
    end
    if minecart_sub >= 0 then break end
end
assert(minecart_sub >= 0, 'Missing TRACK_CART tool def')
local cart_item = spawn(df.item_type.TOOL, minecart_sub, iron, {x=45, y=23, z=tz})
-- Ensure vehicle record exists in world.vehicles.active if createItem didn't create one:
if cart_item.vehicle_id < 0 then
    local veh = df.vehicle:new()
    veh.id = w.vehicles.next_id
    w.vehicles.next_id = veh.id + 1
    veh.item_id = cart_item.id
    veh.route_id = -1
    cart_item.vehicle_id = veh.id
    cart_item.flags.in_L_list = true
    w.vehicles.all:insert('#', veh)
    w.vehicles.active:insert('#', veh)
end

-- Recompute walkability groups by unpausing 2 frames then pausing, and position camera at (18, 18, tz):
df.global.window_x = 18
df.global.window_y = 18
df.global.window_z = tz
df.global.gps.viewport_zoom_factor = 128
df.global.gps.main_thread_requesting_reshape = true
df.global.enabler.must_do_render_things_before_display = true
df.global.gps.force_full_display_count = 2

phase7_ctx = {
    z = tz,
    sword_id = sword.id,
    bin_id = bin.id,
    binned_block_ids = binned_block_ids,
    cart_item_id = cart_item.id,
    vehicle_id = cart_item.vehicle_id,
    trench_east_boulder_id = trench_east_boulder.id,
    trench_west_boulder_id = trench_west_boulder.id,
}
print(json.encode(phase7_ctx))
'''


class Driver:
    def __init__(self, client, game, runtime, work):
        self.client, self.game, self.runtime, self.work = client, game, runtime, work

    def send(self, kind, *args):
        return lua(self.client, 'local r=phase7_input(' + ','.join(json.dumps(x) for x in (kind, *args)) + ');if r~=nil then print(r) end')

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

    def click_label(self, key, window=None):
        ui = self.capture()
        factor = min(ui['window'][0] / ui['display'][0], ui['window'][1] / ui['display'][1])
        ox = (ui['window'][0] - ui['display'][0] * factor) / 2
        oy = (ui['window'][1] - ui['display'][1] * factor) / 2
        items = [
            v for v in ui['labels']
            if v['key'] == key and (
                window is None or v['window'] == window or ('/' + window + '_') in v['window']
            )
        ]
        for item in items:
            x1, y1, x2, y2 = item['rect']
            win = next(w for w in ui['windows'] if w['name'] == item['window'])
            if (y1 >= oy + win['clip'][1] * factor - 2 and y2 <= oy + win['clip'][3] * factor + 2 and
                    x1 >= ox + win['clip'][0] * factor - 2 and x2 <= ox + win['clip'][2] * factor + 2 and x2 > x1):
                self.click((x1 + x2) / 2, (y1 + y2) / 2)
                return item
        raise AssertionError(f'Label {key} not visible in {window}: {ui}')


def exercise_phase7(client, game, runtime, work, results):
    d = Driver(client, game, runtime, work)
    results['population'] = p2.populate(client)
    ctx = json.loads(lua(client, PHASE7_CHAMBER_LUA))
    results['chamber_fixture'] = ctx
    tz = ctx['z']
    # Set reindex_pathfinding=true and unpause briefly so DF recomputes walkability groups for the carved chamber!
    lua(client, 'df.global.world.reindex_pathfinding=true;df.global.pause_state=false')
    wait_for(
        game,
        'Chamber walkability group recomputed',
        lambda: True if lua(client, f'print(dfhack.maps.canWalkBetween({{x=23,y=26,z={tz}}},{{x=39,y=21,z={tz}}}))').strip() == 'true' else (d.frames(2) and None),
        15,
    )
    lua(client, f'df.global.pause_state=true;df.global.window_x=18;df.global.window_y=18;df.global.window_z={tz}')
    d.frames(12)

    st0 = wait_for(
        game,
        'Phase 7 takeover ready with 250 citizens and idle demand gate',
        lambda: s if (s := status(client))['assignable_adults'] == 250 and s['ui_takeover_active'] else None,
        30,
    )
    require(st0['construction_generation'] == 0, f'Idle fortress must NOT run Phase 7 collector: {st0}')

    # 1. Verify 250-citizen regular snapshot budget < 500 us with M6 closed!
    snap_samples = []
    last_seq = st0['snapshot_seq']
    for _ in range(16):
        nxt = wait_for(game, 'Next snapshot sample', lambda: s if (s := status(client))['snapshot_seq'] > last_seq else None, 15)
        last_seq = nxt['snapshot_seq']
        snap_samples.append(nxt['last_snapshot_us'])
        require(nxt['construction_generation'] == 0, 'Phase 7 collector ran while M6 closed')
        d.frames(1)
    results['snapshot_us_samples'] = snap_samples
    results['snapshot_us_median'] = statistics.median(snap_samples)
    require(results['snapshot_us_median'] < 500.0, f'Snapshot median exceeded 500 us: {snap_samples}')

    # 2. Designations via Bottom Dock "挖掘 [B]" + Drag-Box!
    d.click_label('dock_dig', '##ModernUiBottomDock')
    require('##ModernUiConstructionDock' in d.windows(), 'Clicking 挖掘 [B] did not open ##ModernUiConstructionDock')
    d.key('2')  # Set designation priority to 2 via takeover hotkey
    d.click_label('auto_vein', '##ModernUiConstructionDock')
    d.click_label('tool_mine', '##M6DesigPane')

    # Drag Mine across (24,21) -> (26,22) (includes hidden cavern-floor tile (26,22) to prove non-spoiler hidden mining!)
    ui_mid_drag = d.drag(*d.tile_px(24, 21), *d.tile_px(26, 22))
    require(any(w['name'] == '##ModernUiBlueprintPreviewCanvas' for w in ui_mid_drag['windows']),
            '##ModernUiBlueprintPreviewCanvas not rendered during Mine drag')
    mine_Verify = json.loads(lua(client, f'''
local ok_all = true
local prios = {{}}
for y = 21, 22 do
    for x = 24, 26 do
        local b = dfhack.maps.getTileBlock(x, y, {tz})
        local des = b.designation[x % 16][y % 16]
        local occ = b.occupancy[x % 16][y % 16]
        if des.dig ~= df.tile_dig_designation.Default or not occ.dig_auto then ok_all = false end
        local pval = -1
        for _, ev in ipairs(b.block_events) do
            if df.block_square_event_designation_priorityst:is_instance(ev) then
                pval = ev.priority[x % 16][y % 16]
            end
        end
        table.insert(prios, pval)
    end
end
print(require('json').encode({{ok=ok_all, prios=prios}}))
'''))
    require(mine_Verify['ok'] and all(p == 2000 for p in mine_Verify['prios']),
            f'Mine box designation failed: {mine_Verify}')

    # SmoothStone (24,24), EngraveStone (26,24), CarveFortification (28,24), CarveTrack (30..32,24):
    d.click_label('cat_modify', '##ModernUiConstructionDock')
    d.click_label('tool_smooth', '##M6DesigPane')
    d.click(*d.tile_px(24, 24))
    d.click_label('tool_engrave', '##M6DesigPane')
    d.click(*d.tile_px(26, 24))
    d.click_label('tool_fort', '##M6DesigPane')
    d.click(*d.tile_px(28, 24))
    d.click_label('tool_track', '##M6DesigPane')
    d.drag(*d.tile_px(30, 24), *d.tile_px(32, 24))
    # Cross vertical track through (31, 24) to verify additive NSEW intersection (mask == 15):
    d.drag(*d.tile_px(31, 23), *d.tile_px(31, 25))

    # TrafficHigh on (24,25):
    d.click_label('cat_traffic', '##ModernUiConstructionDock')
    d.click_label('tool_traffic_hi', '##M6DesigPane')
    d.click(*d.tile_px(24, 25))

    # ItemForbid -> ItemReclaim & ItemMelt -> ItemUnmelt on iron sword at (33,24):
    d.click_label('cat_items', '##ModernUiConstructionDock')
    d.click_label('tool_forbid', '##M6DesigPane')
    d.click(*d.tile_px(33, 24))
    require(lua(client, f'print(df.item.find({ctx["sword_id"]}).flags.forbid)') == 'true', 'ItemForbid failed')
    d.click_label('tool_reclaim', '##M6DesigPane')
    d.click(*d.tile_px(33, 24))
    require(lua(client, f'print(df.item.find({ctx["sword_id"]}).flags.forbid)') == 'false', 'ItemReclaim failed')
    d.click_label('tool_melt', '##M6DesigPane')
    d.click(*d.tile_px(33, 24))
    melt_on = json.loads(lua(client, f'''
local it = df.item.find({ctx["sword_id"]})
local in_vec = false
for _, m in ipairs(df.global.world.items.other.ANY_MELT_DESIGNATED) do
    if m.id == it.id then in_vec = true; break end
end
print(require('json').encode({{melt=it.flags.melt, in_vec=in_vec}}))
'''))
    require(melt_on['melt'] and melt_on['in_vec'], f'ItemMelt failed: {melt_on}')
    d.click_label('tool_unmelt', '##M6DesigPane')
    d.click(*d.tile_px(33, 24))
    require(lua(client, f'print(df.item.find({ctx["sword_id"]}).flags.melt)') == 'false', 'ItemUnmelt failed')

    desig_state = json.loads(lua(client, f'''
local function td(x,y) return dfhack.maps.getTileBlock(x,y,{tz}).designation[x%16][y%16] end
local function to(x,y) return dfhack.maps.getTileBlock(x,y,{tz}).occupancy[x%16][y%16] end
local function tmask(x,y)
    local o = to(x,y)
    return (o.carve_track_north and 1 or 0) + (o.carve_track_south and 2 or 0) +
           (o.carve_track_east and 4 or 0) + (o.carve_track_west and 8 or 0)
end
print(require('json').encode({{
    smooth = td(24,24).smooth,
    engrave = td(26,24).smooth,
    fort = td(28,24).smooth,
    track = {{tmask(30,24), tmask(31,24), tmask(32,24)}},
    traffic = td(24,25).traffic,
}}))
'''))
    require(desig_state['smooth'] == 1 and desig_state['engrave'] == 2 and desig_state['fort'] == 1 and
            desig_state['track'] == [4, 15, 8] and desig_state['traffic'] == 2,
            f'Designation state mismatch: {desig_state}')

    # Let DF process_dig run 2 unpaused ticks so SmoothFloor/DetailFloor/CarveTrack become active df::job entries,
    # then test EraseDesignation on (24,24) & (30..32,24) cancelling those posted df::job entries!
    lua(client, 'df.global.pause_state=false')
    d.frames(4)
    lua(client, 'df.global.pause_state=true')
    d.frames(4)
    d.click_label('cat_erase', '##ModernUiConstructionDock')
    d.click_label('cat_erase', '##M6DesigPane')
    d.drag(*d.tile_px(24, 24), *d.tile_px(24, 24))
    erased_jobs_left = int(lua(client, f'''
local cnt = 0
local link = df.global.world.jobs.list.next
while link do
    local j = link.item
    if j and j.pos.x == 24 and j.pos.y == 24 and j.pos.z == {tz} then cnt = cnt + 1 end
    link = link.next
end
print(cnt)
'''))
    require(erased_jobs_left == 0, f'EraseDesignation did not cancel posted SmoothFloor job at (24,24): {erased_jobs_left}')
    results['designations'] = {
        'mine_priority_2_and_vein': mine_Verify,
        'modify_and_track_masks': desig_state,
        'item_forbid_and_melt_verified': True,
        'erase_cancelled_posted_jobs': True,
        'passed': True,
    }

    # 3. Blueprints & Material Picker ("建造 [V]")!
    d.click_label('dock_build', '##ModernUiBottomDock')
    st_bp = wait_for(game, 'Phase 7 construction collector active',
                     lambda: s if (s := status(client))['construction_generation'] > 0 else (d.frames(2) and None), 15)
    require(st_bp['free_mechanisms'] >= 6, f'Expected free mechanisms in snapshot: {st_bp}')

    # 3a. Place zero-material FarmPlot (2x2 drag on soil patch 35..36, 21..22):
    d.click_label('bp_cat_farm', '##ModernUiConstructionDock')
    d.click_label('bp_farm', '##M6BlueprintPane')
    d.drag(*d.tile_px(35, 21), *d.tile_px(36, 22))
    require('##ModernUiMaterialPicker' not in d.windows(), 'FarmPlot must not open Material Picker')
    farm_id = int(lua(client, f'''
local b = dfhack.buildings.findAtTile(35, 21, {tz})
print((b and b:getType() == df.building_type.FarmPlot and (b.x2 - b.x1 + 1) == 2 and (b.y2 - b.y1 + 1) == 2) and b.id or -1)
'''))
    require(farm_id >= 0, '2x2 FarmPlot was not created at (35..36, 21..22)')

    # 3b. Manual Material Picker with Pinyin search ("sjf" -> 石匠坊, then "zk" -> binned granite BLOCKS!):
    d.click_label('auto_mat', '##ModernUiConstructionDock')  # disable auto_closest_material_
    # Click blueprint search box via its hint label and search "sjf"
    d.click_label('hint_bp_search', '##ModernUiConstructionDock')
    d.text('sjf')
    d.click_label('bp_masons', '##M6BlueprintPane')
    # Hover over (39, 21) so footprint preview computes, verify ##ModernUiBlueprintPreviewCanvas, then click!
    d.move(*d.tile_px(39, 21))
    d.frames(4)
    require('##ModernUiBlueprintPreviewCanvas' in d.windows(), 'Blueprint footprint preview canvas missing')
    d.click(*d.tile_px(39, 21))
    d.frames(6)
    require('##ModernUiMaterialPicker' in d.windows(), 'Clicking map with manual material mode did not open ##ModernUiMaterialPicker')

    # Focus material search input inside ##ModernUiMaterialPicker and type "zk" (砖块 -> binned granite BLOCKS!):
    d.click_label('hint_mat_search', '##ModernUiMaterialPicker')
    d.text('zk')
    d.click_label('mat_granite', '##M6MaterialList')
    d.frames(4)
    require('##ModernUiMaterialPicker' not in d.windows(), 'Material picker did not close after selecting material')
    masons_verify = json.loads(lua(client, f'''
local b = dfhack.buildings.findAtTile(39, 21, {tz})
local used_binned = false
if b and #b.jobs > 0 then
    for _, jir in ipairs(b.jobs[0].items) do
        for _, bid in ipairs(phase7_ctx.binned_block_ids) do
            if jir.item.id == bid and jir.item.flags.in_job then used_binned = true end
        end
    end
end
print(require('json').encode({{
    id = b and b.id or -1,
    btype = b and tostring(b:getType()) or 'nil',
    used_binned_block = used_binned,
}}))
'''))
    require(masons_verify['id'] >= 0 and masons_verify['used_binned_block'],
            f'Mason workshop did not bind binned stockpile granite block: {masons_verify}')

    # Re-enable auto_closest_material_, clear search by clicking 生产车间, then Pinyin search "zjgf" -> 皂匠工坊 (DFCN SOAP_MAKER):
    d.click_label('auto_mat', '##ModernUiConstructionDock')
    d.click_label('bp_cat_workshop', '##ModernUiConstructionDock')
    d.click_label('hint_bp_search', '##ModernUiConstructionDock')
    d.text('zjgf')
    d.click_label('bp_soap', '##M6BlueprintPane')
    d.click(*d.tile_px(39, 26))
    soap_id = int(lua(client, f'''
local b = dfhack.buildings.findAtTile(39, 26, {tz})
print((b and b:getType() == df.building_type.Workshop and b:getCustomType() >= 0) and b.id or -1)
'''))
    require(soap_id >= 0, 'Custom SOAP_MAKER workshop was not placed at (39, 26)')

    # Place Bridge (3x1, rotated with R) at (35..37, 26), Wall drag (2x1) at (35..36, 28), Lever at (35, 30), TrackStop at (46, 24):
    d.click_label('bp_cat_farm', '##ModernUiConstructionDock')
    d.click_label('bp_bridge', '##M6BlueprintPane')
    d.key('R')  # Rotate bridge direction from 0 (Left) -> 1 (Right)
    d.click(*d.tile_px(35, 26))
    d.click_label('bp_cat_terrain', '##ModernUiConstructionDock')
    d.click_label('bp_wall', '##M6BlueprintPane')
    d.drag(*d.tile_px(35, 28), *d.tile_px(36, 28))
    # Cross-trench 2x1 Wall from trench (29, 31) to East bank (30, 31) — must reassign West boulder to (29,31) & East boulder to (30,31)!
    d.drag(*d.tile_px(29, 31), *d.tile_px(30, 31))
    d.click_label('bp_cat_trap', '##ModernUiConstructionDock')
    d.click_label('bp_catapult', '##M6BlueprintPane')
    d.key('R')  # Rotate Catapult North(0) -> East(1 -> orientation East=2 & resting_orientation East=2)
    d.click(*d.tile_px(41, 30))
    d.click_label('bp_lever', '##M6BlueprintPane')
    d.click(*d.tile_px(35, 30))
    d.click_label('bp_plate', '##M6BlueprintPane')
    d.click(*d.tile_px(37, 30))
    d.click_label('bp_trackstop', '##M6BlueprintPane')
    d.click_label('ts_fric_50000', '##ModernUiConstructionDock')  # cycle 50000 -> 10!
    d.click_label('ts_dump_none', '##ModernUiConstructionDock')   # cycle None -> North!
    d.click(*d.tile_px(46, 24))

    placed_summary = json.loads(lua(client, f'''
local br = dfhack.buildings.findAtTile(35, 26, {tz})
local w1 = dfhack.buildings.findAtTile(35, 28, {tz})
local w2 = dfhack.buildings.findAtTile(36, 28, {tz})
local tw1 = dfhack.buildings.findAtTile(29, 31, {tz})
local tw2 = dfhack.buildings.findAtTile(30, 31, {tz})
local cat = dfhack.buildings.findAtTile(41, 30, {tz})
local lv = dfhack.buildings.findAtTile(35, 30, {tz})
local pp = dfhack.buildings.findAtTile(37, 30, {tz})
local ts = dfhack.buildings.findAtTile(46, 24, {tz})
-- Complete Bridge & Lever construction stages so Mechanism Workbench can link & pull them immediately!
if br then
    for i = #br.jobs - 1, 0, -1 do dfhack.job.removeJob(br.jobs[i]) end
    br.construction_stage = br:getMaxBuildStage()
end
if lv then
    for i = #lv.jobs - 1, 0, -1 do dfhack.job.removeJob(lv.jobs[i]) end
    lv.construction_stage = lv:getMaxBuildStage()
end
print(require('json').encode({{
    bridge_id = br and br.id or -1,
    bridge_dir = br and br.direction or -99,
    wall1_id = w1 and w1.id or -1,
    wall2_id = w2 and w2.id or -1,
    wall1_item_id = (w1 and #w1.jobs > 0 and #w1.jobs[0].items > 0) and w1.jobs[0].items[0].item.id or -1,
    wall2_item_id = (w2 and #w2.jobs > 0 and #w2.jobs[0].items > 0) and w2.jobs[0].items[0].item.id or -1,
    trench_wall_item_id = (tw1 and #tw1.jobs > 0 and #tw1.jobs[0].items > 0) and tw1.jobs[0].items[0].item.id or -1,
    east_wall_item_id = (tw2 and #tw2.jobs > 0 and #tw2.jobs[0].items > 0) and tw2.jobs[0].items[0].item.id or -1,
    catapult_facing = cat and cat.facing or -1,
    catapult_resting = cat and cat.resting_orientation or -1,
    lever_id = lv and lv.id or -1,
    plate_id = pp and pp.id or -1,
    plate_units = pp and pp.plate_info.flags.units or false,
    plate_resets = pp and pp.plate_info.flags.resets or false,
    trackstop_id = ts and ts.id or -1,
    ts_friction = ts and ts.track_stop_info.friction or -1,
    ts_use_dump = ts and ts.track_stop_info.track_flags.use_dump or false,
    ts_dump_y = ts and ts.track_stop_info.dump_y_shift or 0,
}}))
'''))
    require(placed_summary['bridge_id'] >= 0 and placed_summary['bridge_dir'] == 1 and
            placed_summary['wall1_id'] >= 0 and placed_summary['wall2_id'] >= 0 and
            placed_summary['wall1_item_id'] >= 0 and placed_summary['wall2_item_id'] >= 0 and
            placed_summary['wall1_item_id'] != placed_summary['wall2_item_id'] and
            placed_summary['trench_wall_item_id'] == ctx['trench_west_boulder_id'] and
            placed_summary['east_wall_item_id'] == ctx['trench_east_boulder_id'] and
            placed_summary['catapult_facing'] == 2 and placed_summary['catapult_resting'] == 2 and
            placed_summary['lever_id'] >= 0 and placed_summary['plate_id'] >= 0 and
            placed_summary['plate_units'] and placed_summary['plate_resets'] and
            placed_summary['trackstop_id'] >= 0 and
            placed_summary['ts_friction'] == 10 and placed_summary['ts_use_dump'] and placed_summary['ts_dump_y'] == -1,
            f'Placed blueprints summary mismatch: {placed_summary}')

    # 4. Mechanism Workbench & ConfigureTrackStop & Minecart Hauling Routes ("机关 [M]")!
    # First select the TrackStop on map (clear active tool with Esc x1, close drawer Esc x1, click (46,24)):
    d.key('Escape')
    d.key('Escape')
    d.click(*d.tile_px(46, 24))
    d.frames(4)
    d.click_label('dock_mech', '##ModernUiBottomDock')
    wait_for(game, 'Lever trigger collected in Mechanisms tab',
             lambda: s if (s := status(client))['lever_triggers'] >= 1 else (d.frames(2) and None), 15)
    # ConfigureTrackStop via top bar of Mechanisms tab (synced at 10 + North -> click 10 -> 50, apply -> preserves North!):
    d.click_label('cfg_fric_10', '##ModernUiConstructionDock')
    d.click_label('cfg_ts_apply', '##ModernUiConstructionDock')
    d.frames(4)
    ts_after_cfg = json.loads(lua(client, f'''
local ts = df.building.find({placed_summary["trackstop_id"]})
print(require('json').encode({{
    friction = ts.track_stop_info.friction,
    use_dump = ts.track_stop_info.track_flags.use_dump,
    dump_y = ts.track_stop_info.dump_y_shift,
}}))
'''))
    require(ts_after_cfg['friction'] == 50 and ts_after_cfg['use_dump'] and ts_after_cfg['dump_y'] == -1,
            f'ConfigureTrackStop failed or wiped dump direction: {ts_after_cfg}')

    # Close M6, externally change same TrackStop dump to East, reopen M6 and step 50 -> 500 (must preserve East!):
    d.key('Escape')
    lua(client, f'''
local ts = df.building.find({placed_summary["trackstop_id"]})
ts.track_stop_info.dump_x_shift = 1
ts.track_stop_info.dump_y_shift = 0
''')
    d.frames(4)
    d.click_label('dock_mech', '##ModernUiBottomDock')
    d.frames(4)
    d.click_label('cfg_fric_50', '##ModernUiConstructionDock')
    d.click_label('cfg_ts_apply', '##ModernUiConstructionDock')
    d.frames(4)
    ts_reopen_cfg = json.loads(lua(client, f'''
local ts = df.building.find({placed_summary["trackstop_id"]})
print(require('json').encode({{
    friction = ts.track_stop_info.friction,
    use_dump = ts.track_stop_info.track_flags.use_dump,
    dump_x = ts.track_stop_info.dump_x_shift,
    dump_y = ts.track_stop_info.dump_y_shift,
}}))
'''))
    require(ts_reopen_cfg['friction'] == 500 and ts_reopen_cfg['use_dump'] and
            ts_reopen_cfg['dump_x'] == 1 and ts_reopen_cfg['dump_y'] == 0,
            f'Reopened ConfigureTrackStop overwrote external East dump direction: {ts_reopen_cfg}')

    # Select Lever in ##M6MechLeft (click its header button), then click "连线绑定" on Bridge in ##M6MechRight, then "拉动拉杆":
    mech_ui = d.capture()
    mech_left = next(w for w in mech_ui['windows'] if '##M6MechLeft' in w['name'])
    d.click(mech_left['rect'][0] + 90, mech_left['rect'][1] + 44)
    d.frames(4)
    d.click_label('btn_link', '##M6MechRight')
    d.frames(4)
    d.click_label('btn_pull', '##M6MechLeft')
    d.frames(4)

    mech_verify = json.loads(lua(client, f'''
local lv = df.building.find({placed_summary["lever_id"]})
local has_link_job = false
local has_pull_job = false
local mech_items = 0
local role_target_ok = false
local role_trigger_ok = false
local distinct_trapparts = false
local holder_id = -1
local triggertarget_id = -1
for _, j in ipairs(lv.jobs) do
    if j.job_type == df.job_type.LinkBuildingToTrigger then
        has_link_job = true
        mech_items = #j.items
        if #j.items == 2 then
            local i0, i1 = j.items[0], j.items[1]
            role_target_ok = (i0.role == df.job_role_type.LinkToTarget)
            role_trigger_ok = (i1.role == df.job_role_type.LinkToTrigger)
            distinct_trapparts = (i0.item.id ~= i1.item.id and
                                  i0.item:getType() == df.item_type.TRAPPARTS and
                                  i1.item:getType() == df.item_type.TRAPPARTS)
        end
        for _, ref in ipairs(j.general_refs) do
            if ref:getType() == df.general_ref_type.BUILDING_HOLDER then holder_id = ref:getBuilding().id end
            if ref:getType() == df.general_ref_type.BUILDING_TRIGGERTARGET then triggertarget_id = ref:getBuilding().id end
        end
    elseif j.job_type == df.job_type.PullLever then
        has_pull_job = true
    end
end
print(require('json').encode({{
    has_link_job = has_link_job,
    mech_items = mech_items,
    role_target_ok = role_target_ok,
    role_trigger_ok = role_trigger_ok,
    distinct_trapparts = distinct_trapparts,
    holder_id = holder_id,
    triggertarget_id = triggertarget_id,
    has_pull_job = has_pull_job,
}}))
'''))
    require(mech_verify['has_link_job'] and mech_verify['mech_items'] == 2 and
            mech_verify['role_target_ok'] and mech_verify['role_trigger_ok'] and
            mech_verify['distinct_trapparts'] and
            mech_verify['holder_id'] == placed_summary['lever_id'] and
            mech_verify['triggertarget_id'] == placed_summary['bridge_id'] and
            mech_verify['has_pull_job'],
            f'Mechanism link / pull verification failed: {mech_verify}')

    # Switch to Minecart Hauling sub-tab, select track tile (46, 22, tz), create route & add stop!
    lua(client, f'df.global.cursor.x=-30000')
    d.key('Escape')  # close M6 drawer so we can click track tile (46, 22) cleanly
    d.click(*d.tile_px(46, 22))
    d.frames(4)
    require(status(client)['selected_map_coord'] == [46, 22, tz], 'Failed to select track tile (46,22)')
    d.click_label('dock_mech', '##ModernUiBottomDock')
    d.click_label('sub_hauling', '##ModernUiConstructionDock')
    d.frames(4)
    d.click_label('btn_new_route', '##ModernUiConstructionDock')
    wait_for(game, 'Hauling route created', lambda: s if (s := status(client))['hauling_routes'] >= 1 else (d.frames(2) and None), 15)
    d.click_label('btn_add_stop', '##M6HaulingList')
    d.frames(6)

    hauling_verify = json.loads(lua(client, '''
local routes = df.global.plotinfo.hauling.routes
local r = #routes > 0 and routes[#routes - 1] or nil
print(require('json').encode({
    route_count = #routes,
    route_id = r and r.id or -1,
    route_name = r and r.name or '',
    stops = r and #r.stops or 0,
    stop_name = (r and #r.stops > 0) and r.stops[0].name or '',
    stop_pos = (r and #r.stops > 0) and {r.stops[0].pos.x, r.stops[0].pos.y, r.stops[0].pos.z} or nil,
    vehicles = r and #r.vehicle_ids or 0,
}))
'''))
    require(hauling_verify['route_count'] >= 1 and hauling_verify['stops'] == 1 and
            hauling_verify['stop_pos'] == [46, 22, tz] and hauling_verify['vehicles'] == 1 and
            '?' not in hauling_verify['route_name'] and '?' not in hauling_verify['stop_name'],
            f'Minecart hauling route / stop / vehicle verification failed: {hauling_verify}')

    results['blueprints_and_mechanisms'] = {
        'farm_id': farm_id,
        'masons_binned_material': masons_verify,
        'custom_soap_workshop_id': soap_id,
        'placed_blueprints': placed_summary,
        'mechanisms': mech_verify,
        'hauling': hauling_verify,
        'passed': True,
    }

    # 5. Save via Modern ESC SaveAndReturnToTitle & Reload from Title Screen — verify full Phase 7 persistence!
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

    # Detach capture probe cleanly after reload check: first click Continue Playing on title screen!
    d.click(630, 406)
    d.frames(8)
    for _ in range(3):
        if 'viewscreen_titlest' in p2.native_state(client)['screen']:
            d.click(630, 430)
            d.frames(8)

    reloaded = wait_for(
        game,
        'Reloaded fortress from title after Phase 7 mutations',
        lambda: s if (s := status(client))['map_loaded'] and s['ui_takeover_active'] and s['assignable_adults'] == 250 else None,
        120,
    )
    reload_verify = json.loads(lua(client, f'''
local b_mine = dfhack.maps.getTileBlock(24, 21, {tz})
local b_mine_inner = dfhack.maps.getTileBlock(26, 21, {tz})
local posted_dig_job = false
local link = df.global.world.jobs.list.next
while link do
    local j = link.item
    if j and j.job_type == df.job_type.Dig and j.pos.x == 24 and j.pos.y == 21 and j.pos.z == {tz} then
        posted_dig_job = true
        break
    end
    link = link.next
end
local mine_dig = posted_dig_job or b_mine.designation[24 % 16][21 % 16].dig == df.tile_dig_designation.Default
local inner_mine_dig = b_mine_inner.designation[26 % 16][21 % 16].dig == df.tile_dig_designation.Default
local mine_auto = b_mine.occupancy[24 % 16][21 % 16].dig_auto and b_mine_inner.occupancy[26 % 16][21 % 16].dig_auto
local mine_prio = -1
for _, ev in ipairs(b_mine.block_events) do
    if df.block_square_event_designation_priorityst:is_instance(ev) then
        mine_prio = ev.priority[24 % 16][21 % 16]
    end
end
local farm = df.building.find({farm_id})
local masons = df.building.find({masons_verify["id"]})
local soap = df.building.find({soap_id})
local br = df.building.find({placed_summary["bridge_id"]})
local lv = df.building.find({placed_summary["lever_id"]})
local ts = df.building.find({placed_summary["trackstop_id"]})
local routes = df.global.plotinfo.hauling.routes
local r_ok = #routes >= 1 and #routes[#routes - 1].stops == 1 and #routes[#routes - 1].vehicle_ids == 1
print(require('json').encode({{
    mine_dig = mine_dig,
    posted_dig_job = posted_dig_job,
    inner_mine_dig = inner_mine_dig,
    mine_auto = mine_auto,
    mine_prio = mine_prio,
    farm_ok = farm ~= nil,
    masons_ok = masons ~= nil,
    soap_ok = soap ~= nil,
    bridge_ok = br ~= nil and br.direction == 1,
    lever_jobs = lv and #lv.jobs or 0,
    trackstop_ok = ts ~= nil and ts.track_stop_info.friction == 500 and ts.track_stop_info.dump_x_shift == 1,
    hauling_ok = r_ok,
}}))
'''))
    require(reload_verify['mine_dig'] and reload_verify['inner_mine_dig'] and reload_verify['mine_auto'] and reload_verify['mine_prio'] == 2000 and
            reload_verify['farm_ok'] and reload_verify['masons_ok'] and reload_verify['soap_ok'] and
            reload_verify['bridge_ok'] and reload_verify['lever_jobs'] >= 2 and
            reload_verify['trackstop_ok'] and reload_verify['hauling_ok'],
            f'Post-reload Phase 7 persistence verification failed: {reload_verify}')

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
    defines = ''.join('#define PHASE7_' + k + ' ' + v + '\n' for k, v in zip(('FRONTEND_ADDRESS', 'IMPL_OFFSET', 'CONTEXT_OFFSET'), offsets))
    source = work / 'input.cpp'
    library = work / 'phase7_input.so'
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
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase7-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P7_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P7_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P7_WORK/game.exit"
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
        'WAYLAND_DISPLAY=phase7-private', 'QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH=' + str(work / 'asound.conf'),
        'SteamAppId=975370', 'DFHACK_DISABLE_CONSOLE=1', 'DFHACK_PORT=' + str(port), 'P7_WORK=' + str(work),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland',
        '--no-lockscreen', '--no-global-shortcuts', '--no-kactivities',
        '--width', '1920', '--height', '1080', '--socket', 'phase7-private',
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
            lua(client, f'phase7_input=assert(package.loadlib({json.dumps(str(library))},"phase7_e2e_input"));phase7_input("window_id");phase7_input("focus");phase7_input("capture_arm")')
            p2.embark(client, game, results)
            exercise_phase7(client, game, runtime, work, results)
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
        with tempfile.TemporaryDirectory(prefix='phase7-e2e-', dir='/tmp') as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase7-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        apps_after = p1.snapshot(p1.STEAM / 'steamapps')
        changed = sorted(k for k in apps_before.keys() | apps_after.keys() if apps_before.get(k) != apps_after.get(k))
        results['steam_changed_paths'] = changed
        results['steam_changed_count'] = len(changed)
        results['remaining_dwarfort_processes'] = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_compositor_processes'] = subprocess.run(['pgrep', '-af', 'kwin_wayland.*phase7-private'], capture_output=True, text=True).stdout.splitlines()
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
    require(results['success'], 'Phase 7 E2E integrity check failed')


if __name__ == '__main__':
    main()
