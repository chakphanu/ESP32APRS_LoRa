#include "api_device.h"
#include "api_reply.h"
#include "json_body.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "aprs/telemetry.h"
#include "config.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "core/features.h"
#include "messaging/owner_acts.h"
#include "messaging/signed_at.h"
#include "storage/flash_gate.h"
#include "wireguard_vpn.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <LITTLEFS.h>
#include <WiFi.h>
#include <sys/time.h>
#include <memory>
#include <new>

namespace fw::web {
namespace {

// The name of this device for a VPN service. Whoever knows it can ask there for the
// same keys, so it is not a public answer.
void sendId(AsyncWebServerRequest *request)
{
    uint8_t mac[6] = {};
    WiFi.macAddress(mac);
    char id[13], text[32];
    snprintf(id, sizeof(id), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    JsonObject json(text);
    json.text("id", id);
    json.finish();
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", text);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

// The network that the device is in now. Its name is as private as in the settings.
void sendNetwork(AsyncWebServerRequest *request)
{
    char text[16 + 6 * 32]; // 32 bytes, each escaped
    JsonObject json(text);
    json.text("ssid", WiFi.isConnected() ? WiFi.SSID().c_str() : "");
    if (!json.finish())
        return sendProblem(request, 500, problems::answerTooLong);
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", text);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

void sendDone(AsyncWebServerRequest *request) { sendJson(request, 200, "{}"); }

// What the server of the VPN must know of this device. The private key stays here.
void sendVpnKey(AsyncWebServerRequest *request)
{
    char privateKey[sizeof(config.wg_private_key)];
    {
        settings::Edit edit; // Only to read a whole key.
        if (!edit)
            return sendBusy(request);
        strlcpy(privateKey, config.wg_private_key, sizeof(privateKey));
    }
    char publicKey[45], text[80];
    wireguard_public_key(privateKey, publicKey);
    JsonObject json(text);
    json.text("public_key", publicKey);
    json.finish();
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", text);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

// The library closes the connection after the answer, or when the browser is gone.
void reconnectVpn(AsyncWebServerRequest *request)
{
    wireguard_reconnect();
    sendDone(request);
}

void restartAfterAnswer(AsyncWebServerRequest *request)
{
    request->onDisconnect([] {
        // They survive a restart. Zero sends the names of the telemetry again.
        TLM_SEQ = IGATE_TLM_SEQ = DIGI_TLM_SEQ = 0;
        systemRestart("user request (web)");
    });
    sendDone(request);
}

void resetToFactory(AsyncWebServerRequest *request)
{
    const signed_at::OwnerActs owner;
    if (settings::savesLocked())
        return sendProblem(request, 409, problems::onTrial);
    bool saved = false;
    {
        // Other tasks read the settings without the lock, so they must not see them half done.
        std::unique_ptr<Configuration> fresh(new (std::nothrow) Configuration);
        if (!fresh)
            return sendBusy(request);
        defaultConfig(*fresh);
        settings::Edit edit;
        if (!edit)
            return sendBusy(request);
        config = *fresh;
        // Release before the writer can allocate its JSON document. Keep the edit
        // until submit so a concurrent change cannot replace the factory revision.
        fresh.reset();
        saved = edit.save();
    }
    const bool forgotten = signed_at::forgetKey();
    if (!saved)
        return sendProblem(request, 500, {"factory_not_saved", "The factory settings are in use now, but could not be saved"});
    if (!forgotten)
        return sendProblem(request, 500, {"key_not_removed", "The settings are the factory ones, but the key of the signed commands could not be removed"});
    // It may hold the passwords. After the save, because a format makes that fail and keeps
    // the file system busy.
    const storage::FlashUse flash;
    if (!flash)
        return sendBusy(request);
    if (LITTLEFS.exists(config_paths::brokenFile) && !LITTLEFS.remove(config_paths::brokenFile))
        return sendProblem(request, 500, {"old_file_not_removed", "The settings are the factory ones, but /broken.cfg with older settings could not be removed. Delete it on the page File"});
    restartAfterAnswer(request);
}

void reloadSettings(AsyncWebServerRequest *request)
{
    const signed_at::OwnerActs owner;
    switch (settings::reload())
    {
    case settings::ReloadResult::Loaded: return sendDone(request);
    case settings::ReloadResult::Busy: return sendBusy(request);
    case settings::ReloadResult::Failed: break;
    }
    sendProblem(request, 500, {"file_unreadable", "The file could not be read. Nothing was changed"});
}

constexpr size_t maxBody = 64;
constexpr uint32_t firstTime = 1767225600; // 2026: an earlier time is an error of the browser

void setTime(AsyncWebServerRequest *request)
{
    const Body body = takeBody(request);
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    if (refuseBody(request, body, maxBody))
        return;
    JsonDocument document;
    const bool good = !deserializeJson(document, body.get(), DeserializationOption::NestingLimit(1));
    const uint32_t utc = good ? document["utc"] | uint32_t{0} : 0;
    if (utc < firstTime)
        return sendProblem(request, 400, {"no_time", "Send the seconds since 1970 as utc"});
    const timeval now{static_cast<time_t>(utc), 0};
    if (settimeofday(&now, nullptr))
        return sendProblem(request, 500, {"clock_failed", "The clock could not be set"});
    sendDone(request);
}

template <void (*handle)(AsyncWebServerRequest *)> void withLogin(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    handle(request);
}

} // namespace

void registerDeviceApi(AsyncWebServer &server)
{
    server.on("/api/v1/device/id", HTTP_GET, withLogin<sendId>);
    server.on("/api/v1/device/network", HTTP_GET, withLogin<sendNetwork>);
    server.on("/api/v1/device/restart", HTTP_POST, withLogin<restartAfterAnswer>);
    server.on("/api/v1/device/factory", HTTP_POST, withLogin<resetToFactory>);
    server.on("/api/v1/device/reload", HTTP_POST, withLogin<reloadSettings>);
    if constexpr (fw::feature::vpn)
    {
        server.on("/api/v1/device/vpn", HTTP_GET, withLogin<sendVpnKey>);
        server.on("/api/v1/device/vpn", HTTP_POST, withLogin<reconnectVpn>);
    }
    server.on("/api/v1/device/time", HTTP_POST, setTime, nullptr, receiveBody<maxBody>);
}

} // namespace fw::web
