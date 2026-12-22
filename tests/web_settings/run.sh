#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32 -DRF2 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS -DMQTT
    -I$tmp -Imock -I../web_server/mock -I$library -isystem $json -I../../include -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    test.cpp ../../src/web/api_settings.cpp ../../src/web/request_guard.cpp ../../src/settings/*.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
python3 - "$tmp/answers" <<'PY'
import json
import sys

keys = set()
for line in open(sys.argv[1]):
    answer = json.loads(line)
    assert len(answer["tag"]) == 8
    for field in answer["fields"]:
        keys.add(field["key"])
        assert "options" in field or "min" in field or "max" in field or field["value"] in (True, False), field
assert {"power", "bandwidth", "tx_timeslot", "server", "callsign", "co2", "factor_c"} <= keys and len(keys) == 73, keys
PY
