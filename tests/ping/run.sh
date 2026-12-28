#!/bin/sh
# The vendored ping library, with mocks of lwIP. Usage: run.sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=gnu++17 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Imock -I../../lib/ESP32Ping/src test.cpp ../../lib/ESP32Ping/src/ping.cpp -o "$tmp/test"
timeout 10 "$tmp/test"
