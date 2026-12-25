"""setup() makes every call of the order table of the architecture document before its users."""

from pathlib import Path
import re
import sys

document, main = (Path(argument).read_text() for argument in sys.argv[1:])
section = re.split(r"^### .*setup\(\).*\n", document, maxsplit=1, flags=re.M)[1].split("\n### ", 1)[0]
rows = [line.split("|")[1:3] for line in section.splitlines() if line.startswith("| `")]
assert rows, "the order table is empty"

setup = main.split("\nvoid setup()\n{\n", 1)[1].split("\n}\n", 1)[0]
setup = re.sub(r"//.*", "", setup)


def position(name):
    calls = [call.start() for call in re.finditer(rf"\b{name}\s*\(", setup)]
    assert len(calls) == 1, f"{name}: {len(calls)} calls in setup()"
    return calls[0]


pairs = 0
for needed, users in rows:
    for first in re.findall(r"`(\w+)`", needed):
        for user in re.findall(r"`(\w+)`", users):
            assert position(first) < position(user), f"setup() calls {user} before {first}"
            pairs += 1
print(f"boot_order: ok, {pairs} prerequisites")
