#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
python3 extract.py "$tmp"
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -I"$tmp" -I../../lib/LibAPRS_LoRa test.cpp ../../lib/LibAPRS_LoRa/RadioPolicy.cpp -o "$tmp/check"
"$tmp/check"
