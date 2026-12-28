#!/usr/bin/env bash
# A rebuild of the radio puts the configured access point on the air, never the one of the driver.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -I extract.py "$tmp/production.h"
"${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -I. -I../../include test.cpp ../../src/network/wifi_scan.cpp -o "$tmp/test"
"$tmp/test"
