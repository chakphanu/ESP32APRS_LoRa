#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
flags="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DESP32 -DRF2 -DBLUETOOTH -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS -DMQTT -DSYSLOG -DLOG_FILE -DST7735_160x80
    -I$tmp -Imock -I../web_server/mock -I$library -isystem $json -I../../include -I../../src -I../../src/web"
# A board with wired pins.
board="-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags $board -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
mkdir "$tmp/freertos"
printf '%s\n' '#pragma once' 'using portMUX_TYPE = int;' '#define portMUX_INITIALIZER_UNLOCKED 0' \
    '#define portENTER_CRITICAL(mux) (void)(mux)' '#define portEXIT_CRITICAL(mux) (void)(mux)' > "$tmp/freertos/FreeRTOS.h"
# No group has a secret yet, so the test adds one to the table.
python3 - "$tmp/groups.cpp" <<'PY'
import re
import sys
source = open("../../src/config/groups.cpp").read()
table = "constexpr LiveGroup allGroups[] = {\n"
assert source.count(table) == 1
members = open("members.h").read()
keys = re.findall(r'^    \{"(\w+)", ', source.split(table)[1].split("};")[0], re.M)
for key in keys:
    assert f'"{key}"' in members or f'"{key}/' in members, key
# What follows a change is known by the name of the group.
effects = open("../../src/web/api_settings.cpp").read().split("constexpr Effect effects[] = {\n")[1].split("};")[0]
effects = re.findall(r'^    \{"(\w+)", ', effects, re.M)
assert effects and len(set(effects)) == len(effects) and set(effects) <= set(keys), set(effects) - set(keys)
source = source.replace(table, table + '    {"secret", secretGroup, AT(path[3])},\n')
open(sys.argv[1], "w").write(source.replace("namespace fw::settings {\n", '#include "secret_group.h"\nnamespace fw::settings {\n', 1))
PY
"${CXX:-c++}" $flags $board -I. -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    test.cpp "$tmp/groups.cpp" ../../src/config/pin_uses.cpp ../../src/web/api_settings.cpp ../../src/web/api_device.cpp ../../src/web/json_body.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp ../../src/web/used_anyway.cpp ../../src/config/serial_settings.cpp ../../src/settings/*.cpp ../../src/storage/flash_gate.cpp ../memory_ledger/stub.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
"$tmp/test" limits > "$tmp/limits.now"
python3 limits.py "$tmp/limits.now"
for board in "-DOWN_BOARD -DFW_BOARD=own_board" "-DOWN_BOARD -DFW_BOARD=own_board -DOLED" "-DOLED -DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht"; do
    "${CXX:-c++}" $flags $board -Wall -Wextra -Werror used.cpp ../../src/web/used_anyway.cpp ../../src/config/serial_settings.cpp -o "$tmp/used"
    "$tmp/used"
done
python3 - "$tmp/answers" <<'PY'
import json
import re
import sys

keys = set()
for line in open(sys.argv[1]):
    answer = json.loads(line)
    assert len(answer["tag"]) == 8
    if answer["fields"][0]["key"] == "password":
        continue  # the group of the test
    for field in answer["fields"]:
        keys.add(field["key"])
        assert "options" in field or "min" in field or "max" in field or field["value"] in (True, False), field
labels = re.search(r"export const labels = \{(.*?)\};", open("../../web/text.js").read(), re.S)[1]
labels = set(re.findall(r'\b(\w+): "', labels))
assert keys == labels and len(keys) > 90, keys ^ labels
PY
# The map of the old pages has the present labels.
"$tmp/test" settings > "$tmp/settings"
python3 - "$tmp/settings" <<'PY'
import re
import sys

text = open("../../web/text.js").read()
labels = dict(re.findall(r'\b(\w+): "([^"]*)"', re.search(r"export const labels = \{(.*?)\};", text, re.S)[1]))
own = dict(re.findall(r'"(\w+\.\w+)": "([^"]*)"', text))
settings = set(open(sys.argv[1]).read().split())
for document in "web-ui-map", "web-ui-map_TH":
    found = re.findall(r"^\| (.*?) \| (.*?) \| `(.*?)` \|$", open(f"../../docs/{document}.md").read(), re.M)
    for old, now, name in found:
        assert name in settings, name
        label = own.get(name) or labels[name.split(".")[1]]
        assert (now or old) == label, (name, old, now, label)
    names = [name for _, _, name in found]
    assert sorted(names) == sorted(settings), f"{document}: missing or there twice"
PY
