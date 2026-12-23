#!/bin/bash
# manual: builds and runs the BUFKIT reader test
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_bufkit_test"
"$here/build_with_app.sh" "$here/bufkit_test.cpp" "$out"
"$out"
