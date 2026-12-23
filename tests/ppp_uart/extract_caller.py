"""Exercise the production startup, retry, links and the two failures of the modem pass."""

from pathlib import Path
import sys

source = Path("../../src/network/wifi.cpp").read_text()
handler = Path("../../src/network/ppp_events.cpp").read_text()
task = source.split("void taskNetwork(void *pvParameters)", 1)[1]

declaration = "PppRestart pppRestart;"
boot = task.split(declaration, 1)[1].split("\n\n", 1)[0]
boot = boot.replace("if constexpr (fw::feature::pppos)", "")

assert "pppRestart.service();" in task
service = "pppRestart.service();"

links = source.split("static fw::network::Links sampleLinks()\n{", 1)[1].split("\n}\n", 1)[0]

assert "checkModemLink(pppRestart);" in task
ping = source.split("static void checkModemLink(PppRestart &pppRestart)\n{", 1)[1].split("\n}\n", 1)[0]

event = handler.split("case ARDUINO_EVENT_PPP_LOST_IP:", 1)[1].split(
    "case ARDUINO_EVENT_PPP_DISCONNECTED:", 1
)[0].split('log_d("PPP Lost IP");', 1)[1].split("return ModemEvent::ShareStop;", 1)[0]

assert boot.strip() and service.strip() and links.strip() and ping.strip() and event.strip()

Path(sys.argv[1]).write_text(f"""
{declaration}
void callerStart() {{
{boot}
}}
void callerService() {{
{service}
}}
static fw::network::Links sampleLinks() {{
{links}
}}
void callerPing() {{
{ping}
}}
void callerLostIp() {{
{event}
}}
""")
