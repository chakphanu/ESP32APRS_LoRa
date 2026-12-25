#!/bin/sh
# The log of the page Logging, from log_printf() to the answer of the real web server library.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
library=../../lib/ESPAsyncWebServer-esphome/src
# The real settings in place of the ones that tests/web_server has.
cp ../../include/config.h ../../include/sensor.h "$tmp/"
flags="-std=gnu++17 -O1 -g -funsigned-char -fsanitize=address,undefined -DESP32 -DSYSLOG -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2
    -I$tmp -Imock -I../web_server/mock -I$library -I../../include -I../../src -I../../src/web"
for source in WebServer WebRequest WebResponses WebHandlers; do
    "${CXX:-c++}" $flags -w -c "$library/$source.cpp" -o "$tmp/$source.o" &
done
wait
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-overloaded-virtual -Wno-unused-parameter -Wno-maybe-uninitialized \
    test.cpp ../../src/web/api_log.cpp ../../src/web/request_guard.cpp ../../src/web/login.cpp ../../src/app/log_lines.cpp ../memory_ledger/stub.cpp \
    "$tmp"/*.o -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
# Each answer is valid JSON and valid UTF-8, whatever bytes the log had.
python3 -B -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], "rb").read().split(b"\n") if line and line.decode("utf-8")]' "$tmp/answers"
echo "Log API passed"
