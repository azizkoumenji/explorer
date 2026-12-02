#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
engine_dir=${EXPLORER_ENGINE_DIR:-"$project/.engine"}
version=$(<"$project/engine/chromium.version")
source_url=https://chromium.googlesource.com/chromium/src.git

mkdir -p -- "$engine_dir"
cd -- "$engine_dir"
if [[ ! -d depot_tools/.git ]]; then
    git clone --depth=1 https://chromium.googlesource.com/chromium/tools/depot_tools.git
fi
export PATH="$PWD/depot_tools:$PATH"
export DEPOT_TOOLS_UPDATE=0
export DEPOT_TOOLS_METRICS=0
if [[ ! -f .gclient ]]; then
    gclient config --unmanaged --name=src "$source_url"
fi
if [[ ! -d src/.git ]]; then
    git -c advice.detachedHead=false clone --depth=1 --branch "$version" "$source_url" src
fi
if [[ $(git -C src describe --exact-match --tags HEAD || true) != "$version" ]]; then
    if ! git -C src diff --quiet || ! git -C src diff --cached --quiet; then
        printf '%s\n' "The Chromium checkout has local changes. Use a separate EXPLORER_ENGINE_DIR." >&2
        exit 1
    fi
    git -C src fetch --depth=1 origin "refs/tags/$version:refs/tags/$version"
    git -C src checkout --detach "refs/tags/$version"
fi
if [[ ${1:-} == --checkout-only ]]; then
    exit
fi
# Chromium's DEPS file pins its dependencies and Clang toolchain.
gclient sync --no-history --revision "src@$version"
