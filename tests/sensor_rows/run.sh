#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Test the production adapters with a deterministic clock and register buffer.
sed -n '/^static bool sensorUpdateSum(/,/^}/p; /^static bool sensorUpdate(/,/^}/p; /^static bool getM702Modbus(/,/^}/p' ../../src/sensors/sensor.cpp > "$tmp/adapter.inc"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -I../../include -I"$tmp" \
    -include ../../src/sensors/rows.h ../../src/sensors/rows.cpp adapter.cpp -o "$tmp/adapter"
"$tmp/adapter"
"$tmp/adapter" clock
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -I../../include \
    ../../src/sensors/rows.cpp test.cpp -o "$tmp/test"
"$tmp/test"
