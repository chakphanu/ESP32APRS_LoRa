#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for rtc in internal external; do
    flags=""
    if [ "$rtc" = external ]; then
        flags="-DFW_HAS_PCF85063=1"
    fi
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -DLOG_FILE $flags \
        -Imock -I../log_store/mock -I../realtime -I../../include -I../../src/weather -I../../lib/TimeLib \
        test.cpp ../../src/gnss/clock.cpp ../../src/storage/log.cpp ../../src/storage/log_format.cpp \
        ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp ../../src/storage/flash_gate.cpp \
        ../../src/weather/fields.cpp ../../src/weather/rain.cpp ../memory_ledger/stub.cpp -Wl,--wrap=time,--wrap=settimeofday,--wrap=truncate \
        -o "$tmp/test"
    "$tmp/test"
    "$tmp/test" restart
done
