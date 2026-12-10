#!/bin/bash
# manual: builds and runs the highs and lows test (GfsGrid::extremes against the plain search)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_extremes_test"
"$here/build_with_app.sh" "$here/extremes_test.cpp" "$out"
"$out"
