#!/usr/bin/env bash
# The sleep on an empty battery keeps what it loses for the next report.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -I extract.py "$tmp/production.h"
"${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" test.cpp -o "$tmp/test"
"$tmp/test"
