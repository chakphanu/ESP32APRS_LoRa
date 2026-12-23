#include "events.h"
#include "main.h"
#include "bus/uart.h"
#include "ppp_control.h"
#include "core/features.h"
#include <IPAddress.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>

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

#ifdef PPPOS
void onPppEvent(arduino_event_id_t event, const arduino_event_info_t &info)
{
    switch (event)
    {
    case ARDUINO_EVENT_PPP_START:
        log_d("PPP Started");
        break;
    case ARDUINO_EVENT_PPP_CONNECTED:
        log_d("PPP Connected");
        if (!WiFi.isConnected())
        {
            if (config.vpn)
            {
                log_d("Setup Wireguard VPN by PPP!");
                renewVpnIn(3000);
            }
        }
        break;
    case ARDUINO_EVENT_PPP_GOT_IP:
        pppStatus.ip = info.got_ip.ip_info.ip.addr;
        pppStatus.gateway = info.got_ip.ip_info.gw.addr;
        pppStatus.netmask = info.got_ip.ip_info.netmask.addr;
        log_d("PPP Got IP");
        log_d("PPP IP: %s", IPAddress(pppStatus.ip).toString().c_str());
        log_d("PPP Gateway: %s", IPAddress(pppStatus.gateway).toString().c_str());
        log_d("PPP Subnet: %s", IPAddress(pppStatus.netmask).toString().c_str());
        WiFi.AP.enableNAPT(config.ppp_napt);
        break;
    case ARDUINO_EVENT_PPP_LOST_IP:
        log_d("PPP Lost IP");
        WiFi.AP.enableNAPT(false);
        deferPppRestart(60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_DISCONNECTED:
        log_d("PPP Disconnected");
        WiFi.AP.enableNAPT(false);
        deferPppRestart(60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_STOP:
        log_d("PPP Stopped");
        break;
    default:
        break;
    }
}
#else
void onPppEvent(arduino_event_id_t, const arduino_event_info_t &) {}
#endif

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
        stationConnected();
        if (config.vpn)
        {
            log_d("Setup Wireguard VPN by WiFi!");
            renewVpnIn(3000);
        }
        log_d("WiFi Connected");
        break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        log_d("WiFi Disconnected, reason=%d", info.wifi_sta_disconnected.reason);
        if (stationDropped())
        {
            log_d("WiFi reconnect requested");
            if (fw::feature::pppos && config.vpn)
                renewVpnIn(1000);
        }
        break;
    default:
        onPppEvent(event, info);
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
