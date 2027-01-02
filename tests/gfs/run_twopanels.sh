#!/bin/bash
# manual: builds and runs the test of the map in two panels, panel text and menu titles (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_twopanels_test"
"$here/build_with_app.sh" "$here/twopanels_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
