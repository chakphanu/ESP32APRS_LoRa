#!/bin/sh
# The signed AT commands as they are connected to flash, radio and messages,
# with keys and batches of the real script.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export PYTHONDONTWRITEBYTECODE=1
python3 ../signed_at/cases.py "$tmp"
src=../../src/messaging
"${CXX:-c++}" -std=gnu++17 -O1 -g -DOWN_BOARD -DFW_BOARD=own_board -DRF2 -Wall -Wextra -Werror -Wno-unused-variable -fsanitize=address,undefined \
    -fno-sanitize-recover=all -include Arduino.h -Imock -I"$src" -I../../src -I../../include -I../../lib/LibAPRS_LoRa -I"$tmp" \
    test.cpp ../signed_at/sha256.cpp "$src"/signed_*.cpp "$src/plain_commands.cpp" "$src/lms.cpp" "$src/batch_sender.cpp" ../../src/radio/setup.cpp ../../src/app/firmware_update.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
"$tmp/test"
"$tmp/test" confirmed
"$tmp/test" forget
"$tmp/test" update
"$tmp/test" modes
"$tmp/test" insecure
"$tmp/test" restarted
"$tmp/test" warnings
"$tmp/test" radio
for how in off save update-first; do "$tmp/test" "$how"; done
