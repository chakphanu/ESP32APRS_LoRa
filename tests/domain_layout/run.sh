#!/bin/sh
set -eu
if [ "$#" -gt 1 ]; then
    echo "Usage: $0 [project-root]" >&2
    exit 2
fi
python3 - "${1:-$(dirname "$0")/../..}" <<'PY'
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
for name in ("src", "include", "tests"):
    if not (root / name).is_dir():
        sys.exit(f"Missing project directory: {root / name}")

implementation_include = re.compile(
    r'^[ \t]*#[ \t]*include(?:[ \t]|\\\n)*[<"][^>"\n]+\.(?:cpp|inc)[>"]',
    re.MULTILINE,
)
# Match literal project paths used by the test harnesses, including $root.
production_reference = re.compile(
    r'(?<![\w./-])(?:\.\.?/|\$root/|\$\{root\}/)*'
    r'(?:src|include)/[\w./-]+\.inc(?![\w.-])'
)

# ESP-IDF defines these two as macros and the host does not, so a function with such a name
# passes every host test and breaks every board.
sdk_macro = re.compile(r'\b(?:un)?likely[ \t]*\(')

# Our own files are snake_case, and a header ends in .h. These came with LibAPRS, or are fonts.
file_name = re.compile(r'[a-z0-9]+(?:_[a-z0-9]+)*')
foreign_names = {"AX25.cpp", "AX25.h", "CRC-CCIT.c", "CRC-CCIT.h", "FIFO.h", "HDLC.h", "KISS.cpp", "KISS.h",
                 "LibAPRS.cpp", "LibAPRSesp.h"}
bad_names = 0
own = [path for directory in ("src", "include", "lib/LibAPRS_LoRa") for path in (root / directory).rglob("*")
       if (path.is_dir() or path.suffix in (".c", ".cpp", ".h", ".hpp")) and path.name not in foreign_names
       and "Font" not in path.parts]
for path in sorted([*own, *(path for path in (root / "tests").iterdir() if path.is_dir())]):
    if path.name != "__pycache__" and (path.suffix == ".hpp" or not file_name.fullmatch(path.stem)):
        print(f"{path.relative_to(root)}: name is not snake_case or header is not .h")
        bad_names += 1

# A board is known by its profile. The other choices for a new device may ask for its name.
# The macro of a board has the name of its header, with more or less capitals.
board_names = {path.stem for path in (root / "include/board/profiles").glob("*.h")}
board_names |= {"bv5dj_board", "heltec_v3_gps", "heltec_htit_tracker", "buoy"}  # buoy: the role
assert {"buoy", "own_board", "t_beam_s3_1w"} <= board_names
board_condition = re.compile(r"^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b.*\b(?:" + "|".join(sorted(board_names)) + r")\b", re.I)
may_name_boards = {"include/board/profile.h", "include/core/features.h", "src/config/board_defaults.cpp"}
board_conditions = 0

inc_files = implementation_includes = stale_references = sdk_names = 0
for directory in ("src", "include", "lib/LibAPRS_LoRa"):
    for path in sorted((root / directory).rglob("*")):
        if path.suffix not in (".c", ".cpp", ".h", ".hpp"):
            continue
        relative = path.relative_to(root)
        names_boards = str(relative) in may_name_boards or relative.is_relative_to("include/board/profiles")
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if not names_boards and board_condition.match(line):
                print(f"{relative}:{number}: the name of a board, use its profile: {line.strip()}")
                board_conditions += 1
            if sdk_macro.search(line):
                print(f"{path.relative_to(root)}:{number}: a macro of ESP-IDF: {line.strip()}")
                sdk_names += 1
