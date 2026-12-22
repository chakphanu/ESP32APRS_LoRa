#!/usr/bin/env python3
"""A new env fails here until its board has a profile and a row in this list."""
import configparser
import os
import pathlib
import re
import shlex
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
# The header in include/board/profiles, and its features.
EXPECTED = {
    "lora-tracker": "lora_tracker",
    "ht-ct62": "ht_ct62",
    "ht-ct62-buoy": "ht_ct62 buoy BATTERY_ADC BUOY",
    "esp32c3-mini": "esp32c3_mini",
    "esp32_c6_devkit": "esp32_c6_devkit",
    "ttgo-t1": "ttgo_t1",
    "ttgo-lora32-v1": "ttgo_lora32_v1",
    "ttgo-lora32-v1_6": "ttgo_lora32_v1_6",
    "ttgo-lora32-v21": "ttgo_lora32_v21",
    "ttgo-t-beam-v1_2": "ttgo_t_beam_v1_2 AXP2101",
    "ESP32_DIY_LoRa_GPS": "esp32_diy_lora_gps",
    "ttgo-lora32-v1_8MB": "ttgo_lora32_v1",
    "esp32-sh1106_8MB": "esp32_sh1106",
    "t_beam_s3_supreme": "t_beam_s3_supreme AXP2101",
    "t_beam_s3_bpf": "t_beam_s3_bpf AXP2101",
    "t_beam_s3_1w": "t_beam_s3_1w BATTERY_ADC FAN",
    "heltec_V3_GPS": "heltec_v3 BATTERY_ADC",
    "heltec_htit_tracker": "heltec_tracker BATTERY_ADC",
    "aprs-lora-ht": "aprs_lora_ht IP5306 BATTERY_ADC ENCODER",
    "aprs-lora-dongle": "aprs_lora_dongle PIXELS",
    "BV5DJ-board": "bv5dj PIXELS",
    "NAWS4-ESP32S3": "naws4 AXP152",
}
# Builds that a user makes, with the flags of an env and more.
MORE = {
    "esp32c3-mini -DBUOY": "esp32c3_mini buoy BATTERY_ADC BUOY",
    "lora-tracker -DBUOY": "lora_tracker buoy BATTERY_ADC BUOY",
}
OWN = {
    "-DOWN_BOARD": "own_board",
    # The names that older envs of a user have.
    "-DHT_CT62": "ht_ct62",
    "-DTTGO_LORA32_V1": "ttgo_lora32_v1",
}
FLAGS = ["HAS_AXP2101", "HAS_AXP152", "HAS_IP5306", "HAS_BATTERY_ADC", "HAS_FAN", "HAS_ENCODER", "HAS_PIXELS", "IS_BUOY"]
PROGRAM = '#include "board/profile.h"\n' + "".join(
    f"#if FW_{flag}\nconst char *{flag} = fw::board::profile.name;\n#endif\n" for flag in FLAGS) + """
static_assert(fw::board::profile.name[0] != 0);
static_assert(!FW_IS_BUOY || fw::board::profile.file[0] == 0);
"""


def flags_of(config, name):
    return [flag for flag in shlex.split(config[f"env:{name}"].get("build_flags", "")) if flag.startswith("-D")]


def compile_with(flags, *more):
    return subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", f"-I{ROOT}/include",
                           *flags, *more], capture_output=True, text=True)


def found(tmp, flags):
    """The headers and the features that these flags give."""
    source = tmp / "profile.cpp"
    built = compile_with(flags, "-S", "-MMD", "-MF", tmp / "deps", source, "-o", tmp / "out.s")
    assert built.returncode == 0, built.stderr
    headers = re.findall(r"board/profiles/(\w+)\.h", (tmp / "deps").read_text())
    text = (tmp / "out.s").read_text()
    return headers, [flag.split("_", 1)[1] for flag in FLAGS if re.search(rf"^{flag}:", text, re.M)]


def main():
    tmp = pathlib.Path(sys.argv[1])
    config = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=(";",),
                                       comment_prefixes=(";", "#"))
    config.read(ROOT / "platformio.ini")
    envs = [name[4:] for name in config.sections() if name.startswith("env:")]
    assert set(envs) == set(EXPECTED), f"envs without a row in this test: {set(envs) ^ set(EXPECTED)}"
    (tmp / "profile.cpp").write_text(PROGRAM)
    used = set()
    cases = [(name, [*flags_of(config, name.split()[0]), *name.split()[1:]], wanted) for name, wanted in {**EXPECTED, **MORE}.items()]
    cases += [(flags, flags.split(), wanted) for flags, wanted in OWN.items()]
    for name, flags, wanted in cases:
        headers, features = found(tmp, flags)
        assert " ".join(headers + features) == wanted, f"{name}: {headers} {features}, not {wanted}"
        used |= set(headers)
    # Without the header an #if of FW_HAS_... is 0 on every board, and no compiler tells.
    for folder in ("include", "src"):
        for path in (ROOT / folder).rglob("*.[ch]*"):
            text = path.read_text(errors="replace")
            if path.name == "present.h":
                continue
            asked = set(re.findall(r"\bFW_(?:HAS|IS)_\w+", text))
            if "FW_HAS_DISPLAY" in asked:
                assert '#include "display/present.h"' in text, f"{path} asks for a display without display/present.h"
                assert not re.search(r"defined ?\(?OLED\)? *\|\| *defined ?\(?ST7735_160x80", text), path
            if "board/profile" not in str(path) and asked - {"FW_HAS_DISPLAY"}:
                assert '#include "board/profile.h"' in text, f"{path} asks for a part of the board without board/profile.h"
    files = {path.stem for path in (ROOT / "include/board/profiles").iterdir()}
    assert used == files, f"profiles that no build selects: {files - used}"
    # Whoever builds for another board has to read where a profile goes.
    unknown = compile_with(["-DSOME_OTHER_BOARD"], "-fsyntax-only", tmp / "profile.cpp")
    assert unknown.returncode != 0 and "include/board/profiles" in unknown.stderr and "-DOWN_BOARD" in unknown.stderr
    print(f"The profiles of {len(envs)} envs passed")


main()
