#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=gnu++17 -O1 -Wall -Wextra -Werror -funsigned-char -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I../../include -I../../src/aprs test.cpp \
    ../../src/aprs/position_text.cpp ../../src/aprs/line.cpp -o "$tmp/test"
"$tmp/test"
