#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

sh adapter_fixture.sh adapter.cpp
sh adapter_fixture.sh adapter.cpp clock
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -I../../include \
    ../../src/sensors/rows.cpp test.cpp -o "$tmp/test"
"$tmp/test"
