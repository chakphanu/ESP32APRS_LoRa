#!/bin/sh
# The digipeater and the room of a path.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=gnu++17 -g -O1 -Wall -Wextra -Werror -Wno-format-truncation -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Imock -I../ax25/host -I../../include -I../../lib/LibAPRS_LoRa \
    test.cpp ../../src/aprs/digirepeater.cpp -o "$tmp/test"
"$tmp/test"
