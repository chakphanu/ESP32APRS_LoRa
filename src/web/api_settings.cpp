#include "api_settings.h"
#include "api_reply.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include "aprs/task.h"
#include "config.h"
#include "config_persistence.h"
#include "display/pins.h"
#include "gnss/task.h"
#include "messaging/owner_acts.h"
#include "network/mqtt.h"
#include "network/ntp.h"
#include "network/wifi.h"
#include "sensors/lifecycle.h"
#include "settings/groups.h"
#include "settings/ports.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <optional>

namespace fw::web {
namespace {

using namespace fw::settings;

constexpr char prefix[] = "/api/v1/settings/";
constexpr size_t maxBody = 2048;

struct Binding
{
    const char *key;
    const Group &group;
    void *live; // where the draft of the group is in the configuration
    uint8_t reports; // what goes out again soon, as bits of Reports
    // A new sensor starts with its new settings. Radios and the APRS-IS link find a change
    // by themselves.
    bool sensors = false;
    // A list has a path for each row, such as sensor/1 to sensor/10. Without a
    // size of the rows the group knows where each one is.
    uint8_t rows = 0;
    uint16_t rowSize = 0;
    void (*apply)() = nullptr; // brings a change into use, after it was saved
};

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

#ifdef ST7735_LED_K_Pin
void applyBrightness() { ledcWrite(ST7735_LED_K_Pin, config.disp_brightness); }
#else
constexpr void (*applyBrightness)() = nullptr;
#endif

const Binding bindings[] = {
    {"radio", radioGroup, &config.rf, 0},
#ifdef RF2
    {"radio2", radioGroup, &config.rf1, 0},
#endif
    {"transmit", transmitGroup, &config.tx_timeslot, 0},
    {"server", serverGroup, &config.aprs_port, 0},
    {"weather", weatherGroup, &config.wx_en, WeatherReport},
    {"weather_sources", weatherSourcesGroup, &config, WeatherReport},
    {"sensor", sensorGroup, config.sensor, 0, true, SENSOR_NUMBER, sizeof(SensorInfo)},
    {"igate", igateGroup, &config, IgateReports},
    {"igate_beacon", igateBeaconGroup, &config, IgateReports},
    {"igate_channel", channelGroup, config.igate_tlm_avg, IgateNames, false, channelCount},
    {"rf_to_inet", uplinkFilterGroup, &config.rf2inetFilter, 0},
    {"inet_to_rf", filterGroup, &config.inet2rfFilter, 0},
    {"digi", digiGroup, &config, DigiReports},
    {"digi_beacon", digiBeaconGroup, &config, DigiReports},
    {"digi_channel", channelGroup, config.digi_tlm_avg, DigiNames, false, channelCount},
    {"digi_filter", filterGroup, &config.digiFilter, 0},
    {"tracker", trackerGroup, &config, TrackerReports},
    {"tracker_position", trackerPositionGroup, &config, TrackerReports},
    {"tracker_channel", channelGroup, config.trk_tlm_avg, TrackerNames, false, channelCount},
    {"telemetry", telemetryGroup, &config, SystemTelemetry},
    {"telemetry_number", telemetryNumberGroup, &config, SystemTelemetry, false, telemetryNumbers},
    {"telemetry_bit", telemetryBitGroup, &config, SystemTelemetry, false, telemetryBits},
    {"wifi", wifiGroup, &config, 0, false, 0, 0, wifiConfigApplyRequest},
    {"wifi_station", wifiStationGroup, config.wifi_sta, 0, false, 5, sizeof(wifiSTA), wifiConfigApplyRequest},
    {"wifi_own", wifiOwnGroup, &config, 0, false, 0, 0, wifiConfigApplyRequest},
#ifndef NO_WIREGUARD
    {"vpn", vpnGroup, &config, 0},
#endif
#ifdef MQTT
    {"mqtt", mqttGroup, &config, 0, false, 0, 0, network::mqttReconnect},
    {"mqtt_topics", mqttTopicsGroup, &config, 0, false, 0, 0, network::mqttReconnect},
#endif
#ifdef BLUETOOTH
    {"bluetooth", bluetoothGroup, &config, 0},
#endif
    {"gnss", gnssGroup, &config, 0, false, 0, 0, startGnss},
    {"radio_pins", radioPinsGroup, &config.rf, 0},
#ifdef RF2
    {"radio2_pins", radio2PinsGroup, &config.rf1, 0},
#endif
    {"uart", uartGroup, &config, 0, false, uartCount},
    {"i2c", i2cGroup, &config, 0, false, i2cCount},
    {"commands", commandsGroup, &config, 0},
    {"message", messageGroup, &config, 0},
    {"tnc", tncGroup, &config, 0},
    {"modbus", modbusGroup, &config, 0},
#ifdef PPPOS
    {"modem", modemGroup, &config, 0},
#endif
    {"device", deviceGroup, &config, 0},
    {"web_login", loginGroup, &config, 0},
    {"clock", clockGroup, &config, 0, false, 0, 0, applyClock},
    {"own_path", ownPathGroup, config.path, 0, false, ownPaths, sizeof(config.path[0])},
    {"power", powerGroup, &config, 0},
    {"wait", waitGroup, &config.pwr_sleep_activate, 0},
#ifdef LOG_FILE
    {"log", logGroup, &config.log, 0},
#endif
#if defined OLED || defined ST7735_160x80
    {"display", displayGroup, &config, 0, false, 0, 0, applyBrightness},
    {"display_filter", filterGroup, &config.dispFilter, 0},
#endif
};

// Holds one answer until the response has sent its last byte. It formats one
// field at a time from its own copy of the settings.
struct Reply
{
    const Binding &binding;
    const unsigned row;
    void *const live; // read and written only under the settings lock
    alignas(8) uint8_t draft[maxDraft] = {}, before[maxDraft]; // what is wanted, and what was read
    Issue issues[maxFields] = {};
    uint32_t tag = 0;
    const char *error = nullptr;
    bool stored = false, saved = false, changed = false;

