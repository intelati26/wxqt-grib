#!/bin/bash
# manual: builds and runs the test of the More menu (ui/MoreMenu)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_moremenu_kept_test"
"$here/../gfs/build_with_app.sh" "$here/moremenu_kept_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
