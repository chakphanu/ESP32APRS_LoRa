#!/usr/bin/env bash
# The real MQTT callback with a client whose payload ends without a NUL.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^\/\/ The payload belongs to the client/,/^#endif/p' ../../src/network/mqtt.cpp | sed '$d' > "$tmp/callback.inc"
"${CXX:-c++}" -std=gnu++17 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" test.cpp -o "$tmp/test"
"$tmp/test"
