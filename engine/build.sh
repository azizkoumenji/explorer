#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
engine_dir=${EXPLORER_ENGINE_DIR:-"$project/.engine"}
jobs=${EXPLORER_ENGINE_JOBS:-2}
ninja_bin=$(command -v ninja)
version=$(<"$project/engine/chromium.version")
if [[ $(git -C "$engine_dir/src" describe --exact-match --tags HEAD) != "$version" ]]; then
    printf '%s\n' "Run engine/bootstrap.sh to prepare Chromium $version." >&2
    exit 1
fi
export PATH="$engine_dir/depot_tools:$PATH"
export DEPOT_TOOLS_UPDATE=0
export DEPOT_TOOLS_METRICS=0
cd -- "$engine_dir/src"
python3 "$project/engine/install-probes.py" "$engine_dir/src"
buildtools/linux64/gn gen out/Explorer --fail-on-unused-args --args='is_debug=false is_component_build=false is_official_build=false symbol_level=0 blink_symbol_level=0 v8_symbol_level=0 use_siso=false use_remoteexec=false ozone_auto_platforms=false ozone_platform_wayland=true ozone_platform_x11=false use_sysroot=true use_gtk=false use_glib=true proprietary_codecs=false'
if [[ ${1:-} == --generate-only ]]; then
    exit
fi
if (( $# == 0 )); then
    set -- content_shell
fi
"$ninja_bin" -C out/Explorer -j "$jobs" "$@"
