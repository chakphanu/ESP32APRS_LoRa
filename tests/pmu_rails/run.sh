#!/bin/sh
# The rails of each board with an AXP2101, and the outputs of the AXP152, with the real
# driver on a model of the registers.
set -eu
cd "$(dirname "$0")"
source=$(realpath "${SOURCE_ROOT:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
driver=$source/lib_extra/XPowersLib/src
for board in T_BEAM_S3_SUPREME T_BEAM_S3_BPF TTGO_T_Beam_V1_2; do
    "${CXX:-g++}" -std=c++17 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all "-D$board" "-DFW_BOARD=$(printf %s "$board" | tr A-Z a-z)" \
        -Imock -isystem "$driver" -I"$source/include" test.cpp "$source/src/board/pmu_rails.cpp" \
        "$driver/XPowersLibInterface.cpp" -o "$tmp/test"
    timeout 60 "$tmp/test"
    echo "$board: rails passed"
done
"${CXX:-g++}" -std=c++17 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Imock -isystem "$driver" axp152.cpp "$driver/XPowersLibInterface.cpp" -o "$tmp/axp152"
timeout 60 "$tmp/axp152"
