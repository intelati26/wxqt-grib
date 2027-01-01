#!/bin/bash
# manual: builds and runs the test of SPC Post taking an area from another model page (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_spcpost_link_test"
"$here/../gfs/build_with_app.sh" "$here/spcpost_link_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
