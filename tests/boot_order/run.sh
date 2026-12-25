#!/usr/bin/env bash
# setup() keeps its prerequisites in order, and the core that serves the GPIO
# interrupts does not depend on a race.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for document in architecture architecture_TH; do
    python3 -I needs.py "../../docs/firmware/$document.md" ../../src/main.cpp
done
python3 -I extract.py "$tmp/production.h"
for encoder in 0 1; do
    "${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -DFW_HAS_ENCODER="$encoder" \
        -Imock -I../../include -I"$tmp" test.cpp ../../src/board/gpio_isr.cpp -o "$tmp/test"
    "$tmp/test"
done
