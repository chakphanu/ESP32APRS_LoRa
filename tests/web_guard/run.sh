#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Imock -I../../src -I../../src/web -I../../include test.cpp ../../src/web/request_guard.cpp ../../src/web/firmware_upload.cpp ../../src/app/firmware_update.cpp -o "$tmp/test"
"$tmp/test"
python3 -B routes.py
