#!/usr/bin/env bash
# A planned restart and the radios. Usage: run.sh [tree].
set -eu
cd "$(dirname "$0")"
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=gnu++17 -O1 -Wall -Wextra -Werror -Imock -I"$tree/include" \
    test.cpp "$tree/src/app/restart.cpp" -o "$tmp/test"
timeout 10 "$tmp/test"
