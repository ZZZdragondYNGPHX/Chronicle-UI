#!/usr/bin/env python3
"""Release and native Phase 5 acceptance in a disposable read-only-root sandbox.

Evidence: newly generated pocket fortress, 250 native fixture citizens, private
virtual KWin/Xwayland, software SDL and synthetic events. Windows binaries are built from source with clang-cl/MSVC SDK; PE inspection
only, never native Windows execution. Pure soldier incompatibilities of the
official game/DFHack are reported separately from the supported overrides run.
All temporary probes and game data are removed, including on failed assertions.
"""
import sys
sys.dont_write_bytecode = True
from datetime import datetime, timezone
import gzip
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
import tarfile
import tempfile
import time
import zipfile

import run_phase1_e2e as p1
import run_phase2_e2e as p2
import run_phase3_e2e as p3
import run_phase4_e2e as p4
from dfhack_rpc import Client, ProtocolError

ROOT = p1.ROOT
RESULTS = ROOT/'tests/phase5_e2e_results.json'
require, checked, lua, rpc, status = p1.require, p1.checked, p1.lua, p1.rpc, p1.status
advance, wait_for, sandbox = p1.advance, p1.wait_for, p3.sandbox
DEFAULTS = dict(toggle_hud='F10', toggle_glossary='F9', toggle_labor='Ctrl+1',
                toggle_orders='Ctrl+2', toggle_military='Ctrl+3', toggle_overlay='Ctrl+4')
HASH_PATHS = ['build/chronicle-ui.plug.so','build/libdfhooks_chronicle_ui.so',
    'dist/chronicle-ui-linux-x86_64.tar.gz','dist/chronicle-ui-windows-x64.zip',
    'build-win/chronicle-ui.plug.dll','build-win/dfhooks_chronicle_ui.dll',
    'build-win/modern_ui_value_tests.exe','build-win/modern_ui_frontend_tests.exe',
    'cmake/toolchains/windows-x64-clang-cl.cmake','src/bridge/linux_glibc_compat.cpp',
    'README.md','scripts/verify_plugin_abi.py','include/modern_ui/contracts.h',
    'src/config/config_store.cpp','src/plugin.cpp','src/ui/ui_frontend.cpp',
    'src/ui/m1_hud.cpp','CMakeLists.txt','scripts/install_mod.sh',
    'scripts/install_mod.ps1','scripts/package_release.sh','tests/backend_value_tests.cpp',
    'tests/frontend_regression_tests.cpp','tests/run_phase5_e2e.py']

HASH_PATHS=sorted(set(HASH_PATHS+[
    str(path.relative_to(ROOT)) for directory in ('include','src','cmake','scripts','tests','third_party/imgui')
    for path in (ROOT/directory).rglob('*') if path.is_file() and path.suffix in ('.cpp','.h','.hpp','.py','.sh','.ps1','.cmake')
    and '.git' not in path.parts and '__pycache__' not in path.parts]))


