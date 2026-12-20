#!/bin/sh
# Use the same base64 implementation as PlatformIO. Optional argument: its src directory.
set -eu
cd "$(dirname "$0")"
base64=${1:-../../.pio/libdeps/t_beam_s3_1w/base64/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^typedef struct rfRxInfoStruct$/,/^} rfRxInfoType;/p' ../../include/main.h > "$tmp/main.h"
sed -n '/^static fw::web::RealtimeMailbox realtimeInbox;/,/^void handle_ws_gnss(/{ /^void handle_ws_gnss(/!p; }' \
    ../../src/web/webservice.cpp > "$tmp/handlers.inc"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -I"$tmp" -I. -I../ax25/host \
    -I../../include -I../../src/web -I../../lib/LibAPRS_LoRa -isystem "$base64" \
    test.cpp -o "$tmp/test"
"$tmp/test"