for directory in ("src", "include"):
    for path in sorted((root / directory).rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(root)
        if path.suffix == ".inc":
            print(f"{relative}: production .inc file")
            inc_files += 1
        content = path.read_text(encoding="utf-8", errors="replace")
        for match in implementation_include.finditer(content):
            line = content.count("\n", 0, match.start()) + 1
            print(f"{relative}:{line}: {match.group().strip()}")
            implementation_includes += 1

for path in sorted((root / "tests").rglob("*")):
    if not path.is_file():
        continue
    content = path.read_text(encoding="utf-8", errors="replace")
    for match in production_reference.finditer(content):
        line = content.count("\n", 0, match.start()) + 1
        print(f"{path.relative_to(root)}:{line}: stale reference {match.group()}")
        stale_references += 1

feature_conditions = 0
# A generic layer does not know a feature: a driver outside the bus is data to it.
for directory in ("src/bus", "include/bus"):
    for path in sorted((root / directory).rglob("*")):
        if path.is_file() and re.search(r'PPP|[Pp]pp(?![a-z])', path.read_text(encoding="utf-8", errors="replace")):
            print(f"{path.relative_to(root)}: the bus names the modem, see bus/uart.h ExternalUart")
            feature_conditions += 1

# The directions of docs/firmware/product-line.md. A file, a header or a macro that a list
# below does not have is a new way between two parts: change the code, or add it with a reason.
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / "tools"))
import product

catalog = product.load_catalog(root / "product/catalog.toml")
broken = 0


def fail(text):
    global broken
    print(text)
    broken += 1


sources = {path.relative_to(root).as_posix(): path.read_text(encoding="utf-8-sig", errors="replace")
           for directory in ("src", "include", "lib/LibAPRS_LoRa") for path in sorted((root / directory).rglob("*"))
           if path.suffix in (".c", ".cpp", ".h")}
include_line = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"]', re.MULTILINE)


def resolve(file, quote, name):
    beside = [Path(file).parent] if quote == '"' else []
    for folder in (*beside, Path("include"), Path("src"), Path("lib/LibAPRS_LoRa")):
        path = os.path.normpath(folder / name)
        if path in sources:
            return path
    return None


includes = [(file, name, resolve(file, quote, name))
            for file, content in sources.items() for quote, name in include_line.findall(content)]


def domain(path):
    parts = path.split("/")
    return parts[1] if len(parts) > 2 else ""


# A list of exceptions. An entry with a final slash is a folder. One that excuses nothing is an
# error too, so that no list allows more than the tree needs.
exceptions = {}


def excused(name, entries, path):
    used = exceptions.setdefault((name, entries), set())
    for entry in entries:
        if path == entry or entry.endswith("/") and path.startswith(entry):
            used.add(entry)
            return True
    return False


# The composition and lifecycle layer places the objects of the domains and runs their
# lifecycle, so it sees inside them. retained.cpp places what stays in RTC memory.
composition = ("src/main.cpp", "src/app/", "src/board/retained.cpp")
# Headers under src/ that another domain uses: what their owner, the folder, offers. A new
# one belongs in include/.
offered = ("src/app/firmware_update.h", "src/aprs/downlink.h", "src/commands/setting_commands.h",
           "src/config/factory_login.h", "src/config/normalize.h", "src/messaging/message_cipher.h",
           "src/messaging/message_text.h", "src/messaging/owner_acts.h", "src/messaging/signed_at.h",
           "src/radio/setup.h", "src/sensors/inputs.h", "src/settings/intervals.h", "src/settings/pins.h")
library_may_use = ("include/core/features.h", "include/core/fsm.h", "include/board/profile.h",
                   "include/radio/chips.h", "include/radio/rx_info.h")
# Who may see what a product has chosen.
generated = {"product_parts.h": "src/main.cpp", "sensor_drivers.h": "src/sensors/",
             "sensor_families.h": "src/sensors/"}
for file, name, target in includes:
    if name in generated and not file.startswith(generated[name]):
        fail(f"{file}: {name} tells what the product has, only {generated[name]} may ask")
    if target is None:
        continue
    if file.startswith("include/") and target.startswith("src/"):
        fail(f"{file}: a contract includes the implementation {target}")
    if file.startswith("include/core/") and not target.startswith("include/core/"):
        fail(f"{file}: core knows no domain, not {target}")
    if file.startswith("include/board/profiles/") and not (
            target.startswith("include/board/profiles/") or target == "include/board/profile_types.h"):
        fail(f"{file}: a profile has facts only, not {target}")
    if file.startswith("lib/") and not target.startswith("lib/") and not excused(
            "library_may_use", library_may_use, target):
        fail(f"{file}: the radio library includes no header of the application: {target}")
    if (file.startswith("src/") and target.startswith("src/") and domain(file) != domain(target)
            and not excused("composition", composition, file) and not excused("offered", offered, target)):
        fail(f"{file}: {target} is private to src/{domain(target)}/, use a contract of include/")

