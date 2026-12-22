#undef NDEBUG
#include "config.h"
#include "login.h"
#include "login_limit.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <cstdio>

using fw::web::LoginLimit;

static unsigned checks = 0; // how often a password was looked at

bool checkBasicAuthentication(const char *hash, const char *, const char *) { return ++checks, !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *header, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return ++checks, std::strstr(header, "response=\"good\""); }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

static const std::string good = "Basic good", wrong = "Basic wrong";
static std::string digest(int nonce, int count, bool right)
{
    return "Digest username=\"admin\", cnonce=\"" + std::to_string(count) + "\", nonce=\"" + std::to_string(nonce) +
           "\", nc=" + std::to_string(count) + ", response=\"" + (right ? "good" : "bad") + "\"";
}

struct Answer
{
    int status;
    std::string text;
    bool has(const char *part) const { return text.find(part) != std::string::npos; }
};
static Answer talk(uint32_t address, const std::string &login, const std::string &method = "GET", const std::string &path = "/secret")
{
    AsyncClient::peer = address;
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = method + " " + path + " HTTP/1.1\r\nHost: a\r\n" + (login.empty() ? "" : "Authorization: " + login + "\r\n") + "\r\n";
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
        client->acknowledge();
    if (AsyncClient::alive)
        client->close();
    return {std::atoi(AsyncClient::output.c_str() + 9), AsyncClient::output};
}
static int status(uint32_t address, const std::string &login, const std::string &method = "GET") { return talk(address, login, method).status; }

static void testWaits()
{
    LoginLimit limit;
    uint32_t now = 0xffffff00u; // The clock starts again at zero soon.
    for (int i = 0; i < 4; ++i)
        limit.wrong(1, 0, now);
    assert(!limit.wait(1, 0, now));
    for (uint32_t pause : {2000, 4000, 8000, 16000, 32000, 60000, 60000, 60000})
    {
        limit.wrong(1, 0, now);
        assert(limit.wait(1, 0, now) == pause && limit.wait(1, 0, now + pause - 1) == 1);
        // Others do not wait, and the wait ends by itself.
        assert(!limit.wait(2, 0, now) && !limit.wait(1, 0, now + pause));
        now += pause;
    }
    for (int i = 0; i < 300; ++i)
        limit.wrong(1, 0, now);
    assert(limit.wait(1, 0, now) == LoginLimit::longestWait);
    // Forgotten after ten minutes.
    now += LoginLimit::forgetAfter;
    limit.wrong(1, 0, now);
    assert(!limit.wait(1, 0, now));
    // A new login ends it at once.
    for (int i = 0; i < 6; ++i)
        limit.wrong(1, 0, now);
    limit.right(1, 7, now);
    assert(!limit.wait(1, 0, now));
}

static void testLogins()
{
    LoginLimit limit;
    limit.right(1, 7, 0);
    const auto guess = [&] { for (int i = 0; i < 5; ++i) limit.wrong(1, 100 + i, 1000); };
    guess();
    // The open page goes on, and does not end the wait of the other one.
    assert(!limit.wait(1, 7, 1000) && limit.wait(1, 8, 1000) == 2000);
    limit.right(1, 7, 1000);
    assert(limit.wait(1, 8, 1000) == 2000);
    // The number of the login is worth nothing at another address, and nothing after a wrong password.
    for (int i = 0; i < 5; ++i)
        limit.wrong(2, 100, 1000);
    assert(limit.wait(2, 7, 1000));
    limit.wrong(1, 7, 1000);
    assert(limit.wait(1, 7, 1000));
    // Four logins are kept, the one unused for the longest time goes.
    LoginLimit many;
    for (uint32_t login = 1; login <= 4; ++login)
        many.right(1, login, login);
    many.right(1, 1, 5);
    many.right(1, 5, 6);
    for (int i = 0; i < 5; ++i)
        many.wrong(1, 0, 7);
    for (uint32_t login : {1, 3, 4, 5})
        assert(!many.wait(1, login, 7));
    assert(many.wait(1, 2, 7));
}

