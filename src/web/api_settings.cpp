#include "api_settings.h"
#include "api_reply.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "used_anyway.h"
#include "app/power_activity.h"
#include "aprs/task.h"
#include "config.h"
#include "config/groups.h"
#include "config/pin_uses.h"
#include "config_persistence.h"
#include "gnss/task.h"
#include "messaging/owner_acts.h"
#include "network/mqtt.h"
#include "network/ntp.h"
#include "network/wifi.h"
#include "sensors/lifecycle.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <cstdlib>
#include <cstring>
#include <esp_random.h>
#include <memory>
#include <new>
#include <optional>
#include "core/features.h"
#include "core/table.h"

namespace fw::web {
namespace {

using namespace fw::settings;

constexpr char prefix[] = "/api/v1/settings/";
constexpr size_t maxBody = 2048;

// The task runs on when the receiver goes off, and reads no port then.
void startGnss()
{
    {
        const Read read;
        if (!read || !config.gnss_enable)
            return;
    }
    gnssStartTask();
}

void applyClock() { network::applyConfiguredNtp(false); }

// What follows a change of a group. Radios, the APRS-IS link and all groups that are not
// here find it by themselves. config/groups.cpp has the groups and their places.
struct Effect
{
    const char *key;
    uint8_t reports;           // what goes out again soon, as bits of Reports
    void (*apply)() = nullptr; // brings the change into use, after it was saved
    bool sensors = false;      // a new sensor starts with its new settings
};

constexpr Effect effects[] = {
    {"weather", WeatherReport},
    {"weather_sources", WeatherReport},
    {"sensor", 0, nullptr, true},
    {"igate", IgateReports},
    {"igate_beacon", IgateReports},
    {"igate_channel", IgateNames},
    {"digi", DigiReports},
    {"digi_beacon", DigiReports},
    {"digi_channel", DigiNames},
    {"tracker", TrackerReports},
    {"tracker_position", TrackerReports},
    {"tracker_channel", TrackerNames},
    {"telemetry", SystemTelemetry},
    {"telemetry_number", SystemTelemetry},
    {"telemetry_bit", SystemTelemetry},
    {"wifi", 0, wifiConfigApplyRequest},
    {"wifi_station", 0, wifiConfigApplyRequest},
    {"wifi_own", 0, wifiConfigApplyRequest},
    fw::table::from<Effect>(fw::feature::mqtt),
    {"mqtt", 0, network::mqttReconnect},
    {"mqtt_topics", 0, network::mqttReconnect},
    fw::table::from<Effect>(true),
    {"gnss", 0, startGnss},
    {"clock", 0, applyClock},
};
constexpr auto builtEffects = fw::table::kept<effects>();
constexpr Effect noEffect = {"", 0};

const Effect &effectOf(const char *key)
{
    for (const Effect &effect : builtEffects)
        if (!std::strcmp(effect.key, key))
            return effect;
    return noEffect;
}

// Holds one answer until the response has sent its last byte. It formats one
// field at a time from its own copy of the settings.
struct Reply
{
    const LiveGroup &in;
    const Effect &effect;
    const unsigned row;
    void *const live; // read and written only under the settings lock
    alignas(8) uint8_t draft[maxDraft] = {}, before[maxDraft]; // what is wanted, and what was read
    Issue issues[maxFields] = {};
    uint32_t tag = 0;
    Problem problem;
    const char *used = nullptr; // what uses it while it is off
    uint32_t fixed = 0;         // one bit for each field that the board has wired
    PinUser others[maxFields] = {}; // who else has the pin of each field
    bool stored = false, saved = false, changed = false;

