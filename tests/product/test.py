"""Every env resolves to what this list says, and a bad product says why."""
import ast
import dataclasses
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import product

CATALOG = product.load_catalog(ROOT / "product/catalog.toml")

# Short names of what only some products take.
LIBS = {
    "ppp": "symlink://lib_extra/PPP",
    "mqtt": "knolleary/PubSubClient@^2.8",
    "nimble": "h2zero/NimBLE-Arduino@2.6.0",
    "sh1106": "aki237/Adafruit_ESP32_SH1106 @ ^1.0.2",
    "st7735": "adafruit/Adafruit ST7735 and ST7789 Library@^1.10.4",
    "pixel": "adafruit/Adafruit NeoPixel@^1.11.0",
}
DIRS = {"nus": "./lib_extra/NuS-NimBLE-Serial", "xpowers": "./lib_extra/XPowersLib"}
# Every product has these.
COMMON = {"densaugeo/base64@^1.2.1", "bblanchon/ArduinoJson@^7.2.1", "mikalhart/TinyGPSPlus@^1.0.2",
          "4-20ma/ModbusMaster@^2.0.1", "adafruit/Adafruit BME280 Library@^2.2.4",
          "adafruit/Adafruit BMP280 Library@^2.6.8", "adafruit/Adafruit CCS811 Library@^1.1.3",
          "adafruit/Adafruit Si7021 Library@^1.5.3", "adafruit/Adafruit INA219 @ ^1.2.3",
          "stevemarple/MCP342x @ ^1.0.4"}

# By env: the file name of the firmware (None: the env name), the macros besides FW_BOARD,
# the features and drivers that are in, the libraries and the library folders besides those of all.
OLED = "vpn display oled ssd1306"
SH1106 = "vpn log bluetooth ppp display oled sh1106"
EXPECTED = {
    "lora-tracker": ("LoRaTracker", "PPPOS", "vpn ppp pixels", "ppp pixel", ""),
    "ht-ct62": ("HTCT62", "PPPOS", "vpn ppp", "ppp", ""),
    "ht-ct62-buoy": ("HTCT62_BUOY", "PPPOS BUOY", "vpn ppp buoy", "ppp", ""),
    "esp32c3-mini": ("ESP32C3mini", "OLED SSD1306_72x40", "vpn display oled ssd1306_72x40", "", ""),
    "esp32_c6_devkit": (None, "LOG_FILE OLED SH1106", "vpn log display oled sh1106", "sh1106", ""),
    "ttgo-t1": (None, "", "vpn", "", ""),
    "ttgo-lora32-v1": ("TTGO_LoRa32V1", "OLED", OLED, "", ""),
    "ttgo-lora32-v1_6": ("TTGO_LoRa32_V16", "OLED", OLED, "", ""),
    "ttgo-lora32-v21": ("TTGO_LORA32_V21", "OLED", OLED, "", ""),
    "ttgo-t-beam-v1_2": ("TTGO_TBeam_V12", "OLED", OLED + " axp2101", "", "xpowers"),
    "ESP32_DIY_LoRa_GPS": (None, "OLED", OLED, "", ""),
    "ttgo-lora32-v1_8MB": (None, "LOG_FILE OLED BLUETOOTH PPPOS", "vpn log bluetooth ppp display oled ssd1306",
                           "ppp_none nimble", "nus"),
    "esp32-sh1106_8MB": ("ESP32SH1106_8B", "LOG_FILE OLED SH1106 BLUETOOTH PPPOS", SH1106, "sh1106 nimble", "nus"),
    "t_beam_s3_supreme": ("TBEAM_S3_SUPREME", "LOG_FILE OLED SH1106 BLUETOOTH PPPOS", SH1106 + " axp2101",
                          "sh1106 nimble", "nus xpowers"),
    "t_beam_s3_bpf": ("TBEAM_S3_BPF", "LOG_FILE OLED SH1106 BLUETOOTH PPPOS", SH1106 + " axp2101",
                      "sh1106 nimble", "nus xpowers"),
    "t_beam_s3_1w": ("TBEAM_S3_1W", "LOG_FILE OLED SH1106 BLUETOOTH PPPOS", SH1106 + " fan", "sh1106 nimble", "nus"),
    "heltec_V3_GPS": ("HELTEC_LoRa32_V3", "LOG_FILE OLED BLUETOOTH PPPOS", "vpn log bluetooth ppp display oled ssd1306",
                      "nimble", "nus"),
    "heltec_htit_tracker": ("HTITTracker", "LOG_FILE ST7735_160x80 BLUETOOTH PPPOS",
                            "vpn log bluetooth ppp display st7735", "st7735 nimble", "nus"),
    "aprs-lora-ht": ("LoRaHT", "LOG_FILE OLED SH1106 BLUETOOTH PPPOS", SH1106 + " pixels ip5306 encoder",
                     "sh1106 nimble pixel", "nus"),
    "aprs-lora-dongle": ("LoRaDongle", "LOG_FILE ST7735_160x80 BLUETOOTH PPPOS",
                         "vpn log bluetooth ppp display st7735 pixels", "st7735 nimble pixel", "nus"),
    "BV5DJ-board": (None, "OLED SDCARD", OLED + " sd pixels", "pixel", ""),
    "NAWS4-ESP32S3": ("NAWS4", "LOG_FILE RF2 PPPOS MQTT MQTT_MAX_PACKET_SIZE=512 SYSLOG",
                      "vpn log ppp mqtt syslog rf2 pcf85063 axp152", "mqtt", "xpowers"),
}

