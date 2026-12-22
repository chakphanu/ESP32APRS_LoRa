#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -DLOG_FILE \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I../../src/storage test.cpp ../../src/storage/log_ring.cpp -o "$tmp/test"
"$tmp/test"
