#include "network/wifi.h"
#include "wifi_state.h"
#include "main.h"
#include "app/restart.h"
#include "aprs/beacon.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "commands/bt.h"
#include "display/queue.h"
#include "igate_downlink.h"
#include "link.h"
#include "millis_timer.h"
#include "mqtt_connection.h"
#include "network/ntp.h"
#include "ppp_control.h"
#include "webservice.h"
#include <ESP32Ping.h>
#include <TimeLib.h>
#include <WiFi.h>
#include <lwip/netif.h>
#include "wireguard_vpn.h"

#ifdef PPPOS
#include <PPP.h>
#endif
#ifdef PCF85063
#include "pcf85063.h"
#endif

using fw::network::aprsClient;

static MillisTimer ntpTimer;
unsigned long pingTimeout;
unsigned long timerNetwork_old;
long timeNetwork;

int mqttRetry = 0;
long wifiTTL = 0;

// WiFi connect timeout per AP. Increase when connecting takes longer.
const uint32_t connectTimeoutMs = 5000;
uint8_t APStationNum = 0;

uint8_t wifiStatus = WL_DISCONNECTED;
bool vpnConnected = false;
bool wifiDisconnecting = false;
uint16_t wifiDisCount = 0;
unsigned long vpnTimeout = 0;
unsigned long mitiWifiTimeout = 0;

// WiFi current AP tracking for stable reconnection
int8_t currentAPIndex = -1;
unsigned long lastReconnectAttempt = 0;
unsigned long lastAPCheck = 0;

// Set when the web UI saves new WiFi station settings, applied by taskNetwork
volatile bool wifiConfigChanged = false;
volatile unsigned long wifiConfigChangedTime = 0;

// Reconnect requests raised by the WiFi event handler and executed by
// taskNetwork, so WiFi.begin()/wifiConnection() never run inside the event
// callback (that races with the WiFi driver and can panic).
volatile bool wifiReconnectRequest = false;
volatile bool wifiFullReconnectRequest = false;

// Runtime-only flag: a hardware reset from the EN pin (reported as a power-on
// reset) forces the soft-AP on for this boot. It is deliberately kept outside
// Configuration so it can never be written back to the config file.
bool wifiForceAP = false;
// Deadline for dropping the forced AP when no client joins it (0 = no deadline).
static unsigned long wifiForceAPTimeout = 0;

uint8_t wifiModeEffective()
{
    return wifiForceAP ? (config.wifi_mode | WIFI_AP_FIX) : config.wifi_mode;
}

// Rebuild the WiFiMulti AP list from the current configuration
static void wifiReloadAPList()
{
    wifiMulti.APlistClean();
    wifiMulti.setStrictMode(false);  // do not drop an AP that is not in the list
    wifiMulti.setAllowOpenAP(true);  // allow open networks from the list
    for (int i = 0; i < 5; i++)
    {
        if (config.wifi_sta[i].enable && config.wifi_sta[i].wifi_ssid[0] != 0)
        {
            wifiMulti.addAP(config.wifi_sta[i].wifi_ssid, config.wifi_sta[i].wifi_pass);
        }
    }
}

// Remember which configured station the current connection belongs to
static void wifiTrackCurrentAP()
{
    currentAPSSID = "";
    currentAPPass = "";
    currentAPIndex = -1;
    if (!WiFi.isConnected())
        return;

    currentAPSSID = WiFi.SSID();
    for (int i = 0; i < 5; i++)
    {
        if (config.wifi_sta[i].enable &&
            strcmp(config.wifi_sta[i].wifi_ssid, currentAPSSID.c_str()) == 0)
        {
            currentAPIndex = i;
            currentAPPass = config.wifi_sta[i].wifi_pass;
            log_d("Connected to AP[%d]: %s", i, currentAPSSID.c_str());
            break;
        }
    }
}

