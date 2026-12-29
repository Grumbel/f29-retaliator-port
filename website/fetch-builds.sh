#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# fetch-builds.sh DIR
#
# Fill DIR with the newest build of every target, in the layout
# assemble.sh reads: versions/<target>.json, which names the target's
# download in "file", that file in DIR, and wasm/ (the unpacked browser
# edition).
#
# Builds come from the rolling `continuous` release of f29rx/f29rx
# (publish-build.sh), where each target is replaced only when its own
# build succeeds. A target the release lacks (or that fails to download)
# is copied from the live site instead, so one missing build never takes
# the other downloads offline. A target neither place has fails this
# script: deploying would drop a download the previous site still served.
#
# from_release and from_site are used as the condition of an if, which
# disables set -e for the whole call. Every step checks its own status.
set -euo pipefail

dir=$1
release=${F29_RELEASE:-https://github.com/f29rx/f29rx/releases/download/continuous}
site=${F29_SITE:-https://f29rx.github.io}
mkdir -p "$dir/versions"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

get() { curl -fsSL --retry 3 --retry-delay 2 -o "$2" "$1"; }
file_of() { jq -er .file "$1"; }

# Both collect a target in $2; install_build moves it into DIR once complete.
from_release() {
  local target=$1 tmp=$2 file f
  mkdir -p "$tmp" || return 1
  get "$release/$target.json" "$tmp/$target.json" || return 1
  file=$(file_of "$tmp/$target.json") || return 1
  get "$release/$file" "$tmp/$file" || return 1
  if [ "$target" = wasm ]; then
    mkdir "$tmp/wasm" || return 1
    tar -C "$tmp/wasm" -xzf "$tmp/$file" || return 1
    for f in index.html f29rx.js f29rx.wasm; do
      [ -s "$tmp/wasm/$f" ] || return 1
    done
  fi
}

# The live site serves downloads/<file> (r36s: downloads/r36s/<file>) and wasm/.
from_site() {
  local target=$1 tmp=$2 file f
  mkdir -p "$tmp" || return 1
  get "$site/downloads/versions/$target.json" "$tmp/$target.json" || return 1
  file=$(file_of "$tmp/$target.json") || return 1
  case $target in
    wasm)
      mkdir "$tmp/wasm" || return 1
      for f in index.html f29rx.html f29rx.js f29rx.wasm; do
        get "$site/wasm/$f" "$tmp/wasm/$f" || return 1
      done ;;
    r36s) get "$site/downloads/r36s/$file" "$tmp/$file" || return 1 ;;
    *) get "$site/downloads/$file" "$tmp/$file" || return 1 ;;
  esac
}

install_build() {
  local target=$1 tmp=$2
  if [ "$target" = wasm ]; then
    rm -rf "$dir/wasm"
    mv "$tmp/wasm" "$dir/wasm"
  else
    mv "$tmp/$(file_of "$tmp/$target.json")" "$dir/"
  fi
  mv "$tmp/$target.json" "$dir/versions/$target.json"
}

failed=0
for t in win64 r36s wasm; do
  if from_release "$t" "$work/$t-release"; then
    install_build "$t" "$work/$t-release"
    echo "$t: release, $(jq -r .version "$dir/versions/$t.json")"
  elif from_site "$t" "$work/$t-site"; then
    install_build "$t" "$work/$t-site"
    echo "::warning::$t: not on the release, kept the live site's copy ($(jq -r .version "$dir/versions/$t.json"))"
  else
    echo "::error::$t: neither the release nor the live site has it"
    failed=1
  fi
done
exit $failed
