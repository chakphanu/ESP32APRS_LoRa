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
#define log_e(...) ((void)0)
#define _BV(x) (1U << (x))
extern unsigned masked;
#define cli() (++masked)
#define sei() (--masked)
HEADER
printf '#pragma once\n#define pgm_read_word(p) (*(p))\n' > "$tmp/pgmspace.h"
printf '#pragma once\n#include "radio/rx_info.h"\nconst rfRxInfoType &APRS_frameRxInfo();\n' > "$tmp/LibAPRSesp.h"
mkdir -p "$tmp/freertos"
cat > "$tmp/freertos/queue.h" <<'HEADER'
#pragma once
#include <deque>
#include "aprs/rx.h"
using UBaseType_t = unsigned;
using StaticQueue_t = int;
using QueueHandle_t = std::deque<rxPkgType> *;
constexpr int pdPASS = 1;
QueueHandle_t xQueueCreateStatic(UBaseType_t depth, size_t size, uint8_t *storage, StaticQueue_t *control);
int xQueueSend(QueueHandle_t queue, const rxPkgType *pkg, int wait);
int xQueueReceive(QueueHandle_t queue, rxPkgType *pkg, int wait);
HEADER
for fcs in 0 1; do
    "${CXX:-c++}" -std=gnu++17 -Os -x c++ -funsigned-char -DKISS_RX_WITH_FCS="$fcs" -I"$tmp" -I../../include -I../../src -I"$lib" \
        test.cpp ../../src/aprs/rx.cpp ../memory_ledger/stub.cpp "$lib/KISS.cpp" "$lib/AX25.cpp" "$lib/CRC-CCIT.c" -o "$tmp/check"
    "$tmp/check"
done
