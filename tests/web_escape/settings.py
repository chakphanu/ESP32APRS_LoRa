"""Check how the old pages print stored text.

An AT command or a settings file can put any character into a text setting.
Every one has to go through escaped(), and its row has to fit when each
character needs an entity: snprintf would cut the row inside a tag.
"""
from pathlib import Path
import re
import sys

ENTITY = 5  # The longest entity, as in html_escape.h.
source = Path('../../src/web/webservice.cpp').read_text(encoding='utf-8')
source = re.sub(r'^[ \t]*//.*$', '', source, flags=re.M)
headers = [Path('../../include', name).read_text() for name in ('config.h', 'sensors/monitor.h')]
sizes = dict(re.findall(r'^#define (\w+) (\d+)', headers[0], re.M))
fields = {}
for name, array, size in re.findall(r'^\s*char (\w+)((?:\[\w+\])*)\[(\w+)\]', '\n'.join(headers), re.M):
    fields[name] = max(int(sizes.get(size, size)), fields.get(name, 0))
assert fields['host_name'] == 32 and fields['igate_status'] == 50 and fields['path'] == 72
TEXT = re.compile(r'\b(?:config\.(?:\w+(?:\[[^]]*\])?\.)?|monitor\.labels\[ax\]\.)(\w+)')


def statement(start):
    """The call that starts here, its strings and its arguments."""
    depth, at, begin, strings, arguments = 0, start, start, [], []
    while True:
        c = source[at]
        if c == '"':
            end = re.compile(r'"(?:[^"\\]|\\.)*"').match(source, at).end()
            strings.append(source[at + 1:end - 1])
            at = end
            continue
        if c == "'":
            at = re.compile(r"'(?:[^'\\]|\\.)*'").match(source, at).end()
            continue
        if c in '([{':
            depth += 1
            begin = at + 1 if depth == 1 else begin
        elif c in ')]}' or c == ',' and depth == 1:
            if depth == 1:
                arguments.append(source[begin:at].strip())
                begin = at + 1
            depth -= c != ','
            if not depth:
                return strings, arguments, source[start:at + 1]
        at += 1


rows = used = 0
failed = []
for call in re.finditer(r'\bs?n?printf\(', source):
    strings, arguments, whole = statement(call.start())
    line = source.count('\n', 0, call.start()) + 1
    if arguments[0].startswith('config.'):
        continue  # Writes a setting.
    code = re.sub(r'"(?:[^"\\]|\\.)*"', '""', whole)
    texts = [m for m in TEXT.finditer(code) if m[1] in fields] + list(re.finditer(r'WiFi\.SSID\(\)', code))
    if not texts:
        continue
    rows += 1
    longest = len(re.sub(r'\\.', 'x', ''.join(strings))) + 1
    for text in texts:
        before = code[:text.start()]
        name = text[1] if text.re is TEXT else None
        # A number made from one character.
        if before.endswith('(int)'):
            longest += 11
            continue
        if not re.search(r'fw::web::escaped(<32>)?\($', before):
            failed.append(f'line {line}: {text[0]} without escaped()')
        one = code[text.end():text.end() + 1] == '[' and 'symbol' in name or name and name.startswith('trk_sym')
        longest += ENTITY * (1 if one else fields[name] if name else 32)
    size = arguments[1]
    if size.startswith('sizeof'):
        buffer = size[7:-1]
        size = re.findall(r'char (?:\(&)?' + buffer + r'\)?\[(\d+)\]', source[:call.start()])[-1]
    if longest > int(size):
        failed.append(f'line {line}: a row of {longest} bytes in {size}')
# A page never gets a stored password or key, only whether there is one.
SECRETS = r'\bconfig\.(?:wifi_sta\[n\]\.)?(wifi_pass|wifi_ap_pass|bt_pin|wg_private_key|http_password|ppp_pin|mqtt_pass|msg_key)\b'
inputs = set()
for use in re.finditer(SECRETS, source):
    call = source[source.rindex('\n', 0, use.start()) + 1:source.index('\n', use.end())]
    if re.search(r'secretInput\([^,]+, ' + re.escape(use[0]) + r'(\[0\]| > 0), ', call):
        inputs.add(use[1])
    elif not re.match(r'\s*fw::web::takeSecret\(|\s*config\.bt_pin = ', call):
        failed.append(f'secret in: {call.strip()}')
assert len(inputs) == 8, inputs
print('\n'.join(failed) or f'Stored text is escaped, {rows} rows')
sys.exit(bool(failed))
