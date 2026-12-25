#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Imock -I../../include -I../../src -I../../lib/LibAPRS_LoRa test.cpp \
    ../../src/aprs/downlink.cpp ../../src/aprs/downlink_rules.cpp ../../src/aprs/packet_type.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
"$tmp/test"
