#!/bin/sh
# The receive path of the vendored WireGuard library, with mocks of lwIP.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=lib/esp_wireguard/src
for cc in "${CC:-gcc}" "${CLANG:-clang}"; do
    for source in "$lib/wireguardif.c" "$lib/wireguard.c" "$lib/crypto.c" "$lib"/crypto/refc/*.c; do
        "$cc" -std=gnu11 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=all \
            -Itests/wireguard_rx/mock -I"$lib" -c "$source" -o "$tmp/$(basename "$source" .c).o"
    done
    "$cc" -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
        -Itests/wireguard_rx/mock -I"$lib" tests/wireguard_rx/test.c "$tmp"/*.o -lsodium -o "$tmp/test"
    timeout 20 "$tmp/test"
    rm "$tmp"/*.o
done
