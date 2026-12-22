// The answer to the chat form, through the real web server library.
#include "chat.h"
#include "message.h"
#include "messaging/message_cipher.h"
#include <ESPAsyncWebServer.h>
#include <iostream>

Configuration config;
static AsyncWebServer &server = *new AsyncWebServer(80);
static std::string calls;
static bool sends = true;

bool sendAPRSMessage(const char *addressee, const char *message, bool encrypt)
{
    calls += std::string(addressee) + "|" + message + "|" + (encrypt ? "1" : "0") + "\n";
    return sends;
}
bool fw::messages::parseKey(const char *text, MessageKey &) { return std::strlen(text) == 32; }
bool checkBasicAuthentication(const char *, const char *, const char *) { return false; }
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return ""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

static std::string post(const std::string &path, const std::string &form)
{
    auto *client = new AsyncClient;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::string text = "POST " + path + " HTTP/1.1\r\nHost: a\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " +
                       std::to_string(form.size()) + "\r\n\r\n" + form;
    client->receive(&text[0], text.size());
    if (AsyncClient::alive)
        client->close();
    const std::string &answer = AsyncClient::output;
    return answer.substr(9, 3) + " " + answer.substr(answer.find("\r\n\r\n") + 4);
}

static void testChat()
{
    const std::string good = "toCall=N0CALL-10&msg=Hello+you&commitChat=";
    assert(post("/chat", good) == "200 Send completed" && calls == "N0CALL-10|Hello you|0\n");
    calls.clear();
    for (const char *form : {"commitChat=", "toCall=&msg=x", "toCall=N0CALL&msg="})
        assert(post("/chat", form) == "422 Not sent: enter a call sign and a message.");
    // A call sign that is cut would be the one of another station.
    assert(post("/chat", "toCall=N0CALL-101&msg=x") == "422 Not sent: the call sign has more than 9 characters.");
    assert(post("/chat", "toCall=N0CALL&msg=" + std::string(256, 'x')) == "422 Not sent: the message is too long.");
    assert(calls.empty());
    assert(post("/chat", "toCall=N0CALL&msg=" + std::string(255, 'x')).substr(0, 3) == "200" && calls.size() == 265);

    sends = false;
    assert(post("/chat", good) == "422 Not sent: the message is too long.");
    // APRS keeps these characters for itself. Encrypted text does not show them.
    for (const char *text : {"a%7Bb", "a%7Cb", "a%7Eb"})
        assert(post("/chat", std::string("toCall=N0CALL&msg=") + text) == "422 Not sent: a message cannot contain {, | or ~ without encryption.");
    config.msg_encrypt = true;
    std::strcpy(config.msg_key, "0123456789ABCDEF");
    assert(post("/chat", good) == "422 Not sent: the encryption key needs 32 characters.");
    std::strcpy(config.msg_key, "0123456789ABCDEF0123456789ABCDEF");
    assert(post("/chat", "toCall=N0CALL&msg=a%7Bb") == "422 Not sent: the message is too long.");
    assert(post("/chat", good) == "422 Not sent: the message is too long.");
}

int main()
{
    server.on("/chat", HTTP_POST, fw::web::sendChat);
    server.begin();
    testChat();
    std::cout << "Chat form passed\n";
}
