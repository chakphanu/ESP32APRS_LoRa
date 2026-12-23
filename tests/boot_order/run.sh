#!/usr/bin/env bash
# The core that serves the GPIO interrupts does not depend on a race.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -I extract.py "$tmp/production.h"
"${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -I"$tmp" test.cpp -o "$tmp/test"
"$tmp/test"
