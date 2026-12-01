#!/usr/bin/python3
"""Run a real game copy with original installations mounted read-only."""
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import select
import shutil
import socket
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/dfhack-mcp'))
from schema_index import statistics as structure_statistics
from dfhack_rpc import Client, ProtocolError

GAME = Path('/home/henry/.local/share/Steam/steamapps/common/Dwarf Fortress')
HACK = Path('/home/henry/.local/share/Steam/steamapps/common/DFHack')
STEAM_LIBS = Path('/home/henry/.local/share/Steam/steamapps/common/SteamLinuxRuntime/steam-runtime/usr/lib/x86_64-linux-gnu')
UNIT = f'df-ui-probe-game-{os.getpid()}'


def snapshot(path):
    return {str(p.relative_to(path)): (p.lstat().st_size, p.lstat().st_mtime_ns,
                                     os.readlink(p) if p.is_symlink() else None)
            for p in [path, *path.rglob('*')]}


class MCP:
    def __init__(self):
        self.proc = subprocess.Popen(['/usr/bin/python3', str(ROOT / 'tools/dfhack-mcp/server.py')],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                     env={**os.environ, 'PYTHONDONTWRITEBYTECODE': '1'})
        self.ident = 0
        self.request('initialize', {'protocolVersion': '2025-11-25', 'capabilities': {},
                                    'clientInfo': {'name': 'df-poc', 'version': '1'}})
        self.proc.stdin.write(json.dumps({'jsonrpc': '2.0', 'method': 'notifications/initialized'}) + '\n')
        self.proc.stdin.flush()

    def request(self, method, params):
        self.ident += 1
        start = time.perf_counter_ns()
        self.proc.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.ident,
                                         'method': method, 'params': params}) + '\n')
        self.proc.stdin.flush()
        if not select.select([self.proc.stdout], [], [], 15)[0]:
            raise TimeoutError('MCP response timeout')
        response = json.loads(self.proc.stdout.readline())
        elapsed = (time.perf_counter_ns() - start) / 1e6
        if response.get('id') != self.ident or 'error' in response:
            raise RuntimeError(f'Invalid MCP response: {response}')
        return response['result'], elapsed

    def tool(self, name, arguments=None):
        result, elapsed = self.request('tools/call', {'name': name, 'arguments': arguments or {}})
        if result.get('isError'):
            raise RuntimeError(f'{name}: {result}')
        return result['structuredContent'], elapsed

    def close(self):
        self.proc.stdin.close()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.terminate()
            self.proc.wait(timeout=5)
        self.proc.stdout.close()


def summary(samples):
    return {'samples_ms': samples, 'mean_ms': statistics.mean(samples),
            'median_ms': statistics.median(samples), 'min_ms': min(samples), 'max_ms': max(samples)}


def verify_peer(mcp, port, runtime):
    value, _ = mcp.tool('dfhack_eval_lua', {'code': 'print(dfhack.getDFPath())', 'port': port})
    path = value['text'].strip()
    if not path or not Path(path).is_absolute() or Path(path).resolve() != runtime.resolve():
        raise RuntimeError(f'RPC peer path mismatch: {path!r}, expected {runtime.resolve()}')
    return path


def valid_probe(probe):
    return (probe.get('frames', 0) >= 60
            and len(probe.get('frame_overlay_us', [])) >= 60
            and probe.get('failed_frames') == 0)


def shutdown_peer(port, runtime):
    with Client(port=port) as client:
        value = client.lua('print(dfhack.getDFPath())')
        path = value['text'].strip()
        if (value['return_code'] or not path or not Path(path).is_absolute()
                or Path(path).resolve() != runtime.resolve()):
            raise RuntimeError(f'RPC peer path mismatch: {path!r}, expected {runtime.resolve()}')
        try:
            death = client.command('die')
        except (OSError, ProtocolError) as exc:
            # die can close this verified connection before replying.
            death = {'error': {'type': type(exc).__name__, 'message': str(exc)}}
        return path, death


