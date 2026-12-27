#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -DFW_BOARD=aprs_lora_ht -I. -I../../include -I../../src test.cpp ../../src/app/encoder.cpp -o "$tmp/check"
"$tmp/check"
