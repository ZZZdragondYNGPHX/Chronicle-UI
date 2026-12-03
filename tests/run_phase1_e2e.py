#!/usr/bin/env python3
"""Real, headless Phase 1 integration test. All game writes stay in a disposable copy.

Requires the normal CMake artifacts in build/, bwrap, a user systemd manager,
and the installed Steam game/DFHack/DFCN workshop files (read-only).
No preload or alternate plugin loader is used. A temporary Lua C module queues
SDL input and installs a render-thread-only pre-present pixel readback probe
*after* normal startup assertions have passed.
"""
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'tools/dfhack-mcp'))
from dfhack_rpc import Client, ProtocolError

STEAM = Path('/home/henry/.local/share/Steam')
GAME = STEAM / 'steamapps/common/Dwarf Fortress'
HACK = STEAM / 'steamapps/common/DFHack'
WORKSHOP = STEAM / 'steamapps/workshop'
STEAM_LIBS = STEAM / 'steamapps/common/SteamLinuxRuntime/steam-runtime/usr/lib/x86_64-linux-gnu'
RESULTS = ROOT / 'tests/phase1_e2e_results.json'
CONFIG_KEYS = ('theme', 'glossary_mode', 'ui_scale', 'hud_visible')

POCKET_WORLD = '''
[WORLD_GEN]
[TITLE:POCKET]
[DIM:17:17]
[END_YEAR:2]
[BEAST_END_YEAR:2:0]
[TOTAL_CIV_NUMBER:5]
[SITE_CAP:30]
[ELEVATION:1:400:400:400]
[RAINFALL:0:100:400:400]
[TEMPERATURE:25:75:400:400]
[DRAINAGE:0:100:400:400]
[VOLCANISM:0:100:400:400]
[SAVAGERY:0:100:400:400]
[ELEVATION_FREQUENCY:1:1:1:1:1:1]
[RAINFALL_FREQUENCY:1:1:1:1:1:1]
[DRAINAGE_FREQUENCY:1:1:1:1:1:1]
[TEMPERATURE_FREQUENCY:1:1:1:1:1:1]
[SAVAGERY_FREQUENCY:1:1:1:1:1:1]
[VOLCANISM_FREQUENCY:1:1:1:1:1:1]
[MINERAL_SCARCITY:100]
[EMBARK_POINTS:1504]
[CAVERN_LAYER_COUNT:3]
[CAVERN_LAYER_OPENNESS_MIN:0]
[CAVERN_LAYER_OPENNESS_MAX:100]
[CAVERN_LAYER_PASSAGE_DENSITY_MIN:0]
[CAVERN_LAYER_PASSAGE_DENSITY_MAX:100]
[CAVERN_LAYER_WATER_MIN:0]
[CAVERN_LAYER_WATER_MAX:100]
[LEVELS_ABOVE_GROUND:15]
[LEVELS_ABOVE_LAYER_1:5]
[LEVELS_ABOVE_LAYER_2:1]
[LEVELS_ABOVE_LAYER_3:1]
[LEVELS_ABOVE_LAYER_4:1]
[LEVELS_ABOVE_LAYER_5:2]
[LEVELS_AT_BOTTOM:1]
[HAVE_BOTTOM_LAYER_1:1]
[HAVE_BOTTOM_LAYER_2:1]
[PEAK_NUMBER_MIN:1]
[PARTIAL_OCEAN_EDGE_MIN:0]
[VOLCANO_MIN:0]
[MOUNTAIN_CAVE_MIN:0]
[NON_MOUNTAIN_CAVE_MIN:0]
[MYTHICAL_SITE_NUM:0]
[TOTAL_CIV_POPULATION:1000]
[ELEVATION_RANGES:0:0:0]
[RAIN_RANGES:0:0:0]
[DRAINAGE_RANGES:0:0:0]
[SAVAGERY_RANGES:0:0:0]
[VOLCANISM_RANGES:0:0:0]
[GOOD_SQ_COUNTS:0:0:0]
[EVIL_SQ_COUNTS:0:0:0]
[RIVER_MINS:0:0]
[REGION_COUNTS:SWAMP:0:0:0]
[REGION_COUNTS:DESERT:0:0:0]
[REGION_COUNTS:FOREST:0:0:0]
[REGION_COUNTS:MOUNTAINS:0:0:0]
[REGION_COUNTS:OCEAN:0:0:0]
[REGION_COUNTS:GLACIER:0:0:0]
[REGION_COUNTS:TUNDRA:0:0:0]
[REGION_COUNTS:GRASSLAND:0:0:0]
[REGION_COUNTS:HILLS:0:0:0]
'''

