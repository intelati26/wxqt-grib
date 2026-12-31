#!/bin/bash
# manual: builds and runs the test of the 9999 the GFS writes for snow depth over water
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_nodata_test"
"$here/build_with_app.sh" "$here/nodata_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
