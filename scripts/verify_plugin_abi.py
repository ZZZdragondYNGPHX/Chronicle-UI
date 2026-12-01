#!/usr/bin/env python3
"""Verify trusted DFHack plugin metadata after constructors run.

ELF plugins use the existing isolated ctypes loader. On Windows, PE exports are
validated before loading the DLL. --inspect-pe reads initialized PE symbol data
without executing code (also available on Linux for packaging/tests); it cannot
execute constructors; recognizes only a bounded constant-return constructor pattern.
"""
import argparse
import ctypes
import os
from contextlib import ExitStack
from pathlib import Path
import struct
import subprocess
import sys


class PEImage:
    """Bounded x64 PE/COFF export and data reader; no external dependencies."""

    def __init__(self, path):
        self.data = Path(path).read_bytes()
        if self.read(0, 2) != b'MZ':
            raise ValueError('Missing DOS signature')
        pe = self.unpack('<I', 0x3c)[0]
        if self.read(pe, 4) != b'PE\0\0':
            raise ValueError('Missing PE signature')
        machine, count, _, _, _, optional_size, _ = self.unpack('<HHIIIHH', pe + 4)
        if machine != 0x8664:
            raise ValueError('Expected Windows x64 PE/COFF image')
        optional = pe + 24
        self.read(optional, optional_size)
        if optional_size < 120 or self.unpack('<H', optional)[0] != 0x20b:
            raise ValueError('Expected PE32+ optional header')
        self.image_base = self.unpack('<Q', optional + 24)[0]
        self.header_size = self.unpack('<I', optional + 60)[0]
        if not self.unpack('<I', optional + 108)[0]:
            raise ValueError('Missing PE data directories')
        export_rva, export_size = self.unpack('<II', optional + 112)
        if not export_rva or export_size < 40:
            raise ValueError('Missing PE export directory')
        self.sections = []
        self.code_sections = []
        for index in range(count):
            section = optional + optional_size + index * 40
            self.read(section, 40)
            virtual_size, address, raw_size, raw_offset = self.unpack('<IIII', section + 8)
            self.sections.append((address, virtual_size, raw_size, raw_offset))
            if self.unpack("<I", section + 36)[0] & 0x20000000:
                self.code_sections.append((address, raw_size))
        directory = self.rva(export_rva, 40)
        _, _, _, _, _, _, functions, names, function_rva, name_rva, ordinal_rva = struct.unpack('<IIHHIIIIIII', directory)
        function_table = self.rva(function_rva, functions * 4)
        name_table = self.rva(name_rva, names * 4)
        ordinal_table = self.rva(ordinal_rva, names * 2)
        self.exports = {}
        for index in range(names):
            name = self.cstring(struct.unpack_from('<I', name_table, index * 4)[0])
            ordinal = struct.unpack_from('<H', ordinal_table, index * 2)[0]
            if ordinal >= functions or name in self.exports:
                raise ValueError('Invalid or duplicate PE export')
            address = struct.unpack_from('<I', function_table, ordinal * 4)[0]
            if not address or export_rva <= address < export_rva + export_size:
                raise ValueError('Null or forwarded PE export: ' + name)
            self.exports[name] = address

    def read(self, offset, size):
        if offset < 0 or size < 0 or offset + size > len(self.data):
            raise ValueError('Truncated PE image')
        return self.data[offset:offset + size]

    def unpack(self, fmt, offset):
        return struct.unpack(fmt, self.read(offset, struct.calcsize(fmt)))

    def rva(self, address, size):
        if 0 <= address < self.header_size and address + size <= self.header_size:
            return self.read(address, size)
        for start, virtual_size, raw_size, offset in self.sections:
            if start <= address < start + max(virtual_size, raw_size):
                relative = address - start
                if relative + size > raw_size:
                    raise ValueError('PE symbol has no initialized file data')
                return self.read(offset + relative, size)
        raise ValueError('PE RVA is outside mapped sections')

    def cstring(self, address):
        out = bytearray()
        for index in range(65536):
            char = self.rva(address + index, 1)
            if char == b'\0':
                return out.decode('utf-8')
            out += char
        raise ValueError('Unterminated PE string')

    def require_metadata_exports(self):
        for name in ('plugin_abi_version', 'plugin_version', 'plugin_git_description'):
            if name not in self.exports:
                raise ValueError('Missing PE export: ' + name)

    def constructor_string(self, symbol):
        # Official MSVC DFHack exports start at zero and are initialized by:
        # sub rsp,28; call rel32; mov [rip+symbol],rax; add rsp,28; ret.
        # Accept only a callee consisting exactly of lea rax,[rip+literal]; ret.
        # No emulation, arbitrary instruction execution or string searching.
        values = []
        for start, size in self.code_sections:
            code = self.rva(start, size)
            for offset in range(max(0, size - 20)):
                part = code[offset:offset + 21]
                if (part[:5] != b'\x48\x83\xec\x28\xe8' or
                    part[9:12] != b'\x48\x89\x05' or
                    part[16:21] != b'\x48\x83\xc4\x28\xc3'):
                    continue
                store = start + offset + 16 + struct.unpack_from('<i', part, 12)[0]
                if store != self.exports[symbol]:
                    continue
                callee = start + offset + 9 + struct.unpack_from('<i', part, 5)[0]
                body = self.rva(callee, 8)
                if body[:3] == b'\x48\x8d\x05' and body[7] == 0xc3:
                    values.append(self.cstring(callee + 7 + struct.unpack_from('<i', body, 3)[0]))
        if len(values) != 1:
            raise ValueError('PE metadata requires native DLL constructors: ' + symbol)
        return values[0]

    def metadata(self):
        self.require_metadata_exports()
        abi = struct.unpack('<i', self.rva(self.exports['plugin_abi_version'], 4))[0]
        if abi == 0:
            # Same constructor shape as strings, with an eax store and an
            # immediate integer-return callee (mov eax,imm32; ret).
            matches = []
            for start, size in self.code_sections:
                code = self.rva(start, size)
                for offset in range(max(0, size - 19)):
                    part = code[offset:offset + 20]
                    if (part[:5] != b'\x48\x83\xec\x28\xe8' or
                        part[9:11] != b'\x89\x05' or part[15:] != b'\x48\x83\xc4\x28\xc3'):
                        continue
                    if start + offset + 15 + struct.unpack_from('<i', part, 11)[0] != self.exports['plugin_abi_version']:
                        continue
                    target = start + offset + 9 + struct.unpack_from('<i', part, 5)[0]
                    body = self.rva(target, 6)
                    if body[0] == 0xb8 and body[5] == 0xc3:
                        matches.append(struct.unpack_from('<i', body, 1)[0])
            if len(matches) == 1:
                abi = matches[0]
        strings = []
        for name in ('plugin_version', 'plugin_git_description'):
            try:
                pointer = struct.unpack('<Q', self.rva(self.exports[name], 8))[0]
            except ValueError:
                pointer = 0  # MSVC places zero-initialized exports in virtual BSS.
            if pointer == 0:
                strings.append(self.constructor_string(name))
            elif pointer >= self.image_base:
                strings.append(self.cstring(pointer - self.image_base))
            else:
                raise ValueError('Invalid PE metadata pointer: ' + name)
        return abi, *strings


