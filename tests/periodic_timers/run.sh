#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=${SOURCE_ROOT:-../..}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
build() {
    out=$1
    shift
    "${CXX:-c++}" -std=gnu++17 -Os -Wall -Wextra -Werror "$@" -I"$tmp" -I"$source/include" -I"$source/src" -I"$source/src/app" -o "$tmp/$out"
    "$tmp/$out"
}
python3 - "$source" "$tmp" <<'PY'
from pathlib import Path
import re
import sys

source, out = Path(sys.argv[1]), Path(sys.argv[2])
power = (source / "src/app/power_lifecycle.cpp").read_text()
claim = re.search(r"^bool claimSleepCheck\(.*?^\}\n", power, re.M | re.S).group()
(out / "claim_sleep_check.inc").write_text(claim)
maintenance = (source / "src/app/maintenance.cpp").read_text()
(out / "maintenance.inc").write_text(maintenance[maintenance.index("static MillisTimer"):])
gnss = (source / "src/gnss/task.cpp").read_text()
status = re.search(r"^ +if \(gnssStatusTimer\.due.*?restart\(millis\(\), 30000\);\n", gnss, re.M | re.S).group()
(out / "gnss_status.inc").write_text(status + "                ++reports;\n            }\n")
start = gnss.index("            if (receivedUtc.Month")
(out / "gnss_time.inc").write_text(gnss[start:gnss.index("        }\n\n        // Age the published fix")])

# taskAPRS without the reception. millis() and unsigned long are 32 bits on the ESP32.
task = (source / "src/aprs/task.cpp").read_text()
task = re.sub(r"\bunsigned long\b", "uint32_t", task)
task = re.sub(r"\blong\b", "int32_t", task)
head = task[task.index("AX25Msg incomingPacket;"):task.index("namespace {")]
body = task[task.index("// One scheduled WX attempt."):]
body = (body[:body.index("        // LOAD DATA incomming")] +
        "        bool newIGatePkg = false, newDigiPkg = false;\n        uint16_t rxType = 0;\n\n" +
        body[body.index("        // IGate Process"):])
(out / "task_head.inc").write_text(head)
(out / "task_body.inc").write_text(body)
reports = (source / "include/aprs/task.h").read_text()
(out / "reports_enum.inc").write_text(re.search(r"^enum Reports.*?^\};\n", reports, re.M | re.S).group())
(out / "config.h").write_text("""#pragma once
#include <stdint.h>
struct Configuration
{
    bool trk_en, trk_gps, trk_timestamp, trk_smartbeacon, trk_loc2rf, trk_rssi, trk_snr, trk_freqerr, msg_enable, dispRF;
    bool igate_en, igate_bcn, igate_gps, rf2inet, digi_en, digi_auto, digi_bcn, digi_gps, wx_en, tlm0_en;
    uint16_t trk_sts_interval, trk_interval, trk_slowinterval, trk_maxinterval, trk_mininterval, trk_lspeed;
    uint16_t igate_sts_interval, igate_interval, digi_sts_interval, digi_interval, wx_interval;
    uint16_t tlm0_data_interval, tlm0_info_interval, msg_interval, log, rf2inetFilter, digiFilter, digi_delay;
    uint8_t trk_tlm_interval, igate_tlm_interval, digi_tlm_interval;
    char trk_status[50], igate_status[50], digi_status[50], trk_item[10];
    uint8_t trk_tlm_sensor[5], trk_tlm_precision[5];
    float trk_tlm_factor[5], trk_tlm_offset[5];
    uint8_t igate_tlm_sensor[5], igate_tlm_precision[5];
    float igate_tlm_factor[5], igate_tlm_offset[5];
    uint8_t digi_tlm_sensor[5], digi_tlm_precision[5];
    float digi_tlm_factor[5], digi_tlm_offset[5];
    float trk_lat, trk_lon, trk_alt, igate_lat, igate_lon, igate_alt, digi_lat, digi_lon, digi_alt;
};
inline Configuration config;
""")
PY
build rollover rollover.cpp
build sleep_check sleep_check.cpp
build maintenance -D__XTENSA__ maintenance.cpp
build tx -pthread -I../tx_queue/mock -I"$source/lib/LibAPRS_LoRa" tx.cpp "$source/src/aprs/tx.cpp"
build activity -pthread -I../power_lifecycle/mock activity.cpp "$source/src/app/power_activity.cpp"
build rows -I"$source/src/sensors" rows.cpp "$source/src/sensors/rows.cpp"
build gnss gnss.cpp
# The extracted task is production code: no -Werror on it.
"${CXX:-c++}" -std=gnu++17 -Os -I"$tmp" -I"$source/include" -I"$source/src" -I"$source/lib/LibAPRS_LoRa" aprs_task.cpp -o "$tmp/aprs_task"
"$tmp/aprs_task"
