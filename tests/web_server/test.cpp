// Runs whole requests through the real web server library, with the guard in
// front of the routes as in the firmware.
#include "login.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>

// Never deleted, as in the firmware. The library does not own its handlers.
static AsyncWebServer &server = *new AsyncWebServer(80);
static unsigned handled = 0;
static std::string argument, uploaded;

bool checkBasicAuthentication(const char *hash, const char *name, const char *password)
{
    return String(hash) == String(name) + ":" + password;
}
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return "realm=\"asyncesp\""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

struct Answer
{
    int status;
    std::string text;
    size_t peak; // the most bytes held by strings during the request
    bool has(const char *part) const { return text.find(part) != std::string::npos; }
};

// Sends a request in packets of the usual size and then hangs up.
static Answer talk(const std::string &request, size_t packet = 1436)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    const size_t before = String::held;
    String::peak = before;
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    for (size_t at = 0; at < request.size() && AsyncClient::alive; at += packet)
    {
        std::vector<char> data(request.begin() + at, request.begin() + std::min(at + packet, request.size()));
        client->data(client->owner, client, data.data(), data.size());
    }
    const size_t peak = String::peak - before;
    if (AsyncClient::alive)
        client->close();
    assert(!AsyncClient::alive);
    assert(String::held == before);
    const std::string &text = AsyncClient::output;
    return {text.size() > 9 ? std::atoi(text.c_str() + 9) : 0, text, peak};
}

static std::string request(const char *line, const std::string &headers, const std::string &body = "")
{
    return std::string(line) + " HTTP/1.1\r\nHost: 192.168.1.5\r\n" + headers +
           (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
}

static const std::string login = "Authorization: Basic admin:pw\r\n";
static const std::string form = "Content-Type: application/x-www-form-urlencoded\r\n";
static const std::string parts = "Content-Type: multipart/form-data; boundary=XX\r\n";

static std::string part(const std::string &name, const std::string &value, bool file = false)
{
    return "--XX\r\nContent-Disposition: form-data; name=\"" + name + "\"" +
           (file ? "; filename=\"f.bin\"\r\nContent-Type: application/octet-stream" : "") + "\r\n\r\n" + value + "\r\n";
}

static void testForms()
{
    const std::string body = part("name", "value") + part("data", std::string(5000, 'x'), true) + "--XX--\r\n";
    for (size_t packet : {1u, 7u, 1436u})
    {
        handled = 0;
        uploaded.clear();
        assert(talk(request("POST /save", login + form, "name=a+b%21&x=1"), packet).status == 200);
        assert(handled == 1 && argument == "a b!");
        assert(talk(request("POST /save", login + parts, body), packet).status == 200);
        assert(handled == 2 && argument == "value" && uploaded.length() == 5000);
    }
    assert(talk(request("GET /save", login)).status == 200 && handled == 3);
}

// Nothing a client sends before its login may be stored without a limit.
static void testBodyWithoutLogin()
{
    handled = 0;
    uploaded.clear();
    const std::string big(1 << 20, 'x');
    for (const char *path : {"POST /save", "POST /none"})
        for (const std::string &sent : {request(path, form, "name=" + big), request(path, parts, part("name", big) + "--XX--\r\n"),
                                        request(path, parts, part("data", big, true) + "--XX--\r\n"),
                                        request(path, parts, "--XX\r\n" + big)})
        {
            const Answer answer = talk(sent);
            assert(answer.status == 401 && answer.has("WWW-Authenticate") && answer.peak < 4096);
        }
    // A body makes a GET a form as well.
    for (const std::string &headers : {std::string(), login})
    {
        const Answer answer = talk(request("GET /save", headers + form, "name=" + big));
        assert(answer.status == 405 && answer.peak < 4096);
    }
    assert(!handled && !uploaded.length());
    assert(talk(request("POST /save", login + form + "Origin: http://evil.example\r\n", "name=a")).status == 403);
    assert(!handled);
}

// The head comes before any login check. Its size, its lines and the arguments
// in its address are limited, because each of them takes heap.
static void testHead()
{
    const auto refused = [](const std::string &head) {
        for (size_t packet : {1u, 1436u})
        {
            handled = 0;
            const Answer answer = talk(head, packet);
            if (answer.status != 431 || handled || answer.peak > 16384)
                return false;
        }
        return true;
    };
    const std::string big(1 << 16, 'x');
    // An empty first line must not close the client while its data is in use.
    assert(refused("\r\n"));
    assert(refused("\r\n" + request("GET /save", login)));
    assert(refused(big));
    assert(refused("GET /save?" + big + " HTTP/1.1\r\n"));
    assert(refused(request("GET /save", login + "X-Long: " + big + "\r\n")));
    std::string lines, arguments;
    for (int i = 0; i < 2000; ++i)
        lines += "x\n";
    assert(refused(request("GET /save", login + lines)));
    for (int i = 0; i < 1000; ++i)
        arguments += "a&";
    assert(refused(request(("GET /app?" + arguments).c_str(), login)));

    // What a browser sends still passes.
    lines.clear();
    for (int i = 0; i < 30; ++i)
        lines += "X-Header-" + std::to_string(i) + ": " + std::string(80, 'v') + "\r\n";
    for (size_t packet : {1u, 1436u})
        assert(talk(request("GET /save", login + lines), packet).status == 200);
    // The body does not count.
    assert(talk(request("POST /save", login + form, "name=" + std::string(20000, 'x'))).status == 200);
}

// A 304 has no body, and its length would be that of the 200 (RFC 9110, 8.6).
static void testNotModified()
{
    const Answer same = talk(request("GET /same", ""));
    assert(same.status == 304 && same.has("ETag: \"1\"\r\n") && !same.has("Content-Length"));
    assert(same.text.substr(same.text.size() - 4) == "\r\n\r\n");
    assert(talk(request("GET /none", "")).has("Content-Length: 0\r\n"));
}

int main()
{
    fw::web::guardRequests(server);
    server.on("/save", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request) {
        ++handled;
        argument = request->arg("name").c_str();
        request->send(200, "text/plain", "saved");
    }, [](AsyncWebServerRequest *, const String &, size_t, uint8_t *data, size_t size, bool) {
        uploaded.append(reinterpret_cast<const char *>(data), size);
    });
    server.on("/same", HTTP_GET, [](AsyncWebServerRequest *request) {
        AsyncWebServerResponse *response = request->beginResponse(304);
        response->addHeader("ETag", "\"1\"");
        request->send(response);
    });
    server.onNotFound([](AsyncWebServerRequest *request) { request->send(404); });
    server.begin();
    testForms();
    testBodyWithoutLogin();
    testHead();
    testNotModified();
    std::puts("Web server requests passed");
}