def read_pe_metadata(path):
    """Testable static metadata entry point; never loads the supplied binary."""
    return PEImage(path).metadata()


def loaded_metadata(plugin):
    return (ctypes.c_int.in_dll(plugin, 'plugin_abi_version').value,
            ctypes.c_char_p.in_dll(plugin, 'plugin_version').value.decode(),
            ctypes.c_char_p.in_dll(plugin, 'plugin_git_description').value.decode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime-dir', type=Path)
    parser.add_argument('--expected', type=int, required=True)
    parser.add_argument('--version', default='53.17-r1')
    parser.add_argument('--description', default='53.17-r1-0-g3bc63a22')
    parser.add_argument('--inspect-pe', action='store_true', help='Read initialized PE data without loading DLLs')
    parser.add_argument('--dll-dir', action='append', type=Path, default=[],
                        help='Additional native DLL dependency directory (e.g. the game root)')
    parser.add_argument('--native-worker', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('plugins', nargs='+', type=Path)
    args = parser.parse_args()
    if not args.inspect_pe and args.runtime_dir is None:
        parser.error('--runtime-dir is required for native ABI verification')
    if os.name == 'nt' and not args.inspect_pe:
        if not args.native_worker:
            # A DLL constructor can abort or deadlock before LoadLibrary returns.
            # Isolate it from CMake/packaging and never leave a CRT dialog open.
            try:
                result = subprocess.run(
                    [sys.executable, str(Path(__file__).resolve()), *sys.argv[1:], '--native-worker'],
                    capture_output=True, text=True, timeout=30,
                    creationflags=subprocess.CREATE_NO_WINDOW)
            except subprocess.TimeoutExpired:
                parser.error('Native DLL initialization timed out after 30 seconds')
            print(result.stdout, end='')
            print(result.stderr, end='', file=sys.stderr)
            if result.returncode:
                parser.error(f'Native DLL initialization failed (exit {result.returncode:#x})')
            return
        ctypes.windll.kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)
        crt = ctypes.CDLL('ucrtbase.dll')
        crt._set_abort_behavior(0, 3)
        crt._set_error_mode(2)  # _OUT_TO_STDERR
    try:
        with ExitStack() as stack:
            if args.inspect_pe:
                runtime = None
            elif os.name == 'nt':
                for directory in (args.runtime_dir, args.runtime_dir.parent, *args.dll_dir):
                    stack.enter_context(os.add_dll_directory(str(directory.resolve())))
                runtime = ctypes.CDLL(str((args.runtime_dir / 'dfhack.dll').resolve()))
            else:
                runtime = ctypes.CDLL(str((args.runtime_dir / 'libdfhack.so').resolve()), mode=ctypes.RTLD_GLOBAL)
            for path in args.plugins:
                if args.inspect_pe:
                    abi, version, description = read_pe_metadata(path)
                elif os.name == 'nt':
                    PEImage(path).require_metadata_exports()
                    plugin = ctypes.CDLL(str(path.resolve()))
                    abi, version, description = loaded_metadata(plugin)
                else:
                    plugin = ctypes.CDLL(str(path.resolve()), mode=ctypes.RTLD_LOCAL)
                    abi, version, description = loaded_metadata(plugin)
                print(f'{path}: ABI={abi}, version={version}, build={description}', flush=True)
                if (abi, version, description) != (args.expected, args.version, args.description):
                    parser.error('DFHack plugin metadata mismatch')
            del runtime
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
