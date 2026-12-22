#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror -DARDUINO -I../../include -I../config test.cpp -o "$tmp/test"
"$tmp/test"
