#!/usr/bin/env python3
"""Zero-dependency PNG atlas builder.

Inputs: <src-dir>/<key>.png. With --grid-slice COLSxROWS, read
<src-dir>/<atlas>_000.png, _001.png, ... in row-major key order;
a single sheet may instead be named <atlas>.png or selected with --grid-image.
--keys selects a subset
for an anchor sheet; all other atlas cells remain transparent.
Supports non-interlaced 8-bit grayscale, RGB, indexed, gray-alpha and RGBA PNG.
"""
import argparse
import json
from pathlib import Path
import struct
import tempfile
import zlib

SIGNATURE = b'\x89PNG\r\n\x1a\n'


def read_png(path):
    data = Path(path).read_bytes()
    if data[:8] != SIGNATURE:
        raise ValueError(f'{path}: invalid PNG signature')
    pos, chunks, palette, transparency = 8, [], None, b''
    header = None
    ended = False
    while pos < len(data):
        if pos + 12 > len(data):
            raise ValueError(f'{path}: truncated chunk')
        n = struct.unpack_from('>I', data, pos)[0]
        kind, payload = data[pos + 4:pos + 8], data[pos + 8:pos + 8 + n]
        if pos + n + 12 > len(data):
            raise ValueError(f'{path}: truncated chunk payload')
        crc = struct.unpack_from('>I', data, pos + 8 + n)[0]
        if zlib.crc32(kind + payload) & 0xffffffff != crc:
            raise ValueError(f'{path}: CRC mismatch')
        if kind == b'IHDR':
            header = struct.unpack('>IIBBBBB', payload)
        elif kind == b'PLTE':
            palette = payload
        elif kind == b'tRNS':
            transparency = payload
        elif kind == b'IDAT':
            chunks.append(payload)
        elif kind == b'IEND':
            ended = True
            break
        elif kind[:1].isupper() and kind not in (b'IHDR',):
            raise ValueError(f'{path}: unsupported critical chunk {kind!r}')
        pos += n + 12
    if header is None or not ended:
        raise ValueError(f'{path}: missing IHDR or IEND')
    w, h, depth, color, compression, filtering, interlace = header
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(color)
    if not w or not h or depth != 8 or not channels or compression or filtering or interlace:
        raise ValueError(f'{path}: requires non-interlaced 8-bit PNG')
    raw = zlib.decompress(b''.join(chunks))
    stride = w * channels
    if len(raw) != h * (stride + 1):
        raise ValueError(f'{path}: invalid scanline length')
    out, prev = bytearray(), bytearray(stride)
    for y in range(h):
        offset = y * (stride + 1)
        f, row = raw[offset], bytearray(raw[offset + 1:offset + 1 + stride])
        if f > 4:
            raise ValueError(f'{path}: invalid PNG filter {f}')
        for x in range(stride):
            a = row[x - channels] if x >= channels else 0
            b = prev[x]
            c = prev[x - channels] if x >= channels else 0
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            predictor = a if pa <= pb and pa <= pc else b if pb <= pc else c
            row[x] = (row[x] + (0, a, b, (a + b) // 2, predictor)[f]) & 255
        for x in range(0, stride, channels):
            v = row[x:x + channels]
            if color == 6:
                out.extend(v)
            elif color == 2:
                alpha = 0 if transparency and tuple(v) == struct.unpack('>HHH', transparency) else 255
                out.extend((*v, alpha))
            elif color == 3:
                idx = v[0]
                if palette is None or 3 * idx + 3 > len(palette):
                    raise ValueError(f'{path}: invalid palette index')
                out.extend((*palette[3 * idx:3 * idx + 3], transparency[idx] if idx < len(transparency) else 255))
            else:
                alpha = v[1] if color == 4 else 0 if transparency and v[0] == struct.unpack('>H', transparency)[0] else 255
                out.extend((v[0], v[0], v[0], alpha))
        prev = row
    return w, h, out


def write_png(path, w, h, pixels):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
    raw = b''.join(b'\0' + pixels[y * w * 4:(y + 1) * w * 4] for y in range(h))
    Path(path).write_bytes(SIGNATURE + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


def crop(image, left, top, right, bottom):
    w, _, p = image
    return right - left, bottom - top, bytearray(b''.join(p[(y * w + left) * 4:(y * w + right) * 4] for y in range(top, bottom)))


def remove_background(image, tolerance):
    w, h, p = image
    # Existing alpha is authoritative: never erase opaque parts of a cutout.
    if any(p[j] < 255 for j in range(3, len(p), 4)):
        return
    corners = [0, w - 1, (h - 1) * w, w * h - 1]
    colors = [tuple(p[j * 4:j * 4 + 3]) for j in corners]
    reference = colors[0]
    if any(max(abs(a - b) for a, b in zip(reference, c)) > tolerance for c in colors):
        raise ValueError('opaque background corners disagree; supply a transparent PNG or adjust --background-tolerance')
    seen, stack = bytearray(w * h), []
    for j in range(w * h):
        if j < w or j >= (h - 1) * w or j % w in (0, w - 1):
            stack.append(j)
    while stack:
        j = stack.pop()
        if seen[j]:
            continue
        seen[j] = 1
        if max(abs(p[j * 4 + c] - reference[c]) for c in range(3)) > tolerance:
            continue
        p[j * 4 + 3] = 0
        x, y = j % w, j // w
        if x: stack.append(j - 1)
        if x + 1 < w: stack.append(j + 1)
        if y: stack.append(j - w)
        if y + 1 < h: stack.append(j + w)


def normalize(image, cell, padding, tolerance):
    remove_background(image, tolerance)
    w, h, p = image
    visible = [j for j in range(w * h) if p[j * 4 + 3]]
    if not visible:
        raise ValueError('source has no visible pixels after background removal')
    image = crop(image, min(j % w for j in visible), min(j // w for j in visible), max(j % w for j in visible) + 1, max(j // w for j in visible) + 1)
    w, h, p = image
    inset = max(1, round(cell * padding))
    available = cell - 2 * inset
    scale = min(available / w, available / h)
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    out = bytearray(cell * cell * 4)
    # Area resampling in premultiplied alpha, including when upscaling.
    for dy in range(nh):
        y0, y1 = dy * h / nh, (dy + 1) * h / nh
        for dx in range(nw):
            x0, x1 = dx * w / nw, (dx + 1) * w / nw
            total, alpha, rgb = 0.0, 0.0, [0.0, 0.0, 0.0]
            for sy in range(int(y0), min(h, int(y1) + 1)):
                wy = max(0, min(y1, sy + 1) - max(y0, sy))
                for sx in range(int(x0), min(w, int(x1) + 1)):
                    weight = wy * max(0, min(x1, sx + 1) - max(x0, sx))
                    j = (sy * w + sx) * 4
                    a = p[j + 3] * weight
                    total += weight
                    alpha += a
                    for c in range(3): rgb[c] += p[j + c] * a
            j = ((dy + (cell - nh) // 2) * cell + dx + (cell - nw) // 2) * 4
            if alpha:
                out[j:j + 4] = bytes([round(v / alpha) for v in rgb] + [round(alpha / total)])
    # Transparent RGB must carry edge color for straight-alpha linear sampling.
    queue = [j for j in range(cell * cell) if out[j * 4 + 3]]
    seen = bytearray(cell * cell)
    for j in queue: seen[j] = 1
    for j in queue:
        x, y = j % cell, j // cell
        neighbors = ([j - 1] if x else []) + ([j + 1] if x + 1 < cell else []) + ([j - cell] if y else []) + ([j + cell] if y + 1 < cell else [])
        for k in neighbors:
            if not seen[k]:
                seen[k] = 1
                out[k * 4:k * 4 + 3] = out[j * 4:j * 4 + 3]
                queue.append(k)
    return out


def load_manifest(path):
    atlases = json.loads(Path(path).read_text())['atlases']
    for name, spec in atlases.items():
        keys, cell = spec['keys'], spec['cell_size']
        if cell <= 0 or cell % 4 or spec['columns'] <= 0 or spec['rows'] <= 0:
            raise ValueError(f'{name}: invalid grid dimensions')
        if len(keys) != spec['columns'] * spec['rows'] or len(set(keys)) != len(keys):
            raise ValueError(f'{name}: key count or uniqueness mismatch')
        if not 0 <= spec['padding_ratio'] < 0.5:
            raise ValueError(f'{name}: invalid padding_ratio')
    return atlases


def build(name, spec, args):
    cell, cols, rows = spec['cell_size'], spec['columns'], spec['rows']
    w, h = cols * cell, rows * cell
    if w % cell or h % cell or cell % 4:
        raise ValueError('invalid atlas dimensions')
    keys = args.keys.split(',') if args.keys else spec['keys']
    if len(set(keys)) != len(keys) or set(keys) - set(spec['keys']):
        raise ValueError(f'{name}: unknown or repeated --keys')
    if args.grid_image and (not args.grid_slice or len(keys) > args.grid_slice[0] * args.grid_slice[1]):
        raise ValueError('--grid-image requires --grid-slice with enough cells for all selected keys')
    pixels, icons, sheets = bytearray(w * h * 4), {}, {}
    for index, key in enumerate(spec['keys']):
        col, row = index % cols, index // cols
        if key not in keys:
            continue
        icons[key] = {'col': col, 'row': row}
        if args.grid_slice:
            gx, gy = args.grid_slice
            n = keys.index(key)
            sheet_index, slot = divmod(n, gx * gy)
            if sheet_index not in sheets:
                path = args.grid_image if args.grid_image else args.src_dir / f'{name}_{sheet_index:03d}.png'
                if not args.grid_image and sheet_index == 0 and len(keys) <= gx * gy and not path.exists():
                    path = args.src_dir / f'{name}.png'
                sheets[sheet_index] = read_png(path)
            image = sheets[sheet_index]
            sw, sh, _ = image
            if sw % gx or sh % gy:
                raise ValueError('grid sheet dimensions must be divisible by --grid-slice')
            x, y = slot % gx, slot // gx
            image = crop(image, x * sw // gx, y * sh // gy, (x + 1) * sw // gx, (y + 1) * sh // gy)
        else:
            image = read_png(args.src_dir / f'{key}.png')
        tile = normalize(image, cell, spec['padding_ratio'], args.background_tolerance)
        for y in range(cell):
            for x in range(cell):
                if (x in (0, cell - 1) or y in (0, cell - 1)) and tile[(y * cell + x) * 4 + 3] > args.edge_alpha_tolerance:
                    raise ValueError(f'{key}: alpha leaks into outer 1px border')
            start = ((row * cell + y) * w + col * cell) * 4
            pixels[start:start + cell * 4] = tile[y * cell * 4:(y + 1) * cell * 4]
    args.out_dir.mkdir(parents=True, exist_ok=True)
    write_png(args.out_dir / f'{name}.png', w, h, pixels)
    (args.out_dir / f'{name}.json').write_text(json.dumps({'width': w, 'height': h, 'cell_size': cell, 'icons': icons}, indent=2) + '\n')
    print(f'{name}: {w}x{h}, {len(keys)}/{len(spec["keys"])} icons, border alpha OK')


def self_test():
    with tempfile.TemporaryDirectory(prefix='df-atlas-') as directory:
        root = Path(directory)
        # Opaque white exterior, colored subject, enclosed white hole preserved.
        p = bytearray([255, 255, 255, 255] * 24 * 20)
        for y in range(4, 16):
            for x in range(6, 18): p[(y * 24 + x) * 4:(y * 24 + x) * 4 + 4] = bytes((160, 70, 30, 255))
        p[(10 * 24 + 12) * 4:(10 * 24 + 12) * 4 + 4] = bytes((255, 255, 255, 255))
        write_png(root / 'opaque.png', 24, 20, p)
        transparent = bytearray([0, 0, 0, 0] * 24 * 20)
        for y in range(3, 17):
            for x in range(9, 15): transparent[(y * 24 + x) * 4:(y * 24 + x) * 4 + 4] = bytes((40, 100, 170, 128))
        write_png(root / 'transparent.png', 24, 20, transparent)
        manifest = root / 'manifest.json'
        manifest.write_text(json.dumps({'atlases': {'test': {'cell_size': 32, 'columns': 2, 'rows': 1, 'padding_ratio': 0.10, 'keys': ['opaque', 'transparent']}}}))
        spec = load_manifest(manifest)['test']
        args = argparse.Namespace(src_dir=root, out_dir=root / 'out', keys=None, grid_slice=None, grid_image=None, background_tolerance=12, edge_alpha_tolerance=0)
        build('test', spec, args)
        w, h, result = read_png(args.out_dir / 'test.png')
        assert (w, h) == (64, 32)
        metadata = json.loads((args.out_dir / 'test.json').read_text())
        assert metadata == {'width': 64, 'height': 32, 'cell_size': 32, 'icons': {'opaque': {'col': 0, 'row': 0}, 'transparent': {'col': 1, 'row': 0}}}
        for offset in (0, 32):
            visible = [(x, y) for y in range(32) for x in range(32) if result[(y * 64 + x + offset) * 4 + 3]]
            assert min(x for x, y in visible) >= 3 and max(x for x, y in visible) <= 28
            assert abs(min(x for x, y in visible) + max(x for x, y in visible) - 31) <= 1
            assert abs(min(y for x, y in visible) + max(y for x, y in visible) - 31) <= 1
            for y in range(32):
                for x in range(32):
                    if x in (0, 31) or y in (0, 31): assert result[(y * 64 + x + offset) * 4 + 3] == 0
        assert max(result[(y * 64 + x) * 4 + 3] for y in range(32) for x in range(32, 64)) == 128
        assert any(result[j:j + 3] == bytes((255, 255, 255)) and result[j + 3] for j in range(0, len(result), 4))
        # Exercise the grid-sheet route too.
        write_png(root / 'test.png', w, h, result)
        args.grid_slice = (2, 1)
        args.out_dir = root / 'grid'
        build('test', spec, args)
        # Partial packing retains the full grid and the selected key's fixed slot.
        args.keys = 'transparent'
        args.grid_slice = None
        args.out_dir = root / 'partial'
        build('test', spec, args)
        metadata = json.loads((args.out_dir / 'test.json').read_text())
        assert metadata == {'width': 64, 'height': 32, 'cell_size': 32, 'icons': {'transparent': {'col': 1, 'row': 0}}}
        w, h, result = read_png(args.out_dir / 'test.png')
        assert (w, h) == (64, 32)
        assert all(result[(y * w + x) * 4 + 3] == 0 for y in range(h) for x in range(32))
        assert any(result[(y * w + x) * 4 + 3] for y in range(h) for x in range(32, 64))
    print('self-test: PASS (background, crop, premultiplied resize, centering, alpha border, PNG/JSON, grid slice; temporary files cleaned)')


def grid(value):
    try:
        x, y = map(int, value.lower().split('x'))
        if x > 0 and y > 0: return x, y
    except ValueError:
        pass
    raise argparse.ArgumentTypeError('expected positive COLSxROWS, e.g. 2x2')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true')
    parser.add_argument('--manifest', type=Path, default=Path('data/assets/atlas_manifest.json'))
    parser.add_argument('--src-dir', type=Path)
    parser.add_argument('--out-dir', type=Path, default=Path('data/assets'))
    parser.add_argument('--atlas', default='all')
    parser.add_argument('--keys', help='ordered keys in a partial grid sheet; other cells stay empty')
    parser.add_argument('--grid-slice', type=grid)
    parser.add_argument('--grid-image', type=Path, help='single anchor/batch PNG; use --keys to specify its row-major subjects')
    parser.add_argument('--background-tolerance', type=int, default=12)
    parser.add_argument('--edge-alpha-tolerance', type=int, default=0)
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return
    if args.src_dir is None: parser.error('--src-dir is required')
    if not 0 <= args.background_tolerance <= 255 or not 0 <= args.edge_alpha_tolerance <= 255:
        parser.error('tolerances must be in 0..255')
    atlases = load_manifest(args.manifest)
    if args.atlas != 'all' and args.atlas not in atlases: parser.error('unknown --atlas')
    if args.keys and args.atlas == 'all': parser.error('--keys requires a specific --atlas')
    for name, spec in atlases.items():
        if args.atlas in ('all', name): build(name, spec, args)


if __name__ == '__main__':
    main()
