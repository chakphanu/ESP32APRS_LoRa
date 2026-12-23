"""Exercise the production startup, retry and two ping failure branches."""

from pathlib import Path
import sys

source = Path("../../src/network/wifi.cpp").read_text()
handler = Path("../../src/network/ppp_events.cpp").read_text()
link = Path("../../src/network/ppp_link.cpp").read_text()
task = source.split("void taskNetwork(void *pvParameters)", 1)[1]

declaration = "PppRestart pppRestart;"
boot = task.split(declaration, 1)[1].split("\n\n", 1)[0]
boot = boot.replace("if constexpr (fw::feature::pppos)", "")

assert "pppRestart.service();" in task
service = "pppRestart.service();"

assert "checkModemLink(pppRestart, wifiFlag, wifiConnection);" in task
ping = link.split("void checkModemLink(PppRestart &pppRestart, bool wifiAnswered, void (&reconnectWifi)())\n{", 1)[1].split("\n}\n", 1)[0]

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
    const bool wifiAnswered = false;
    auto &reconnectWifi = wifiConnection;
{ping}
}}
void callerLostIp() {{
{event}
}}
""")