# Libraries that platformio.ini has listed once and no code includes.
UNUSED = {
    "adafruit/Adafruit ADS1X15 @ ^2.6.0": ("Adafruit_ADS1X15.h", "Adafruit_ADS1015.h"),
    "adafruit/Adafruit AHTX0 @ ^2.0.5": ("Adafruit_AHTX0.h",),
    "plerup/EspSoftwareSerial@8.1.0": ("SoftwareSerial.h",),
    "sensirion/arduino-sht@^1.2.5": ("SHTSensor.h", "arduino-sht.h"),
    "milesburton/DallasTemperature@^3.11.0": ("DallasTemperature.h",),
}

# Files that a build has only with one of these macros or parts.
ONLY_WITH = {
    ("OLED", "ST7735_160x80"): "display/compass display/fonts display/popup display/queue display/screens/ "
                               "display/warning",
    ("OLED",): "display/oled",
    ("ST7735_160x80",): "display/st7735",
    ("vpn",): "network/wireguard_vpn",
    ("BLUETOOTH",): "commands/bt",
    ("LOG_FILE",): "storage/log storage/log_format storage/log_ring storage/log_store commands/log_commands web/log_page",
    ("MQTT",): "network/mqtt settings/mqtt",
    ("SYSLOG",): "app/log_lines network/syslog network/syslog_format settings/syslog web/api_log",
    ("PPPOS",): "network/ppp network/ppp_link network/ppp_events network/name_servers",
    ("SDCARD",): "storage/sd storage/card_volume",
    ("RF2",): "lib/LibAPRS_LoRa/radio_rf2.cpp",
    ("pcf85063",): "drivers/pcf85063",
    ("axp2101",): "sensors/i2c/axp2101 board/axp2101",
    ("axp152",): "board/axp152",
    ("ip5306",): "drivers/ip5306",
    ("encoder",): "app/encoder",
    ("fan",): "sensors/fan",
}


# What a part adds at the stages of setup() and loop(). Another stage is empty.
STAGES = {
    "startStorage": {"sd": "initSdCard"},
    "restoreClock": {"pcf85063": "restoreRtcClock"},
    "serviceScreen": {"display": "serviceDisplay"},
    "serviceStorage": {"sd": "serviceSdCard"},
}


def check_stages(plan):
    text = product.parts_header(CATALOG, plan)
    assert tuple(STAGES) == product.STAGES
    for stage, parts in STAGES.items():
        calls = "".join(f" ::{call}();" for part, call in parts.items() if plan.has(part))
        assert f"inline void {stage}() {{{calls}{' ' if calls else ''}}}\n" in text, (plan.env, stage, text)
    # A part that is out leaves no header behind.
    included = set(re.findall(r'^#include "(.*)"$', text, re.M))
    assert included == {CATALOG.part(part).header for parts in STAGES.values() for part in parts if plan.has(part)}


