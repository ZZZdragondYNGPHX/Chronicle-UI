"""Local DF structure and API references; never modifies reference targets."""
from collections import Counter
from functools import lru_cache
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
KINDS = {'struct-type', 'class-type', 'enum-type', 'bitfield-type', 'global-object',
         'df-other-vectors-type', 'df-linked-list-type'}


@lru_cache(maxsize=1)
def definitions():
    entries = []
    for path in sorted((ROOT / 'reference/dfhack/library/xml').glob('*.xml')):
        text = path.read_text()
        for node in ET.fromstring(text):
            if node.tag not in KINDS:
                continue
            name = node.get('name') if node.tag == 'global-object' else node.get('type-name')
            if name:
                pattern = rf'<{node.tag}\b[^>]*\b{"name" if node.tag == "global-object" else "type-name"}=[\'\"]{re.escape(name)}[\'\"]'
                match = re.search(pattern, text)
                entries.append((name, node, str(path.relative_to(ROOT)), text.count('\n', 0, match.start()) + 1))
    if not entries:
        raise FileNotFoundError('DF structures missing: initialize reference/dfhack/library/xml')
    return entries


def search_structures(query, kind=None, limit=20):
    if kind is not None and kind not in KINDS:
        raise ValueError(f'kind must be one of {sorted(KINDS)}')
    if not 1 <= limit <= 200:
        raise ValueError('limit must be between 1 and 200')
    matches = [dict(e.attrib, name=n, kind=e.tag, file=p, line=line)
               for n, e, p, line in definitions()
               if query.casefold() in n.casefold() and (kind is None or e.tag == kind)]
    return {'total': len(matches), 'results': matches[:limit]}


def tree(node):
    return {'kind': node.tag, **node.attrib,
            'text': (node.text or '').strip(), 'children': [tree(child) for child in node]}


def inspect_type(type_name):
    entries = [entry for entry in definitions() if entry[0] == type_name and entry[1].tag != 'global-object']
    if not entries:
        raise ValueError(f'Unknown DF type: {type_name}')
    name, node, path, line = entries[0]
    bases = []
    base = node.get('inherits-from')
    while base:
        entry = next((e for e in definitions() if e[0] == base and e[1].tag != 'global-object'), None)
        if entry is None:
            raise ValueError(f'Missing base type: {base}')
        bases.append({'name': base, 'definition': tree(entry[1])})
        base = entry[1].get('inherits-from')
    globals_ = [n for n, e, _, _ in definitions() if e.tag == 'global-object'
                and (e.get('type-name') == type_name
                     or any(child.get('type-name') == type_name for child in e))]
    return {'name': name, 'file': path, 'line': line, 'definition': tree(node),
            'bases': bases, 'xml': ET.tostring(node, encoding='unicode'),
            'access': {'cpp_type': f'df::{name}', 'lua_type': f'df.{name}',
                       'cpp_globals': [f'df::global::{n}' for n in globals_],
                       'lua_globals': [f'df.global.{n}' for n in globals_],
                       'field_syntax': {'cpp': 'instance->field', 'lua': 'instance.field'}}}


def statistics():
    return dict(Counter(node.tag for _, node, _, _ in definitions()))


def search_api(query, scope='all', limit=20):
    roots = {
        'dfhack_cpp': ['reference/dfhack/library', 'reference/dfhack/plugins'],
        'dfhack_lua': ['reference/dfhack-runtime/lua', 'reference/dfhack-runtime/scripts/gui',
                       'reference/dfhack/library/lua', 'reference/dfhack/scripts'],
        'g_src': ['reference/g_src'],
    }
    if scope not in ('all', *roots):
        raise ValueError('scope must be all, dfhack_cpp, dfhack_lua, or g_src')
    if not query or not 1 <= limit <= 200:
        raise ValueError('query must be nonempty and limit between 1 and 200')
    paths = [p for key, values in roots.items() if scope in ('all', key) for p in values if (ROOT / p).exists()]
    if not paths:
        return {'total': 0, 'results': [], 'unavailable_scope': scope}
    proc = subprocess.run(['rg', '--json', '--follow', '--fixed-strings', '--ignore-case', '--glob', '!reference/dfhack/library/xml/**', '--', query, *paths],
                          cwd=ROOT, capture_output=True, text=True)
    if proc.returncode not in (0, 1):
        raise OSError(proc.stderr.strip())
    import json
    results = []
    total = 0
    for line in proc.stdout.splitlines():
        item = json.loads(line)
        if item['type'] == 'match':
            total += 1
            data = item['data']
            if len(results) < limit:
                results.append({'file': data['path']['text'], 'line': data['line_number'],
                                'text': data['lines']['text'].strip()[:500]})
    return {'total': total, 'results': results}
