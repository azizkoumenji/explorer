#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
engine_dir=${EXPLORER_ENGINE_DIR:-"$project/.engine"}
mode=${1:-}
case "$mode" in
    capture|native) ;;
    *) printf '%s\n' "Usage: bash engine/run.sh capture|native" >&2; exit 2 ;;
esac
if [[ -z ${WAYLAND_DISPLAY:-} ]]; then
    printf '%s\n' "Use a Wayland session to run the Explorer probes." >&2
    exit 2
fi
module=${EXPLORER_PROBE_MODULE:-"$project/build/libexplorer-wayland-probe.so"}
shell="$engine_dir/src/out/Explorer/content_shell"
if [[ ! -x $shell || ! -f $module ]]; then
    printf '%s\n' "Build the GTK probe module and pinned Chromium content_shell first." >&2
    exit 2
fi
profile=$(mktemp -d "${TMPDIR:-/tmp}/explorer-engine.XXXXXXXX")
trap 'rm -rf -- "$profile"' EXIT
export GDK_BACKEND=wayland
"$shell" --ozone-platform=wayland --site-per-process --disable-background-networking \
    --proxy-server=http://127.0.0.1:9 '--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE localhost' \
    --content-shell-hide-toolbar --enable-logging=stderr --user-data-dir="$profile" \
    --explorer-probe="$mode" --explorer-probe-library="$(realpath -- "$module")" \
    "file://$(realpath -- "$project/engine/fixture.html")"
