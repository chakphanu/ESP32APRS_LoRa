"""Compare the limits that the device gives for its settings with limits.txt.

limits.txt is read by a person line by line: the tables in src/settings are not its source.
One line for each setting, "off" with all values zero and "on" where that differs:
  group.key  LOWEST..HIGHEST [/STEP] | OPTION OPTION=LABEL | flag | text LONGEST [needed]
"""
import json
import sys


def words(field):
    if "options" in field:
        what = " ".join("%.7g" % value + ("=" + label[0] if label else "") for value, *label in field["options"])
    elif "min" in field:
        what = "%.7g..%.7g" % (field["min"], field["max"]) + (" /%d" % field["step"] if "step" in field else "")
    elif "max" in field:
        what = "text %d" % field["max"] + (" needed" if field.get("needed") else "")
    else:
        what = "flag"
    unit = field.get("unit")
    return what + (" " + unit.encode("ascii", "backslashreplace").decode() if unit else "") + ("" if field.get("active", True) else " unused") + (" hex" if field.get("hex") else "")


lines = {}
answers = open(sys.argv[1], encoding="utf-8").read().splitlines()
for head, answer in zip(answers[::2], answers[1::2]):
    state, group = head.split()
    for field in json.loads(answer)["fields"]:
        lines.setdefault(group + "." + field["key"], {})[state] = words(field)
now = ["%s  %s" % (name, of["off"]) + ("" if of["on"] == of["off"] else "  on: " + of["on"]) for name, of in lines.items()]
if len(sys.argv) > 2:
    print("\n".join(now))
    sys.exit()
known = [line.rstrip("\n") for line in open("limits.txt", encoding="ascii") if line[0] != "#"]
assert sorted(now) == sorted(known), "\n".join(["Not as in limits.txt:"] + ["now  " + line for line in now if line not in known] + ["then " + line for line in known if line not in now])
print("%d limits as in limits.txt" % len(now))
