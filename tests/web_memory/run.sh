#!/bin/sh
# The answer of the page Memory, through the real web server library and the real ledger.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
flags="-std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -DESP32 -DCONFIG_IDF_TARGET_ESP32S3 -D__XTENSA__ -DT_BEAM_S3_1W
    -DFW_BOARD=t_beam_s3_1w -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -Imock -I../memory_ledger/mock -I../web_server/mock -I$library -I../../include -I../../src -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
# The sections of the linker script, as addresses.
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    -include chip.h -no-pie -Wl,--defsym=_iram_start=0x10000,--defsym=_iram_end=0x25000 \
    -Wl,--defsym=_data_start=0x30000,--defsym=_data_end=0x36500,--defsym=_bss_start=0x40000,--defsym=_bss_end=0x50000 \
    test.cpp ../../src/web/api_memory.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp ../../src/app/memory_ledger.cpp \
    "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
python3 -B -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], encoding="latin-1") if line.startswith("{")]' "$tmp/answers"
grep -q 'Memory API passed' "$tmp/answers"
echo "Memory API passed"
