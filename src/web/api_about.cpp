#include "api_about.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include "main.h"
#include "network/ppp.h"
#include "network/wifi.h"
#include <Arduino.h>
#include <LITTLEFS.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <cstring>

namespace fw::web {
namespace {

// The name of the board, and that of its files on the server of the author. A board
// without files there has none.
struct Board
{
    const char *name, *file;
};
constexpr Board board =
#ifdef HT_CT62
    {"HT-CT62,ESP32-C3 DIY", "HTCT62"};
#elif LORA_TRACKER
    {"APRS LoRa Tracker Rev.1", "LoRaTracker"};
#elif ESP32C3_MINI
    {"ESP32-C3-Mini,ESP32-C3 DIY", "ESP32C3mini"};
#elif defined(TTGO_LORA32_V1)
    {"TTGO LORA32 V1,ESP32 DIY", "TTGO_LoRa32V1"};
#elif defined(TTGO_LORA32_V1_6)
    {"TTGO LORA32(T3) V1.6,ESP32 DIY", "TTGO_LoRa32_V16"};
#elif defined(TTGO_T_Beam_V1_2)
    {"TTGO_T_Beam_V1.2,ESP32 DIY", "TTGO_TBeam_V12"};
#elif defined(TTGO_LORA32_V21)
    {"TTGO_T_LORA32_V2.1-GPS,ESP32 DIY", "TTGO_LoRa32_V21"};
#elif defined(T_BEAM_S3_SUPREME)
    {"T_BEAM_S3_SUPREME", "TBEAM_S3_SUPREME"};
#elif defined(T_BEAM_S3_BPF)
    {"LilyGo T-Beam-BPF", "TBEAM_S3_BPF"};
#elif defined(T_BEAM_S3_1W)
    {"LilyGo T-Beam-1W", "TBEAM_S3_1W"};
#elif defined(HELTEC_HTIT_TRACKER)
    {"HELTEC HTIT-TRACKER,ESP32-S3 DIY", "HTITTracker"};
#elif defined(HELTEC_V3_GPS)
    {"HELTEC WiFi LoRa32 V3,ESP32-S3 DIY", "HELTEC_LoRa32_V3"};
#elif defined(APRS_LORA_HT)
    {"APRS LoRa HT,ESP32-S3 DIY", "LoRaHT"};
#elif defined(NAWS4)
    {"NAWS4,ESP32-S3 DIY", "NAWS4"};
#elif defined(APRS_LORA_DONGLE)
    {"APRS LoRa Dongle,ESP32-S3 DIY", "LoRaDongle"};
#elif defined(TTGO_T_Beam_V1_2_SX1262) || defined(TTGO_T_Beam_V1_2_SX1268)
    {"TTGO_T_Beam_V1_2_SX1262,TTGO_T_Beam_V1_2_SX1268", ""};
#elif defined(BV5DJ_BOARD)
    {"BV5DJ BOARD", ""};
#else
    {"UNKNOWN BOARD", ""};
#endif

void describeChip(JsonObject &json)
{
    const uint64_t id = ESP.getEfuseMac();
    char text[16];
    snprintf(text, sizeof(text), "%04X%08X", unsigned(uint16_t(id >> 32)), unsigned(uint32_t(id)));
    json.text("board", board.name);
    json.text("file", board.file);
    json.text("version", VERSION);
    json.text("build", VERSION_BUILD);
    json.text("rf", RF_TYPE[config.rf.type < sizeof(RF_TYPE) / sizeof(RF_TYPE[0]) ? config.rf.type : 0]);
    json.text("chip", ESP.getChipModel());
    json.number("revision", ESP.getChipRevision());
    json.text("chip_id", text);
    json.number("flash", ESP.getFlashChipSize());
    json.number("psram_free", ESP.getFreePsram());
    json.number("psram", ESP.getPsramSize());
    json.number("files_used", LITTLEFS.usedBytes());
    json.number("files", LITTLEFS.totalBytes());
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

#ifdef PPPOS
template <size_t N> void field(JsonObject &json, const char *key, const char (&value)[N])
{
    json.text(key, value, strnlen(value, N));
}

void describeModem(JsonObject &json)
{
    field(json, "modem_maker", pppStatus.manufacturer);
    field(json, "modem", pppStatus.model);
    field(json, "imei", pppStatus.imei);
    field(json, "imsi", pppStatus.imsi);
    field(json, "operator", pppStatus.oper);
    json.real("modem_rssi", pppStatus.rssi > -127, pppStatus.rssi, 0);
    json.text("modem_ip", IPAddress(pppStatus.ip).toString().c_str());
    json.text("modem_gateway", IPAddress(pppStatus.gateway).toString().c_str());
}
#endif

void sendAbout(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return request->requestAuthentication();
    fw::power::noteStandbyActivity();
    // Each byte of a name from outside may need six characters.
    constexpr size_t capacity = 1024 + 6 * (32 + sizeof(pppType));
    const std::shared_ptr<char[]> text(new (std::nothrow) char[capacity]);
    if (!text)
        return sendBusy(request);
    JsonObject json(text.get(), capacity);
    describeChip(json);
    describeWifi(json);
#ifdef PPPOS
    describeModem(json);
#endif
    const size_t length = json.finish();
    if (!length)
        return sendError(request, 500, "{\"error\":\"The answer is too long\"}");
    sendText(request, text, length);
}

} // namespace

void registerAboutApi(AsyncWebServer &server)
{
    server.on("/api/v1/device/about", HTTP_GET, sendAbout);
}

} // namespace fw::web
