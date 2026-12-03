#!/usr/bin/env python3
"""Phase 6 isolated sandbox E2E verification:
- Offscreen pure world canvas & 100% vanilla UI tile suppression (update_*tile == 0)
- Zero ghosting when opening/closing panels while paused
- legacy-passthrough on|off round-trip (framebuffer + vtable call proof)
- Full-screen mouse/keyboard/wheel/camera/zoom/Z-step takeover & zero invisible vanilla button leaks
- Retirement of 62*scale deadzone in favor of 42*scale Modern Bottom Dock (and 0px in F10 bare canvas)
- Modern ESC System Menu: SaveAndContinue + SaveAndReturnToTitle + Reload 250 citizens (< 500 us snapshot)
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
import struct
import subprocess
import tempfile
import time

import run_phase1_e2e as p1
import run_phase2_e2e as p2
import run_phase3_e2e as p3
import run_phase4_e2e as p4
import run_phase5_e2e as p5
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase6_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

DOWNSTREAM_TILE_PROBE = r'''
#include "Core.h"
#include "PluginManager.h"
#include "df/global_objects.h"
#include "df/graphic_viewportst.h"
#include "df/plotinfost.h"
#include "df/viewscreen_export_regionst.h"
#include "df/viewscreen_game_cleanerst.h"
#include "df/viewscreen_savegamest.h"
#include "modules/Gui.h"
static std::atomic<uint64_t> ds_update_all{0}, ds_update_tile{0}, ds_update_anchor{0}, ds_update_top{0}, ds_update_top_anchor{0}, ds_update_map_port{0}, ds_update_full_map_port{0}, ds_nonzero_viewport_iface{0};
static std::atomic<int32_t> inject_viewport_iface_tex{0};
static std::atomic<bool> tile_probe_armed{false}, arm_post_save_launcher{false};
static bool post_save_saw_autosave = false;
static std::vector<std::string> probe_globals_storage;
extern "C" {
DFhackDataExport const char* plugin_name = "aaa-phase6-probe";
DFhackDataExport const char* plugin_version = "53.17-r1";
DFhackDataExport const char* plugin_git_description = "53.17-r1-0-g3bc63a22";
DFhackDataExport int plugin_abi_version = 2;
DFhackDataExport DFHack::Plugin* plugin_self = nullptr;
DFhackDataExport std::vector<std::string>* plugin_globals = &probe_globals_storage;
DFhackDataExport bool plugin_dev = false;
DFhackDataExport bool plugin_is_enabled = true;
DFhackCExport DFHack::command_result plugin_init(DFHack::color_ostream&, std::vector<DFHack::PluginCommand>&) {
    plugin_is_enabled = true;
    return DFHack::CR_OK;
}
DFhackCExport DFHack::command_result plugin_enable(DFHack::color_ostream&, bool en) {
    plugin_is_enabled = en;
    return DFHack::CR_OK;
}
DFhackCExport DFHack::command_result plugin_onupdate(DFHack::color_ostream& out) {
    if (!arm_post_save_launcher.load(std::memory_order_acquire)) {
        post_save_saw_autosave = false;
        return DFHack::CR_OK;
    }
    const bool saving_now = df::global::plotinfo && (
        df::global::plotinfo->main.autosave_request ||
        DFHack::Gui::getViewscreenByType<df::viewscreen_savegamest>(0) != nullptr ||
        DFHack::Gui::getViewscreenByType<df::viewscreen_export_regionst>(0) != nullptr ||
        DFHack::Gui::getViewscreenByType<df::viewscreen_game_cleanerst>(0) != nullptr);
    if (saving_now) {
        post_save_saw_autosave = true;
    } else if (post_save_saw_autosave) {
        post_save_saw_autosave = false;
        arm_post_save_launcher.store(false, std::memory_order_release);
        std::vector<std::string> empty_args;
        DFHack::Core::getInstance().runCommand(out, "gui/launcher", empty_args);
    }
    return DFHack::CR_OK;
}
DFhackCExport DFHack::command_result plugin_shutdown(DFHack::color_ostream&) {
    arm_post_save_launcher.store(false, std::memory_order_release);
    plugin_is_enabled = false;
    return DFHack::CR_OK;
}
}
struct UpstreamIfaceProbe : df::renderer_2d {
    using interpose_base = df::renderer_2d;
    DEFINE_VMETHOD_INTERPOSE(void, update_viewport_tile, (df::graphic_viewportst* vp, int32_t x, int32_t y)) {
        const int32_t tex = inject_viewport_iface_tex.load(std::memory_order_relaxed);
        if (tex > 0 && vp && vp->screentexpos_interface && x >= 2 && x <= 6 && y >= 2 && y <= 6 && x < vp->dim_x && y < vp->dim_y) {
            const size_t idx = static_cast<size_t>(x) * static_cast<size_t>(vp->dim_y) + static_cast<size_t>(y);
            const int32_t prev = vp->screentexpos_interface[idx];
            vp->screentexpos_interface[idx] = tex;
            INTERPOSE_NEXT(update_viewport_tile)(vp, x, y);
            vp->screentexpos_interface[idx] = prev;
            return;
        }
        INTERPOSE_NEXT(update_viewport_tile)(vp, x, y);
    }
};
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(UpstreamIfaceProbe, update_viewport_tile, 100);
struct DownstreamTileProbe : df::renderer_2d {
    using interpose_base = df::renderer_2d;
    DEFINE_VMETHOD_INTERPOSE(void, update_viewport_tile, (df::graphic_viewportst* vp, int32_t x, int32_t y)) {
        if (vp && vp->screentexpos_interface && x >= 0 && x < vp->dim_x && y >= 0 && y < vp->dim_y) {
            const size_t idx = static_cast<size_t>(x) * static_cast<size_t>(vp->dim_y) + static_cast<size_t>(y);
            if (vp->screentexpos_interface[idx] != 0)
                ds_nonzero_viewport_iface.fetch_add(1, std::memory_order_relaxed);
        }
        INTERPOSE_NEXT(update_viewport_tile)(vp, x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_all, ()) {
        ds_update_all.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_all)();
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_tile, (int32_t x, int32_t y)) {
        ds_update_tile.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_tile)(x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_anchor_tile, (int32_t x, int32_t y)) {
        ds_update_anchor.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_anchor_tile)(x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_top_tile, (int32_t x, int32_t y)) {
        ds_update_top.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_top_tile)(x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_top_anchor_tile, (int32_t x, int32_t y)) {
        ds_update_top_anchor.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_top_anchor_tile)(x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_map_port_tile, (df::graphic_map_portst* p, int32_t x, int32_t y)) {
        ds_update_map_port.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_map_port_tile)(p, x, y);
    }
    DEFINE_VMETHOD_INTERPOSE(void, update_full_map_port, (df::graphic_map_portst* p)) {
        ds_update_full_map_port.fetch_add(1, std::memory_order_relaxed);
        INTERPOSE_NEXT(update_full_map_port)(p);
    }
};
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_viewport_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_all, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_anchor_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_top_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_top_anchor_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_map_port_tile, -100);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DownstreamTileProbe, update_full_map_port, -100);
'''

UI_CAPTURE = p5.UI_CAPTURE.replace('PHASE5_', 'PHASE6_')
UI_CAPTURE = UI_CAPTURE.replace(
    '{U"设置","settings"},',
    '{U"保存当前进度","save_continue"},{U"保存并返回标题","save_title"},{U"保存并退出游戏","save_quit"},{U"继续游戏","resume_game"},'
    '{U"系统","sys_btn"},{U"Z+","z_up"},{U"Z-","z_down"},{U"2x","speed_2x"},{U"设置","settings"},'
)

INPUT_MODULE = p5.INPUT_MODULE.replace('phase5', 'phase6').replace('P5_WORK', 'P6_WORK').replace(p5.UI_CAPTURE, UI_CAPTURE)
INPUT_MODULE = INPUT_MODULE.replace('struct CaptureProbe', DOWNSTREAM_TILE_PROBE + '\nstruct CaptureProbe')
INPUT_MODULE = INPUT_MODULE.replace(
    'INTERPOSE_HOOK(CaptureProbe,render).remove();capture_stopped.store(true);',
    '''if(tile_probe_armed.exchange(false)) {
            INTERPOSE_HOOK(DownstreamTileProbe,update_full_map_port).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_map_port_tile).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_top_anchor_tile).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_top_tile).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_anchor_tile).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_tile).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_all).remove();
            INTERPOSE_HOOK(DownstreamTileProbe,update_viewport_tile).remove();
            INTERPOSE_HOOK(UpstreamIfaceProbe,update_viewport_tile).remove();
        }
        INTERPOSE_HOOK(CaptureProbe,render).remove();capture_stopped.store(true);'''
)
INPUT_MODULE = INPUT_MODULE.replace(
    '    if (!std::strcmp(kind,"capture_arm")) {',
    r'''    if (!std::strcmp(kind,"tile_probe_arm")) {
        if(!INTERPOSE_HOOK(UpstreamIfaceProbe,update_viewport_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_viewport_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_all).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_anchor_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_top_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_top_anchor_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_map_port_tile).apply() ||
           !INTERPOSE_HOOK(DownstreamTileProbe,update_full_map_port).apply())
            return luaL_error(L,"tile_probe_arm failed");
        tile_probe_armed.store(true);
        return 0;
    }
    if (!std::strcmp(kind,"inject_iface_tex")) {
        inject_viewport_iface_tex.store(static_cast<int32_t>(luaL_checkinteger(L, 2)));
        ds_nonzero_viewport_iface.store(0);
        return 0;
    }
    if (!std::strcmp(kind,"nonzero_iface_read")) {
        lua_pushinteger(L, static_cast<lua_Integer>(ds_nonzero_viewport_iface.load()));
        return 1;
    }
    if (!std::strcmp(kind,"tile_probe_reset")) {
        ds_update_all.store(0); ds_update_tile.store(0); ds_update_anchor.store(0);
        ds_update_top.store(0); ds_update_top_anchor.store(0);
        ds_update_map_port.store(0); ds_update_full_map_port.store(0);
        ds_nonzero_viewport_iface.store(0);
        return 0;
    }
    if (!std::strcmp(kind,"tile_probe_read")) {
        std::ostringstream out;
        out << "{\"update_all\":" << ds_update_all.load()
            << ",\"update_tile\":" << ds_update_tile.load()
            << ",\"update_anchor_tile\":" << ds_update_anchor.load()
            << ",\"update_top_tile\":" << ds_update_top.load()
            << ",\"update_top_anchor_tile\":" << ds_update_top_anchor.load()
            << ",\"update_map_port_tile\":" << ds_update_map_port.load()
            << ",\"update_full_map_port\":" << ds_update_full_map_port.load() << "}";
        lua_pushstring(L, out.str().c_str());
        return 1;
    }
    if (!std::strcmp(kind,"button_btn")) {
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
    if (!std::strcmp(kind,"wheel_mod")) {
        const int wy = luaL_checkinteger(L, 2);
        const int mx = luaL_optinteger(L, 3, 640);
        const int my = luaL_optinteger(L, 4, 400);
        SDL_Event ev{};
        ev.type = SDL_MOUSEWHEEL;
        ev.wheel.windowID = window_id;
        ev.wheel.y = wy; ev.wheel.preciseY = static_cast<float>(wy);
        ev.wheel.mouseX = mx; ev.wheel.mouseY = my;
        if (SDL_PushEvent(&ev) != 1) return luaL_error(L, "wheel_mod push failed");
        return 0;
    }
    if (!std::strcmp(kind,"post_save_probe_arm")) {
        post_save_saw_autosave = false;
        arm_post_save_launcher.store(true, std::memory_order_release);
        return 0;
    }
    if (!std::strcmp(kind,"post_save_probe_stop")) {
        arm_post_save_launcher.store(false, std::memory_order_release);
        post_save_saw_autosave = false;
        return 0;
    }
    if (!std::strcmp(kind,"cursor_show")) {
        const int toggle = luaL_optinteger(L, 2, SDL_QUERY);
        lua_pushinteger(L, SDL_ShowCursor(toggle));
        return 1;
    }
    if (!std::strcmp(kind,"capture_arm")) {'''
)


class Driver:
    def __init__(self, client, game, runtime, work):
        self.client, self.game, self.runtime, self.work = client, game, runtime, work

    def send(self, kind, *args):
        return lua(self.client, 'local r=phase6_input(' + ','.join(json.dumps(x) for x in (kind, *args)) + ');if r~=nil then print(r) end')

    def frames(self, count=4):
        return advance(self.client, self.game, count=count)

    def move(self, x, y):
        self.send('warp', int(x), int(y))
        self.send('motion', int(x), int(y))
        self.frames(3)

    def click(self, x, y, btn=1):
        self.move(x, y)
        self.send('button_btn', int(x), int(y), True, int(btn))
        self.frames(3)
        self.send('button_btn', int(x), int(y), False, int(btn))
        self.frames(4)

    def key(self, name, mod=0):
        if isinstance(name, str) and len(name) == 1 and name.isdigit():
            name = ord(name)
        self.send('key', name, True, mod)
        self.frames(2)
        self.send('key', name, False, mod)
        self.frames(4)

    def capture(self):
        self.send('capture_arm')
        self.frames(3)
        ui = json.loads(self.send('ui_read'))
        require('windows' in ui, 'ImGui capture failed: ' + repr(ui))
        return ui

    def windows(self):
        return {w['name']: w for w in self.capture()['windows']}

    def bmp_bytes(self):
        self.capture()
        return (self.work / 'capture.bmp').read_bytes()

    def click_label(self, key, window=None):
        ui = self.capture()
        factor = min(ui['window'][0] / ui['display'][0], ui['window'][1] / ui['display'][1])
        ox = (ui['window'][0] - ui['display'][0] * factor) / 2
        oy = (ui['window'][1] - ui['display'][1] * factor) / 2
        items = [v for v in ui['labels'] if v['key'] == key and (window is None or v['window'] == window)]
        for item in items:
            x1, y1, x2, y2 = item['rect']
            win = next(w for w in ui['windows'] if w['name'] == item['window'])
            if (y1 >= oy + win['clip'][1] * factor - 2 and y2 <= oy + win['clip'][3] * factor + 2 and
                    x1 >= ox + win['clip'][0] * factor - 2 and x2 <= ox + win['clip'][2] * factor + 2 and x2 > x1):
                self.click((x1 + x2) / 2, (y1 + y2) / 2)
                return item
        raise AssertionError(f'Label {key} not visible in {window}: {ui}')


def exercise_phase6(client, game, runtime, work, results):
    d = Driver(client, game, runtime, work)
    results['population'] = p2.populate(client)
    results['spatial_fixture'] = json.loads(lua(client, p4.FIXTURE_LUA))
    results['all_module_fixture'] = json.loads(lua(client, p5.FIXTURE_LUA))
    d.frames(30)

    st = wait_for(
        game,
        'Phase 6 takeover ready with 250 citizens',
        lambda: s if (s := status(client))['assignable_adults'] == 250 and s['ui_takeover_active'] and s['vanilla_tiles_suppressed'] else None,
        30,
    )
    results['initial_takeover_status'] = st
    require(st['in_fortress_mode'] and st['ui_takeover_active'] and not st['legacy_passthrough'], 'Takeover not active: ' + repr(st))
    require(st['world_canvas_frames'] > 0 and st['suppressed_ui_frames'] > 0, 'World canvas not compositing: ' + repr(st))

    # 1. Verify 250-citizen regular snapshot budget < 500 us across 16 consecutive generations.
    snap_samples = []
    last_seq = st['snapshot_seq']
    for _ in range(16):
        nxt = wait_for(game, 'Next snapshot sample', lambda: s if (s := status(client))['snapshot_seq'] > last_seq else None, 15)
        last_seq = nxt['snapshot_seq']
        snap_samples.append(nxt['last_snapshot_us'])
        d.frames(1)
    results['snapshot_us_samples'] = snap_samples
    results['snapshot_us_median'] = statistics.median(snap_samples)
    require(results['snapshot_us_median'] < 500.0, f'Snapshot median exceeded 500 us: {snap_samples}')

    # 2. Prove downstream vanilla UI tile methods receive ZERO calls in takeover mode,
    #    and verify framebuffer pixel proof against legacy-passthrough on!
    d.send('tile_probe_arm')
    d.send('tile_probe_reset')
    before_frames = status(client)['rendered_frames']
    d.frames(25)
    after_st = status(client)
    probe_takeover = json.loads(d.send('tile_probe_read'))
    require(after_st['rendered_frames'] - before_frames >= 20, 'Insufficient rendered frames during tile probe')
    require(sum(probe_takeover.values()) == 0, f'Vanilla UI tile methods leaked during takeover: {probe_takeover}')

    # Check Modern Bottom Dock geometry & retirement of 62*scale deadzone!
    wins = d.windows()
    require('##ModernUiTopBar' in wins and '##ModernUiBottomDock' in wins, f'Missing topbar or bottom dock: {list(wins)}')
    dock = wins['##ModernUiBottomDock']
    dock_h = dock['rect'][3] - dock['rect'][1]
    require(36.0 <= dock_h <= 48.0 and abs(dock['rect'][3] - 800.0) <= 2.0, f'Unexpected bottom dock rect at 1280x800@1.0: {dock}')

    # Open Labor Matrix (Ctrl+1): verify it extends past old 800-62=738 limit down toward 800-42=758!
    def rect_pixel_difference(on, off, x1, y1, x2, y2):
        require(struct.unpack_from('<H', on, 28)[0] == 32, 'Expected ARGB8888 BMP')
        bw, bh_raw = struct.unpack_from('<ii', on, 18)
        bh = abs(bh_raw)
        off_a = struct.unpack_from('<I', on, 10)[0]
        off_b = struct.unpack_from('<I', off, 10)[0]
        xa, xb = max(0, int(x1)), min(bw, int(x2))
        count = 0
        for y in range(max(0, int(y1)), min(bh, int(y2))):
            row = (bh - 1 - y) if bh_raw > 0 else y
            ra = off_a + row * bw * 4 + xa * 4
            rb = off_b + row * bw * 4 + xa * 4
            sa = on[ra:ra + (xb - xa) * 4]
            sb = off[rb:rb + (xb - xa) * 4]
            if sa != sb:
                count += sum(sa[k:k + 3] != sb[k:k + 3] for k in range(0, len(sa), 4))
        return count

    lua(client, 'df.global.pause_state=true;df.global.window_x=2;df.global.window_y=2;df.global.window_z=math.max(2,df.global.window_z-6);df.global.cursor.x=-30000;df.global.cursor.y=-30000;df.global.cursor.z=-30000')
    d.move(12, 12)
    d.frames(6)
    pausing_baseline_bmp = d.bmp_bytes()
    d.key('1', 0x40)
    wins_m2 = d.windows()
    require('##ModernUiLaborMatrix' in wins_m2, 'Ctrl+1 did not open Labor Matrix')
    m2_bottom = wins_m2['##ModernUiLaborMatrix']['rect'][3]
    require(742.0 <= m2_bottom <= dock['rect'][1] + 1.0, f'M2 still constrained by 62px deadzone or overlaps dock: {m2_bottom} vs {dock}')
    m2_open_bmp = d.bmp_bytes()
    require(rect_pixel_difference(m2_open_bmp, pausing_baseline_bmp, 380, 140, 880, 460) > 100000, 'M2 panel pixels not drawn')
    # Close Labor Matrix while PAUSED and prove ZERO ghosting on world canvas!
    d.key('1', 0x40)
    d.frames(4)
    require('##ModernUiLaborMatrix' not in d.windows(), 'Ctrl+1 did not close Labor Matrix')
    after_close_bmp = d.bmp_bytes()
    ghost_pixels = rect_pixel_difference(after_close_bmp, pausing_baseline_bmp, 380, 140, 880, 460)
    require(ghost_pixels == 0, f'Closing panel while paused left {ghost_pixels} ghost pixels on world canvas!')
    lua(client, 'local u=df.unit.find(phase2_ids[1]);df.global.window_x=math.max(0,u.pos.x-12);df.global.window_y=math.max(0,u.pos.y-8);df.global.window_z=u.pos.z')
    d.frames(6)
    bare_bmp = d.bmp_bytes()

    # Toggle F10 (bare world canvas) and compare against legacy-passthrough on!
    d.key('F10')
    d.frames(6)
    bare_ui = d.capture()
    bare_bmp = (work / 'capture.bmp').read_bytes()
    bare_w, bare_h_raw = struct.unpack_from('<ii', bare_bmp, 18)
    bare_h = abs(bare_h_raw)
    require('##ModernUiTopBar' not in {w['name'] for w in bare_ui['windows']} and '##ModernUiBottomDock' not in {w['name'] for w in bare_ui['windows']},
            f'F10 bare canvas still has HUD windows: {bare_ui["windows"]}')

    # Prove screentexpos_interface / vanilla cursor layer is stripped from world_canvas_tex_!
    lua(client, 'df.global.pause_state=true;df.global.window_x=2;df.global.window_y=2;df.global.window_z=math.max(2,df.global.window_z-6);df.global.cursor.x=-30000;df.global.cursor.y=-30000;df.global.cursor.z=-30000')
    d.move(12, 12)
    d.frames(6)
    rock_no_cursor_bmp = d.bmp_bytes()
    boulder_tex = int(lua(client, 'local t=0;for i=0,#df.global.gps.texpos_boulder-1 do if df.global.gps.texpos_boulder[i]>0 then t=df.global.gps.texpos_boulder[i];break end end;assert(t>0);print(t)'))
    d.send('inject_iface_tex', boulder_tex)
    lua(client, 'df.global.gps.force_full_display_count=2;df.global.enabler.flag.whole=df.global.enabler.flag.whole|1;df.global.cursor.x=4;df.global.cursor.y=4;df.global.cursor.z=df.global.window_z')
    d.frames(4)
    rock_with_injected_iface_bmp = d.bmp_bytes()
    nonzero_iface_takeover = int(d.send('nonzero_iface_read').strip())
    d.send('inject_iface_tex', 0)
    cursor_iface_diff = rect_pixel_difference(rock_with_injected_iface_bmp, rock_no_cursor_bmp, 0, 0, 320, 320)
    require(nonzero_iface_takeover == 0 and cursor_iface_diff == 0,
            f'screentexpos_interface leaked onto world canvas: calls={nonzero_iface_takeover}, pixels={cursor_iface_diff}')
    require(int(lua(client, 'print(df.global.cursor.x)')) == -30000, 'Vanilla cursor was not cleared during takeover')
    lua(client, 'local u=df.unit.find(phase2_ids[1]);df.global.window_x=math.max(0,u.pos.x-12);df.global.window_y=math.max(0,u.pos.y-8);df.global.window_z=u.pos.z')
    d.frames(6)
    bare_bmp = d.bmp_bytes()

    # Enable emergency debug legacy-passthrough: vanilla top & bottom UI tiles reappear!
    d.send('tile_probe_reset')
    rpc(client, 'chronicle-ui', ['legacy-passthrough', 'on'])
    d.frames(12)
    passthru_st = status(client)
    probe_passthru = json.loads(d.send('tile_probe_read'))
    passthru_bmp = d.bmp_bytes()
    require(passthru_st['legacy_passthrough'] and not passthru_st['ui_takeover_active'], f'legacy-passthrough on state invalid: {passthru_st}')
    require(probe_passthru['update_all'] > 0 and probe_passthru['update_tile'] > 0, f'Vanilla tiles did not resume in legacy-passthrough: {probe_passthru}')
    vanilla_bottom_diff = rect_pixel_difference(passthru_bmp, bare_bmp, 0, bare_h - 62, bare_w, bare_h)
    vanilla_top_diff = rect_pixel_difference(passthru_bmp, bare_bmp, 0, 0, bare_w, 40)
    require(vanilla_bottom_diff > 500 and vanilla_top_diff > 200,
            f'Framebuffer did not show stripped vanilla top/bottom UI difference: top={vanilla_top_diff}, bottom={vanilla_bottom_diff}')

    # Turn legacy-passthrough back off & restore HUD (F10):
    rpc(client, 'chronicle-ui', ['legacy-passthrough', 'off'])
    d.frames(10)
    d.send('tile_probe_reset')
    d.frames(10)
    probe_restored = json.loads(d.send('tile_probe_read'))
    require(sum(probe_restored.values()) == 0 and status(client)['ui_takeover_active'], f'Takeover did not cleanly restore: {probe_restored}')
    d.key('F10')
    d.frames(6)
    require('##ModernUiBottomDock' in d.windows(), 'F10 did not restore HUD')

    results['canvas_and_suppression'] = {
        'takeover_downstream_calls': probe_takeover,
        'passthrough_downstream_calls': probe_passthru,
        'restored_downstream_calls': probe_restored,
        'nonzero_viewport_iface_calls': nonzero_iface_takeover,
        'injected_cursor_iface_diff_pixels': cursor_iface_diff,
        'paused_panel_close_ghost_pixels': ghost_pixels,
        'vanilla_top_band_stripped_pixels': vanilla_top_diff,
        'vanilla_bottom_band_stripped_pixels': vanilla_bottom_diff,
        'bottom_dock_rect': dock['rect'],
        'm2_panel_bottom': m2_bottom,
        'passed': True,
    }

    # 3. Full-screen input & camera/zoom/Z-step + invisible vanilla widget blockade!
    # Center camera near citizen #1 and click citizen #1's tile on map!
    citizen_info = json.loads(lua(client, '''
local u=df.unit.find(phase2_ids[1])
df.global.window_x=math.max(0,u.pos.x-10);df.global.window_y=math.max(0,u.pos.y-8);df.global.window_z=u.pos.z
print(require('json').encode({id=u.id,x=u.pos.x,y=u.pos.y,z=u.pos.z}))
'''))
    d.frames(10)
    vp = status(client)
    tile_px = (vp['viewport_zoom_factor'] * 32) // 128
    click_x = (citizen_info['x'] - vp['window_x']) * tile_px + tile_px // 2
    click_y = (citizen_info['y'] - vp['window_y']) * tile_px + tile_px // 2
    d.click(click_x, click_y, btn=1)
    d.frames(8)
    sel_st = status(client)
    native_leak = json.loads(lua(client, '''
local e=df.global.enabler;local g=df.global.gps;local mi=df.global.game.main_interface
print(require('json').encode({
    tracking=e.tracking_on, pmx=g.precise_mouse_x, pmy=g.precise_mouse_y,
    lbut=e.mouse_lbut, bottom_mode=mi.bottom_mode_selected, options_open=mi.options.open
}))
'''))
    require(native_leak['tracking'] == 0 and native_leak['pmx'] == -1 and native_leak['lbut'] == 0 and not native_leak['options_open'],
            f'Input leaked to native engine mouse/widgets: {native_leak}')
    require(sel_st['selected_map_coord'] == [citizen_info['x'], citizen_info['y'], citizen_info['z']],
            f'Map click did not select expected world tile: {sel_st["selected_map_coord"]} vs {citizen_info}')

    # Keyboard pan (D / S), Z-step (PageUp / PageDown), Wheel zoom:
    wx0, wy0, wz0, zf0 = sel_st['window_x'], sel_st['window_y'], sel_st['window_z'], sel_st['viewport_zoom_factor']
    d.key('D')
    d.key('S')
    d.frames(6)
    panned = status(client)
    require(panned['window_x'] > wx0 and panned['window_y'] > wy0, f'WASD pan failed: {(wx0, wy0)} -> {(panned["window_x"], panned["window_y"])}')

    # Middle-mouse drag pan back toward top-left:
    d.move(500, 400)
    d.send('button_btn', 500, 400, True, 2)
    d.frames(2)
    d.move(620, 496)
    d.send('button_btn', 620, 496, False, 2)
    d.frames(6)
    dragged = status(client)
    require(dragged['window_x'] < panned['window_x'] and dragged['window_y'] < panned['window_y'],
            f'Middle-button map drag pan failed: {panned} -> {dragged}')

    # Z-level step via PageUp / PageDown:
    d.key('PageUp')
    d.frames(6)
    z_up = status(client)['window_z']
    require(z_up == wz0 + 1, f'PageUp Z-step failed: {wz0} -> {z_up}')
    d.key('PageDown')
    d.frames(6)
    require(status(client)['window_z'] == wz0, 'PageDown Z-step did not return to original Z')

    # Mouse wheel zoom on map:
    def poll_zoom(pred):
        d.frames(2)
        z = status(client)['viewport_zoom_factor']
        return z if pred(z) else None

    d.move(640, 400)
    d.send('wheel_mod', 1, 640, 400)
    zf_in = wait_for(game, 'Wheel zoom-in applied', lambda: poll_zoom(lambda z: z > zf0), 15)
    require(zf_in > zf0, f'Wheel zoom-in failed: {zf0} -> {zf_in}')
    d.send('wheel_mod', -1, 640, 400)
    zf_out = wait_for(game, 'Wheel zoom-out restored', lambda: poll_zoom(lambda z: z == zf0), 15)
    require(zf_out == zf0, f'Wheel zoom-out did not restore zoom: {zf_out} vs {zf0}')

    # Bottom dock speed control & DFHack setfps.lua sync (serialized on paused async_loop):
    rpc(client, 'setfps', ['150'])
    wait_for(game, 'DFHack setfps 150 reflected in snapshot', lambda: True if status(client)['target_sim_fps'] == 150 else (d.frames(2) and None), 15)
    # Same-frame dual-write proof: release speed_2x (200) and schedule setfps 175 in Lua::Core::onUpdate on the exact same tick;
    # setfps 175 sets phase6_setfps_ran=true & enabler.fps=175 at Core.cpp:1693, then inputCallback applies pending_sim_fps=200!
    ui_dock = d.capture()
    sp2_item = next(v for v in ui_dock['labels'] if v['key'] == 'speed_2x' and v['window'] == '##ModernUiBottomDock')
    sp2_x = int((sp2_item['rect'][0] + sp2_item['rect'][2]) / 2)
    sp2_y = int((sp2_item['rect'][1] + sp2_item['rect'][3]) / 2)
    d.move(sp2_x, sp2_y)
    d.send('button_btn', sp2_x, sp2_y, True, 1)
    d.frames(1)
    lua(client, f'''
df.global.enabler.calculated_fps = 150
phase6_same_tick_dual_write = false
local function watch_same_tick()
    if df.global.enabler.calculated_fps == 200 and df.global.enabler.fps == 150 then
        dfhack.run_command("setfps", "175")
        phase6_same_tick_dual_write = (df.global.enabler.fps == 175)
    elseif not phase6_same_tick_dual_write then
        dfhack.timeout(1, "frames", watch_same_tick)
    end
end
dfhack.timeout(1, "frames", watch_same_tick)
phase6_input("button_btn", {sp2_x}, {sp2_y}, false, 1)
''')
    wait_for(game, 'Both setfps 175 and speed_2x (200 fps) executed in same-frame in-flight window',
             lambda: True if (lua(client, 'print(phase6_same_tick_dual_write)') == 'true' and status(client)['target_sim_fps'] == 200) else (d.frames(1) and None), 15)
    engine_fps_2x = int(float(lua(client, 'print(df.global.enabler.fps)')))
    require(status(client)['target_sim_fps'] == 200 and engine_fps_2x == 200,
            f'Speed 2x button failed: status={status(client)["target_sim_fps"]}, engine={engine_fps_2x}')

    # Hidden OS cursor (SDL_ShowCursor(0)) restored automatically upon motion in takeover:
    d.send('cursor_show', 0)
    d.frames(2)
    d.move(620, 420)
    cursor_restored = int(d.send('cursor_show', -1).strip())
    require(cursor_restored == 1, f'OS cursor stayed hidden in takeover after motion: {cursor_restored}')

    # Click bottom dock "系统 [Esc]" button both ways (open -> close) in real SDL loop:
    d.click_label('sys_btn', '##ModernUiBottomDock')
    require('##ModernUiSystemMenu' in d.windows(), 'Clicking bottom dock sys_btn did not open ##ModernUiSystemMenu')
    d.click_label('sys_btn', '##ModernUiBottomDock')
    require('##ModernUiSystemMenu' not in d.windows(), 'Clicking bottom dock sys_btn again did not close ##ModernUiSystemMenu')

    # Verify vanilla view_sheets unit/building selection opened in passthrough is cleared on first Esc without looping:
    lua(client, '''
local vs=df.global.game.main_interface.view_sheets
vs.open=true;vs.active_sheet=df.view_sheet_type.UNIT;vs.active_id=phase2_ids[1]
''')
    d.frames(6)
    d.key('Escape')  # First Esc clears selection + view_sheets
    d.frames(6)
    require(lua(client, 'print(df.global.game.main_interface.view_sheets.open)') == 'false',
            'First Escape did not clear vanilla view_sheets.open')
    d.key('Escape')  # Second Esc must open ##ModernUiSystemMenu instead of re-clearing stale view_sheets!
    require('##ModernUiSystemMenu' in d.windows(), 'Second Escape after view_sheets clear did not open ##ModernUiSystemMenu')
    d.key('Escape')
    require('##ModernUiSystemMenu' not in d.windows(), 'Third Escape did not close ##ModernUiSystemMenu')

    # Verify DFHack child viewscreen (gui/launcher) suspends takeover and restores on close:
    lua(client, "dfhack.run_command('gui/launcher')")
    d.frames(6)
    require(not status(client)['ui_takeover_active'], 'DFHack gui/launcher subscreen did not suspend takeover')
    lua(client, "require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'LEAVESCREEN')")
    d.frames(6)
    require(status(client)['ui_takeover_active'] and status(client)['vanilla_tiles_suppressed'],
            'Closing DFHack gui/launcher did not restore takeover')

    # Verify Classic ASCII mode ([USE_CLASSIC_ASCII:YES] -> USE_GRAPHICS=false) suspends takeover:
    lua(client, 'df.global.init.display.flag.USE_GRAPHICS=false')
    d.frames(6)
    require(not status(client)['ui_takeover_active'], 'Classic ASCII mode (USE_GRAPHICS=false) did not suspend takeover')
    lua(client, 'df.global.init.display.flag.USE_GRAPHICS=true')
    d.frames(6)
    require(status(client)['ui_takeover_active'], 'Restoring USE_GRAPHICS=true did not re-enable takeover')

    results['camera_and_input'] = {
        'native_leak_check': native_leak,
        'selected_coord': sel_st['selected_map_coord'],
        'wasd_pan': [wx0, wy0, panned['window_x'], panned['window_y']],
        'middle_drag_pan': [dragged['window_x'], dragged['window_y']],
        'z_step': [wz0, z_up],
        'wheel_zoom': [zf0, zf_in],
        'sim_speed_fps': engine_fps_2x,
        'bottom_dock_sys_toggle': True,
        'view_sheets_clear_to_esc_menu': True,
        'dfhack_subscreen_handoff': True,
        'classic_ascii_guard': True,
        'passed': True,
    }

    # 4. Modern ESC System Menu: SaveAndContinue + SaveAndReturnToTitle (with DFHack site persistence & modal subscreen) + SaveAndQuitGame!
    save_dir = runtime / 'save'
    def sav_hashes():
        return {
            str(p.relative_to(save_dir)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in save_dir.rglob('*.sav') if p.is_file()
        }

    old_sav_hashes = sav_hashes()
    require(status(client)['total_orders'] == 8, f'Expected 8 initial orders before SaveAndContinue: {status(client)["total_orders"]}')
    lua(client, "dfhack.persistent.saveSiteData('modern_ui_phase6_persist', {marker=9000})")
    if '##ModernUiSystemMenu' not in d.windows():
        d.key('Escape')
    if '##ModernUiSystemMenu' not in d.windows():
        d.key('Escape')
    require('##ModernUiSystemMenu' in d.windows(), f'Escape did not open ##ModernUiSystemMenu: {list(d.windows())}')
    require(lua(client, 'print(df.global.game.main_interface.options.open)') == 'false', 'Escape leaked to vanilla options menu!')

    # Click SaveAndContinue:
    d.click_label('save_continue', '##ModernUiSystemMenu')
    def save_continue_done():
        d.frames(6)
        cur = sav_hashes()
        st_now = status(client)
        return cur if (not st_now['saving_in_progress'] and st_now['in_fortress_mode'] and cur and cur != old_sav_hashes) else None

    mid_sav_hashes = wait_for(game, 'Modern ESC SaveAndContinue completed', save_continue_done, 120)

    def click_save_title_with_modal_child():
        if '##ModernUiSystemMenu' not in d.windows():
            d.key('Escape')
        require('##ModernUiSystemMenu' in d.windows(), 'Escape did not open ##ModernUiSystemMenu')
        d.send('post_save_probe_arm')
        d.click_label('save_title', '##ModernUiSystemMenu')

    def autosave_held_under_modal(prev_hashes):
        d.frames(4)
        cur = sav_hashes()
        if not cur or cur == prev_hashes:
            return None
        if lua(client, 'print(df.global.plotinfo and df.global.plotinfo.main.autosave_request or false)') != 'false':
            return None
        st_now = status(client)
        on_modal = lua(client, "print(dfhack.gui.matchFocusString('dfhack/lua/launcher'))") == 'true'
        require(st_now['map_loaded'] and st_now['world_loaded'] and st_now['saving_in_progress'] and on_modal,
                f'Expected fortress still loaded behind modal gui/launcher with deferred save pending: st={st_now}, on_modal={on_modal}')
        return cur

    # 4b. Verify disabling plugin during modal-wait cancels deferred quit/return-to-title so re-enabling does NOT discard subsequent progress!
    click_save_title_with_modal_child()
    cancel_test_sav_hashes = wait_for(game, 'Autosave completed and held behind modal gui/launcher before disable test',
                                      lambda: autosave_held_under_modal(mid_sav_hashes), 120)
    d.frames(4)
    require(status(client)['map_loaded'], 'Modal wait branch did not keep fortress loaded across subsequent ticks')
    rpc(client, 'chronicle-ui', ['disable'])
    lua(client, "require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'LEAVESCREEN')")
    p1.base_frames(client, game, count=8)
    rpc(client, 'chronicle-ui', ['enable'])
    d.frames(10)
    after_reenable_st = status(client)
    require(after_reenable_st['in_fortress_mode'] and after_reenable_st['map_loaded'] and after_reenable_st['ui_takeover_active'],
            f'Re-enabling plugin after mid-save disable fired stale quit or broke takeover: {after_reenable_st}')

    # Mutate BOTH vanilla world state (9th manager order) AND DFHack site persistent data (marker=9001) AFTER disable/re-enable!
    lua(client, '''
local w=df.global.world
local o=df.manager_order:new();o.id=w.manager_orders.manager_order_next_id
w.manager_orders.manager_order_next_id=o.id+1;o.job_type=df.job_type.ConstructTable
o.amount_total=5;o.amount_left=5;o.status.validated=true;o.status.active=false
w.manager_orders.all:insert('#',o)
dfhack.persistent.saveSiteData('modern_ui_phase6_persist', {marker=9001})
''')
    wait_for(game, '9th manager order reflected in snapshot', lambda: True if status(client)['total_orders'] == 9 else (d.frames(4) and None), 20)

    # 4c. Click SaveAndReturnToTitle with modal gui/launcher, verify modal wait holds on loaded fortress, then dismiss launcher -> clean return to title!
    click_save_title_with_modal_child()
    title_sav_hashes = wait_for(game, 'Autosave completed while modal gui/launcher held return-to-title',
                                lambda: autosave_held_under_modal(cancel_test_sav_hashes), 120)
    require(title_sav_hashes != cancel_test_sav_hashes, 'Second SaveAndReturnToTitle did not rewrite .sav')
    lua(client, "require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'LEAVESCREEN')")

    def returned_to_title():
        d.frames(8)
        st_now = status(client)
        scr = p2.native_state(client)['screen']
        return scr if (not st_now['in_fortress_mode'] and not st_now['map_loaded'] and 'viewscreen_titlest' in scr) else None

    title_screen = wait_for(game, 'Modern ESC SaveAndReturnToTitle completed after closing modal child screen', returned_to_title, 120)

    # Reload from Title Screen and verify 250 citizens, 9 orders, AND DFHack persistent site marker==9001 all survived!
    def title_click(x, y):
        d.click(x, y, btn=1)
        d.frames(8)
    title_click(630, 406)
    for _ in range(3):
        if 'viewscreen_titlest' in p2.native_state(client)['screen']:
            title_click(630, 430)
    reloaded = wait_for(
        game,
        'Reloaded fortress from title after SaveAndReturnToTitle',
        lambda: s if (s := status(client))['map_loaded'] and s['ui_takeover_active'] and s['assignable_adults'] == 250 and s['total_orders'] == 9 else None,
        120,
    )
    reloaded_persist_marker = int(lua(client, "print((dfhack.persistent.getSiteData('modern_ui_phase6_persist', {})).marker or -1)"))
    require(reloaded['citizens'] == 250 and reloaded['total_orders'] == 9 and reloaded_persist_marker == 9001 and reloaded['vanilla_tiles_suppressed'],
            f'Post-reload state or DFHack persistence invalid: {reloaded}, marker={reloaded_persist_marker}')

    # Finally verify SaveAndQuitGame ("保存并退出游戏") updates BOTH world.sav AND DFHack persistence (marker=9002) AND cleanly exits dwarfort (exit code == 0)!
    lua(client, "dfhack.persistent.saveSiteData('modern_ui_phase6_persist', {marker=9002})")
    pre_quit_sav_hashes = sav_hashes()
    if '##ModernUiSystemMenu' not in d.windows():
        d.key('Escape')
    require('##ModernUiSystemMenu' in d.windows(), 'Escape did not open ##ModernUiSystemMenu before SaveAndQuitGame')
    ui_quit = d.capture()
    quit_item = next(
        v for v in ui_quit['labels']
        if v['key'] == 'save_quit' and v['window'] == '##ModernUiSystemMenu' and v['rect'][2] > v['rect'][0]
    )
    qx = int((quit_item['rect'][0] + quit_item['rect'][2]) / 2)
    qy = int((quit_item['rect'][1] + quit_item['rect'][3]) / 2)
    d.move(qx, qy)
    # Detach test probes BEFORE process teardown!
    d.send('post_save_probe_stop')
    d.send('capture_stop')
    wait_for(game, 'Test SDL probes detached before SaveAndQuitGame', lambda: d.send('capture_stopped').strip() == 'true', 15)
    d.send('button_btn', qx, qy, True, 1)
    d.frames(2)
    d.send('button_btn', qx, qy, False, 1)

    exit_path = work / 'game.exit'
    class ExitWatch:
        @property
        def returncode(self):
            return game.returncode
        def poll(self):
            return None if exit_path.exists() else game.poll()

    def pump_until_exit():
        if exit_path.exists():
            return ('exited', int(exit_path.read_text().strip()))
        try:
            lua(client, 'df.global.enabler.async_frames=math.max(df.global.enabler.async_frames,8)')
        except (OSError, ProtocolError):
            pass
        return None

    _, quit_exit_code = wait_for(ExitWatch(), 'Modern ESC SaveAndQuitGame clean process exit', pump_until_exit, 120)
    post_quit_sav_hashes = sav_hashes()
    changed_sav_folders = {
        Path(rel).parts[0]
        for rel, digest in post_quit_sav_hashes.items()
        if Path(rel).parts and Path(rel).parts[0] != 'current' and pre_quit_sav_hashes.get(rel) != digest
    }
    dfhack_dat_has_9002 = False
    for folder_name in changed_sav_folders:
        for dat_path in (save_dir / folder_name).glob('dfhack-*.dat'):
            if not dat_path.is_file() or not (dat_path.name == 'dfhack-world.dat' or dat_path.name.startswith('dfhack-entity-')):
                continue
            entries = json.loads(dat_path.read_bytes().decode('latin-1'))
            if isinstance(entries, list):
                for entry in entries:
                    if isinstance(entry, dict) and entry.get('k') == 'modern_ui_phase6_persist':
                        payload = json.loads(entry.get('s', '{}'))
                        if isinstance(payload, dict) and payload.get('marker') == 9002:
                            dfhack_dat_has_9002 = True
    require(quit_exit_code == 0, f'SaveAndQuitGame exited with non-zero code: {quit_exit_code}')
    require(bool(changed_sav_folders),
            f'SaveAndQuitGame did not rewrite finalized .sav content: {pre_quit_sav_hashes} vs {post_quit_sav_hashes}')
    require(dfhack_dat_has_9002,
            f'SaveAndQuitGame did not persist parsed modern_ui_phase6_persist marker=9002 in finalized save folder {changed_sav_folders}')

    results['esc_lifecycle'] = {
        'save_continue_sav_count': len(mid_sav_hashes),
        'disable_during_modal_save_cancelled_stale_quit': True,
        'returned_to_title_screen': title_screen,
        'modal_subscreen_during_save_handoff': True,
        'reloaded_citizens': reloaded['citizens'],
        'reloaded_orders_after_title_save': reloaded['total_orders'],
        'reloaded_dfhack_persist_marker': reloaded_persist_marker,
        'reloaded_takeover_active': reloaded['ui_takeover_active'],
        'save_and_quit_exit_code': quit_exit_code,
        'save_and_quit_sav_rewritten': True,
        'save_and_quit_changed_folders': sorted(changed_sav_folders),
        'save_and_quit_dfhack_persist_written': dfhack_dat_has_9002,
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
    defines = ''.join('#define PHASE6_' + k + ' ' + v + '\n' for k, v in zip(('FRONTEND_ADDRESS', 'IMPL_OFFSET', 'CONTEXT_OFFSET'), offsets))
    source = work / 'input.cpp'
    library = runtime / 'hack/plugins/aaa-phase6-probe.plug.so'
    source.write_text(defines + INPUT_MODULE)
    checked(sandbox(work, runtime) + [
        'g++', '-shared', '-fPIC', '-O2', '-Wl,--no-undefined',
        '-Wl,-rpath,$ORIGIN/..',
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
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase6-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P6_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P6_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P6_WORK/game.exit"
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
        'WAYLAND_DISPLAY=phase6-private', 'QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH=' + str(work / 'asound.conf'),
        'SteamAppId=975370', 'DFHACK_DISABLE_CONSOLE=1', 'DFHACK_PORT=' + str(port), 'P6_WORK=' + str(work),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland',
        '--no-lockscreen', '--no-global-shortcuts', '--no-kactivities',
        '--width', '1920', '--height', '1080', '--socket', 'phase6-private',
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
            lua(client, f'phase6_input=assert(package.loadlib({json.dumps(str(library))},"phase6_e2e_input"));phase6_input("window_id");phase6_input("focus");phase6_input("capture_arm")')
            p2.embark(client, game, results)
            exercise_phase6(client, game, runtime, work, results)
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
        with tempfile.TemporaryDirectory(prefix='phase6-e2e-', dir='/tmp') as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase6-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        apps_after = p1.snapshot(p1.STEAM / 'steamapps')
        changed = sorted(k for k in apps_before.keys() | apps_after.keys() if apps_before.get(k) != apps_after.get(k))
        results['steam_changed_paths'] = changed
        results['steam_changed_count'] = len(changed)
        results['remaining_dwarfort_processes'] = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_compositor_processes'] = subprocess.run(['pgrep', '-af', 'kwin_wayland.*phase6-private'], capture_output=True, text=True).stdout.splitlines()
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
    require(results['success'], 'Phase 6 E2E integrity check failed')


if __name__ == '__main__':
    main()
