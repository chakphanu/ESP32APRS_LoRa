#!/bin/sh
# Compile the production state machine and receive handlers against a host HAL.
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
sed -nE '/^#define (RF_SX[0-9x]+|RF_MODE_[A-Za-z0-9]+|RF_RX_BOOST_GAIN_DB) /p' \
    ../../include/config.h > "$tmp/types.h"
sed -n '/^typedef struct rfRxInfoStruct$/,/^} rfRxInfoType;/p' ../../include/main.h >> "$tmp/types.h"
sed -n '/^#define MAX_RFBUFF /p' "$lib/LibAPRS.cpp" >> "$tmp/types.h"
sed -nE '/^(static rfRxInfoType (readSignal|radioRecvStatus1?)|static void (disableInterrupt1?|serviceRxFifo1?)|void startRx1?|(ICACHE_RAM_ATTR|IRAM_ATTR) void (setFlag1?|fifoGet1?))\(/,/^}/p' \
    "$lib/LibAPRS.cpp" > "$tmp/handlers.inc"
"${CXX:-c++}" -std=gnu++17 -Os -Wall -Wextra -Werror -I"$tmp" -I"$lib" \
    test.cpp -o "$tmp/check"
"$tmp/check"