// Request applying the saved WiFi settings at runtime (called from the web UI)
void wifiConfigApplyRequest()
{
    wifiConfigChangedTime = millis();
    wifiConfigChanged = true;
}

// Apply WiFi station/AP mode changes without rebooting
static void wifiApplyConfig()
{
    log_d("Applying WiFi configuration");
    wifiReloadAPList();
    wifiDisCount = 0;
    wifiDisconnecting = false;
    lastReconnectAttempt = 0;
    mitiWifiTimeout = 0;

    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode & WIFI_STA_FIX)
    {
        // Keep a working connection only if it still matches the saved settings
        bool keep = WiFi.isConnected() && currentAPIndex >= 0 &&
                    config.wifi_sta[currentAPIndex].enable &&
                    currentAPSSID == config.wifi_sta[currentAPIndex].wifi_ssid &&
                    currentAPPass == config.wifi_sta[currentAPIndex].wifi_pass;

        currentAPSSID = "";
        currentAPPass = "";
        currentAPIndex = -1;

        wifi_mode_t mode = (wifiMode & WIFI_AP_FIX) ? WIFI_MODE_APSTA : WIFI_MODE_STA;
        if (WiFi.getMode() != mode)
        {
            log_d("WiFi mode change %d -> %d", WiFi.getMode(), mode);
            WiFi.mode(mode);
        }

        if (WiFi.isConnected() && !keep)
        {
            log_d("WiFi station settings changed, reconnecting");
            WiFi.disconnect(false, false); // keep the radio (and soft-AP) up
        }
    }
    else
    {
        currentAPSSID = "";
        currentAPPass = "";
        currentAPIndex = -1;

        if (WiFi.isConnected())
        {
            log_d("WiFi station disabled, disconnecting");
            WiFi.disconnect(false, false); // keep the radio (and soft-AP) up
        }
        wifi_mode_t mode = (wifiMode & WIFI_AP_FIX) ? WIFI_MODE_AP : WIFI_MODE_NULL;
        if (WiFi.getMode() != mode)
            WiFi.mode(mode);
    }
}

static void wifiConnection()
{
    WiFi.disconnect(true, true, 500);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF); // Switch WiFi off

    wifiTTL = 0;
    delay(1000);
    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode == WIFI_STA_FIX)
    { /**< WiFi station mode */
        WiFi.mode(WIFI_MODE_STA);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_FIX)
    { /**< WiFi soft-AP mode */
        WiFi.mode(WIFI_MODE_AP);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_STA_FIX)
    { /**< WiFi station + soft-AP mode */
        WiFi.mode(WIFI_MODE_APSTA);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else
    {
        WiFi.mode(WIFI_MODE_NULL);
    }
    wifiReloadAPList();
    WiFi.setHostname(config.host_name);
    if (wifiMulti.run() == WL_CONNECTED)
    {
        wifiDisCount = 0;
        pingTimeout = millis() + 60000;
        ntpTimer.restart(millis(), 2000);
        wifiTrackCurrentAP();
    }
}

static void onEvent(arduino_event_id_t event, arduino_event_info_t info)
{
    // The firmware is restarting: ignore the disconnects caused by the shutdown
    // so no reconnect is queued against a dying WiFi driver.
    if (systemRebootPending)
        return;

    switch (event)
    {
#ifdef PPPOS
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
                vpnConnected = false;
                vpnTimeout = millis() + 3000;
            }

#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    clientMQTT.disconnect();
                    clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                    clientMQTT.setCallback(mqtt_callback);
                }
                mqtt_reconnect();
            }
