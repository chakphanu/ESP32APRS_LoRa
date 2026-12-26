#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# The load counters must compile without Arduino, RadioLib or FreeRTOS.
"${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I../../lib/LibAPRS_LoRa test.cpp -o "$tmp/check"
"$tmp/check"
