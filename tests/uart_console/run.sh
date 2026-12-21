#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 extract.py "$work/callers.inc"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I../../include -I"$work" test.cpp -o "$work/test"
"$work/test"
