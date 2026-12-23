#!/usr/bin/env bash
# Receive handlers, FIFO service and signal readings, compiled from the whole
# library against the fake HAL of tests/radio_oracle. Usage: run.sh [tree]
set -eu
cd "$(dirname "$0")"
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
../radio_oracle/build.sh "$tree" test.cpp "$tmp/check" -DOWN_BOARD -DFW_BOARD=own_board -DRF2
if ! (ulimit -f 20480; timeout 60 "$tmp/check" >"$tmp/trace"); then tail -5 "$tmp/trace"; exit 1; fi
grep passed "$tmp/trace"
