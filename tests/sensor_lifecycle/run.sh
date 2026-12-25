#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
python3 extract.py "$tmp/lifecycle.inc"
for arch in -D__XTENSA__ -U__XTENSA__; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror "$arch" -I"$tmp" -I../power_lifecycle/mock -I../../include ../../src/sensors/lifecycle.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
    flags="-DSOC_I2C_NUM=1 -DOWN_BOARD -DFW_BOARD=own_board"
    if [ "$arch" = "-D__XTENSA__" ]; then
        flags="-DSOC_I2C_NUM=2 -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DOLED"
    fi
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-unused-parameter "$arch" $flags \
        -I"$tmp" -Imock -I../power_lifecycle/mock -I../../include -I../../src \
        ../../src/sensors/lifecycle.cpp ../../src/sensors/rows.cpp ../../src/sensors/core.cpp \
        ../../src/sensors/worker.cpp ../../src/sensors/snapshot.cpp ../memory_ledger/stub.cpp worker_test.cpp -o "$tmp/worker"
    "$tmp/worker"
done
../power_lifecycle/run.sh
