#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/Arduino.h" <<'HEADER'
#pragma once
#include <stdint.h>
#include <stddef.h>
#define log_d(...) ((void)0)
#define _BV(x) (1U << (x))
extern unsigned masked;
#define cli() (++masked)
#define sei() (--masked)
HEADER
printf '#pragma once\n#define pgm_read_word(p) (*(p))\n' > "$tmp/pgmspace.h"
sed -n '/^typedef struct rxPkgStruct$/,/^} rxPkgType;/p' ../../include/main.h > "$tmp/packet.inc"
sed -n '/^static void queueRxMessage(/,$p' ../../src/aprs/rx.inc > "$tmp/callback.inc"
for fcs in 0 1; do
    "${CXX:-c++}" -std=gnu++17 -Os -x c++ -funsigned-char -DKISS_RX_WITH_FCS="$fcs" -I"$tmp" -I../../include -I"$lib" \
        test.cpp "$lib/KISS.cpp" "$lib/AX25.cpp" "$lib/CRC-CCIT.c" -o "$tmp/check"
    "$tmp/check"
done
