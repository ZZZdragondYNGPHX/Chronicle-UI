#!/usr/bin/env python3
"""Generate x64 MSVC import libraries from the installed DFHack DLL exports.

The Steam runtime ships DLLs but no .lib files. Keep generated development
artifacts outside the game installation; data exports must retain DATA linkage.
"""
import argparse
from pathlib import Path
import subprocess

from verify_plugin_abi import PEImage


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime-dir', type=Path, required=True)
    parser.add_argument('--out-dir', type=Path, required=True)
    parser.add_argument('--lib-tool', default='lib.exe')
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    for name in ('dfhack', 'lua53'):
        pe = PEImage(args.runtime_dir / f'{name}.dll')
        exports = []
        for symbol, rva in sorted(pe.exports.items()):
            is_code = any(start <= rva < start + size for start, size in pe.code_sections)
            exports.append(f'  {symbol}' + ('' if is_code else ' DATA'))
        definition = args.out_dir / f'{name}.def'
        definition.write_text(f'LIBRARY {name}.dll\nEXPORTS\n' + '\n'.join(exports) + '\n', encoding='utf-8')
        subprocess.run([args.lib_tool, '/nologo', '/machine:x64', f'/def:{definition}',
                        f'/out:{args.out_dir / (name + ".lib")}'], check=True)


if __name__ == '__main__':
    main()
