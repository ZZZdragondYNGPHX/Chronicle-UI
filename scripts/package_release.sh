#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
platform=
build_dir=
out_dir=
usage() {
    printf 'Usage: package_release.sh --platform <linux-x86_64|windows-x64> --build-dir PATH --out-dir PATH\n'
}
while (($#)); do
    case "$1" in
        --platform|--build-dir|--out-dir)
            (($#>=2)) || { usage >&2; exit 2; }
            case "$1" in --platform) platform=$2;; --build-dir) build_dir=$2;; --out-dir) out_dir=$2;; esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
[[ "$platform" == linux-x86_64 || "$platform" == windows-x64 ]] && [[ -n "$build_dir" && -n "$out_dir" ]] || { usage >&2; exit 2; }
python3 - "$root" "$platform" "$build_dir" "$out_dir" <<'PY'
import gzip
import hashlib
import io
from pathlib import Path
import sys
import tarfile
import tempfile
import zipfile

root, platform, build, output = sys.argv[1:]
root, build, output = Path(root), Path(build), Path(output)
windows = platform == 'windows-x64'
plugin = 'chronicle-ui.plug.dll' if windows else 'chronicle-ui.plug.so'
shim = 'dfhooks_chronicle_ui.dll' if windows else 'libdfhooks_chronicle_ui.so'
installer = 'install_mod.ps1' if windows else 'install_mod.sh'

def artifact(name, subdir):
    for relative in (name, 'Release/' + name, 'RelWithDebInfo/' + name, subdir + '/' + name):
        candidate = build / relative
        if candidate.is_file():
            return candidate
    candidates = sorted(build.glob('*/' + name))
    if len(candidates) == 1:
        return candidates[0]
    raise FileNotFoundError(f'Missing or ambiguous artifact {name} under {build}')

sources = {
    'hack/plugins/' + plugin: artifact(plugin, 'hack/plugins'),
    'hack/' + shim: artifact(shim, 'hack'),
    'data/chronicle-ui/i18n/zh_CN_glossary.json': root / 'data/i18n/zh_CN_glossary.json',
    installer: root / 'scripts' / installer,
    'README.md': root / 'README.md',
}
for asset in (
    'ui_atlas.png', 'ui_atlas.json',
    'buildings_atlas.png', 'buildings_atlas.json',
    'portraits_atlas.png', 'portraits_atlas.json',
    'items_zones_atlas.png', 'items_zones_atlas.json',
    'title_hero.png',
):
    source = root / 'data/assets' / asset
    if source.is_file():
        sources['data/chronicle-ui/assets/' + asset] = source
# Read everything before creating output, so a missing artifact leaves no archive.
files = {name: path.read_bytes() for name, path in sources.items()}
files['dfhooks_chronicle_ui.ini'] = ('hack/' + shim + '\n').encode('utf-8')
files['SHA256SUMS'] = ''.join(hashlib.sha256(files[name]).hexdigest() + '  ' + name + '\n'
                              for name in sorted(files)).encode('utf-8')
output.mkdir(parents=True, exist_ok=True)
destination = output / ('chronicle-ui-' + platform + ('.zip' if windows else '.tar.gz'))
with tempfile.TemporaryDirectory(prefix='.chronicle-ui-package-', dir=output) as temporary:
    archive = Path(temporary) / destination.name
    if windows:
        with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
            for name, data in sorted(files.items()):
                info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                info.create_system = 3
                info.external_attr = (0o100644 << 16)
                info.compress_type = zipfile.ZIP_DEFLATED
                bundle.writestr(info, data, compresslevel=9)
    else:
        with archive.open('wb') as raw, gzip.GzipFile(filename='', mode='wb', fileobj=raw, mtime=0, compresslevel=9) as compressed:
            with tarfile.open(fileobj=compressed, mode='w', format=tarfile.USTAR_FORMAT) as bundle:
                for name, data in sorted(files.items()):
                    info = tarfile.TarInfo(name)
                    info.size = len(data)
                    info.mode = 0o755 if name.endswith(('.so', '.sh')) else 0o644
                    info.uid = info.gid = info.mtime = 0
                    info.uname = info.gname = ''
                    bundle.addfile(info, io.BytesIO(data))
    archive.replace(destination)
print(destination)
PY
