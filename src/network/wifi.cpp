#include "network/wifi.h"
#include "wifi_state.h"
#include "main.h"
#include "app/restart.h"
#include "bus/uart.h"
#include "aprs/beacon.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "commands/bt.h"
#include "display/queue.h"
#include "events.h"
#include "igate_downlink.h"
#include "link.h"
#include "millis_timer.h"
#include "mqtt_link.h"
#include "network/ntp.h"
#include "ppp_control.h"
#include "config/serial_settings.h"
#include "webservice.h"
#include <ESP32Ping.h>
#include <TimeLib.h>
#include <atomic>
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

static MillisTimer ntpTimer, pingTimer, vpnTimer;
static MillisTimer stationTimer; // The next attempt to connect the WiFi station.
unsigned long timerNetwork_old;
long timeNetwork;

long wifiTTL = 0;

// WiFi connect timeout per AP. Increase when connecting takes longer.
const uint32_t connectTimeoutMs = 5000;
uint8_t APStationNum = 0;

uint8_t wifiStatus = WL_DISCONNECTED;
bool vpnConnected = false;

// WiFi current AP tracking for stable reconnection
int8_t currentAPIndex = -1;
unsigned long lastAPCheck = 0;

// Set when the web UI saves new WiFi settings, applied by taskNetwork
static std::atomic<uint32_t> wifiConfigChangedTime{0};
static std::atomic<bool> wifiConfigChanged{false};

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

// Starts the own network when its interface is new, and gives it the name and the
// password of the settings. Without a change its clients stay connected.
static void startAccessPoint(bool fresh)
{
    WiFi.AP.begin();
    if (fresh)
        WiFi.AP.config(ap_ip, ap_ip, ap_mask, ap_leaseStart, ap_dns);
    WiFi.AP.create(config.wifi_ap_ssid, config.wifi_ap_pass);
}

// Apply WiFi station/AP mode changes without rebooting
static void wifiApplyConfig()
{
    log_d("Applying WiFi configuration");
    wifiReloadAPList();
    fw::network::restartStationRetry();
    stationTimer.restart(millis(), 0);

    uint8_t wifiMode = wifiModeEffective();
    const bool hadAccessPoint = WiFi.getMode() & WIFI_MODE_AP;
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
    // The driver would open a network of its own name without a password.
    if (wifiMode & WIFI_AP_FIX)
        startAccessPoint(!hadAccessPoint);
    if (wifiMode & WIFI_AP_STA_FIX)
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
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
        fw::network::stationConnected();
        pingTimer.restart(millis(), 60000);
        ntpTimer.restart(millis(), 2000);
        wifiTrackCurrentAP();
    }
}

void taskNetwork(void *pvParameters)
{
    int c = 0;
    // char raw[500];
    log_d("Task Network has been start");
    manualWiFi = false;

    // Listen for modem events
    fw::network::listenToEvents();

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
        startAccessPoint(true);
        if (!WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000))
        {
            if (auto *console = fw::bus::consoleStream())
                console->println("Failed to start AP!");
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

    pingTimer.restart(millis(), 10000);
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
    PppRestart pppRestart;
    pppRestart.request(fw::settings::serialSettings().pppUart);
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
    static fw::aprs::HistoryWorkspace isHistory; // Only taskNetwork uses it.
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
        const bool linkUp = WiFi.isConnected()
#ifdef PPPOS
                            || PPP.connected()
#endif
            ;
        if (!config.igate_en || !linkUp)
            aprsClient.stop();
#ifdef MQTT
        // In every pass with the state of the link. The part below also waits for
        // wifiStatus, which stays down in AP mode until the mode is applied.
        fw::network::mqttLink.service(linkUp);
#endif

        // Apply WiFi settings saved from the web UI. A short delay lets the
        // HTTP response reach the browser before a possible reconnect.
        if (wifiConfigChanged && (millis() - wifiConfigChangedTime > 1500))
        {
            wifiConfigChanged = false;
            wifiApplyConfig();
        }

        const auto requests = fw::network::takeRequests();
        if (requests.renewVpn)
        {
            vpnConnected = false;
            const uint32_t now = millis();
            const int32_t left = requests.renewVpnAt - now;
            vpnTimer.restart(now, left > 0 ? left : 0);
        }
        if (requests.station == fw::network::StationRetry::Request::Rebuild)
        {
            pingTimer.restart(millis(), 10000);
            if (wifiModeEffective() & WIFI_STA_FIX)
            {
                log_d("Performing full WiFi reconnection");
                wifiConnection();
            }
        }
        else if (requests.station == fw::network::StationRetry::Request::Reconnect)
        {
            if ((wifiModeEffective() & WIFI_STA_FIX) && !WiFi.isConnected() && !systemRebootPending)
            {
                // Give the driver a moment to finish tearing the old link down
                // before WiFi.begin() is called again; reconnecting immediately
                // from the disconnect event used to reset the chip.
                stationTimer.restart(millis(), 500);
            }
        }

#ifdef PPPOS
        pppRestart.service();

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
                if (stationTimer.due(millis()))
                {
                    stationTimer.restart(millis(), 30000);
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
                    pingTimer.restart(millis(), 2000);
                    if (config.vpn)
                    {
                        log_d("Setup Wireguard Setup!");
                        vpnTimer.restart(millis(), 10000);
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

            if (vpnTimer.due(millis()) && !vpnConnected && config.vpn)
            {
                vpnTimer.restart(millis(), 10000);
                log_d("RENEW Device Wireguard VPN!");
                wireguard_change_device();
                vpnConnected = true;
            }

            {
                const auto event = aprsClient.poll(raw);
                if (event != AprsIsSession::Event::None)
                {
                    pingTimer.restart(millis(), 300000);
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
                                handleIncomingAPRS(raw);
                            }
                            int idx = pkgListUpdate(isHistory, srcCall, raw, type, 1);
#if defined OLED || defined ST7735_160x80
                            if (idx >= 0 && config.rx_display && config.dispINET && (type & config.dispFilter))
                                pushRxDisp(raw, rawSize);
#endif
                            // Keep the operator's packet filter and the primary RF route.
                            if (config.inet2rf && (type & config.inet2rfFilter) && config.rf.en &&
                                (config.rf.mode == RF_MODE_LoRa || config.rf.mode == RF_MODE_G3RUH ||
                                 config.rf.mode == RF_MODE_GFSK))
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

            if (pingTimer.due(millis()))
            {
                bool wifiFlag=0,pppFlag=0;
                pingTimer.restart(millis(), 600000);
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
                const int16_t pppController = fw::settings::serialSettings().pppUart;
                if (pppController >= 0)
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
                            pppRestart.request(pppController);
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
                        pppRestart.request(pppController);
                    }
                }
#endif
            }
        }
    } // for loop
}
