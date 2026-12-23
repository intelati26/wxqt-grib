#!/bin/bash
# manual: builds and runs the network retry test
set -e
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/wxqt_netretry_test"
"$here/build_with_app.sh" "$here/netretry_test.cpp" "$out"
"$out"
