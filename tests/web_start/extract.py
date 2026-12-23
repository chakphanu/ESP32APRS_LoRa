"""Take the mode change of taskNetwork and the start guard of the web server."""

from pathlib import Path
import sys

network = Path("../../src/network/wifi.cpp").read_text()
web = Path("../../src/web/webservice.cpp").read_text()

apply = network.split("static void wifiApplyConfig()", 1)[1].split("static void wifiConnection()", 1)[0]
guard = web.split("bool webServiceBegin = true;", 1)[1].split("// The first handler", 1)[0]
assert apply.strip() and guard.strip()

Path(sys.argv[1]).write_text(f"""
bool webServiceBegin = true;{guard}++webStarts;
}}
void wifiApplyConfig(){apply}
""")