    Reply(const LiveGroup &of, unsigned number)
        : in(of), effect(effectOf(of.key)), row(number),
          live(reinterpret_cast<char *>(&config) + of.offset + number * of.rowSize) {}
    size_t fill(uint8_t *out, size_t capacity);

private:
    void nextLine();
    size_t describe(unsigned index);
    char line_[512];
    size_t length_ = 0, used_ = 0;
    unsigned next_ = 0;
};

size_t Reply::describe(unsigned index)
{
    const Field &field = in.group.fields[index];
    const Limits limits = limitsOf(in.group, index, draft);
    // Room for the characters that nextLine() adds.
    JsonObject json(line_, sizeof(line_) - 16);
    json.text("key", field.key);
    if (field.unit)
        json.text("unit", field.unit);
    if (field.traits & (Drives | Pin)) // Who else has a pin depends on the pin.
        json.flag("drives", true);
    if (field.traits & Advanced)
        json.flag("advanced", true);
    if (fixed & 1u << index)
        json.flag("fixed", true);
    if (limits.hex)
        json.flag("hex", true);
    if (!limits.active)
        json.flag("active", false);
    if (others[index].group)
    {
        char user[24];
        snprintf(user, sizeof(user), "%s/%u", others[index].group, others[index].row + 1u);
        json.text("also", user);
    }
    if (issues[index] != Issue::None)
        json.text("issue", issueName(issues[index]));

    if (field.store == Store::Chars)
    {
        size_t length;
        const char *text = textOf(field, draft, length);
        if (field.kind == Kind::Secret)
        {
            json.flag("set", length > 0);
            if (limits.factory)
                json.flag("factory", true);
        }
        else
            json.text("value", text, length);
        json.number("max", field.max ? field.max : field.size - 1);
        if (field.traits & Needed)
            json.flag("needed", true);
        return json.finish();
    }
    const double value = numberOf(field, draft);
    if (field.kind == Kind::Flag)
    {
        json.flag("value", value != 0);
        if (used && value == 0 && !std::strcmp(field.key, "enable"))
            json.text("used", used);
        return json.finish();
    }
    json.real("value", static_cast<float>(value));
    if (limits.options.count)
    {
        json.beginList("options");
        for (unsigned i = 0; i < limits.options.count; ++i)
            json.item(limits.options.items[i].value, limits.options.items[i].label);
        json.endList();
        return json.finish();
    }
    json.real("min", limits.min);
    json.real("max", limits.max);
    if (field.traits & Whole)
        json.number("step", limits.step ? limits.step : 1);
    return json.finish();
}

void Reply::nextLine()
{
    const unsigned count = in.group.count;
    used_ = length_ = 0;
    if (next_ > count)
        return;
    if (!next_)
    {
        JsonObject json(line_, sizeof(line_) - 16);
        char text[9];
        snprintf(text, sizeof(text), "%08x", static_cast<unsigned>(tag));
        json.text("tag", text);
        if (problem)
        {
            json.text("error", problem.text);
            json.text("code", problem.code);
        }
        if (stored)
        {
            json.flag("saved", saved);
        }
        length_ = json.finish() - 1; // the list of the fields goes before the end
        length_ += sprintf(line_ + length_, ",\"fields\":[");
    }
    else
    {
        length_ = describe(next_ - 1);
        if (!length_)
            next_ = count; // The browser reports the open list as an error.
        else
            length_ += sprintf(line_ + length_, next_ < count ? "," : "]}");
    }
    ++next_;
}

size_t Reply::fill(uint8_t *out, size_t capacity)
{
    size_t done = 0;
    while (done < capacity)
    {
        if (used_ == length_)
            nextLine();
        if (!length_)
            break;
        const size_t left = length_ - used_, room = capacity - done;
        const size_t count = left < room ? left : room;
        std::memcpy(out + done, line_ + used_, count);
        used_ += count;
        done += count;
    }
    return done;
}

void sendReply(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply, int status)
{
    AsyncWebServerResponse *response = request->beginChunkedResponse(
        "application/json", [reply](uint8_t *out, size_t capacity, size_t) { return reply->fill(out, capacity); });
    response->setCode(status);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

Value valueOf(JsonVariantConst sent)
{
    if (sent.is<bool>())
        return {Value::Type::Flag, sent.as<bool>() ? 1.0 : 0.0, nullptr};
    if (sent.is<double>())
        return {Value::Type::Number, sent.as<double>(), nullptr};
    if (sent.is<const char *>())
        return {Value::Type::Text, 0, sent.as<const char *>()};
    return {};
}

enum class Edits { Malformed, Refused, Good };

// Applies the values of the client to the draft of the reply.
Edits applyBody(const char *body, Reply &reply)
{
    const Group &group = reply.in.group;
    JsonDocument document;
    if (deserializeJson(document, body, DeserializationOption::NestingLimit(2)))
        return Edits::Malformed;
    const JsonObjectConst values = document["values"];
    if (values.isNull())
        return Edits::Malformed;
    uint32_t changed = 0;
    for (const JsonPairConst pair : values)
    {
        const unsigned index = find(group, pair.key().c_str());
        if (index == group.count)
            return Edits::Malformed;
        changed |= 1u << index;
        reply.issues[index] = assign(group.fields[index], reply.draft, valueOf(pair.value()));
    }
    for (unsigned i = 0; i < group.count; ++i)
        if (reply.issues[i] == Issue::None && (reply.fixed & changed & 1u << i) &&
            numberOf(group.fields[i], reply.draft) != numberOf(group.fields[i], reply.before))
            reply.issues[i] = Issue::FixedPin;
    if (changed && group.settle) // A request without values changes nothing.
        group.settle(reply.draft);
    return accept(group, reply.before, reply.draft, changed, reply.issues) ? Edits::Good : Edits::Refused;
}

// Under a lock of the settings.
void findOthers(Reply &reply)
{
    for (unsigned i = 0; i < reply.in.group.count; ++i)
        reply.others[i] = otherPinUser(config, reply.in, reply.row, i, reply.draft);
}

enum class Stored { Busy, Changed, Done };

Stored store(Reply &reply)
{
    const Group &group = reply.in.group;
    Edit edit;
    if (!edit)
        return Stored::Busy;
    alignas(8) uint8_t present[maxDraft];
    readLive(group, reply.live, present, reply.row);
    if (!sameValues(group, present, reply.before))
        return Stored::Changed;
    reply.changed = !sameValues(group, reply.draft, reply.before);
    if (reply.effect.sensors)
    {
        // Before the first change: the worker looks at it when this lock is free.
        if (reply.changed)
            fw::sensor::requestReset();
        config.sensor_notes[reply.row] = 0; // The user has seen the row.
    }
    writeLive(group, reply.live, reply.draft, reply.row);
    reply.used = usedAnyway(reply.in.key, reply.row);
    findOthers(reply);
    if (reply.changed)
        reportAgain(reply.effect.reports);
    // With the same lock: no wait for another one, and nobody else's change in between.
    reply.saved = edit.save();
    return Stored::Done;
}

uint32_t tagNow(const Reply &reply)
{
    static const uint64_t salt = uint64_t(esp_random()) << 32 | esp_random();
    return tagOf(reply.in.group, reply.draft, salt);
}

// Reads the group and sets the tag. No lock is held afterwards.
bool copyLive(Reply &reply)
{
    const Read read;
    if (!read)
        return false;
    readLive(reply.in.group, reply.live, reply.draft, reply.row);
    reply.used = usedAnyway(reply.in.key, reply.row);
    reply.fixed = 0;
    for (unsigned i = 0; i < reply.in.group.count; ++i)
        if (!config.custom_wiring && isWired(reply.in, i, reply.row))
            reply.fixed |= 1u << i;
    findOthers(reply);
    return true;
}

bool load(Reply &reply)
{
    if (!copyLive(reply))
        return false;
    const Group &group = reply.in.group;
    std::memcpy(reply.before, reply.draft, sizeof(reply.before));
    reply.tag = tagNow(reply);
    for (unsigned i = 0; i < group.count; ++i)
        reply.issues[i] = check(group, i, reply.draft);
    return true;
}

// The settings changed after the client read them. Show it the present ones.
void sendChanged(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply)
{
    if (!load(*reply))
        return sendBusy(request);
    reply->problem = {"changed_elsewhere", "The settings were changed elsewhere"};
    sendReply(request, reply, 412);
}

void save(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply)
{
    const Stored result = store(*reply);
    if (result == Stored::Busy)
        return sendBusy(request);
    if (result == Stored::Changed)
        return sendChanged(request, reply);
    reply->stored = true;
    if (reply->changed && reply->effect.apply)
        reply->effect.apply();
    reply->tag = tagNow(*reply);
    sendReply(request, reply, 200);
}

void edit(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply, const Body &body, bool store)
{
    if (refuseBody(request, body, maxBody))
        return;
    if (store)
    {
        const AsyncWebHeader *match = request->getHeader("If-Match");
        if (!match)
            return sendProblem(request, 428, {"no_tag", "Send the tag of the settings in If-Match"});
        char present[11];
        snprintf(present, sizeof(present), "\"%08x\"", static_cast<unsigned>(reply->tag));
        if (match->value() != present)
            return sendChanged(request, reply);
    }
    switch (applyBody(body.get(), *reply))
    {
    case Edits::Malformed: return sendProblem(request, 400, {"unknown_setting", "Not JSON, or no such setting"});
    case Edits::Refused:
        if (!store)
            break;
        reply->problem = {"value_refused", "A value was refused. Nothing was stored"};
        return sendReply(request, reply, 422);
    case Edits::Good:
        if (!store)
            break;
        return save(request, reply);
    }
    if (const Read read; read) // Only told, so an answer without it is better than none.
        findOthers(*reply);
    sendReply(request, reply, 200);
}

void handleSettings(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    const char *name = request->url().c_str() + sizeof(prefix) - 1;
    const size_t length = std::strcspn(name, "/");
    const char *rest = name + length;
    const LiveGroup *in = nullptr;
    for (const LiveGroup &known : liveGroups())
        if (std::strlen(known.key) == length && !std::strncmp(known.key, name, length))
            in = &known;
    unsigned long row = 0;
    if (in && in->rows)
    {
        // From 1, as on the page. Zero and a missing number are refused below.
        char *end = nullptr;
        row = rest[0] && rest[1] >= '0' && rest[1] <= '9' ? std::strtoul(rest + 1, &end, 10) - 1 : in->rows;
        rest = end ? end : rest;
        if (row >= in->rows)
            in = nullptr;
    }
    const bool checkOnly = !std::strcmp(rest, "/check");
    if (!in || (rest[0] && !checkOnly))
        return sendProblem(request, 404, {"no_settings", "No such settings"});
    if (request->method() != (checkOnly ? HTTP_POST : HTTP_GET) && (checkOnly || request->method() != HTTP_PATCH))
        return sendProblem(request, 405, {"wrong_method", "Use GET, PATCH, or POST to /check"});

    // Before load(), which would read what a stranger has on trial.
    std::optional<signed_at::OwnerActs> owner;
    if (request->method() == HTTP_PATCH)
        owner.emplace();
    std::shared_ptr<Reply> reply(new (std::nothrow) Reply(*in, row));
    if (!reply || !load(*reply))
        return sendBusy(request);
    if (request->method() == HTTP_GET)
        return sendReply(request, reply, 200);
    edit(request, reply, body, !checkOnly);
}

} // namespace

void registerSettingsApi(AsyncWebServer &server)
{
    // The star takes every path with this prefix.
    server.on("/api/v1/settings/*", HTTP_GET | HTTP_POST | HTTP_PATCH, handleSettings, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
