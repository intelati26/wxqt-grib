#!/bin/bash
# manual: builds and runs the test of the MRMS cross section (needs no network; GDAL and gzip)
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_section_test"
"$here/build_with_app.sh" "$here/section_test.cpp" "$out"
QT_QPA_PLATFORM=offscreen "$out"
