#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=${SOURCE_ROOT:-../..}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for standard in c++17 c++20; do
    "${CXX:-c++}" -std="$standard" -Os -Wall -Wextra -Werror \
        -Imock -I"$source/include" \
        "$source/src/position/ui.cpp" test.cpp -o "$tmp/test"
    timeout 30 "$tmp/test"
done
