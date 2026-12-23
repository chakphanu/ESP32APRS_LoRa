"""Take the power cut of the BUOY, which only a BUOY build compiles."""

from pathlib import Path
import sys

source = Path("../../src/board/battery.cpp").read_text()

kinds = source.split("enum class BatteryShutdown", 1)[1].split("\n", 1)[0]
cut = source.split("void cutPower(BatteryShutdown shutdown)", 1)[1].split("\n}\n}", 1)[0]
assert kinds.strip() and cut.strip()

Path(sys.argv[1]).write_text(f"""
enum class BatteryShutdown{kinds}
void cutPower(BatteryShutdown shutdown){cut}
}}
""")
