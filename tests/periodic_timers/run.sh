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
PY
build rollover rollover.cpp
build sleep_check sleep_check.cpp
build maintenance maintenance.cpp
build tx -pthread -I../tx_queue/mock -I"$source/lib/LibAPRS_LoRa" tx.cpp "$source/src/aprs/tx.cpp"
