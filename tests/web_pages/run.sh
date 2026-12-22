#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 -B check.py
if command -v node >/dev/null; then
    for test in *.test.mjs; do
        [ ! -e "$test" ] || node "$test"
    done
else
    echo "node is missing: the module tests did not run"
fi