// More addresses than places share one count, so changing the address does not help.
static void testManyAddresses()
{
    LoginLimit limit;
    unsigned looked = 0;
    for (uint32_t address = 1; address <= 1000; ++address)
        for (int i = 0; i < 5; ++i)
            if (!limit.wait(address, 0, 1000))
                limit.wrong(address, 0, 1000), ++looked;
    assert(looked == 9 * 5);
    limit.right(500, 9, 1000);
    assert(!limit.wait(500, 9, 1000) && limit.wait(501, 0, 1000));
    // Later there is place again.
    assert(!limit.wait(501, 0, 1000 + LoginLimit::forgetAfter));
}

static void testServer()
{
    // Without a password the browser asks, however often.
    for (int i = 0; i < 20; ++i)
        assert(status(1, "") == 401 && status(1, "", "POST") == 401);
    assert(!checks && status(1, digest(1, 1, true)) == 200);
    checks = 0;
    // Each request counts once, although the guard and the route ask.
    for (int i = 0; i < 4; ++i)
        assert(status(1, wrong, i % 2 ? "POST" : "GET") == 401);
    assert(checks == 4);
    const Answer fifth = talk(1, wrong);
    assert(fifth.status == 429 && fifth.has("Retry-After: 2\r\n") && fifth.has("{\"error\":\"Too many wrong passwords. Try again in 2 s\",\"code\":\"login_wait\",\"seconds\":2}"));
    // Now not even the right one is looked at, so nobody learns that it is right.
    assert(status(1, good) == 429 && status(1, good, "POST") == 429 && checks == 5);
    assert(status(1, "") == 401 && status(2, good) == 200);
    // What is open to all stays open. The page of the owner goes on.
    assert(talk(1, wrong, "GET", "/open").status == 200);
    assert(status(1, digest(1, 2, true)) == 200 && status(1, digest(1, 3, true), "POST") == 200);
    assert(status(1, digest(2, 1, true)) == 429);
    testTime += 2000;
    assert(status(1, wrong) == 429);
    testTime += 3999;
    assert(status(1, good) == 429);
    testTime += 1;
    assert(status(1, good) == 200 && status(1, wrong) == 401);
}

static void testLogout()
{
    const auto logout = [](const std::string &login) { return talk(9, login, "GET", "/logout"); };
    // The browser first asks without its login, then with it, and forgets it.
    for (const std::string &login : {std::string(), digest(5, 1, true)})
    {
        const Answer answer = logout(login);
        assert(answer.status == 401 && answer.has("WWW-Authenticate: Digest ") && answer.has("You are logged out"));
    }
    // The same login does not come back in. One that the user types does, once.
    assert(logout(digest(5, 2, true)).status == 401 && logout(digest(6, 1, false)).status == 401);
    const Answer again = logout(digest(7, 1, true));
    assert(again.status == 302 && again.has("Location: /\r\n"));
    assert(logout(digest(7, 2, true)).status == 401 && status(9, digest(7, 3, true)) == 200);
    // Another client is not a part of it.
    assert(talk(8, digest(8, 1, true), "GET", "/logout").status == 401);
}

int main()
{
    testWaits();
    testLogins();
    testManyAddresses();
    auto &server = *new AsyncWebServer(80);
    fw::web::guardRequests(server);
    server.on("/secret", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!fw::web::loggedIn(request) || !fw::web::loggedIn(request))
            return fw::web::askLogin(request);
        request->send(200, "text/plain", "ok");
    });
    server.on("/logout", HTTP_GET, fw::web::endLogin);
    server.on("/open", HTTP_GET, [](AsyncWebServerRequest *request) { request->send(200, "text/plain", "ok"); });
    server.begin();
    testServer();
    testLogout();
    std::puts("Login and wait after wrong passwords passed");
}
