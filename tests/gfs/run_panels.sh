#!/bin/bash
# manual: builds and runs the test of the map in four panels (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_panels_test"
"$here/build_with_app.sh" "$here/panels_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
