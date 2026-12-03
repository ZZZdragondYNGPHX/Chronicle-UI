#!/usr/bin/env python3
"""Generate Dwarf Fortress art with the OpenAI-compatible Images API.

anchors writes 3 approval sheets under data/assets/anchors; atlas writes
individual <key>.png files under data/assets/generated (use as builder src-dir).
--dry-run performs no network access and requires no credential.
"""
import argparse
import base64
import json
import os
from pathlib import Path
import sys
import tempfile
import urllib.error
import urllib.request

STYLE = (
    'Dwarf Fortress illuminated antiquarian bestiary and builders manual. '
    'Medieval hand-cut woodblock engraving, iron-gall ink, crisp bold contours, '
    'restrained fine hatching and mineral watercolor washes. Strong instantly '
    'readable silhouettes, generous negative space, consistent three-quarter '
    'view slightly from above. True transparent background, no parchment sheet, '
    'no scenic backdrop, no lettering, labels, numbers, borders, watermarks or logos. '
    'Category color coding: stone and construction muted slate and ochre; wood '
    'warm umber; metal cool iron blue-gray; magma restrained vermilion; plants '
    'sage green; medicine ivory and muted red; zones subdued teal; nobility '
    'muted purple and antique gold. Do not use glossy 3D rendering or modern UI glyphs. '
)
ANCHORS = {
    'buildings_atlas': ('anchor_buildings.png', [
        'dwarven carpenter workshop with workbench, saw and timber',
        'dwarven magma smelter with stone furnace and small vermilion lava channel',
        'sturdy simple dwarven wooden bed with blanket',
        'raised dwarven drawbridge with chains and stone abutments']),
    'portraits_atlas': ('anchor_portraits.png', [
        'male dwarf miner with beard, mining helmet and pickaxe',
        'female dwarf blacksmith with leather apron and forging hammer',
        'dwarf crossbow marksman with crossbow and quiver',
        'dwarf noble with ornate robe and modest gold circlet']),
    'items_zones_atlas': ('anchor_items_zones.png', [
        'single iron ingot', 'dwarven ale barrel with iron hoops',
        'dwarven battle axe', 'hospital medicine chest with a simple red medical cross symbol']),
}
# Names whose gameplay meaning is not evident from the identifier alone.
SUBJECTS = {
    'ws_farmer': 'dwarven farmer workshop for processing plants, not a farm field',
    'ws_bowyer': 'dwarven crossbow-making workshop',
    'ws_siege': 'dwarven siege engine workshop',
    'ws_quern': 'small hand-operated grain grinding quern',
    'fur_wood': 'wood furnace for producing charcoal',
    'item_sheet': 'sheet of parchment or paper',
    'zone_pit_pond': 'designated pit and pond zone',
    'siege_bolt_thrower': 'dwarven siege bolt throwing engine',
}
PREFIXES = {
    'desig': 'digging or designation marker representing',
    'cons': 'stone construction', 'ws': 'dwarven workshop',
    'fur': 'dwarven furnace', 'furn': 'furniture', 'door': 'doorway or barrier',
    'mech': 'dwarven mechanical power component', 'trap': 'dwarven trap mechanism',
    'med': 'medical task symbol', 'rel': 'relationship symbol',
    'duty': 'military duty symbol', 'act': 'action symbol',
    'zone': 'activity zone symbol', 'noble': 'dwarven official role symbol',
    'slot': 'equipment slot object', 'item': 'inventory object',
}


def subject(key):
    if key in SUBJECTS:
        return SUBJECTS[key]
    parts = key.split('_')
    gender = {'m': 'male', 'f': 'female'}.get(parts[-1])
    if gender:
        parts = parts[:-1]
    prefix = PREFIXES.get(parts[0], parts[0])
    return ' '.join(([gender] if gender else []) + [prefix] + parts[1:])


def plans(args, atlases):
    selected = [args.atlas] if args.atlas else list(atlases)
    if any(name not in atlases for name in selected):
        raise ValueError('unknown --atlas')
    if args.mode == 'anchors':
        if args.keys:
            raise ValueError('--keys is only valid in atlas mode')
        root = args.out_dir or Path('data/assets/anchors')
        for name in selected:
            filename, subjects = ANCHORS[name]
            prompt = STYLE + (
                'Create one square approval sheet with exactly four isolated illustrations '
                'in a precise 2 by 2 grid. Equal cells, each subject fully contained with '
                'at least 10 percent empty margins, no overlap or grid lines. '
                'Row-major order: ' + '; '.join(subjects) + '.'
            )
            if name == 'portraits_atlas':
                prompt += ' Portrait subjects use consistent waist-up framing, equivalent head scale.'
            yield root / filename, prompt
    else:
        if not args.atlas:
            raise ValueError('--mode atlas requires --atlas')
        keys = args.keys.split(',') if args.keys else atlases[args.atlas]['keys']
        if len(set(keys)) != len(keys) or set(keys) - set(atlases[args.atlas]['keys']):
            raise ValueError('unknown or repeated --keys')
        root = args.out_dir or Path('data/assets/generated')
        for key in keys:
            yield root / f'{key}.png', STYLE + 'One single isolated game asset: ' + subject(key) + '. Center it fully inside the square with at least 10 percent empty margin on every side.'


