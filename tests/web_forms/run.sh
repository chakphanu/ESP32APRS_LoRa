#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32
    -I../web_server/mock -I$library -I../../include -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter \
    test.cpp ../../src/web/secret_field.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
