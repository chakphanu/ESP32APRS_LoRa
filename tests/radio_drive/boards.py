#!/usr/bin/env python3
"""The PA and the drive in the profile of every env of platformio.ini.

A new env fails here until somebody has looked up the PA of the board and its highest drive.
"""
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/product"))
from env_flags import envs, flags_of
ONE_WATT = "-9:3 -6:8.6 -5:10 0:14 5:18 22:33"
# PA, factory drive, highest drive (127: the chip decides), curve; one row per radio.
EXPECTED = {
    "lora-tracker": ["Unknown 10 127"],
    "ht-ct62": ["None 10 127"],
    "ht-ct62-buoy": ["Unknown 22 127"],
    "esp32c3-mini": ["Own 10 127"],
    "esp32_c6_devkit": ["Own 10 127"],
    "ttgo-t1": ["Own 10 127"],
    "ttgo-lora32-v1": ["None 10 127"],
    "ttgo-lora32-v1_6": ["None 10 127"],
    "ttgo-lora32-v21": ["None 10 127"],
    "ttgo-t-beam-v1_2": ["None 10 127"],
    "ESP32_DIY_LoRa_GPS": ["Own 10 127"],
    "ttgo-lora32-v1_8MB": ["None 10 127"],
    "esp32-sh1106_8MB": ["None 10 127"],
    "t_beam_s3_supreme": ["None 10 127"],
    "t_beam_s3_bpf": ["Fitted 10 12"],
    "t_beam_s3_1w": [f"Fitted 10 127 {ONE_WATT}"],
    "heltec_V3_GPS": ["None 10 127"],
    "heltec_htit_tracker": ["None 10 127"],
    "aprs-lora-ht": ["Unknown 10 127"],
    "aprs-lora-dongle": ["Unknown 10 127"],
    "BV5DJ-board": ["Unknown 10 127"],
    "NAWS4-ESP32S3": ["Unknown 20 127", "Unknown 20 127"],
}
# Boards that are built with a flag of their own.
MORE = {
    "aprs-lora-dongle -DVHF": ["Unknown 20 127"],
}
PROGRAM = """
#include "board/radio_drive.h"
#include <cstdio>
#ifdef RF2
constexpr unsigned radios = 2;
#else
constexpr unsigned radios = 1;
#endif
int main()
{
    using namespace fw::board;
    const char *const names[] = {"None", "Fitted", "Own", "Unknown"};
    for (unsigned radio = 1; radio <= radios; ++radio)
    {
        const RadioDrive &row = radioDrive(radio);
        printf("%s %d %d", names[static_cast<int>(row.pa)], row.factory, row.highest);
        for (unsigned i = 0; i < row.points; ++i)
            printf(" %g:%g", row.curve[i].chip, row.curve[i].output);
        puts("");
    }
}
"""


def main():
    tmp = pathlib.Path(sys.argv[1])
    names = envs()
    assert set(names) == set(EXPECTED), f"envs without a row in this test: {set(names) ^ set(EXPECTED)}"
    (tmp / "row.cpp").write_text(PROGRAM)
    for name, wanted in {**EXPECTED, **MORE}.items():
        env, *more = name.split()
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", f"-I{ROOT}/include",
                        *flags_of(env), *more, tmp / "row.cpp", "-o", tmp / "row"], check=True)
        got = subprocess.run([tmp / "row"], capture_output=True, text=True, check=True).stdout.splitlines()
        assert got == wanted, f"{name}: {got}, not {wanted}"
    print(f"The radio drive of {len(names)} envs passed")


main()
