#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# The second board has a clock chip.
for board in own_board naws4; do
    "${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror -DFW_BOARD=$board -I../../include -I../../lib/TimeLib -I../log_store/mock \
        -Wl,--wrap=time,--wrap=settimeofday test.cpp ../../src/gnss/clock.cpp -o "$tmp/test"
    for zone in UTC0 ICT-7 EST5 NPT-5:45; do
        TZ=$zone "$tmp/test"
    done
done
echo "Clock by GNSS passed"
