#!/bin/bash
# builds and runs the ODIN outage feed reader and utility county table tests; exits non-zero on the first failure
set -e
here="$(cd "$(dirname "$0")" && pwd)"
root="$here/../.."
out="${TMPDIR:-/tmp}/wxqt_outages_test"
${CXX:-g++} -std=c++20 -fPIC -O2 -Wall -Wextra -I"$root/src" $(pkg-config --cflags Qt6Core) "$here/outages_test.cpp" "$root"/src/outages/OdinOutages.cpp "$root"/src/outages/UtilityCounties.cpp $(pkg-config --libs Qt6Core) -o "$out"
"$out" "$here/fixtures" "$root/resourceCreation/res/utility_counties.txt"
