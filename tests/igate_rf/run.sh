#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I. -I../../include -I../../src/aprs -I../../lib/LibAPRS_LoRa test.cpp \
    ../../src/aprs/igate.cpp ../../src/aprs/igate_uplink.cpp ../../src/aprs/line.cpp -o "$tmp/test"
"$tmp/test"
