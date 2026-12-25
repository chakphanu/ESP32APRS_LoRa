#!/bin/sh
set -eu
# GOLDEN=--record writes the expected files.
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
touch "$tmp/FS.h"
for header in config sensor weather; do
    printf '#include "%s.h"\n' "$header" | \
        "${CXX:-c++}" -std=c++17 -I. -I../../include -x c++ -fsyntax-only -
done
python3 writers.py
for uart in 2 3; do
    "${CXX:-c++}" -std=c++17 -Os -DOWN_BOARD -DFW_BOARD=own_board -I. -I"$tmp" -I"$json" -I../../include -I../../src -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS \
        ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
done
"${CXX:-c++}" -std=c++17 -Os -DOWN_BOARD -DFW_BOARD=own_board -I. -I"$tmp" -I"$json" -I../../include -I../../src -I../../src/config -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS \
    ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp conversion.cpp -o "$tmp/conversion"
"$tmp/conversion"
# A firmware without a feature keeps its stored settings.
for product in "full -DPPPOS -DMQTT -DSYSLOG -DBLUETOOTH -DRF2" "reduced"; do
    set -- $product
    name=$1
    shift
    "${CXX:-c++}" -std=c++17 -Os -DOWN_BOARD -DFW_BOARD=own_board "$@" -I. -I"$tmp" -I"$json" -I../../include -I../../src -I../../src/config -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
        ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp products.cpp -o "$tmp/$name"
done
"$tmp/full" write "$tmp/whole.cfg"
"$tmp/reduced" resave "$tmp/whole.cfg" "$tmp/kept.cfg"
"$tmp/full" check "$tmp/whole.cfg" "$tmp/kept.cfg"
# The battery of these two boards had another factor.
for board in "-DOWN_BOARD -DFW_BOARD=own_board" "-DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker" "-DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62"; do
    "${CXX:-c++}" -std=c++17 -Os $board -I. -I"$tmp" -I"$json" -I../../include -I../../src -DBOOT_PIN=0 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS \
        old_rows.cpp ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp ../../src/sensors/rows.cpp \
        ../../src/weather/aprs.cpp ../../src/weather/json.cpp ../../src/weather/fields.cpp ../../src/weather/rain.cpp -o "$tmp/rows"
    "$tmp/rows"
done

# The factory settings of every board, as older firmware has saved them.
boards=../i2c_board
grep '^run_profile .*\"' "$boards/run_factory.sh" >"$tmp/profiles"
test "$(wc -l <"$tmp/profiles")" -ge 24
mkdir "$tmp/golden"
while read -r line; do
    name=$(printf '%s\n' "$line" | cut -d' ' -f2)
    flags=$(printf '%s\n' "$line" | cut -d'"' -f2)
    case "$flags" in *BOOT_PIN*) ;; *) flags="$flags -DBOOT_PIN=0" ;; esac
    ports="-DSOC_UART_NUM=3 -DSOC_I2C_NUM=2"
    case "$(printf '%s\n' "$line" | cut -d' ' -f3)" in # Decides which pins the memory needs.
        c3) flags="$flags -DCONFIG_IDF_TARGET_ESP32C3=1"; ports="-DSOC_UART_NUM=2 -DSOC_I2C_NUM=1" ;;
        c6) flags="$flags -DCONFIG_IDF_TARGET_ESP32C6=1"; ports="-DSOC_UART_NUM=2 -DSOC_I2C_NUM=1" ;;
        old_dual) flags="$flags -DCONFIG_IDF_TARGET_ESP32=1" ;;
    esac
    flags="-std=c++17 -O0 -w $flags -DTEST_FACTORY_CONFIG=1 $ports"
    for part in defaults board_defaults; do
        "${CXX:-c++}" $flags -DARDUINO=10819 -DESP_IDF_VERSION=50302 -DSOC_I2C_SUPPORTED=1 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 \
            -I$boards/mock -I../i2c_device/mock -I../i2c_owner/mock -I../../include -I../../src -I../../lib/TimeLib \
            -c "../../src/config/$part.cpp" -o "$tmp/$part.o" &
    done
    "${CXX:-c++}" $flags -I. -I"$tmp" -I"$json" -I../../include -c ../../src/config/file.cpp -o "$tmp/config.o" &
    "${CXX:-c++}" $flags -I. -I"$tmp" -I"$json" -I../../include -I../../src -c ../../src/config/json_fields.cpp -o "$tmp/json.o" &
    "${CXX:-c++}" $flags -I. -I"$tmp" -I"$json" -I../../include -I../../src/config -c conversion.cpp -o "$tmp/test.o" &
    "${CXX:-c++}" $flags -I. -I"$tmp" -I"$json" -I../../include -I../../src/config -c golden.cpp -o "$tmp/golden.o" &
    for source in ../../src/settings/*.cpp ../../src/config/groups.cpp ../../src/config/pin_uses.cpp; do
        "${CXX:-c++}" $flags -I. -I"$tmp" -I../../include -I../../src -c "$source" -o "$tmp/pins_$(basename "$source" .cpp).o" &
    done
    "${CXX:-c++}" $flags -I. -I../../include -c ../../src/config/normalize.cpp -o "$tmp/units.o"
    wait
    "${CXX:-c++}" $flags "$tmp/defaults.o" "$tmp/board_defaults.o" "$tmp/config.o" "$tmp/json.o" "$tmp/test.o" "$tmp/units.o" "$tmp"/pins_*.o -o "$tmp/factory"
    "${CXX:-c++}" $flags "$tmp/defaults.o" "$tmp/board_defaults.o" "$tmp/config.o" "$tmp/json.o" "$tmp/golden.o" "$tmp/units.o" -o "$tmp/golden/$name"
    printf '%s: ' "$name"
    "$tmp/factory"
done <"$tmp/profiles"
python3 golden.py ${GOLDEN:-} "$tmp/golden"
