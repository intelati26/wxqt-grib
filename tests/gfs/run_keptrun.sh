#!/bin/bash
# manual: builds and runs the test that a kept field still names the runs it came from (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_keptrun_test"
"$here/build_with_app.sh" "$here/keptrun_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
