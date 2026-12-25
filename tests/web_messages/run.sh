#!/bin/sh
# The chat of the web page, through the real web server library and message history.
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h ../../include/message.h "$tmp/"
echo '#pragma once' > "$tmp/main.h" # message.h needs nothing of it here
printf '#pragma once\n#include <cstdint>\ninline uint32_t esp_random() { return 4294967290; }\n' > "$tmp/esp_random.h"
flags="-std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -DESP32 -DPKGLISTSIZE=30 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -I../web_live/mock -I../web_server/mock -I$library -isystem $json -I../../include -I../../src -I../../src/web -I../../src/messaging"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    test.cpp ../../src/web/api_messages.cpp ../../src/web/json_body.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp ../../src/messaging/history.cpp \
    ../../src/messaging/message_text.cpp ../../src/aprs/line.cpp ../memory_ledger/stub.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
python3 -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], encoding="latin-1")]' "$tmp/answers"
echo "Chat API passed"
