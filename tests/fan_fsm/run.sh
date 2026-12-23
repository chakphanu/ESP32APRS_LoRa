#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
root=$(realpath ../..)
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w \
    -I"$root/include" -I"$root/src/sensors" test.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w \
    -Imock -I"$root/include" adapter.cpp "$root/src/sensors/fan.cpp" \
    "$root/src/sensors/ntc.cpp" -o "$tmp/adapter"
"$tmp/adapter"
# The private implementation and production translation unit compile out on other boards.
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -DOWN_BOARD -DFW_BOARD=own_board -I"$root/include" \
    -c "$root/src/sensors/fan.cpp" -o "$tmp/non1w.o"
