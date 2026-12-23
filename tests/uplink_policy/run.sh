#!/usr/bin/env bash
# The health decisions of the network task with injected ping answers and time.
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Iinclude -Isrc/network tests/uplink_policy/test.cpp -o "$tmp/test"
"$tmp/test"
