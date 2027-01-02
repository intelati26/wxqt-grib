#!/bin/bash
# manual: builds and runs the test of the cross section line on the map (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_sectionline_test"
"$here/build_with_app.sh" "$here/sectionline_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
