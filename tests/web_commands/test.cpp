#include "api_commands.h"
#include "app/power_activity.h"
#include "config.h"
#include "request_guard.h"
#include "signed_at.h"
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <vector>

struct Signed
{
    const char *sender, *device, *commands;
    std::vector<std::string> parts;
};
#include "cases.inc"

Configuration config;
static AsyncWebServer &server = *new AsyncWebServer(80);
void fw::power::noteStandbyActivity() {}

// ---- What src/messaging/signed_at.cpp does, without the device ----
namespace fw::signed_at {
static std::string lastKey;
static unsigned calls = 0; // That change something.
static Upload uploadResult = Upload::Ok;
static Switched switchResult = Switched::Ok;
static Info device{};
static BatchSender sender;
static uint32_t pace = 0;

Upload uploadKey(const char *line)
{
    ++calls;
    lastKey = line;
    return uploadResult;
}
bool mayAllow() { return strcmp(config.http_password, "admin"); }
Switched setMode(CommandMode mode, bool agreed)
{
    if (mode == CommandMode::Insecure && !agreed)
        return Switched::NotAgreed;
    ++calls;
    if (switchResult == Switched::Ok)
        config.message_commands = mode;
    return switchResult;
}
Info info() { return device; }
PasteError sendPasted(const char *text, size_t size, const char *target, uint32_t gap, unsigned &line)
{
    ++calls;
    pace = gap;
    const PasteError error = sender.load(text, size, target, "N0CALL-7", line);
    if (error == PasteError::None)
        sender.start(gap, 0);
    return error;
}
PasteError sendConfirmation(const char *text, size_t size)
{
    ++calls;
    return sender.confirm(text, size, 0);
}
void cancelSending()
{
    ++calls;
    sender.cancel(0);
}
void sending(Sending &out)
{
    out = {};
    out.progress = sender.progress(0);
    snprintf(out.answer, sizeof(out.answer), "%s", out.progress.answer);
    snprintf(out.target, sizeof(out.target), "%s", sender.target());
    out.progress.answer = out.answer;
}
} // namespace fw::signed_at
using namespace fw::signed_at;
using fw::CommandMode;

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
    std::string head;
    JsonDocument json;
    std::string error() const
    {
        assert(json["error"] == json["code"]);
        return std::string(json["error"] | "") + (json["line"].is<int>() ? " line " + std::to_string(json["line"].as<int>()) : "");
    }
};

