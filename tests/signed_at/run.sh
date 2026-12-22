#!/bin/sh
# The signing script and the device code against each other and the RFC vectors.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export PYTHONDONTWRITEBYTECODE=1
python3 script_test.py
python3 cases.py "$tmp"
src=../../src/messaging
# The core must compile without Arduino, FreeRTOS or mbedtls.
for flags in '-O2' '-O1 -g -funsigned-char -fsanitize=address,undefined -fno-sanitize-recover=all'; do
    "${CXX:-c++}" -std=gnu++17 $flags -Wall -Wextra -Werror -I"$src" -I../../include -I"$tmp" test.cpp sha256.cpp \
        "$src/lms.cpp" "$src/signed_batch.cpp" "$src/signed_commands.cpp" "$src/plain_commands.cpp" \
        "$src/signed_confirmation.cpp" "$src/signed_session.cpp" "$src/batch_sender.cpp" -o "$tmp/check"
    "$tmp/check"
done
