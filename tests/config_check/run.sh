#!/bin/sh
set -eu
# Which settings of a new device and of old files the web pages would refuse, for every
# board. EXPECTED=--record writes expected.txt.
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
touch "$tmp/FS.h"
python3 members.py >"$tmp/members.inc"
boards=../i2c_board
grep '^run_profile .*\"' "$boards/run_factory.sh" >"$tmp/profiles"
test "$(wc -l <"$tmp/profiles")" -ge 24
while read -r line; do
    name=$(printf '%s\n' "$line" | cut -d' ' -f2)
    flags=$(printf '%s\n' "$line" | cut -d'"' -f2)
    case "$flags" in *BOOT_PIN*) ;; *) flags="$flags -DBOOT_PIN=0" ;; esac
    chip=$(printf '%s\n' "$line" | cut -d' ' -f3)
    ports="-DSOC_UART_NUM=3 -DSOC_I2C_NUM=2"
    case "$chip" in
        c3) flags="$flags -DCONFIG_IDF_TARGET_ESP32C3=1"; ports="-DSOC_UART_NUM=2 -DSOC_I2C_NUM=1" ;;
        c6) flags="$flags -DCONFIG_IDF_TARGET_ESP32C6=1"; ports="-DSOC_UART_NUM=2 -DSOC_I2C_NUM=1" ;;
        old_dual) flags="$flags -DCONFIG_IDF_TARGET_ESP32=1" ;;
    esac
    flags="-std=c++17 -O0 -w $flags -DLOG_FILE -DTEST_FACTORY_CONFIG=1 $ports"
    mkdir "$tmp/$name"
    printf '%s\n' ../../src/settings/*.cpp ../../src/config/groups.cpp ../../src/config/file.cpp \
        ../../src/config/json_fields.cpp ../../src/config/normalize.cpp test.cpp complete.cpp | \
        xargs -P "$(nproc)" -I{} sh -c '"$1" $2 -I../config -I"$3" -isystem "$4" -I../../include -I../../src -I../../src/config -c "$5" -o "$3/$6/$(basename "$5").o"' \
        sh "${CXX:-c++}" "$flags" "$tmp" "$json" {} "$name"
    for part in defaults board_defaults; do
        "${CXX:-c++}" $flags -DARDUINO=10819 -DESP_IDF_VERSION=50302 -DSOC_I2C_SUPPORTED=1 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 \
            -I$boards/mock -I../i2c_device/mock -I../i2c_owner/mock -I../../include -I../../src -I../../lib/TimeLib \
            -c "../../src/config/$part.cpp" -o "$tmp/$name/$part.o"
    done
    mkdir "$tmp/$name/main"
    mv "$tmp/$name/test.cpp.o" "$tmp/$name/complete.cpp.o" "$tmp/$name/main/"
    "${CXX:-c++}" "$tmp/$name"/*.o "$tmp/$name/main/test.cpp.o" -o "$tmp/$name/check"
    "${CXX:-c++}" "$tmp/$name"/*.o "$tmp/$name/main/complete.cpp.o" -o "$tmp/$name/complete"
    "$tmp/$name/complete" || { echo "$name: a setting is lost at a restart" >&2; exit 1; }
    printf '\n%s\n' "$name" >>"$tmp/now"
    # The old files are from one board.
    set --
    test "$name" != t-beam-s3-1w || set -- ../config/old/*.json
    "$tmp/$name/check" "$@" >>"$tmp/now"
done <"$tmp/profiles"
test "${EXPECTED:-}" != --record || cp "$tmp/now" expected.txt
diff expected.txt "$tmp/now"
echo "Settings that the rules refuse are as recorded, and none is lost at a restart"
