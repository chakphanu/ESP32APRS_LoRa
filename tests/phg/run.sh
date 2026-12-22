#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
# The popup must keep using the checked decoder.
if grep -n 'phg\[' ../../src/display/popup*.cpp; then
    echo "The popup decodes a PHG character itself" >&2
    exit 1
fi
[ "$(cat ../../src/display/popup*.cpp | grep -c 'decodePhg(packet.phg)')" = 1 ]
for sign in -fsigned-char -funsigned-char; do
    "${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror "$sign" -g -O1 \
        -fsanitize=address,undefined -fno-sanitize-recover=all -I../../include \
        -c ../../src/aprs/phg.cpp -o "$tmp/phg.o"
    "${CXX:-c++}" -std=gnu++17 "$sign" -g -O1 \
        -fsanitize=address,undefined -fno-sanitize-recover=all -I../weather -I../../include \
        test.cpp "$tmp/phg.o" ../../src/aprs/parse_*.cpp ../../src/aprs/telemetry_owner.cpp -o "$tmp/test"
    "$tmp/test"
done
