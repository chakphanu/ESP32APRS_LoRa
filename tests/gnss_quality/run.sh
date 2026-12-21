#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=${1:-../../.pio/libdeps/t_beam_s3_1w/TinyGPSPlus/src}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/gnss-quality.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    "$cxx" --version | head -1
    "$cxx" -std=c++17 -Os -DARDUINO -Imock -I"$lib" -c "$lib/TinyGPS++.cpp" -o "$tmp/tinygps.o"
    "$cxx" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
        -Imock -I"$lib" -I../../include -I../../src/gnss \
        test.cpp ../../src/gnss/quality.cpp "$tmp/tinygps.o" -o "$tmp/test"
    timeout 20s "$tmp/test" no_mutex
    timeout 20s "$tmp/test"

    # Exercise both input paths in taskGPS with the production parser.
    CXX="$cxx" sh ../settings_writers/run.sh gnss_quality "$(realpath "$lib")"
done