def request_body(fields, reference):
    if reference is None:
        return json.dumps(fields).encode(), 'application/json'
    boundary = 'df-image-' + os.urandom(16).hex()
    parts = []
    for key, value in fields.items():
        parts.append((f'--{boundary}\r\nContent-Disposition: form-data; name="{key}"\r\n\r\n{value}\r\n').encode())
    parts.append((f'--{boundary}\r\nContent-Disposition: form-data; name="image"; filename="reference.png"\r\nContent-Type: image/png\r\n\r\n').encode() + reference.read_bytes() + b'\r\n')
    parts.append(f'--{boundary}--\r\n'.encode())
    return b''.join(parts), 'multipart/form-data; boundary=' + boundary


def is_png(path):
    if not path.is_file() or path.stat().st_size == 0:
        return False
    with path.open('rb') as image:
        return image.read(8) == b'\x89PNG\r\n\x1a\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mode', choices=['anchors', 'atlas'], required=True)
    parser.add_argument('--atlas')
    parser.add_argument('--keys')
    parser.add_argument('--model', default='gpt-image-2.6')
    parser.add_argument('--size', default='1024x1024')
    parser.add_argument('--background', default='transparent', choices=['transparent', 'opaque', 'auto'])
    parser.add_argument('--reference', type=Path)
    parser.add_argument('--resume', action='store_true')
    parser.add_argument('--dry-run', action='store_true')
    parser.add_argument('--manifest', type=Path, default=Path('data/assets/atlas_manifest.json'))
    parser.add_argument('--out-dir', type=Path)
    args = parser.parse_args()
    atlases = json.loads(args.manifest.read_text())['atlases']
    jobs = list(plans(args, atlases))
    if args.reference and not args.reference.is_file():
        parser.error('--reference must point to an existing PNG')
    base = os.environ.get('OPENAI_BASE_URL', 'https://api.openai.com/v1').rstrip('/')
    # Never print endpoints: configured URLs can contain credentials or query tokens.
    if not base.startswith(('https://', 'http://')):
        parser.error('OPENAI_BASE_URL must be an http(s) API root ending in /v1')
    endpoint = '/images/edits' if args.reference else '/images/generations'
    pending = [(path, prompt) for path, prompt in jobs if not (args.resume and is_png(path))]
    if not args.dry_run and pending and not os.environ.get('OPENAI_API_KEY', '').strip():
        parser.error('missing OPENAI_API_KEY; configure it locally. OPENAI_BASE_URL is optional (default https://api.openai.com/v1).')
    for path, prompt in jobs:
        if args.resume and is_png(path):
            print(f'SKIP {path}')
            continue
        fields = {'model': args.model, 'prompt': prompt, 'size': args.size, 'background': args.background, 'n': 1, 'output_format': 'png'}
        if args.dry_run:
            print(json.dumps({'method': 'POST', 'endpoint': endpoint, 'base_url_source': 'OPENAI_BASE_URL' if 'OPENAI_BASE_URL' in os.environ else 'default', 'output': str(path), 'reference': str(args.reference) if args.reference else None, 'request': fields}, ensure_ascii=False))
            continue
        body, content_type = request_body(fields, args.reference)
        request = urllib.request.Request(base + endpoint, data=body, headers={'Authorization': 'Bearer ' + os.environ['OPENAI_API_KEY'], 'Content-Type': content_type}, method='POST')
        try:
            with urllib.request.urlopen(request, timeout=300) as response:
                result = json.load(response)
        except urllib.error.HTTPError as error:
            # Raw service errors may reflect headers/credentials; report status only.
            raise RuntimeError(f'Images API {endpoint}: HTTP {error.code}; no image saved') from None
        except urllib.error.URLError:
            raise RuntimeError(f'Images API {endpoint}: connection failed; check OPENAI_BASE_URL and network') from None
        entry = result['data'][0]
        if not entry.get('b64_json'):
            raise ValueError('Images API returned no b64_json PNG; no image saved')
        image = base64.b64decode(entry['b64_json'], validate=True)
        if not image.startswith(b'\x89PNG\r\n\x1a\n'):
            raise ValueError('Images API response is not a PNG; no image saved')
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary_path = None
        try:
            with tempfile.NamedTemporaryFile(dir=path.parent, prefix=path.name + '.', suffix='.tmp', delete=False) as temporary:
                temporary_path = Path(temporary.name)
                temporary.write(image)
            os.replace(temporary_path, path)
        finally:
            if temporary_path is not None:
                temporary_path.unlink(missing_ok=True)
        print(f'SAVED {path}')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, KeyError, IndexError, OSError, RuntimeError) as error:
        print(f'error: {error}', file=sys.stderr)
        sys.exit(1)
