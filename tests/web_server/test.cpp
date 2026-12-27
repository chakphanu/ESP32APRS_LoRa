// Runs whole requests through the real web server library, with the guard in
// front of the routes as in the firmware.
#include "login.h"
#include "api_reply.h"
#include "request_guard.h"
#include <AsyncEventSource.h>
#include <AsyncWebSocket.h>
#include <ESPAsyncWebServer.h>

// Never deleted, as in the firmware. The library does not own its handlers.
static AsyncWebServer &server = *new AsyncWebServer(80);
static unsigned handled = 0;
void *pxCurrentTCB = &handled; // the one task, for the locks of the library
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
        client->receive(data.data(), data.size());
    }
    const size_t peak = String::peak - before;
    if (AsyncClient::alive)
        client->close();
    assert(!AsyncClient::alive);
    assert(String::held == before);
    const std::string &text = AsyncClient::output;
    return {text.size() > 9 ? std::atoi(text.c_str() + 9) : 0, text, peak};
}

static std::string request(const std::string &line, const std::string &headers, const std::string &body = "")
{
    return line + " HTTP/1.1\r\nHost: 192.168.1.5\r\n" + headers +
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

// A boundary ends a part. What follows it can only be another part or the end:
// the parser must not go back into a part that it has already handed over.
static void testAfterBoundary()
{
    for (const bool file : {true, false})
        for (const char *after : {"Y", "-Y", "\rY", "\r\r\n", " \r\n"})
        {
            const std::string body = "--XX\r\nContent-Disposition: form-data; name=\"data\"" +
                                     std::string(file ? "; filename=\"f\"" : "") + "\r\n\r\nabc\r\n--XX" + after +
                                     std::string(3000, 'z') + "\r\n--XX--\r\n";
            for (size_t packet : {1u, 100u, 1436u})
            {
                uploaded.clear();
                const int status = talk(request("POST /save", login + parts, body), packet).status;
                // After a dash the library expects the end, and more bytes get no answer.
                assert(status == 200 || (after[0] == '-' && !status));
                assert(uploaded == (file ? "abc" : ""));
            }
        }
}

// Text is a form only when it starts with a name and '='. The look at its start
// ends with the packet.
static void testPlainText()
{
    const std::string text = "Content-Type: text/plain\r\n";
    for (const char *body : {"a", "ab", "abc", "abcd", "abcde", "name", "a&", "{\"name\":1}", "[1]", "=", "a{b=1"})
        for (size_t packet : {1u, 2u, 3u, 1436u})
        {
            argument = "none";
            assert(talk(request("POST /save", login + text, body), packet).status == 200 && argument == "");
        }
    for (const char *body : {"name=a", "name=a&x=1"})
    {
        assert(talk(request("POST /save", login + text, body)).status == 200 && argument == "a");
    }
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
    assert(refused(request("GET /app?" + arguments, login)));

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

// No part of a request may close the client while its data is in use, wherever
// the packets end.
static void testEverySplit()
{
    const std::string body = part("name", "value") + part("data", "file", true) + "--XX--\r\n";
    struct
    {
        std::string request;
        int status;
    } const cases[] = {
        {"\r\n", 431}, {"\r\n\r\n", 431}, {"\n" + request("GET /save", login), 431}, {"GET\r\n\r\n", 0},
        {request("GET /save?" + std::string(5000, 'x'), ""), 431},
        {request("GET /save", "", ""), 200}, {request("GET /none", ""), 404}, {request("GET /missing", ""), 404},
        {request("POST /save", form, "name=a"), 401}, {request("POST /save", parts, body), 401},
        {request("POST /save", login + form + "Expect: 100-continue\r\n", "name=a"), 100},
        {request("POST /save", login + parts, body), 200}, {request("GET /save", form, "name=a"), 405},
        {request("GET /ws", "Upgrade: websocket\r\n"), 400},
        {request("GET /ws", "Upgrade: websocket\r\nSec-WebSocket-Version: 1\r\nSec-WebSocket-Key: a\r\n"), 400},
    };
    for (const auto &[text, status] : cases)
        for (size_t at = 1; at <= text.size(); ++at)
        {
            const int got = talk(text, at).status;
            assert(!status || got == status);
        }
}

static void testEventStream()
{
    const Answer answer = talk(request("GET /open", "Accept: text/event-stream\r\n"));
    assert(answer.status == 200 && answer.has("text/event-stream"));
}

static const std::string upgrade = "Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: a\r\n";
static AsyncWebSocket &socket = *new AsyncWebSocket("/ws");

static AsyncClient *openSocket()
{
    auto *client = new AsyncClient;
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = request("GET /ws", upgrade);
    client->receive(&text[0], text.size());
    client->acknowledge(); // The library makes the socket when the answer has arrived.
    assert(AsyncClient::alive == 1 && socket.count() == 1);
    return client;
}

// A frame of a browser, which masks its payload.
static std::string frame(int opcode, const std::string &payload)
{
    std::string text{char(0x80 | opcode), char(0x80 | payload.size()), 1, 2, 3, 4};
    for (size_t i = 0; i < payload.size(); ++i)
        text += char(payload[i] ^ (i % 4 + 1));
    return text;
}

// Any client can open the socket. Its frames may end anywhere and lie about
// their length, but only the bytes of the packet are used.
static void testSocketFrames()
{
    const std::string huge("\x81\xff\0\0\0\1\0\0\0\0\1\2\3\4", 14), longer("\x81\xfe\x7f\xff\1\2\3\4", 8);
    const std::string all[] = {frame(1, "text"), frame(1, ""), frame(9, "ping"), frame(2, std::string(125, 'x')),
                               frame(8, ""), frame(8, "\x0f"), frame(8, "\x0f\xa1reason"), huge, huge + "text", longer + "text"};
    for (const std::string &sent : all)
        for (size_t at = 1; at <= sent.size(); ++at)
        {
            auto *client = openSocket();
            for (const std::string &part : {sent.substr(0, at), sent.substr(at)})
                if (!part.empty())
                {
                    std::vector<char> data(part.begin(), part.end());
                    client->receive(data.data(), data.size());
                }
            assert(AsyncClient::alive == 1);
            client->close();
            assert(!AsyncClient::alive && !socket.count());
        }
}

static void testSocketClose()
{
    const std::string bye = frame(8, "\x03\xe8");
    for (const std::string &sent : {bye + bye, bye + bye + frame(1, "text"), frame(1, "text") + bye})
        for (const bool together : {true, false})
        {
            auto *client = openSocket();
            for (size_t at = 0; at < sent.size();)
            {
                const size_t size = together ? sent.size() : 6 + (sent[at + 1] & 127);
                std::vector<char> data(sent.begin() + at, sent.begin() + at + size);
                client->receive(data.data(), data.size());
                at += size;
            }
            // The client closes when the answer to the close frame has arrived.
            assert(AsyncClient::alive == 1);
            client->acknowledge();
            assert(!AsyncClient::alive && !socket.count());
        }
}

static std::weak_ptr<char[]> heldReply;

static void testShortResponse()
{
    const auto start = [](const char *path, size_t limit, int refuse) {
        auto *client = new AsyncClient;
        AsyncServer::last->accept(AsyncServer::last->owner, client);
        client->refuseAfter = refuse;
        client->writeLimit = limit;
        AsyncClient::output.clear();
        std::string line = request(std::string("GET ") + path, login);
        client->receive(line.data(), line.size());
        return client;
    };
    for (const char *path : {"/fixed", "/chunks", "/same", "/missing"}) {
        std::string reference;
        for (const auto limit : {5744, 17}) {
            for (int refuse : {-1, 0, 1}) {
                auto *client = start(path, limit, refuse);
                for (unsigned i = 0; i < 1000 && AsyncClient::alive; ++i) {
                    if (client->unacked) client->acknowledge();
                    else client->poll();
                }
                assert(heldReply.expired());
                if (reference.empty()) {
                    reference = AsyncClient::output;
                    const char *status = path[1] == 's' ? "304" : path[1] == 'm' ? "404" : "200";
                    assert(reference.substr(9, 3) == status && reference.find("\r\n\r\n") != std::string::npos);
                    if (path[1] == 'f') assert(reference.find(std::string(6200, 'x')) != std::string::npos);
                    if (path[1] == 'c') assert(reference.find("abcdef") != std::string::npos);
                }
                assert(reference == AsyncClient::output);
                assert(!AsyncClient::alive); // The server sent FIN after the last ACK.
            }
        }
    }
    auto *client = start("/fixed", 0, -1);
    assert(!heldReply.expired());
    testTime += 10001;
    client->poll();
    assert(!AsyncClient::alive && heldReply.expired());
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
    // As beginResponse() answers for a file that does not exist.
    server.on("/missing", HTTP_GET, [](AsyncWebServerRequest *request) { request->send(static_cast<AsyncWebServerResponse *>(nullptr)); });
    server.on("/fixed", HTTP_GET, [](AsyncWebServerRequest *request) {
        std::shared_ptr<char[]> text(new char[6200]);
        memset(text.get(), 'x', 6200);
        heldReply = text;
        fw::web::sendText(request, text, 6200);
    });
    server.on("/chunks", HTTP_GET, [](AsyncWebServerRequest *request) {
        std::shared_ptr<char[]> text(new char[6]);
        memcpy(text.get(), "abcdef", 6);
        heldReply = text;
        request->send(request->beginChunkedResponse("application/json",
            [text, next = size_t{0}](uint8_t *out, size_t room, size_t index) mutable -> size_t {
                assert(next == index);
                const size_t count = std::min(room, 6 - index);
                memcpy(out, text.get() + next, count);
                next += count;
                return count;
            }));
    });
    server.addHandler(&socket);
    server.addHandler(new AsyncEventSource("/open"));
    server.onNotFound([](AsyncWebServerRequest *request) { request->send(404); });
    server.begin();
    testForms();
    testAfterBoundary();
    testPlainText();
    testBodyWithoutLogin();
    testHead();
    testNotModified();
    testEventStream();
    testEverySplit();
    testSocketFrames();
    testSocketClose();
    testShortResponse();
    std::puts("Web server requests passed");
}
