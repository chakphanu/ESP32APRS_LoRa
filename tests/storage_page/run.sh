#!/bin/sh
# Render the real storage page, with and without the RAM log.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
python3 - "$tmp" <<'PY'
from pathlib import Path
import re, sys
source = Path('../../src/web/webservice.cpp').read_text()
match = re.search(r'^void handle_storage\(.*?^\}', source, re.M | re.S)
assert match
(Path(sys.argv[1]) / 'storage.inc').write_text(match.group())
PY
for flag in "" -DLOG_FILE; do
    "${CXX:-c++}" -std=c++17 -O1 -g -w -pthread $flag \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -Imock -I../log_store/mock -I../realtime -I../../include -I../../src/web -I"$tmp" \
        test.cpp ../../src/web/file_table.cpp ../../src/web/log_page.cpp ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp -o "$tmp/test"
    "$tmp/test"
done
