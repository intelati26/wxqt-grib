#!/bin/bash
# manual: builds and runs the test of Simple and Advanced (ui/AppMode)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_appmode_test"
"$here/../gfs/build_with_app.sh" "$here/appmode_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
