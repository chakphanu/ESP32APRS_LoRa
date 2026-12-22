#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The race detector shows a second task in the lists, the other one a client in use after its end.
for check in thread address,undefined; do
    flags="-std=gnu++17 -O1 -g -pthread -fsanitize=$check -DESP32 -Imock -I../web_server/mock -I$library -I../../include -I../../src/web"
    for source in WebServer WebRequest WebResponses WebHandlers AsyncWebSocket AsyncEventSource; do
        "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
    done
    wait
    "${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter \
        test.cpp ../../src/web/live.cpp "$tmp"/*.o -o "$tmp/test"
    "$tmp/test"
done
