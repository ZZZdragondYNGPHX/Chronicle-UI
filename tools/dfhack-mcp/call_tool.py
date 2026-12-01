#!/usr/bin/env python3
"""Invoke the local DFHack MCP over stdio (including its initialization handshake)."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tool')
    parser.add_argument('--arguments', type=Path, help='UTF-8 JSON argument file')
    args = parser.parse_args()
    arguments = json.loads(args.arguments.read_text(encoding='utf-8')) if args.arguments else {}
    with subprocess.Popen(
        [sys.executable, '-u', str(Path(__file__).with_name('server.py'))],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding='utf-8', env={**os.environ, 'PYTHONUTF8': '1'},
    ) as process:
        def send(message):
            process.stdin.write(json.dumps(message, ensure_ascii=False) + '\n')
            process.stdin.flush()
        try:
            send({'jsonrpc': '2.0', 'id': 1, 'method': 'initialize', 'params': {
                'protocolVersion': '2025-11-25', 'capabilities': {},
                'clientInfo': {'name': 'dfhack-native-playtest', 'version': '1.0.0'}}})
            initialized = json.loads(process.stdout.readline())
            if 'error' in initialized:
                raise RuntimeError(initialized['error'])
            send({'jsonrpc': '2.0', 'method': 'notifications/initialized'})
            send({'jsonrpc': '2.0', 'id': 2,
                  'method': 'tools/list' if args.tool == 'list' else 'tools/call',
                  'params': {} if args.tool == 'list' else {'name': args.tool, 'arguments': arguments}})
            response = json.loads(process.stdout.readline())
            print(json.dumps(response, ensure_ascii=False, indent=2))
            if 'error' in response or response.get('result', {}).get('isError'):
                return 1
        finally:
            process.stdin.close()
            process.wait(timeout=10)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
