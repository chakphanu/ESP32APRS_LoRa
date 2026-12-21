#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for standard in c++17 c++20; do
    "${CXX:-c++}" -std="$standard" -Wall -Wextra -Werror -Os -I../../include -I../../src/weather \
        ../../src/weather/fields.cpp ../../src/weather/rain.cpp \
        ../../src/weather/aprs.cpp ../../src/weather/json.cpp legacy.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
done
