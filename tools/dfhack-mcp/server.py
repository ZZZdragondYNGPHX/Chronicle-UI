#!/usr/bin/python3
"""Zero-dependency MCP stdio server for the local DFHack development references."""
import json
import sys
import os
from pathlib import Path
import subprocess
import time
from dfhack_rpc import Client, ProtocolError
from schema_index import KINDS, search_structures, inspect_type, search_api

UI_LUA = r'''
local json = require('json')
local overlay = require('plugins.overlay')
local screens = {}
local cur = dfhack.gui.getCurViewscreen(true)
local active = cur and tostring(cur._type) or json.null
while cur do
    table.insert(screens, 1, {type=tostring(cur._type)})
    cur = cur.parent
end
local widgets = {}
for _,name in ipairs(overlay.get_state().index) do
    table.insert(widgets, {name=name, enabled=overlay.isOverlayEnabled(name)})
end
local renderer = df.global.enabler.renderer
assert(df.renderer_2d_base:is_instance(renderer), 'UI pixel inspection requires renderer_2d_base')
renderer = df.reinterpret_cast(df.renderer_2d_base, renderer)
local fullscreen = df.global.enabler.fullscreen_state.fullscreen
local width, height = renderer.cur_w, renderer.cur_h
print(json.encode({viewscreens=screens, active_viewscreen=active,
    focus=dfhack.gui.getCurFocus(true),
    grid={dimx=df.global.gps.dimx, dimy=df.global.gps.dimy},
    logical_size={width=width, height=height, fullscreen=fullscreen,
        source='df.global.enabler.renderer.cur_w/cur_h'},
    overlay={widgets=widgets}, world_loaded=dfhack.isWorldLoaded()}))
'''


def dfhack_status(host='127.0.0.1', port=5000):
    try:
        with Client(host, port) as client:
            hack = client.version('GetVersion')
            df = client.version('GetDFVersion')
            world = client.lua("print(require('json').encode({world_loaded=dfhack.isWorldLoaded()}))")
            if world['return_code']:
                raise ProtocolError(f'World status failed: {world}')
            loaded = json.loads(world['text'])['world_loaded']
            return {'online': True, 'host': host, 'port': port,
                    'df_version': df, 'dfhack_version': hack, 'world_loaded': loaded}
    except (OSError, ProtocolError) as exc:
        return {'online': False, 'host': host, 'port': port,
                'error': {'type': type(exc).__name__, 'message': str(exc)}}


def dfhack_run_command(command, args=None, host='127.0.0.1', port=5000):
    with Client(host, port) as client:
        return client.command(command, args or [])


def dfhack_eval_lua(code, host='127.0.0.1', port=5000):
    with Client(host, port) as client:
        return client.lua(code)


def dfhack_inspect_ui(host='127.0.0.1', port=5000):
    result = dfhack_eval_lua(UI_LUA, host, port)
    if result['return_code']:
        raise ProtocolError(f'UI inspection failed: {result}')
    return json.loads(result['text'])


def dfhack_launch(game_dir, steam_executable=None):
    """Launch the real, visible game process. Window preferences remain game-owned."""
    root = Path(game_dir).resolve(strict=True)
    executable = root / ('Dwarf Fortress.exe' if os.name == 'nt' else 'dwarfort')
    if not executable.is_file():
        raise ValueError('Dwarf Fortress executable missing')
    if dfhack_status()['online']:
        return {'already_running': True}
    launch_args = [str(executable)]
    if steam_executable is not None:
        steam = Path(steam_executable).resolve(strict=True)
        if not steam.is_file():
            raise ValueError('Steam executable missing')
        launch_args = [str(steam), '-silent', '-applaunch', '975370']
    # DFHack allocates its own console on Windows. Inheriting the short-lived
    # MCP pipe/console or DEVNULL handles can crash Console::init's _fdopen.
    options = ({'creationflags': subprocess.DETACHED_PROCESS} if os.name == 'nt' else
               {'stdin': subprocess.DEVNULL, 'stdout': subprocess.DEVNULL, 'stderr': subprocess.DEVNULL})
    process = subprocess.Popen(launch_args, cwd=root, **options)
    if steam_executable is not None:
        return {'started': True, 'launcher_pid': process.pid, 'via': 'steam', 'app_id': 975370, 'game_dir': str(root)}
    return {'started': True, 'pid': process.pid, 'game_dir': str(root)}