def plan_of(env, **options):
    """A plan for options given here, on the old core unless they say otherwise."""
    return product.plan_of(CATALOG, env, {"custom_board": "own_board", "platform": "x/53.03.13/y", **options})


def sensors_of(plan):
    return [part.id for part in CATALOG.parts if part.kind == "sensor" and plan.has(part.id)]


def check_shipping(config):
    envs = product.envs_of(config)
    assert set(envs) == set(EXPECTED), f"envs without a row in this test: {set(envs) ^ set(EXPECTED)}"
    every_sensor = [part.id for part in CATALOG.parts if part.kind == "sensor"]
    for env in envs:
        name, flags, parts, libs, folders = EXPECTED[env]
        options = product.env_options(config, env)
        plan = product.plan_of(CATALOG, env, options)
        flags, parts = set(flags.split()), set(parts.split())
        legacy = "/53.03.13/" in options["platform"]
        # "ppp_none": the later core brings PPP, so no library stands for it.
        libs = {LIBS[word] for word in libs.split() if word != "ppp_none"}

        assert plan.firmware_name == (name or env) and plan.shipping, (env, plan.firmware_name)
        assert set(plan.defines) == flags | {f"FW_BOARD={plan.board}"}, (env, plan.defines)
        optional = {part.id for part in CATALOG.parts if part.kind not in ("base", "sensor")}
        assert {part for part in optional if plan.has(part)} == parts, (env, plan.parts)
        assert set(plan.libs) == COMMON | libs, (env, set(plan.libs) ^ (COMMON | libs))
        assert set(plan.lib_dirs) == {DIRS[word] for word in folders.split()}, (env, plan.lib_dirs)
        assert LIBS["ppp"] not in plan.libs or legacy, env

        # What the product does not take is kept from the library finder. The later core
        # brings its own PPP under the name of the patched one.
        ignored = {product.lib_name(spec) for word, spec in LIBS.items() if spec not in libs}
        if "PPPOS" in flags:
            ignored.discard("PPP")
        if "ST7735_160x80" in flags:
            ignored.add("SD")
        assert set(plan.lib_ignore) == ignored, (env, set(plan.lib_ignore) ^ ignored)
        assert plan.other_links == (("PPP",) if "PPPOS" in flags and not legacy else ()), env

        excluded = set()
        for wanted, files in ONLY_WITH.items():
            if not (flags | parts).intersection(wanted):
                excluded |= {file if file.endswith(".cpp") else
                             f"src/{file}" if file.endswith("/") else f"src/{file}.cpp" for file in files.split()}
        assert set(plan.excluded) == excluded, (env, set(plan.excluded) ^ excluded)
        assert not set(plan.sources) & set(plan.excluded)
        check_stages(plan)
        assert plan.wraps == (("log_printf",) if "SYSLOG" in flags else ()), (env, plan.wraps)

        assert sensors_of(plan) == every_sensor, env

        # The plan owns the libraries. A list in the ini would be a second one. SPI of the framework
        # is there because PlatformIO 6.2 removes the libraries of an env with an empty list.
        assert options["lib_deps"] == "SPI", (env, options["lib_deps"])
        for option in ("lib_extra_dirs", "lib_ignore"):
            assert option not in options, (env, option)


def check_unused():
    sources = [path for folder in ("src", "include", "lib", "lib_extra")
               for path in (ROOT / folder).rglob("*")
               if path.suffix in (".c", ".cpp", ".h", ".hpp") and "examples" not in path.parts]
    included = set()
    for path in sources:
        text = path.read_text(errors="replace")
        included |= set(re.findall(r'^[ \t]*#[ \t]*include[ \t]*[<"](?:[^>"\n]*/)?([^>"/\n]+)[>"]', text, re.M))
    for spec, headers in UNUSED.items():
        assert not included & set(headers), f"{spec} is included: the catalog needs it"


