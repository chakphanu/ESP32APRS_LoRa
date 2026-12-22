#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 -B check.py
if command -v node >/dev/null; then
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    # The project has no package.json, so node would not take a .js file as a module.
    cp ../../web/*.js "$tmp"
    echo '{"type":"module"}' > "$tmp/package.json"
    for test in *.test.mjs; do
        WEB="$tmp" node "$test"
    done
else
    echo "node is missing: the module tests did not run"
fi
