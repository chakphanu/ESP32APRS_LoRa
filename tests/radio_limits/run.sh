#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/RadioLib/src
flags="-std=gnu++17 -O1 -g -DARDUINO=10819 -DESP32 -DOWN_BOARD -DFW_BOARD=own_board -Imock -isystem $library -I../../include"
for source in Module ArduinoHal Hal protocols/PhysicalLayer/PhysicalLayer utils/CRC utils/Cryptography utils/FEC \
    modules/SX126x/SX126x modules/SX126x/SX1262 modules/SX126x/SX1268 \
    modules/SX127x/SX127x modules/SX127x/SX1272 modules/SX127x/SX1273 modules/SX127x/SX1276 modules/SX127x/SX1278 \
    modules/SX127x/SX1279 modules/SX128x/SX128x modules/SX128x/SX1280 modules/SX128x/SX1281 modules/SX128x/SX1282; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$(basename "$source").o" &
done
"${CXX:-c++}" $flags -w -c ../../lib/LibAPRS_LoRa/radio_hal.cpp -o "$tmp/radio_hal.o"
wait
"${CXX:-c++}" $flags -Wall -Wextra -Wno-unused-parameter -Wno-reorder test.cpp \
    ../../src/settings/schema.cpp ../../src/settings/radio.cpp "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
