#!/bin/bash
# manual: builds and runs the test of the data menus of the map (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_d2dmenus_test"
"$here/build_with_app.sh" "$here/d2dmenus_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
