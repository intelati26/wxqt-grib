#!/bin/bash
# manual: builds and runs the chart nettransfer test
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_nettransfer_test"
"$here/build_with_app.sh" "$here/nettransfer_test.cpp" "$out"
"$out"
