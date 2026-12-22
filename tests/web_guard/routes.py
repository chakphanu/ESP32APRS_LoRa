"""Check the login of every route in the sources.

A route is public only when it is listed here. Every other handler has to refuse
a request without login before it does anything else.
"""
from pathlib import Path
import re

SOURCES = sorted(Path("../../src/web").glob("*.cpp"))
PUBLIC = {"/logout", "/aprsinfo", "/realtime", "/sysinfo"}
# Old addresses that only name the new page.
MOVED = {"/tnc2": "/app#/packets", "/gnss": "/app#/gnss", "/radio": "/app#/radio",
         "/wx": "/app#/wx", "/sensor": "/app#/sensor", "/igate": "/app#/igate", "/wireless": "/app#/wifi", "/vpn": "/app#/vpn", "/mqtt": "/app#/mqtt", "/mod": "/app#/mod", "/system": "/app#/system",
         "/digi": "/app#/digi", "/tracker": "/app#/tracker", "/tlm": "/app#/tlm"}
LOGIN = re.compile(r"\{\s*if \(!(?:fw::web::)?loggedIn\(request\)\)\s*\{?\s*return request->requestAuthentication\(\);")
SECRETS = ("wifi_ap_pass", "wifi_ap_ssid", "wifi_pass", "wifi_ssid", "wifi_sta", "bt_pin", "http_password", "http_username",
           "wg_private_key", "ppp_pin", "ppp_user", "ppp_pass", "mqtt_pass", "mqtt_user", "msg_key", "SSID()", "psk(")

text = {path.name: path.read_text(encoding="utf-8", errors="replace") for path in SOURCES}
code = "\n".join(re.sub(r"^\s*//.*$", "", source, flags=re.M) for source in text.values())


def body(name):
    found = re.search(r"^(?:static )?void " + name + r"\(AsyncWebServerRequest \*request\)\n(\{.*?^\})",
                      code, re.M | re.S)
    assert found, name
    return found[1]


routes = re.findall(r'^\s*async_server\.on\("([^"]+)", ([A-Z_| ]+), (.*?)\);$', code, re.M | re.S)
assert len(routes) == code.count("async_server.on("), "a route is written in another way"
paths = {path for path, _, _ in routes}
assert PUBLIC | set(MOVED) <= paths
for path, method, handler in routes:
    if path in MOVED:
        assert method == "HTTP_GET" and '{ request->redirect("%s"); }' % MOVED[path] in handler, path
        continue
    named = re.match(r"fw::web::(\w+)", handler) or re.search(r"\{\s*(\w+)\(request\);", handler)
    assert named, path
    content = body(named[1])
    if path in PUBLIC:
        assert method == "HTTP_GET", path
        assert not LOGIN.match(content), path
        for secret in SECRETS:
            assert secret not in content, (path, secret)
    else:
        assert LOGIN.match(content) or named[1] == "finishUpload", (path, "needs login")

# One check for all, so one behavior for an empty name or password.
for name, source in text.items():
    assert "authenticate(" not in source, (name, "use loggedIn()")
    assert name == "webservice.cpp" or "http_username" not in source, name

# The update from an address takes its place before it answers, and gives it back.
start, task = body("handle_ota_url"), re.search(r"^static void ota_url_task\(.*?^\}", code, re.M | re.S)[0]
assert start.index("fw::beginUpdate()") < start.index("send(409") < start.index("xTaskCreate(ota_url_task") < start.index("send(200")
assert start.count("fw::endUpdate()") == 1 and task.index("systemRestart(") < task.index("fw::endUpdate()") < task.index("vTaskDelete(")
assert code.count("Update.begin(") == 3 and code.count("xTaskCreate(ota_url_task") == 1

# An event stream has no handler of its own. The guard asks for the login of all
# but the list of heard stations.
streams = set(re.findall(r'\{"([^"]+)"\}', "".join(re.findall(r"^\s*AsyncEventSource (.*);$", code, re.M))))
private = re.search(r"bool privateStream\(.*?^\}", code, re.M | re.S)[0]
assert streams == {"/eventHeard", "/eventMsg"} and set(re.findall(r'"(/\w+)"', private)) == streams - {"/eventHeard"}

# The guard sees a request before any route does.
start = code.index("void webService()")
assert code.index("guardRequests(async_server)", start) < code.index("async_server.on(", start)
print("Web route login passed, %d routes, %d public" % (len(routes), len(PUBLIC)))
