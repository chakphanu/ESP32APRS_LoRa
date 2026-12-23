"""Take the access point and the starts and rebuilds of the radio of taskNetwork."""

from pathlib import Path
import re
import sys

network = Path("../../src/network/wifi.cpp").read_text()
settings = Path("../../include/config.h").read_text()


def take(pattern, text):
    found = re.search(pattern, text, re.M | re.S)
    assert found, f"missing in the source: {pattern}"
    return found.group()


parts = [take(r"^#define %s \d+$" % name, settings) for name in ("WIFI_AP_FIX", "WIFI_STA_FIX", "WIFI_AP_STA_FIX")]
parts += [take(r"^static IPAddress %s\([^)]*\);$" % name, network)
          for name in ("ap_ip", "ap_mask", "ap_leaseStart", "ap_dns")]
parts += [take(r"^static %s\([^)]*\)\n\{.*?^\}" % head, network)
          for head in ("void startAccessPoint", "wifi_mode_t driverMode", "void radioMode",
                       "void wifiApplyConfig",
                       "void wifiConnection", "void startWifi")]

Path(sys.argv[1]).write_text("\n".join(parts) + "\n")
