#undef NDEBUG
#include "config.h"
#include "login.h"
#include "login_limit.h"
#include "login_nonces.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <cstdio>
#include <mbedtls/md5.h>

using fw::web::LoginLimit;
using fw::web::LoginNonces;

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

static std::string hash(const std::string &text)
{
    mbedtls_md5_context context;
    uint8_t bytes[16];
    mbedtls_md5_starts(&context);
    mbedtls_md5_update(&context, reinterpret_cast<const uint8_t *>(text.data()), text.size());
    mbedtls_md5_finish(&context, bytes);
    std::string out;
    char digits[3];
    for (uint8_t byte : bytes)
        out += (snprintf(digits, sizeof(digits), "%02x", byte), digits);
    return out;
}

static std::string between(const std::string &text, const std::string &start, char end)
{
    const size_t at = text.find(start);
    return at == std::string::npos ? "" : text.substr(at + start.size(), text.find(end, at + start.size()) - at - start.size());
}

// What a browser remembers of a login.
struct Browser
{
    uint32_t address;
    std::string password = "pw", nonce = "";
    unsigned count = 0, asked = 0;

    std::string header(const std::string &method = "GET", const std::string &path = "/secret")
    {
        char number[9];
        snprintf(number, sizeof(number), "%08x", ++count);
        return "Digest username=\"admin\", realm=\"asyncesp\", nonce=\"" + nonce + "\", uri=\"" + path + "\", response=\"" +
            hash(hash("admin:asyncesp:" + password) + ":" + nonce + ":" + number + ":abc:auth:" + hash(method + ":" + path)) +
            "\", qop=auth, nc=" + number + ", cnonce=\"abc\"";
    }
    // It enters the password at each question, and asks nobody if the device says stale.
    Answer get(const std::string &method = "GET", const std::string &path = "/secret")
    {
        Answer answer = nonce.empty() ? talk(address, "", method, path) : talk(address, header(method, path), method, path);
        for (int i = 0; i < 2 && answer.status == 401; ++i)
        {
            asked += !answer.has("stale=true");
            nonce = between(answer.text, "nonce=\"", '"');
            count = 0;
            answer = talk(address, header(method, path), method, path);
        }
        return answer;
    }
};
static const std::string good = "Basic YWRtaW46cHc=", wrong = "Basic YWRtaW46eHg=";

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

// More addresses than places push each other out. They cannot keep a new one out.
static void testManyAddresses()
{
    LoginLimit limit;
    for (uint32_t address = 1; address <= LoginLimit::places; ++address)
        for (int i = 0; i < 5; ++i)
            limit.wrong(address, 0, 1000 + address);
    assert(limit.wait(1, 0, 1100) && limit.wait(LoginLimit::places, 0, 1100) && !limit.wait(500, 0, 1100));
    limit.wrong(1, 0, 1099); // so 2 is the oldest one
    limit.wrong(500, 0, 1100);
    assert(!limit.wait(500, 0, 1100) && !limit.wait(2, 0, 1100) && limit.wait(1, 0, 1100) && limit.wait(3, 0, 1100));
    // One of them alone waits as before.
    for (int i = 0; i < 4; ++i)
        limit.wrong(500, 0, 1100);
    assert(limit.wait(500, 0, 1100) == 2000 && limit.wait(3, 0, 1100));
    limit.right(500, 9, 1100);
    assert(!limit.wait(500, 1, 1100));
}

