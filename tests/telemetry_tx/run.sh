#!/usr/bin/env bash
# Run from any directory. Optional argument: checkout containing the sources.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "${1:-$here/../..}" && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT

python3 "$here/stage.py" "$root" "$build"

"${CXX:-g++}" -std=gnu++17 -O1 -pthread -fsanitize=address,undefined \
    -fno-omit-frame-pointer -fno-sanitize-recover=all \
    -I"$here/mock" -I"$here/../power_lifecycle/mock" -I"$root/include" \
    -c "$root/src/app/power_activity.cpp" -o "$build/activity.o"

"${CXX:-g++}" -std=gnu++17 -O1 -pthread -fsanitize=address,undefined \
    -fno-omit-frame-pointer -fno-sanitize-recover=all \
    -I"$here/../power_lifecycle/mock" -I"$root/include" \
    -c "$root/src/board/battery_state.cpp" -o "$build/battery_state.o"

failed=0
for slots in 5 10; do
    for radio in single dual; do
        flags=()
        if [[ $slots == 10 ]]; then flags+=(-DBOARD_HAS_PSRAM); fi
        if [[ $radio == dual ]]; then flags+=(-DRF2); fi
        "${CXX:-g++}" -std=gnu++17 -O1 -pthread -fsanitize=address,undefined \
            -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie \
            -ffunction-sections -fdata-sections -Wl,--gc-sections \
            -I"$build" -I"$here/mock" -I"$root/include" -I"$root/src" \
            -I"$here/../tx_queue/mock" -I"$root/lib/LibAPRS_LoRa" \
            "${flags[@]}" "$here/check.cpp" "$here/format_system.cpp" "$here/format_pairs.cpp" \
            "$here/format_eqns.cpp" \
            "$root/src/aprs/telemetry.cpp" \
            "$root/src/aprs/telemetry_frame.cpp" "$root/src/aprs/position_text.cpp" \
            "$root/src/aprs/tx.cpp" "$root/src/aprs/path.cpp" "$root/src/aprs/line.cpp" "$root/src/aprs/station.cpp" \
            "$root/src/aprs/encoding.cpp" "$root"/src/aprs/parse_*.cpp \
            "$root/src/aprs/telemetry_owner.cpp" "$build/activity.o" "$build/battery_state.o" -o "$build/check"
        if ! timeout 15 "$build/check"; then
            failed=1
        fi
    done
done
exit "$failed"
