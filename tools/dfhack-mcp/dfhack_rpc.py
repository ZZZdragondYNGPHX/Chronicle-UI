"""DFHack 53.17-r1 RPC; see reference/dfhack/library/{RemoteClient,RemoteServer}.cpp.

Linux x86_64 RPCMessageHeader is int16_t, two padding bytes, int32_t.
Protobuf fields below follow library/proto/CoreProtocol.proto (no pip runtime).
"""
import json
import re
import socket
import struct
import uuid

HEADER = struct.Struct('<h2xi')
MAX_MESSAGE = 64 * 1048576
ANSI = re.compile(r'\x1b\[[0-?]*[ -/]*[@-~]')


class ProtocolError(Exception):
    pass


def varint(value):
    out = bytearray()
    while value > 127:
        out.append((value & 127) | 128)
        value >>= 7
    out.append(value)
    return bytes(out)


def string_field(number, value):
    data = value.encode('utf-8')
    return varint(number << 3 | 2) + varint(len(data)) + data


def fields(data):
    pos = 0

    def read_varint():
        nonlocal pos
        value = 0
        for shift in range(0, 70, 7):
            if pos >= len(data):
                raise ProtocolError('Truncated protobuf varint')
            byte = data[pos]
            pos += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value
        raise ProtocolError('Oversized protobuf varint')

    result = {}
    while pos < len(data):
        tag = read_varint()
        number, wire = tag >> 3, tag & 7
        if not number:
            raise ProtocolError('Invalid protobuf field 0')
        if wire == 0:
            value = read_varint()
        elif wire in (1, 2, 5):
            size = read_varint() if wire == 2 else {1: 8, 5: 4}[wire]
            if size > len(data) - pos:
                raise ProtocolError('Truncated protobuf field')
            value = data[pos:pos + size]
            pos += size
        else:
            raise ProtocolError(f'Unsupported protobuf wire type {wire}')
        result.setdefault(number, []).append(value)
    return result


class Client:
    def __init__(self, host='127.0.0.1', port=5000, timeout=5):
        self.socket = socket.create_connection((host, port), timeout)
        self.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        try:
            self.socket.sendall(b'DFHack?\n\x01\0\0\0')
            if self.read(12) != b'DFHack!\n\x01\0\0\0':
                raise ProtocolError('Invalid DFHack handshake')
        except Exception:
            self.socket.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        try:
            self.socket.sendall(HEADER.pack(-4, 0))
        except OSError:
            pass  # The server can already have exited (e.g. the die command).
        finally:
            self.socket.close()

    def read(self, size):
        data = bytearray()
        while len(data) < size:
            block = self.socket.recv(size - len(data))
            if not block:
                raise ProtocolError('DFHack closed the RPC connection')
            data.extend(block)
        return bytes(data)

    def call(self, method_id, payload=b''):
        if len(payload) > MAX_MESSAGE:
            raise ValueError('RPC request exceeds 64 MiB')
        self.socket.sendall(HEADER.pack(method_id, len(payload)) + payload)
        fragments = []
        while True:
            ident, size = HEADER.unpack(self.read(HEADER.size))
            if ident == -2:
                return {'return_code': size or 1, 'fragments': fragments, 'payload': b''}
            if not 0 <= size <= MAX_MESSAGE:
                raise ProtocolError(f'Invalid RPC message size: {size}')
            body = self.read(size)
            if ident == -1:
                return {'return_code': 0, 'fragments': fragments, 'payload': body}
            if ident != -3:
                raise ProtocolError(f'Unexpected RPC reply id: {ident}')
            for fragment in fields(body).get(1, []):
                raw = fields(fragment)[1][0]
                try:
                    text = raw.decode('utf-8')
                except UnicodeDecodeError:
                    text = raw.decode('cp437')
                fragments.append(ANSI.sub('', text))

    def version(self, method):
        request = (string_field(1, method) + string_field(2, 'dfproto.EmptyMessage')
                   + string_field(3, 'dfproto.StringMessage'))
        binding = self.call(0, request)
        if binding['return_code']:
            raise ProtocolError(f'BindMethod {method} failed: {binding}')
        ident = fields(binding['payload'])[1][0]
        result = self.call(ident)
        if result['return_code']:
            raise ProtocolError(f'{method} failed: {result}')
        return fields(result['payload'])[1][0].decode('utf-8')

    def command(self, command, args=()):
        payload = string_field(1, command) + b''.join(string_field(2, a) for a in args)
        result = self.call(1, payload)
        del result['payload']
        result['text'] = ''.join(result['fragments'])
        return result

    def lua(self, code):
        # lua.lua uses safecall and returns CR_OK even when the snippet fails.
        # Catch both load and execution errors inside that command and require
        # an invocation-specific status record instead of guessing from output.
        marker = '__DFHACK_MCP_LUA_' + uuid.uuid4().hex + '__'
        equals = ''
        while ']' + equals + ']' in code:
            equals += '='
        literal = '[' + equals + '[\n' + code + '\n]' + equals + ']'
        wrapped = f'''
local emit, encode, call = print, require('json').encode, dfhack.pcall
local fn, err = load({literal}, '=(dfhack_eval_lua)', 't', _ENV)
local ok = false
if fn then ok, err = call(fn) end
emit('{marker}' .. encode({{ok=ok, error=not ok and tostring(err) or nil}}))
'''
        result = self.command('lua', [wrapped])
        if result['return_code']:
            return result
        output, separator, record = result['text'].rpartition(marker)
        if not separator:
            raise ProtocolError('Lua evaluation returned no execution status')
        try:
            status = json.loads(record)
            if not isinstance(status, dict) or type(status.get('ok')) is not bool:
                raise ValueError('Invalid Lua status')
        except (ValueError, TypeError) as exc:
            raise ProtocolError('Invalid Lua execution status') from exc
        remaining = len(output)
        fragments = []
        for fragment in result['fragments']:
            if remaining <= 0:
                break
            fragments.append(fragment[:remaining])
            remaining -= len(fragment)
        if not status['ok']:
            message = status.get('error') or 'Lua evaluation failed'
            result['return_code'] = 1
            result['error'] = {'type': 'LuaError', 'message': message}
            fragments.append(message + '\n')
        result['fragments'] = fragments
        result['text'] = ''.join(fragments)
        return result