static void testNonces()
{
    using Use = LoginNonces::Use;
    LoginNonces nonces;
    uint32_t now = 0xffffff00u; // The clock starts again at zero soon.
    assert(nonces.use(7, 1, 1, now) == Use::Refused && nonces.use(0, 1, 1, now) == Use::Refused);
    nonces.give(7, now);
    assert(nonces.use(7, 0, 1, now) == Use::Refused && nonces.use(7, 3, 1, now) == Use::Good);
    // The requests overtake each other, but each one counts once.
    for (uint32_t count : {4, 1, 6, 5, 2, 70, 68, 7})
        assert(nonces.use(7, count, 1, now + 1000) == Use::Good);
    for (uint32_t count : {3, 4, 1, 6, 5, 2, 70, 68, 7, 0})
        assert(nonces.use(7, count, 1, now + 1000) == Use::Refused);
    assert(nonces.use(7, 1000, 1, now) == Use::Good && nonces.use(7, 936, 1, now) == Use::Refused && nonces.use(7, 937, 1, now) == Use::Good);
    assert(nonces.use(7, 1001, 1, now + LoginNonces::lifetime - 1) == Use::Good && nonces.use(7, 1002, 1, now + LoginNonces::lifetime) == Use::Refused);
    // One that nobody used ends as well, and one that was taken away.
    nonces.give(8, now);
    nonces.give(9, now);
    assert(nonces.use(8, 1, 1, now + LoginNonces::lifetime) == Use::Refused && nonces.use(9, 1, 1, now) == Use::Good);
    nonces.remove(2);
    assert(nonces.use(9, 2, 1, now) == Use::Good);
    nonces.remove(1);
    assert(nonces.use(9, 3, 1, now) == Use::Refused);
    // The first request after the question at LOG OUT is told apart, only that one.
    nonces.give(9, now, true);
    assert(nonces.use(9, 1, 1, now) == Use::AfterLogout && nonces.use(9, 2, 1, now) == Use::Good);
    nonces.remove(1);
    // Questions without a password do not push out a login. Eight logins are kept, the one
    // unused for the longest time goes.
    nonces.give(10, now);
    assert(nonces.use(10, 1, 1, now) == Use::Good);
    for (uint64_t id = 100; id < 1000; ++id)
        nonces.give(id, now);
    assert(nonces.use(10, 2, 1, now + 1) == Use::Good && nonces.use(983, 1, 1, now) == Use::Refused);
    for (uint64_t id = 984; id < 992; ++id)
        assert(nonces.use(id, 1, 1, now + 2) == Use::Good);
    assert(nonces.use(10, 3, 1, now + 3) == Use::Refused && nonces.use(984, 2, 1, now + 3) == Use::Good);
}

static void testServer()
{
    // Without a password the browser asks, however often.
    for (int i = 0; i < 20; ++i)
        assert(status(1, "") == 401 && status(1, "", "POST") == 401);
    Browser owner{1};
    assert(owner.get().status == 200 && owner.asked == 1);
    // Each request counts once, although the guard and the route ask.
    for (int i = 0; i < 4; ++i)
        assert(status(1, wrong, i % 2 ? "POST" : "GET") == 401);
    const Answer fifth = talk(1, wrong);
    assert(fifth.status == 429 && fifth.has("Retry-After: 2\r\n") && fifth.has("{\"error\":\"Too many wrong passwords. Try again in 2 s\",\"code\":\"login_wait\",\"seconds\":2}"));
    // Now not even the right one is looked at, so nobody learns that it is right.
    assert(status(1, good) == 429 && status(1, good, "POST") == 429);
    assert(status(1, "") == 401 && status(2, good) == 200);
    // What is open to all stays open. The page of the owner goes on.
    assert(talk(1, wrong, "GET", "/open").status == 200);
    assert(owner.get().status == 200 && owner.get("POST").status == 200 && owner.asked == 1);
    assert(Browser{1}.get().status == 429);
    testTime += 2000;
    assert(status(1, wrong) == 429);
    testTime += 3999;
    assert(status(1, good) == 429);
    testTime += 1;
    assert(status(1, good) == 200 && status(1, wrong) == 401);
}

// A header that somebody has overheard opens nothing.
static void testOverheard()
{
    Browser owner{20};
    assert(owner.get("GET", "/download?a=b%20c&d").status == 200);
    const std::string heard = owner.header();
    assert(status(20, heard) == 200);
    const auto refused = [](const Answer &answer) { return answer.status == 401 && !answer.has("\r\n\r\nok"); };
    assert(refused(talk(20, heard)) && refused(talk(21, heard)));
    const auto with = [](std::string text, const std::string &old, const std::string &now) { return text.replace(text.find(old), old.size(), now); };
    // Not for another address or method, not even the first time.
    std::string unused = owner.header();
    assert(refused(talk(21, unused, "POST")) && refused(talk(21, unused, "GET", "/download?a=1")));
    assert(refused(talk(21, with(unused, "uri=\"/secret\"", "uri=\"/download?a=1\""), "GET", "/download?a=1")));
    // One field for this check and another one for the library.
    assert(refused(talk(22, heard + ", x=\"nc=000000ff\"")));
    for (const char *trick : {"Digest nc=000000ff, ", "Digest nc=000000ff,\t", "Digest nonce=\"0123456789abcdef\", "})
        assert(refused(talk(22, with(heard, "Digest ", trick))));
    assert(refused(talk(23, with(heard, "nc=", "nc=000000ff,\tnc="))) && refused(talk(23, with(heard, "nc=", "xx="))));
    assert(owner.get().status == 200 && owner.asked == 1);
    // Requests that overtake each other are fine, a second time is not.
    std::vector<std::string> some;
    for (int i = 0; i < 6; ++i)
        some.push_back(owner.header());
    for (int i : {5, 0, 3, 1, 4, 2})
        assert(status(20, some[i]) == 200);
    assert(refused(talk(20, some[3])));
}

