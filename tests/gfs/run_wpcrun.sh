#!/bin/bash
# manual: builds and runs the test of the WPC run used while one is being posted
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_wpcrun_test"
"$here/build_with_app.sh" "$here/wpcrun_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
