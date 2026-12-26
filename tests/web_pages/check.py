"""Rules for the pages in web/ that a browser would not report."""
from pathlib import Path
import re

web = Path("../../web")
modules = {p.name: p.read_text(encoding="ascii") for p in web.glob("*.js") if not re.fullmatch(r"help\.(?!en\.)[\w-]+\.js", p.name)}
texts, helps = modules.pop("text.js"), modules.pop("help.en.js")
code = "\n".join(modules.values())
app = modules["app.js"]

# Text from the air reaches the page only through text nodes.
for unsafe in ("innerHTML", "outerHTML", "insertAdjacentHTML", "document.write", "eval(", "new Function", "srcdoc",
               "createContextualFragment", "DOMParser"):
    assert unsafe not in code, unsafe

# The pages work without the Internet. A link that the user follows is fine.
# The free VPN service is asked only when the user wants it.
# The pictures and the pages of the stations are on the site of the author.
# The name of the SVG elements looks like an address, and nothing asks for it.
linked = {"http://www.w3.org/", "http://aprs.nakhonthai.net/", "http://aprs.nakhonthai.net", "https://www.openstreetmap.org/", "http://hs1.hs5tqa.ampr.org", "http://vpn.nakhonthai.net", ".hs5tqa.ampr.org",
          "http://fw.nakhonthai.net/", "https://github.com/"}
for name, content in [*modules.items(), ("app.html", (web / "app.html").read_text()), ("app.css", (web / "app.css").read_text())]:
    for address in re.findall(r"(?:https?:)?//[\w.-]+\.\w+/?", content):
        assert address in linked, (name, address)

# Every explanation is in help.en.js, and none is left over. The tables come after the texts.
plain, tables = re.split(r"\n(?=  // Why)", helps, maxsplit=1)
told = set(re.findall(r'\b(\w+): "', plain)) | set(re.findall(r"^  (\w+): \{", tables, re.M))
shown = set(re.findall(r"(?<!/)\bhelp\.(\w+)", code))
assert told == shown, told ^ shown
# Every name is in text.js, and none is left over.
defined = set(re.findall(r"\b(\w+): [\"\[]", texts.split("// The columns of the heard")[0]))
used = set(re.findall(r"(?<!/)\btext\.(\w+)", code))

# Each problem of the device has a code of its own beside its words. Only the login writes
# its answer by hand, and the signed commands have their words on the page alone.
device = {p.name: p.read_text(encoding="utf-8", errors="replace") for p in Path("../../src/web").iterdir() if p.suffix in (".cpp", ".h")}
named = re.findall(r'(?:\{|sendDone\(request, )"([a-z_]+)", (?:"([A-Z](?:[^"\\]|\\.)*)"|(Update\.errorString\(\)))\s*[})]', "\n".join(device.values()))
problems = {code: words or error for code, words, error in named}
assert len(set(named)) == len(problems) >= 45, [n for n in set(named) if [m[0] for m in set(named)].count(n[0]) > 1]
# The buffer of sendProblem() and sendDone() has 256 bytes.
assert all(len(code + words) < 256 - len('{"error":"","code":""}') for code, words in problems.items())
assert [name for name, source in device.items() if '\\"error\\"' in source] == ["login.cpp"]
assert len(re.findall(r"\bProblem\{\"|\bsendProblem\(request, \d+, \{", "\n".join(device.values()))) <= len(named)

# The explanations in another language have every key of the English ones and every code of the device, and
# no other. The places for values and the numbers are the same.
def explanations(source):
    found, table = {}, ""
    for line in source.splitlines():
        if start := re.match(r"  (\w+): \{$", line):
            table = start[1] + "."
        elif line == "  },":
            table = ""
        elif not line.lstrip().startswith("//"):
            found |= {table + key: words for key, words in re.findall(r'(?:\b|")([\w-]+)"?: "((?:[^"\\]|\\.)*)"', line)}
    return found