// Only one header of the one known form is looked at: what this check reads is what is hashed.
static void testForms()
{
    Browser owner{50};
    assert(owner.get().status == 200);
    static uint32_t next = 100;
    // Each try from an address of its own, so none of them has to wait.
    const auto opens = [](const std::string &header) { return talk(next++, header).status != 401; };
    const auto with = [](std::string text, const std::string &old, const std::string &now) { return text.replace(text.find(old), old.size(), now); };
    const std::string heard = owner.header();
    assert(status(50, heard) == 200);
    int open = 0;
    const auto refused = [&](const char *what, const std::string &header) {
        if (opens(header))
            open += std::fprintf(stderr, "accepted: %s\n", what) > 0;
    };
    // A form that only the library understands would skip the uri, the nonce and the count.
    refused("Digest<TAB>", with(heard, "Digest ", "Digest\t"));
    refused("DigestX", with(heard, "Digest ", "DigestX"));
    refused("digest", with(heard, "Digest ", "digest "));
    refused("two headers, junk first", "x\r\nAuthorization: " + heard);
    refused("two headers, right twice", good + "\r\nauthorization: " + good);
    refused("basic", with(good, "Basic ", "basic "));
    refused("BasicX", with(good, "Basic ", "BasicX"));
    // An unbalanced quote: the library drops the last character, so the hash still matches.
    const size_t at = heard.find("nc=") + 3;
    const std::string nc = heard.substr(at, 8);
    for (const char *digit : {"1", "2", "3"})
        refused("nc with one quote", std::string(heard).replace(at, 8, "\"" + nc + digit));
    refused("nc quoted", std::string(heard).replace(at, 8, "\"" + nc + "\""));
    // The same with a new login, so that only the form is wrong.
    const auto fresh = [&](const char *what, const std::string &old, const std::string &now) {
        refused(what, with(owner.header(), old, now));
    };
    fresh("nc of nine digits", "nc=", "nc=0");
    fresh("nc with a sign", "nc=0", "nc=+");
    fresh("unknown field", "qop=auth", "qop=auth, x=1");
    fresh("field twice", "qop=auth", "qop=auth, qop=auth");
    fresh("empty field", "qop=auth", "qop=auth,, x=1");
    fresh("comma at the end", "cnonce=\"abc\"", "cnonce=\"abc\",");
    fresh("tab between fields", ", qop", ",\tqop");
    fresh("space before the comma", ", qop", " , qop");
    fresh("two spaces", "Digest ", "Digest  ");
    fresh("space at =", "qop=", "qop =");
    fresh("name in capitals", "qop=", "QOP=");
    fresh("text after a quote", "\"abc\"", "\"abc\"x");
    fresh("quote not closed", "\"abc\"", "\"abcx");
    fresh("no cnonce", ", cnonce=\"abc\"", "");
    fresh("no uri", "uri=\"/secret\", ", "");
    assert(!open);
    // The forms of curl and of other clients: another order, and qop in quotes.
    assert(status(50, with(owner.header(), "qop=auth", "qop=\"auth\"")) == 200);
    assert(status(50, with(with(owner.header(), ", qop=auth", ""), "Digest ", "Digest qop=auth, ")) == 200);
    assert(status(50, with(owner.header(), "qop=auth", "qop=auth, algorithm=MD5, opaque=\"o\"")) == 200);
    assert(status(51, good) == 200);
}

