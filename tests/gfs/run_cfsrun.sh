#!/bin/bash
# manual: builds and runs the test of which CFSv2 run is taken as the newest (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_cfsrun_test"
"$here/build_with_app.sh" "$here/cfsrun_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