def check_reduced():
    config = product.read_config(ROOT / "tests/product/reduced.ini")
    plan = product.plan_of(CATALOG, "reduced_sensors", product.env_options(config, "reduced_sensors"))
    assert plan.firmware_name == "REDUCED_SENSORS" and not plan.shipping
    assert sensors_of(plan) == ["bme280"]
    assert "src/sensors/i2c/bme280.cpp" in plan.sources
    for gone in ("i2c/ccs811", "i2c/bmp280", "i2c/sht", "modbus", "modbus/pzem", "adc"):
        assert f"src/sensors/{gone}.cpp" in plan.excluded, gone
    assert any("BME280" in spec for spec in plan.libs)
    for gone in ("CCS811", "BMP280", "Si7021", "INA219", "MCP342x", "ModbusMaster"):
        assert not any(gone in spec for spec in plan.libs), gone
        assert any(gone in name for name in plan.lib_ignore), gone
    # The rest is the product that it extends.
    assert plan.defines == ("FW_BOARD=ttgo_lora32_v1", "OLED") and plan.has("wifi") and plan.has("vpn")


def check_choices():
    # A required part comes along, and says through which.
    plan = plan_of("e", custom_features="nv3022b3", custom_sensors="m701")
    chains = dict(plan.parts)
    assert chains["display"] == ("nv3022b3 (custom_features)", "st7735", "display")
    assert chains["modbus"] == ("m701 (custom_sensors)", "modbus")
    assert plan.defines == ("FW_BOARD=own_board", "ST7735_160x80", "NV3022B3")
    # Two uplinks beside each other, and a default taken out.
    assert plan_of("e", custom_features="ppp").has("wifi")
    plan = plan_of("e", custom_features="-vpn")
    assert not plan.has("vpn") and plan.defines == ("FW_BOARD=own_board", "NO_WIREGUARD")
    # The patched PPP library is for the old core only.
    old, new = plan_of("e", custom_features="ppp"), plan_of("e", custom_features="ppp", platform="x/55.03.313/y")
    assert LIBS["ppp"] in old.libs and LIBS["ppp"] not in new.libs
    assert "PPP" not in old.lib_ignore + new.lib_ignore and new.other_links == ("PPP",)
    assert "PPP" in plan_of("e").lib_ignore and "NimBLE-Arduino" in plan_of("e").lib_ignore
    assert sensors_of(plan_of("e", custom_sensors="none")) == []
    plan = plan_of("e", custom_sensors="all -ccs811")
    assert not plan.has("ccs811") and plan.has("bme280")


def check_compositions(config):
    """One board profile serves several products."""
    def of(env):
        return product.plan_of(CATALOG, env, product.env_options(config, env))

    for plain, other, added in (("ht-ct62", "ht-ct62-buoy", {"buoy"}),
                                ("ttgo-lora32-v1", "ttgo-lora32-v1_8MB", {"ppp", "log", "bluetooth"})):
        first, second = of(plain), of(other)
        assert first.board == second.board and product.board_macros(ROOT, first.board) is not None
        parts = lambda plan: {name for name, _ in plan.parts}
        assert parts(second) - parts(first) == added and parts(first) <= parts(second), (plain, other)


def fails(call, *texts, error=product.ProductError):
    try:
        call()
    except error as caught:
        for text in texts:
            assert text in str(caught), f"{text!r} is not in: {caught}"
    else:
        raise AssertionError(f"no error: {texts}")


