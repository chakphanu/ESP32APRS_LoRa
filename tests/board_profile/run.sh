#!/bin/sh
# Every env of platformio.ini gets the profile of its board, and no other.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export PYTHONDONTWRITEBYTECODE=1
python3 test.py "$tmp"
