"""Writes visit(member, name) for each member of the settings, from the headers themselves.

A new member is so in the test without anybody thinking of it.
"""
import pathlib
import re
import sys

INCLUDE = pathlib.Path(__file__).parent / "../../include"
MEMBER = re.compile(r"(?:alignas\(\d+\)\s*)?([\w:]+)\s+(\w+)((?:\[\w+\])*)\s*(?:=[^;]*)?;$")

for header, start, end, name in (("config.h", "typedef struct wifi_struct", "} wifiSTA;", "wifiSTA"),
                                 ("config.h", "struct RadioConfig", "\n};", "RadioConfig"),
                                 ("sensor.h", None, None, "SensorInfo"),
                                 ("config.h", "typedef struct Config_Struct", "} Configuration;", "Configuration")):
    source = re.sub(r"//[^\n]*|/\*.*?\*/", "", (INCLUDE / header).read_text(), flags=re.S)
    if start is None:
        body = re.search(r"struct \w*\s*\{([^{}]*)\}\s*SensorInfo;|struct SensorInfo\s*\{([^{}]*)\}", source)
        body = body.group(1) or body.group(2)
    else:
        body = source.split(start, 1)[1].split(end, 1)[0].split("{", 1)[1]
    print(f"template <class F> void members({name} &in, F visit)\n{{")
    for line in map(str.strip, body.splitlines()):
        if line.startswith("#"):
            if not line.startswith("#define"):
                print(line)
        elif line:
            member = MEMBER.match(line)
            if not member:
                sys.exit(f"{header}: what is \"{line}\"?")
            print(f'    visit(in.{member[2]}, "{member[2]}");')
    print("}")
