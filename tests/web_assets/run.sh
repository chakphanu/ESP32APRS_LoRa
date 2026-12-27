#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/web_assets.py ../../web "$tmp/web_assets_data.h"
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fno-pie -no-pie -Imock -I"$tmp" -I../../src/web \
    test.cpp ../../src/web/assets.cpp -o "$tmp/test"
mkdir "$tmp/served"
"$tmp/test" "$tmp/served"
python3 -B - "$tmp" <<'PY'
from pathlib import Path
import gzip
import hashlib
import sys

sys.path.insert(0, '../../tools')
import web_assets

tmp = Path(sys.argv[1])
web = Path('../../web')
types = {'.css': 'text/css', '.html': 'text/html', '.js': 'application/javascript', '.png': 'image/png'}

# Every file arrives as it is in web/, with its type and the tag of its content.
sources = {p.name: p.read_bytes() for p in web.iterdir() if not p.name.startswith('.')}
served = {p.name for p in (tmp / 'served').iterdir() if p.suffix != '.headers'}
# A page is served without its suffix, web/app.html as /app.
address = {name: name.removesuffix('.html') for name in sources}
assert 'app' in served and served == set(address.values())
for name, content in sources.items():
    data = (tmp / 'served' / address[name]).read_bytes()
    assert gzip.decompress(data) == content and data[4:10] == b'\0\0\0\0\x02\xff'
    kind, etag = (tmp / 'served' / (address[name] + '.headers')).read_text().split('\n')[:2]
    assert kind == types[Path(name).suffix]
    assert etag == 'W/"%s"' % hashlib.sha256(content).hexdigest()[:16]

# The same input gives the same header, from any folder and any checkout.
text = web_assets.pack(str(web))
assert (tmp / 'web_assets_data.h').read_bytes() == text.encode()
copy = tmp / 'copy'
copy.mkdir()
for name, content in sorted(sources.items(), reverse=True):
    # A picture is binary: no checkout changes its bytes, and the packer must not.
    (copy / name).write_bytes(content if name.endswith('.png') else content.replace(b'\n', b'\r\n'))
(copy / '.DS_Store').write_bytes(b'x')
assert web_assets.pack(str(copy)) == text

# An unchanged header keeps its time, so nothing is compiled again.
target = tmp / 'new' / 'data.h'
web_assets.write(str(copy), str(target))
stamp = target.stat().st_mtime_ns
web_assets.write(str(copy), str(target))
assert target.stat().st_mtime_ns == stamp
name = next(n for n in sources if n.endswith('.css'))
(copy / name).write_bytes(b'a{}')
web_assets.write(str(copy), str(target))
assert target.read_text() != text

for name, content in (('empty.css', b''), ('page.txt', b'x')):
    (copy / name).write_bytes(content)
    try:
        web_assets.pack(str(copy))
    except ValueError as error:
        assert name in str(error)
    else:
        raise AssertionError(name)
    (copy / name).unlink()
print('Web asset packing passed')
PY
