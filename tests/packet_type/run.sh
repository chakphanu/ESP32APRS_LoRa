#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -funsigned-char \
    -I../../include test.cpp ../../src/aprs/packet_type.cpp -o "$tmp/test"
"$tmp/test"
