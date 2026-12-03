import json
from pathlib import Path
import re
import socket
import subprocess
import sys
import threading
import unittest
from unittest.mock import patch

from dfhack_rpc import Client, HEADER, ProtocolError, fields, string_field
from schema_index import inspect_type, search_api, search_structures, statistics
import server


class StaticTests(unittest.TestCase):
    def test_native_input_routes_through_dfhack(self):
        with patch.object(server, 'dfhack_run_command', return_value={'return_code': 0}) as run:
            server.call_tool('dfhack_input', {'action': 'down', 'values': ['200', '100', '1']})
            run.assert_called_once_with('chronicle-ui', ['input', 'down', '200', '100', '1'], '127.0.0.1', 5000)

    def test_capture_requires_new_absolute_png(self):
        for path in ('relative.png', str(Path(__file__).resolve())):
            with self.assertRaises(ValueError):
                server.dfhack_capture(path)

    def test_launch_does_not_duplicate_online_game(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / ('Dwarf Fortress.exe' if server.os.name == 'nt' else 'dwarfort')).touch()
            with patch.object(server, 'dfhack_status', return_value={'online': True}), patch.object(server.subprocess, 'Popen') as start:
                self.assertTrue(server.dfhack_launch(directory)['already_running'])
                start.assert_not_called()

    def test_windows_launch_has_independent_console_lifetime(self):
        if server.os.name != 'nt':
            self.skipTest('Windows console contract')
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / 'Dwarf Fortress.exe').touch()
            with patch.object(server, 'dfhack_status', return_value={'online': False}), patch.object(server.subprocess, 'Popen') as start:
                start.return_value.pid = 42
                self.assertEqual(server.dfhack_launch(directory)['pid'], 42)
                self.assertEqual(start.call_args.kwargs['creationflags'], subprocess.DETACHED_PROCESS)
                self.assertNotIn('stdin', start.call_args.kwargs)
                self.assertNotIn('stdout', start.call_args.kwargs)

    def test_steam_launch_uses_client_app_context(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            (root / ('Dwarf Fortress.exe' if server.os.name == 'nt' else 'dwarfort')).touch()
            steam = root / 'steam.exe'
            steam.touch()
            with patch.object(server, 'dfhack_status', return_value={'online': False}), patch.object(server.subprocess, 'Popen') as start:
                start.return_value.pid = 42
                result = server.call_tool('dfhack_launch', {'game_dir': str(root), 'steam_executable': str(steam)})
                self.assertEqual(start.call_args.args[0], [str(steam), '-silent', '-applaunch', '975370'])
                self.assertEqual(result['launcher_pid'], 42)
                self.assertNotIn('pid', result)  # The Steam launcher PID is not the game PID.
                self.assertNotIn('env', start.call_args.kwargs)

    def test_search_and_inspect(self):
        self.assertEqual(search_structures('plotinfost')['results'][0]['name'], 'plotinfost')
        self.assertEqual(search_structures('gps', 'global-object')['results'][0]['name'], 'gps')
        for name in ('plotinfost', 'viewscreen_dwarfmodest', 'manager_order', 'unit', 'squad'):
            result = inspect_type(name)
            self.assertTrue(result['definition']['children'])
            self.assertIn('df.' + name, result['access']['lua_type'])
        self.assertTrue(inspect_type('viewscreen_dwarfmodest')['bases'])
        self.assertIn('df.global.plotinfo', inspect_type('plotinfost')['access']['lua_globals'])
        self.assertGreater(statistics()['struct-type'], 1000)

    def test_container_types_and_child_global_type(self):
        for name, kind in [('buildings_other', 'df-other-vectors-type'),
                           ('job_list_link', 'df-linked-list-type')]:
            with self.subTest(name=name):
                self.assertEqual(search_structures(name, kind)['results'][0]['name'], name)
                self.assertEqual(inspect_type(name)['definition']['kind'], kind)
                response = server.call_tool('df_search_structures', {'query': name, 'kind': kind})
                self.assertEqual(response['results'][0]['name'], name)
        access = inspect_type('game_mode')['access']
        self.assertIn('df.global.gamemode', access['lua_globals'])
        self.assertIn('df::global::gamemode', access['cpp_globals'])

    def test_api_scopes(self):
        for scope, query in [('dfhack_cpp', 'getCurViewscreen'), ('dfhack_lua', 'getCurFocus'),
                             ('g_src', 'SDL_RenderPresent'), ('all', 'SDL_RenderPresent')]:
            result = search_api(query, scope, 2)
            self.assertGreater(result['total'], 0)
            self.assertLessEqual(len(result['results']), 2)
            self.assertGreater(result['results'][0]['line'], 0)
        self.assertEqual(search_api('unfindable_api_xyzzy')['total'], 0)

    def test_cpp_implementations_exclude_xml(self):
        result = search_api('Gui::getCurViewscreen', 'dfhack_cpp', 200)
        self.assertTrue(any(item['file'] == 'reference/dfhack/library/modules/Gui.cpp'
                            for item in result['results']))
        self.assertEqual(search_api('<struct-type', 'dfhack_cpp', 200)['total'], 0)

    def test_empty_required_strings(self):
        for name, key in [('df_search_structures', 'query'), ('df_inspect_type', 'type_name'),
                          ('df_search_modding_api', 'query'), ('dfhack_run_command', 'command')]:
            with self.subTest(name=name):
                descriptor = next(t[0] for t in server.TOOLS if t[0]['name'] == name)
                self.assertEqual(descriptor['inputSchema']['properties'][key]['minLength'], 1)
                reply = server.handle({'jsonrpc': '2.0', 'id': 1, 'method': 'tools/call',
                                       'params': {'name': name, 'arguments': {key: ''}}})
                self.assertEqual(reply['error']['code'], -32602)

    def test_request_id_types(self):
        for ident in (None, True, False, 1.5, [], {}):
            with self.subTest(ident=ident):
                reply = server.handle({'jsonrpc': '2.0', 'id': ident, 'method': 'ping'})
                self.assertIsNone(reply['id'])
                self.assertEqual(reply['error']['code'], -32600)
        for ident in ('', 'request', 0, -1):
            self.assertEqual(server.handle({'jsonrpc': '2.0', 'id': ident, 'method': 'ping'}),
                             {'jsonrpc': '2.0', 'id': ident, 'result': {}})

    def test_poc_peer_and_sample_gates(self):
        import importlib.util
        from unittest.mock import Mock
        spec = importlib.util.spec_from_file_location('run_poc', Path(__file__).resolve().parents[2] / 'poc/run_poc.py')
        poc = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(poc)
        runtime = Path('/tmp/isolated-poc/game')
        mcp = Mock()
        mcp.tool.return_value = ({'text': str(runtime) + '\n'}, 0)
        self.assertEqual(poc.verify_peer(mcp, 12345, runtime), str(runtime))
        mcp.tool.assert_called_once_with('dfhack_eval_lua',
                                        {'code': 'print(dfhack.getDFPath())', 'port': 12345})
        for path in ('/other/game', '', 'game'):
            mcp.tool.return_value = ({'text': path}, 0)
            with self.assertRaisesRegex(RuntimeError, 'peer path mismatch'):
                poc.verify_peer(mcp, 12345, runtime)
        probe = {'frames': 60, 'frame_overlay_us': [1] * 60, 'failed_frames': 0}
        self.assertTrue(poc.valid_probe(probe))
        for change in ({'frames': 59}, {'frame_overlay_us': [1] * 59}, {'failed_frames': 1}):
            self.assertFalse(poc.valid_probe({**probe, **change}))

        with patch.object(poc, 'Client') as factory:
            client = factory.return_value.__enter__.return_value
            client.lua.return_value = {'text': str(runtime), 'return_code': 0}
            client.command.side_effect = ProtocolError('DFHack closed the RPC connection')
            path, death = poc.shutdown_peer(12345, runtime)
            factory.assert_called_once_with(port=12345)
            self.assertEqual(path, str(runtime))
            self.assertEqual(death['error']['type'], 'ProtocolError')
            client.command.assert_called_once_with('die')
            for path in ('/other/game', '', 'game'):
                client.command.reset_mock()
                client.lua.return_value = {'text': path, 'return_code': 0}
                with self.assertRaisesRegex(RuntimeError, 'peer path mismatch'):
                    poc.shutdown_peer(12345, runtime)
                client.command.assert_not_called()

    def test_stdio(self):
        requests = [
            {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {'protocolVersion': '2024-11-05'}},
            {'jsonrpc': '2.0', 'method': 'notifications/initialized'},
            {'jsonrpc': '2.0', 'id': 2, 'method': 'ping'},
            {'jsonrpc': '2.0', 'id': 3, 'method': 'tools/list'},
            {'jsonrpc': '2.0', 'id': 4, 'method': 'tools/call', 'params': {'name': 'df_search_structures', 'arguments': {'query': 'unit'}}},
            {'jsonrpc': '2.0', 'id': 5, 'method': 'tools/call', 'params': {'name': 'df_inspect_type', 'arguments': {'type_name': 'nonexistent'}}},
            {'jsonrpc': '2.0', 'id': 6, 'method': 'tools/call', 'params': {'name': 'dfhack_status', 'arguments': {'port': -1}}},
            {'jsonrpc': '2.0', 'id': 7, 'method': 'unknown'},
        ]
        proc = subprocess.run(['/usr/bin/python3', str(Path(__file__).with_name('server.py'))],
                              input='\n'.join(map(json.dumps, requests)) + '\n{\n',
                              capture_output=True, text=True, check=True)
        replies = [json.loads(line) for line in proc.stdout.splitlines()]
        self.assertEqual(len(replies), 8)
        self.assertEqual(replies[0]['result']['protocolVersion'], '2024-11-05')
        self.assertEqual(len(replies[2]['result']['tools']), 7)
        self.assertFalse(replies[3]['result']['isError'])
        self.assertTrue(replies[4]['result']['isError'])
        self.assertEqual(replies[5]['error']['code'], -32602)
        self.assertEqual(replies[6]['error']['code'], -32601)
        self.assertEqual(replies[7]['error']['code'], -32700)
        self.assertFalse(proc.stderr)

    def test_stdio_batches(self):
        ping = {'jsonrpc': '2.0', 'id': 2, 'method': 'ping'}
        notification = {'jsonrpc': '2.0', 'method': 'notifications/initialized'}
        initialize = {'jsonrpc': '2.0', 'id': 1, 'method': 'initialize',
                      'params': {'protocolVersion': '2025-03-26'}}
        inputs = [[initialize, notification, ping, 7], [], [notification], [notification, ping]]
        proc = subprocess.run(['/usr/bin/python3', str(Path(__file__).with_name('server.py'))],
                              input='\n'.join(map(json.dumps, inputs)) + '\n',
                              capture_output=True, text=True, check=True)
        replies = [json.loads(line) for line in proc.stdout.splitlines()]
        self.assertEqual(len(replies), 3)
        self.assertEqual(replies[0][0]['result']['protocolVersion'], '2025-03-26')
        self.assertEqual(replies[0][1], {'jsonrpc': '2.0', 'id': 2, 'result': {}})
        self.assertEqual(replies[0][2]['error']['code'], -32600)
        self.assertIsNone(replies[0][2]['id'])
        self.assertEqual(replies[1]['error']['code'], -32600)
        self.assertIsNone(replies[1]['id'])
        self.assertEqual(replies[2], [server.handle(ping)])
        self.assertFalse(proc.stderr)

    def test_tool_argument_protocol_errors(self):
        cases = [
            {'name': 'unknown'},
            {'name': 'dfhack_status', 'arguments': []},
            {'name': 'dfhack_status', 'arguments': {'extra': True}},
            {'name': 'dfhack_status', 'arguments': {'port': True}},
            {'name': 'dfhack_status', 'arguments': {'port': -1}},
            {'name': 'df_search_structures', 'arguments': {'query': 'x', 'kind': 'invalid'}},
            {'name': 'dfhack_run_command', 'arguments': {'command': 'x', 'args': [1]}},
            {'name': 'dfhack_eval_lua'},
        ]
        for params in cases:
            with self.subTest(params=params):
                reply = server.handle({'jsonrpc': '2.0', 'id': 9, 'method': 'tools/call', 'params': params})
                self.assertEqual(reply['error']['code'], -32602)
                self.assertNotIn('result', reply)

    def test_command_return_code_is_tool_error(self):
        for code in (0, 2):
            value = {'return_code': code, 'fragments': ['command output'], 'text': 'command output'}
            with self.subTest(code=code), patch.object(Client, '__init__', return_value=None), \
                    patch.object(Client, '__exit__'), patch.object(Client, 'command', return_value=value):
                reply = server.handle({'jsonrpc': '2.0', 'id': 10, 'method': 'tools/call',
                                       'params': {'name': 'dfhack_run_command', 'arguments': {'command': 'help'}}})
                self.assertEqual(reply['result']['isError'], bool(code))
                self.assertEqual(reply['result']['structuredContent'], value)

    def test_lua_status_propagation(self):
        for code, status in [("error('audit')", {'ok': False, 'error': '(dfhack_eval_lua):1: audit'}),
                             ('local =', {'ok': False, 'error': 'syntax error near ='}),
                             ("print('hello ]=] ]])')", {'ok': True}),
                             ('local values = {}; values[1] = values[2]', {'ok': True})]:
            def command(command_name, args):
                self.assertEqual(command_name, 'lua')
                wrapped = args[0]
                self.assertIn('dfhack.pcall', wrapped)
                self.assertIn(code, wrapped)
                self.assertIn(code + '\n]', wrapped)
                marker = re.search(r'__DFHACK_MCP_LUA_[0-9a-f]+__', wrapped)[0]
                fragments = ['hello\n', marker[:10], marker[10:] + json.dumps(status) + '\n']
                return {'return_code': 0, 'fragments': fragments, 'text': ''.join(fragments)}
            with self.subTest(code=code), patch.object(Client, '__init__', return_value=None), \
                    patch.object(Client, '__exit__'), patch.object(Client, 'command', side_effect=command):
                response = server.handle({'jsonrpc': '2.0', 'id': 11, 'method': 'tools/call',
                                          'params': {'name': 'dfhack_eval_lua', 'arguments': {'code': code}}})['result']
                self.assertEqual(response['isError'], not status['ok'])
                value = response['structuredContent']
                self.assertEqual(bool(value['return_code']), not status['ok'])
                self.assertEqual(value['text'], ''.join(value['fragments']))
                self.assertNotIn('__DFHACK_MCP_LUA_', value['text'])
                if not status['ok']:
                    self.assertEqual(value['error']['message'], status['error'])
                    self.assertIn(status['error'], response['content'][0]['text'])
                else:
                    self.assertEqual(value['text'], 'hello\n')

    def test_lua_missing_status_is_error(self):
        client = Client.__new__(Client)
        for text in ('', '__DFHACK_MCP_LUA_fixed__invalid', '__DFHACK_MCP_LUA_fixed__{}'):
            with self.subTest(text=text), patch('dfhack_rpc.uuid.uuid4') as ident, \
                    patch.object(client, 'command', return_value={'return_code': 0, 'fragments': [text], 'text': text}):
                ident.return_value.hex = 'fixed'
                with self.assertRaises(ProtocolError):
                    client.lua('print(1)')

    def test_offline(self):
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
            result = server.dfhack_status(port=sock.getsockname()[1])
        self.assertFalse(result['online'])
        self.assertIn('error', result)


class WireTests(unittest.TestCase):
    def test_layout_and_protobuf(self):
        self.assertEqual(HEADER.size, 8)
        self.assertEqual(HEADER.pack(1, 3), b'\x01\0\0\0\x03\0\0\0')
        self.assertEqual(fields(string_field(2, '中文'))[2][0].decode(), '中文')
        with self.assertRaises(ProtocolError):
            fields(b'\x0a\x05x')

    def test_fragmented_socket_text_and_failure(self):
        errors = []
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            listener.listen()
            def serve():
                try:
                    with listener.accept()[0] as sock:
                        def read(n):
                            out = b''
                            while len(out) < n:
                                out += sock.recv(n - len(out))
                            return out
                        self.assertEqual(read(12), b'DFHack?\n\x01\0\0\0')
                        for byte in b'DFHack!\n\x01\0\0\0':
                            sock.sendall(bytes([byte]))
                        ident, size = HEADER.unpack(read(8))
                        self.assertEqual(ident, 1)
                        self.assertEqual(fields(read(size))[1], [b'help'])
                        notification = b''
                        for raw in (b'\x1b[31mhello\x1b[0m', '中文 é'.encode('utf-8'), b' Urist \x82'):
                            fragment = b'\x0a' + bytes([len(raw)]) + raw
                            notification += b'\x0a' + bytes([len(fragment)]) + fragment
                        sock.sendall(HEADER.pack(-3, len(notification)) + notification + HEADER.pack(-2, 2))
                        self.assertEqual(HEADER.unpack(read(8)), (-4, 0))
                except Exception as exc:
                    errors.append(exc)
            thread = threading.Thread(target=serve)
            thread.start()
            with Client(port=listener.getsockname()[1]) as client:
                result = client.command('help')
                self.assertEqual(result, {'return_code': 2, 'fragments': ['hello', '中文 é', ' Urist é'],
                                          'text': 'hello中文 é Urist é'})
            thread.join(timeout=5)
            self.assertFalse(thread.is_alive())
            self.assertEqual(errors, [])


if __name__ == '__main__':
    unittest.main()
