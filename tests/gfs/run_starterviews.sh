#!/bin/bash
# manual: builds and runs the starter views test
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_starterviews_test"
"$here/build_with_app.sh" "$here/starterviews_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
