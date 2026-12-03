#!/usr/bin/env python3
"""Phase 10 isolated sandbox E2E verification (Chronicle UI v2.0 final acceptance):
1. Byte-reproducible Linux (dist/chronicle-ui-linux-x86_64.tar.gz) & Windows
   (dist/chronicle-ui-windows-x64.zip) release archives, PE ABI=2 + negative cases,
   Linux GLIBC/GLIBCXX baseline, and clean install/uninstall roundtrip.
2. Full-repo Hanzi-to-kHanziPinyinTable audit (missing_ui == 0, missing_glossary == 0,
   strictly ascending Unicode codepoints).
3. Real-game TakeoverScope::SystemLifecycle end-to-end driven 100% via Chronicle UI clicks:
   - Modern Title Screen -> Start New Game -> Enter World (region1)
   - Modern AdoptRegion -> ChooseGameType -> Fortress Mode
   - Modern ChooseStartSite -> Click land tile on interactive ImDrawList world map ->
     Resize embark to 3x3 -> Confirm Embark
   - Modern SetupDwarfGame -> Enter Custom Workbench -> Rename Dwarf 0 ("Uristp10") ->
     Adjust Dwarf 0 skill (-1 then +1) -> Adjust Supply stack (-1 then +1 with exact budget) ->
     Adjust Animal (+1 with exact pet cost) -> Launch Custom Embark!
   - Live Fortress verification: citizen "Uristp10", 3x3 map (144x144),
     < 500 us idle snapshot median, zero lifecycle overhead in fortress mode.
   - Modern ESC Save & Return to Title -> Modern Title Continue Save -> Reload Fortress
     confirming persisted citizen "Uristp10" & 144x144 map!
4. Multi-resolution & scale matrix (1280x800, 1920x1080, 2560x1440, 3840x2160 x
   0.85, 1.0, 1.5, 2.0) + unpaused memory stability soak (VmRSS/RssAnon & < 500 us).
5. Host Steam immutability (steam_changed_count == 0), zero residual processes/files,
   and empty crashlog directory.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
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
import run_phase3_e2e as p3
import run_phase5_e2e as p5
import run_phase9_e2e as p9
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase10_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox

UI_CAPTURE = p9.UI_CAPTURE.replace('PHASE9_', 'PHASE10_')
UI_CAPTURE = UI_CAPTURE.replace(
    '{U"设置","settings"},',
    '{U"开始新游戏","m10_start_world"},{U"进入世界","m10_enter_world"},'
    '{U"继续游玩","m10_continue"},{U"载入存档","m10_load_save"},'
    '{U"要塞模式","m10_mode_fort"},'
    '{U"3×3","m10_size_3x3"},{U"确认选址","m10_site_confirm"},'
    '{U"精心筹备","m10_embark_custom"},{U"快速启程","m10_embark_quick"},'
    '{U"名","m10_dwarf_first_lbl"},{U"保存姓名","m10_save_dwarf_name"},'
    '{U"七矮人技能","m10_tab_dwarves"},{U"补给采购","m10_tab_supplies"},{U"随行牲畜","m10_tab_animals"},'
    '{U"已选补给","m10_sub_selected"},{U"可购目录","m10_sub_catalog"},'
    '{U"踏上征途","m10_launch"},{U"确认直接出发","m10_confirm_launch"},'
    '{U"+","btn_plus"},{U"-","btn_minus"},'
    '{U"设置","settings"},'
)
UI_CAPTURE = UI_CAPTURE.replace(
    'std::strcmp(key,"btn_interrogate")==0||std::strcmp(key,"btn_convict")==0)',
    'std::strcmp(key,"btn_interrogate")==0||std::strcmp(key,"btn_convict")==0||'
    'std::strcmp(key,"m10_dwarf_first_lbl")==0||std::strcmp(key,"btn_plus")==0||std::strcmp(key,"btn_minus")==0)'
)

INPUT_MODULE = p9.INPUT_MODULE.replace('phase9', 'phase10').replace('P9_WORK', 'P10_WORK').replace(p9.UI_CAPTURE, UI_CAPTURE)


def audit_hanzi_pinyin():
    i18n_src = (ROOT / 'src/ui/i18n.cpp').read_text(encoding='utf-8')
    m = re.search(r'(kHanziPinyinTable[^=]*=\s*\{.*?\};)', i18n_src, re.S)
    require(m is not None, 'kHanziPinyinTable not found in src/ui/i18n.cpp')
    cps = [int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{4})', m.group(1))]
    strictly_asc = all(cps[i] < cps[i + 1] for i in range(len(cps) - 1))
    cp_set = set(cps)
    missing_ui = []
    for base in ('src', 'include'):
        for p in sorted((ROOT / base).rglob('*')):
            if p.suffix not in ('.h', '.cpp'):
                continue
            txt = re.sub(r'//[^\n]*|/\*.*?\*/', '', p.read_text(encoding='utf-8'), flags=re.S)
            for lit in re.findall(r'"(?:\\.|[^"\\])*"', txt):
                for ch in lit:
                    o = ord(ch)
                    if 0x4E00 <= o <= 0x9FFF and o not in cp_set:
                        missing_ui.append((f'U+{o:04X}', ch, str(p.relative_to(ROOT))))
    missing_glossary = []
    g = json.loads((ROOT / 'data/i18n/zh_CN_glossary.json').read_text(encoding='utf-8'))

    def walk(obj):
        if isinstance(obj, str):
            for ch in obj:
                o = ord(ch)
                if 0x4E00 <= o <= 0x9FFF and o not in cp_set:
                    missing_glossary.append((f'U+{o:04X}', ch))
        elif isinstance(obj, dict):
            for v in obj.values():
                walk(v)
        elif isinstance(obj, list):
            for v in obj:
                walk(v)

    walk(g)
    res = {
        'table_entries': len(cps),
        'strictly_ascending': strictly_asc,
        'missing_ui_count': len(missing_ui),
        'missing_glossary_count': len(missing_glossary),
        'passed': strictly_asc and len(missing_ui) == 0 and len(missing_glossary) == 0,
    }
    require(res['passed'], f'Hanzi-Pinyin audit failed: {res}')
    return res


def click_visible(ui, key, send, frames, window_prefix=None, index=0):
    items = [v for v in ui['labels'] if v['key'] == key and (
        window_prefix is None or v['window'].startswith(window_prefix)
    )]
    items.sort(key=lambda v: (v['rect'][1], v['rect'][0]))
    require(len(items) > index, f'Label {key} (idx={index}, win={window_prefix}) not found in {sorted({v["key"] for v in ui["labels"]})}')
    x1, y1, x2, y2 = items[index]['rect']
    cx, cy = int((x1 + x2) / 2), int((y1 + y2) / 2)
    send('warp', cx, cy)
    send('motion', cx, cy)
    frames(2)
    send('button_btn', cx, cy, True, 1)
    frames(2)
    send('button_btn', cx, cy, False, 1)
    frames(6)
    return items[index]


def exercise_phase10(client, game, runtime, results):
    dwarfort_pid = results['dwarfort_pid']

    def send(kind, *args):
        return lua(client, 'local r = phase10_input(' + ','.join(json.dumps(x) for x in (kind, *args)) + '); print(tostring(r))')

    def frames(n=4):
        return advance(client, game, count=n)

    def capture():
        send('capture_arm')
        frames(3)
        raw = lua(client, 'print(phase10_input("ui_read"))')
        ui = json.loads(raw)
        require('windows' in ui, 'ImGui capture missing: ' + repr(ui))
        return ui

    def key(name, mod=0):
        if isinstance(name, str) and len(name) == 1 and name.isdigit():
            name = ord(name)
        send('key', name, True, mod)
        frames(2)
        send('key', name, False, mod)
        frames(3)

    def read_mem():
        txt = Path(f'/proc/{dwarfort_pid}/status').read_text()
        return {k: int(re.search(r'^' + k + r':\s+(\d+)', txt, re.M)[1]) for k in ('VmRSS', 'RssAnon', 'VmSwap')}

    # =====================================================================
    # STEP A: Modern Title Screen -> Start New Game -> Enter World (region1)
    # =====================================================================
    title_st = wait_for(
        game, 'Modern Title Screen active',
        lambda: s if (s := status(client)).get('takeover_scope') == 'lifecycle'
        and s.get('lifecycle_screen') == 'title'
        and s.get('vanilla_tiles_suppressed') else None,
        timeout=30,
    )
    results['step_a_title'] = {
        'takeover_scope': title_st['takeover_scope'],
        'lifecycle_screen': title_st['lifecycle_screen'],
        'vanilla_tiles_suppressed': title_st['vanilla_tiles_suppressed'],
    }
    ui = capture()
    require(any(w['name'] == '##ModernUiM10Lifecycle' for w in ui['windows']), f'M10 window missing on Title: {ui["windows"]}')
    if not any(v['key'] == 'm10_enter_world' for v in ui['labels']):
        click_visible(ui, 'm10_start_world', send, frames)
        ui = capture()
    click_visible(ui, 'm10_enter_world', send, frames)

    # =====================================================================
    # STEP B: AdoptRegion -> Modern ChooseGameType -> Fortress Mode
    # =====================================================================
    mode_st = wait_for(
        game, 'Modern ChooseGameType active',
        lambda: s if (s := status(client)).get('lifecycle_screen') == 'choose_game_type' else None,
        timeout=45,
    )
    results['step_b_choose_game_type'] = {'lifecycle_screen': mode_st['lifecycle_screen']}
    frames(4)
    ui = capture()
    click_visible(ui, 'm10_mode_fort', send, frames)

    # =====================================================================
    # STEP C: Modern ChooseStartSite -> Click Land on Map -> 3x3 -> Confirm
    # =====================================================================
    wait_for(
        game, 'Modern ChooseStartSite active',
        lambda: s if (s := status(client)).get('lifecycle_screen') == 'choose_start_site' else None,
        timeout=45,
    )
    frames(6)
    land = json.loads(lua(client, r'''
local w = df.global.world.world_data
local scr = dfhack.gui.getCurViewscreen(true)
local cx, cy = math.floor(w.world_width / 2), math.floor(w.world_height / 2)
local best_x, best_y, best_d = -1, -1, 1e9
for x = 1, w.world_width - 2 do
    for y = 1, w.world_height - 2 do
        local e = w.region_map[x]:_displace(y).elevation
        if e >= 105 and e < 148 then
            local d = (x - cx)^2 + (y - cy)^2
            if d < best_d then best_d = d; best_x = x; best_y = y end
        end
    end
end
print(require('json').encode({
    w = w.world_width, h = w.world_height,
    land_x = best_x, land_y = best_y,
    cur_x = scr.location.region_pos.x, cur_y = scr.location.region_pos.y
}))
'''))
    require(land['land_x'] >= 0 and land['land_y'] >= 0, f'No land tile found: {land}')

    ui = capture()
    map_win = next((w for w in ui['windows'] if '##M10SiteMapPane' in w['name']), None)
    require(map_win is not None, f'M10SiteMapPane missing: {[w["name"] for w in ui["windows"]]}')
    mx1, my1, mx2, my2 = map_win['rect']
    avail_x0 = mx1 + 10.0
    avail_y0 = my1 + 42.0
    avail_w = max(16.0, (mx2 - mx1) - 20.0)
    avail_h = max(16.0, (my2 - my1) - 52.0)
    px_scale = min(avail_w / land['w'], avail_h / land['h'])
    map_w = land['w'] * px_scale
    map_h = land['h'] * px_scale
    off_x = max(0.0, (avail_w - map_w) * 0.5)
    off_y = max(0.0, (avail_h - map_h) * 0.5)
    click_x = int(avail_x0 + off_x + (land['land_x'] + 0.5) * px_scale)
    click_y = int(avail_y0 + off_y + (land['land_y'] + 0.5) * px_scale)
    send('warp', click_x, click_y)
    send('motion', click_x, click_y)
    frames(2)
    send('button_btn', click_x, click_y, True, 1)
    frames(2)
    send('button_btn', click_x, click_y, False, 1)
    frames(6)

    after_map_click = json.loads(lua(client, r'''
local scr = dfhack.gui.getCurViewscreen(true)
local r = df.global.world.world_data.region_map[scr.location.region_pos.x]:_displace(scr.location.region_pos.y)
print(require('json').encode({x = scr.location.region_pos.x, y = scr.location.region_pos.y, elev = r.elevation}))
'''))
    require(abs(after_map_click['x'] - land['land_x']) <= 2 and abs(after_map_click['y'] - land['land_y']) <= 2 and after_map_click['elev'] >= 100,
            f'World map click did not land on expected land tile: {after_map_click} vs {land}')

    ui = capture()
    click_visible(ui, 'm10_size_3x3', send, frames)
    embark_dims = json.loads(lua(client, r'''
local loc = dfhack.gui.getCurViewscreen(true).location
print(require('json').encode({
    w = loc.embark_pos_max.x - loc.embark_pos_min.x + 1,
    h = loc.embark_pos_max.y - loc.embark_pos_min.y + 1,
    min_x = loc.embark_pos_min.x, min_y = loc.embark_pos_min.y,
    max_x = loc.embark_pos_max.x, max_y = loc.embark_pos_max.y,
    rx = loc.region_pos.x, ry = loc.region_pos.y
}))
'''))
    require(embark_dims['w'] == 3 and embark_dims['h'] == 3, f'3x3 resize failed: {embark_dims}')
    require(
        embark_dims['min_x'] // 16 == embark_dims['rx'] and embark_dims['max_x'] // 16 == embark_dims['rx'] and
        embark_dims['min_y'] // 16 == embark_dims['ry'] and embark_dims['max_y'] // 16 == embark_dims['ry'],
        f'Global embark_pos_min/max misaligned with region_pos: {embark_dims}',
    )

    ui = capture()
    click_visible(ui, 'm10_site_confirm', send, frames)
    results['step_c_site_select'] = {'clicked_land': after_map_click, 'embark_dims': embark_dims, 'passed': True}

    # =====================================================================
    # STEP D: Modern SetupDwarfGame -> Custom Workbench -> Customize & Embark
    # =====================================================================
    wait_for(
        game, 'Modern SetupDwarfGame active',
        lambda: s if (s := status(client)).get('lifecycle_screen') == 'setup_dwarf_game' else None,
        timeout=45,
    )
    frames(6)
    ui = capture()
    click_visible(ui, 'm10_embark_custom', send, frames)
    init_sel = lua(client, 'print(tostring(dfhack.gui.getCurViewscreen(true).initial_selection))').strip()
    require(init_sel in ('0', 'false'), f'Failed to enter custom embark workbench: initial_selection={init_sel}')

    # D1: Rename Dwarf 0 to "Uristp10"
    ui = capture()
    lbl_first = next((v for v in ui['labels'] if v['key'] == 'm10_dwarf_first_lbl'), None)
    require(lbl_first is not None, 'Dwarf first name label not found')
    in_x = int(lbl_first['rect'][2] + 35)
    in_y = int((lbl_first['rect'][1] + lbl_first['rect'][3]) / 2)
    send('warp', in_x, in_y)
    send('motion', in_x, in_y)
    frames(2)
    send('button_btn', in_x, in_y, True, 1)
    frames(2)
    send('button_btn', in_x, in_y, False, 1)
    frames(3)
    key('a', 0x40)
    key('Backspace')
    send('text_utf8', 'Uristp10')
    frames(4)
    ui = capture()
    click_visible(ui, 'm10_save_dwarf_name', send, frames)
    d0_name = lua(client, 'print(dfhack.gui.getCurViewscreen(true).dwarf_info[0].name.first_name)').strip()
    require(d0_name == 'Uristp10', f'Dwarf 0 rename failed: {d0_name!r}')

    # D2: Adjust Dwarf 0 skill (+1 then -1 if picks > 0, else -1 then +1)
    sk_before = json.loads(lua(client, r'''
local d = dfhack.gui.getCurViewscreen(true).dwarf_info[0]
local sum = 0
for i = 0, #d.skilllevel - 1 do sum = sum + d.skilllevel[i] end
print(require('json').encode({picks = d.skill_picks_left, sum = sum}))
'''))
    first_btn, second_btn, exp_delta = ('btn_plus', 'btn_minus', 1) if sk_before['picks'] > 0 else ('btn_minus', 'btn_plus', -1)
    ui = capture()
    click_visible(ui, first_btn, send, frames)
    sk_mid = json.loads(lua(client, r'''
local d = dfhack.gui.getCurViewscreen(true).dwarf_info[0]
local sum = 0
for i = 0, #d.skilllevel - 1 do sum = sum + d.skilllevel[i] end
print(require('json').encode({picks = d.skill_picks_left, sum = sum}))
'''))
    require(sk_mid['picks'] == sk_before['picks'] - exp_delta and sk_mid['sum'] == sk_before['sum'] + exp_delta,
            f'Skill {first_btn} failed: {sk_before} -> {sk_mid}')
    ui = capture()
    click_visible(ui, second_btn, send, frames)
    sk_after = json.loads(lua(client, r'''
local d = dfhack.gui.getCurViewscreen(true).dwarf_info[0]
local sum = 0
for i = 0, #d.skilllevel - 1 do sum = sum + d.skilllevel[i] end
print(require('json').encode({picks = d.skill_picks_left, sum = sum}))
'''))
    require(sk_after['picks'] == sk_before['picks'] and sk_after['sum'] == sk_before['sum'],
            f'Skill {second_btn} failed: {sk_mid} -> {sk_after}')

    # D3: Supplies tab (-1 to free points, then +1)
    ui = capture()
    click_visible(ui, 'm10_tab_supplies', send, frames)
    sup_before = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for c = 0, #s.s_item - 1 do
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, total_stacks = total}))
'''))
    ui = capture()
    minus_btns = [v for v in ui['labels'] if v['key'] == 'btn_minus']
    for idx in range(min(10, len(minus_btns))):
        click_visible(ui, 'btn_minus', send, frames, index=idx)
        cur = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for c = 0, #s.s_item - 1 do
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, total_stacks = total}))
'''))
        if cur['total_stacks'] < sup_before['total_stacks']:
            click_visible(ui, 'btn_minus', send, frames, index=idx)
            click_visible(ui, 'btn_minus', send, frames, index=idx)
            break
    sup_after_dec = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for c = 0, #s.s_item - 1 do
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, total_stacks = total}))
'''))
    require(sup_after_dec['pts'] > sup_before['pts'] and sup_after_dec['total_stacks'] < sup_before['total_stacks'],
            f'Supply -1 failed: {sup_before} -> {sup_after_dec}')

    ui = capture()
    plus_btns = [v for v in ui['labels'] if v['key'] == 'btn_plus']
    sup_after_inc = sup_after_dec
    for idx in range(min(8, len(plus_btns))):
        click_visible(ui, 'btn_plus', send, frames, index=idx)
        sup_after_inc = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for c = 0, #s.s_item - 1 do
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, total_stacks = total}))
'''))
        if sup_after_inc['total_stacks'] > sup_after_dec['total_stacks']:
            break
    require(sup_after_inc['pts'] < sup_after_dec['pts'] and sup_after_inc['total_stacks'] == sup_after_dec['total_stacks'] + 1,
            f'Supply +1 failed: {sup_after_dec} -> {sup_after_inc}')

    # D3b: Supply catalog add new item (+1) and remove back to 0 (-1) with exact budget refund
    ui = capture()
    click_visible(ui, 'm10_sub_catalog', send, frames)
    cat_before = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local rows, total = 0, 0
for c = 0, #s.s_item - 1 do
    rows = rows + #s.s_item[c]
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, rows = rows, total_stacks = total}))
'''))
    ui = capture()
    cat_plus = [v for v in ui['labels'] if v['key'] == 'btn_plus']
    cat_bought_idx = -1
    cat_after_add = cat_before
    for idx in range(min(12, len(cat_plus))):
        click_visible(ui, 'btn_plus', send, frames, index=idx)
        cat_after_add = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local rows, total = 0, 0
for c = 0, #s.s_item - 1 do
    rows = rows + #s.s_item[c]
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, rows = rows, total_stacks = total}))
'''))
        if cat_after_add['rows'] == cat_before['rows'] + 1 and cat_after_add['total_stacks'] == cat_before['total_stacks'] + 1 and cat_after_add['pts'] < cat_before['pts']:
            cat_bought_idx = idx
            break
        if cat_after_add['total_stacks'] > cat_before['total_stacks']:
            ui = capture()
            click_visible(ui, 'btn_minus', send, frames, index=idx)
            ui = capture()
    require(cat_bought_idx >= 0, f'Catalog new-row 0->1 add failed: {cat_before} -> {cat_after_add}')
    ui = capture()
    click_visible(ui, 'btn_minus', send, frames, index=cat_bought_idx)
    cat_after_rm = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local rows, total = 0, 0
for c = 0, #s.s_item - 1 do
    rows = rows + #s.s_item[c]
    for _, it in ipairs(s.s_item[c]) do total = total + it:getStackSize() end
end
print(require('json').encode({pts = s.points_remaining, rows = rows, total_stacks = total}))
'''))
    require(
        cat_after_rm['total_stacks'] == cat_before['total_stacks'] and
        cat_after_rm['rows'] == cat_before['rows'] and
        cat_after_rm['pts'] == cat_before['pts'],
        f'Catalog remove-to-0 / exact refund failed: {cat_before} -> {cat_after_add} -> {cat_after_rm}',
    )

    # D4: Animals tab (+1 affordable animal)
    ui = capture()
    click_visible(ui, 'm10_tab_animals', send, frames)
    ani_before = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for i = 0, #s.chosen_pet_num - 1 do total = total + s.chosen_pet_num[i] end
print(require('json').encode({pts = s.points_remaining, pets = total}))
'''))
    ui = capture()
    plus_btns = [v for v in ui['labels'] if v['key'] == 'btn_plus']
    ani_after = ani_before
    for idx in range(min(10, len(plus_btns))):
        click_visible(ui, 'btn_plus', send, frames, index=idx)
        ani_after = json.loads(lua(client, r'''
local s = dfhack.gui.getCurViewscreen(true)
local total = 0
for i = 0, #s.chosen_pet_num - 1 do total = total + s.chosen_pet_num[i] end
print(require('json').encode({pts = s.points_remaining, pets = total}))
'''))
        if ani_after['pets'] > ani_before['pets']:
            break
    require(ani_after['pets'] == ani_before['pets'] + 1 and ani_after['pts'] < ani_before['pts'],
            f'Animal +1 failed: {ani_before} -> {ani_after}')

    results['step_d_embark_setup'] = {
        'dwarf0_name': d0_name,
        'skills': {'before': sk_before, 'mid': sk_mid, 'after': sk_after},
        'supplies': {'before': sup_before, 'after_dec': sup_after_dec, 'after_inc': sup_after_inc},
        'catalog_add_remove': {'before': cat_before, 'after_add': cat_after_add, 'after_rm': cat_after_rm},
        'animals': {'before': ani_before, 'after': ani_after},
        'passed': True,
    }

    # D5: Launch Custom Embark!
    ui = capture()
    click_visible(ui, 'm10_launch', send, frames)
    ui = capture()
    if any(v['key'] == 'm10_confirm_launch' for v in ui['labels']):
        click_visible(ui, 'm10_confirm_launch', send, frames)

    # =====================================================================
    # STEP E: Live Fortress Verification + < 500 us Idle Budget
    # =====================================================================
    fort_st = wait_for(
        game, 'Custom Embark Fortress loaded',
        lambda: s if (s := status(client)).get('map_loaded') and s.get('takeover_scope') == 'fortress' and s.get('citizens') == 7 else None,
        timeout=90,
    )
    lua(client, 'require("gui").simulateInput(dfhack.gui.getCurViewscreen(true),"LEAVESCREEN")')
    frames(10)
    lua(client, 'df.global.pause_state = true')
    frames(10)

    fort_check = json.loads(lua(client, r'''
local w = df.global.world
local site = df.world_site.find(df.global.plotinfo.site_id)
local found_urist = false
for _, u in ipairs(w.units.active) do
    if u and dfhack.units.isCitizen(u) and string.lower(u.name.first_name) == 'uristp10' then
        found_urist = true
        break
    end
end
print(require('json').encode({
    found_urist = found_urist,
    map_x = w.map.x_count, map_y = w.map.y_count,
    site_x = site and site.pos.x or -1, site_y = site and site.pos.y or -1
}))
'''))
    require(fort_check['found_urist'], f'Custom renamed dwarf Uristp10 not found: {fort_check}')
    require(fort_check['map_x'] == 144 and fort_check['map_y'] == 144, f'3x3 embark map mismatch: {fort_check}')
    require(fort_check['site_x'] == embark_dims['rx'] and fort_check['site_y'] == embark_dims['ry'],
            f'Fortress landed at wrong world region: {fort_check} vs {embark_dims}')
    require(fort_st.get('lifecycle_screen') == 'none', f'Lifecycle leaked into fortress mode: {fort_st}')

    idle_samples = []
    for _ in range(20):
        frames(3)
        idle_samples.append(status(client)['last_snapshot_us'])
    idle_median = statistics.median(idle_samples)
    require(idle_median < 500.0, f'Idle fortress snapshot median exceeded 500 us: {idle_median}')
    results['step_e_live_fortress'] = {
        'fort_check': fort_check,
        'idle_median_us': idle_median,
        'idle_samples': idle_samples,
        'passed': True,
    }

    # =====================================================================
    # STEP F: Modern ESC Save & Return to Title -> Modern Title Continue Load
    # =====================================================================
    save_dir = runtime / 'save'
    sav_before = sorted(str(p.relative_to(save_dir)) for p in save_dir.rglob('*.sav') if p.is_file())
    key('Escape')
    frames(4)
    ui = capture()
    btn_save = click_visible(ui, 'save_title', send, frames, window_prefix='##ModernUiSystemMenu')
    st_after_click = status(client)
    results['step_f_diag'] = {
        'sav_before': sav_before,
        'btn_save': btn_save,
        'saving_after_click': st_after_click.get('saving_in_progress'),
        'autosave_req': lua(client, 'print(tostring(df.global.plotinfo.main.autosave_request), df.global.plotinfo.main.autosave_timer)').strip(),
    }
    def check_back_title():
        frames(4)
        s = status(client)
        if s.get('takeover_scope') == 'lifecycle' and s.get('lifecycle_screen') == 'title':
            return s
        return None
    try:
        back_title = wait_for(
            game, 'Returned to Modern Title after Save',
            check_back_title,
            timeout=60,
        )
    except Exception:
        results['step_f_diag']['sav_after'] = sorted(str(p.relative_to(save_dir)) for p in save_dir.rglob('*.sav') if p.is_file())
        results['step_f_diag']['autosave_end'] = lua(client, 'print(tostring(df.global.plotinfo.main.autosave_request), df.global.plotinfo.main.autosave_timer, tostring(df.global.pause_state))').strip()
        raise
    frames(6)
    ui = capture()
    if not any(v['key'] == 'm10_load_save' for v in ui['labels']):
        click_visible(ui, 'm10_continue', send, frames)
        ui = capture()
    click_visible(ui, 'm10_load_save', send, frames)

    reloaded_st = wait_for(
        game, 'Reloaded Fortress from Modern Title',
        lambda: s if (s := status(client)).get('map_loaded') and s.get('takeover_scope') == 'fortress' and s.get('citizens') == 7 else None,
        timeout=90,
    )
    frames(10)
    lua(client, 'df.global.pause_state = true')
    frames(6)
    reload_check = json.loads(lua(client, r'''
local w = df.global.world
local site = df.world_site.find(df.global.plotinfo.site_id)
local found_urist = false
for _, u in ipairs(w.units.active) do
    if u and dfhack.units.isCitizen(u) and string.lower(u.name.first_name) == 'uristp10' then
        found_urist = true
        break
    end
end
print(require('json').encode({
    found_urist = found_urist,
    map_x = w.map.x_count, map_y = w.map.y_count,
    site_x = site and site.pos.x or -1, site_y = site and site.pos.y or -1
}))
'''))
    require(
        reload_check['found_urist'] and reload_check['map_x'] == 144 and reload_check['map_y'] == 144 and
        reload_check['site_x'] == embark_dims['rx'] and reload_check['site_y'] == embark_dims['ry'],
        f'Reloaded fort lost custom embark state: {reload_check} vs {embark_dims}',
    )
    results['step_f_save_continue_reload'] = {
        'returned_title': back_title['lifecycle_screen'],
        'reloaded_scope': reloaded_st['takeover_scope'],
        'reload_check': reload_check,
        'passed': True,
    }

    # =====================================================================
    # STEP G: Multi-Resolution/Scale Matrix (16 combos) + Stability Soak
    # =====================================================================
    matrix = []
    for w, h in [(1280, 800), (1920, 1080), (2560, 1440), (3840, 2160)]:
        for sc in (0.85, 1.0, 1.5, 2.0):
            send('resize', w, h, w, h)
            rpc(client, 'chronicle-ui', ['scale', str(sc)])
            frames(10)
            ui = capture()
            require(ui['window'] == [w, h] and ui['display'] == [w, h], f'Resize mismatch: {ui["window"]} {ui["display"]}')
            top = next((win for win in ui['windows'] if win['name'] == '##ModernUiTopBar'), None)
            require(top is not None and top['rect'][2] <= w + 1 and top['rect'][3] > 10, f'TopBar invalid at {w}x{h}@{sc}: {top}')
            pixels = json.loads(lua(client, 'print(phase10_input("capture_read"))'))
            require(pixels['read_code'] == 0 and pixels['distinct_colors'] > 5, f'Framebuffer read failed at {w}x{h}@{sc}')
            matrix.append({'window': [w, h], 'scale': sc, 'distinct_colors': pixels['distinct_colors'], 'passed': True})
    rpc(client, 'chronicle-ui', ['scale', '1.0'])
    send('resize', 1280, 800, 1280, 800)
    frames(10)
    results['resolution_scale_matrix'] = {'count': len(matrix), 'entries': matrix, 'passed': len(matrix) == 16}

    lua(client, 'df.global.pause_state = false')
    frames(15)
    soak_samples = []
    soak_start = time.monotonic()
    for r in range(8):
        rpc(client, 'chronicle-ui', ['theme', 'parchment' if r % 2 else 'warm'])
        key('1', 0x40); frames(4); key('1', 0x40); frames(3)
        key('2', 0x40); frames(4); key('2', 0x40); frames(3)
        key('3', 0x40); frames(4); key('3', 0x40); frames(3)
        st = status(client)
        mem = read_mem()
        soak_samples.append({
            'round': r,
            'elapsed_s': round(time.monotonic() - soak_start, 2),
            'snapshot_us': st['last_snapshot_us'],
            'render_us': st['last_render_us'],
            **mem,
        })
        time.sleep(1.5)
    lua(client, 'df.global.pause_state = true')
    frames(4)
    soak_median_us = statistics.median(s['snapshot_us'] for s in soak_samples)
    rss_tail_growth = soak_samples[-1]['VmRSS'] - soak_samples[2]['VmRSS']
    require(soak_median_us < 500.0, f'Soak snapshot median exceeded 500 us: {soak_median_us}')
    require(rss_tail_growth <= 24576, f'Excessive RSS tail growth during soak: {rss_tail_growth} KiB')
    results['stability_soak'] = {
        'rounds': len(soak_samples),
        'median_snapshot_us': soak_median_us,
        'rss_tail_growth_kib': rss_tail_growth,
        'samples': soak_samples,
        'passed': True,
    }

    send('capture_stop')
    wait_for(game, 'Capture probe detached cleanly', lambda: send('capture_stopped').strip() == 'true', 15)


def run_case(results, work, unit):
    results['hanzi_pinyin_audit'] = audit_hanzi_pinyin()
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
    defines = ''.join('#define PHASE10_' + k + ' ' + v + '\n' for k, v in zip(('FRONTEND_ADDRESS', 'IMPL_OFFSET', 'CONTEXT_OFFSET'), offsets))
    source = work / 'input.cpp'
    library = work / 'phase10_input.so'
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
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase10-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P10_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P10_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P10_WORK/game.exit"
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
        'WAYLAND_DISPLAY=phase10-private', 'QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH=' + str(work / 'asound.conf'),
        'SteamAppId=975370', 'DFHACK_DISABLE_CONSOLE=1', 'DFHACK_PORT=' + str(port), 'P10_WORK=' + str(work),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland',
        '--no-lockscreen', '--no-global-shortcuts', '--no-kactivities',
        '--width', '3840', '--height', '2160', '--socket', 'phase10-private',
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
            lua(client, f'phase10_input=assert(package.loadlib({json.dumps(str(library))},"phase10_e2e_input"));phase10_input("window_id");phase10_input("focus");phase10_input("capture_arm")')
            try:
                exercise_phase10(client, game, runtime, results)
            except Exception:
                try:
                    results['debug_on_error'] = {
                        'status': status(client),
                        'lua_state': lua(client, r'''
local scr = dfhack.gui.getCurViewscreen(true)
local g = df.global.gps
local ini = df.global.init.display
print(require('json').encode({
    focus = dfhack.gui.getCurFocus(true),
    screen = tostring(scr),
    dimx = g.dimx, dimy = g.dimy,
    grid_x = ini.grid_x, grid_y = ini.grid_y,
    opts_open = df.global.game.main_interface.options.open,
    settings_open = df.global.game.main_interface.settings.open,
}))
'''),
                    }
                except Exception as diag_err:
                    results['debug_on_error'] = {'diag_error': repr(diag_err)}
                raise
            finally:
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
        with tempfile.TemporaryDirectory(prefix='phase10-e2e-', dir='/tmp') as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase10-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        apps_after = p1.snapshot(p1.STEAM / 'steamapps')
        changed = sorted(k for k in apps_before.keys() | apps_after.keys() if apps_before.get(k) != apps_after.get(k))
        results['steam_changed_paths'] = changed
        results['steam_changed_count'] = len(changed)
        results['remaining_dwarfort_processes'] = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True).stdout.splitlines()
        results['remaining_compositor_processes'] = subprocess.run(['pgrep', '-af', 'kwin_wayland.*phase10-private'], capture_output=True, text=True).stdout.splitlines()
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
    require(results['success'], 'Phase 10 E2E integrity check failed')


if __name__ == '__main__':
    main()
