#!/bin/sh
set -eu
cd "$(dirname "$0")"
timeout 30s sh ../sensor_rows/adapter_fixture.sh "$PWD/test.cpp"
