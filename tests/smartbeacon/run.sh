#!/bin/sh
set -eu
cd "$(dirname "$0")"
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
"${CXX:-c++}" -std=gnu++17 -Os -I../../include heading.cpp -o "$exe"
"$exe"
tmp=$(mktemp -d)
trap 'rm -f "$exe"; rm -rf "$tmp"' EXIT
# The senders take their intervals from src/aprs/intervals.h, which has the lower limits.
if grep -nE 'config\.((igate|digi|wx|trk)_interval|trk_(slow|max|min)interval|tlm0_(data|info)_interval)' \
    ../../src/aprs/*.cpp ../../src/app/input.cpp | grep -v ':[[:space:]]*//'; then
    echo "These lines read an interval without its lower limit"
    exit 1
fi
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
"${CXX:-c++}" -std=gnu++17 -Os -I../config_save/adapter -I"$tmp" -I../../include -I../../src \
    ../../src/aprs/beacon.cpp decision.cpp -o "$exe"
"$exe"
