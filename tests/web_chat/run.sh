#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h ../../include/message.h "$tmp/"
echo '#pragma once' > "$tmp/main.h" # message.h needs nothing of it here
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -I../web_server/mock -I$library -I../../include -I../../src -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter \
    test.cpp ../../src/web/chat.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