#endif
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
        pppTimeout = millis() + (60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_DISCONNECTED:
        log_d("PPP Disconnected");
        WiFi.AP.enableNAPT(false);
        pppTimeout = millis() + (60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_STOP:
        log_d("PPP Stopped");
        break;
#endif

    case ARDUINO_EVENT_WIFI_AP_START:
        log_d("AP Started");
        Serial.println(WiFi.AP);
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
        wifiDisCount = 0;
        wifiDisconnecting = false;
        // String info = "WiFi Infor:";
        // info += "\nSSID: " + WiFi.SSID();
        // info += "\nRSSI: " + String(WiFi.RSSI()) + "dBm";
        // info += "\nIP: " + WiFi.localIP().toString();
        // info += "\nGW IP: " + WiFi.gatewayIP().toString();
        // info += "\nMAC: " + WiFi.macAddress();
        // lv_label_set_text(ui_txtSystemInfo, info.c_str());
        if (config.vpn)
        {
            log_d("Setup Wireguard VPN by WiFi!");
            vpnConnected = false;
            vpnTimeout = millis() + 3000;
        }
#ifdef MQTT
        if (config.en_mqtt)
        {
            if (!clientMQTT.connected())
            {
                clientMQTT.disconnect();
                clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                clientMQTT.setCallback(mqtt_callback);
            }
            mqtt_reconnect();
        }
#endif
        log_d("WiFi Connected");
        break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        log_d("WiFi Disconnected, reason=%d", info.wifi_sta_disconnected.reason);
        wifiDisCount++;

        // Only raise a request here. Calling WiFi.begin() or wifiConnection()
        // from the WiFi event task races with the driver and can panic (seen
        // when taskNetwork started its own reconnect at the same moment).
        if (millis() > lastReconnectAttempt + 5000) // 5 seconds between attempts
        {
            lastReconnectAttempt = millis();

            // Full reconnect only after multiple failed attempts (reduced from 30 to 10)
            if (wifiDisconnecting == false && wifiDisCount > 10)
            {
                wifiDisCount = 0;
                wifiDisconnecting = true;
                pingTimeout = millis() + 10000;
                log_d("Multiple disconnects - requesting full WiFi reconnection");
                wifiFullReconnectRequest = true;
            }
            else
            {
                log_d("WiFi reconnect requested");
                wifiReconnectRequest = true;
            }
#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    clientMQTT.disconnect();
                    clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                    clientMQTT.setCallback(mqtt_callback);
                }
                mqtt_reconnect();
            }
#endif
#ifdef PPPOS
            if (config.vpn)
            {
                // if(PPP.connected()){
                vpnConnected = false;
                vpnTimeout = millis() + 1000;
                //}
            }
#endif
        }
        break;
    default:
        break;
    }
}

void taskNetwork(void *pvParameters)
{
    int c = 0;
    // char raw[500];
    log_d("Task Network has been start");
    manualWiFi = false;

    // Listen for modem events
    Network.onEvent(onEvent);

    // WiFi.onEvent(Wifi_connected,SYSTEM_EVENT_STA_CONNECTED);
    // WiFi.onEvent(Get_IPAddress, SYSTEM_EVENT_STA_GOT_IP);
    // WiFi.onEvent(Wifi_disconnected, SYSTEM_EVENT_STA_DISCONNECTED);

    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode == WIFI_STA_FIX)
    {
        /**< WiFi station mode */
        WiFi.mode(WIFI_MODE_STA);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_FIX)
    { /**< WiFi soft-AP mode */
        WiFi.mode(WIFI_MODE_AP);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_STA_FIX)
    { /**< WiFi station + soft-AP mode */
        WiFi.mode(WIFI_MODE_APSTA);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else
    {
        WiFi.mode(WIFI_MODE_NULL);
    }

    if (wifiMode & WIFI_STA_FIX)
    {
        manualWiFi = true;
        wifiConnection();
        wifiMulti.setStrictMode(false); // Default is true.  Library will disconnect and forget currently connected AP if it's not in the AP list.
        wifiMulti.setAllowOpenAP(true); // Default is false.  True adds open APs to the AP list.
    }

    if (wifiMode & WIFI_AP_FIX)
    {
        manualWiFi = true;
// Configure WiFi as an access point
// WiFi.softAP(config.wifi_ap_ssid, config.wifi_ap_pass); // Start HOTspot removing password will disable security
// WiFi.softAPConfig(local_IP, gateway, subnet);
#if (CORE_DEBUG_LEVEL > 0)
        log_d("Access point running. IP address: ");
        log_d("%s", WiFi.softAPIP().toString().c_str());
#endif
        // Start the Access Point
        WiFi.AP.begin();
        WiFi.AP.config(ap_ip, ap_ip, ap_mask, ap_leaseStart, ap_dns);
        WiFi.AP.create(config.wifi_ap_ssid, config.wifi_ap_pass);
        if (!WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000))
        {
            Serial.println("Failed to start AP!");
            // return;
        }
    }

    // A forced AP only waits one minute for a client, then the saved mode returns.
    if (wifiForceAP)
        wifiForceAPTimeout = millis() + 60000;

    // WiFi.setSleep(false);
    //  if (config.uart1_enable)
    //  {
    //      PPPOS_init(config.uart1_tx_gpio, config.uart1_rx_gpio, config.uart1_baudrate, 1, ppp_user, ppp_pass);
    //  }

    pingTimeout = millis() + 10000;
    unsigned long timeNetworkOld = millis();
    timeNetwork = 0;