# SDL input goes through the actual game event loop and native dfhooks chain.
# The separate render probe runs below the production render hook, before Present;
# it accesses SDL renderer/window data only, never simulation data.
INPUT_MODULE = r'''
#include <SDL.h>
// DFHack builds Lua as C++; use its matching C++ symbols, not another library's
// process-global C Lua API (which can accept the pointer but misread its stack).
#include "lua.h"
#include "lauxlib.h"
#include <cstring>
#include <vector>
#include <algorithm>
#include "VTableInterpose.h"
#include "df/renderer_2d.h"
#include <atomic>
#include <set>
#include <mutex>
#include <sstream>
#include <dlfcn.h>
static std::atomic<bool> capture_requested{false};
static std::atomic<int> warp_x{-1},warp_y{-1};
static std::mutex capture_mutex;
static std::string capture_json="{}";
struct CaptureProbe : df::renderer_2d {
    typedef df::renderer_2d interpose_base;
    DEFINE_VMETHOD_INTERPOSE(void,render,()) {
        const int requested_x=warp_x.exchange(-1);
        if(requested_x>=0) SDL_WarpMouseInWindow(static_cast<SDL_Window*>(this->window),requested_x,warp_y.load());
        if(capture_requested.exchange(false)) {
            auto renderer=static_cast<SDL_Renderer*>(this->sdl_renderer);
            SDL_RendererInfo info{}; SDL_GetRendererInfo(renderer,&info);
            int ox=0,oy=0;SDL_RenderLogicalToWindow(renderer,0,0,&ox,&oy);
            int ex=0,ey=0;SDL_RenderLogicalToWindow(renderer,40,38,&ex,&ey);
            SDL_Rect region{ox+8,oy+7,std::max(1,ex-ox-8),std::max(1,ey-oy-14)};
            int lw,lh;SDL_RenderGetLogicalSize(renderer,&lw,&lh);
            SDL_RenderSetLogicalSize(renderer,0,0);
            std::vector<Uint32> pixels(region.w*region.h);
            const int code=SDL_RenderReadPixels(renderer,&region,SDL_PIXELFORMAT_ARGB8888,pixels.data(),region.w*4);
            // At scale 1.5 both rows start at the same fixed left padding.
            // Compare only the first character 民 / 职, with no preceding widget.
            const SDL_Rect glyph_regions[]={{15,9,24,24},{15,60,24,24}};
            std::vector<Uint32> glyphs[2];int glyph_codes[2]{};int glyph_bright[2]{};
            for(int i=0;i<2;++i) {
                glyphs[i].resize(24*24);
                glyph_codes[i]=SDL_RenderReadPixels(renderer,&glyph_regions[i],SDL_PIXELFORMAT_ARGB8888,glyphs[i].data(),24*4);
                for(auto p:glyphs[i]) if(((p>>16)&255)>150&&((p>>8)&255)>140&&(p&255)>120) ++glyph_bright[i];
            }
            SDL_RenderSetLogicalSize(renderer,lw,lh);
            std::set<Uint32> colors;int bright=0,edges=0;
            for(auto p:pixels) { colors.insert(p&0xffffff);int r=(p>>16)&255,g=(p>>8)&255,b=p&255;
                if(r>110&&g>100&&b>75) {++bright;if(r<230&&g<225) ++edges;} }
            std::ostringstream out;out<<"{\"driver\":\""<<SDL_GetCurrentVideoDriver()<<"\",\"renderer\":\""<<info.name
                <<"\",\"flags\":"<<info.flags<<",\"read_code\":"<<code<<",\"distinct_colors\":"<<colors.size()
                <<",\"bright_glyph_pixels\":"<<bright<<",\"edge_pixels\":"<<edges<<",\"region\":["<<region.x<<","<<region.y<<","<<region.w<<","<<region.h<<"],\"chinese_labels\":[";
            for(int i=0;i<2;++i) {
                if(i) out<<",";
                out<<"{\"label\":\""<<(i==0?"民":"职")<<"\",\"read_code\":"<<glyph_codes[i]
                    <<",\"region\":["<<glyph_regions[i].x<<","<<glyph_regions[i].y<<",24,24],\"bright_glyph_pixels\":"<<glyph_bright[i]<<",\"pixels\":[";
                for(size_t j=0;j<glyphs[i].size();++j) {if(j) out<<",";out<<(glyphs[i][j]&0xffffff);}
                out<<"]}";
            }
            out<<"]}";
            std::lock_guard<std::mutex> lock(capture_mutex);capture_json=out.str();
        }
        INTERPOSE_NEXT(render)();
    }
};
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(CaptureProbe,render,-100);

extern "C" int phase1_e2e_input(lua_State* L) {
    const char* kind = luaL_checkstring(L, 1);
    static Uint32 window_id=0;
    if (!std::strcmp(kind, "window_id")) {
        SDL_Window* window=SDL_GetKeyboardFocus();
        if (!window) {
            for (Uint32 id=1; id<256; ++id)
                if (SDL_Window* candidate=SDL_GetWindowFromID(id)) window=candidate;
        }
        if (!window) return luaL_error(L, "No game SDL window");
        window_id=SDL_GetWindowID(window);
        lua_pushinteger(L, window_id);
        return 1;
    }
    // Avoid renderer/window-size queries that can marshal to the main thread
    // while DFHack RPC holds CoreSuspender. SDL_PushEvent is thread-safe.
    if (!std::strcmp(kind,"chain")) {
        Dl_info info{};void* handle=dlopen("./libdfhooks.so",RTLD_NOLOAD|RTLD_LAZY);
        dladdr(dlsym(handle,"dfhooks_sdl_event"),&info);
        // Installed 53.17 ChainLoader ABI: vector<LibWrapper*>; each wrapper
        // holds vptr, dlopen handle, priority and seven hook function pointers.
        // Locate its private chain symbol with nm; inspect only, never mutate.
        auto chain=*reinterpret_cast<void***>(static_cast<char*>(info.dli_fbase)+luaL_checkinteger(L,2));
        auto begin=reinterpret_cast<void**>(chain[0]);auto end=reinterpret_cast<void**>(chain[1]);
        std::ostringstream out;
        for(auto it=begin;it!=end;++it) {auto p=static_cast<char*>(*it);void* event=*reinterpret_cast<void**>(p+64);Dl_info library{};dladdr(event,&library);out<<*reinterpret_cast<int*>(p+16)<<":"<<(library.dli_fname?library.dli_fname:"null")<<"\n";}
        dlclose(handle);lua_pushstring(L,out.str().c_str());return 1;
    }
    if (!std::strcmp(kind,"warp")) {
        warp_y.store(luaL_checkinteger(L,3));warp_x.store(luaL_checkinteger(L,2));return 0;
    }
    if (!std::strcmp(kind,"capture_arm")) {
        if(!INTERPOSE_HOOK(CaptureProbe,render).apply()) return luaL_error(L,"capture hook failed");
        capture_requested.store(true);return 0;
    }
    if (!std::strcmp(kind,"capture_read")) {
        std::lock_guard<std::mutex> lock(capture_mutex);lua_pushstring(L,capture_json.c_str());return 1;
    }
    if (!std::strcmp(kind,"hook_state")) {
        std::ostringstream out;out<<"{";
        auto vtable=*reinterpret_cast<void***>(luaL_checkinteger(L,2));
        const int indices[]={DFHack::vmethod_pointer_to_idx(&df::renderer_2d::render),DFHack::vmethod_pointer_to_idx(&df::renderer_2d::get_precise_mouse_coords)};
        for(int i=0;i<2;++i) {
            Dl_info info{};dladdr(vtable[indices[i]],&info);
            if(i) out<<",";out<<"\""<<(i==0?"render":"mouse")<<"\":\""<<(info.dli_fname?info.dli_fname:"")<<"\"";
        }
        void* handle=dlopen("./hack/libdfhooks_test_downstream.so",RTLD_NOLOAD|RTLD_LAZY);
        auto loops=reinterpret_cast<unsigned long long(*)()>(dlsym(handle,"phase1_loop_count"));
        out<<",\"sdl_loops\":"<<loops()<<"}";dlclose(handle);
        lua_pushstring(L,out.str().c_str());return 1;
    }
    SDL_Event e{};
    if (!std::strcmp(kind, "key")) {
        e.type = lua_toboolean(L, 3) ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = window_id;
        e.key.state = e.type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.key.keysym.sym=lua_isnumber(L,2)?luaL_checkinteger(L,2):SDL_GetKeyFromName(luaL_checkstring(L,2));
        e.key.keysym.scancode=SDL_GetScancodeFromKey(e.key.keysym.sym);
        e.key.keysym.mod = static_cast<Uint16>(luaL_optinteger(L, 4, 0));
        e.key.repeat = static_cast<Uint8>(luaL_optinteger(L, 5, 0));
    } else if (!std::strcmp(kind,"batch_down")) {
        e.type=SDL_MOUSEMOTION;e.motion.windowID=window_id;
        e.motion.x=luaL_checkinteger(L,2);e.motion.y=luaL_checkinteger(L,3);
        SDL_Event down{};down.type=SDL_MOUSEBUTTONDOWN;down.button.windowID=window_id;
        down.button.x=e.motion.x;down.button.y=e.motion.y;down.button.button=SDL_BUTTON_LEFT;down.button.state=SDL_PRESSED;down.button.clicks=1;
        SDL_Event batch[]={e,down};
        if(SDL_PeepEvents(batch,2,SDL_ADDEVENT,0,0)!=2) return luaL_error(L,"batch enqueue failed");
        return 0;
    } else if (!std::strcmp(kind, "motion")) {
        const int x=luaL_checkinteger(L, 2), y=luaL_checkinteger(L, 3);
        e.type = SDL_MOUSEMOTION;
        e.motion.windowID = window_id;
        e.motion.x=x; e.motion.y=y;
    } else if (!std::strcmp(kind, "focus")) {
        e.type=SDL_WINDOWEVENT; e.window.windowID=window_id;
        e.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        if (SDL_PushEvent(&e) != 1) return luaL_error(L, "Focus event rejected");
        e.window.event=SDL_WINDOWEVENT_ENTER;
    } else if (!std::strcmp(kind, "button")) {
        e.type = lua_toboolean(L, 4) ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        e.button.windowID = window_id;
        e.button.button=SDL_BUTTON_LEFT;
        e.button.state = e.type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.button.x=luaL_checkinteger(L, 2); e.button.y=luaL_checkinteger(L, 3);
        e.button.clicks=1;
    } else return luaL_error(L, "Unknown input type");
    if (SDL_PushEvent(&e) != 1) return luaL_error(L, "SDL_PushEvent: %s", SDL_GetError());
    lua_pushboolean(L, true);
    return 1;
}
'''


