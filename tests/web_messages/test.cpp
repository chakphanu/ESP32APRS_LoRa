#include "api_messages.h"
#include "app/power_activity.h"
#include "history.h"
#include "message.h"
#include "message_cipher.h"
#include "request_guard.h"
#include <ESPAsyncWebServer.h>
#include <cstdio>
#include <iostream>

Configuration config;
uint16_t msgID = 0;
static msgType rows[PKGLISTSIZE];
msgType *msgQueue = rows;
static AsyncWebServer &server = *new AsyncWebServer(80);
static std::string calls;
static const std::string login = "Authorization: Basic good\r\n";
using fw::messages::SendResult;
static SendResult sendResult = SendResult::Queued;

SendResult fw::messages::queueMessage(const char *addressee, const char *message, bool encrypt)
{
    calls += std::string(addressee) + "|" + message + "|" + (encrypt ? "1" : "0") + "\n";
    return sendResult;
}
bool fw::messages::parseKey(const char *text, MessageKey &) { return std::strlen(text) == 32; }
void fw::power::noteStandbyActivity() {}
bool checkBasicAuthentication(const char *hash, const char *, const char *) { return !std::strcmp(hash, "good"); }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

static std::string talk(const std::string &start, const std::string &body = "", const std::string &headers = login)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = start + " HTTP/1.1\r\nHost: a\r\nContent-Type: application/json\r\n" + headers +
                       (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
    client->receive(&text[0], text.size());
    for (int i = 0; i < 1000 && AsyncClient::alive; ++i)
        client->acknowledge();
    if (AsyncClient::alive)
        client->close();
    return AsyncClient::output;
}

// The status and the body, with the chunks put together.
static std::string answer(const std::string &start, const std::string &body = "", const std::string &headers = login)
{
    const std::string all = talk(start, body, headers);
    const size_t end = all.find("\r\n\r\n");
    std::string text = all.substr(end + 4);
    if (all.find("chunked") < end)
    {
        std::string whole;
        for (size_t at = 0;;)
        {
            const size_t size = std::stoul(text.substr(at), nullptr, 16), start = text.find("\r\n", at) + 2;
            if (!size)
                break;
            whole += text.substr(start, size);
            at = start + size + 2;
        }
        text = whole;
    }
    if (!text.empty() && text[0] == '{')
        printf("%s\n", text.c_str());
    return all.substr(9, 3) + " " + text;
}
static std::string post(const std::string &body) { return answer("POST /api/v1/messages", body); }
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

static void testLogin()
{
    assert(talk("GET /api/v1/messages", "", "").substr(9, 3) == "401");
    assert(talk("GET /api/v1/messages?seen=1", "", "").substr(9, 3) == "401");
    assert(talk("POST /api/v1/messages", "{\"to\":\"A\",\"text\":\"b\"}", "").substr(9, 3) == "401");
    assert(talk("POST /api/v1/messages", "{\"to\":\"A\",\"text\":\"b\"}", login + "Origin: http://b\r\n").substr(9, 3) == "403");
    assert(calls.empty());
}