static Answer talk(const std::string &method, const std::string &path, const std::string &body = "",
                   const std::string &headers = "Authorization: Basic admin:pw\r\n")
{
    const std::string request = method + " /api/v1/" + path + " HTTP/1.1\r\nHost: 192.168.1.5\r\n" + headers +
        (body.empty() ? "" : "Content-Type: text/plain\r\nContent-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
    auto *client = new AsyncClient;
    const unsigned others = AsyncClient::alive - 1;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    for (size_t at = 0; at < request.size() && AsyncClient::alive > others; at += 1436)
    {
        std::vector<char> data(request.begin() + at, request.begin() + std::min(at + 1436, request.size()));
        client->data(client->owner, client, data.data(), data.size());
    }
    for (int i = 0; i < 50 && AsyncClient::alive > others; ++i)
        client->acknowledge();
    if (AsyncClient::alive > others)
        client->close();
    const std::string text = AsyncClient::output;
    const size_t end = text.find("\r\n\r\n");
    assert(end != std::string::npos);
    Answer answer;
    answer.status = std::atoi(text.c_str() + 9);
    answer.head = text.substr(0, end);
    if (answer.head.find("application/json") != std::string::npos)
        assert(!deserializeJson(answer.json, text.substr(end + 4)));
    return answer;
}

static std::string json(std::initializer_list<std::pair<const char *, std::string>> values)
{
    JsonDocument document;
    for (const auto &[key, value] : values)
        document[key] = value;
    std::string out;
    serializeJson(document, out);
    return out;
}

static void testLogin()
{
    const std::string foreign = "Authorization: Basic admin:pw\r\nOrigin: http://evil.example\r\n";
    for (const char *path : {"commands", "commands/sending"})
    {
        assert(talk("GET", path, "", "").status == 401 && talk("GET", path).status == 200);
        assert(talk("GET", path).head.find("Cache-Control: no-store") != std::string::npos);
    }
    for (const char *path : {"mode", "key", "send", "confirm", "cancel"})
    {
        const std::string body = json({{"key", "x"}, {"batch", "x"}, {"line", "x"}});
        assert(talk("POST", std::string("commands/") + path, body, "").status == 401);
        assert(talk("POST", std::string("commands/") + path, body, foreign).status == 403);
        assert(talk("GET", std::string("commands/") + path).status == 404);
    }
    assert(!calls && talk("GET", "commands/").status == 404 && talk("GET", "commandsx").status != 200);
}

static void testDevice()
{
    Answer answer = talk("GET", "commands");
    assert(answer.json["key"] == "none" && answer.json["mode"] == "off" && answer.json["factory_password"] == false);
    // The longest answer.
    strcpy(device.device, "0000A1B2C3D4");
    strcpy(device.keyId, "0a1b2c3d");
    device.store = Info::Store::Ready;
    device.next = 1023;
    device.total = 1024;
    device.trial = {Phase::Restarting, Cause::NoConfirmation, Source::Signed, 1023, UINT32_MAX};
    config.message_commands = CommandMode::Insecure;
    answer = talk("GET", "commands");
    assert(answer.json["device"] == "0000A1B2C3D4" && answer.json["key"] == "ready" && answer.json["key_id"] == "0a1b2c3d");
    assert(answer.json["used"] == 1023 && answer.json["total"] == 1024 && answer.json["next_batch"] == "0VV");
    assert(answer.json["trial"] == "restarting" && answer.json["trial_batch"] == "0VV" && answer.json["seconds_left"] == UINT32_MAX);
    assert(answer.json["mode"] == "insecure");
    config.message_commands = CommandMode::Off;
}

static void testSettings()
{
    assert(talk("POST", "commands/mode", "{\"mode\":\"signed\"}").status == 200 && config.message_commands == CommandMode::Signed);
    const unsigned before = calls;
    for (const char *bad : {"{\"mode\":1}", "{\"mode\":true}", "{\"mode\":\"\"}", "{\"mode\":\"on\"}", "{\"mode\":\"Insecure\",\"agreed\":true}", "{\"on\":true}", "{}",
                            "[]", "{\"mode\":\"off\"", "x", "{\"mode\":{\"mode\":\"off\"}}"})
        assert(talk("POST", "commands/mode", bad).status == 400);
    assert(talk("POST", "commands/mode").status == 400 && talk("POST", "commands/switch", "{\"on\":false}").status == 400);
    // Insecure needs the agreement as well.
    for (const char *bad : {"{\"mode\":\"insecure\"}", "{\"mode\":\"insecure\",\"agreed\":false}", "{\"mode\":\"insecure\",\"agreed\":\"no\"}"})
        assert(talk("POST", "commands/mode", bad).error() == "not_agreed");
    assert(calls == before && config.message_commands == CommandMode::Signed);
    assert(talk("POST", "commands/mode", "{\"mode\":\"insecure\",\"agreed\":true}").status == 200 && config.message_commands == CommandMode::Insecure);
    const std::pair<Switched, const char *> refusals[] = {
        {Switched::FactoryPassword, "factory_password"}, {Switched::OnTrial, "on_trial"}, {Switched::NotSaved, "not_saved"}};
    for (const auto &[result, word] : refusals)
    {
        switchResult = result;
        const Answer answer = talk("POST", "commands/mode", "{\"mode\":\"off\"}");
        assert(answer.status == 422 && answer.error() == word && config.message_commands == CommandMode::Insecure);
    }
    assert(talk("POST", "commands/key", json({{"key", smallKey}})).status == 200 && lastKey == smallKey);
    const std::pair<Upload, const char *> uploads[] = {{Upload::BadLine, "bad_key"}, {Upload::Full, "keys_full"},
        {Upload::FlashFailed, "flash_failed"}, {Upload::FactoryPassword, "factory_password"}};
    for (const auto &[result, word] : uploads)
    {
        uploadResult = result;
        assert(talk("POST", "commands/key", json({{"key", smallKey}})).error() == word);
    }
    assert(talk("POST", "commands/key", "{\"key\":5}").status == 400 && talk("POST", "commands/other", "{}").status == 400);
}

static void testSending()
{
    assert(talk("GET", "commands/sending").json["state"] == "empty");
    assert(talk("POST", "commands/confirm", json({{"line", trialConfirm}})).error() == "no_parts");
    // The whole paste arrives, with every quote and backslash of the signature.
    assert(talk("POST", "commands/send", json({{"batch", trialPackets}, {"to", "K1ABC"}})).error() == "wrong_target line 1");
    std::string cut = lossyPackets;
    cut.insert(cut.find('\n') + 1, "hello\n");
    assert(talk("POST", "commands/send", json({{"batch", cut}})).error() == "not_a_part line 2");
    assert(talk("POST", "commands/send", json({{"batch", trialPackets}})).status == 200 && pace == defaultPace);
    assert(talk("POST", "commands/send", "{\"batch\":\"#\",\"pace\":2500}").error() == "busy_sending" && pace == 2500);
    Answer now = talk("GET", "commands/sending");
    assert(now.json["state"] == "sending" && now.json["batch"] == "001" && now.json["to"] == "N0CALL-10");
    assert(now.json["parts"] == 20 && now.json["left"] == 20 && now.json["may_confirm"] == false && now.json["answer"] == "");

    // An answer is text of a stranger. The longest one still fits.
    assert(sender.receive("N0CALL-10", "#001 TRIAL, CONFIRM WITHIN 10 MIN", 0));
    assert(talk("POST", "commands/confirm", json({{"line", trialConfirm}})).error() == "too_early");
    const std::string wild = "1/1 OK^\"\\<b>" + std::string(replyChars - 17, '\x01');
    assert(sender.receive("N0CALL-10", ("#001 " + wild).c_str(), 0));
    now = talk("GET", "commands/sending");
    assert(now.json["answer"] == wild && now.json["may_confirm"] == true && now.json["state"] == "answered");
    assert(talk("POST", "commands/confirm", json({{"line", "#001"}})).error() == "not_a_part");
    // A damaged paste, perhaps from another browser, does not take the trial away.
    assert(talk("POST", "commands/send", json({{"batch", cut}})).error() == "not_a_part line 2");
    now = talk("GET", "commands/sending");
    assert(now.json["may_confirm"] == true && now.json["batch"] == "001" && now.json["answer"] == wild);
    assert(talk("POST", "commands/confirm", json({{"line", trialConfirmPacket}})).status == 200);
    now = talk("GET", "commands/sending");
    assert(now.json["state"] == "confirming" && now.json["may_confirm"] == false);
    assert(talk("POST", "commands/cancel", "{}").status == 200 && talk("GET", "commands/sending").json["state"] == "cancelled");

    // As much as the sender takes, and not more than the device has room for.
    std::string blank;
    while (blank.size() < pasteLimit)
        blank += blank.size() % 100 == 99 ? '\n' : ' ';
    assert(talk("POST", "commands/send", json({{"batch", blank}})).error() == "no_parts");
    assert(talk("POST", "commands/send", json({{"batch", blank + " "}})).error() == "too_long");
    assert(talk("POST", "commands/send", json({{"batch", std::string(2 * pasteLimit, ' ')}})).status == 413);
}

int main()
{
    fw::web::guardRequests(server);
    fw::web::registerCommandsApi(server);
    server.begin();
    testLogin();
    testDevice();
    testSettings();
    testSending();
    puts("API of the signed commands passed");
}
