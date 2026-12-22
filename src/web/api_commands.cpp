#include "api_commands.h"
#include "api_reply.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include "config.h"
#include "messaging/signed_at.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <cstdio>
#include <cstring>

namespace fw::web {
namespace {

using namespace fw::signed_at;

constexpr char path[] = "/api/v1/commands";
// JSON needs a second character for a line end, a quote and a backslash.
constexpr size_t maxBody = pasteLimit + 2048;

// The words of the answers. An index that has none is a programming error.
const char *const phases[] = {"idle", "announced", "announced", "on_trial", "saving", "restarting"};
const char *const states[] = {"empty", "loaded", "sending", "waiting", "answered", "refused", "no_answer", "cancelled", "confirming"};
const char *const stores[] = {"none", "ready", "failed"};
const char *const uploads[] = {"", "bad_key", "keys_full", "flash_failed", "factory_password"};
const char *const switches[] = {"", "factory_password", "on_trial", "not_saved", "not_agreed"};
const char *const pastes[] = {"", "busy_sending", "no_memory", "too_long", "no_parts", "not_a_part", "two_batches", "two_versions",
                              "missing_part", "wrong_checksum", "wrong_sender", "wrong_target", "too_early"};
static_assert(sizeof(phases) / sizeof(*phases) == size_t(Phase::Restarting) + 1);
static_assert(sizeof(states) / sizeof(*states) == size_t(BatchSender::State::Confirming) + 1);
static_assert(sizeof(stores) / sizeof(*stores) == size_t(Info::Store::Failed) + 1);
static_assert(sizeof(uploads) / sizeof(*uploads) == size_t(Upload::FactoryPassword) + 1);
static_assert(sizeof(switches) / sizeof(*switches) == size_t(Switched::NotAgreed) + 1);
static_assert(sizeof(pastes) / sizeof(*pastes) == size_t(PasteError::TooEarly) + 1);

template <typename Word, size_t count> const char *wordOf(const char *const (&words)[count], Word word)
{
    return words[static_cast<size_t>(word)];
}

void sendFresh(AsyncWebServerRequest *request, int status, const char *json)
{
    AsyncWebServerResponse *response = request->beginResponse(status, "application/json", json);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

// An empty word means that it worked. The words for it are only on the page, in
// web/help.en.js.
void sendResult(AsyncWebServerRequest *request, const char *problem, unsigned line = 0)
{
    char text[80];
    JsonObject json(text);
    if (*problem)
    {
        json.text("error", problem);
        json.text("code", problem);
    }
    if (line)
        json.number("line", line);
    json.finish();
    sendFresh(request, *problem ? 422 : 200, text);
}

void sendDevice(AsyncWebServerRequest *request)
{
    const Info now = info();
    char next[4] = "", trial[8] = "", text[320];
    writeIndex(now.next, next);
    if (now.trial.source == Source::Plain) // What confirms it.
        snprintf(trial, sizeof(trial), "AT!%u", static_cast<unsigned>(now.trial.index % 10));
    else
        writeIndex(now.trial.index, trial);
    JsonObject json(text);
    json.text("device", now.device);
    json.text("mode", wordOf(config.message_commands));
    json.flag("factory_password", !mayAllow());
    json.text("key", wordOf(stores, now.store));
    json.text("key_id", now.keyId);
    json.number("used", now.next);
    json.number("total", now.total);
    json.text("next_batch", next);
    json.text("trial", wordOf(phases, now.trial.phase));
    json.text("trial_batch", trial);
    json.number("seconds_left", now.trial.secondsLeft);
    json.finish();
    sendFresh(request, 200, text);
}

void sendProgress(AsyncWebServerRequest *request)
{
    Sending now;
    sending(now);
    char batch[4], text[768]; // A byte of the answer may need six characters.
    writeIndex(now.progress.index, batch);
    JsonObject json(text);
    json.text("state", wordOf(states, now.progress.state));
    json.text("batch", batch);
    json.text("to", now.target);
    json.number("parts", now.progress.parts);
    json.number("left", now.progress.left);
    json.number("requests", now.progress.requests);
    json.number("sent", now.progress.sent);
    json.number("seconds", now.progress.seconds);
    json.text("answer", now.answer);
    json.flag("may_confirm", now.progress.mayConfirm);
    json.finish();
    sendFresh(request, 200, text);
}

void run(AsyncWebServerRequest *request, const char *command, const JsonDocument &body)
{
    const auto text = [&](const char *key) { return body[key] | ""; };
    CommandMode mode;
    if (!std::strcmp(command, "/mode") && readCommandMode(text("mode"), mode))
        return sendResult(request, wordOf(switches, setMode(mode, body["agreed"].is<bool>() && body["agreed"])));
    if (!std::strcmp(command, "/key") && *text("key"))
        return sendResult(request, wordOf(uploads, uploadKey(text("key"))));
    if (!std::strcmp(command, "/send") && *text("batch"))
    {
        unsigned line = 0;
        const char *const batch = text("batch");
        const PasteError error = sendPasted(batch, std::strlen(batch), text("to"), body["pace"] | defaultPace, line);
        return sendResult(request, wordOf(pastes, error), line);
    }
    if (!std::strcmp(command, "/confirm") && *text("line"))
    {
        const char *const line = text("line");
        return sendResult(request, wordOf(pastes, sendConfirmation(line, std::strlen(line))));
    }
    if (!std::strcmp(command, "/cancel"))
    {
        cancelSending();
        return sendResult(request, "");
    }
    sendProblem(request, 400, problems::notJson);
}

void handleCommands(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    const char *const command = request->url().c_str() + sizeof(path) - 1;
    if (request->method() == HTTP_GET && !*command)
        return sendDevice(request);
    if (request->method() == HTTP_GET && !std::strcmp(command, "/sending"))
        return sendProgress(request);
    if (request->method() != HTTP_POST)
        return sendProblem(request, 404, {"no_command", "No such command"});
    if (refuseBody(request, body, maxBody))
        return;
    JsonDocument document;
    if (deserializeJson(document, body.get(), DeserializationOption::NestingLimit(1)))
        return sendProblem(request, 400, problems::notJson);
    run(request, command, document);
}

} // namespace

void registerCommandsApi(AsyncWebServer &server)
{
    // Without a star the path also takes everything below it.
    server.on(path, HTTP_GET | HTTP_POST, handleCommands, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
