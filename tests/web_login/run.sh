#!/bin/sh
# The login and the wait after wrong passwords, through the real web server library.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32 -Imock -I../web_server/mock -I$library -I../../src/web -idirafter ../../include"
for source in WebServer WebRequest WebResponses WebHandlers WebAuthentication; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter \
    test.cpp ../../src/web/login.cpp ../../src/web/request_guard.cpp ../memory_ledger/stub.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
