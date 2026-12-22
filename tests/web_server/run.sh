#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32 -Imock -I$library -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers AsyncWebSocket AsyncEventSource; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o"
done
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter \
    test.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