    Reply(const Binding &of, unsigned number)
        : binding(of), row(number), live(static_cast<char *>(of.live) + number * of.rowSize) {}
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
    const Field &field = binding.group.fields[index];
    const Limits limits = limitsOf(binding.group, index, draft);
    // Room for the characters that nextLine() adds.
    JsonObject json(line_, sizeof(line_) - 16);
    json.text("key", field.key);
    if (field.unit)
        json.text("unit", field.unit);
    if (field.traits & Drives)
        json.flag("drives", true);
    if (field.traits & Advanced)
        json.flag("advanced", true);
    if (limits.hex)
        json.flag("hex", true);
    if (!limits.active)
        json.flag("active", false);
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
    const unsigned count = binding.group.count;
    used_ = length_ = 0;
    if (next_ > count)
        return;
    if (!next_)
    {
        JsonObject json(line_, sizeof(line_) - 16);
        char text[9];
        snprintf(text, sizeof(text), "%08x", static_cast<unsigned>(tag));
        json.text("tag", text);
        if (error)
            json.text("error", error);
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
    const Group &group = reply.binding.group;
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
    return accept(group, reply.before, reply.draft, changed, reply.issues) ? Edits::Good : Edits::Refused;
}

enum class Stored { Busy, Changed, Done };

Stored store(Reply &reply)
{
    const Binding &binding = reply.binding;
    Edit edit;
    if (!edit)
        return Stored::Busy;
    alignas(8) uint8_t present[maxDraft];
    readLive(binding.group, reply.live, present, reply.row);
    if (!sameValues(binding.group, present, reply.before))
        return Stored::Changed;
    // Before the first change: the worker looks at it when this lock is free.
    if (binding.sensors)
        fw::sensor::requestReset();
    writeLive(binding.group, reply.live, reply.draft, reply.row);
    reply.changed = !sameValues(binding.group, reply.draft, reply.before);
    if (reply.changed)
        reportAgain(binding.reports);
    return Stored::Done;
}

// Reads the group and sets the tag. No lock is held afterwards.
bool copyLive(Reply &reply)
{
    const Read read;
    if (!read)
        return false;
    readLive(reply.binding.group, reply.live, reply.draft, reply.row);
    return true;
}

bool load(Reply &reply)
{
    if (!copyLive(reply))
        return false;
    const Group &group = reply.binding.group;
    std::memcpy(reply.before, reply.draft, sizeof(reply.before));
    reply.tag = tagOf(group, reply.draft);
    for (unsigned i = 0; i < group.count; ++i)
        reply.issues[i] = check(group, i, reply.draft);
    return true;
}

// The settings changed after the client read them. Show it the present ones.
void sendChanged(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply)
{
    if (!load(*reply))
        return sendBusy(request);
    reply->error = "The settings were changed elsewhere";
    sendReply(request, reply, 412);
}

void save(AsyncWebServerRequest *request, const std::shared_ptr<Reply> &reply)
{
    const Stored result = store(*reply);
    if (result == Stored::Busy)
        return sendBusy(request);
    if (result == Stored::Changed)
        return sendChanged(request, reply);
    reply->saved = fw::settings::save();
    reply->stored = true;
    if (reply->changed && reply->binding.apply)
        reply->binding.apply();
    reply->tag = tagOf(reply->binding.group, reply->draft);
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
            return sendError(request, 428, "{\"error\":\"Send the tag of the settings in If-Match\"}");
        char present[11];
        snprintf(present, sizeof(present), "\"%08x\"", static_cast<unsigned>(reply->tag));
        if (match->value() != present)
            return sendChanged(request, reply);
    }
    switch (applyBody(body.get(), *reply))
    {
    case Edits::Malformed: return sendError(request, 400, "{\"error\":\"Not JSON, or no such setting\"}");
    case Edits::Refused:
        if (!store)
            break;
        reply->error = "A value was refused. Nothing was stored";
        return sendReply(request, reply, 422);
    case Edits::Good:
        if (!store)
            break;
        return save(request, reply);
    }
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
    const Binding *binding = nullptr;
    for (const Binding &known : bindings)
        if (std::strlen(known.key) == length && !std::strncmp(known.key, name, length))
            binding = &known;
    unsigned long row = 0;
    if (binding && binding->rows)
    {
        // From 1, as on the page. Zero and a missing number are refused below.
        char *end = nullptr;
        row = rest[0] && rest[1] >= '0' && rest[1] <= '9' ? std::strtoul(rest + 1, &end, 10) - 1 : binding->rows;
        rest = end ? end : rest;
        if (row >= binding->rows)
            binding = nullptr;
    }
    const bool checkOnly = !std::strcmp(rest, "/check");
    if (!binding || (rest[0] && !checkOnly))
        return sendError(request, 404, "{\"error\":\"No such settings\"}");
    if (request->method() != (checkOnly ? HTTP_POST : HTTP_GET) && (checkOnly || request->method() != HTTP_PATCH))
        return sendError(request, 405, "{\"error\":\"Use GET, PATCH, or POST to /check\"}");

    // Before load(), which would read what a stranger has on trial.
    std::optional<signed_at::OwnerActs> owner;
    if (request->method() == HTTP_PATCH)
        owner.emplace();
    std::shared_ptr<Reply> reply(new (std::nothrow) Reply(*binding, row));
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
