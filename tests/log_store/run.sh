#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
# The store keeps its memory until the reboot, so leaks are expected here.
for sanitizer in address,undefined thread; do
    "${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread -DLOG_FILE \
        -fsanitize="$sanitizer" -fno-sanitize-recover=all \
        -Imock -I../realtime -I../../include \
        test.cpp ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
    ASAN_OPTIONS=detect_leaks=0 timeout 120 "$tmp/test"
done