#ifdef PPPOS
    //Initialize pppStatus
    memset(&pppStatus, 0, sizeof(pppType));
    strcpy(pppStatus.manufacturer, "N/A");
    strcpy(pppStatus.model, "N/A");
    strcpy(pppStatus.imei, "N/A");
    strcpy(pppStatus.imsi, "N/A");
    strcpy(pppStatus.oper, "N/A");
    pppStatus.rssi= -127;
    pppStatus.ip = 0;
    pppStatus.gateway = 0;
    PPPOS_Start(); // Start PPP connection if enabled
    pppTimeout = millis() + (600 * 1000);
#endif

#ifdef PPPOS
    if (config.ppp_enable || (wifiMode & WIFI_AP_STA_FIX))
#else
    if (wifiMode & WIFI_AP_STA_FIX)
#endif
        webService();
#ifdef BLUETOOTH
    bluetooth_init(); // Initialize Bluetooth if enabled
#endif

    ax25frame frame;
    char raw[300];
    for (;;)
    {
        unsigned long now = millis();
        timeNetwork = now - timeNetworkOld;
        timeNetworkOld = now;
        // wdtNetworkTimer = millis();
        // serviceHandle();
        timerNetwork = micros() - timerNetwork_old;
        networkIdle = true;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        while (!networkIdle.exchange(false))
            vTaskDelay(1);
        timerNetwork_old = micros();

        // Revoke uplink even when the offline path skips the service loop.
        if (!config.igate_en || (!WiFi.isConnected()
#ifdef PPPOS
                                 && !PPP.connected()
#endif
                                 ))
            aprsClient.stop();

        // Apply WiFi settings saved from the web UI. A short delay lets the
        // HTTP response reach the browser before a possible reconnect.
        if (wifiConfigChanged && (millis() - wifiConfigChangedTime > 1500))
        {
            wifiConfigChanged = false;
            wifiApplyConfig();
        }

        // Execute WiFi reconnect requests raised by the WiFi event handler
        if (wifiFullReconnectRequest)
        {
            wifiFullReconnectRequest = false;
            wifiReconnectRequest = false;
            if (wifiModeEffective() & WIFI_STA_FIX)
            {
                log_d("Performing full WiFi reconnection");
                wifiConnection();
            }
        }
        else if (wifiReconnectRequest)
        {
            wifiReconnectRequest = false;
            if ((wifiModeEffective() & WIFI_STA_FIX) && !WiFi.isConnected() && !systemRebootPending)
            {
                // Give the driver a moment to finish tearing the old link down
                // before WiFi.begin() is called again; reconnecting immediately
                // from the disconnect event used to reset the chip.
                mitiWifiTimeout = millis() + 500;
            }
        }

#ifdef PPPOS
        if (config.ppp_enable)
        {
            if (!PPP.connected())
            {
                if (millis() > pppTimeout)
                {
                    log_d("PPP connection timeout!");
                    PPPOS_Start(); // Restart PPP connection
                    pppTimeout = millis() + (600 * 1000);
                }
            }
        }

        if (WiFi.isConnected() == true || WiFi.softAPgetStationNum() > 0 || PPP.connected())
#else
        if (WiFi.isConnected() == true || WiFi.softAPgetStationNum())
#endif
        {
            if (takeLastHeard(millis()))
                event_lastHeard(false);
        }

        // Forced AP after a hardware reset: if no client joins within one
        // minute, fall back to the WiFi mode saved in the configuration.
        if (wifiForceAP && wifiForceAPTimeout != 0)
        {
            if (WiFi.softAPgetStationNum() > 0)
            {
                wifiForceAPTimeout = 0; // a client is using the recovery AP
                log_d("Forced WiFi AP: client connected, keeping AP for this boot");
            }
            else if ((long)(millis() - wifiForceAPTimeout) >= 0)
            {
                wifiForceAP = false;
                wifiForceAPTimeout = 0;
                log_d("Forced WiFi AP: no client within 60s, restoring configured WiFi mode");
                wifiApplyConfig();
            }
        }

        if (wifiModeEffective() & WIFI_AP_FIX)
        {
            APStationNum = WiFi.softAPgetStationNum();
            if (APStationNum > 0)
            {
// config.pwr_sleep_activate |= ACTIVATE_WIFI;
#ifdef PPPOS
                if ((WiFi.isConnected() == false) && (PPP.connected() == false))
#else
                if (WiFi.isConnected() == false)
#endif
                {
                    vTaskDelay(9 / portTICK_PERIOD_MS);
                    continue;
                }
            }
        }
        wifiStatus = WL_DISCONNECTED;
        if (wifiModeEffective() & WIFI_STA_FIX)
        {
            if (WiFi.isConnected() == false)
            {
                if (millis() > mitiWifiTimeout)
                {
                    mitiWifiTimeout = millis() + 30000;
                    log_d("WiFi Check Connection! mode=%d status=%d heap=%u",
                          (int)WiFi.getMode(), (int)WiFi.status(), (unsigned int)ESP.getFreeHeap());

                    if (!(WiFi.getMode() & WIFI_MODE_STA))
                    {
                        // The station interface was stopped (mode change or WiFi
                        // switched off). Poking WiFi.begin() into a stopped driver
                        // can reset the chip, so rebuild the interface instead.
                        log_d("WiFi station interface is down, full reconnect");
                        wifiConnection();
                        wifiStatus = WiFi.isConnected() ? WL_CONNECTED : WL_DISCONNECTED;
                    }
                    else if (currentAPIndex >= 0 && currentAPIndex < 5 && config.wifi_sta[currentAPIndex].enable && config.wifi_sta[currentAPIndex].wifi_ssid[0] != 0)
                    {
                        log_d("Reconnecting to current AP: %s", config.wifi_sta[currentAPIndex].wifi_ssid);
                        wifiStatus = WiFi.begin(
                            config.wifi_sta[currentAPIndex].wifi_ssid,
                            config.wifi_sta[currentAPIndex].wifi_pass
                        );
                    }
                    else
                    {
                        // Fallback to wifiMulti only if no current AP or current AP is disabled
                        log_d("Using wifiMulti to find available AP");
                        wifiStatus = wifiMulti.run();
                    }
                    vTaskDelay(2000 / portTICK_PERIOD_MS);
                }
            }
            else
            {
                wifiStatus = WL_CONNECTED;
                if (currentAPIndex < 0 && (millis() - lastAPCheck > 5000))
                {
                    lastAPCheck = millis();
                    wifiTrackCurrentAP();
                }
            }
        }
#ifdef PPPOS
        if ((wifiStatus == WL_CONNECTED) || (PPP.connected()))
#else
        if ((wifiStatus == WL_CONNECTED))
#endif
        {
            // config.pwr_sleep_activate |= ACTIVATE_WIFI;
            const uint32_t ntpNowMs = millis();
            if (ntpTimer.due(ntpNowMs))
            {
                ntpTimer.restart(ntpNowMs, 86400000);
// setSyncProvider(getNtpTime);
#if (CORE_DEBUG_LEVEL > 0)
                log_d("Contacting Time Server\n");
#endif
                fw::network::applyConfiguredNtp(true);
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                struct tm tmstruct;
                if (getLocalTime(&tmstruct, 3000))
                {
                    time_t systemTime;
                    time(&systemTime);
                    setTime(systemTime);
#ifdef PCF85063
                    pcf85063SaveSystemTime();
#endif
                    if (systemUptime == 0)
                    {
                        systemUptime = time(NULL);
                    }
                    pingTimeout = millis() + 2000;
                    if (config.vpn)
                    {
                        log_d("Setup Wireguard Setup!");
                        vpnTimeout = millis() + 10000;
                        if (!wireguard_active())
                        {
                            log_d("Setup Wireguard VPN!");
                            if (WiFi.isConnected())
                            {
                                wireguard_setup(NULL);
                                vpnConnected = true;
                            }
                            else
                            {
#ifdef PPPOS
                                if (PPP.connected())
                                {

                                    wireguard_setup((netif *)PPP.netif());
                                    vpnConnected = true;
                                }
#endif
                            }
                        }
                    }
                }
                else
                {
                    ntpTimer.restart(millis(), 5000);
                }
            }

            if (millis() > vpnTimeout && !vpnConnected && config.vpn)
            {
                vpnTimeout = millis() + 10000;
                log_d("RENEW Device Wireguard VPN!");
                wireguard_change_device();
                vpnConnected = true;
            }

            {
                const auto event = aprsClient.poll(raw);
                if (event != AprsIsSession::Event::None)
                {
                    pingTimeout = millis() + 300000;
                    if (event == AprsIsSession::Event::Verified && config.igate_bcn)
                        iGatetickInterval = millis() + 10000;
                    if (event == AprsIsSession::Event::Packet)
                    {
                        const size_t rawSize = strlen(raw);
                        log_d("INET: %s\n", raw);
                        if (ax25_encode(frame, raw, rawSize) > 0)
                        {
                            if (frame.header[1].ssidChar == true)
                            {
                                log_d("INET_INFO: Invalid AX.25 frame, missing SSID bit in header[1]");
                                continue;
                            }
                            status.allCount++;
                            status.isCount++;
                            char srcCall[15];
                            memset(srcCall, 0, sizeof(srcCall));
                            uint8_t srcSSID = (uint8_t)frame.header[1].ssid & 0x1F; // Get SSID (lower 5 bits)
                            srcSSID >>= 1;                                          // SSID is shifted right by 1 bit in AX.25 header
                            if (srcSSID == 0)
                                sprintf(srcCall, "%s", frame.header[1].addr);
                            else
                                sprintf(srcCall, "%s-%d", frame.header[1].addr, srcSSID);

                            uint16_t type = pkgType(&frame.data[0]);
                            if (type & FILTER_MESSAGE)
                            {
                                handleIncomingAPRS(String(raw));
                            }
                            int idx = pkgListUpdate(srcCall, raw, type, 1);
#if defined OLED || defined ST7735_160x80
                            if (idx >= 0 && config.rx_display && config.dispINET && (type & config.dispFilter))
                                pushRxDisp(raw, rawSize);
#endif
                            // Keep the operator's packet filter and the primary RF route.
                            if (config.inet2rf && (type & config.inet2rfFilter) && config.rf_en &&
                                (config.rf_mode == RF_MODE_LoRa || config.rf_mode == RF_MODE_G3RUH ||
                                 config.rf_mode == RF_MODE_GFSK))
                            {
                                // History and display have consumed the original Internet line.
                                const size_t length = formatIgateDownlink(raw, rawSize, sizeof(frame.data),
                                                                          config.igate_mycall, config.igate_ssid);
                                if (length && length < sizeof(txQueueType::Info) &&
                                    pkgTxPush(raw, length, 0, RF_CHANNEL))
                                {
#if defined OLED || defined ST7735_160x80
                                    char sts[50];
                                    snprintf(sts, sizeof(sts), "--SRC CALL--\n%s\n", srcCall);
                                    pushTxDisp(TXCH_3PTY, "TX INET->RF", sts);
#endif
                                    status.inet2rf++;
                                    log_d("INET2RF: %s\n", raw);
                                }
                            }
                        }
                    }
                }
            }

#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    mqtt_reconnect();
                }
                else
                {
                    clientMQTT.loop();
                }
            }
