#!/usr/bin/env bash
# Run from any directory. Optional argument: another checkout to test.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "${1:-$here/../..}" && pwd)
build=$(mktemp -d "$here/.build.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
export TMPDIR="$build"

# Compile the application queue and RF2 handoff without Arduino or a board.
sed -n '/^static SemaphoreHandle_t tx2Mutex/,${ p; /^bool APRS_rf2TxBusy/,/^}/{ /^}/q; }; }' \
    "$root/lib/LibAPRS_LoRa/radio_rf2.cpp" > "$build/rf2.inc"

for slots in 5 10; do
    for radio in single dual; do
        flags=()
        if [[ $slots == 10 ]]; then flags+=(-DBOARD_HAS_PSRAM); fi
        if [[ $radio == dual ]]; then flags+=(-DRF2); fi
        "${CXX:-g++}" -std=gnu++17 -O1 -pthread -fsanitize=address,undefined \
            -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie \
            -I"$build" -I"$here/mock" -I"$root/include" -I"$root/src" -I"$root/lib/LibAPRS_LoRa" \
            "${flags[@]}" "$here/check.cpp" "$root/src/aprs/tx.cpp" -o "$build/check"
        timeout 15 "$build/check"
    done
done
