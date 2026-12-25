#include "core/features.h"
#include "api_about.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include "storage_room.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "app/task_stacks.h"
#include "board/profile.h"
#include "main.h"
#include "network/modem.h"
#include "network/wifi.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <cstring>

namespace fw::web {
namespace {

void describeChip(JsonObject &json)
{
    const uint64_t id = ESP.getEfuseMac();
    char text[16];
    snprintf(text, sizeof(text), "%04X%08X", unsigned(uint16_t(id >> 32)), unsigned(uint32_t(id)));
    json.text("board", board::profile.name);
    json.text("file", board::firmwareFile); // Empty: the author has no files for this device.
    json.text("version", VERSION);
    json.text("build", VERSION_BUILD);
    json.text("rf", RF_TYPE[config.rf.type < sizeof(RF_TYPE) / sizeof(RF_TYPE[0]) ? config.rf.type : 0]);
    json.text("chip", ESP.getChipModel());
    json.number("revision", ESP.getChipRevision());
    json.text("chip_id", text);
    json.text("start_cause", startCause());
    json.number("flash", ESP.getFlashChipSize());
    json.number("psram_free", ESP.getFreePsram());
    json.number("psram", ESP.getPsramSize());
    describeStorage(json, "files_used", "files");
}

// The RAM inside the chip. All values in byte.
void describeMemory(JsonObject &json)
{
    json.number("ram", ESP.getFreeHeap());
    json.number("ram_size", ESP.getHeapSize());
    json.number("ram_least", ESP.getMinFreeHeap());
    json.number("ram_block", ESP.getMaxAllocHeap());
    json.beginList("stacks");
    for (unsigned i = 0; i < taskStackCount; ++i)
    {
        const TaskStack stack = taskStack(i);
        if (!stack.size)
            continue;
        json.beginItem();
        json.text("name", stack.name);
        json.number("free", stack.free);
        json.number("size", stack.size);
        json.endItem();
    }
    json.endList();
}

void describeWifi(JsonObject &json)
{
    uint8_t protocol = 0;
    esp_wifi_get_protocol(WIFI_IF_STA, &protocol);
    char standard[8] = "";
    if (protocol & WIFI_PROTOCOL_11B)
        std::strcat(standard, "b");
    if (protocol & WIFI_PROTOCOL_11G)
        std::strcat(standard, "g");
    if (protocol & WIFI_PROTOCOL_11N)
        std::strcat(standard, "n");
    if (protocol & WIFI_PROTOCOL_LR)
        std::strcat(standard, "lr");
    json.number("wifi", wifiModeEffective());
    json.text("standard", standard);
    json.text("mac", WiFi.macAddress().c_str());
    json.number("channel", WiFi.channel());
    json.real("tx_power", true, WiFi.getTxPower() / 4.0, 1); // The driver counts quarters of a dB.
    json.text("ssid", WiFi.isConnected() ? WiFi.SSID().c_str() : "");
    json.text("ip", WiFi.localIP().toString().c_str());
    json.text("gateway", WiFi.gatewayIP().toString().c_str());
    json.text("dns", WiFi.dnsIP().toString().c_str());
}

template <size_t N> void field(JsonObject &json, const char *key, const char (&value)[N])
{
    json.text(key, value, strnlen(value, N));
}

void describeModem(JsonObject &json)
{
    if constexpr (!fw::feature::pppos)
        return;
    const network::ModemInfo modem = network::modemInfo();
    field(json, "modem_maker", modem.manufacturer);
    field(json, "modem", modem.model);
    field(json, "imei", modem.imei);
    field(json, "imsi", modem.imsi);
    field(json, "operator", modem.oper);
    json.real("modem_rssi", modem.rssi > -127, modem.rssi, 0);
    json.text("modem_ip", IPAddress(modem.ip).toString().c_str());
    json.text("modem_gateway", IPAddress(modem.gateway).toString().c_str());
}

void sendAbout(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    // Each byte of a name from outside may need six characters.
    constexpr size_t capacity = 1536 + 6 * (32 + sizeof(network::ModemInfo));
    const std::shared_ptr<char[]> text(new (std::nothrow) char[capacity]);
    if (!text)
        return sendBusy(request);
    JsonObject json(text.get(), capacity);
    describeChip(json);
    describeMemory(json);
    describeWifi(json);
    describeModem(json);
    const size_t length = json.finish();
    if (!length)
        return sendProblem(request, 500, problems::answerTooLong);
    sendText(request, text, length);
}

} // namespace

void registerAboutApi(AsyncWebServer &server)
{
    server.on("/api/v1/device/about", HTTP_GET, sendAbout);
}

} // namespace fw::web
