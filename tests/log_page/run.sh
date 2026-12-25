#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread -DLOG_FILE \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Imock -I../log_store/mock -I../realtime -I../../include -I../../src/web \
    test.cpp ../../src/web/log_page.cpp ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp ../memory_ledger/stub.cpp \
    -o "$tmp/test"
ASAN_OPTIONS=detect_leaks=0 "$tmp/test"
