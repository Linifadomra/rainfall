#!/bin/sh
# Builds the .dol, runs it once in Dolphin, and rewrites the reference frames and display lists in expected/.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
make -C "$here" >/dev/null
"$here/run.sh" | python3 "$here/../tools/bake_expected.py" "$here/../expected"
