#!/usr/bin/env bash
# The web server starts once, also when WiFi is switched on after the start.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -I extract.py "$tmp/production.h"
"${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -I../../include test.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
"$tmp/test"
