#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for char_mode in unsigned signed; do
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -f"$char_mode"-char \
        -I../../include test.cpp ../../src/aprs/packet_type.cpp -o "$tmp/test"
    "$tmp/test"
done