DOWNSTREAM_MODULE = r'''
#include <SDL.h>
#include <cstdio>
#include <atomic>
static std::atomic<unsigned long long> loops{0};
extern "C" {
void dfhooks_sdl_loop() { ++loops; }
unsigned long long phase1_loop_count() { return loops.load(); }
int dfhooks_priority=0;
bool dfhooks_sdl_event(SDL_Event* e) {
    if(e&&(e->type==SDL_KEYDOWN||e->type==SDL_KEYUP)) {
        if(FILE* f=std::fopen("phase1-downstream.jsonl","a")) {
            std::fprintf(f,"{\"key\":%d,\"mod\":%u,\"type\":\"%s\",\"repeat\":%u}\n",e->key.keysym.sym,e->key.keysym.mod,e->type==SDL_KEYDOWN?"down":"up",e->key.repeat);std::fclose(f);
        }
    }
    return false;
}
}
'''


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def snapshot(path):
    """Match the PoC's lstat snapshot, also recording permissions and ctime.

    atime is intentionally excluded: reading the installation is allowed.
    Directory symlinks are recorded but never recursively followed.
    """
    records = {}
    for p in [path, *sorted(path.rglob('*'))]:
        st = p.lstat()
        records[str(p.relative_to(path))] = (
            st.st_mode, st.st_size, st.st_mtime_ns, st.st_ctime_ns,
            os.readlink(p) if p.is_symlink() else None)
    return records


def checked(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, timeout=60, **kwargs)
    require(result.returncode == 0,
            f'Command failed ({result.returncode}): {shlex.join(map(str, command))}\n{result.stdout}\n{result.stderr}')
    return result.stdout


def sandbox(work, runtime):
    return ['bwrap', '--ro-bind', '/', '/', '--bind', str(work), str(work),
            '--dev', '/dev', '--dev-bind', '/dev/dri', '/dev/dri', '--proc', '/proc', '--tmpfs', '/tmp', '--perms', '1777', '--dir', '/tmp/.X11-unix',
            '--chdir', str(runtime)]


def install(action, work, runtime, dfhack=None):
    # Protect the real Steam directories even if an installer regression occurs.
    return checked(sandbox(work, runtime) + [
        'bash', str(ROOT / 'scripts/install_mod.sh'), action,
        '--game-dir', str(runtime), '--dfhack-dir', str(dfhack or runtime),
        '--build-dir', str(ROOT / 'build')])


def installation_status(expected, work, runtime):
    text = install('--status', work, runtime)
    rows = [line.split(maxsplit=1) for line in text.splitlines()]
    require(len(rows) == 4 and all(row[0] == expected for row in rows), text)
    expected_paths = {str(runtime / name) for name in (
        'hack/plugins/chronicle-ui.plug.so', 'hack/libdfhooks_chronicle_ui.so',
        'dfhooks_chronicle_ui.ini', 'data/chronicle-ui/i18n/zh_CN_glossary.json')}
    require({row[1] for row in rows} == expected_paths, text)
    return text.splitlines()


def rpc(client, command, args=()):
    result = client.command(command, args)
    require(result['return_code'] == 0, f'{command} {args}: {result}')
    return result


def lua(client, code):
    result = client.lua(code)
    require(result['return_code'] == 0, f'Lua failed: {result}')
    return result['text'].strip()


def verify_peer(client, runtime):
    path = lua(client, 'print(dfhack.getDFPath())')
    require(Path(path).is_absolute() and Path(path).resolve() == runtime.resolve(),
            f'RPC peer mismatch: {path!r}, expected {runtime}')
    return path


def status(client):
    return json.loads(rpc(client, 'chronicle-ui', ['status', '--json'])['text'])


