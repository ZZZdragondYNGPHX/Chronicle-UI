#!/usr/bin/env python3
"""Phase 2 real SDL/work-detail/save-reload verification in a disposable sandbox.

Reuses Phase 1's read-only installation, pocket world and RPC/input helpers.
No installed Steam file is writable. All probes, saves and fixture citizens are
removed with the sandbox. This proves synthetic SDL software-rendered behavior,
not physical input or GPU performance. Run after the normal CMake build.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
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
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT / 'tests/phase2_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for = p1.advance, p1.wait_for

# The input module only queues SDL events. Framebuffer capture and mouse warp
# execute in its render-thread interposer, never in RPC's CoreSuspender.
INPUT_MODULE = p1.INPUT_MODULE.replace('phase1', 'phase2')
INPUT_MODULE = INPUT_MODULE.replace(
    '} else if (!std::strcmp(kind, "motion")) {',
    '''} else if (!std::strcmp(kind, "wheel")) {
        e.type=SDL_MOUSEWHEEL;e.wheel.windowID=window_id;
        e.wheel.y=luaL_checkinteger(L,2);e.wheel.preciseY=e.wheel.y;
    } else if (!std::strcmp(kind, "motion")) {''')
DOWNSTREAM_MODULE = p1.DOWNSTREAM_MODULE.replace('phase1', 'phase2')


def native_state(client):
    return json.loads(lua(client, '''
local s=dfhack.gui.getCurViewscreen(true)
local r={screen=tostring(s._type),focus=dfhack.gui.getCurFocus()[1] or ''}
if df.viewscreen_titlest:is_instance(s) then r.mode=s.mode;r.selected=s.selected;r.proceed=s.game_start_proceed;r.selected_r=s.selected_r end
print(require('json').encode(r))
'''))


def embark(client, game, results):
    lua(client, '''
function phase2_native_click(x,y)
    local g=df.global.gps;g.precise_mouse_x=x;g.precise_mouse_y=y
    g.mouse_x=math.floor(x/8);g.mouse_y=math.floor(y/12)
    require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'_MOUSE_L')
end
''')
    def click(x, y):
        lua(client, f'phase2_native_click({x},{y})')
        advance(client, game, count=8)
        results.setdefault('navigation',[]).append(native_state(client))
        print('navigation',x,y,results['navigation'][-1],flush=True)
    click(630, 442);click(630, 442)
    wait_for(game, 'Choose game type', lambda: 'choose_game_type' in native_state(client)['focus'], 30)
    click(630, 286)
    wait_for(game, 'Choose embark site', lambda: 'choose_start_site' in native_state(client)['focus'], 30)
    click(630, 286);click(630, 400);click(910, 766);click(630, 400);click(60, 58)
    wait_for(game, 'Embark equipment', lambda: 'setupdwarfgame' in native_state(client)['screen'], 30)
    click(90, 214)
    wait_for(game, 'Fortress map loaded', lambda: status(client)['map_loaded'], 75)
    lua(client, 'require("gui").simulateInput(dfhack.gui.getCurViewscreen(true),"LEAVESCREEN");df.global.pause_state=true')
    advance(client, game, count=20)
    click(640,514)  # Native arrival popup's Okay button.
    results['embark_status'] = status(client)
    require(results['embark_status']['in_dwarfmode_default'], 'Arrival screen not dismissed')


def populate(client):
    return json.loads(lua(client, '''
local p=df.global.plotinfo;local w=df.global.world
local citizens={};for _,u in ipairs(w.units.active) do if dfhack.units.isCitizen(u) then table.insert(citizens,u) end end
local pos=copyall(citizens[1].pos)
local created={}
for i=1,250-#citizens do
    local u=assert(dfhack.units.create(citizens[1].race,citizens[1].caste))
    u.pos:assign(pos);u.birth_year=df.global.cur_year-30;u.birth_time=0
    u.profession=df.profession.STANDARD;u.profession2=df.profession.STANDARD
    u.flags1.inactive=false;w.units.active:insert('#',u)
    dfhack.units.makeown(u)
    assert(dfhack.units.isCitizen(u),'Native makeown did not assign citizenship')
    local soul=assert(u.status.current_soul)
    soul.skills:insert('#',{new=df.unit_skill,id=df.job_skill.CARPENTRY,rating=i%16})
    soul.skills:insert('#',{new=df.unit_skill,id=df.job_skill.MASONRY,rating=(i+5)%16})
    table.insert(created,u);table.insert(citizens,u)
end
table.sort(citizens,function(a,b) return a.id<b.id end)
local ids={};local souls=0
for _,d in ipairs(p.labor_info.work_details) do if d.name=='Miners' then d.assigned_units:resize(0) end end
for i,u in ipairs(citizens) do
    u.profession=df.profession.STANDARD;u.profession2=df.profession.STANDARD
    u.flags4.only_do_assigned_jobs=false
    local n=dfhack.units.getVisibleName(u);n.first_name=string.format('Phase2%04d',i);n.nickname=''
    for j=0,6 do n.words[j]=-1 end;n.has_name=true
    if u.status.current_soul then
        souls=souls+1
        for _,s in ipairs(u.status.current_soul.skills) do s.rating=(i+s.id)%16 end
    end
    assert(dfhack.units.isCitizen(u) and dfhack.units.isOwnCiv(u) and dfhack.units.isOwnGroup(u))
    assert(df.profession.attrs[u.profession].can_assign_labor and not dfhack.units.isChild(u) and not dfhack.units.isBaby(u))
    dfhack.units.setAutomaticProfessions(u);table.insert(ids,u.id)
end
phase2_ids=ids;df.global.pause_state=true
print(require('json').encode({count=#ids,active_souls=souls,ids=ids,created=#created}))
'''))


# This captures every active citizen, all valid labor bits, and every work detail
# (including assignments and flags). Persistence comparisons are exact, rather
# than just checking that the explicitly toggled bits still exist.
STATE_LUA = '''
local r={citizens={},work_details={}}
for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) then
    local labors={};for id=0,93 do if id~=76 and id<83 then table.insert(labors,u.status.labors[id]) end end
    local occupations={};for _,o in ipairs(u.occupations) do
        table.insert(occupations,{id=o.id,type=o.type,unit_id=o.unit_id})
    end
    table.insert(r.citizens,{id=u.id,mine=u.status.labors.MINE,carpenter=u.status.labors.CARPENTER,
        haul=u.status.labors.HAUL_REFUSE,only_assigned=u.flags4.only_do_assigned_jobs,labors=labors,occupations=occupations})
end end
table.sort(r.citizens,function(a,b) return a.id<b.id end)
for _,d in ipairs(df.global.plotinfo.labor_info.work_details) do
    local allowed={};for id=0,93 do if d.allowed_labors[id] then table.insert(allowed,df.unit_labor[id]) end end
    local assigned={};for _,id in ipairs(d.assigned_units) do table.insert(assigned,id) end
    table.insert(r.work_details,{name=d.name,icon=d.icon,mode=d.flags.mode,no_modify=d.flags.no_modify,
        cannot_be_everybody=d.flags.cannot_be_everybody,allowed=allowed,assigned=assigned})
end
print(require('json').encode(r))
'''


def memory(client):
    return json.loads(lua(client, STATE_LUA))


def recompute(client):
    lua(client, 'for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) then dfhack.units.setAutomaticProfessions(u) end end')


def detail(state, name):
    return next(d for d in state['work_details'] if d['name'] == name)


def measure_collect(client, game):
    samples = []
    for _ in range(4):
        old = status(client)['labor_generation']
        # Periodic collection advances even while paused; require a new generation.
        sample = wait_for(game, 'Fresh periodic labor snapshot',
                          lambda: s if (s := status(client))['labor_generation'] > old else None)
        require(sample['assignable_adults'] >= 250, str(sample))
        require(0 < sample['last_labor_collect_us'] < 500, str(sample))
        samples.append({k: sample[k] for k in ('labor_generation', 'assignable_adults', 'last_labor_collect_us', 'last_snapshot_us')})
    return samples


def exercise(client, game, runtime, results):
    def send(kind, *args):
        lua(client, f'phase2_input({json.dumps(kind)}'+''.join(','+json.dumps(x) for x in args)+')')
    def move(x, y):
        send('warp', x, y);send('motion', x, y);advance(client, game, count=3)
    def click(x, y):
        move(x, y);send('button', x, y, True);advance(client, game, count=3)
        send('button', x, y, False);advance(client, game, count=5)
    def brush(x, y, n):
        move(x, y);send('button', x, y, True);advance(client, game, count=3)
        for row in range(1, n): move(x, y+30*row)
        send('button', x, y+30*(n-1), False);advance(client, game, count=6)
    def capture(label):
        advance(client, game, count=3)
        results['last_input_stage'] = label
        print('input',label,flush=True)
    def key(name):
        send('key', name, True);advance(client, game, count=3)
        send('key', name, False);advance(client, game, count=4)
    def refresh():
        old=status(client)['labor_generation']
        wait_for(game,'Fresh labor fixture snapshot',lambda:status(client)['labor_generation']>old)
        advance(client,game,count=3)
    def citizen(state, unit_id):
        return next(u for u in state['citizens'] if u['id']==unit_id)
    def clear_carpenter_fixtures():
        lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
for i=#ds-1,0,-1 do local d=ds[i]
    if d.name=='chronicle-ui:CARPENTER' or d.name=='chronicle-ui:MASON' or d.name=='custom:chronicle-ui:MASON'
        or d.name=='auto:AuditStone' or d.name=='CustomMasons' then
        ds:erase(i);d:delete()
    end
end
''')
        recompute(client);refresh()
    def downstream():
        path=runtime/'phase2-downstream.jsonl'
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []
    initial=memory(client);miners=detail(initial,'Miners');haulers=detail(initial,'Haulers')
    require(miners['cannot_be_everybody'] and miners['mode']==3, str(miners))
    require(haulers['no_modify'] and len(haulers['allowed'])==11, str(haulers))
    ids=[u['id'] for u in initial['citizens']]
    # Exact deterministic 1280x800, scale 1.0 Noto CJK layout.
    click(570, 18);advance(client, game, count=15);capture('View 1 open')
    results['view1_render'] = {k: status(client)[k] for k in ('assignable_adults','last_render_us','rendered_frames')}
    brush(445, 203, 3);capture('Miners brush')
    state=memory(client);assigned=detail(state,'Miners')['assigned']
    require(assigned==sorted(set(assigned)) and assigned==ids[:3], f'Miners brush missed {ids[:3]}: {assigned}')
    require(all(u['mine'] for u in state['citizens'][:3]), 'MINE bits did not follow membership')
    results['miners_brush']={'unit_ids':ids[:3],'assigned':assigned,'passed':True}
    click(445, 172)
    require(detail(memory(client),'Miners')['mode']==2,'Miners must cycle to Nobody, never Everybody')
    click(445, 172)
    require(detail(memory(client),'Miners')['mode']==3,'Miners must cycle back to OnlySelected')
    results['cannot_be_everybody']={'modes':[3,2,3],'passed':True}
    click(135, 97);advance(client, game, count=15);capture('View 2 open')
    results['view2_render'] = {k: status(client)[k] for k in ('assignable_adults','last_render_us','rendered_frames')}
    click(175, 125);capture('Woodworking category')
    # Reusing a managed multi-labor name must preserve siblings and resolve a
    # colliding multi-labor sibling name without losing its custom remainder.
    lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
local d=df.work_detail:new();d.name='chronicle-ui:CARPENTER';d.flags.mode=df.work_detail_mode.OnlySelectedDoesThis
d.allowed_labors.CARPENTER=true;d.allowed_labors.MASON=true;d.allowed_labors.STONECUTTER=true
d.assigned_units:insert('#',phase2_ids[1]);d.assigned_units:insert('#',phase2_ids[2]);ds:insert('#',d)
for _,b in ipairs(ds) do if b.name=='Stonecutters' then
    assert(b.flags.no_modify and b.allowed_labors.STONECUTTER)
    local count=0;for _,on in ipairs(b.allowed_labors) do if on then count=count+1 end end
    assert(count==1);phase2_stonecutters_mode=b.flags.mode
    phase2_stonecutters_assigned={};for _,id in ipairs(b.assigned_units) do table.insert(phase2_stonecutters_assigned,id) end
    b.flags.mode=df.work_detail_mode.OnlySelectedDoesThis;b.assigned_units:resize(0)
end end
local stone=df.work_detail:new();stone.name='chronicle-ui:STONECUTTER'
stone.flags.mode=df.work_detail_mode.OnlySelectedDoesThis;stone.allowed_labors.STONECUTTER=true
stone.assigned_units:insert('#',phase2_ids[7]);ds:insert('#',stone)
local s=df.work_detail:new();s.name='chronicle-ui:MASON';s.flags.mode=df.work_detail_mode.OnlySelectedDoesThis
s.allowed_labors.MASON=true;s.allowed_labors.BOWYER=true
s.assigned_units:insert('#',phase2_ids[2]);ds:insert('#',s)
for _,fixture in ipairs({{'auto:AuditStone',phase2_ids[6]},{'CustomMasons',phase2_ids[7]}}) do
    local d=df.work_detail:new();d.name=fixture[1];d.flags.mode=df.work_detail_mode.OnlySelectedDoesThis
    d.allowed_labors.MASON=true;d.assigned_units:insert('#',fixture[2]);ds:insert('#',d)
end
''')
    recompute(client);refresh();before_multi=memory(client)
    require(all(citizen(before_multi,unit_id)['labors'][15] for unit_id in (ids[0],ids[1],ids[5],ids[6]))
            and not citizen(before_multi,ids[7])['labors'][15],'MASON revocation fixture coverage incorrect')
    # The auto: fixture adds the 28-pixel warning banner above the table.
    brush(510,243,1);capture('Multi-labor CARPENTER preservation')
    multi=memory(client);peer=citizen(multi,ids[1])
    require(not citizen(multi,ids[0])['carpenter'] and peer['carpenter'] and peer['labors'][15],
            'Managed CARPENTER split lost peer CARPENTER or MASON')
    require(all(a['labors'][15]==b['labors'][15] and a['labors'][59]==b['labors'][59]
                for a,b in zip(before_multi['citizens'],multi['citizens'])),'Sibling split changed MASON/BOWYER coverage')
    require(sum(d['name']=='chronicle-ui:MASON' for d in multi['work_details'])==1,'Duplicate managed MASON name')
    require(detail(multi,'chronicle-ui:MASON')['assigned']==ids[:2],'Managed MASON copied independent grants')
    require(detail(multi,'custom:chronicle-ui:MASON')['allowed']==['BOWYER'],'Custom sibling remainder lost')
    for name in ('auto:AuditStone','CustomMasons'):
        require(detail(multi,name)==detail(before_multi,name),f'Sibling split changed independent detail {name}')
    require(detail(multi,'Stonecutters')['assigned']==ids[:2],'Builtin Stonecutters copied independent grant')
    require(citizen(multi,ids[6])['labors'][12],'Independent STONECUTTER grant lost before revocation')
    lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
for i=#ds-1,0,-1 do local d=ds[i]
    if d.name=='chronicle-ui:STONECUTTER' then d.assigned_units:resize(0);ds:erase(i);d:delete() end
end
for _,d in ipairs(df.global.plotinfo.labor_info.work_details) do
    if d.name=='auto:AuditStone' or d.name=='CustomMasons' then d.assigned_units:resize(0) end
end
''')
    recompute(client);revoked=memory(client)
    require(all(not citizen(revoked,unit_id)['labors'][15] for unit_id in (ids[5],ids[6])),
            'Independent MASON grant revocation was retained by managed sibling')
    require(all(citizen(revoked,unit_id)['labors'][15] for unit_id in ids[:2]),'Revocation lost preserved MASON members')
    require(not citizen(revoked,ids[6])['labors'][12],'Builtin retained revoked independent STONECUTTER grant')
    require(all(citizen(revoked,unit_id)['labors'][12] for unit_id in ids[:2]),'Builtin lost preserved STONECUTTER members')
    results['builtin_sibling_revocation']={'builtin_assigned':detail(multi,'Stonecutters')['assigned'],
        'revoked_id':ids[6],'revoked_stonecutter':citizen(revoked,ids[6])['labors'][12],
        'preserved_stonecutter':[citizen(revoked,unit_id)['labors'][12] for unit_id in ids[:2]],'passed':True}
    lua(client, '''
for _,d in ipairs(df.global.plotinfo.labor_info.work_details) do if d.name=='Stonecutters' then
    d.flags.mode=phase2_stonecutters_mode;d.assigned_units:resize(0)
    for _,id in ipairs(phase2_stonecutters_assigned) do d.assigned_units:insert('#',id) end
end end
''')
    results['multi_labor_preservation']={'target_id':ids[0],'peer_id':ids[1],'peer_carpenter':peer['carpenter'],
        'peer_mason':peer['labors'][15],'managed_mason_name_count':1,'managed_mason_assigned':detail(multi,'chronicle-ui:MASON')['assigned'],
        'custom_remainder':detail(multi,'custom:chronicle-ui:MASON'),'independent_details_unchanged':True,
        'revoked_ids':[ids[5],ids[6]],'revoked_mason':[citizen(revoked,unit_id)['labors'][15] for unit_id in (ids[5],ids[6])],
        'preserved_mason':[citizen(revoked,unit_id)['labors'][15] for unit_id in ids[:2]],'passed':True}
    clear_carpenter_fixtures()
    lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
for i=1,2 do local d=df.work_detail:new();d.name='chronicle-ui:CARPENTER'
    d.flags.mode=df.work_detail_mode.NobodyDoesThis;d.allowed_labors.CARPENTER=true;d.allowed_labors.MASON=true
    ds:insert('#',d)
end
''')
    recompute(client);refresh();brush(510,215,1);capture('Nobody duplicate-name preservation')
    nobody=memory(client);sibling=detail(nobody,'chronicle-ui:MASON')
    require(citizen(nobody,ids[0])['carpenter'],'CARPENTER enable failed for Nobody fixture')
    require(all(not u['labors'][15] for u in nobody['citizens']),'Nobody sibling MASON suppression was lost')
    require(sibling['mode']==2 and not sibling['assigned'],'Empty sibling must remain suppressed')
    require(sum(d['name']=='chronicle-ui:CARPENTER' for d in nobody['work_details'])==1,'Duplicate target name survived')
    recompute(client);require(memory(client)==nobody,'Nobody suppression changed on recompute')
    results['nobody_duplicate_preservation']={'mason_detail':sibling,'managed_carpenter_name_count':1,'passed':True}
    clear_carpenter_fixtures()
    brush(510, 215, 3);capture('CARPENTER brush')
    state=memory(client);carpenter=detail(state,'chronicle-ui:CARPENTER')
    require(carpenter['mode']==3,'CARPENTER detail is not OnlySelected')
    require(all(not u['carpenter'] for u in state['citizens'][:3]) and all(u['carpenter'] for u in state['citizens'][3:]),'CARPENTER brush affected wrong citizens')
    results['carpenter_brush']={'unit_ids':ids[:3],'detail':carpenter,'passed':True}
    click(500, 125);capture('Hauling category')
    # HAUL_REFUSE is the fifth Hauling labor after HAUL_STONE/WOOD/BODY/FOOD.
    brush(735, 215, 1);capture('HAUL_REFUSE brush')
    state=memory(client);split=detail(state,'Haulers')
    require(split['no_modify'] and split['allowed']==haulers['allowed'] and split['mode']==2, str(split))
    require(not state['citizens'][0]['haul'] and all(u['haul'] for u in state['citizens'][1:]), 'HAUL_REFUSE disable not isolated to target')
    # Eleven builtin hauling columns are expanded to single-labor details. Their
    # generalist coverage must survive for each sibling labor on all citizens.
    sibling_check=json.loads(lua(client, '''
local r={};for _,u in ipairs(df.global.world.units.active) do if dfhack.units.isCitizen(u) then
for _,d in ipairs(df.global.plotinfo.labor_info.work_details) do if d.name=='Haulers' then
for id=0,93 do if d.allowed_labors[id] and id~=df.unit_labor.HAUL_REFUSE then assert(u.status.labors[id]) end end
end end end end
print(require('json').encode({passed=true}))
'''))
    results['haulers_split']={'original':haulers,'after':split,'target_id':ids[0],'sibling_labors':sibling_check,'passed':True}
    sibling_names=['chronicle-ui:'+name for name in haulers['allowed'] if name!='HAUL_REFUSE']
    require(len(sibling_names)==10 and all(detail(state,name)['mode']==1 for name in sibling_names),
            'Untouched hauling siblings must retain Everybody mode for future citizens')
    migrant=json.loads(lua(client, '''
local first=df.unit.find(phase2_ids[1]);local w=df.global.world
local u=assert(dfhack.units.create(first.race,first.caste));u.pos:assign(first.pos)
u.birth_year=df.global.cur_year-30;u.birth_time=0;u.profession=df.profession.STANDARD;u.profession2=df.profession.STANDARD
u.flags1.inactive=false;w.units.active:insert('#',u);dfhack.units.makeown(u);u.flags4.only_do_assigned_jobs=false
local n=dfhack.units.getVisibleName(u);n.first_name='Phase2251';n.nickname='';for j=0,6 do n.words[j]=-1 end;n.has_name=true
assert(dfhack.units.isCitizen(u) and not dfhack.units.isChild(u) and not dfhack.units.isBaby(u))
dfhack.units.setAutomaticProfessions(u)
local untouched={}
for _,d in ipairs(df.global.plotinfo.labor_info.work_details) do if d.name=='Haulers' then
    for id=0,93 do if d.allowed_labors[id] and id~=df.unit_labor.HAUL_REFUSE then
        assert(u.status.labors[id],df.unit_labor[id]);untouched[df.unit_labor[id]]=u.status.labors[id]
    end end
end end
print(require('json').encode({id=u.id,untouched=untouched,haul_refuse=u.status.labors.HAUL_REFUSE}))
'''))
    require(len(memory(client)['citizens'])==251 and len(migrant['untouched'])==10 and
            all(migrant['untouched'].values()) and not migrant['haul_refuse'],'251st migrant did not inherit hauling policy')
    results['new_migrant']={'citizens':251,'sibling_modes':{name:detail(state,name)['mode'] for name in sibling_names},**migrant,'passed':True}
    lua(client, '''
local d=df.work_detail:new();d.name='auto:TestMasonry';d.flags.mode=df.work_detail_mode.OnlySelectedDoesThis
d.allowed_labors.MASON=true;d.assigned_units:insert('#',phase2_ids[4]);df.global.plotinfo.labor_info.work_details:insert('#',d)
''')
    # The auto: warning adds 28 logical pixels above both the tabs and table.
    recompute(client);refresh();click(95,153);capture('auto MASON category')
    before_auto=memory(client);require(citizen(before_auto,ids[3])['labors'][15],'auto fixture did not enable MASON')
    # Mining/stone columns: MINE, STONECUTTER, STONE_CARVER, ENGRAVER, MASON.
    brush(725,333,1);capture('auto MASON lock')
    locked=memory(client)
    auto_changes={'citizens':[
        {'id':b['id'],'changed_labor_indices':[i for i,(x,y) in enumerate(zip(a['labors'],b['labors'])) if x!=y]}
        for a,b in zip(before_auto['citizens'],locked['citizens']) if a!=b],
        'detail_names_after':[d['name'] for d in locked['work_details']],
        'work_details_unchanged':before_auto['work_details']==locked['work_details']}
    require(locked==before_auto and not any(d['name']=='chronicle-ui:MASON' for d in locked['work_details']),
            'View 2 auto: MASON click changed labor or created a managed detail: '+json.dumps(auto_changes))
    results['auto_expert_lock']={'unit_id':ids[3],'mason_before':True,'mason_after':citizen(locked,ids[3])['labors'][15],
        'managed_mason_created':False,'exact_state_unchanged':True,'passed':True}
    lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
for i=#ds-1,0,-1 do if ds[i].name=='auto:TestMasonry' then local d=ds[i];ds:erase(i);d:delete() end end
''')
    recompute(client);refresh()
    # Positive control: the same MASON cell becomes editable after auto: removal.
    brush(725,305,1)
    require(not citizen(memory(client),ids[3])['labors'][15],'Unlocked MASON positive control did not toggle')
    brush(725,305,1)
    require(citizen(memory(client),ids[3])['labors'][15],'Unlocked MASON positive control did not restore')
    results['auto_expert_lock']['unlocked_control_passed']=True
    lua(client, '''
local ds=df.global.plotinfo.labor_info.work_details
for i=#ds-1,0,-1 do if ds[i].name=='chronicle-ui:MASON' then local d=ds[i];ds:erase(i);d:delete() end end
local u=df.unit.find(phase2_ids[5]);local o=df.occupation:new()
o.id=df.global.occupation_next_id;df.global.occupation_next_id=o.id+1
o.type=df.occupation_type.SURGEON;o.unit_id=u.id;o.histfig_id=u.hist_figure_id
o.site_id=df.global.plotinfo.site_id;o.group_id=df.global.plotinfo.group_id
df.global.world.occupations.all:insert('#',o);u.occupations:insert('#',o)
assert(df.occupation.find(o.id)==o)
-- DIAGNOSE is not enabled for generalists by default. Give this surgeon an
-- explicit diagnosis assignment so the unlocked-cell probe tests disabling it.
local d=df.work_detail:new();d.name='chronicle-ui:DIAGNOSE';d.flags.mode=df.work_detail_mode.OnlySelectedDoesThis
d.allowed_labors.DIAGNOSE=true;d.assigned_units:insert('#',u.id);ds:insert('#',d)
dfhack.units.setAutomaticProfessions(u)
''')
    # Noto CJK Medium's actual FreeType metrics put Healthcare at x=238..294.
    recompute(client);refresh();click(266,125);capture('SURGEON healthcare category')
    before_surgeon=memory(client)
    require(citizen(before_surgeon,ids[4])['labors'][19] and citizen(before_surgeon,ids[4])['labors'][18],
            'SURGEON fixture must begin with SURGERY and DIAGNOSE active: '+json.dumps(citizen(before_surgeon,ids[4])))
    brush(510,335,1);capture('SURGEON SURGERY lock')
    surgery_state=memory(client)
    surgery_changes={'citizens':[
        {'id':b['id'],'changed_labor_indices':[i for i,(x,y) in enumerate(zip(a['labors'],b['labors'])) if x!=y]}
        for a,b in zip(before_surgeon['citizens'],surgery_state['citizens']) if a!=b],
        'new_details':[d['name'] for d in surgery_state['work_details'] if d['name'] not in {x['name'] for x in before_surgeon['work_details']}],
        'target_before':citizen(before_surgeon,ids[4]),'target_after':citizen(surgery_state,ids[4])}
    require(surgery_state==before_surgeon,'SURGEON SURGERY click changed state: '+json.dumps(surgery_changes))
    brush(435,335,1);capture('SURGEON DIAGNOSE edit')
    after_surgeon=memory(client);surgeon=citizen(after_surgeon,ids[4])
    require(surgeon['labors'][19] and not surgeon['labors'][18],'SURGEON locked the wrong medical labor')
    results['surgeon_lock']={'unit_id':ids[4],'surgery':surgeon['labors'][19],'diagnose_before':True,
        'diagnose_after':surgeon['labors'][18],'occupation_world_owned':True,'passed':True}
    move(600,500);results['scroll_render_samples']=[]
    for _ in range(5):
        send('wheel',-1);advance(client,game,count=1)
        sample=status(client);results['scroll_render_samples'].append({k:sample[k] for k in ('rendered_frames','last_render_us')})
    send('wheel',200);advance(client,game,count=5)
    before=memory(client);recompute(client);after=memory(client)
    require(before==after,'Automatic professions recomputation changed work details or labor bits')
    results['recompute']={'citizens':len(before['citizens']),'labor_bits_checked':82*len(before['citizens']),'survival_percent':100,'passed':True}
    baseline=len(downstream());key('Escape')
    require(not downstream()[baseline:],'Closing Esc leaked downstream')
    # Motion now reaches native map hover, proving that the panel really closed.
    move(500, 350)
    mouse=json.loads(lua(client,"local e=df.global.enabler;local g=df.global.gps;print(require('json').encode({tracking=e.tracking_on,x=g.precise_mouse_x,y=g.precise_mouse_y}))"))
    require(mouse['tracking']==1 and mouse['x']>=0, f'M2 did not close: {mouse}')
    baseline=len(downstream());key('Escape');events=downstream()[baseline:]
    require(len(events)==2 and all(e['key']==27 for e in events),str(events))
    results['escape']={'closing_downstream_events':0,'closed_downstream_events':events,'closed_mouse':mouse,'passed':True}
    # Dismiss the native pause menu opened by the deliberately passed-through Esc.
    key('Escape');advance(client,game,count=5)
    require(status(client)['in_dwarfmode_default'],'Native Esc pause menu not closed')
    return before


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
    results['install_output']=p1.install('--install',work,runtime)
    results['steam_mount_options']=checked(p1.sandbox(work,runtime)+['findmnt','-T',str(p1.STEAM),'-n','-o','OPTIONS']).strip()
    require('ro' in results['steam_mount_options'].split(','),'Steam is writable in sandbox')
    results['artifact_sha256']={name:hashlib.sha256((ROOT/'build'/name).read_bytes()).hexdigest() for name in ('chronicle-ui.plug.so','libdfhooks_chronicle_ui.so','dfhooks_chronicle_ui.ini')}
    flags=shlex.split(checked(['pkg-config','--cflags','--libs','sdl2']))
    source=work/'downstream.cpp';source.write_text(DOWNSTREAM_MODULE)
    checked(p1.sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wall','-Wextra',str(source),'-o',str(runtime/'hack/libdfhooks_test_downstream.so'),*flags])
    (runtime/'dfhooks_test_downstream.ini').write_text('hack/libdfhooks_test_downstream.so\n')
    source=work/'input.cpp';library=work/'input.so';source.write_text(INPUT_MODULE)
    checked(p1.sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(library),
        '-I'+str(ROOT/'reference/dfhack/depends/lua/include'),str(runtime/'hack/liblua53.so'),str(runtime/'hack/libdfhack.so'),
        '-I'+str(ROOT/'reference/dfhack/library/include'),'-DLINUX_BUILD','-DUSE_FMTLIB','-lfmt',*flags])
    (work/'xdg').mkdir(mode=0o700);(work/'asound.conf').write_text('pcm.!default { type null }\n')
    session=work/'game-session.sh'
    session.write_text('''#!/bin/bash
set -u
[[ $DISPLAY != :0 && $WAYLAND_DISPLAY == phase2-private ]] || exit 1
ulimit -c 0
# Tiny worlds can be rejected by the native generator. Retry only worldgen,
# in this disposable runtime, and keep every attempt's exit code as evidence.
for attempt in 1 2 3; do
    rm -rf save
    ./dwarfort -gen 1 12345 POCKET > "$P2_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    echo "$attempt $code" >> "$P2_WORK/worldgen-attempts.log"
    echo "$code" > "$P2_WORK/worldgen.exit"
    cp "$P2_WORK/worldgen-$attempt.log" "$P2_WORK/worldgen.log"
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P2_WORK/worldgen.done"
set +e
./dwarfort
echo $? > "$P2_WORK/game.exit"
while [[ ! -e "$P2_WORK/reload.request" ]]; do sleep 0.05; done
./dwarfort
echo $? > "$P2_WORK/reload.exit"
''');session.chmod(0o700)
    command=['systemd-run','--user','--scope','--quiet','--collect','--unit='+unit,'-p','MemoryMax=4G','-p','MemorySwapMax=512M',
        *p1.sandbox(work,runtime),'/usr/bin/env','-u','DISPLAY','-u','WAYLAND_DISPLAY','-u','DBUS_SESSION_BUS_ADDRESS','-u','LD_PRELOAD','-u','LD_AUDIT',
        'HOME='+str(runtime/'home'),'XDG_CONFIG_HOME='+str(runtime/'home/.config'),'XDG_DATA_HOME='+str(runtime/'home/.local/share'),
        'XDG_CACHE_HOME='+str(runtime/'home/.cache'),'XDG_RUNTIME_DIR='+str(work/'xdg'),'WAYLAND_DISPLAY=phase2-private','QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11','SDL_RENDER_DRIVER=software','LIBGL_ALWAYS_SOFTWARE=1','SDL_AUDIODRIVER=dummy','ALSA_CONFIG_PATH='+str(work/'asound.conf'),
        'SteamAppId=975370','DFHACK_PORT='+str(port),'P2_WORK='+str(work),
        'LD_LIBRARY_PATH='+':'.join(map(str,[runtime,runtime/'hack',Path('/usr/lib'),p1.STEAM_LIBS,p1.STEAM_LIBS.parents[2]/'lib/x86_64-linux-gnu'])),
        '/usr/bin/dbus-run-session','--','/usr/bin/kwin_wayland','--virtual','--xwayland','--no-lockscreen','--no-global-shortcuts','--no-kactivities',
        '--width','1280','--height','800','--socket','phase2-private','--exit-with-session','/bin/bash "'+str(session)+'"']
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
            require(results['private_display']['wayland']=='phase2-private' and results['private_display']['display'] not in (':0',':0.0'),'Not a private display')
            results['game_cgroup']=lua(client,"local f=assert(io.open('/proc/self/cgroup'));print(f:read('*a'));f:close()")
            require(unit+'.scope' in results['game_cgroup'] and 'app-t3code' not in results['game_cgroup'],'Game inherited agent cgroup')
            lua(client,f'phase2_input=assert(package.loadlib({json.dumps(str(library))},"phase2_e2e_input"));phase2_input("window_id");phase2_input("focus");phase2_input("capture_arm")')
            embark(client,game,results)
            results['population']=populate(client);print('population',results['population']['count'],flush=True);require(results['population']['active_souls']>=250,'Missing active souls')
            cold=wait_for(game,'First observed 250-citizen snapshot',lambda: s if (s:=status(client))['assignable_adults']>=250 else None)
            results['cold_collection']={k:cold[k] for k in ('labor_generation','assignable_adults','last_labor_collect_us','last_snapshot_us')}
            results['cold_collection']['scope']='First observed 250-citizen production snapshot after population; RPC sampling cannot guarantee cache temperature.'
            require(0<cold['last_labor_collect_us']<500,str(cold))
            results['collection_samples']=measure_collect(client,game)
            print('labor snapshots',results['collection_samples'],flush=True)
            before=exercise(client,game,runtime,results)
            results['pre_save']=before
            save=runtime/'save'
            require((save/'region1').is_dir(),'Generated region1 missing from portable save directory')
            old={str(p.relative_to(save)):p.stat().st_mtime_ns for p in save.rglob('*') if p.is_file()}
            results['quicksave_command']=rpc(client,'quicksave')
            def saved():
                current={str(p.relative_to(save)):p.stat().st_mtime_ns for p in save.rglob('*') if p.is_file()}
                complete=lua(client,"print(not df.global.plotinfo.main.autosave_request and dfhack.gui.matchFocusString('dwarfmode/Default'))")=='true'
                return current if complete and current!=old and any(p.endswith('.sav') for p in current) else None
            files=wait_for(game,'Real save completed on disk',saved,120)
            results['disk_save']={'directory':'save','world_directory':'save/region1','file_count':len(files),'updated_files':sum(old.get(k)!=v for k,v in files.items()),
                'save_files':[{"path":k,"bytes":(save/k).stat().st_size,"sha256":hashlib.sha256((save/k).read_bytes()).hexdigest()} for k in files if k.endswith('.sav')], 'passed':True}
        results['first_shutdown']=p1.shutdown(port,runtime)
        wait_for(game,'First game process exited',lambda:(work/'game.exit').exists())
        require(int((work/'game.exit').read_text())==154,'Unexpected first game exit')
        (work/'reload.request').touch()
        with wait_for(game,'Reload RPC reconnect',connect,45) as client:
            p1.verify_peer(client,runtime)
            wait_for(game,'Reload title ready',lambda:status(client)['rendered_frames']>=60,30)
            lua(client,f'phase2_input=assert(package.loadlib({json.dumps(str(library))},"phase2_e2e_input"));phase2_input("window_id");phase2_input("focus");phase2_input("capture_arm")')
            advance(client,game,count=3)
            def continue_click(x,y):
                lua(client,f'phase2_input("warp",{x},{y});phase2_input("motion",{x},{y})')
                advance(client,game,count=3)
                lua(client,f'phase2_input("button",{x},{y},true)')
                advance(client,game,count=3)
                lua(client,f'phase2_input("button",{x},{y},false)')
                advance(client,game,count=8)
                results.setdefault('reload_navigation',[]).append(native_state(client))
                print('reload navigation',results['reload_navigation'][-1],flush=True)
            continue_click(630,406)
            for _ in range(3):
                if 'viewscreen_titlest' in native_state(client)['screen']: continue_click(630,430)
            wait_for(game,'Reload map and 250 citizens',lambda:status(client)['map_loaded'] and status(client)['assignable_adults']>=250,120)
            recompute(client);after=memory(client)
            require(before==after,'Disk reload/recompute changed citizens, work details or labor bits')
            results['save_reload']={'launch':'./dwarfort + native Continue Playing','assignable_adults':status(client)['assignable_adults'],
                'citizens_compared':len(after['citizens']),'work_details_compared':len(after['work_details']),
                'labor_bits_compared':82*len(after['citizens']),'survival_percent':100,'exact_match':True,'passed':True}
            results['post_reload_status']=status(client)
            require(0<results['post_reload_status']['last_labor_collect_us']<500,'Reload cold labor collection exceeded 500 us')
        results['reload_shutdown']=p1.shutdown(port,runtime)
        results['session_exit_code']=game.wait(timeout=20)
        require(int((work/'reload.exit').read_text())==154,'Unexpected reloaded game exit')
    finally:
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
    free=shutil.disk_usage(ROOT/'build').free;require(free>=4*1024**3,'Insufficient disk headroom')
    results={'timestamp_utc':datetime.now(timezone.utc).isoformat(),'environment':{'video_driver':'x11','renderer':'software','memory_max':'4G',
        'memory_swap_max':'512M','disk_free_bytes':free,'evidence_scope':'Real fortress, synthetic SDL input via native hook chain on private KWin/Xwayland; real disk save, process termination, new process reload; no physical input/GPU claim.'}}
    root=p1.STEAM/'steamapps';before=p1.snapshot(root);failure=None;work=None;started=time.monotonic()
    results['steam_snapshot_root']=str(root);results['steam_snapshot_entries']=len(before)
    try:
        with tempfile.TemporaryDirectory(prefix='phase2-e2e-',dir=ROOT/'build') as temp:
            work=Path(temp);run_case(results,work,f'df-ui-phase2-e2e-{os.getpid()}')
    except BaseException as exc:
        failure=exc;results['error']={'type':type(exc).__name__,'message':str(exc)}
    finally:
        after=p1.snapshot(root);changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
        results['steam_changed_paths']=changed;results['installations_unchanged']=not changed
        results['remaining_dwarfort_processes']=subprocess.run(['pgrep','-ax','dwarfort'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_compositor_processes']=subprocess.run(['pgrep','-af','kwin_wayland.*phase2-private'],capture_output=True,text=True).stdout.splitlines()
        results['temporary_directory_removed']=work is None or not work.exists();results['elapsed_seconds']=round(time.monotonic()-started,3)
        results['success']=failure is None and not changed and not results['remaining_dwarfort_processes'] and not results['remaining_compositor_processes'] and results['temporary_directory_removed']
        results['test_source_sha256']={str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in (Path(__file__),ROOT/'tests/frontend_regression_tests.cpp',ROOT/'src/sim/command_executor.cpp',ROOT/'src/sim/snapshot_collector.cpp')}
        RESULTS.write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps({k:results[k] for k in ('success','installations_unchanged','remaining_dwarfort_processes','temporary_directory_removed','elapsed_seconds')},ensure_ascii=False))
    if failure: raise failure
    require(results['success'],'Cleanup or Steam integrity failed')


if __name__=='__main__': main()
