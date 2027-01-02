#!/bin/bash
# manual: builds and runs the test of the named points and baselines of the map (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_marks_test"
"$here/build_with_app.sh" "$here/marks_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