def wait_for(game, label, predicate, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        require(game.poll() is None, f'Game exited during {label}: {game.returncode}')
        value = predicate()
        if value:
            return value
        time.sleep(0.05)
    raise TimeoutError(label)


def advance(client, game, baseline=None, count=3):
    if baseline is None:
        baseline = status(client)['rendered_frames']
    return wait_for(game, 'UI frame advancement',
                    lambda: (s if (s := status(client))['rendered_frames'] >= baseline + count else None))


def base_frames(client, game, count=4):
    # This game timestamp updates in the real renderer even while the plugin is
    # disabled or unloaded. Plugin rendered_frames must stop in that state.
    values = [int(lua(client, 'print(df.global.enabler.gframe_last)'))]
    def step():
        value = int(lua(client, 'print(df.global.enabler.gframe_last)'))
        if value != values[-1]:
            values.append(value)
        return values if len(values) >= count + 1 else None
    return wait_for(game, 'Base game graphics frames', step)


def consistent_config(client, runtime, expected):
    live = status(client)
    saved = json.loads((runtime / 'dfhack-config/chronicle-ui.json').read_text())
    for key in CONFIG_KEYS:
        require(live[key] == saved[key], f'Config mismatch {key}: {live} / {saved}')
    for key, value in expected.items():
        require(live[key] == value, f'Unexpected {key}: {live[key]} != {value}')
    require(live['active_font_path'] and live['active_font_path'] != '(ImGui Default)',
            f'CJK font unavailable: {live}')
    return {'status': live, 'saved': saved}


def shutdown(port, runtime):
    with Client(port=port) as client:
        # The path check and destructive command MUST share this TCP connection.
        path = verify_peer(client, runtime)
        try:
            response = client.command('die')
        except (OSError, ProtocolError) as exc:
            response = {'closed_connection': type(exc).__name__, 'message': str(exc)}
        return {'verified_peer': path, 'response': response}


def fortress_case(results, client, game, runtime, work, key):
    def state():
        return json.loads(lua(client, r'''
local s=dfhack.gui.getCurViewscreen(true)
local r={screen=tostring(s._type),focus=dfhack.gui.getCurFocus(),widgets={}}
local function walk(w,depth)
    if depth>12 then return end
    local ok=pcall(function()
        if w.name and w.flag.VISIBILITY_VISIBLE then
            table.insert(r.widgets,{name=w.name,rect={w.rect.x1,w.rect.y1,w.rect.x2,w.rect.y2},type=tostring(w._type)})
        end
        for _,c in ipairs(dfhack.gui.getWidgetChildren(w) or {}) do walk(c,depth+1) end
    end)
end
walk(s.widgets,0)
if df.viewscreen_titlest:is_instance(s) then r.mode=s.mode;r.selected=s.selected;r.regions=#s.region_choice;r.gametypes=#s.gametype end
print(require('json').encode(r))
'''))
    symbols=checked(['nm', '-C', str(runtime/'libdfhooks.so')])
    chain_offset=int(next(row.split()[0] for row in symbols.splitlines() if row.endswith(' b chain')),16)
    chain=lua(client,f'print(phase1_input("chain",{chain_offset}))').splitlines()
    results['native_hook_chain']=chain
    require([int(row.split(':',1)[0]) for row in chain]==[200,100,0],str(chain))
    require(len({row.split(':',1)[1] for row in chain})==3,'Duplicate hook registration')
    display=json.loads(lua(client,"print(require('json').encode({display=os.getenv('DISPLAY'),wayland=os.getenv('WAYLAND_DISPLAY'),xdg=os.getenv('XDG_RUNTIME_DIR')}))"))
    results['private_display']=display
    require(display['display'] not in (':0',':0.0') and display['wayland']=='phase1-private' and Path(display['xdg']).is_relative_to(work),str(display))
    results['fortress_navigation']=[state()]
    lua(client, r'''
function phase1_native_click(x,y)
    local gps=df.global.gps
    gps.precise_mouse_x=x;gps.precise_mouse_y=y
    gps.mouse_x=math.floor(x/8)
    gps.mouse_y=math.floor(y/12)
    require('gui').simulateInput(dfhack.gui.getCurViewscreen(true),'_MOUSE_L')
end
''')
    def native_click(x,y):
        lua(client,f'phase1_native_click({x},{y})')
        advance(client,game,count=8)
        results['fortress_navigation'].append(state())
    # These are original 53.17 controls at the private 1280x800 framebuffer.
    native_click(630,442)  # Start new game in existing world
    native_click(630,442)  # Generated region1
    wait_for(game,'Choose game type',lambda: 'choose_game_type' in state()['focus'],timeout=30)
    native_click(630,286)  # Fortress
    wait_for(game,'Choose embark site',lambda: 'choose_start_site' in state()['focus'],timeout=30)
    native_click(630,286)  # On your own! Okay
    native_click(630,400)  # Zoom into land in region1
    native_click(910,766)  # Embark tool
    native_click(630,400)  # Place 4x4 embark
    native_click(60,82)    # Confirm native aquifer/saltwater warning, if present
    wait_for(game,'Embark equipment screen',lambda: 'setupdwarfgame' in state()['screen'],timeout=30)
    native_click(90,214)   # Play now! Original default loadout
    wait_for(game,'Real fortress loaded',lambda: status(client)['map_loaded'],timeout=75)
    # Dismiss the native arrival message without modifying the view hierarchy.
    lua(client, 'require("gui").simulateInput(dfhack.gui.getCurViewscreen(true),"LEAVESCREEN")')
    advance(client,game,count=20)
    loaded=status(client)
    results['fortress_status']=loaded
    require(loaded['world_loaded'] and loaded['map_loaded'] and loaded['in_dwarfmode_default'],str(loaded))
    require(loaded['citizens']==7 and loaded['food']>0 and loaded['drinks']>0,str(loaded))
    ingredients=json.loads(lua(client, "local w=df.global.world;local r={};for _,k in ipairs({'FOOD','DRINK','PLANT','MEAT','FISH'}) do local n=0;for _,i in ipairs(w.items.other[k]) do n=n+i:getStackSize() end;r[k]=n end;print(require('json').encode(r))"))
    results['native_food_stocks']=ingredients
    require(ingredients['FOOD']==0 and ingredients['DRINK']>0 and ingredients['PLANT']+ingredients['MEAT']+ingredients['FISH']>0,str(ingredients))
    require(loaded['food']==60 and loaded['drinks']==60,str(loaded))
    rpc(client,'chronicle-ui',['scale','1.5'])
    advance(client,game,count=8)
    lua(client,'phase1_input("capture_arm")')
    advance(client,game,count=4)
    pixels=json.loads(lua(client,'print(phase1_input("capture_read"))'))
    pixels['font_source']=loaded['active_font_path']
    pixels['sample']='Fixed-left first characters 民 / 职 in row 1 / row 2 at scale 1.5, without preceding widgets; pre-present readback'
    results['cjk_pixels']=pixels
    require(pixels['driver'] in ('wayland','x11') and pixels['read_code']==0 and pixels['distinct_colors']>20 and pixels['bright_glyph_pixels']>15 and pixels['edge_pixels']>5,str(pixels))
    labels=pixels['chinese_labels']
    for label in labels:
        require(label['read_code']==0 and label['bright_glyph_pixels']>30,str(label))
        raw=bytes(channel for pixel in label['pixels'] for channel in ((pixel>>16)&255,(pixel>>8)&255,pixel&255))
        label['sha256']=hashlib.sha256(raw).hexdigest()
        mask=bytes(((p>>16)&255)>150 and ((p>>8)&255)>140 and (p&255)>120 for p in label['pixels'])
        label['brightness_mask_sha256']=hashlib.sha256(mask).hexdigest()
    require(labels[0]['pixels']!=labels[1]['pixels'] and labels[0]['sha256']!=labels[1]['sha256'] and labels[0]['brightness_mask_sha256']!=labels[1]['brightness_mask_sha256'],'Chinese labels degraded to identical .notdef boxes')
    for label in labels: del label['pixels']
    pixels['distinct_chinese_glyphs']=True
    rpc(client,'chronicle-ui',['scale','1.0'])
    advance(client,game,count=8)
    # Prove downstream delivery with deltas, excluding earlier hotkey exercises.
    def downstream():
        path=runtime/'phase1-downstream.jsonl'
        return [json.loads(row) for row in path.read_text().splitlines()] if path.exists() else []
    baseline=len(downstream())
    for name in ('F1','F5','F6','F8'): key(name,mod=1)
    key('F9',autorepeat=True);key('F10',autorepeat=True);key('F10',autorepeat=True);key('F9',autorepeat=True)
    observed=downstream()[baseline:]
    results['downstream_hotkeys']={'priority':0,'events':observed}
    expected={1073741882,1073741886,1073741887,1073741889}
    for group,codes in (('reserved',expected),('modern',{1073741890,1073741891})):
        for kind in ('down','up'):
            results['downstream_hotkeys'][group+'_key'+kind+'s']=sum(row['key'] in codes and row['type']==kind for row in observed)
    results['downstream_hotkeys']['passed'] = (
        {row['key'] for row in observed}==expected and len(observed)==8
        and all(row['mod']&1 and row['repeat']==0 for row in observed)
        and all(results['downstream_hotkeys']['reserved_key'+kind+'s']==4
                and results['downstream_hotkeys']['modern_key'+kind+'s']==0 for kind in ('down','up')))
    require(results['downstream_hotkeys']['passed'],str(results['downstream_hotkeys']))
    # Release Shift before the function key repeats/releases: ownership must
    # stay with the downstream game despite modifiers becoming empty.
    shifted=[]
    for name,code in (('F9',1073741890),('F10',1073741891)):
        baseline=len(downstream())
        before=status(client)
        sequence=[('Left Shift',True,1,0),(name,True,1,0),
                  ('Left Shift',False,0,0),(name,True,0,1),(name,False,0,0)]
        for event_name,down,mod,repeat in sequence:
            lua(client,f'phase1_input("key", "{event_name}", {str(down).lower()}, {mod}, {repeat})')
            advance(client,game,count=3)
            live=status(client)
            require(all(live[field]==before[field] for field in ('glossary_mode','hud_visible')),
                    f'{name} changed UI config during modified key sequence: {live}')
        observed=downstream()[baseline:]
        expected=[{'key':1073742049 if event_name=='Left Shift' else code,
                   'type':'down' if down else 'up','mod':mod,'repeat':repeat}
                  for event_name,down,mod,repeat in sequence]
        require(observed==expected,f'Modified {name} events lost downstream: {observed} != {expected}')
        shifted.append({'key':name,'events':observed,'passed':True,
                        'config':consistent_config(client,runtime,
                                   {field:before[field] for field in ('glossary_mode','hud_visible')})})
    results['shift_release_hotkeys']=shifted
    lua(client,'df.global.pause_state=true')
    advance(client,game,count=20)
    def mouse_state():
        return json.loads(lua(client,"local e=df.global.enabler;local g=df.global.gps;print(require('json').encode({left=e.mouse_lbut,down=e.mouse_lbut_down,tracking=e.tracking_on,x=g.precise_mouse_x,y=g.precise_mouse_y,paused=df.global.pause_state}))"))
    lua(client,'phase1_input("warp",640,400);phase1_input("motion",640,400)')
    advance(client,game,count=8)
    before=mouse_state();results['map_hover_before']=before
    require(before['tracking']==1 and before['x']>=0,str(before))
    lua(client,'phase1_input("batch_down",1240,20)')
    advance(client,game,count=5)
    held=mouse_state();results['zero_frame_hover_and_down']=held
    require(held['left']==0 and held['down']==0 and held['tracking']==0 and held['x']==-1 and held['y']==-1,str(held))
    lua(client,'phase1_input("button",1240,20,false)')
    wait_for(game,'Pause click toggles native simulation',lambda:mouse_state()['paused']!=before['paused'])
    released=mouse_state();results['pause_click_release']=released
    require(released['left']==0 and released['down']==0,str(released))
    lua(client,'df.global.pause_state=true')
    target=json.loads(lua(client,r'''
local w=df.global.world
for _,r in ipairs(w.status.reports) do r.text='' end
local z=df.global.window_z;local target={x=math.floor(w.map.x_count/2),y=math.floor(w.map.y_count/2),z=z+3}
if target.z>=w.map.z_count then target.z=z-3 end
assert(dfhack.maps.isValidTilePos(target))
local r=df.report:new();r.id=w.status.next_report_id;w.status.next_report_id=r.id+1
r.type=df.announcement_type.MIGRANT_ARRIVAL;r.text='Phase 1 cross Z alert';r.pos=target
r.year=df.global.cur_year;r.time=df.global.cur_year_tick;r.flags.announcement=true
w.status.reports:insert('#',r);w.status.announcements:insert('#',r)
local visible=0;for _,report in ipairs(w.status.reports) do if report.text~='' then visible=visible+1 end end
print(require('json').encode({x=target.x,y=target.y,z=target.z,previous_z=z,report_id=r.id,visible_reports=visible}))
'''))
    require(abs(target['z']-target['previous_z'])>=2 and target['visible_reports']==1,str(target))
    advance(client,game,count=35)
    lua(client,'phase1_input("warp",1162,573);phase1_input("motion",1162,573)')
    advance(client,game,count=8)
    blank=mouse_state();results['short_alert_map_hover']=blank
    require(blank['tracking']==1 and blank['x']>=0,str(blank))
    # The first envelope is below the 38px top bar and 26px alert heading.
    lua(client,'phase1_input("batch_down",1100,102)')
    advance(client,game,count=4)
    lua(client,'phase1_input("button",1100,102,false)')
    advance(client,game,count=10)
    focus=json.loads(lua(client,"local c=df.global.cursor;print(require('json').encode({window_z=df.global.window_z,x=c.x,y=c.y,z=c.z}))"))
    results['cross_z_alert']={'target':target,'actual':focus,'input_position':[1100,102]}
    require(focus['window_z']==target['z'] and all(focus[k]==target[k] for k in ('x','y','z')),str(results['cross_z_alert']))


def run_case(results, work, unit):
    prefix=work/'cmake-install'
    prefix.mkdir();(prefix/'libdfhooks_chronicle_ui.so').write_bytes(b'legacy cmake install fixture')
    try:
        results['cmake_install_output']=checked(sandbox(work,prefix)+['--bind',str(ROOT/'build'),str(ROOT/'build'),'cmake','--install',str(ROOT/'build'),'--prefix',str(prefix)])
        require(not (prefix/'libdfhooks_chronicle_ui.so').exists(),'CMake install left legacy root shim')
        require((prefix/'hack/libdfhooks_chronicle_ui.so').is_file(),'CMake install missing hack shim')
        results['cmake_install_legacy_cleanup_passed']=True
    finally:
        (ROOT/'build/install_manifest.txt').unlink(missing_ok=True)
    runtime = work / 'steamapps/common/Dwarf Fortress' 
    runtime.parent.mkdir(parents=True)
    shutil.copytree(GAME, runtime, symlinks=True)
    shutil.copytree(HACK / 'hack', runtime / 'hack', symlinks=True)
    (work / 'steamapps/workshop').symlink_to(WORKSHOP, target_is_directory=True)
    # Refuse to write through any inherited symlink to the real installation.
    for name in ('dfhooks_dfhack.ini', 'dfhack-config', 'hack/plugins', 'data/chronicle-ui'):
        require((runtime / name).resolve().is_relative_to(work.resolve()),
                f'Writable runtime path escapes sandbox: {name}')
    (runtime / 'dfhooks_dfhack.ini').write_text('./hack/libdfhooks_dfhack.so\n')
    (runtime / 'home').mkdir()
    (runtime/'prefs').mkdir(exist_ok=True)
    (runtime/'prefs/portable.txt').touch()
    # The installed distribution has no generated world_gen.txt yet. Supply the
    # named tiny fixture only in the disposable copy, never in Steam.
    (runtime/'prefs/world_gen.txt').write_text(POCKET_WORLD)
    config_dir = runtime / 'dfhack-config'
    config_dir.mkdir(exist_ok=True)
    # Verify defaults, independent of the user's saved chronicle-ui settings.
    for name in ('chronicle-ui.json', 'chronicle-ui-glossary.json'):
        (config_dir / name).unlink(missing_ok=True)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    remote_config = config_dir / 'remote-server.json'
    remote_config.unlink(missing_ok=True)
    remote_config.write_text(json.dumps({'allow_remote': False, 'port': port}) + '\n')
    results.update(rpc_port=port, runtime=str(runtime), systemd_unit=unit)
    dfcn = runtime / '../../workshop/content/975370/3811193379/DFCN/dfcn/data/runtime'
    require(dfcn.is_dir() and not (runtime / 'dfcn').exists(), 'Workshop-only DFCN fixture missing')
    results['workshop'] = {'symlink': str(work / 'steamapps/workshop'),
                           'target': str(WORKSHOP), 'discovered_runtime': str(dfcn.resolve()),
                           'copied': False, 'isolated_home': str(runtime / 'home')}
    separate = work/'separate-dfhack'
    (separate/'hack/plugins').mkdir(parents=True)
    install('--install',work,runtime,dfhack=separate)
    require((runtime/'dfhooks_chronicle_ui.ini').read_text().strip()==os.path.relpath(separate/'hack/libdfhooks_chronicle_ui.so',runtime),'Separate DFHack loader path')
    require((separate/'hack/libdfhooks_chronicle_ui.so').is_file(),'Separate DFHack shim install')
    install('--uninstall',work,runtime,dfhack=separate)
    results['separate_dfhack_install_passed']=True
    (runtime/'libdfhooks_chronicle_ui.so').write_bytes(b'legacy fixture')
    results['install_output'] = install('--install', work, runtime)
    require(not (runtime/'libdfhooks_chronicle_ui.so').exists(),'Legacy root shim survived migration')
    results['legacy_shim_migration_passed']=True
    results['installed'] = installation_status('installed', work, runtime)
    results['steam_mount_options'] = checked(sandbox(work, runtime) + [
        'findmnt', '-T', str(STEAM), '-n', '-o', 'OPTIONS']).strip()
    require('ro' in results['steam_mount_options'].split(','), 'Real Steam mount is writable')
    results['artifact_sha256'] = {name: hashlib.sha256((ROOT / 'build' / name).read_bytes()).hexdigest()
                                  for name in ('chronicle-ui.plug.so', 'libdfhooks_chronicle_ui.so', 'dfhooks_chronicle_ui.ini')}
    command = [
        'systemd-run', '--user', '--quiet', '--wait', '--collect', '--pipe',
        '--unit=' + unit, '-p', 'MemoryMax=4G', '-p', 'MemorySwapMax=512M',
        '-p', 'RuntimeMaxSec=600', '-p', 'LimitCORE=0', '--working-directory=' + str(runtime),
        *sandbox(work, runtime), '/usr/bin/env', '-u', 'LD_PRELOAD', '-u', 'LD_AUDIT',
        'HOME=' + str(runtime / 'home'), 'XDG_CONFIG_HOME=' + str(runtime / 'home/.config'),
        'XDG_DATA_HOME=' + str(runtime / 'home/.local/share'), 'XDG_CACHE_HOME=' + str(runtime / 'home/.cache'),
        'SDL_VIDEODRIVER=x11', 'SDL_RENDER_DRIVER=software', 'LIBGL_ALWAYS_SOFTWARE=1',
        'XDG_RUNTIME_DIR=' + str(work / 'xdg'), 'WAYLAND_DISPLAY=phase1-private',
        'QT_QPA_PLATFORM=offscreen', 'SDL_AUDIODRIVER=dummy', 'ALSA_CONFIG_PATH='+str(work/'asound.conf'), 'SteamAppId=975370', 'DFHACK_PORT=' + str(port),
        'LD_LIBRARY_PATH=' + ':'.join(map(str, [runtime, runtime / 'hack', Path('/usr/lib'), STEAM_LIBS,
                                               STEAM_LIBS.parents[2] / 'lib/x86_64-linux-gnu'])),
        '/usr/bin/dbus-run-session', '--', '/usr/bin/kwin_wayland', '--virtual', '--xwayland', '--no-lockscreen',
        '--no-global-shortcuts', '--no-kactivities', '--width', '1280', '--height', '800',
        '--socket', 'phase1-private', '--exit-with-session', '/bin/bash \"' + str(work / 'game-session.sh') + '\"']
    command[command.index('/usr/bin/env')+1:command.index('/usr/bin/env')+1] = ['-u','DISPLAY','-u','WAYLAND_DISPLAY','-u','DBUS_SESSION_BUS_ADDRESS']
    (work / 'xdg').mkdir(mode=0o700)
    (work/'asound.conf').write_text('pcm.!default { type null }\n')
    session = work / 'game-session.sh'
    session.write_text('#!/bin/bash\nset -e\n[[ $DISPLAY != :0 && $WAYLAND_DISPLAY == phase1-private ]]\nset +e\n./dwarfort -gen 1 12345 POCKET > ' + shlex.quote(str(work/'worldgen.log')) + ' 2>&1\ncode=$?\necho $code > ' + shlex.quote(str(work/'worldgen.exit')) + '\n[[ $code == 0 ]] || exit $code\ntouch ' + shlex.quote(str(work/'worldgen.done')) + '\nset +e\n./dwarfort\ncode=$?\necho $code > ' + shlex.quote(str(work/'game.exit')) + '\nexit $code\n')
    session.chmod(0o700)
    results['launch_command'] = command
    source = work / 'downstream.cpp'
    source.write_text(DOWNSTREAM_MODULE)
    flags = shlex.split(checked(['pkg-config','--cflags','--libs','sdl2']))
    checked(sandbox(work,runtime)+['g++','-shared','-fPIC','-O2','-Wall','-Wextra',str(source),'-o',str(runtime/'hack/libdfhooks_test_downstream.so'),*flags])
    (runtime/'dfhooks_test_downstream.ini').write_text('hack/libdfhooks_test_downstream.so\n')
    log_path = work / 'game.log'
    game = None
    stopped = False
    try:
        with log_path.open('w') as log:
            game = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        def connect():
            if not (work/'worldgen.done').exists(): return None
            try:
                return Client(port=port, timeout=3)
            except (OSError, ProtocolError):
                return None
        client = wait_for(game, 'Worldgen and DFHack RPC startup', connect, timeout=150)
        with client:
            results['verified_peer'] = verify_peer(client, runtime)
            initial = wait_for(game, 'Native plugin first 60 frames',
                              lambda: (s if (s := status(client))['rendered_frames'] >= 60 else None), timeout=60)
            for key, value in {'enabled': True, 'event_shim_connected': True,
                               'theme': 'parchment', 'glossary_mode': 'lookup', 'hud_visible': True}.items():
                require(initial[key] == value, f'Initial {key}: {initial}')
            require(initial['snapshot_seq'] > 0 and initial['dfcn_detected'] is True
                    and initial['dfcn_entries'] >= 30000 and initial['builtin_entries'] >= 400, str(initial))
            require(initial['active_font_path'] and initial['active_font_path'] != '(ImGui Default)', str(initial))
            results['initial_status'] = initial
            results['game_cgroup'] = checked(['systemctl', '--user', 'show', unit, '-p', 'ControlGroup', '--value']).strip()
            require('app-t3code' not in results['game_cgroup'], 'Game inherited the Codex cgroup')
            results['config_transitions'] = []
            for action, value, key, expected in (
                    ('theme', 'parchment', 'theme', 'parchment'), ('theme', 'warm', 'theme', 'parchment'),
                    ('glossary', 'original', 'glossary_mode', 'original'), ('glossary', 'lookup', 'glossary_mode', 'lookup'),
                    ('scale', '1.25', 'ui_scale', 1.25), ('scale', '1.0', 'ui_scale', 1.0)):
                baseline = status(client)['rendered_frames']
                rpc(client, 'chronicle-ui', [action, value])
                advance(client, game, baseline, count=5)
                results['config_transitions'].append({'command': f'chronicle-ui {action} {value}',
                                                      **consistent_config(client, runtime, {key: expected})})
            for value in ('slate', 'invalid'):
                rejected = client.command('chronicle-ui', ['theme', value])
                require(rejected['return_code'] != 0, f'Unknown theme accepted: {value}: {rejected}')
                consistent_config(client, runtime, {'theme': 'parchment'})
            # Build and load an input-only module after normal startup is proven.
            source, library = work / 'input.cpp', work / 'input.so'
            source.write_text(INPUT_MODULE)
            flags = shlex.split(checked(['pkg-config', '--cflags', '--libs', 'sdl2']))
            checked(sandbox(work, runtime) + ['g++', '-shared', '-fPIC', '-O2', '-Wl,--no-undefined', str(source), '-o', str(library),
                    '-I' + str(ROOT / 'reference/dfhack/depends/lua/include'),
                    str(runtime / 'hack/liblua53.so'), str(runtime/'hack/libdfhack.so'),
                    '-I'+str(ROOT/'reference/dfhack/library/include'), '-DLINUX_BUILD', '-DUSE_FMTLIB', '-lfmt', *flags])
            lua(client, f'phase1_input=assert(package.loadlib({json.dumps(str(library))}, "phase1_e2e_input"))')
            results['input'] = {'method': 'Synthetic SDL_PushEvent via temporary Lua C module; real game event loop', 'checks': []}
            results['input']['window_id'] = int(lua(client, 'print(phase1_input("window_id"))'))
            def key(name, *, mod=0, repeat=0, autorepeat=False):
                lua(client, f'phase1_input("key", "{name}", true, {mod}, {repeat})')
                advance(client, game, count=3)
                if autorepeat:
                    lua(client, f'phase1_input("key", "{name}", true, {mod}, 1)')
                    advance(client,game,count=3)
                lua(client, f'phase1_input("key", "{name}", false, {mod})')
                advance(client, game, count=5)
            for name, field, expected in [('F9', 'glossary_mode', 'original'), ('F9', 'glossary_mode', 'lookup'),
                                          ('F10', 'hud_visible', False), ('F10', 'hud_visible', True)]:
                key(name)
                record = consistent_config(client, runtime, {field: expected})
                results['input']['checks'].append({'event': name, **record})
            # Auto-repeat and modified modern UI hotkeys must not toggle settings.
            for name, mod, repeat in [('F9', 0, 1), ('F10', 0, 1), ('F9', 1, 0), ('F10', 1, 0)]:
                key(name, mod=mod, repeat=repeat)
                record = consistent_config(client, runtime, {'glossary_mode': 'lookup', 'hud_visible': True})
                results['input']['checks'].append({'event': name, 'mod': mod, 'repeat': repeat, **record})
            key('F10')
            consistent_config(client, runtime, {'hud_visible': False})
            dimensions = json.loads(lua(client, 'local r=df.reinterpret_cast(df.renderer_2d, df.global.enabler.renderer); print(require("json").encode({w=r.cur_w,h=r.cur_h}))'))
            x, y = dimensions['w'] - 75, 23
            results['input']['mouse_attempt'] = {'position': [x, y], 'dimensions': dimensions}
            lua(client, 'phase1_input("focus")')
            lua(client, f'phase1_input("motion", {x}, {y})')
            advance(client, game, count=5)
            lua(client, f'phase1_input("button", {x}, {y}, true)')
            advance(client, game, count=3)
            lua(client, f'phase1_input("button", {x}, {y}, false)')
            wait_for(game, 'Mouse wake capsule restores HUD', lambda: status(client)['hud_visible'])
            advance(client, game, count=5)
            results['input']['checks'].append({'event': 'Mouse wake capsule click', 'position': [x, y],
                                               'dimensions': dimensions, **consistent_config(client, runtime, {'hud_visible': True})})
            fortress_case(results,client,game,runtime,work,key)
            results['lifecycle'] = []
            rpc(client, 'chronicle-ui', ['disable'])
            graphics = base_frames(client, game)
            disabled = status(client)
            require(disabled['enabled'] is False, str(disabled))
            graphics += base_frames(client, game)[1:]
            require(status(client)['rendered_frames'] == disabled['rendered_frames'], 'Disabled plugin still renders')
            rpc(client, 'chronicle-ui', ['enable'])
            resumed = advance(client, game, disabled['rendered_frames'], count=10)
            require(resumed['enabled'] is True and resumed['event_shim_connected'] is True, str(resumed))
            results['lifecycle'].append({'disabled_status':disabled,'base_game_frame_timestamps':graphics,
                'reenabled':consistent_config(client,runtime,{'theme':'parchment','glossary_mode':'lookup','ui_scale':1.0,'hud_visible':True})})
            before=status(client)
            require(before['enabled'] is True,'Direct unload must start enabled')
            hooks_before=json.loads(lua(client,'print(phase1_input("hook_state",select(2,df.sizeof(df.global.enabler.renderer))))'))
            require(all('chronicle-ui.plug.so' in hooks_before[k] for k in ('render','mouse')),str(hooks_before))
            record={'enabled_before_first_unload':before,'hooks_before':hooks_before,
                    'plug_before':rpc(client,'plug',['chronicle-ui'])['text']}
            results['lifecycle'].append(record)
            record['first_unload']=client.command('unload',['chronicle-ui'])
            require(record['first_unload']['return_code']!=0,str(record['first_unload']))
            record['plug_after_first_unload']=rpc(client,'plug',['chronicle-ui'])['text']
            require(re.search(r'chronicle-ui\s+loaded\s+\d+\s+disabled',record['plug_after_first_unload']),str(record))
            # PluginManager forwards the plugin's refusal to its console stream;
            # the RPC response itself only contains the generic "unload failed".
            record['refusal_log']=[line for line in (runtime/'stderr.log').read_text().splitlines()
                                   if 'SDL cleanup requested' in line or 'refused to be unloaded' in line]
            require(any('SDL cleanup requested' in line for line in record['refusal_log']),str(record))
            record['frames_between_unloads']=base_frames(client,game,count=10)
            record['hooks_after_sdl_cleanup']=json.loads(lua(client,'print(phase1_input("hook_state",select(2,df.sizeof(df.global.enabler.renderer))))'))
            require(record['hooks_after_sdl_cleanup']['sdl_loops']>hooks_before['sdl_loops'],'SDL loop did not advance')
            require(all('chronicle-ui.plug.so' not in record['hooks_after_sdl_cleanup'][k] for k in ('render','mouse')),str(record))
            record['second_unload']=rpc(client,'unload',['chronicle-ui'])
            record['plug_after']=rpc(client,'plug',['chronicle-ui'])['text']
            require(re.search(r'chronicle-ui\s+unloaded\s+0\s+n/a',record['plug_after']),record['plug_after'])
            record['frames_after_unload']=base_frames(client,game,count=10)
            lua(client,'phase1_input("key","F9",true);phase1_input("key","F9",true,0,1);phase1_input("key","F9",false)')
            record['frames_after_unloaded_input']=base_frames(client,game)
            require(json.loads((config_dir/'chronicle-ui.json').read_text())['glossary_mode']=='lookup','Unloaded callback persisted input')
            require(client.command('chronicle-ui',['status','--json'])['return_code']!=0,'Unloaded command still registered')
        results['shutdown'] = shutdown(port, runtime)
        results['session_exit_code'] = game.wait(timeout=15)
        results['game_exit_code'] = int((work/'game.exit').read_text())
        require(results['game_exit_code'] == 154, f'Expected DFHack die exit 154, got {game.returncode}')
        stopped = True
        (runtime/'libdfhooks_chronicle_ui.so').write_bytes(b'legacy uninstall fixture')
        results['uninstall_output'] = install('--uninstall', work, runtime)
        require(not (runtime/'libdfhooks_chronicle_ui.so').exists(),'Legacy root shim survived uninstall')
        results['uninstalled'] = installation_status('missing', work, runtime)
        require((config_dir / 'chronicle-ui.json').is_file(), 'Uninstall removed user config')
        results['config_retained_after_uninstall'] = True
        require(results['downstream_hotkeys']['passed'], 'Native chainloader delivered modern hotkeys to priority 0 despite chronicle-ui priority 200; see downstream_hotkeys')
    finally:
        if game is not None and game.poll() is None:
            try:
                results['cleanup_shutdown'] = shutdown(port, runtime)
                game.wait(timeout=10)
            except (OSError, ProtocolError, AssertionError, subprocess.TimeoutExpired):
                pass
        if game is not None:
            subprocess.run(['systemctl', '--user', 'stop', unit], capture_output=True, timeout=20)
            game.wait(timeout=10)
            results.setdefault('game_exit_code', game.returncode)
        results['systemd_unit_active_after_cleanup']=subprocess.run(['systemctl','--user','is-active',unit],capture_output=True,text=True,timeout=10).stdout.strip()
        require(results['systemd_unit_active_after_cleanup'] not in ('active','activating','deactivating'),'Sandbox systemd unit did not stop')
        results['expected_shutdown_completed'] = stopped
        results['worldgen'] = {'exit_code': int((work/'worldgen.exit').read_text()) if (work/'worldgen.exit').exists() else None, 'log': (work/'worldgen.log').read_text(errors='replace')[-3000:] if (work/'worldgen.log').exists() else ''}
        results['logs'] = {'launch': log_path.read_text(errors='replace')[-16000:] if log_path.exists() else ''}
        for name in ('stderr.log', 'stdout.log', 'errorlog.txt'):
            if (runtime / name).exists():
                results['logs'][name] = (runtime / name).read_text(errors='replace')[-16000:]


def main():
    def interrupted(signum, _frame):
        raise InterruptedError(f'Received signal {signum}')
    signal.signal(signal.SIGTERM, interrupted)
    require(subprocess.run(['pgrep', '-x', 'dwarfort'], capture_output=True).returncode == 1,
            'An existing dwarfort must exit before this isolated test')
    build = ROOT / 'build'
    require(build.is_dir(), 'Build normal plugin artifacts first')
    free = shutil.disk_usage(build).free
    require(free >= 4 * 1024**3, f'Insufficient copy/build headroom: {free} bytes free')
    results = {'timestamp_utc': datetime.now(timezone.utc).isoformat(),
               'environment': {'video_driver': 'x11', 'audio_driver': 'dummy', 'preload': False,
                               'memory_max': '4G', 'memory_swap_max': '512M', 'disk_free_bytes': free,
                               'evidence_scope': 'Real game on private virtual Wayland compositor and Xwayland, SDL x11 software renderer, loaded fortress and synthetic SDL input via native hook chain; no physical input or GPU claim.'}}
    # Steam itself may be running and updating config/htmlcache and logs. The
    # installation snapshot covers ALL steamapps, including game, DFHack and
    # workshop; the enclosing Steam tree is also mounted read-only in bwrap.
    snapshot_root = STEAM / 'steamapps'
    results['steam_snapshot_root'] = str(snapshot_root)
    results['steam_snapshot_scope'] = 'All installed games, DFHack, workshop and Steam app manifests; excludes running Steam client logs/browser caches.'
    before = snapshot(snapshot_root)
    results['steam_snapshot_entries'] = len(before)
    failure = None
    work = None
    started = time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix='phase1-e2e-', dir=build) as temp:
            work = Path(temp)
            run_case(results, work, f'df-ui-phase1-e2e-{os.getpid()}')
    except BaseException as exc:
        failure = exc
        results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
    finally:
        after = snapshot(snapshot_root)
        changed = sorted(key for key in before.keys() | after.keys() if before.get(key) != after.get(key))
        results['steam_changed_paths'] = changed
        results['installations_unchanged'] = not changed
        processes = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True)
        results['remaining_dwarfort_processes'] = processes.stdout.splitlines()
        compositor = subprocess.run(['pgrep','-af','kwin_wayland.*phase1-private'],capture_output=True,text=True)
        results['remaining_compositor_processes'] = compositor.stdout.splitlines()
        results['temporary_directory_removed'] = work is None or not work.exists()
        results['elapsed_seconds'] = round(time.monotonic() - started, 3)
        results['success'] = failure is None and not changed and not processes.stdout and not compositor.stdout and results['temporary_directory_removed']
        RESULTS.write_text(json.dumps(results, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps({key: results[key] for key in ('success', 'installations_unchanged', 'remaining_dwarfort_processes', 'temporary_directory_removed', 'elapsed_seconds')}, ensure_ascii=False))
    if failure:
        raise failure
    require(results['success'], 'Cleanup or Steam installation integrity check failed')


if __name__ == '__main__':
    main()
