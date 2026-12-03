#!/usr/bin/env bash
set -euo pipefail
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$script_dir/.." && pwd)
game_dir="$HOME/.local/share/Steam/steamapps/common/Dwarf Fortress"
dfhack_dir="$HOME/.local/share/Steam/steamapps/common/DFHack"
build_dir="$root/build"
# Release archives keep this script next to SHA256SUMS and the deployment tree.
if [[ -f "$script_dir/SHA256SUMS" ]]; then build_dir="$script_dir"; fi
action=--status
usage() {
    cat <<'HELP'
Usage: install_mod.sh [--status|--install|--uninstall] [--game-dir PATH] [--dfhack-dir PATH] [--build-dir PATH]

--status       Report installed plugin, event shim and loader config (default).
--install      Install built artifacts into the specified game and DFHack roots.
--uninstall    Remove plugin, shim, loader config, bundled glossary and assets; retain user config.
--game-dir     Directory containing the game executable / dfhooks loader.
--dfhack-dir   DFHack root containing hack/plugins (the game root for integrated installs).
--build-dir    CMake artifact directory (default: workspace/build).
--help         Show this help.
HELP
}
while (($#)); do
    case "$1" in
        --status|--install|--uninstall) action=$1; shift ;;
        --game-dir|--dfhack-dir|--build-dir)
            (($#>=2)) || { printf 'Missing argument: %s\n' "$1" >&2; exit 2; }
            case "$1" in --game-dir) game_dir=$2;; --dfhack-dir) dfhack_dir=$2;; --build-dir) build_dir=$2;; esac
            shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
done
plugin="$dfhack_dir/hack/plugins/chronicle-ui.plug.so"
shim="$dfhack_dir/hack/libdfhooks_chronicle_ui.so"
loader="$game_dir/dfhooks_chronicle_ui.ini"
glossary="$game_dir/data/chronicle-ui/i18n/zh_CN_glossary.json"
assets_dir="$game_dir/data/chronicle-ui/assets"
assets=(
    ui_atlas.png ui_atlas.json
    buildings_atlas.png buildings_atlas.json
    portraits_atlas.png portraits_atlas.json
    items_zones_atlas.png items_zones_atlas.json
    title_hero.png
)
remove_legacy_files() {
    local asset directory
    rm -f -- "$dfhack_dir/hack/plugins/modern-ui.plug.so" \
        "$dfhack_dir/hack/libdfhooks_modern_ui.so" "$game_dir/libdfhooks_modern_ui.so" \
        "$game_dir/dfhooks_modern_ui.ini" "$game_dir/data/modern-ui/i18n/zh_CN_glossary.json"
    for asset in "${assets[@]}"; do rm -f -- "$game_dir/data/modern-ui/assets/$asset"; done
    for directory in "$game_dir/data/modern-ui/assets" "$game_dir/data/modern-ui/i18n" "$game_dir/data/modern-ui"; do
        if [[ -d "$directory" ]]; then rmdir -- "$directory" 2>/dev/null || true; fi
    done
}
case "$action" in
    --status)
        for file in "$plugin" "$shim" "$loader" "$glossary"; do
            if [[ -f "$file" ]]; then printf 'installed %s\n' "$file"; else printf 'missing   %s\n' "$file"; fi
        done ;;
    --install)
        [[ -d "$game_dir" && -d "$dfhack_dir/hack/plugins" ]] || { printf 'Game root or DFHack plugin directory does not exist.\n' >&2; exit 1; }
        source_plugin="$build_dir/chronicle-ui.plug.so"
        source_shim="$build_dir/libdfhooks_chronicle_ui.so"
        [[ -f "$source_plugin" ]] || source_plugin="$build_dir/hack/plugins/chronicle-ui.plug.so"
        [[ -f "$source_shim" ]] || source_shim="$build_dir/hack/libdfhooks_chronicle_ui.so"
        source_glossary="$root/data/i18n/zh_CN_glossary.json"
        [[ -f "$source_glossary" ]] || source_glossary="$script_dir/data/chronicle-ui/i18n/zh_CN_glossary.json"
        for artifact in "$source_plugin" "$source_shim" "$build_dir/dfhooks_chronicle_ui.ini" "$source_glossary"; do
            [[ -f "$artifact" ]] || { printf 'Missing install artifact: %s\n' "$artifact" >&2; exit 1; }
        done
        remove_legacy_files
        install -m 755 -- "$source_plugin" "$plugin"
        install -m 755 -- "$source_shim" "$shim"
        # Resolve the shim relative to the game root, also supporting a separate
        # DFHack Steam app. Only the ini is scanned in the game root.
        python3 - "$game_dir" "$shim" "$loader" <<'PYTHON'
import os
from pathlib import Path
import sys
game, shim, loader = sys.argv[1:]
Path(loader).write_text(os.path.relpath(shim, game) + '\n')
PYTHON
        rm -f -- "$game_dir/libdfhooks_chronicle_ui.so"
        install -D -m 644 -- "$source_glossary" "$glossary"
        for asset in "${assets[@]}"; do
            source_asset="$root/data/assets/$asset"
            [[ -f "$source_asset" ]] || source_asset="$script_dir/data/chronicle-ui/assets/$asset"
            if [[ -f "$source_asset" ]]; then install -D -m 644 -- "$source_asset" "$assets_dir/$asset"; fi
        done
        printf 'Installed. Restart the game to load the event shim.\n' ;;
    --uninstall)
        remove_legacy_files
        rm -f -- "$plugin" "$shim" "$loader" "$glossary" "$game_dir/libdfhooks_chronicle_ui.so"
        for asset in "${assets[@]}"; do rm -f -- "$assets_dir/$asset"; done
        for directory in "$assets_dir" "$game_dir/data/chronicle-ui/i18n" "$game_dir/data/chronicle-ui"; do
            if [[ -d "$directory" ]]; then rmdir -- "$directory" 2>/dev/null || true; fi
        done
        printf 'Removed plugin and shim. User configuration retained. Restart the game.\n' ;;
esac
