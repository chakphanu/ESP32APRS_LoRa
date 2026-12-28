#!/bin/sh
# The About answer and the update from a server, through the real web server library.
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
version='-DVERSION="0.9" -DVERSION_BUILD="e"'
flags="$version -std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -DESP32 -DPPPOS -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -Imock -I../web_live/mock -I../web_server/mock -I$library -isystem $json -I../../include -I../../src -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -c ../../src/board/chip_psram.cpp -o "$tmp/chip_psram.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    test.cpp ../../src/web/api_about.cpp ../../src/web/firmware_online.cpp ../../src/web/http_get.cpp ../../src/web/job.cpp ../../src/web/json_body.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp \
    ../../src/app/firmware_update.cpp ../../src/storage/flash_gate.cpp ../memory_ledger/stub.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
python3 -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], encoding="latin-1")]' "$tmp/answers"
echo "About API and online update passed"
