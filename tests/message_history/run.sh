#!/bin/sh
# Exercise the firmware history and caller paths using Arduino String and offline stubs.
set -eu
cd "$(dirname "$0")"
core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
touch "$tmp/main.h" "$tmp/config.h"
cp ../../include/message.h "$core/WString.cpp" "$core/WString.h" "$core/stdlib_noniso.h" ../ax25/host/pgmspace.h "$tmp/"
printf '#define memcpy_P memcpy\n' >> "$tmp/pgmspace.h"
printf '#include <ctime>\n#include "WString.h"\n#define log_d(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/Arduino.h"
printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
sed -n '/^using fw::aprs::LineWriter;/,$p' ../../src/messaging/message.cpp > "$tmp/messages.inc"
sed -n '/^String event_chatMessage(bool gethtml)/,/^}/p' ../../src/web/webservice.cpp > "$tmp/event.inc"
sed -n '/static constexpr char chatFooter\[\] =/,/memcpy(html + prefix + chat.length()/p' \
    ../../src/web/webservice.cpp > "$tmp/page.inc"
"${CXX:-c++}" -std=gnu++17 -Os -ffunction-sections -fdata-sections -I"$tmp" \
    -c "$tmp/WString.cpp" -o "$tmp/WString.o"
for board in '-DPKGLISTSIZE=20' '-DPKGLISTSIZE=30 -DBOARD_HAS_PSRAM -DRF2'; do
    "${CXX:-c++}" -std=gnu++17 -Os -Wall -Wextra -Werror -pthread -funsigned-char \
        -ffunction-sections -fdata-sections -Wl,--gc-sections $board \
        -I"$tmp" -I../realtime -I../../src/messaging -I../../src/web -I../../include \
        test.cpp ../../src/messaging/history.cpp ../../src/messaging/message_text.cpp \
        ../../src/aprs/line.cpp "$tmp/WString.o" -o "$tmp/test"
    "$tmp/test"
done
