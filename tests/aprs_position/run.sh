#!/usr/bin/env bash
# Optional argument: frozen source checkout to characterize before migration.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "${1:-$here/../..}" && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
python3 "$here/stage.py" "$root" "$build"
flags=()
if ! grep -q 'trk_gps_postion(const fw::position::PositionData' "$root/src/aprs/reports.h"; then
    flags+=(-DLEGACY_POSITION)
fi
"${CXX:-g++}" -std=gnu++17 -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -no-pie -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--wrap=time \
    -DLOG_FILE "${flags[@]}" -I"$build" -I"$here/mock" -I"$here/../../include" \
    -I"$root/include" -I"$root/src" -I"$root/lib/LibAPRS_LoRa" \
    "$here/test.cpp" "$root/src/aprs/position.cpp" "$root/src/aprs/path.cpp" \
    "$root/src/aprs/beacon.cpp" "$root/src/aprs/parse_aprs.cpp" -o "$build/check"
# The stable report trace must match the one recorded from the pre-snapshot
# firmware (HEAD e793807 and pubt11a agree on it byte for byte).
"$build/check" > "$build/trace"
diff -u "$here/expected.trace" "$build/trace"
