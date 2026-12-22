"""Check the login of every route in the sources.

A route is public only when it is listed here. Every other handler has to refuse
a request without login before it does anything else.
"""
from pathlib import Path
import re

SOURCES = sorted(Path("../../src/web").glob("*.cpp"))
PUBLIC = {"/logout", "/realtime"}
# Old addresses that only name the new page.
MOVED = {"/": "/app", "/dashboard": "/app#/dashboard", "/tnc2": "/app#/packets", "/gnss": "/app#/gnss", "/radio": "/app#/radio",
         "/wx": "/app#/wx", "/sensor": "/app#/sensor", "/igate": "/app#/igate", "/wireless": "/app#/wifi", "/vpn": "/app#/vpn", "/mqtt": "/app#/mqtt", "/mod": "/app#/mod", "/system": "/app#/system",
         "/digi": "/app#/digi", "/tracker": "/app#/tracker", "/tlm": "/app#/tlm", "/msg": "/app#/messages", "/storage": "/app#/files", "/about": "/app#/about"}
LOGIN = re.compile(r"\{\s*if \(!(?:fw::web::)?loggedIn\(request\)\)\s*\{?\s*return askLogin\(request\);")
SECRETS = ("wifi_ap_pass", "wifi_ap_ssid", "wifi_pass", "wifi_ssid", "wifi_sta", "bt_pin", "http_password", "http_username",
           "wg_private_key", "ppp_pin", "ppp_user", "ppp_pass", "mqtt_pass", "mqtt_user", "msg_key", "SSID()", "psk(")

text = {path.name: path.read_text(encoding="utf-8", errors="replace") for path in SOURCES}
code = "\n".join(re.sub(r"^\s*//.*$", "", source, flags=re.M) for source in text.values())


def body(name, code=code):
    found = re.search(r"^(?:static |template <.*> )?void " + name + r"\(AsyncWebServerRequest \*request\)\n(\{.*?^\})",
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

# The routes of the modules. Some have to take the body of the request first.
OPEN = {"api.cpp", "assets.cpp", "api_stations.cpp"}
guarded = 0
for name, source in text.items():
    for call in re.findall(r"^\s*server\.on\((.*)\);$", source, re.M):
        if name in OPEN:
            assert "HTTP_GET" in call and "HTTP_POST" not in call and "HTTP_PATCH" not in call, (name, call)
            continue
        handler = re.match(r"[^,]+, [A-Z_| ]+, (\w+)", call)[1]
        content = re.sub(r"^\s*const Body body = takeBody\(request\);\n", "", body(handler, source)[1:].lstrip("\n"), flags=re.M)
        assert LOGIN.match("{" + content), (name, call, "needs login")
        guarded += 1
assert guarded == sum(len(re.findall(r"\bserver\.on\(", source)) for name, source in text.items() if name not in OPEN) >= 15

# Addresses, networks and the numbers of the modem leave the device only after login.
for name, source in text.items():
    if name not in {"api_about.cpp", "api_device.cpp"}:
        assert not re.search(r"localIP|softAPIP|gatewayIP|dnsIP|macAddress|SSID\(\)|\bim[es]i\b|pppStatus\.ip\b", source), (name, "is open to all")

# One check for all, so one behavior for an empty name or password.
for name, source in text.items():
    assert name == "login.cpp" or "authenticate(" not in source and "requestAuthentication(" not in source, (name, "use loggedIn()")
    assert name == "login.cpp" or "http_username" not in source, name

# The update from an address takes its place before it answers, and gives it back.
start, task = body("startUpdate"), re.search(r"^const char \*updateFrom\(.*?^\}", code, re.M | re.S)[0]
assert start.index("fw::beginUpdate()") < start.index("409") < start.index("startJob(request, {updateFrom,")
assert start.count("fw::endUpdate()") == 1 and task.index("systemRestart(") < task.index("fw::endUpdate()")
assert code.count("Update.begin(") == 2 and code.count("{updateFrom,") == 1 and code.count("install(") == 2

# The task of the web server must not wait for another server: its watchdog restarts the device.
for name, source in text.items():
    assert name == "http_get.cpp" or not re.search(r"WiFiClient|HTTPClient|hostByName|\.connect\(", source), name
    assert name == "firmware_online.cpp" or "HttpGet " not in source or name.startswith("http_get"), name

# The library serves an event stream itself, so its route could not check the login.
assert "AsyncEventSource" not in code

# The guard sees a request before any route does.
start = code.index("void webService()")
assert code.index("guardRequests(async_server)", start) < code.index("async_server.on(", start)
print("Web route login passed, %d routes, %d public" % (len(routes), len(PUBLIC)))
