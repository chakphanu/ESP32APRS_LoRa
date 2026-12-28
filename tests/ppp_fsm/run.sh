#!/bin/sh
# The state of the modem link and the times of its next attempt, without I/O.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
root=$(realpath ../..)
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$root/include" -I"$root/src/network" test.cpp -o "$tmp/test"
"$tmp/test"
