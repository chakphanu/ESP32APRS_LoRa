#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread -I../../src/commands test.cpp -o "$tmp/test"
"$tmp/test"