def dfhack_input(action, values=None, host='127.0.0.1', port=5000):
    """Queue SDL events inside the game through the Chronicle UI DFHack plugin."""
    return dfhack_run_command('chronicle-ui', ['input', action, *(values or [])], host, port)


def dfhack_capture(path, host='127.0.0.1', port=5000):
    target = Path(path)
    if not target.is_absolute() or target.suffix != '.png' or target.exists():
        raise ValueError('Use a new absolute .png path')
    result = dfhack_run_command('chronicle-ui', ['capture', str(target)], host, port)
    if result['return_code']:
        return result
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if target.is_file() and target.stat().st_size > 0:
            # Encoder closes the file before the following RPC can finish rendering.
            dfhack_status(host, port)
            return {'path': str(target), 'source': 'game SDL renderer; before external Present overlays'}
        time.sleep(0.05)
    raise TimeoutError('Game did not render the requested frame within 10 seconds')


def tool(name, description, fn, properties, required=()):
    return {'name': name, 'description': description, 'inputSchema': {
        'type': 'object', 'properties': properties, 'required': list(required),
        'additionalProperties': False}}, fn


STRING = {'type': 'string'}
NONEMPTY_STRING = {**STRING, 'minLength': 1}
LIMIT = {'type': 'integer', 'minimum': 1, 'maximum': 200, 'default': 20}
CONNECTION = {'host': {'type': 'string', 'default': '127.0.0.1'},
              'port': {'type': 'integer', 'minimum': 1, 'maximum': 65535, 'default': 5000}}
TOOLS = [
    tool('dfhack_launch', 'Start the visible Dwarf Fortress window. Supply steam_executable to launch app 975370 through Steam for Workshop access.',
         dfhack_launch, {'game_dir': NONEMPTY_STRING, 'steam_executable': NONEMPTY_STRING}, ['game_dir']),
    tool('dfhack_input', 'Send native SDL game input via DFHack: move/down/up/keydown/keyup/text/wheel. Coordinates are game logical pixels.',
         dfhack_input, {'action': {'type': 'string', 'enum': ['move', 'down', 'up', 'keydown', 'keyup', 'text', 'wheel']},
                        'values': {'type': 'array', 'items': STRING}, **CONNECTION}, ['action']),
    tool('dfhack_capture', 'Capture the game SDL render target to a new absolute PNG path; excludes external Present overlays.',
         dfhack_capture, {'path': NONEMPTY_STRING, **CONNECTION}, ['path']),
    tool('df_search_structures', 'Search local DF XML types and globals.',
         search_structures, {'query': NONEMPTY_STRING, 'kind': {'type': 'string', 'enum': sorted(KINDS)}, 'limit': LIMIT}, ['query']),
    tool('df_inspect_type', 'Inspect complete fields, base classes, virtual methods and C++/Lua paths.',
         inspect_type, {'type_name': NONEMPTY_STRING}, ['type_name']),
    tool('df_search_modding_api', 'Search DFHack C++, runtime Lua/gui scripts and game g_src with file/line excerpts.',
         search_api, {'query': NONEMPTY_STRING, 'scope': {'type': 'string', 'enum': [
             'all', 'dfhack_cpp', 'dfhack_lua', 'g_src'], 'default': 'all'}, 'limit': LIMIT}, ['query']),
    tool('dfhack_status', 'Get game and DFHack versions, world state, or a structured offline result.',
         dfhack_status, CONNECTION),
    tool('dfhack_run_command', 'Run a DFHack command via RPC; returns plain text fragments and return_code.',
         dfhack_run_command, {'command': NONEMPTY_STRING, 'args': {'type': 'array', 'items': STRING}, **CONNECTION}, ['command']),
    tool('dfhack_eval_lua', 'Execute a Lua snippet via the DFHack lua command; returns output and return_code.',
         dfhack_eval_lua, {'code': STRING, **CONNECTION}, ['code']),
    tool('dfhack_inspect_ui', 'Read active viewscreen stack, focus, grid, renderer logical size and overlay widget states in one Lua RPC.',
         dfhack_inspect_ui, CONNECTION),
]


