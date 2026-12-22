// The inputs for passwords and keys, through the real web server library.
#include "secret_field.h"
#include <ESPAsyncWebServer.h>
#include <iostream>

static AsyncWebServer &server = *new AsyncWebServer(80);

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

static char secret[8];
static bool taken;

static void testSecret()
{
    using fw::web::secretInput;
    const auto send = [](const char *form) { post("/secret", form); return std::string(secret, sizeof(secret)); };
    const auto is = [](std::string text) { text.resize(sizeof(secret)); return text; };
    std::strcpy(secret, "hunter2");
    // Not sent, or sent empty as the page does: it stays.
    assert(send("other=1") == is("hunter2") && !taken && send("pin=&other=1") == is("hunter2") && !taken);
    assert(send("pin=ab") == is("ab") && taken); // nothing of the old one is left
    assert(send("pin=much+too+long") == is("much to"));
    assert(send("pin=&pin_clear=OK") == is("") && taken);
    // A new value counts more than the box.
    assert(send("pin=new&pin_clear=OK") == is("new"));

    const std::string set = secretInput("pin", true, 7).text, none = secretInput("pin", false, 7).text;
    assert(set.find("name=\"pin\"") != std::string::npos && set.find("maxlength=\"7\"") != std::string::npos);
    assert(set.find("placeholder=\"set, ") != std::string::npos && none.find("placeholder=\"not set\"") != std::string::npos);
    assert(set.find("name=\"pin_clear\"") != std::string::npos && none.find("_clear") == std::string::npos);
    assert(set.find("value=\"") == set.rfind("value=\"OK\"") && none.find("value=") == std::string::npos);
    assert(std::string(secretInput("pin", true, 7, "", false).text).find("_clear") == std::string::npos);
    // The longest row of the pages is whole.
    const std::string longest = secretInput("wg_private_key", true, 44, "pattern=\"[0-9A-Fa-f]{32}\" title=\"32 characters 0-9 and A-F\"").text;
    assert(longest.substr(longest.size() - 8) == "</label>");
}

int main()
{
    server.on("/secret", HTTP_POST, [](AsyncWebServerRequest *request) {
        taken = fw::web::takeSecret(request, "pin", secret, sizeof(secret));
        request->send(200);
    });
    server.begin();
    testSecret();
    std::cout << "Secret inputs passed\n";
}