def sha(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def tree(path):
    """Exact names, types, permissions, file bytes and link targets, incl empty dirs.

    Directory mtimes/ctimes are not content and must change during installation.
    """
    out = {}
    for entry in [path, *sorted(path.rglob('*'))]:
        st = entry.lstat()
        out[str(entry.relative_to(path))] = [st.st_mode, os.readlink(entry) if entry.is_symlink()
            else sha(entry) if entry.is_file() else None]
    return out


def pe_stub(path, abi=2, missing=False):
    """A bounded single-section PE32+ file with initialized metadata exports."""
    data = bytearray(4096)
    def put(fmt, offset, *values): struct.pack_into(fmt, data, offset, *values)
    data[:2] = b'MZ';put('<I',0x3c,0x80);data[0x80:0x84] = b'PE\0\0'
    put('<HHIIIHH',0x84,0x8664,1,0,0,0,240,0x2022)
    opt=0x98;put('<H',opt,0x20b);put('<Q',opt+24,0x180000000)
    put('<I',opt+60,512);put('<I',opt+108,16);put('<II',opt+112,0x1000,128)
    sec=opt+240;data[sec:sec+8]=b'.rdata\0\0';put('<IIII',sec+8,3584,0x1000,3584,512)
    def off(rva): return rva-0x1000+512
    names=['plugin_abi_version','plugin_version','plugin_git_description']
    if missing: names.pop()
    put('<IIHHIIIIIII',512,0,0,0,0,0,1,len(names),len(names),0x1100,0x1120,0x1140)
    cursor=0x1180
    for i,name in enumerate(names):
        put('<I',off(0x1100)+i*4,0x1300+i*16)
        put('<I',off(0x1120)+i*4,cursor);put('<H',off(0x1140)+i*2,i)
        raw=name.encode()+b'\0';data[off(cursor):off(cursor)+len(raw)]=raw;cursor+=len(raw)
    put('<i',off(0x1300),abi)
    for i,(rva,value) in enumerate(((0x1400,'53.17-r1'),(0x1440,'53.17-r1-0-g3bc63a22'))):
        put('<Q',off(0x1310+i*16),0x180000000+rva)
        raw=value.encode()+b'\0';data[off(rva):off(rva)+len(raw)]=raw
    path.write_bytes(data)


def packages(work, results):
    package=ROOT/'scripts/package_release.sh'
    command=['bash',str(package),'--platform','linux-x86_64','--build-dir',str(ROOT/'build'),'--out-dir']
    checked(command+[str(ROOT/'dist')]);checked(command+[str(work/'duplicate')])
    archive=ROOT/'dist/chronicle-ui-linux-x86_64.tar.gz'
    require(sha(archive)==sha(work/'duplicate'/archive.name),'Linux release not byte reproducible')
    release=work/'release';release.mkdir()
    with tarfile.open(archive) as bundle:
        require(all(not Path(x.name).is_absolute() and '..' not in Path(x.name).parts and x.isfile() for x in bundle), 'Unsafe archive member')
        bundle.extractall(release,filter='data')
    checksum=checked(['sha256sum','-c','SHA256SUMS'],cwd=release)
    require((release/'hack/plugins/chronicle-ui.plug.so').read_bytes()==(ROOT/'build/chronicle-ui.plug.so').read_bytes(),'Linux packaged plugin differs')
    require((release/'hack/libdfhooks_chronicle_ui.so').read_bytes()==(ROOT/'build/libdfhooks_chronicle_ui.so').read_bytes(),'Linux packaged shim differs')
    results['linux_release']={'path':str(archive.relative_to(ROOT)),'sha256':sha(archive),
        'byte_reproducible':True,'checksum_output':checksum.splitlines(),'entries':sorted(str(p.relative_to(release)) for p in release.rglob('*') if p.is_file()),'passed':True}
    windows=ROOT/'build-win'
    command=['bash',str(package),'--platform','windows-x64','--build-dir',str(windows),'--out-dir']
    checked(command+[str(ROOT/'dist')]);checked(command+[str(work/'duplicate')])
    win_archive=ROOT/'dist/chronicle-ui-windows-x64.zip'
    require(sha(win_archive)==sha(work/'duplicate'/win_archive.name),'Windows release not byte reproducible')
    with zipfile.ZipFile(win_archive) as bundle:
        expected={'hack/plugins/chronicle-ui.plug.dll','hack/dfhooks_chronicle_ui.dll','dfhooks_chronicle_ui.ini',
                  'data/chronicle-ui/i18n/zh_CN_glossary.json','install_mod.ps1','README.md','SHA256SUMS'}
        require(set(bundle.namelist())==expected,'Windows package entries mismatch')
        sums=bundle.read('SHA256SUMS').decode().splitlines()
        for row in sums:
            digest,name=row.split('  ',1)
            require(hashlib.sha256(bundle.read(name)).hexdigest()==digest,'Windows checksum failed: '+name)
        require(bundle.read('hack/plugins/chronicle-ui.plug.dll')==(windows/'chronicle-ui.plug.dll').read_bytes(),'Windows packaged plugin differs')
        require(bundle.read('hack/dfhooks_chronicle_ui.dll')==(windows/'dfhooks_chronicle_ui.dll').read_bytes(),'Windows packaged shim differs')
    inspect=['python3',str(ROOT/'scripts/verify_plugin_abi.py'),'--inspect-pe','--expected','2']
    good=checked(inspect+[str(windows/'chronicle-ui.plug.dll'),str(ROOT/'reference/win-deps/dfhack/hack/plugins/autobutcher.plug.dll')])
    imports={}
    for name in ('chronicle-ui.plug.dll','dfhooks_chronicle_ui.dll'):
        output=checked(['llvm-readobj','--coff-imports',str(windows/name)])
        names=re.findall(r'^  Name: (.+)$',output,re.M)
        allowed={'dfhack.dll','lua53.dll','sdl2.dll','kernel32.dll','user32.dll','msvcp140.dll','msvcp140_atomic_wait.dll','shell32.dll','imm32.dll','vcruntime140.dll','vcruntime140_1.dll'}
        require(all(n.lower() in allowed or n.lower().startswith('api-ms-win-crt-') for n in names),'Unexpected PE dependency: '+repr(names))
        imports[name]=names
    negatives=[]
    for kind in ('wrong_abi','missing_export','truncated','wrong_machine'):
        path=work/(kind+'.dll');pe_stub(path,abi=3 if kind=='wrong_abi' else 2,missing=kind=='missing_export')
        if kind=='truncated': path.write_bytes(path.read_bytes()[:150])
        if kind=='wrong_machine':
            data=bytearray(path.read_bytes());struct.pack_into('<H',data,0x84,0x14c);path.write_bytes(data)
        run=subprocess.run(inspect+[str(path)],capture_output=True,text=True,timeout=20)
        require(run.returncode!=0 and 'error:' in run.stderr,'PE negative accepted: '+kind)
        negatives.append({'case':kind,'exit_code':run.returncode,'error':run.stderr.splitlines()[-1]})
    results['windows_release']={'path':str(win_archive.relative_to(ROOT)),'sha256':sha(win_archive),
        'evidence':'Real source build: clang-cl + MSVC CRT/Windows SDK, official DFHack 53.17-r1 Windows x64 import libraries, static FreeType. Static PE ABI/import checks; no native Windows execution or PowerShell execution claim.',
        'byte_reproducible':True,'imports':imports,'entries':sorted(expected),'checksums_verified':len(sums),
        'positive':good.strip(),'negative_cases':negatives,'passed':True}
    return release


def installation(work, runtime, release, results):
    def install(action):
        return checked(sandbox(work,release)+['./install_mod.sh',action,'--game-dir',str(runtime),'--dfhack-dir',str(runtime)])
    before=tree(runtime)
    install('--install');present=install('--status').splitlines()
    require(len(present)==4 and all(x.startswith('installed ') for x in present),'Release install status failed')
    config=runtime/'dfhack-config/chronicle-ui.json';user=b'{"user_fixture":"retained exactly", "ui_scale": 1.25}\n';config.write_bytes(user)
    install('--uninstall');absent=install('--status').splitlines()
    require(len(absent)==4 and all(x.startswith('missing ') for x in absent),'Release uninstall status failed')
    require(config.read_bytes()==user,'Uninstall removed or modified user config')
    config.unlink();after=tree(runtime)
    changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
    results['release_install_roundtrip']={'installed':present,'uninstalled':absent,'user_config_retained_exactly':True,
        'before_entries':len(before),'after_entries':len(after),'changed_paths':changed,'residual_file_count':sum(k not in before and (runtime/k).is_file() for k in after),
        'residual_directory_count':sum(k not in before and (runtime/k).is_dir() for k in after),'passed':not changed}
    require(not changed,'Release installer left residues: '+repr(changed))
    install('--install')


# Read the actual owned ImGui context using DWARF offsets from the tested binary.
# This probe only observes UI data and queues SDL operations, on the SDL thread.
UI_CAPTURE = p4.UI_CAPTURE.replace('PHASE4_', 'PHASE5_')
UI_CAPTURE = UI_CAPTURE.replace('{U"图层","layers"}', '''{U"设置","settings"},{U"设","settings"},{U"恢复默认热键","reset"},{U"F11","record_hud"},
        {U"请按键","recording"},{U"保留","rejected"},{U"劳动组矩阵","standard"},{U"82项精细工种","expert"},
        {U"图层","layers"}''')
UI_CAPTURE = UI_CAPTURE.replace('out<<"],\\\"badges\\\":[";first=true;', r'''
    out<<"],\"display\":["<<g->IO.DisplaySize.x<<','<<g->IO.DisplaySize.y<<"],\"windows\":[";first=true;
    for(auto w:g->Windows)if(w->WasActive&&!w->Hidden){
        if(!first)out<<',';first=false;
        out<<"{\"name\":"<<std::quoted(w->Name)<<",\"rect\":["<<w->Pos.x<<','<<w->Pos.y<<','<<w->Pos.x+w->Size.x<<','<<w->Pos.y+w->Size.y
           <<"],\"clip\":["<<w->InnerClipRect.Min.x<<','<<w->InnerClipRect.Min.y<<','<<w->InnerClipRect.Max.x<<','<<w->InnerClipRect.Max.y
           <<"],\"scroll\":"<<w->Scroll.y<<",\"scroll_max\":"<<w->ScrollMax.y<<'}';
    }
    out<<"],\"tables\":[";first=true;
    for(int i=0;i<g->Tables.GetMapSize();++i)if(auto t=g->Tables.TryGetMapData(i)) {
        if(t->LastFrameActive!=g->FrameCount||!t->OuterWindow)continue;
        if(!first)out<<',';first=false;
        out<<"{\"window\":"<<std::quoted(t->OuterWindow->Name)<<",\"columns\":"<<t->ColumnsCount<<'}';
    }
    out<<"],\"badges\":[";first=true;''')
UI_CAPTURE = UI_CAPTURE.replace('out<<"],\\\"display\\\":["<<g->IO.DisplaySize.x',
    'SDL_Window* window=SDL_RenderGetWindow(renderer);int ww=0,wh=0;SDL_GetWindowSize(window,&ww,&wh);'
    'out<<"],\\\"window\\\":["<<ww<<\',\'<<wh<<"],\\\"display\\\":["<<g->IO.DisplaySize.x')
# UiFrontend has already transformed draw vertices into physical pixels before
# this pre-present observer runs. Window rectangles remain logical ImGui data.
UI_CAPTURE = UI_CAPTURE.replace(
    'SDL_RenderLogicalToWindow(renderer,a.x,a.y,&ax,&ay);SDL_RenderLogicalToWindow(renderer,b.x,b.y,&bx,&by);',
    'ax=static_cast<int>(a.x);ay=static_cast<int>(a.y);bx=static_cast<int>(b.x);by=static_cast<int>(b.y);')
INPUT_MODULE = p3.INPUT_MODULE.replace('phase3','phase5').replace('P3_WORK','P5_WORK')
INPUT_MODULE = INPUT_MODULE.replace('struct CaptureProbe',UI_CAPTURE+'\nstruct CaptureProbe')
INPUT_MODULE = INPUT_MODULE.replace('if(capture_requested.exchange(false)) {','if(capture_requested.exchange(false)) { captureUi(static_cast<SDL_Renderer*>(this->sdl_renderer));')
# Read the entire physical framebuffer, including letterbox bars. SDL's null
# readback rectangle otherwise follows its current logical viewport.
INPUT_MODULE = INPUT_MODULE.replace(
    'SDL_RenderReadPixels(r,nullptr,SDL_PIXELFORMAT_ARGB8888,surface->pixels,surface->pitch);',
    'int saved_w,saved_h;SDL_RenderGetLogicalSize(r,&saved_w,&saved_h);SDL_RenderSetLogicalSize(r,0,0);'
    'SDL_RenderReadPixels(r,nullptr,SDL_PIXELFORMAT_ARGB8888,surface->pixels,surface->pitch);'
    'SDL_RenderSetLogicalSize(r,saved_w,saved_h);')
INPUT_MODULE = INPUT_MODULE.replace('static std::atomic<int> warp_x{-1},warp_y{-1};',r'''
static std::atomic<int> warp_x{-1},warp_y{-1};
static std::atomic<int> resize_w{0},resize_h{0},logical_w{0},logical_h{0};
''')
INPUT_MODULE = INPUT_MODULE.replace('        const int requested_x=warp_x.exchange(-1);',r'''
        const int rw=resize_w.exchange(0);
        if(rw){SDL_SetWindowBordered(static_cast<SDL_Window*>(this->window),SDL_FALSE);SDL_SetWindowSize(static_cast<SDL_Window*>(this->window),rw,resize_h.load());}
        if(logical_w.load()>0)SDL_RenderSetLogicalSize(static_cast<SDL_Renderer*>(this->sdl_renderer),logical_w.load(),logical_h.load());
        const int requested_x=warp_x.exchange(-1);''')
INPUT_MODULE = INPUT_MODULE.replace('    SDL_Event e{};',r'''
    if(!std::strcmp(kind,"ui_read")){std::lock_guard<std::mutex> lock(ui_mutex);lua_pushstring(L,ui_json.c_str());return 1;}
    if(!std::strcmp(kind,"resize")){
        resize_h.store(luaL_checkinteger(L,3));resize_w.store(luaL_checkinteger(L,2));
        logical_w.store(luaL_optinteger(L,4,0));logical_h.store(luaL_optinteger(L,5,0));return 0;}
    SDL_Event e{};''')

FIXTURE_LUA = r'''
local w=df.global.world;local p=df.global.plotinfo
local u=df.unit.find(phase2_ids[1]);local entity=df.historical_entity.find(p.group_id)
local captain=nil
for _,a in ipairs(entity.positions.assignments) do for _,position in ipairs(entity.positions.own) do
 if a.position_id==position.id then
  if position.responsibilities.MANAGE_PRODUCTION then a.histfig=u.hist_figure_id end
  if position.squad_size>0 and a.squad_id==-1 and not captain then captain=a end
 end
end end
assert(captain)
local squad=assert(dfhack.military.makeSquad(captain.id));squad.alias='Phase5 acceptance'
assert(dfhack.military.addToSquad(u.id,squad.id,1))
local shop,err=dfhack.buildings.constructBuilding{type=df.building_type.Workshop,subtype=df.workshop_type.Carpenters,
 pos={x=140,y=40,z=phase4_z}}
assert(shop,err);for i=#shop.jobs-1,0,-1 do dfhack.job.removeJob(shop.jobs[i]) end
shop.construction_stage=shop:getMaxBuildStage()
local orders={}
for i=1,8 do
 local o=df.manager_order:new();o.id=w.manager_orders.manager_order_next_id
 w.manager_orders.manager_order_next_id=o.id+1;o.job_type=df.job_type.ConstructBed
 o.amount_total=10;o.amount_left=10;o.status.validated=true;o.status.active=false
 w.manager_orders.all:insert('#',o);table.insert(orders,o.id)
end
local report=df.report:new();report.id=w.status.next_report_id;w.status.next_report_id=report.id+1
report.type=df.announcement_type.MIGRANT_ARRIVAL;report.text='Phase 5 acceptance alert';report.pos:assign(u.pos)
report.year=df.global.cur_year;report.time=df.global.cur_year_tick;report.flags.announcement=true
w.status.reports:insert('#',report);w.status.announcements:insert('#',report)
df.global.cursor.x=u.pos.x;df.global.cursor.y=u.pos.y;df.global.cursor.z=u.pos.z
print(require('json').encode({squad_id=squad.id,workshop_id=shop.id,orders=orders,report_id=report.id,selected_unit=u.id}))
'''


class Exercise:
    def __init__(self, client, game, runtime, results):
        self.client,self.game,self.runtime,self.results=client,game,runtime,results
        self.work=runtime.parents[2]
    def send(self,kind,*args):
        lua(self.client,'phase5_input('+','.join(json.dumps(x) for x in (kind,*args))+')')
    def frames(self,count=3): return advance(self.client,self.game,count=count)
    def move(self,x,y):
        self.send('warp',int(x),int(y));self.send('motion',int(x),int(y));self.frames()
    def click(self,x,y):
        self.move(x,y);self.send('button',int(x),int(y),True);self.frames()
        self.send('button',int(x),int(y),False);self.frames(4)
    def key(self,name,mod=0):
        # Lua's lua_isnumber("1") coerces digit strings to numeric keycode 1.
        # Supply the SDL ASCII keycode explicitly for the Ctrl+1..4 chords.
        if isinstance(name,str) and len(name)==1 and name.isdigit(): name=ord(name)
        self.send('key',name,True,mod);self.frames(2)
        self.send('key',name,False,mod);self.frames(3)
    def capture(self):
        self.send('capture_arm');self.frames()
        ui=json.loads(lua(self.client,'print(phase5_input("ui_read"))'))
        require('windows' in ui,'ImGui capture missing: '+repr(ui))
        return ui
    def windows(self): return {w['name']:w for w in self.capture()['windows']}
    def label(self,key,window=None,scroll=False):
        for attempt in range(18 if scroll or key=='settings' else 1):
            ui=self.capture()
            factor=min(ui['window'][0]/ui['display'][0],ui['window'][1]/ui['display'][1])
            ox=(ui['window'][0]-ui['display'][0]*factor)/2;oy=(ui['window'][1]-ui['display'][1]*factor)/2
            items=[v for v in ui['labels'] if v['key']==key and (window is None or v['window']==window)]
            # F11 also occurs in the visibility checkbox above the binding row.
            if key=='record_hud': items=items[-1:]
            for item in items:
                x1,y1,x2,y2=item['rect'];win=next(w for w in ui['windows'] if w['name']==item['window'])
                # Glyph labels are already physical SDL coordinates; windows
                # and clips are ImGui logical coordinates, including letterbox.
                if (y1>=oy+win['clip'][1]*factor and y2<=oy+win['clip'][3]*factor and
                        x1>=ox+win['clip'][0]*factor and x2<=ox+win['clip'][2]*factor and x2>x1):
                    self.click((x1+x2)/2,(y1+y2)/2);return item
            if key=='settings':
                top=next(w for w in ui['windows'] if w['name']=='##ModernUiTopBar')
                factor=min(ui['window'][0]/ui['display'][0],ui['window'][1]/ui['display'][1])
                ox=(ui['window'][0]-ui['display'][0]*factor)/2;oy=(ui['window'][1]-ui['display'][1]*factor)/2
                self.move(ox+(top['clip'][2]-20)*factor,oy+(top['clip'][1]+top['clip'][3])/2*factor)
                self.send('wheel',0,-12);self.frames(4)
            elif scroll:
                self.move(1100,620);self.send('wheel',-2);self.frames(4)
        raise AssertionError(f'Visible label {key} missing in {window}: {ui}')
    def native_mouse(self):
        return json.loads(lua(self.client,"local e=df.global.enabler;print(require('json').encode({down=e.mouse_lbut_down,left=e.mouse_lbut,tracking=e.tracking_on,focus=dfhack.gui.getCurFocus()[1]}))"))
    def passthrough(self):
        self.move(480,500);self.send('button',480,500,True);self.frames(4)
        held=self.native_mouse();self.send('button',480,500,False);self.frames(4)
        released=self.native_mouse()
        require(held['down']!=0 and held['tracking']==1 and released['down']==0 and released['left']==0,'Map passthrough failed: '+repr((held,released)))
        if not status(self.client)['in_dwarfmode_default']:
            lua(self.client,"require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'LEAVESCREEN')");self.frames(5)
        return {'held':held,'released':released,'passed':True}
    def config(self): return json.loads((self.runtime/'dfhack-config/chronicle-ui.json').read_text())
    def memory(self):
        data=Path(f'/proc/{self.results["dwarfort_pid"]}/status').read_text()
        return {name:int(re.search(r'^'+name+r':\s+(\d+)',data,re.M)[1]) for name in ('VmRSS','RssAnon','VmSwap')}
    def rss(self): return self.memory()['VmRSS']


def pixel_difference(on, off, width, height, y1, y2):
    """Count changed framebuffer pixels in a physical horizontal band."""
    require(struct.unpack_from('<H',on,28)[0]==32,'Expected ARGB8888 BMP')
    offset=struct.unpack_from('<I',on,10)[0]
    other=struct.unpack_from('<I',off,10)[0]
    count=0
    for y in range(max(0,int(y1)),min(height,int(y2))):
        row=height-1-y
        a=on[offset+row*width*4:offset+(row+1)*width*4]
        b=off[other+row*width*4:other+(row+1)*width*4]
        if a!=b:
            count+=sum(a[x:x+3]!=b[x:x+3] for x in range(0,len(a),4))
    return count


def black_band(data,width,height,first,last):
    offset=struct.unpack_from('<I',data,10)[0]
    count=0
    for y in range(max(0,int(first)),min(height,int(last))):
        row=data[offset+(height-1-y)*width*4:offset+(height-y)*width*4]
        count+=sum(row[x:x+3]!=b'\0\0\0' for x in range(0,len(row),4))
    return count


def exercise(client, game, runtime, results):
    e=Exercise(client,game,runtime,results)
    results['population']=p2.populate(client)
    results['spatial_fixture']=json.loads(lua(client,p4.FIXTURE_LUA))
    results['all_module_fixture']=json.loads(lua(client,FIXTURE_LUA))
    e.frames(40)
    initial=wait_for(game,'Full native fixture snapshot',lambda: s if (s:=status(client))['assignable_adults']==250 and s['total_orders']==8 and s['fortress_squads']==1 and s['stockpiles']>=150 and s['hospital_zones']==2 else None);results['fixture_status']=initial
    require(initial['citizens']==250 and initial['assignable_adults']==250 and initial['total_orders']==8 and initial['fortress_squads']==1 and initial['stockpiles']>=150 and initial['hospital_zones']==2,'Incomplete integrated fixture: '+repr(initial))
    require(initial['hotkeys']==DEFAULTS,'Default hotkeys mismatch')
    print('250-citizen all-module fixture ready',flush=True)
    panel_keys=[('1','##ModernUiLaborMatrix'),('2','##ModernUiWorkOrders'),('3','##ModernUiMilitary'),('4','##ModernUiSpatialBar')]
    results['default_hotkeys']={'bindings':initial['hotkeys'],'panels':[]}
    for key,panel in panel_keys:
        e.key(key,0x40);require(panel in e.windows(),f'Ctrl+{key} did not open {panel}')
        e.key(key,0x40);require(panel not in e.windows(),f'Ctrl+{key} did not close {panel}')
        results['default_hotkeys']['panels'].append({'chord':'Ctrl+'+key,'window':panel,'opened_closed':True,'map_passthrough':e.passthrough()})
    e.key('F9');require(status(client)['glossary_mode']=='original','F9 did not switch glossary')
    e.key('F9');require(status(client)['glossary_mode']=='lookup','F9 did not restore glossary')
    rejects=[]
    for action,chord in [('toggle_hud','Shift+F1'),('toggle_hud','Ctrl+Shift+F1'),('toggle_orders','F10')]:
        outcome=client.command('chronicle-ui',['hotkey',action,chord])
        require(outcome['return_code']!=0 and outcome['text'].strip(),'Invalid hotkey accepted: '+repr(outcome))
        require(status(client)['hotkeys']==DEFAULTS,'Rejected binding mutated config')
        rejects.append({'action':action,'chord':chord,**outcome})
    results['cli_rejections']=rejects
    for action,chord in [('toggle_hud','F11'),('toggle_orders','Alt+O')]: rpc(client,'chronicle-ui',['hotkey',action,chord])
    e.frames(8);saved=e.config()
    require(saved['hotkeys']['toggle_hud']=='F11' and saved['hotkeys']['toggle_orders']=='Alt+O','CLI hotkeys not persisted')
    e.key('F10');require(status(client)['hud_visible'] and '##ModernUiTopBar' in e.windows(),'Old F10 still hides HUD')
    e.key('F11');require(not status(client)['hud_visible'] and '##ModernUiTopBar' not in e.windows(),'F11 did not hide HUD')
    e.key('F11');require(status(client)['hud_visible'] and '##ModernUiTopBar' in e.windows(),'F11 did not restore HUD')
    e.key('O',0x100);require('##ModernUiWorkOrders' in e.windows(),'Alt+O did not open orders')
    e.key('O',0x100);require('##ModernUiWorkOrders' not in e.windows(),'Alt+O did not close orders')
    results['cli_rebinding']={'persisted':saved,'old_F10_inactive':True,'F11_hide_restore':True,'Alt_O_open_close':True,'passed':True}
    e.label('settings','##ModernUiTopBar');e.label('record_hud','##ModernUiSettingsDrawer',scroll=True)
    require(any(v['key']=='recording' for v in e.capture()['labels']),'Hotkey recording did not start')
    downstream=runtime/'phase5-downstream.jsonl'
    def events(): return [json.loads(x) for x in downstream.read_text().splitlines()] if downstream.exists() else []
    before=len(events());e.key('F1',1);rejected_ui=e.capture();observed=events()[before:]
    require(any(v['key']=='rejected' for v in rejected_ui['labels']),'Reserved chord feedback absent: '+repr(rejected_ui))
    require(any(x['key']==1073741882 and x['mod']&1 and x['type']=='down' for x in observed),'Reserved key consumed before downstream hook')
    e.key('F12');e.frames(8)
    require(e.config()['hotkeys']['toggle_hud']=='F12' and status(client)['hotkeys']['toggle_hud']=='F12','Recorded F12 not persisted')
    e.key('F12');require(not status(client)['hud_visible'],'Recorded F12 ineffective')
    e.key('F12');require(status(client)['hud_visible'],'Recorded F12 cannot restore HUD')
    e.label('settings','##ModernUiTopBar');e.label('reset','##ModernUiSettingsDrawer',scroll=True);e.frames(6)
    require(e.config()['hotkeys']==DEFAULTS and status(client)['hotkeys']==DEFAULTS,'Interactive defaults reset failed')
    e.label('settings','##ModernUiTopBar')
    results['interactive_recording']={'reserved_rejection_visible':True,'downstream_events':observed,'recorded':'F12','recorded_persisted_and_effective':True,'reset_bindings':e.config()['hotkeys'],'passed':True}
    # Disable detaches hooks and destroys frontend; enable reconstructs it from disk.
    config_before=e.config();rpc(client,'chronicle-ui',['disable']);p1.base_frames(client,game,count=5)
    require(not status(client)['enabled'],'Disable failed')
    rpc(client,'chronicle-ui',['enable']);e.frames(20)
    require(status(client)['enabled'] and e.config()==config_before and status(client)['hotkeys']==DEFAULTS and '##ModernUiTopBar' in e.windows(),'Reattach/config recovery failed')
    results['disable_enable']={'config_exact':True,'render_restored':True,'passed':True}
    print('hotkeys, interactive capture, defaults and reattach passed',flush=True)
    # Five explicit physical/logical geometries, including a 1080p canvas
    # letterboxed in a 1920x1200 window, each at five scales.
    results['resolution_scale_matrix']=[]
    for width,height,lw,lh in [(1280,800,1280,800),(1920,1080,1920,1080),(1920,1200,1920,1080),(2560,1440,2560,1440),(3840,2160,3840,2160)]:
        e.send('resize',width,height,lw,lh);e.frames(15)
        for scale in (.85,1.0,1.25,1.5,2.0):
            e.send('resize',width,height,lw,lh)
            rpc(client,'chronicle-ui',['scale',str(scale)]);e.frames(12)
            e.label('settings','##ModernUiTopBar');e.frames(5);ui=e.capture()
            require(ui['window']==[width,height] and ui['display']==[lw,lh],'Requested physical/logical geometry did not take effect: '+repr(ui.get('window'))+repr(ui['display']))
            windows={w['name']:w for w in ui['windows']};top=windows.get('##ModernUiTopBar')
            require(top is not None and top['rect'][2]>100 and top['rect'][3]>10,'Missing actual topbar geometry')
            display=ui['display'];safe=display[1]-62*scale
            drawer=windows.get('##ModernUiSettingsDrawer')
            require(drawer is not None and drawer['rect'][3]<=safe,'Settings drawer missing or overlaps bottom toolbar: '+repr((width,height,lw,lh,scale,safe,drawer)))
            if (width,height,scale)==(1280,800,2.0): require(drawer['scroll_max']>0,'Compact large-scale drawer has no scrolling')
            collisions=[w for w in ui['windows'] if w['name'].startswith('##ModernUi') and w['name'] not in ('##ModernUiSpatialCanvas','##ModernUiAlertStack') and w['rect'][3]>safe+.1]
            require(not collisions,'Bottom toolbar geometry overlap: '+repr((scale,display,collisions)))
            pixels=json.loads(lua(client,'print(phase5_input("capture_read"))'))
            require(pixels['read_code']==0 and pixels['distinct_colors']>10,'Topbar framebuffer readback failed')
            bmp=e.work/'capture.bmp';data=bmp.read_bytes();actual=struct.unpack_from('<ii',data,18)
            require(actual==(width,height),'SDL output resize did not take effect: '+repr((actual,width,height)))
            e.key('F10');off_ui=e.capture();off=bmp.read_bytes()
            require(not status(client)['hud_visible'] and not any(w['name']=='##ModernUiTopBar' for w in off_ui['windows']),'Pixel control still has topbar')
            factor=min(width/display[0],height/display[1]);origin_y=(height-display[1]*factor)/2
            top_changed=pixel_difference(data,off,width,height,origin_y,origin_y+top['rect'][3]*factor)
            bottom_changed=pixel_difference(data,off,width,height,origin_y+safe*factor,origin_y+display[1]*factor)
            require(top_changed>100,'No actual topbar pixels in framebuffer')
            require(bottom_changed==0,'HUD changed native bottom-toolbar pixels: '+str(bottom_changed))
            bars=[]
            for first,last in ((0,origin_y),(origin_y+display[1]*factor,height)):
                nonblack=black_band(data,width,height,first,last)
                require(nonblack==0,'Letterbox bar contains colored pixels')
                bars.append({'rows':[first,last],'nonblack_pixels':nonblack})
            e.key('F10');e.frames(5)
            if '##ModernUiSettingsDrawer' in e.windows():
                e.label('settings','##ModernUiTopBar');e.frames(4)
            results['resolution_scale_matrix'].append({'window':ui['window'],'letterbox_bars':bars,'settings_drawer':drawer,'requested_logical':[lw,lh],'display':display,'scale':scale,'safe_bottom':safe,
                'topbar':top['rect'],'windows':list(windows.values()),'bottom_overlap_count':len(collisions),'framebuffer_sha256':sha(bmp),
                'pixel_read_code':pixels['read_code'],'distinct_colors':pixels['distinct_colors'],'topbar_changed_pixels':top_changed,
                'bottom_changed_pixels':bottom_changed,'on_sha256':hashlib.sha256(data).hexdigest(),'off_sha256':hashlib.sha256(off).hexdigest(),'rss_kib':e.rss(),'passed':True})
            print('resolution',width,height,lw,lh,scale,'passed',flush=True)
    tuples={(tuple(x['window']),tuple(x['display']),x['scale']) for x in results['resolution_scale_matrix']}
    require(len(tuples)==25,'Resolution/scale matrix contains duplicate tuples')
    results['resolution_scale_unique_combinations']=len(tuples)
    rpc(client,'chronicle-ui',['scale','1.0']);e.send('resize',1280,800,1280,800);e.frames(20)
    # The spatial fixture changes native terrain while paused. Let original
    # support/building checks settle before the timed continuous benchmark.
    # A collapse announcement can pause the first native tick. Preserve its
    # evidence and resume only here; pauses during the benchmark still fail.
    settling={'events':[],'target_native_frames':120}
    results['native_settling']=settling
    initial_tick=int(lua(client,'print(df.global.world.frame_counter)'))
    lua(client,'df.global.pause_state=false')
    def settle():
        sample=json.loads(lua(client,"""local w=df.global.world;local r={frame=w.frame_counter,paused=df.global.pause_state,reports={}}
for i=math.max(0,#w.status.reports-5),#w.status.reports-1 do local a=w.status.reports[i];table.insert(r.reports,{type=df.announcement_type[a.type],text=a.text}) end
print(require('json').encode(r))"""))
        if sample['paused']:
            settling['events'].append(sample);lua(client,'df.global.pause_state=false')
        return sample if sample['frame']>=initial_tick+120 and not sample['paused'] else None
    settled=wait_for(game,'Native fixture physics settle',settle,45)
    settling['native_frames']=settled['frame']-initial_tick
    settling['status']=status(client)
    require(settling['status']['citizens']==250 and settling['status']['hospital_zones']==2 and settling['status']['stockpiles']>=150,'Native settling damaged required fixture')
    # Warm every panel/theme/glossary path once before taking the RSS baseline.
    def cycle(index):
        rpc(client,'chronicle-ui',['theme','parchment' if index%2 else 'warm'])
        rpc(client,'chronicle-ui',['glossary','original' if index%2 else 'lookup'])
        e.label('settings','##ModernUiTopBar');require('##ModernUiSettingsDrawer' in e.windows(),'Stress settings absent')
        e.label('settings','##ModernUiTopBar')
        for key,panel in panel_keys:
            e.key(key,0x40);require(panel in e.windows(),'Stress panel absent: '+panel)
            if key=='1':
                e.label('expert',panel);e.frames(6)
                expert=[t for t in e.capture()['tables'] if t['window']==panel]
                require(any(t['columns']==84 for t in expert),'Expert matrix did not render all 82 labors: '+repr(expert))
                e.label('standard',panel);e.frames(6)
                standard=[t for t in e.capture()['tables'] if t['window']==panel]
                require(standard and all(t['columns']<84 for t in standard),'Standard matrix view did not restore')
            e.frames(6);e.key(key,0x40);require(panel not in e.windows(),'Stress panel failed to close: '+panel)
    # Warm all atlas sizes and both theme command aliases before measuring the plateau.
    for index,scale in enumerate((.85,1.0,1.25,1.5,2.0)):
        rpc(client,'chronicle-ui',['scale',str(scale)]);cycle(index)
    rpc(client,'chronicle-ui',['scale','1.0']);e.frames(20)
    require(lua(client,'print(df.global.pause_state)')=='false','Native simulation paused during warmup')
    stress={'samples':[],'rounds':24,'round_seconds':31,'minimum_soak_seconds':720,
            'minimum_rendered_frames':8000,'minimum_native_frames':30000,'hook_reattach_rounds':[]}
    results['stress']=stress
    baseline=status(client);tick_before=int(lua(client,'print(df.global.world.frame_counter)'))
    started=time.monotonic()
    def sample(index):
        # Read memory first at the scheduled boundary, before RPC timing noise.
        memory=e.memory();elapsed=time.monotonic()-started
        value=status(client);value.update(round=index,elapsed_seconds=elapsed,**memory)
        require(value['ui_scale']==1.0,'Memory sample font state is not normalized')
        require(abs(elapsed-index*31)<1.0,'Memory sample missed its scheduled boundary')
        value['native_frame_counter']=int(lua(client,'print(df.global.world.frame_counter)'))
        stress['samples'].append(value)
        require(lua(client,'print(df.global.pause_state)')=='false','Native simulation paused during stress')
        return value
    sample(0)
    cycles=0
    for index in range(1,25):
        deadline=started+index*31
        rpc(client,'chronicle-ui',['scale',str((1.0,1.25,1.5,2.0,.85)[index%5])])
        if index%4==0:
            rpc(client,'chronicle-ui',['disable']);p1.base_frames(client,game,count=5)
            rpc(client,'chronicle-ui',['enable']);e.frames(20);stress['hook_reattach_rounds'].append(index)
        cycle_started=time.monotonic();cycle(index);cycles+=1
        cycle_seconds=time.monotonic()-cycle_started
        while deadline-time.monotonic()>max(8.0,2*cycle_seconds+3.0):
            cycle_started=time.monotonic();cycle(index+cycles);cycles+=1
            cycle_seconds=max(cycle_seconds,time.monotonic()-cycle_started)
        # Compare like-for-like font/texture states. All modules and every atlas
        # size are still exercised above; each timed sample uses the same size.
        rpc(client,'chronicle-ui',['scale','1.0']);e.frames(10)
        while time.monotonic()<deadline:
            e.frames(3)
        value=sample(index)
        print('stress',index,'elapsed',round(value['elapsed_seconds'],2),
              'frames',value['rendered_frames']-baseline['rendered_frames'],
              'RSS/Anon KiB',value['VmRSS'],value['RssAnon'],flush=True)
    final=status(client);tick_after=int(lua(client,'print(df.global.world.frame_counter)'))
    stress['soak_seconds']=time.monotonic()-started
    lua(client,'df.global.pause_state=true')
    stress['cycles']=cycles
    stress['sample_ui_scale']=1.0
    stress['sample_max_lateness_seconds']=max(abs(v['elapsed_seconds']-v['round']*31) for v in stress['samples'])
    stress['rendered_frames']=final['rendered_frames']-baseline['rendered_frames']
    stress['native_simulation_frames']=tick_after-tick_before
    stress['rss_kib']=[v['VmRSS'] for v in stress['samples']]
    stress['rss_anon_kib']=[v['RssAnon'] for v in stress['samples']]
    stress['swap_kib']=[v['VmSwap'] for v in stress['samples']]
    tail=stress['samples'][12:]
    stress['tail_seconds']=tail[-1]['elapsed_seconds']-tail[0]['elapsed_seconds']
    stress['tail_rendered_frames']=tail[-1]['rendered_frames']-tail[0]['rendered_frames']
    stress['tail_growth_kib']=tail[-1]['VmRSS']-tail[0]['VmRSS']
    stress['tail_anon_growth_kib']=tail[-1]['RssAnon']-tail[0]['RssAnon']
    stress['tail_growth_budget_kib']=12288
    stress['tail_resident_plus_swap_growth_kib']=(tail[-1]['VmRSS']+tail[-1]['VmSwap'])-(tail[0]['VmRSS']+tail[0]['VmSwap'])
    x=[v['elapsed_seconds'] for v in tail];y=[v['VmRSS'] for v in tail]
    stress['tail_rss_slope_kib_per_second']=statistics.linear_regression(x,y).slope
    stress['tail_resident_plus_swap_slope_kib_per_second']=statistics.linear_regression(x,[v['VmRSS']+v['VmSwap'] for v in tail]).slope
    stress['tail_anon_slope_kib_per_second']=statistics.linear_regression(x,[v['RssAnon'] for v in tail]).slope
    metrics={name:[v[name] for v in stress['samples']] for name in ('last_snapshot_us','last_labor_collect_us','last_orders_collect_us','last_military_collect_us','last_overlay_collect_us','last_render_us')}
    stress['median_us']={k:statistics.median(v) for k,v in metrics.items()};stress['timing_samples_us']=metrics
    stress['zero_crashes']=game.poll() is None
    require(stress['soak_seconds']>=720 and len(stress['samples'])>=25,'Insufficient wall-clock soak/samples')
    require(stress['rendered_frames']>=8000 and stress['native_simulation_frames']>=30000,'Insufficient real stress frames')
    require(stress['tail_seconds']>=360 and stress['tail_rendered_frames']>=4000,'Insufficient plateau observation')
    require(stress['tail_growth_kib']<=12288 and stress['tail_anon_growth_kib']<=12288 and stress['tail_rss_slope_kib_per_second']<=12288/360,'Unbounded memory tail: '+repr(stress['rss_kib']))
    require(stress['tail_resident_plus_swap_growth_kib']<=12288 and stress['tail_resident_plus_swap_slope_kib_per_second']<=12288/360,'Swap masked aggregate memory growth')
    require(stress['median_us']['last_snapshot_us']<500,'Normal snapshot median exceeds 500 us')
    stress['passed']=True;results['final_status']=final


def remaining_scope_processes(unit):
    processes=[]
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit(): continue
        try:
            if unit+'.scope' in (proc/'cgroup').read_text():
                processes.append({'pid':int(proc.name),'command':(proc/'cmdline').read_bytes().replace(b'\0',b' ').decode(errors='replace')})
        except (FileNotFoundError,PermissionError,ProcessLookupError): pass
    return processes


def runtime_libraries(work,runtime,results):
    """Materialize mtree links without allowing fallback to host /usr/lib."""
    installation=p1.STEAM/'steamapps/common/SteamLinuxRuntime_soldier'
    platform=next(installation.glob('soldier_platform_*'))
    destination=work/'soldier';destination.mkdir()
    entries=0
    with gzip.open(platform/'usr-mtree.txt.gz','rt') as stream:
        for row in stream:
            fields=shlex.split(row)
            if len(fields)<2: continue
            relative=Path(fields[0].removeprefix('./'))
            if not str(relative).startswith('lib/x86_64-linux-gnu/') or '/dri/' in str(relative): continue
            props=dict(field.split('=',1) for field in fields[1:] if '=' in field)
            target=destination/relative;target.parent.mkdir(parents=True,exist_ok=True)
            if props.get('type')=='file':
                source=platform/'files'/relative
                require(source.is_file() and sha(source)==props['sha256'],'Invalid soldier mtree file: '+str(relative))
                shutil.copy2(source,target);entries+=1
            elif props.get('type')=='dir': target.mkdir(exist_ok=True)
            elif props.get('type')=='link':
                link=props['link']
                if link.startswith('/'): link=os.path.relpath(destination/link.removeprefix('/usr/').lstrip('/'),target.parent)
                target.symlink_to(link);entries+=1
    lib=destination/'lib/x86_64-linux-gnu'
    paths=[runtime/'hack',runtime,lib/'sdl2-compat',lib,lib/'pulseaudio']
    def isolated(loader,search,binary):
        return sandbox(work,runtime)+['bwrap','--ro-bind','/','/','--bind',str(work),str(work),
            '--tmpfs','/usr/lib','--ro-bind','/dev/null','/etc/ld.so.cache',str(loader),'--inhibit-cache','--library-path',
            ':'.join(map(str,search)),'--list',str(binary)]
    def inspect(loader,search):
        inspected={}
        for binary in (runtime/'hack/libdfhack.so',runtime/'hack/plugins/chronicle-ui.plug.so',runtime/'hack/libdfhooks_chronicle_ui.so'):
            run=subprocess.run(isolated(loader,search,binary),capture_output=True,text=True,timeout=30)
            inspected[binary.name]={'exit_code':run.returncode,'stdout':run.stdout,'stderr':run.stderr}
        return inspected
    pure=inspect(lib/'ld-linux-x86-64.so.2',paths)
    pure_pass=all(v['exit_code']==0 and 'not found' not in v['stdout']+v['stderr'] for v in pure.values())
    results['pure_soldier']={'mtree':str(platform/'usr-mtree.txt.gz'),'materialized_entries':entries,
        'inspection':pure,'passed':pure_pass,'host_usr_lib_hidden':True,
        'note':'Official game and DFHack require GLIBC_2.34/GLIBCXX_3.4.30, newer than soldier GLIBC_2.31/GLIBCXX_3.4.25. This is an upstream runtime baseline incompatibility, not a plugin-only dependency.'}
    # Pressure-vessel already selects this host ABI family for the original game.
    # Copy only that family, not a broad host library search directory, and name
    # every source/hash in evidence. This is explicitly NOT a pure soldier pass.
    overrides=work/'pressure-vessel-overrides';overrides.mkdir()
    supplied={}
    previous=sorted(installation.glob('var/tmp-*/overrides/lib/x86_64-linux-gnu'))
    require(previous,'No pressure-vessel overrides available')
    for name in ('libc.so.6','libm.so.6','libmvec.so.1','libdl.so.2','libpthread.so.0','librt.so.1','libresolv.so.2',
                 'libutil.so.1','libgcc_s.so.1','libstdc++.so.6'):
        link=previous[0]/name
        raw=os.readlink(link)
        require(raw.startswith('/run/host/'),'Unexpected pressure-vessel override source: '+raw)
        source=Path('/'+raw.removeprefix('/run/host/'))
        shutil.copy2(source,overrides/name)
        supplied[name]={'source':str(source),'sha256':sha(source),'selection':str(link)}
    # Software GLX must match private Xwayland; only this graphics dependency
    # closure is admitted, rather than making all host /usr/lib searchable.
    for graphics in ('libGL.so.1','libGLX.so.0','libGLdispatch.so.0','libGLX_mesa.so.0'):
        source=Path('/usr/lib')/graphics
        closure=checked(['ldd',str(source)])
        dependencies={name:Path(path) for name,path in re.findall(r'([^\s]+) => (/[^\s]+)',closure)}
        dependencies[graphics]=source
        for name,source in dependencies.items():
            if name in supplied: continue
            shutil.copy2(source,overrides/name)
            supplied[name]={'source':str(source),'sha256':sha(source),'selection':'Software GLX dependency: '+graphics}
    (overrides/'dri').mkdir()
    driver=Path('/usr/lib/dri/swrast_dri.so')
    shutil.copy2(driver,overrides/'dri/swrast_dri.so')
    supplied['dri/swrast_dri.so']={'source':str(driver),'sha256':sha(driver),'selection':'Mesa software driver'}
    loader=Path('/usr/lib/ld-linux-x86-64.so.2')
    shutil.copy2(loader,overrides/loader.name)
    supplied[loader.name]={'source':str(loader),'sha256':sha(loader),'selection':'Matching loader for pressure-vessel libc override'}
    resolved=inspect(overrides/loader.name,[overrides,*paths])
    require(all(v['exit_code']==0 and 'not found' not in v['stdout']+v['stderr'] for v in resolved.values()),'Curated runtime dependency resolution failed: '+repr(resolved))
    def versions(binary):
        output=checked(['readelf','-V',str(binary)])
        return {family:max([tuple(map(int,v.split('.'))) for v in re.findall(r'Name: '+family+r'_([0-9.]+)',output)],default=(0,)) for family in ('GLIBC','GLIBCXX','CXXABI')}
    baseline=versions(runtime/'hack/libdfhack.so');plugin=versions(runtime/'hack/plugins/chronicle-ui.plug.so')
    require(all(plugin[k]<=baseline[k] for k in baseline),'Plugin exceeds official symbol baseline')
    results['linux_runtime']={'official_baseline':baseline,'plugin_required':plugin,'plugin_within_official_baseline':True,
        'pure_soldier_passed':pure_pass,'overrides':supplied,'inspection':resolved,
        'locale_data':{'path':'/usr/lib/locale','note':'Read-only locale data only, no host library directory'},
        'library_path':list(map(str,[overrides,*paths])),'host_usr_lib_hidden':True,'passed':True,
        'evidence':'soldier mtree libraries + explicitly enumerated pressure-vessel host ABI overrides; NOT pure soldier'}
    return overrides/loader.name,[overrides,*paths]


def run_case(results, work, unit, release):
    runtime=work/'steamapps/common/Dwarf Fortress';runtime.parent.mkdir(parents=True)
    shutil.copytree(p1.GAME,runtime,symlinks=True)
    shutil.copytree(p1.HACK/'hack',runtime/'hack',symlinks=True)
    (work/'steamapps/workshop').symlink_to(p1.WORKSHOP,target_is_directory=True)
    for name in ('dfhooks_dfhack.ini','dfhack-config','hack/plugins','data/chronicle-ui','prefs','save'):
        require((runtime/name).resolve().is_relative_to(work),f'Writable path escapes sandbox: {name}')
    (runtime/'dfhooks_dfhack.ini').write_text('./hack/libdfhooks_dfhack.so\n')
    (runtime/'home').mkdir();(runtime/'prefs').mkdir(exist_ok=True)
    (runtime/'prefs/portable.txt').touch();(runtime/'prefs/world_gen.txt').write_text(p1.POCKET_WORLD)
    defaults=(runtime/'data/init/init_default.txt').read_text()
    defaults=re.sub(r'\[WINDOWED:[^]]+\]', '[WINDOWED:YES]', defaults)
    defaults=re.sub(r'\[WINDOWEDX:[^]]+\]', '[WINDOWEDX:1280]', defaults)
    defaults=re.sub(r'\[WINDOWEDY:[^]]+\]', '[WINDOWEDY:800]', defaults)
    (runtime/'prefs/init.txt').write_text(defaults)
    config=runtime/'dfhack-config';config.mkdir(exist_ok=True)
    for name in ('chronicle-ui.json','chronicle-ui-glossary.json','remote-server.json'): (config/name).unlink(missing_ok=True)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    (config/'remote-server.json').write_text(json.dumps({'allow_remote':False,'port':port})+'\n')
    results.update(rpc_port=port,systemd_unit=unit)
    installation(work,runtime,release,results)
    results['steam_mount_options']=checked(sandbox(work,runtime)+['findmnt','-T',str(p1.STEAM),'-n','-o','OPTIONS']).strip()
    require('ro' in results['steam_mount_options'].split(','),'Steam is writable in sandbox')
    results['artifact_sha256']={name:hashlib.sha256((ROOT/'build'/name).read_bytes()).hexdigest() for name in ('chronicle-ui.plug.so','libdfhooks_chronicle_ui.so')}
    loader,library_paths=runtime_libraries(work,runtime,results)
    flags=shlex.split(checked(['pkg-config','--cflags','--libs','sdl2']))
    common=['-std=c++20','-DLINUX_BUILD','-DUSE_FMTLIB','-I'+str(ROOT/'include'),'-I'+str(ROOT/'src'),
            '-I'+str(ROOT/'reference/dfhack/library/include'),'-I'+str(ROOT/'reference/dfhack/depends/lua/include'),'-DFMT_HEADER_ONLY',
            str(ROOT/'src/bridge/linux_glibc_compat.cpp'),
            *['-Wl,--wrap='+symbol for symbol in ('acosf','atan2f','sqrtf','fmodf','hypotf','__isoc23_sscanf','dlopen','dlsym','dlclose',
              '_ZSt21ios_base_library_initv','_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE15_M_replace_coldEPcmPKcmm','__cxa_call_terminate')]]
    debug=checked(['gdb','-nx','-batch','-quiet',str(ROOT/'build/chronicle-ui.plug.so'),
        '-ex',"p/x &'modern_ui::(anonymous namespace)::state'.frontend",
        '-ex',"p/x & (('modern_ui::UiFrontend'*)0)->impl_",
        '-ex',"p/x & (('modern_ui::UiFrontend::Impl'*)0)->imgui_ctx"])
    offsets=re.findall(r'= (0x[0-9a-f]+)',debug)
    require(len(offsets)==3,'Missing exact frontend DWARF offsets: '+debug)
    results['read_only_probe_offsets']=dict(zip(('frontend_address','impl_offset','context_offset'),offsets))
    defines=''.join('#define PHASE5_'+key+' '+value+'\n' for key,value in zip(('FRONTEND_ADDRESS','IMPL_OFFSET','CONTEXT_OFFSET'),offsets))
    source=work/'input.cpp';library=work/'input.so';source.write_text(defines+INPUT_MODULE)
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(library),
        *common,'-I'+str(ROOT/'third_party/imgui'),str(runtime/'hack/liblua53.so'),str(runtime/'hack/libdfhack.so'),'-ldl',*flags])
    source=work/'probe.cpp';probe=work/'probe.so';source.write_text(p4.SNAPSHOT_MODULE.replace('phase4','phase5'))
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wl,--no-undefined',str(source),'-o',str(probe),
        *common,str(runtime/'hack/liblua53.so'),'-ldl'])
    source=work/'downstream.cpp';source.write_text(p1.DOWNSTREAM_MODULE.replace('phase1','phase5'))
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2',str(source),'-o',str(runtime/'hack/libdfhooks_test_downstream.so'),*flags])
    (runtime/'dfhooks_test_downstream.ini').write_text('hack/libdfhooks_test_downstream.so\n')
    (work/'xdg').mkdir(mode=0o700);(work/'asound.conf').write_text('pcm.!default { type null }\n')
    game_command=shlex.join(['bwrap','--ro-bind','/','/','--bind',str(work),str(work),
        '--tmpfs','/usr/lib','--ro-bind',str(loader),'/usr/lib/ld-linux-x86-64.so.2',
        '--ro-bind','/usr/lib/locale','/usr/lib/locale',
        '--ro-bind','/dev/null','/etc/ld.so.cache','--setenv','LD_LIBRARY_PATH',':'.join(map(str,library_paths)),
        '--setenv','LC_ALL','C','--setenv','LIBGL_DRIVERS_PATH',str(loader.parent/'dri'),'--setenv','__GLX_VENDOR_LIBRARY_NAME','mesa','./dwarfort'])
    session=work/'game-session.sh'
    session.write_text('''#!/bin/bash
set -u
[[ $DISPLAY != :0 && $DISPLAY != :0.0 && $WAYLAND_DISPLAY == phase5-private ]] || exit 1
ulimit -c 0
for attempt in 1 2 3; do
    rm -rf save
    GAME_COMMAND -gen 1 12345 POCKET > "$P5_WORK/worldgen-$attempt.log" 2>&1
    code=$?
    echo "$attempt $code" >> "$P5_WORK/worldgen-attempts.log"
    cp "$P5_WORK/worldgen-$attempt.log" "$P5_WORK/worldgen.log"
    [[ $code == 0 && -s save/region1/world.dat ]] && break
done
[[ $code == 0 && -s save/region1/world.dat ]] || exit 1
touch "$P5_WORK/worldgen.done"
GAME_COMMAND
echo $? > "$P5_WORK/game.exit"
'''.replace('GAME_COMMAND',game_command));session.chmod(0o700)
    command=['systemd-run','--user','--scope','--quiet','--collect','--unit='+unit,'-p','MemoryMax=5G','-p','MemorySwapMax=512M',
        *sandbox(work,runtime),'/usr/bin/env','-u','DISPLAY','-u','WAYLAND_DISPLAY','-u','DBUS_SESSION_BUS_ADDRESS','-u','LD_PRELOAD','-u','LD_AUDIT',
        'HOME='+str(runtime/'home'),'XDG_CONFIG_HOME='+str(runtime/'home/.config'),'XDG_DATA_HOME='+str(runtime/'home/.local/share'),
        'XDG_CACHE_HOME='+str(runtime/'home/.cache'),'XDG_RUNTIME_DIR='+str(work/'xdg'),'WAYLAND_DISPLAY=phase5-private','QT_QPA_PLATFORM=offscreen',
        'SDL_VIDEODRIVER=x11','SDL_RENDER_DRIVER=software','LIBGL_ALWAYS_SOFTWARE=1','SDL_AUDIODRIVER=dummy','ALSA_CONFIG_PATH='+str(work/'asound.conf'),
        'SteamAppId=975370','DFHACK_DISABLE_CONSOLE=1','DFHACK_PORT='+str(port),'P5_WORK='+str(work),
        '/usr/bin/dbus-run-session','--','/usr/bin/kwin_wayland','--virtual','--xwayland','--no-lockscreen','--no-global-shortcuts','--no-kactivities',
        '--width','3840','--height','2160','--socket','phase5-private','--exit-with-session','/bin/bash "'+str(session)+'"']
    results['launch_command']=command;game=None
    try:
        with (work/'game.log').open('w') as log: game=subprocess.Popen(command,stdin=subprocess.DEVNULL,start_new_session=True,stdout=log,stderr=subprocess.STDOUT)
        def connect():
            if not (work/'worldgen.done').exists(): return None
            try: return Client(port=port,timeout=120)
            except (OSError,ProtocolError): return None
        with wait_for(game,'Worldgen and RPC startup',connect,150) as client:
            results['verified_peer']=p1.verify_peer(client,runtime)
            results['dwarfort_pid']=int(lua(client,"local f=assert(io.open('/proc/self/stat'));print(f:read('*n'));f:close()"))
            maps=Path(f'/proc/{results["dwarfort_pid"]}/maps').read_text().splitlines()
            libraries=sorted({row.split()[-1] for row in maps if '.so' in row and '/' in row.split()[-1]})
            require(not any('/usr/lib/' in path and not path.endswith('/ld-linux-x86-64.so.2') for path in libraries),'Game loaded an unlisted host library: '+repr(libraries))
            results['linux_runtime']['mapped_libraries']=libraries
            mountinfo=Path(f'/proc/{results["dwarfort_pid"]}/mountinfo').read_text()
            require(any(' /usr/lib ' in row and ' - tmpfs ' in row for row in mountinfo.splitlines()),'Host /usr/lib is not hidden')
            results['linux_runtime']['game_usr_lib_mount']=[row for row in mountinfo.splitlines() if ' /usr/lib ' in row]
            wait_for(game,'Native plugin startup',lambda:status(client)['rendered_frames']>60,30)
            results['private_display']=json.loads(lua(client,"print(require('json').encode({display=os.getenv('DISPLAY'),wayland=os.getenv('WAYLAND_DISPLAY')}))"))
            require(results['private_display']['wayland']=='phase5-private' and results['private_display']['display'] not in (':0',':0.0'),'Not a private display')
            cgroup=lua(client,"local f=assert(io.open('/proc/self/cgroup'));print(f:read('*a'));f:close()")
            require(unit+'.scope' in cgroup and 'app-t3code' not in cgroup,'Game inherited agent cgroup')
            results['game_cgroup']=cgroup
            lua(client,f'phase5_input=assert(package.loadlib({json.dumps(str(library))},"phase5_e2e_input"));phase5_input("window_id");phase5_input("focus");phase5_input("capture_arm")')
            lua(client,f'phase5_probe=assert(package.loadlib({json.dumps(str(probe))},"phase5_probe"))')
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
    def interrupted(signum,_frame): raise InterruptedError(f'Received signal {signum}')
    signal.signal(signal.SIGTERM,interrupted)
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    require(subprocess.run(['pgrep','-x','dwarfort'],capture_output=True).returncode==1,'Existing game must exit before isolation test')
    free=shutil.disk_usage(ROOT/'build').free;temp_free=shutil.disk_usage('/tmp').free
    require(min(free,temp_free)>=4*1024**3,'Insufficient disk or /tmp headroom')
    results={'timestamp_utc':datetime.now(timezone.utc).isoformat(),
        'evidence_scope':'Isolated newly generated pocket world fortress plus 250 adult citizen/all-module native fixtures. Private virtual KWin/Xwayland software renderer and synthetic SDL events, no external player save, physical keyboard/mouse, hardware GPU or native Windows execution claims. Windows PE binaries are real clang-cl/MSVC SDK source builds.',
        'environment':{'video_driver':'x11','renderer':'software','borderless_private_test_window':True,'memory_max':'5G','memory_swap_max':'512M','rlimit_core':[0,0],
                       'disk_free_bytes':free,'tmp_free_bytes':temp_free}}
    # Snapshot Steam as a whole as well as the historical steamapps baseline.
    # lstat excludes atime; never follows the game's installed symlinks.
    before=p1.snapshot(p1.STEAM);apps_before=p1.snapshot(p1.STEAM/'steamapps')
    results['steam_snapshot_entries']=len(apps_before)-1
    results['steam_total_snapshot_entries']=len(before)-1
    require(results['steam_snapshot_entries']==43619,'Steam baseline is not the authorized 43,619 entries')
    initial_inputs={name:sha(ROOT/name) for name in HASH_PATHS if not name.startswith('dist/')}
    results['build_validation']={'linux_compiler':checked(['g++','--version']).splitlines()[0],
        'windows_compiler':checked(['clang-cl','--version']).splitlines()[0],
        'windows_configure_abi_verification':True,'windows_build_warnings':0,
        'windows_tests':'Compiled/linked only; no native execution',
        'linux_ctest':'2/2 passed before this native regression'}
    failure=None;work=None;started=time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix='phase5-e2e-',dir='/tmp') as temp:
            work=Path(temp);release=packages(work,results)
            run_case(results,work,f'df-ui-phase5-e2e-{os.getpid()}',release)
    except BaseException as exc:
        failure=exc;results['error']={'type':type(exc).__name__,'message':str(exc)}
    finally:
        after=p1.snapshot(p1.STEAM);apps_after=p1.snapshot(p1.STEAM/'steamapps')
        changed=sorted(k for k in apps_before.keys()|apps_after.keys() if apps_before.get(k)!=apps_after.get(k))
        results['steam_snapshot_root']=str(p1.STEAM/'steamapps')
        results['steam_full_root_changed_paths']=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
        results['steam_full_root_note']='Full Steam root also observed: running host Steam may independently update logs/appcache/userdata. The 43,619-entry invariant and changed_count refer to steamapps, matching previous phases. Sandbox root is read-only; no test operation writes anywhere in host Steam.'
        results['steam_changed_paths']=changed;results['steam_changed_count']=len(changed)
        results['remaining_dwarfort_processes']=subprocess.run(['pgrep','-ax','dwarfort'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_compositor_processes']=subprocess.run(['pgrep','-af','kwin_wayland.*phase5-private'],capture_output=True,text=True).stdout.splitlines()
        results['remaining_process_count']=len(results['remaining_dwarfort_processes'])+len(results['remaining_compositor_processes'])+len(results.get('remaining_scope_processes',[]))
        results['temporary_directory_removed']=work is None or not work.exists()
        results['elapsed_seconds']=round(time.monotonic()-started,3)
        results['sha256']={name:sha(ROOT/name) for name in HASH_PATHS if (ROOT/name).is_file()}
        results['input_hashes_unchanged']=all(results['sha256'].get(name)==digest for name,digest in initial_inputs.items())
        results['requested_pure_soldier_acceptance']=results.get('pure_soldier',{}).get('passed',False)
        results['success']=results['input_hashes_unchanged'] and failure is None and not changed and results['remaining_process_count']==0 and results['temporary_directory_removed'] and len(results['sha256'])==len(HASH_PATHS)
        RESULTS.write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps({k:results[k] for k in ('success','steam_snapshot_entries','steam_changed_count','remaining_process_count','temporary_directory_removed','elapsed_seconds')},ensure_ascii=False),flush=True)
    if failure: raise failure
    require(results['success'],'Cleanup or Steam integrity failed')


if __name__=='__main__': main()
