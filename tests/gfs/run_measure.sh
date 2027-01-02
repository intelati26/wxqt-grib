#!/bin/bash
# manual: builds and runs the test of the measuring line on the map (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_measure_test"
"$here/build_with_app.sh" "$here/measure_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
