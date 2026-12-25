#!/usr/bin/env bash
# The owner of the MQTT client with producers in other threads.
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for sanitizer in address,undefined thread; do
    "${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize="$sanitizer" -fno-sanitize-recover=all -pthread \
        -DMQTT -DMQTT_MAX_PACKET_SIZE=512 -Itests/mqtt_link/mock -Iinclude \
        src/network/mqtt.cpp tests/mqtt_link/test.cpp tests/memory_ledger/stub.cpp -o "$tmp/test"
    "$tmp/test"
done
