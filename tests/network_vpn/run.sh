#!/bin/sh
# The real start of the WireGuard tunnel with mocks of lwIP and of the library.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    "$cxx" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
        -Itests/network_vpn/mock -Iinclude tests/network_vpn/test.cpp src/network/wireguard_vpn.cpp -o "$tmp/test"
    "$tmp/test"
    "$tmp/test" host
    "$tmp/test" net
done
