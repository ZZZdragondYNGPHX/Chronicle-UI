#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
available=$(df --output=avail -B1 . | tail -n 1)
if (( available < 4 * 1024 * 1024 * 1024 )); then
    echo 'PoC requires at least 4 GiB free disk space' >&2
    exit 1
fi
mkdir -p poc/build
build_dir=$(mktemp -d "$PWD/poc/build/build-$$-XXXXXX")
build_unit="df-ui-probe-build-$$"
build_pid=''
cleanup() {
    if [[ -n "$build_pid" ]]; then
        systemctl --user stop "$build_unit" >/dev/null 2>&1 || true
        wait "$build_pid" 2>/dev/null || true
    fi
    rm -rf -- "$build_dir"
    rmdir poc/build 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export DF_UI_PROBE_LIBRARY="$build_dir/libui_probe.so"
systemd-run --user --quiet --wait --collect --pipe --unit="$build_unit" --working-directory="$PWD" \
    -p MemoryMax=768M -p MemorySwapMax=256M \
    /usr/bin/g++ -std=c++17 -Wall -Wextra -Werror -O2 -shared -fPIC \
    $(pkg-config --cflags sdl2) poc/sdl_render_probe.cpp \
    -o "$DF_UI_PROBE_LIBRARY" -ldl $(pkg-config --libs sdl2) &
build_pid=$!
wait "$build_pid"
build_pid=''
/usr/bin/python3 poc/run_poc.py
