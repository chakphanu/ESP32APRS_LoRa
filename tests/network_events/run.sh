#!/usr/bin/env bash
# The real network event handler with the event task as a second thread.
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for sanitizer in address,undefined thread; do
    for ppp in "" -DPPPOS; do
        "${CXX:-c++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize="$sanitizer" -fno-sanitize-recover=all \
            -pthread $ppp -Itests/network_events/mock -Iinclude -Isrc/network \
            src/network/events.cpp src/network/ppp_events.cpp \
            ${ppp:+src/network/name_servers.cpp src/network/ppp_link.cpp} tests/network_events/test.cpp -o "$tmp/test"
        "$tmp/test"
    done
done