english = explanations(helps)
wanted = {"problems." + code: words for code, words in problems.items()} | {"problems.login_wait": "{seconds}"} | english
wanted["problems.update_failed"] = "{error}"
# Each language of the list has its file, and each file is in the list. The device stores the code.
languages = re.findall(r'(\w+): "', re.search(r"const languages = \{(.*?)\};", modules["help.js"])[1])
assert languages[0] == "en" and set(languages) == {p.name.split(".")[1] for p in web.glob("help.*.js")}, languages
assert all(len(code) < int(re.search(r"char web_language\[(\d+)\]", Path("../../include/config.h").read_text(encoding="utf-8"))[1]) for code in languages)
letters = {"th": "[\u0e01-\u0e2e]"}
for language in languages[1:]:
    name = "help.%s.js" % language
    own = explanations((web / name).read_text(encoding="utf-8"))
    assert set(own) == set(wanted), "%s misses %s, left over are %s" % (name, sorted(set(wanted) - set(own)), sorted(set(own) - set(wanted)))
    for key, words in own.items():
        assert re.search(letters.get(language, "."), words), (name, key, "is not translated")
        assert sorted(re.findall(r"\{\w+\}", words)) == sorted(re.findall(r"\{\w+\}", wanted[key])), (name, key, "has other places")
        numbers = set(re.findall(r"\d+(?:\.\d+)?", wanted[key])) - set(re.findall(r"\d+(?:\.\d+)?", words))
        assert not numbers, (name, key, "lost the numbers", numbers)

# A sentence with places for values gets them.
for key in re.findall(r'\b(\w+): "[^"]*\{\w+\}', plain):
    uses = re.findall(r"(.{7})\bhelp\." + key + r"\b", code)
    assert uses and all(re.search(r"(fill|pieces|\? help\.\w+ : )\(?$", before) for before in uses) or key in ("reachOwn", "reachJoined"), (key, uses)

# Every setting has a label, every issue its words, and none is left over.
schema = "\n".join(p.read_text(encoding="ascii") for p in Path("../../src/settings").glob("*.cpp"))
table = {name: set(re.findall(r"\b(\w+): \"", body))
         for name, body in re.findall(r"export const (\w+) = \{(.*?)\};", texts, re.S) + re.findall(r"^  (\w+): \{(.*?)^  \}", tables, re.S | re.M)}
settings = set(re.findall(r'^    \{"(\w+)", (?:nullptr|"[^"]+"), Kind::', schema, re.M))
fields = set(re.findall(r'"(\w+)"', re.search(r"sourceKeys\[\] = \{(.*?)\};", schema, re.S)[1]))
assert len(settings) > 20 and len(fields) == 26 and not settings & fields
settings |= fields
assert table["weatherUnits"] == fields
# The units are those of the sensors. A percentage stands without what it is of.
quantities = Path("../../include/sensors/quantity.h").read_text(encoding="ascii")
unit = {name: value.encode("ascii").decode("unicode_escape").encode("latin-1").decode("utf-8")
        for name, value in re.findall(r'case Unit::(\w+): return "(.*?)";', quantities)}
shown = {key: value.encode("ascii").decode("unicode_escape")
         for key, value in re.findall(r'(\w+): "(.*?)"', re.search(r"weatherUnits = \{(.*?)\};", texts, re.S)[1])}
quantity = {"Degree": "wind_dir", "KilometrePerHour": "wind_speed wind_gust", "Celsius": "temperature soil_temp water_temp",
            "Millimetre": "rain rain_24h rain_midnight snow water_level", "RelativeHumidity": "humidity", "VolumePercent": "soil_moisture",
            "Hectopascal": "pressure", "WattPerM2": "luminosity", "Ppm": "water_tds co2", "MicrogramPerM3": "pm25 pm10 ch2o tvoc",
            "None": "uv", "Decibel": "sound", "Volt": "battery_volt solar_volt", "Ampere": "battery_current"}
assert shown == {key: re.sub("^%.*", "%", unit[name]) for name, keys in quantity.items() for key in keys.split()}
assert table["labels"] == settings and table["settings"] <= settings, table["labels"] ^ settings
names = re.search(r"issueNames\[\] = \{\"\", (.*?)\};", schema, re.S)[1]
assert table["issues"] == set(re.findall(r'"(\w+)"', names))
# So have the words for what uses a thing that is off.
users = re.findall(r'"(\w+)"', "".join(re.findall(r"return (.*?);", Path("../../src/web/used_anyway.cpp").read_text(encoding="ascii"), re.S)))
assert set(users) == set(re.findall(r'(\w+): "', re.search(r"usedBy: \{(.*?)\n  \}", tables, re.S)[1])), users
# The words for the numbers of an option, which the firmware only counts.
choices = {name: len(re.findall(r'"[^"]*"', body))
           for name, body in re.findall(r"^  (\w+): \[(.*?)\]", texts.split("export const choices")[1], re.M | re.S)}
