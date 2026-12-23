#!/usr/bin/env bash
# PA safety with the real RadioLib and driver on simulated chips. Usage: run.sh [tree].
set -eu
cd "$(dirname "$0")"
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib="$tree/lib/LibAPRS_LoRa"
library="$tree/lib/RadioLib/src"
. ../radio_oracle/sources.sh
radiolib=("$library"/Module.cpp "$library"/ArduinoHal.cpp "$library"/Hal.cpp
    "$library"/protocols/PhysicalLayer/PhysicalLayer.cpp
    "$library"/utils/{CRC,Cryptography,FEC}.cpp
    "$library"/modules/SX126x/SX126{x,2,8}.cpp
    "$library"/modules/SX127x/SX127{x,2,3,6,8,9}.cpp
    "$library"/modules/SX128x/SX128{x,0,1,2}.cpp)
# The mocks of the oracle have a RadioLib.h of their own: they come last.
flags="-std=gnu++17 -O1 -g -funsigned-char -w -DARDUINO=10819 -DESP32 -I mock -I $library -I $lib -I $tree/include -I $tree/src -I ../radio_oracle/mock"
export flags tmp
printf '%s\0' "${radiolib[@]}" | xargs -0 -P 8 -I{} sh -c '"${CXX:-g++}" $flags -c "$1" -o "$tmp/$(basename "$1").o"' - {}
failed=0
for variant in one_watt single dual; do
    board="-DOWN_BOARD -DFW_BOARD=own_board"
    if [ "$variant" = dual ]; then board="-DOWN_BOARD -DFW_BOARD=own_board -DRF2"; fi
    if [ "$variant" = one_watt ]; then board="-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DCONFIG_IDF_TARGET_ESP32S3=1"; fi
    # shellcheck disable=SC2086
    "${CXX:-g++}" $flags $board test.cpp "$tree/src/radio/chip_settings.cpp" "$lib/radio_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" "$tmp"/*.o -o "$tmp/$variant"
    timeout 300 "$tmp/$variant" || failed=1
done
if [ "$failed" -ne 0 ]; then echo "Radio PA FAILED"; exit 1; fi
echo "Radio PA passed"