def main():
    if subprocess.run(['pgrep', '-x', 'dwarfort'], capture_output=True).returncode == 0:
        raise RuntimeError('An existing dwarfort process must exit before isolated PoC')
    before = {str(p): snapshot(p) for p in (GAME, HACK)}
    results = {'timestamp_utc': datetime.now(timezone.utc).isoformat(),
               'environment': {'video_driver': 'dummy', 'audio_driver': 'dummy',
                               'steam_app_id': '975370', 'game_memory_max': '3G',
                               'note': 'Real game in a copied directory; software headless rendering, not desktop GPU evidence.'},
               'static_structures': structure_statistics(),
               'reference_revisions': {name: subprocess.check_output(['git', '-C', str(path), 'rev-parse', 'HEAD'], text=True).strip()
                   for name, path in [('dfhack', ROOT / 'reference/dfhack'), ('df-structures', ROOT / 'reference/dfhack/library/xml')]}}
    failure = None
    with tempfile.TemporaryDirectory(prefix='run-', dir=ROOT / 'poc/build') as temp:
        work = Path(temp)
        runtime = work / 'game'
        shutil.copytree(GAME, runtime, symlinks=True, copy_function=shutil.copy2)
        shutil.copytree(HACK / 'hack', runtime / 'hack', symlinks=True, copy_function=shutil.copy2)
        (runtime / 'dfhooks_dfhack.ini').write_text(str(runtime / 'hack/libdfhooks_dfhack.so') + '\n')
        (runtime / 'home').mkdir()
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
            port = sock.getsockname()[1]
        config = runtime / 'dfhack-config/remote-server.json'
        config.parent.mkdir(parents=True, exist_ok=True)
        config.write_text(json.dumps({'allow_remote': False, 'port': port}) + '\n')
        results['rpc_port'] = port
        probe_library = Path(os.environ.get('DF_UI_PROBE_LIBRARY', str(ROOT / 'poc/build/libui_probe.so')))
        (runtime / 'libui_probe.so').symlink_to(probe_library)
        probe_path = work / 'probe.json'
        log_path = work / 'game.log'
        game = None
        mcp = None
        try:
            command = [
                'systemd-run', '--user', '--quiet', '--wait', '--collect', '--pipe',
                '--unit=' + UNIT, '-p', 'MemoryMax=3G', '-p', 'MemorySwapMax=512M',
                '-p', 'RuntimeMaxSec=120', '-p', 'LimitCORE=0', '--working-directory=' + str(runtime),
                'bwrap', '--ro-bind', '/', '/', '--bind', str(work), str(work),
                '--dev', '/dev', '--proc', '/proc', '--tmpfs', '/tmp',
                '--chdir', str(runtime), '/usr/bin/env',
                'HOME=' + str(runtime / 'home'), 'XDG_CONFIG_HOME=' + str(runtime / 'home/.config'),
                'XDG_DATA_HOME=' + str(runtime / 'home/.local/share'), 'XDG_CACHE_HOME=' + str(runtime / 'home/.cache'),
                'SDL_VIDEODRIVER=dummy', 'SDL_AUDIODRIVER=dummy', 'SteamAppId=975370',
                'DFHACK_PORT=' + str(port),
                'DF_UI_PROBE_RESULTS=' + str(probe_path),
                'LD_LIBRARY_PATH=' + ':'.join(map(str, [runtime, runtime / 'hack', Path('/usr/lib'), STEAM_LIBS, STEAM_LIBS.parents[2] / 'lib/x86_64-linux-gnu'])),
                'LD_PRELOAD=./libui_probe.so', './dwarfort']
            with log_path.open('w') as log:
                game = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
            mcp = MCP()
            deadline = time.monotonic() + 75
            while True:
                status, _ = mcp.tool('dfhack_status', {'port': port})
                if status['online']:
                    break
                if game.poll() is not None:
                    raise RuntimeError('Game exited before RPC ready: ' + log_path.read_text()[-6000:])
                if time.monotonic() > deadline:
                    raise TimeoutError('Game RPC startup timeout: ' + json.dumps(status) + '\n' + log_path.read_text()[-6000:])
                time.sleep(0.25)
            results['peer_path'] = verify_peer(mcp, port, runtime)
            results['status'] = status
            results['error_propagation'] = {}
            for label, name, arguments in [
                    ('lua_runtime', 'dfhack_eval_lua', {'code': "error('audit')"}),
                    ('lua_compile', 'dfhack_eval_lua', {'code': 'local ='}),
                    ('command', 'dfhack_run_command', {'command': 'audit-nonexistent-command'})]:
                response, _ = mcp.request('tools/call', {'name': name, 'arguments': {**arguments, 'port': port}})
                if not response.get('isError') or not response.get('structuredContent', {}).get('return_code'):
                    raise RuntimeError(f'{label} error was not propagated: {response}')
                if label == 'lua_runtime' and 'audit' not in json.dumps(response):
                    raise RuntimeError(f'Lua runtime error message missing: {response}')
                results['error_propagation'][label] = response
            results['lua_bracket_sample'], _ = mcp.tool(
                'dfhack_eval_lua', {'code': 'local values = {}; values[1] = values[2]', 'port': port})
            results['game_cgroup'] = subprocess.check_output(
                ['systemctl', '--user', 'show', UNIT, '-p', 'ControlGroup', '--value'], text=True).strip()
            results['rpc_roundtrip'] = {}
            for name, count, arguments in [('dfhack_status', 3, {}), ('dfhack_inspect_ui', 5, {}),
                    ('dfhack_eval_lua', 10, {'code': "print(require('json').encode({world_loaded=dfhack.isWorldLoaded(),focus=dfhack.gui.getCurFocus(true)}))"})]:
                samples = []
                for _ in range(count):
                    value, elapsed = mcp.tool(name, {**arguments, 'port': port})
                    samples.append(elapsed)
                results['rpc_roundtrip'][name] = summary(samples)
                if name == 'dfhack_inspect_ui':
                    results['viewscreen_snapshot'] = value
                if name == 'dfhack_eval_lua':
                    if value['return_code']:
                        raise RuntimeError('Lua evaluation failed: ' + json.dumps(value))
                    results['lua_sample'] = value
            while time.monotonic() < deadline:
                if probe_path.exists() and valid_probe(json.loads(probe_path.read_text())):
                    break
                time.sleep(0.1)
            results['render_probe'] = json.loads(probe_path.read_text()) if probe_path.exists() else {'frames': 0}
            if results['render_probe']['frames'] < 60:
                raise TimeoutError(f'SDL probe captured fewer than 60 frames: {results["render_probe"]["frames"]}')
            if results['render_probe']['failed_frames'] != 0:
                raise RuntimeError('SDL probe had failed frames: ' + json.dumps(results['render_probe']))
            samples = results['render_probe']['frame_overlay_us']
            if len(samples) < 60:
                raise RuntimeError(f'Fewer than 60 overlay render samples captured: {len(samples)}')
            results['render_probe']['mean_overlay_us'] = statistics.mean(samples)
            results['render_probe']['median_overlay_us'] = statistics.median(samples)
            for key in ('texture_result', 'geometry_result'):
                if results['render_probe'][key] != 0:
                    raise RuntimeError('SDL probe failed: ' + json.dumps(results['render_probe']))
            results['render_probe']['timing_scope'] = 'Overlay SDL_RenderGeometry + SDL_RenderFlush only; game scene flushed before timer.'
            results['render_probe']['core_symbol_visibility'] = 'DFHack uses a local dlopen scope; Core symbols are not visible to RTLD_DEFAULT in the unmodified loader.'
            game_symbols = ('enabler', 'gps', 'hooks_sdl_event', 'hooks_sdl_loop_fn')
            if not all(results['render_probe']['symbols'][key] for key in game_symbols) or not results['render_probe']['pixels_changed']:
                raise RuntimeError('Probe symbols or pixel readback validation failed')
            results['shutdown_peer_path'], death = shutdown_peer(port, runtime)
            results['shutdown_rpc'] = death
            results['game_exit_code'] = game.wait(timeout=15)
            results['shutdown_method'] = 'DFHack die: std::_Exit(666), expected shell exit status 154'
            if results['game_exit_code'] != 154:
                raise RuntimeError(f'Game exit code: {results["game_exit_code"]}')
        except Exception as exc:
            failure = exc
            results['error'] = {'type': type(exc).__name__, 'message': str(exc)}
            results['game_log_tail'] = log_path.read_text()[-8000:] if log_path.exists() else ''
            results['game_exit_code'] = game.poll() if game is not None else None
            results['game_logs'] = {name: (runtime / name).read_text(errors='replace')[-8000:]
                                    for name in ('stderr.log', 'stdout.log', 'errorlog.txt', 'gamelog.txt') if (runtime / name).exists()}
        finally:
            if game is not None:
                subprocess.run(['systemctl', '--user', 'stop', UNIT], capture_output=True)
                game.wait(timeout=10)
            if mcp is not None:
                mcp.close()
            results['installations_unchanged'] = all(snapshot(p) == before[str(p)] for p in (GAME, HACK))
            processes = subprocess.run(['pgrep', '-ax', 'dwarfort'], capture_output=True, text=True)
            results['remaining_dwarfort_processes'] = processes.stdout.splitlines()
            results['success'] = failure is None and results['installations_unchanged'] and not processes.stdout
            (ROOT / 'poc/poc_results.json').write_text(json.dumps(results, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps({key: results[key] for key in ('success', 'installations_unchanged', 'remaining_dwarfort_processes')}, ensure_ascii=False))
    if failure:
        raise failure
    if not results['success']:
        raise RuntimeError('PoC cleanup or installation integrity check failed')


if __name__ == '__main__':
    main()