def check_bad_products():
    bad = [
        (dict(custom_features="wlan"), "unknown feature"),
        (dict(custom_features="bme280"), "custom_sensors"),
        (dict(custom_features="wifi"), "every product has it"),
        (dict(custom_features="-wifi"), "only a default feature"),
        (dict(custom_features="-ppp"), "only a default feature"),
        (dict(custom_features="axp2101"), "board profile owns it", "FW_HAS_AXP2101"),
        (dict(custom_features="pixels"), "board profile owns it", "FW_HAS_PIXELS"),
        (dict(custom_features="pcf85063"), "board profile owns it", "FW_HAS_PCF85063"),
        (dict(custom_sensors="bme680"), "unknown sensor"),
        (dict(custom_sensors="ppp"), "unknown sensor"),
        (dict(custom_sensors="-bme280"), "start with all"),
        (dict(custom_sensors="all -modbus"), "m701 (custom_sensors) -> modbus", "removes modbus"),
        (dict(custom_features="sh1106 ssd1306"), "only one 'panel'", "ssd1306 (custom_features) and sh1106"),
        (dict(custom_features="st7735 sd"), "st7735 (custom_features) conflicts with sd (custom_features)"),
        (dict(custom_features="oled"), "oled (custom_features) -> display", "needs 'panel'", "sh1106"),
        (dict(custom_board="nobody"), "env e: no board profile"),
        (dict(custom_board="buoy_carrier"), "env e:", "not the profile of a board"),
        (dict(custom_board="../profile"), "env e: no board profile"),
        (dict(custom_board="own_board", custom_feature="mqtt"), "env e:", "custom_feature", "custom_features?"),
        (dict(custom_board="own_board", custom_sensor="bme280"), "env e:", "custom_sensor", "custom_sensors?"),
        (dict(custom_board="", custom_boards="ht_ct62"), "env e:", "custom_boards", "custom_board?"),
        (dict(custom_board="own_board", custom_firmwarename="x"), "env e:", "custom_firmware_name?"),
        (dict(custom_board="own_board", custom_shiping="no"), "env e:", "custom_shipping?"),
        (dict(custom_board="", build_src_flags="-DPPPOS"), "env e:", "-DPPPOS (use custom_features = ppp)"),
        (dict(custom_board="", build_src_flags="-DFW_BOARD=ht_ct62"), "env e:", "custom_board = ht_ct62"),
        (dict(custom_board=""), "env e: custom_board is not set"),
        (dict(custom_board="", build_flags="-Os\n-DFW_BOARD=ht_ct62"), "env e:", "custom_board = ht_ct62"),
        (dict(custom_board="", build_flags="-DPPPOS"), "env e:", "-DPPPOS (use custom_features = ppp)"),
        (dict(custom_board="", build_flags="-D NO_WIREGUARD"), "custom_features = -vpn"),
        (dict(custom_board="", build_flags="-DOLED -DMQTT_MAX_PACKET_SIZE=512"),
         "ssd1306 or ssd1306_72x40 or sh1106", "-DMQTT_MAX_PACKET_SIZE (use custom_features = mqtt)"),
        (dict(custom_board="", custom_shipping="never"), "env e: custom_shipping is yes or no"),
        (dict(custom_board="", build_flags="-DSTRIP_PIN=1"), "env e:", "-DSTRIP_PIN", "pixels and FW_HAS_PIXELS"),
        (dict(custom_board="", build_flags="-DPCF85063"), "-DPCF85063", "FW_HAS_PCF85063"),
        (dict(custom_board="", build_flags="-Os '-DPPPOS'"), "env e:", "-DPPPOS (use custom_features = ppp)"),
        (dict(custom_board="", build_flags='"-D NO_WIREGUARD"'), "custom_features = -vpn"),
        (dict(custom_board="", build_flags="-D'FW_BOARD=ht_ct62'"), "custom_board = ht_ct62"),
        (dict(custom_board="", build_flags="-DFW_HAS_PIXELS=1"), "env e:", "-DFW_HAS_PIXELS", "the board profile"),
        (dict(custom_board="", build_flags="'-DOPEN"), "env e:", "a quote that does not end"),
        (dict(platform="x/54.03.21/y"), "env e: unknown platform"),
    ]
    for options, *texts in bad:
        texts = texts if "custom_board" in options else ["env e:", *texts]
        fails(lambda: plan_of("e", **options), *texts)
    # Two chips of one kind on a board.
    both = frozenset({"FW_HAS_AXP2101", "FW_HAS_AXP152"})
    fails(lambda: product.resolve(CATALOG, product.Product("e", "b", "legacy"), both), "only one 'pmu'")
    fails(lambda: product.resolve(CATALOG, product.Product("e", "b", "newer"), frozenset()), "unknown framework")


