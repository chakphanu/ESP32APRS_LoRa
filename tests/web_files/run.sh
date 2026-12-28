#!/bin/sh
# The files API through the real web server library, with and without an SD card and a log.
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
flags="-std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -DESP32 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -Imock -I../web_live/mock -I../web_server/mock -I../log_store/mock -I$library -I../realtime -isystem $json -I../../include -I../../src -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
for board in "" "-DSDCARD -DLOG_FILE"; do
    volumes=
    case "$board" in *SDCARD*) volumes=../../src/storage/card_volume.cpp ;; esac
    "${CXX:-c++}" $flags $board -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized -pthread \
        test.cpp ../../src/web/api_files.cpp ../../src/web/job.cpp ../../src/web/log_page.cpp ../../src/web/json_body.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp \
        ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp ../../src/storage/internal_volume.cpp ../../src/storage/flash_gate.cpp $volumes ../memory_ledger/stub.cpp "$tmp"/*.o -o "$tmp/test"
    "$tmp/test" > "$tmp/answers"
    python3 -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], encoding="latin-1")]' "$tmp/answers"
done
echo "Files API passed"
