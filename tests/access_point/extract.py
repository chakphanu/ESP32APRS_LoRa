"""Take the access point, the starts and rebuilds of the radio of taskNetwork, the list of
stations and the Wi-Fi button."""

from pathlib import Path
import re
import sys

network = Path("../../src/network/wifi.cpp").read_text()
settings = Path("../../include/config.h").read_text()
buttons = Path("../../src/app/input.cpp").read_text()


def take(pattern, text):
    found = re.search(pattern, text, re.M | re.S)
    assert found, f"missing in the source: {pattern}"
    return found.group()


parts = [take(r"^#define %s \d+$" % name, settings) for name in ("WIFI_AP_FIX", "WIFI_STA_FIX", "WIFI_AP_STA_FIX")]
parts += [take(r"^static IPAddress %s\([^)]*\);$" % name, network)
          for name in ("ap_ip", "ap_mask", "ap_leaseStart", "ap_dns")]
parts += [take(r"^static std::atomic<[^>]*> %s\{[^}]*\};$" % name, network)
          for name in ("wifiConfigChangedTime", "wifiConfigChanged")]
parts += [take(r"^%s\([^)]*\)\n\{.*?^\}" % head, network)
          for head in ("uint8_t wifiModeEffective", "static void wifiReloadAPList", "static void wifiTrackCurrentAP", "static uint8_t connectFromList", "void wifiConfigApplyRequest",
                       "static void startAccessPoint", "static wifi_mode_t driverMode", "static void prepareAccessPoint",
                       "static void radioMode",
                       "static void wifiApplyConfig", "static void wifiConnection", "static void startWifi",
                       "static void serviceForcedAp", "static bool serviceStation")]
# A pass of the task loop up to the station, and the Wi-Fi branch of the button.
loop = take(r"// Apply WiFi settings saved from the web UI.*?const bool stationUp = serviceStation\(\);", network)
parts.append("static void networkPass()\n{\n    do\n    {\n" + loop + "\n        (void)stationUp;\n    } while (0);\n}")
parts.append(take(r"^static bool parkNetwork\([^)]*\)\n\{.*?^\}", buttons))
press = take(r"const bool parked = parkNetwork\(\);.*?vTaskResume\(taskNetworkHandle\);\n\s*\}", buttons)
parts.append("static void pressWifiButton()\n{\n" + press + "\n}")

Path(sys.argv[1]).write_text("\n".join(parts) + "\n")
