#!/bin/bash
# manual: builds and runs the test of the time and area handed between the model pages (models/PageLink)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_pagelink_test"
"$here/../gfs/build_with_app.sh" "$here/pagelink_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
