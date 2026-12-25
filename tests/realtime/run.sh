#!/bin/sh
# Use the same base64 implementation as PlatformIO. Optional argument: its src directory.
set -eu
cd "$(dirname "$0")"
base64=${1:-../../.pio/libdeps/t_beam_s3_1w/base64/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^static fw::web::RealtimeMailbox realtimeInbox;/,/^bool webServiceBegin/{/^bool webServiceBegin/!p}' \
    ../../src/web/webservice.cpp > "$tmp/handlers.inc"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -DRF2 -I"$tmp" -I. -I../ax25/host \
    -I../../include -I../../src/web -I../../lib/LibAPRS_LoRa -isystem "$base64" \
    test.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
"$tmp/test"