# The headers of a vendor library stand only in the sources of its part, which a product
# without the part does not build, and in the files named here. So no contract has a type of
# a vendor, and a part that is out leaves no header of it behind. By library of the catalog:
# the headers, the part, the other files.
vendor = {
    "PPP": (r"PPP\.h", "ppp", ()),
    "SD": (r"SD\.h", "sd", ()),
    "XPowersLib": (r"XPowers\w*\.h", ("axp2101", "axp152"), ("include/board/pmu.h",)),  # Under FW_HAS_AXP...
    "NimBLE-Arduino": (r"(NimBLE\w*|BluetoothSerial)\.h", "bluetooth", ("src/commands/bt_port.h",)),
    "NuS-NimBLE-Serial": (r"NuSerial\.hpp", "bluetooth", ("src/commands/bt_port.h",)),
    "PubSubClient": (r"PubSubClient\.h", "mqtt", ("src/network/mqtt_link.h",)),  # Under MQTT.
    "wireguard": (r"(wireguard|wireguardif|esp_wireguard)\.h", "vpn", ()),
    "ModbusMaster": (r"ModbusMaster\.h", "modbus", ()),
    "TinyGPSPlus": (r"TinyGPS\+\+\.h", (), ("src/gnss/", "src/storage/log.cpp")),
    "RadioLib": (r"RadioLib\.h", (), ("lib/LibAPRS_LoRa/",)),
    "Adafruit GFX": (r"Adafruit_(GFX\w*|I2CDevice|SSD1306)\.h", "display", ("src/display/",)),
    "Adafruit_ESP32_SH1106": (r"Adafruit_SH1106\.h", "display", ("src/display/",)),
    "Adafruit ST7735 and ST7789 Library": (r"Adafruit_ST77\w+\.h", "display", ("src/display/",)),
    "Adafruit NeoPixel": (r"Adafruit_NeoPixel\.h", (), ("src/board/led.cpp",)),  # Under FW_HAS_PIXELS.
    "Adafruit BME280 Library": (r"Adafruit_BME280\.h", "bme280", ()),
    "Adafruit BMP280 Library": (r"Adafruit_BMP280\.h", "bmp280", ()),
    "Adafruit CCS811 Library": (r"Adafruit_CCS811\.h", "ccs811", ()),
    "Adafruit Si7021 Library": (r"Adafruit_Si7021\.h", "si7021", ()),
    "Adafruit INA219": (r"Adafruit_INA219\.h", "ina219", ()),
    "MCP342x": (r"MCP342x\.h", "mcp342x", ()),
}
any_part = {"base64", "ArduinoJson"}  # Every product has them.
for part in catalog.parts:
    for library in [product.lib_name(lib.spec) for lib in part.libs] + [Path(d).name for d in part.lib_dirs]:
        if library not in vendor and library not in any_part:
            fail(f"product/catalog.toml: part {part.id}: no rule says who may include {library}")
part_sources = {part.id: part.sources for part in catalog.parts}
for library, (header, parts, others) in vendor.items():
    exceptions.setdefault((library, others), set())
    own = tuple(path for part in ([parts] if isinstance(parts, str) else parts) for path in part_sources[part])
    for file, name, _ in includes:
        if re.fullmatch(header, name.split("/")[-1]) and not (
                excused(library, others, file) or any(
                    file == path or path.endswith("/") and file.startswith(path) for path in own)):
            fail(f"{file}: <{name}> of {library} belongs to its part")

# A condition of the preprocessor on what a product or a board has stands only where hardware
# and libraries are adapted. Elsewhere ask include/core/features.h or call a contract.
macros = {define.split("=")[0] for part in catalog.parts for define in (*part.defines, *part.off_defines)}
macros.add("BOARD_HAS_PSRAM")
asks = re.compile(r"^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b(?:[^\n]|\\\n)*?\b(FW_HAS_\w+|FW_IS_\w+|"
                  + "|".join(sorted(macros)) + r")\b", re.MULTILINE)