def check_bad_catalogs():
    head = 'schema = 1\n[frameworks]\nlegacy = "1"\n[capabilities]\nlink = "one"\n'
    part = '[part.{}]\nkind = "feature"\n{}\n'.format
    bad = [
        (part("a", 'requires = ["b"]') + part("b", 'requires = ["a"]'), "cycle: a -> b -> a"),
        (part("a", "") + part("a", ""), "catalog:"),
        (part("a", 'sources = ["src/x/"]') + part("b", 'sources = ["src/x/y.cpp"]'), "two owners: a and b"),
        (part("a", 'defines = ["X=1"]') + part("b", 'off_defines = ["X"]'), "define X has two owners"),
        (part("a", 'requires = ["b"]'), "nothing provides it"),
        (part("a", 'requires = ["link"]'), "nothing provides it"),
        (part("a", 'provides = ["air"]'), "unknown capability"),
        (part("a", 'conflicts = ["b"]'), "unknown part"),
        (part("a", 'source = ["x"]'), "unknown key"),
        (part("a", 'defines = "X"'), "a list of texts"),
        (part("a", 'wraps = "f"'), "a list of texts"),
        (part("a", 'wraps = ["f,--defsym=x=0"]'), "is no name of a function"),
        (part("a", 'wraps = ["f"]') + part("b", 'wraps = ["f"]'), "wrap f has two owners"),
        (part("a", 'libs = [{ spec = "x", framework = "new" }]'), "unknown framework"),
        (part("a", "board_only = true"), "board_only without"),
        (part("a", 'ports = ["PORT_ADC"]'), "only a sensor"),
        (part("a", 'header = "a.h"'), "hooks come with the header"),
        (part("a", 'hooks = { startStorage = "a" }'), "hooks come with the header"),
        (part("a", 'header = "a.h"\nhooks = { later = "a" }'), "no hook later"),
        ('[part.a]\nkind = "sensor"\n', "a sensor has"),
        ('[part.a]\nkind = "plugin"\n', "unknown kind"),
        (part("a", "usual_address = 1"), "no usual address"),
    ]
    # Only where a row chooses its address, and within what that kind takes.
    row = '[part.a]\nkind = "sensor"\nports = ["PORT_ADC"]\nheader = "a.h"\nsymbol = "a"\naddress = "{}"\nusual_address = {}\n'.format
    bad += [(row(kind, 1), "no usual address") for kind in ("fixed", "probed", "unused")]
    bad += [(row(kind, value), "no usual address")
            for kind, value in (("i2c", 7), ("channel", 4), ("pin", 64), ("unit", 0), ("register", 999))]
    bad += [(row("unit", "true"), "unknown key or wrong type")]
    for text, wanted in bad:
        fails(lambda: product.parse_catalog(head + text), wanted, error=product.CatalogError)
    fails(lambda: product.parse_catalog("schema = 2"), "schema 1", error=product.CatalogError)

    def checked(extra):
        catalog = product.parse_catalog((ROOT / "product/catalog.toml").read_text() + extra)
        product.check_project(catalog, ROOT)

    checked("")
    fails(lambda: checked(part("gone", 'sources = ["src/gone.cpp"]')), "no such file", error=product.CatalogError)
    sensor = '[part.new]\nkind = "sensor"\nports = ["PORT_NEW"]\naddress = "i2c"\nheader = "sensors/core.h"\nsymbol = "x"\n'
    fails(lambda: checked(sensor), "unknown ['PORT_NEW']", error=product.CatalogError)


def check_flags_that_stay():
    plan_of("e", build_flags="-Os -Wl,-Map,output.map -DCORE_DEBUG_LEVEL=4 -UOLED -DVHF '-DNAME=\"a -DPPPOS b\"'")


def check_foreign_options():
    """Those of the platform stay, and PlatformIO passes on the names of an env."""
    plan_of("e", custom_sdkconfig="CONFIG_X=y", custom_component_remove="espressif/x", custom_component_add="y",
            custom_nanopb_protos="z")
    options = product.options_from(lambda name: "", ["board", "custom_feature", "custom_sdkconfig"])
    assert set(options) == set(product.OPTIONS) | {"custom_feature", "custom_sdkconfig"}


def check_old_python():
    """One message, not a traceback, and the file still parses there."""
    code = ("import sys; sys.path.insert(0, sys.argv[1]); sys.version_info = (3, 10, 0, 'final', 0); "
            "import product")
    made = subprocess.run([sys.executable, "-B", "-c", code, ROOT / "tools"], capture_output=True, text=True)
    assert made.returncode == 1 and "Python 3.11 or newer" in made.stderr, made.stderr
    assert "Traceback" not in made.stderr and len(made.stderr.splitlines()) == 1, made.stderr
    for name in ("build_parts", "product", "product_sensors"):
        ast.parse((ROOT / f"tools/{name}.py").read_text(), feature_version=(3, 8))


