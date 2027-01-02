#!/bin/bash
# manual: builds and runs the test of the run and hour of each frame (load modes) (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_loadmodes_test"
"$here/build_with_app.sh" "$here/loadmodes_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