may_ask = ("include/board/", "src/board/", "src/drivers/",
           # They turn a macro into a C++ value or an empty contract.
           "include/core/features.h", "include/display/present.h", "include/commands/bt.h",
           "include/network/modem.h", "include/network/mqtt.h", "include/network/ppp_uart.h",
           "include/storage/log.h",
           # Adapters of what a target may not have.
           "lib/LibAPRS_LoRa/radio_internal.h", "src/display/boot.cpp", "src/display/driver.h",
           "src/display/oled.cpp", "src/display/runtime.cpp", "src/network/mqtt_link.h",
           "src/network/name_servers.h", "src/network/ppp_control.h", "src/network/ppp_events.cpp", "src/network/ppp_events.h",
           "src/sensors/binding.cpp", "src/sensors/fan.cpp", "src/sensors/i2c/axp2101.cpp",
           # PSRAM that the core has not added to the heap at its start.
           "src/app/packet_storage.cpp")
for file, content in sources.items():
    for match in asks.finditer(content):
        if not excused("may_ask", may_ask, file):
            fail(f"{file}:{content.count(chr(10), 0, match.start()) + 1}: a condition on {match.group(1)}")

for (name, entries), used in exceptions.items():
    for entry in entries:
        if entry not in used:
            fail(f"tests/domain_layout: nothing needs the exception {entry} of {name} any more, remove it")

# These say what the device does, on any board: no macro of a board and no name of one.
portable = tuple(f"{top}/{name}/" for top in ("src", "include")
                 for name in ("aprs", "messaging", "position", "weather", "settings", "radio", "web", "network"))
board_token = re.compile(r"\b(FW_HAS_\w+|FW_IS_\w+|FW_BOARD\w*|"
                         + "|".join(sorted(board_names - {"buoy"})) + r")\b|board/profiles/", re.I)
comment = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)
for file, content in sources.items():
    if file.startswith(portable):
        for match in board_token.finditer(comment.sub("", content)):
            fail(f"{file}: a portable domain selects by board: {match.group()}")

# What the catalog names in a header is there. tests/product checks files and ports.
for part in catalog.parts:
    if not part.header:
        continue
    header = next((f"{top}/{part.header}" for top in ("src", "include") if f"{top}/{part.header}" in sources), None)
    content = comment.sub("", sources.get(header, ""))
    if part.kind == "sensor":
        name = part.symbol.split("::")[-1]
        if not re.search(rf"\bnamespace\s+(\w+::)*{name}\b|\b{name}\s*\(", content):
            fail(f"product/catalog.toml: part {part.id}: {part.header} declares no {part.symbol}")
    for _, function in part.hooks:
        if not re.search(rf"\bvoid\s+{function}\s*\(\s*\)", content):
            fail(f"product/catalog.toml: part {part.id}: {part.header} declares no void {function}()")


def generate(env, folder, seed, ini):
    done = subprocess.run([sys.executable, "-B", root / "tools/product.py", "generate", env, folder, *ini],
                          env={**os.environ, "PYTHONHASHSEED": seed}, capture_output=True, text=True)
    if done.returncode:
        sys.exit(done.stdout + done.stderr)
    return {path.name: path.read_bytes() for path in Path(folder).iterdir()}


# The same product gives the same bytes, and names no driver of a sensor that it leaves out.
reduced = root / "tests/product/reduced.ini"
for env, ini in (("NAWS4-ESP32S3", []), ("reduced_sensors", ["-c", reduced])):
    with tempfile.TemporaryDirectory() as first, tempfile.TemporaryDirectory() as second:
        made = generate(env, first, "1", ini)
        if made != generate(env, second, "2", ini):
            fail(f"env {env}: two runs of tools/product.py generate differ")
plan = product.plan_of(catalog, "reduced_sensors",
                       product.env_options(product.read_config(reduced, root), "reduced_sensors"), root)
drivers = set(include_line.findall(made["sensor_drivers.h"].decode()))
kept = {part.header for part in catalog.parts if plan.has(part.id)}
for part in catalog.parts:
    if part.kind == "sensor" and part.header not in kept and ('"', part.header) in drivers:
        fail(f"sensor_drivers.h of a product without {part.id} includes {part.header}")

print(f"Domain layout: {inc_files} production .inc files, "
      f"{implementation_includes} implementation includes, "
      f"{stale_references} stale test references, {sdk_names} names of ESP-IDF macros, {bad_names} bad file names, "
      f"{board_conditions} conditions with the name of a board, {broken} broken directions")
sys.exit(bool(inc_files or implementation_includes or stale_references or sdk_names or bad_names or board_conditions
              or feature_conditions or broken))
PY
