#!/bin/sh
# Compare the parser with its recorded output. After an intended change, check
# the difference and store the new output with: sh run.sh --record
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
# The decoders must build without Arduino.h, which is a mock in the other tests.
for source in ../../src/aprs/parse_*.cpp; do
    [ "$source" = ../../src/aprs/parse_aprs.cpp ] ||
        "${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -funsigned-char -I../../include \
            -fsyntax-only "$source"
done
build() {
    out=$1
    shift
    # A fixed pattern in unset locals makes a use of one visible.
    "${CXX:-c++}" -std=gnu++17 -funsigned-char -ftrivial-auto-var-init=pattern "$@" \
        -I../weather -I../../include test.cpp ../../src/aprs/parse_*.cpp \
        ../../src/aprs/telemetry_owner.cpp -o "$tmp/$out"
    "$tmp/$out" packets.txt 200 > "$tmp/$out.txt"
}
build checked -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
build release -Os
cmp "$tmp/checked.txt" "$tmp/release.txt"
if [ "${1:-}" = --record ]; then
    cp "$tmp/release.txt" expected.txt
else
    diff -u expected.txt "$tmp/release.txt"
fi
echo "APRS parser output matches"