#endif

            if (millis() > pingTimeout)
            {
                bool wifiFlag=0,pppFlag=0;
                pingTimeout = millis() + 600000;
                if (wifiModeEffective() & WIFI_STA_FIX)
                {
                    log_d("Ping WiFi to %s\n", WiFi.gatewayIP().toString().c_str());
                    IPAddress wifiIP;
                    wifiIP.fromString(String(WiFi.gatewayIP().toString()));
                    if (ping_start(wifiIP, 2, 0, 0, 10) == true)
                    {
                        wifiFlag=1;
                        log_d("Ping WiFi GW Success!!\n");
                    }
                    else
                    {
                        wifiFlag=0;
                        log_d("Ping WiFi Fail!\n");
                        wifiConnection();
                    }
                }
// if (config.vpn)
// {
//     if (!wireguard_active())
//     {
//         log_d("Reconnection Wireguard VPN!");
//         wireguard_remove();
//         delay(1000);
//         if(WiFi.isConnected()){
//                 wireguard_setup(NULL);
//             }else{
//                 if(PPP.connected()){
//                     wireguard_setup((netif *)PPP.netif());
//                 }
//             }
//     }
//     IPAddress vpnIP;
//     vpnIP.fromString(String(config.wg_local_address));
//     log_d("Ping VPN to %s", vpnIP.toString().c_str());
//     if (ping_start(vpnIP, 2, 0, 0, 10) == true)
//     {
//         log_d("VPN Ping Success!");
//     }
//     else
//     {
//         log_d("VPN Ping Fail!");
//         wireguard_remove();
//         delay(1000);
//         wireguard_setup(NULL);

//     }
// }
#ifdef PPPOS
                if (config.ppp_enable)
                {
                    if (PPP.connected())
                    {
                        // IPAddress pppIP(pppStatus.ip);
                        log_d("Ping PPP to %s", PPP.localIP().toString().c_str());
                        if ((PPP.linkUp() == true) && (ping_start(PPP.localIP(), 2, 0, 0, 30) == true))
                        {
                            pppFlag=1;
                            log_d("PPP Ping Success!!");
                        }
                        else
                        {
                            pppFlag=0;
                            log_d("PPP Ping Fail!");
                            PPPOS_Start();
                            pppTimeout = millis() + (600 * 1000);
                        }
                    }
                }
                IPAddress googleIP;
                googleIP.fromString("8.8.8.8");
                if (ping_start(googleIP, 2, 0, 0, 10) == true)
                {
                    log_d("Ping Google Success!!\n");
                }
                else
                {
                    log_d("Ping Google Fail!\n");
                    if(wifiFlag==1)
                    {
                        wifiConnection();
                    }
                    if(pppFlag==1)
                    {
                        PPPOS_Start();
                        pppTimeout = millis() + (600 * 1000);
                    }
                }
#endif
            }
        }
    } // for loop
}