sensor = Path("../../include/sensor.h").read_text(encoding="utf-8")
paths = re.search(r"#define PATH_LEN (\d+)", Path("../../include/webservice.h").read_text(encoding="utf-8", errors="replace"))[1]
ports = [int(n) for n in re.findall(r"^#define PORT_\w+\s+(\d+)", sensor, re.M)]
types = [int(n) for n in re.findall(r"^#define SENSOR_(?!NAME_NUM|PORT_NUM)\w+\s+(\d+)", sensor, re.M)]
assert ports == list(range(len(ports))) and types == list(range(len(types)))
assert choices == {"counter": 11, "state": 9, "bt_mode": 4, "level": 4, "power_mode": 3, "use_gnss": 2, "active_high": 2, "power_high": 2, "reset_high": 2, "uart": 4, "uart_or_usb": 5, "gnss_port": 5, "modem_uart": 3, "protocol": 4, "mice_type": 9, "path": int(paths), "type": len(types), "input": len(ports)}, choices
groups = set(re.findall(r'^    \{"(\w+)", \w+Group, ', Path("../../src/config/groups.cpp").read_text(encoding="ascii"), re.M))
for group, key in re.findall(r'"(\w+)\.(\w+)": "', texts):
    assert group in groups and key in settings, (group, key)
entries = re.findall(r'"(\w+)"', re.search(r"const pages = \[(.*?)\];", app, re.S)[1])
inside = dict(re.findall(r'(\w+): "(\w+)"', re.search(r"const inside = \{(.*?)\};", app)[1]))
assert set(inside.values()) <= set(entries) and not set(inside) & set(entries)
# The names and the order that users know from the old pages.
words = dict(re.findall(r'(\w+): "([^"]*)"', texts.split("export const")[1]))
assert [words[name] for name in entries] == ["DashBoard", "Radio", "IGATE", "DIGI", "TRACKER", "WX", "TLM", "SENSOR", "VPN", "MQTT",
                                             "MSG", "WiFi", "MOD", "System", "Logging", "Memory", "File", "About"]
assert used | set(entries) | set(inside) == defined, (used | set(entries) | set(inside)) ^ defined

for name in (*entries, *inside):
    assert name + ".js" in modules, name
own = re.search(r"IPAddress ap_ip\((.*?)\);", Path("../../src/network/wifi.cpp").read_text(encoding="utf-8", errors="replace"))[1]
assert '"%s"' % own.replace(", ", ".") in modules["reach.js"], own
# A sheet names its settings by group and key.
for key in re.findall(r'"(?:igate|igate_beacon|server|weather|transmit)\.(\w+)"', code):
    assert key in settings, key
for file in re.findall(r'from "\./([\w.]+)"', code) + re.findall(r'import\("\./([\w.]+)"\)', code) + re.findall(r'(?:src|href)="/([\w.]+)"', (web / "app.html").read_text()):
    assert (web / file).is_file(), file
# The browser refuses what the policy does not name. A link needs no entry.
policy = {name: set(rest) for name, *rest in (part.split() for part in re.search(r'Security-Policy" content="(.*?)"', (web / "app.html").read_text())[1].split(";"))}
outside = {name: re.match(r"https?://[^/]+", address)[0] for name, address in re.findall(r'const (\w+) = "(https?://[^"]+)"', code)}
fetched = re.findall(r"\bfetch\(([^,)]+)", code)
pictures = re.findall(r"\bsrc\b(?: =|:) ([^;,]+)", code)
assert '"/api/v1/" + path' in fetched and all(a in outside or a.startswith('"/') for a in fetched), fetched
assert pictures and all(a == "src" or re.match(r"`\$\{(\w+)\}", a)[1] in outside for a in pictures), pictures
assert policy["default-src"] == {"'self'"} and set(policy) == {"default-src", "connect-src", "img-src"}, policy
assert policy["connect-src"] == {"'self'", "ws:"} | {outside[a] for a in fetched if a in outside}, policy
assert policy["img-src"] == {"'self'", "data:"} | {outside[a[3:a.index("}")]] for a in pictures if a != "src"}, policy
print("Web page rules passed, %d tabs" % len(entries))
