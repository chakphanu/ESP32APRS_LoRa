#include "events.h"
#include "main.h"
#include "bus/uart.h"
#include "name_servers.h"
#include "ppp_events.h"
#include "network/modem.h"
#include <IPAddress.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <cstring>

namespace fw::network {
namespace {

// Shared by the event task and taskNetwork.
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
StationRetry station;
bool vpnPending = false;
uint32_t vpnAt = 0;

void renewVpnIn(uint32_t delayMs)
{
    const uint32_t at = millis() + delayMs;
    portENTER_CRITICAL(&mux);
    vpnPending = true;
    vpnAt = at;
    portEXIT_CRITICAL(&mux);
}

bool stationDropped()
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&mux);
    const bool asked = station.dropped(now);
    portEXIT_CRITICAL(&mux);
    return asked;
}

// An open network is for a station of the settings without a password only. WiFiMulti
// and the driver also join one that merely has the name of a protected station.
bool unwantedOpenNetwork(const arduino_event_info_t &info)
{
    const auto &network = info.wifi_sta_connected;
    if (network.authmode != WIFI_AUTH_OPEN)
        return false;
    for (const auto &entry : config.wifi_sta)
        if (entry.enable && !entry.wifi_pass[0] && network.ssid_len &&
            strnlen(entry.wifi_ssid, sizeof(entry.wifi_ssid)) == network.ssid_len &&
            !memcmp(entry.wifi_ssid, network.ssid, network.ssid_len))
            return false;
    return true;
}

// Runs in the event task. WiFi.begin() here would race with the driver and
// can panic, and any wait holds back the events that follow.
void onEvent(arduino_event_id_t event, arduino_event_info_t info)
{
    // The firmware is restarting: ignore the disconnects caused by the shutdown
    // so no reconnect is queued against a dying WiFi driver.
    if (systemRebootPending)
        return;

    switch (event)
    {
    case ARDUINO_EVENT_WIFI_AP_START:
        log_d("AP Started");
        if (auto *console = fw::bus::consoleStream())
            console->println(WiFi.AP);
        break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
        log_d("AP STA Connected");
        break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
        log_d("AP STA Disconnected");
        break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
        log_d("AP STA IP Assigned: ");
        log_d("%s", IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str());
        break;
    case ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED:
        log_d("AP Probe Request Received");
        break;
    case ARDUINO_EVENT_WIFI_AP_STOP:
        log_d("AP Stopped, mode=%d", (int)WiFi.getMode());
        break;
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        if (unwantedOpenNetwork(info))
        {
            log_d("Leaving an open network that the settings do not name");
            esp_wifi_disconnect();
            break;
        }
        stationConnected();
        if (config.vpn)
        {
            log_d("Setup Wireguard VPN by WiFi!");
            renewVpnIn(3000);
        }
        log_d("WiFi Connected");
        break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        learnNameServers(Route::Station);
        useNameServers(Route::Station);
        break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        if (modemUp())
            useNameServers(Route::Modem);
        log_d("WiFi Disconnected, reason=%d", info.wifi_sta_disconnected.reason);
        if (stationDropped())
        {
            log_d("WiFi reconnect requested");
            if (config.vpn && modemUp()) // The tunnel moves to the modem.
                renewVpnIn(1000);
        }
        break;
    default:
        switch (onPppEvent(event, info))
        {
        case ModemEvent::Connected:
            if (config.vpn && !WiFi.isConnected())
            {
                log_d("Setup Wireguard VPN by PPP!");
                renewVpnIn(3000);
            }
            break;
        case ModemEvent::ShareStart: // The access point shares the modem link.
            learnNameServers(Route::Modem);
            useNameServers(WiFi.isConnected() ? Route::Station : Route::Modem);
            WiFi.AP.enableNAPT(config.ppp_napt);
            break;
        case ModemEvent::ShareStop:
            WiFi.AP.enableNAPT(false);
            break;
        case ModemEvent::None:
            break;
        }
        break;
    }
}

} // namespace

void listenToEvents()
{
    // The core keeps a callback for good and walks its list without a lock, so
    // a task that is created again after Mode B must not add one more. Only
    // loop() creates the task.
    static bool listening = false;
    if (!listening)
        Network.onEvent(onEvent);
    listening = true;
    takeRequests(); // What the previous task left has no meaning now.
}

Requests takeRequests()
{
    portENTER_CRITICAL(&mux);
    const Requests requests{station.take(), vpnPending, vpnAt};
    vpnPending = false;
    portEXIT_CRITICAL(&mux);
    return requests;
}

void stationConnected()
{
    portENTER_CRITICAL(&mux);
    station.connected();
    portEXIT_CRITICAL(&mux);
}

void restartStationRetry()
{
    portENTER_CRITICAL(&mux);
    station.restart();
    portEXIT_CRITICAL(&mux);
}

} // namespace fw::network
