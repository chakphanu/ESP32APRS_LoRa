#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for rtc in "" -DPCF85063; do
    # shellcheck disable=SC2086
    "${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror $rtc -I../../include -I../../lib/TimeLib -I../log_store/mock \
        -Wl,--wrap=time,--wrap=settimeofday test.cpp ../../src/gnss/clock.cpp -o "$tmp/test"
    for zone in UTC0 ICT-7 EST5 NPT-5:45; do
        TZ=$zone "$tmp/test"
    done
done
echo "Clock by GNSS passed"
