#!/bin/sh
set -eu
cd "$(dirname "$0")"
root=$(realpath ../..)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pedantic \
    -I"$root/include" -I"$root/src/weather" \
    test.cpp "$root/src/weather/aprs.cpp" "$root/src/weather/json.cpp" \
    -o "$tmp/test"
for group in all masks cold edges bounds; do
    "$tmp/test" "$group"
done
