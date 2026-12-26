#include "api_messages.h"
#include "json_body.h"
#include "json_list.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include "message.h"
#include "messaging/message_cipher.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_random.h>
#include <cstdio>
#include <cstring>
#include <new>

namespace fw::web {
namespace {

constexpr size_t longestCall = sizeof(msgType::callsign) - 1; // "HS5TQA-15"
// The longest message, each byte escaped, and the names.
constexpr size_t maxBody = 6 * (messageTextMax + longestCall) + 64;

// Another one after each start, so a page notices that the table is a new one.
uint32_t version()
{
    static const uint32_t start = esp_random();
    return start + messageHistoryVersion();
}

struct Chat : JsonList
{
    MessageHistorySnapshot messages;
    size_t next = 0;
    // A byte of a text may need six characters.
    static constexpr size_t capacity = 6 * (messageTextMax + longestCall + sizeof(msgType::number)) + 160;
    char text[1 + capacity] = "";

    Chat() : JsonList(text) {}
    size_t row(char *out) override
    {
        if (next == messages.count)
            return 0;
        const msgType &message = messages.rows[next++];
        JsonObject json(out, capacity);
        json.number("time", uint32_t(message.time));
        json.text("call", message.callsign, strnlen(message.callsign, sizeof(message.callsign)));
        json.text("text", message.text, strnlen(message.text, message.length));
        static constexpr const char *states[] = {"waiting", "received", "sent", "failed"};
        const auto state = fw::messages::deliveryOf(message);
        json.text("state", states[static_cast<unsigned>(state)]);
        if (state == fw::messages::Delivery::Waiting)
        {
            json.number("left", message.ack);
            json.number("retries", message.retryBudget);
        }
        if (message.rxtx)
            json.text("number", message.number, strnlen(message.number, sizeof(message.number)));
        else
            json.number("number", message.msgID);
        return json.finish();
    }
};

void sendChat(AsyncWebServerRequest *request)
{
    // First the version: a change after this makes the page ask again.
    const uint32_t now = version();
    if (request->hasArg("seen") && std::strtoul(request->arg("seen").c_str(), nullptr, 10) == now)
    {
        char text[32];
        snprintf(text, sizeof(text), "{\"version\":%u}", unsigned(now));
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", text);
        response->addHeader("Cache-Control", "no-store");
        return request->send(response);
    }
    const std::shared_ptr<Chat> chat(new (std::nothrow) Chat);
    if (!chat || !snapshotMessages(chat->messages))
        return sendBusy(request);
    snprintf(chat->text, sizeof(chat->text), "{\"version\":%u,\"time_zone\":%.2f,\"retries\":%u,\"messages\":[",
             unsigned(now), config.timeZone, unsigned(config.msg_retry));
    sendList(request, chat);
}

void transmit(AsyncWebServerRequest *request, const char *addressee, const char *message)
{
    constexpr Problem tooLong{"message_too_long", "Not sent: the message is too long."};
    if (!*addressee || !*message)
        return sendProblem(request, 422, {"message_empty", "Not sent: enter a call sign and a message."});
    if (std::strlen(addressee) > longestCall)
        return sendProblem(request, 422, {"message_call", "Not sent: the call sign has more than 9 characters."});
    if (std::strlen(message) > messageTextMax)
        return sendProblem(request, 422, tooLong);
    const bool encrypt = config.msg_encrypt;
    fw::messages::MessageKey key;
    // Try all the same: the chat lists a message that failed.
    const auto result = fw::messages::queueMessage(addressee, message, encrypt);
    if (result == fw::messages::SendResult::Queued)
        return sendJson(request, 200, "{}");
    if (result == fw::messages::SendResult::Unavailable)
        return sendBusy(request);
    if (!encrypt && strpbrk(message, "{|~"))
        return sendProblem(request, 422, {"message_signs", "Not sent: a message cannot contain {, | or ~ without encryption."});
    if (encrypt && !fw::messages::parseKey(config.msg_key, key))
        return sendProblem(request, 422, {"message_key", "Not sent: the encryption key needs 32 characters."});
    sendProblem(request, 422, tooLong);
}

void handleMessages(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (request->method() == HTTP_GET)
        return sendChat(request);
    if (refuseBody(request, body, maxBody))
        return;
    JsonDocument document;
    if (deserializeJson(document, body.get(), DeserializationOption::NestingLimit(1)) || !document["to"].is<const char *>() ||
        !document["text"].is<const char *>())
        return sendProblem(request, 400, problems::notJson);
    transmit(request, document["to"], document["text"]);
}

} // namespace

void registerMessagesApi(AsyncWebServer &server)
{
    server.on("/api/v1/messages", HTTP_GET | HTTP_POST, handleMessages, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
