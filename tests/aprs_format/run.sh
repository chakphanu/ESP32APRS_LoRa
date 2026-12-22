#!/usr/bin/env bash
# Compare the lines built by the APRS formatters with the recorded ones.
# Usage: run.sh [source tree [groups [seed]]]. With groups, print every line.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "${1:-$here/../..}" && pwd)
core=${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT

{
    printf '#pragma once\n#include "Arduino.h"\n#include "config.h"\n'
    printf '#include "aprs/%s.h"\n' history packet_type tx path position
    printf '#include "app/statistics.h"\n'
    grep -E '^#define RADIOLIB_APRS_MIC_E_' "$root/include/main.h"
} > "$build/main.h"
# These two include main.h from their own directory first.
cp "$root/include/message.h" "$root/include/igate.h" "$build/"
cp "$core/WString.cpp" "$core/WString.h" "$core/stdlib_noniso.h" "$here/../ax25/host/pgmspace.h" "$build/"
printf '#define memcpy_P memcpy\n' >> "$build/pgmspace.h"
printf '#pragma once\n' > "$build/esp32-hal-log.h"

flags=(-std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -fno-sanitize-recover=all
       -ffunction-sections -fdata-sections -I"$build" -I"$here/mock" -I"$here/../realtime"
       -I"$root/include" -I"$root/src" -I"$root/lib/LibAPRS_LoRa" -DBOARD_HAS_PSRAM -DRF2)
"${CXX:-g++}" "${flags[@]}" -w -c "$build/WString.cpp" -o "$build/WString.o"
sources=(src/aprs/{position,position_text,path,line,station,status,igate,igate_uplink}.cpp src/messaging/{message,message_text,message_cipher,history}.cpp)
link() # test, sources...
{
    "${CXX:-g++}" "${flags[@]}" -Wl,--gc-sections -Wl,--wrap=time,--wrap=malloc,--wrap=realloc,--wrap=calloc \
        "$here/$1.cpp" "${@:2}" "$root"/src/aprs/parse_*.cpp "$build/WString.o" -o "$build/$1"
}
link test "${sources[@]/#/$root/}"
if [[ $# -gt 1 ]]; then
    "$build/test" "${@:2}"
else
    link known "$root"/src/aprs/{position,position_text,path,line,station}.cpp
    "$build/known" >&2
    "$build/test" > "$build/lines"
    diff -u "$here/expected.txt" "$build/lines"
fi
