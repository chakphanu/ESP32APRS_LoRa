#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
set -- -std=gnu++17 -O2 -I"$lib"
if [ "${SAN:-0}" = 1 ]; then
    set -- "$@" -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
fi
# The machine must compile without Arduino, RadioLib or FreeRTOS.
build() { "${CXX:-c++}" "$@" -pthread -Wall -Wextra -Werror test.cpp "$lib/radio_machine.cpp" "$lib/radio_policy.cpp" -o "$tmp/check"; }
build "$@"
"$tmp/check"
# Other tasks read the status while the poll changes it.
build -std=gnu++17 -O1 -g -I"$lib" -fsanitize=thread
"$tmp/check"
