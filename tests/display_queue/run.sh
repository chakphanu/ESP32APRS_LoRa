#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/Arduino.h" <<'HEADER'
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <mutex>
#include <atomic>
#include <cassert>
struct portMUX_TYPE { std::mutex mutex; };
#define portMUX_INITIALIZER_UNLOCKED {}
extern std::atomic<unsigned> txGuardEntries;
extern thread_local bool txGuardHeld;
inline void portENTER_CRITICAL(portMUX_TYPE *mux) {
    assert(!txGuardHeld);
    mux->mutex.lock();
    txGuardHeld = true;
    ++txGuardEntries;
}
inline void portEXIT_CRITICAL(portMUX_TYPE *mux) {
    assert(txGuardHeld);
    txGuardHeld = false;
    mux->mutex.unlock();
}
#define log_v(...) ((void)0)
#define log_e(...) ((void)0)
HEADER
cat > "$tmp/config.h" <<'HEADER'
#pragma once
struct Configuration
{
    bool tx_display, rx_display;
    unsigned short dispFilter;
    char msg_mycall[10];
};
extern Configuration config;
HEADER
"${CXX:-c++}" -std=c++17 -pthread -Wall -Wextra -Werror -Os -DOLED -I"$tmp" -I../../include -I../../src \
    test.cpp ../../src/display/queue.cpp ../../src/aprs/packet_type.cpp ../../src/aprs/telemetry_owner.cpp ../../src/messaging/message_text.cpp ../../src/aprs/line.cpp -o "$tmp/test"
"$tmp/test"
