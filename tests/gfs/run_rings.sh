#!/bin/bash
# manual: builds and runs the test of the range rings and the scale bar (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_rings_test"
"$here/build_with_app.sh" "$here/rings_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
