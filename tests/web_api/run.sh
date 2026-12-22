#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -DPPPOS -DMQTT -DBLUETOOTH -DVERSION='"0.9"' -DVERSION_BUILD='"e"' \
    -Imock -I../config_save/adapter -I"$tmp" -I../../include -I../../src/web \
    test.cpp ../../src/web/api.cpp -o "$tmp/test"
"$tmp/test" > "$tmp/answers"
python3 - "$tmp/answers" <<'PY'
import json
import sys

for line in open(sys.argv[1]):
    assert json.loads(line)
PY