class InvalidParams(ValueError):
    pass


def call_tool(name, arguments):
    selected = next((t for t in TOOLS if t[0]['name'] == name), None)
    if selected is None:
        raise InvalidParams(f'Unknown tool: {name}')
    descriptor, fn = selected
    schema = descriptor['inputSchema']
    if not isinstance(arguments, dict):
        raise InvalidParams('arguments must be an object')
    if set(arguments) - schema['properties'].keys():
        raise InvalidParams('Unknown tool arguments')
    if set(schema['required']) - arguments.keys():
        raise InvalidParams('Missing required tool arguments')
    for key, value in arguments.items():
        spec = schema['properties'][key]
        valid = {'string': isinstance(value, str), 'integer': type(value) is int,
                 'array': isinstance(value, list) and all(isinstance(v, str) for v in value)}
        if not valid[spec['type']]:
            raise InvalidParams(f'Invalid type for {key}')
        if spec['type'] == 'string' and len(value) < spec.get('minLength', 0):
            raise InvalidParams(f'{key} is too short')
        if 'enum' in spec and value not in spec['enum']:
            raise InvalidParams(f'Invalid value for {key}')
        if spec['type'] == 'integer' and not spec.get('minimum', value) <= value <= spec.get('maximum', value):
            raise InvalidParams(f'{key} outside allowed range')
    return fn(**arguments)


def handle(request):
    if not isinstance(request, dict):
        return {'jsonrpc': '2.0', 'id': None, 'error': {'code': -32600, 'message': 'Invalid Request'}}
    ident = request.get('id')
    if 'id' in request and type(ident) not in (str, int):
        return {'jsonrpc': '2.0', 'id': None, 'error': {'code': -32600, 'message': 'Invalid Request'}}
    if request.get('jsonrpc') != '2.0' or not isinstance(request.get('method'), str):
        return {'jsonrpc': '2.0', 'id': ident, 'error': {'code': -32600, 'message': 'Invalid Request'}}
    if 'id' not in request:
        return None
    method = request['method']
    params = request.get('params', {})
    if not isinstance(params, dict):
        return {'jsonrpc': '2.0', 'id': ident, 'error': {'code': -32602, 'message': 'params must be an object'}}
    if method == 'initialize':
        requested = params.get('protocolVersion')
        result = {'protocolVersion': requested if requested in ('2024-11-05', '2025-03-26', '2025-06-18', '2025-11-25') else '2025-11-25',
                  'capabilities': {'tools': {'listChanged': False}},
                  'serverInfo': {'name': 'dfhack-dev', 'version': '1.0.0'}}
    elif method == 'ping':
        result = {}
    elif method == 'tools/list':
        result = {'tools': [descriptor for descriptor, _ in TOOLS]}
    elif method == 'tools/call':
        try:
            value = call_tool(params.get('name'), params.get('arguments', {}))
            result = {'content': [{'type': 'text', 'text': json.dumps(value, ensure_ascii=False)}],
                      'structuredContent': value, 'isError': bool(value.get('return_code', 0))}
        except InvalidParams as exc:
            return {'jsonrpc': '2.0', 'id': ident, 'error': {'code': -32602, 'message': str(exc)}}
        except Exception as exc:
            result = {'content': [{'type': 'text', 'text': f'{type(exc).__name__}: {exc}'}], 'isError': True}
    else:
        return {'jsonrpc': '2.0', 'id': ident, 'error': {'code': -32601, 'message': 'Method not found'}}
    return {'jsonrpc': '2.0', 'id': ident, 'result': result}


def main():
    for line in sys.stdin:
        try:
            request = json.loads(line)
            if isinstance(request, list) and request:
                response = [reply for item in request if (reply := handle(item)) is not None] or None
            else:
                response = handle(request)
        except json.JSONDecodeError:
            response = {'jsonrpc': '2.0', 'id': None, 'error': {'code': -32700, 'message': 'Parse error'}}
        if response is not None:
            print(json.dumps(response, ensure_ascii=False), flush=True)


if __name__ == '__main__':
    main()