def check_library_names():
    names = [product.lib_name(spec) for spec in LIBS.values()]
    assert names == ["PPP", "PubSubClient", "NimBLE-Arduino", "Adafruit_ESP32_SH1106",
                     "Adafruit ST7735 and ST7789 Library", "Adafruit NeoPixel"], names


def check_files():
    """What the command line gives, and that generate leaves an unchanged file alone."""
    def run(*words):
        return subprocess.run([sys.executable, "-B", ROOT / "tools/product.py", *words], capture_output=True,
                              text=True, check=True).stdout

    text = run("explain", "ht-ct62")
    for wanted in ("env ht-ct62: board ht_ct62, framework legacy, firmware HTCT62", "  ppp (custom_features)",
                   "defines:\n  FW_BOARD=ht_ct62\n  PPPOS\n", "symlink://lib_extra/PPP",
                   "parts out:", "  src/network/mqtt.cpp"):
        assert wanted in text, wanted
    reduced = run("explain", "reduced_sensors", "-c", ROOT / "tests/product/reduced.ini")
    assert "firmware REDUCED_SENSORS, not shipped" in reduced, reduced
    with tempfile.TemporaryDirectory() as folder:
        run("generate", "ht-ct62", folder)
        made = pathlib.Path(folder) / "plan.txt"
        assert made.read_text() == text
        os.utime(made, (1, 1))
        run("generate", "ht-ct62", folder)
        assert made.stat().st_mtime == 1
        made.write_text("old")
        run("generate", "ht-ct62", folder)
        assert made.read_text() == text


def check_same_again():
    made = product.Product("e", "b", "current", ("ppp", "sh1106", "log"))
    first = product.resolve(CATALOG, made, frozenset())
    again = dataclasses.replace(made, features=("log", "sh1106", "ppp"))
    assert product.resolve(CATALOG, again, frozenset()) == first
    try:
        first.libs = ()
    except dataclasses.FrozenInstanceError:
        pass
    else:
        raise AssertionError("a plan can be changed")
    # No set decides an order, whatever Python hashes this time.
    code = ("import sys; sys.path.insert(0, sys.argv[1]); import product; "
            "c = product.load_catalog(sys.argv[2]); "
            "p = product.Product('e', 'b', 'legacy', ('mqtt', 'ppp', 'bluetooth', 'sh1106')); "
            "print(product.resolve(c, p, frozenset({'FW_HAS_AXP2101', 'FW_HAS_FAN'})))")
    seen = {subprocess.run([sys.executable, "-B", "-c", code, ROOT / "tools", ROOT / "product/catalog.toml"],
                           env={**os.environ, "PYTHONHASHSEED": seed}, capture_output=True, text=True,
                           check=True).stdout for seed in ("1", "2", "3")}
    assert len(seen) == 1


def check_one_value_per_macro(config):
    """GCC warns in every file when two -D of an env give a macro different values."""
    def flags_of(section):
        return re.sub(r"\$\{(\w+)\.(\w+)\}", lambda found: flags_of(found[1]) if found[2] == "build_flags" else "",
                      config.get(section, "build_flags", fallback=""))

    twice = {}
    for env in product.envs_of(config):
        values = {}
        for name, value in re.findall(r"(?<!\S)-D(\w+)(?:=(\S*))?", flags_of(f"env:{env}")):
            values.setdefault(name, set()).add(value)
        given = sorted(name for name, found in values.items() if len(found) > 1)
        if given:
            twice[env] = given
    assert not twice, f"macros with two values: {twice}"


def main():
    product.check_project(CATALOG, ROOT)
    check_shipping(product.read_config(ROOT / "platformio.ini"))
    check_compositions(product.read_config(ROOT / "platformio.ini"))
    check_one_value_per_macro(product.read_config(ROOT / "platformio.ini"))
    check_unused()
    check_reduced()
    check_choices()
    check_bad_products()
    check_flags_that_stay()
    check_foreign_options()
    check_old_python()
    check_library_names()
    check_bad_catalogs()
    check_files()
    check_same_again()
    print(f"The products of {len(EXPECTED)} envs and of the reduced one passed")


main()
