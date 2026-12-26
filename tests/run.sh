#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Runs a script headless in OUTDIR and puts its screenshots on one sheet.
# Usage: tests/run.sh OUTDIR SCRIPT DISKS... [options]
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$1; script=$(realpath "$2"); shift 2
args=(); for a in "$@"; do [ -e "$a" ] && a=$(realpath "$a"); args+=("$a"); done
mkdir -p "$out" && cd "$out" && rm -f ./*.ppm sheet.png
timeout 600 "$here/../build/f29-retaliator" --headless --no-save --verbose --script "$script" "${args[@]}" > out.txt 2> log.txt
echo "exit $?"
shots=$(ls -v ./*.ppm 2>/dev/null) && montage -label '%t' $shots -tile 5x -geometry 384x240+3+3 sheet.png
