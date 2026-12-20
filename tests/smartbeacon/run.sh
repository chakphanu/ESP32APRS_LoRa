#!/bin/sh
set -eu
cd "$(dirname "$0")"
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
"${CXX:-c++}" -std=gnu++17 -Os -I../../include heading.cpp -o "$exe"
"$exe"
tmp=$(mktemp -d)
trap 'rm -f "$exe"; rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
"${CXX:-c++}" -std=gnu++17 -Os -I../config_save/adapter -I"$tmp" -I../../include \
    ../../src/aprs/beacon.cpp decision.cpp -o "$exe"
"$exe"
