#!/bin/bash
# manual: builds and runs the test of the slicing of a model along a line (needs no network)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_modelsection_test"
"$here/build_with_app.sh" "$here/modelsection_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