static void testTable()
{
    using namespace fw::messages;
    config.timeZone = 5.5F;
    config.msg_retry = 3;
    const std::string path = "GET /api/v1/messages";
    assert(answer(path) == "200 {\"version\":4294967290,\"time_zone\":5.50,\"retries\":3,\"messages\":[]}");
    assert(answer(path + "?seen=4294967290") == "200 {\"version\":4294967290}");
    assert(has(answer(path + "?seen="), "messages") && has(answer(path + "?seen=1"), "messages"));

    const std::string body(255, '\1');
    for (int i = 0; i < PKGLISTSIZE; ++i)
        assert(pkgMsgUpdate("\"\"\"\"\"\"\"\"\"", body, 65535 - i, 99) == i);
    std::string all = answer(path + "?seen=4294967290");
    size_t count = 0;
    for (size_t at = 0; (at = all.find("\"state\":\"waiting\",\"left\":99", at)) != std::string::npos; ++at)
        ++count;
    assert(count == PKGLISTSIZE && has(all, "\"version\":24,"));

    for (auto &row : rows)
    {
        delete[] row.text;
        row = {};
    }
    pkgMsgUpdate("N0CALL-1", "<b>one</b>", 7, -2);
    pkgMsgUpdate("N0CALL-1", "two", 8, 0);
    const int pending = pkgMsgUpdate("N0CALL-1", "three", 9, awaitingQueue);
    assert(pending == 2);
    finishEnqueue(pending, 9, true, config.msg_retry);
    config.msg_retry = 1;
    int index = pending;
    Retry retry;
    const time_t now = rows[pending].time;
    assert(readNextRetry(index, now, 0, retry) && retryIsCurrent(index, now, 0, retry));
    finishRetry(index, now, retry, RetryResult::Consumed);
    Incoming message{};
    message.number = "1aB";
    storeReceived("N0CALL-2", message, "four \"&'");
    message.number = "";
    storeReceived("N0CALL-2", message, "five");
    all = answer(path);
    assert(has(all, "\"call\":\"N0CALL-1\",\"text\":\"<b>one</b>\",\"state\":\"sent\",\"number\":7},{"));
    assert(has(all, "\"text\":\"two\",\"state\":\"failed\",\"number\":8},{") && has(all, "\"text\":\"three\",\"state\":\"waiting\",\"left\":2,\"retries\":3,\"number\":9},{"));
    assert(has(all, "\"call\":\"N0CALL-2\",\"text\":\"four \\\"&'\",\"state\":\"received\",\"number\":\"1aB\"},{") && has(all, "\"text\":\"five\",\"state\":\"received\",\"number\":\"\"}]}"));
    msgQueue = nullptr;
    assert(answer(path).substr(0, 3) == "503");
    msgQueue = rows;
}

static void testSend()
{
    const std::string good = "{\"to\":\"N0CALL-10\",\"text\":\"Hello \\\"you\\\"\"}";
    const auto refused = [](const char *why, const char *code) { return std::string("422 {\"error\":\"Not sent: ") + why + "\",\"code\":\"message_" + code + "\"}"; };
    const auto message = [](const std::string &text) { return "{\"to\":\"N0CALL\",\"text\":\"" + text + "\"}"; };
    assert(post(good) == "200 {}" && calls == "N0CALL-10|Hello \"you\"|0\n");
    calls.clear();
    for (const char *form : {"{", "{}", "[]", "{\"to\":\"A\"}", "{\"to\":1,\"text\":\"a\"}", "{\"to\":\"A\",\"text\":{\"a\":1}}"})
        assert(post(form).substr(0, 3) == "400");
    assert(post("{\"to\":\"\",\"text\":\"x\"}") == refused("enter a call sign and a message.", "empty") && post(message("")) == refused("enter a call sign and a message.", "empty"));
    // A call sign that is cut would be the one of another station.
    assert(post("{\"to\":\"N0CALL-101\",\"text\":\"x\"}") == refused("the call sign has more than 9 characters.", "call"));
    assert(post(message(std::string(256, 'x'))) == refused("the message is too long.", "too_long"));
    assert(post(message(std::string(3000, 'x'))).substr(0, 3) == "413");
    assert(calls.empty());
    // The longest one, in the longest form.
    std::string escaped;
    for (int i = 0; i < 255; ++i)
        escaped += "\\u0041";
    assert(post(message(escaped)) == "200 {}" && calls == "N0CALL|" + std::string(255, 'A') + "|0\n");

    sendResult = SendResult::Unavailable;
    const auto unavailable = post(good);
    assert(unavailable.substr(0, 3) == "503" && has(unavailable, "\"code\":\"busy\""));
    sendResult = SendResult::Invalid;
    assert(post(good) == refused("the message is too long.", "too_long"));
    // APRS keeps these characters for itself. Encrypted text does not show them.
    for (const char *text : {"a{b", "a|b", "a~b"})
        assert(post(message(text)) == refused("a message cannot contain {, | or ~ without encryption.", "signs"));
    config.msg_encrypt = true;
    std::strcpy(config.msg_key, "0123456789ABCDEF");
    assert(post(good) == refused("the encryption key needs 32 characters.", "key"));
    std::strcpy(config.msg_key, "0123456789ABCDEF0123456789ABCDEF");
    assert(post(message("a{b")) == refused("the message is too long.", "too_long"));
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerMessagesApi(server);
    server.begin();
    testLogin();
    testTable();
    testSend();
}
