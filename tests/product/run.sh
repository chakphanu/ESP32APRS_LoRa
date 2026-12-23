#!/bin/sh
# The resolver of product/catalog.toml, without PlatformIO.
set -eu
cd "$(dirname "$0")"
python3 -B test.py
