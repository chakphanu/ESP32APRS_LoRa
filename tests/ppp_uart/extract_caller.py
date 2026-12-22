"""Exercise the production startup, retry and two ping failure branches."""

from pathlib import Path
import sys

source = Path("../../src/network/wifi.cpp").read_text()
handler = Path("../../src/network/events.cpp").read_text()
task = source.split("void taskNetwork(void *pvParameters)", 1)[1]

boot = task.split("pppStatus.gateway = 0;", 1)[1].split("#endif", 1)[0]
declaration = "PppRestart pppRestart;"
if declaration in boot:
    boot = boot.replace(declaration, "")
else:
    declaration = ""

before_service, after_service = task.split("pppRestart.service();", 1)
service = before_service.rsplit("#ifdef PPPOS", 1)[1] + "pppRestart.service();" + after_service.split("#endif", 1)[0]

before_ping = task.split('log_d("Ping PPP to ', 1)[0]
ping = task[before_ping.rindex("#ifdef PPPOS"):].split("#endif", 1)[0]
ping = ping.removeprefix("#ifdef PPPOS")

event = handler.split("case ARDUINO_EVENT_PPP_LOST_IP:", 1)[1].split(
    "case ARDUINO_EVENT_PPP_DISCONNECTED:", 1
)[0].split("WiFi.AP.enableNAPT(false);", 1)[1].split("break;", 1)[0]

assert boot.strip() and service.strip() and ping.strip() and event.strip()

Path(sys.argv[1]).write_text(f"""
{declaration}
void callerStart() {{
{boot}
}}
void callerService() {{
{service}
}}
void callerPing() {{
    bool wifiFlag = false, pppFlag = false;
{ping}
}}
void callerLostIp() {{
{event}
}}
""")
