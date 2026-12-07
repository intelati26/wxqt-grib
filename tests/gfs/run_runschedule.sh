#!/bin/bash
# manual: builds and runs the chart runschedule test
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_runschedule_test"
"$here/build_with_app.sh" "$here/runschedule_test.cpp" "$out"
"$out"
