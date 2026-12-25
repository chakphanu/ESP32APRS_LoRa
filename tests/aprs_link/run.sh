#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Os -DVERSION='"1.0"' -DVERSION_BUILD='"x"' \
    -Itests/aprs_link/mock -Iinclude -Isrc/network src/network/link.cpp tests/aprs_link/test.cpp tests/memory_ledger/stub.cpp -o "$tmp/link"
"$tmp/link"