// A nonce that has ended, or that a restart has made unknown, costs one more request and no question.
static void testRenewal()
{
    Browser owner{30};
    assert(owner.get().status == 200 && owner.asked == 1);
    for (int i = 0; i < 3; ++i)
    {
        testTime += LoginNonces::lifetime;
        assert(owner.get(i % 2 ? "POST" : "GET").status == 200 && owner.asked == 1);
    }
    owner.nonce = "00000000deadbeef";
    const Answer once = talk(30, owner.header());
    assert(once.status == 401 && once.has("stale=true") && owner.get().status == 200 && owner.asked == 1);
    // With a wrong password it is a question.
    owner.password = "old";
    const Answer other = talk(30, owner.header());
    assert(other.status == 401 && !other.has("stale"));
}

// The guard looks at a request when its headers are there, the route after its body. Others
// come in between.
static void testInterleaved()
{
    Browser owner{40};
    assert(owner.get().status == 200);
    AsyncClient::peer = 40;
    auto *slow = new AsyncClient;
    AsyncServer::last->accept(AsyncServer::last->owner, slow);
    std::string head = "POST /secret HTTP/1.1\r\nHost: a\r\nContent-Type: text/plain\r\nContent-Length: 2\r\nAuthorization: " + owner.header("POST") + "\r\n\r\n", rest = "ab";
    slow->receive(&head[0], head.size());
    for (int i = 0; i < 100; ++i)
    {
        const std::string text = "GET /secret HTTP/1.1\r\nHost: a\r\nAuthorization: " + owner.header() + "\r\n\r\n";
        std::string copy = text;
        auto *client = new AsyncClient;
        AsyncServer::last->accept(AsyncServer::last->owner, client);
        client->receive(&copy[0], copy.size());
        client->close();
    }
    AsyncClient::output.clear();
    slow->receive(&rest[0], rest.size());
    assert(AsyncClient::output.find("HTTP/1.1 200") == 0);
    slow->close();
}

static void testLogout()
{
    // As a browser does it: without its login or with it, and at the first question it sends the
    // password that it knows. Only a second question goes to the user.
    const auto logout = [](Browser &owner, bool sends) {
        const auto ask = [&](const std::string &header) {
            const Answer answer = talk(9, header, "GET", "/logout");
            if (answer.status == 401)
            {
                assert(answer.has("WWW-Authenticate: Digest ") && answer.has("You are logged out") && !answer.has("stale"));
                owner.nonce = between(answer.text, "nonce=\"", '"');
                owner.count = 0;
            }
            return answer.status;
        };
        assert(ask(sends ? owner.header("GET", "/logout") : "") == 401);
        if (!sends)
            assert(ask(owner.header("GET", "/logout")) == 401);
    };
    // As often as the user likes, and the nonces of the login open nothing any more.
    for (int i = 0; i < 6; ++i)
    {
        Browser owner{9};
        assert(owner.get().status == 200 && owner.get().status == 200 && owner.asked == 1);
        const std::string before = owner.header();
        logout(owner, i % 2);
        assert(status(9, before) == 401);
        // Who enters the password at the question is in again, and can log out again.
        const Answer again = talk(9, owner.header("GET", "/logout"), "GET", "/logout");
        assert(again.status == 302 && again.has("Location: /\r\n") && status(9, owner.header()) == 200);
        logout(owner, true);
        // A wrong password there is asked again.
        owner.password = "no";
        assert(talk(9, owner.header("GET", "/logout"), "GET", "/logout").status == 401);
    }
    // An old nonce does not make it a login by itself.
    Browser old{9};
    old.nonce = "00000000deadbeef";
    logout(old, true);
}

int main()
{
    testWaits();
    testLogins();
    testManyAddresses();
    testNonces();
    auto &server = *new AsyncWebServer(80);
    fw::web::guardRequests(server);
    for (const char *path : {"/secret", "/download"})
        server.on(path, HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request) {
            if (!fw::web::loggedIn(request) || !fw::web::loggedIn(request))
                return fw::web::askLogin(request);
            request->send(200, "text/plain", "ok");
        });
    server.on("/logout", HTTP_GET, fw::web::endLogin);
    server.on("/open", HTTP_GET, [](AsyncWebServerRequest *request) { request->send(200, "text/plain", "ok"); });
    server.begin();
    testServer();
    testOverheard();
    testForms();
    testRenewal();
    testInterleaved();
    testLogout();
    std::puts("Login and wait after wrong passwords passed");
}
