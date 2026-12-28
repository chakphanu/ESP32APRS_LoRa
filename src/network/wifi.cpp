#include "network/wifi.h"
#include "main.h"
#include "app/restart.h"
#include "board/profile.h"
#include "bus/uart.h"
#include "aprs/beacon.h"
#include "aprs/downlink.h"
#include "aprs/packet_type.h"
#include "aprs/telemetry_owner.h"
#include "commands/bt.h"
#include "display/queue.h"
#include "display/present.h"
#include "events.h"
#include "link.h"
#include "millis_timer.h"
#include "mqtt_link.h"
#include "network/syslog.h"
#include "network/ntp.h"
#include "network/tx_power.h"
#include "network/wifi_scan.h"
#include "ppp_control.h"
#include "config/serial_settings.h"
#include "webservice.h"
#include <ESP32Ping.h>
#include <TimeLib.h>
#include <atomic>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <esp_wifi.h>
#include "wireguard_vpn.h"

#include "core/features.h"
#include "network/modem.h"
#include "board/rtc.h"

using fw::network::aprsClient;
using fw::network::HealthCheck;

static MillisTimer ntpTimer;
static HealthCheck health;
static MillisTimer stationTimer; // The next attempt to connect the WiFi station.
// The station, the access point and what it was last started with.
static WiFiMulti wifiMulti;
static IPAddress ap_ip(192, 168, 4, 1);
static IPAddress ap_mask(255, 255, 255, 0);
static IPAddress ap_leaseStart(192, 168, 4, 2);
static IPAddress ap_dns(8, 8, 8, 8);
static String currentAPSSID = "";
static String currentAPPass = "";
std::atomic<bool> manualWiFi{false};
// Only taskNetwork publishes a safe point, after all per-iteration guards
// and buffers have been released. Only loop() can suspend or delete it.
std::atomic<bool> networkIdle{false};
unsigned long timerNetwork;
unsigned long timerNetwork_old;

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
    constexpr bool alwaysAP = fw::feature::buoy; // The only way into a buoy.
    return alwaysAP || wifiForceAP ? (config.wifi_mode | WIFI_AP_FIX) : config.wifi_mode;
}

// Rebuild the WiFiMulti AP list from the current configuration
static void wifiReloadAPList()
{
    wifiMulti.APlistClean();
    wifiMulti.setStrictMode(false);  // do not drop an AP that is not in the list
    wifiMulti.setAllowOpenAP(false); // join no network that the settings do not name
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

// run() reads the one scan result of the library by pointer, so nobody may delete it
// meanwhile. After the time of a scan the attempt counts as not connected.
static uint8_t connectFromList()
{
    const fw::network::ScanLease scan(10000);
    if (!scan)
        return WL_DISCONNECTED;
    return wifiMulti.run();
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

// The driver mode for a mode of the settings.
static wifi_mode_t driverMode(uint8_t wifiMode)
{
    return wifiMode == WIFI_STA_FIX      ? WIFI_MODE_STA
           : wifiMode == WIFI_AP_FIX     ? WIFI_MODE_AP
           : wifiMode == WIFI_AP_STA_FIX ? WIFI_MODE_APSTA
                                         : WIFI_MODE_NULL;
}

// Of the WiFi library, whose own WiFiProv takes it the same way: no header declares it.
bool wifiLowLevelInit(bool persistent);

// Gives the driver the own network while the radio is off. It would start with the one that its
// flash holds, the default without a password or that of earlier settings, until create().
static void prepareAccessPoint()
{
    if (WiFi.getMode() != WIFI_MODE_NULL || !wifiLowLevelInit(false))
        return;
    wifi_config_t own{};
    own.ap.ssid_len = strnlen(config.wifi_ap_ssid, sizeof(own.ap.ssid));
    memcpy(own.ap.ssid, config.wifi_ap_ssid, own.ap.ssid_len);
    own.ap.channel = 1;
    own.ap.max_connection = 4;
    own.ap.beacon_interval = 100;
    if (config.wifi_ap_pass[0])
    {
        own.ap.authmode = WIFI_AUTH_WPA2_PSK;
        own.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
        strlcpy(reinterpret_cast<char *>(own.ap.password), config.wifi_ap_pass, sizeof(own.ap.password));
    }
    // The driver takes these settings only in a mode with an access point.
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK || esp_wifi_set_config(WIFI_IF_AP, &own) != ESP_OK)
        log_w("The access point starts with the settings of the driver");
    // Forget the station of the flash too: older firmware may have left there an open
    // network that it joined by itself, and WiFi.reconnect() would join it again.
    wifi_config_t none{};
    if (esp_wifi_set_config(WIFI_IF_STA, &none) != ESP_OK)
        log_w("The driver keeps the station of its flash");
}

// The one way to switch the interfaces. A new station interface takes the host
// name from the library in mode(). A radio that was off has forgotten the
// transmit power, and takes it only once an interface has started, which the
// event task reports after mode() has returned.
static void radioMode(wifi_mode_t mode)
{
    WiFi.setHostname(config.host_name);
    if (mode != WIFI_MODE_NULL)
        prepareAccessPoint();
    WiFi.mode(mode);
    if (mode == WIFI_MODE_NULL)
        return;
    if (mode & WIFI_MODE_STA)
        WiFi.STA.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000);
    else
        WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000);
    WiFi.setTxPower((wifi_power_t)fw::network::txPower(config.wifi_power));
}

// Apply WiFi station/AP mode changes without rebooting
static void wifiApplyConfig()
{
    log_d("Applying WiFi configuration");
    wifiReloadAPList();
    fw::network::restartStationRetry();
    stationTimer.restart(millis(), 0);

    uint8_t wifiMode = wifiModeEffective();
    manualWiFi = (wifiMode & WIFI_AP_STA_FIX) != 0; // What the display shows and the button toggles.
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
            log_d("WiFi mode change %d -> %d", WiFi.getMode(), mode);
        radioMode(mode);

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
        radioMode((wifiMode & WIFI_AP_FIX) ? WIFI_MODE_AP : WIFI_MODE_NULL);
    }
    // The driver would open a network of its own name without a password.
    if (wifiMode & WIFI_AP_FIX)
        startAccessPoint(!hadAccessPoint);
    if (wifiMode & WIFI_AP_STA_FIX)
        webService(); // Starts once; a start with WiFi off did not.
}

static void wifiConnection()
{
    WiFi.disconnect(true, true, 500);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF); // Switch WiFi off

    delay(1000);
    const uint8_t wifiMode = wifiModeEffective();
    radioMode(driverMode(wifiMode));
    // At once: a new interface has the address of the library.
    if (wifiMode & WIFI_AP_FIX)
        startAccessPoint(true);
    wifiReloadAPList();
    if (connectFromList() == WL_CONNECTED)
    {
        fw::network::stationConnected();
        health.restart(millis(), HealthCheck::reconnectedMs);
        ntpTimer.restart(millis(), 2000);
        wifiTrackCurrentAP();
    }
}

// The links as they are now.
static fw::network::Links sampleLinks()
{
    return {{(wifiModeEffective() & WIFI_STA_FIX) != 0, WiFi.STA.connected(), WiFi.isConnected()},
            modemInterface(fw::settings::serialSettings().externalUart >= 0)};
}

// Starts the modem again when its link is lost, or when it is the only uplink and an
// address of the Internet stays silent. Its own address would answer without a network.
static void checkModemLink(PppRestart &pppRestart)
{
    const int16_t pppController = fw::settings::serialSettings().externalUart;
    const fw::network::Links links = sampleLinks();
    if (health.restartLostModem(links, millis()))
    {
        log_d("PPP link lost");
        pppRestart.request(pppController, fw::network::PppReason::LinkLost);
        return;
    }
    if (!fw::network::probeInternet(links))
        return;
    IPAddress googleIP;
    googleIP.fromString("8.8.8.8");
    const bool answered = ping_start(googleIP, 1, 0, 0, 5); // Often, so it holds the task for a short time only.
    log_d("Ping Google %s", answered ? "Success!!" : "Fail!");
    if (health.restartSilentModem(links, answered, millis()))
        pppRestart.request(pppController, fw::network::PppReason::Silent);
}

// The station and the own network at the start of the task.
static void startWifi(uint8_t wifiMode)
{
    radioMode(driverMode(wifiMode));

    if (wifiMode & WIFI_STA_FIX)
    {
        manualWiFi = true;
        wifiConnection();
    }

    if (wifiMode & WIFI_AP_FIX)
    {
        manualWiFi = true;
        log_d("Access point running. IP address: ");
        log_d("%s", WiFi.softAPIP().toString().c_str());
        // With a station, wifiConnection() has set the address of this radio start.
        startAccessPoint(!(wifiMode & WIFI_STA_FIX));
        if (!WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000))
        {
            if (auto *console = fw::bus::consoleStream())
                console->println("Failed to start AP!");
        }
    }

    // A forced AP only waits one minute for a client, then the saved mode returns.
    if (wifiForceAP)
        wifiForceAPTimeout = millis() + 60000;
}

// What the event task asked for since the last pass.
static void serveRequests()
{
    const auto requests = fw::network::takeRequests();
    if (requests.renewVpn)
    {
        if constexpr (fw::feature::vpn)
            fw::network::vpnRenewAt(requests.renewVpnAt);
    }
    using Request = fw::network::StationRetry::Request;
    // Association can recover after takeRequests() handed off the request.
    if (requests.station == Request::None || !(wifiModeEffective() & WIFI_STA_FIX) ||
        WiFi.isConnected() || systemRebootPending)
        return;
    if (requests.station == Request::Rebuild)
    {
        health.restart(millis(), HealthCheck::firstMs);
        log_d("Performing full WiFi reconnection");
        wifiConnection();
    }
    else
    {
        // Let the driver finish tearing down the old link before WiFi.begin().
        stationTimer.restart(millis(), 500);
    }
}

// Forced AP after a hardware reset: if no client joins within one minute, fall back to the
// WiFi mode saved in the configuration.
static void serviceForcedAp()
{
    if (!wifiForceAP || wifiForceAPTimeout == 0)
        return;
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

// Connects a station that is down when its time has come. True when the station is up.
static bool serviceStation()
{
    if (!(wifiModeEffective() & WIFI_STA_FIX))
        return false;
    if (WiFi.isConnected())
    {
        if (currentAPIndex < 0 && (millis() - lastAPCheck > 5000))
        {
            lastAPCheck = millis();
            wifiTrackCurrentAP();
        }
        return true;
    }
    if (!stationTimer.due(millis()))
        return false;
    stationTimer.restart(millis(), 30000);
    log_d("WiFi Check Connection! mode=%d status=%d heap=%u",
          (int)WiFi.getMode(), (int)WiFi.status(), (unsigned int)ESP.getFreeHeap());

    uint8_t wifiStatus;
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
        wifiStatus = connectFromList();
        if (wifiStatus == WL_CONNECTED)
            wifiTrackCurrentAP(); // Or saved settings applied next would drop it.
    }
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    return wifiStatus == WL_CONNECTED;
}

// Sets the clock from the time server once a day, and soon after a new connection.
static void serviceClock()
{
    const uint32_t ntpNowMs = millis();
    if (!ntpTimer.due(ntpNowMs))
        return;
    ntpTimer.restart(ntpNowMs, 86400000);
    log_d("Contacting Time Server\n");
    fw::network::applyConfiguredNtp(true);
    vTaskDelay(1000 / portTICK_PERIOD_MS);
    struct tm tmstruct;
    if (!getLocalTime(&tmstruct, 3000))
    {
        ntpTimer.restart(millis(), 5000);
        return;
    }
    time_t systemTime;
    time(&systemTime);
    setTime(systemTime);
    fw::board::keepTime();
    health.restart(millis(), HealthCheck::clockSetMs);
    if constexpr (fw::feature::vpn)
        fw::network::vpnClockSet();
}

// At most one line of APRS-IS in each pass.
static void serviceAprsIs(char (&raw)[300], fw::aprs::HistoryWorkspace &history)
{
    const auto event = aprsClient.poll(raw);
    if (event == AprsIsSession::Event::None)
        return;
    health.restart(millis(), HealthCheck::serverHeardMs);
    if (event == AprsIsSession::Event::Verified && config.igate_bcn)
        igateBeaconRequest = true;
    if (event != AprsIsSession::Event::Packet)
        return;
    const size_t rawSize = strlen(raw);
    log_d("INET: %s\n", raw);
    const auto packet = fw::aprs::tnc2Payload(raw, rawSize, false);
    char srcCall[10];
    if (!fw::aprs::sourceCall(packet, srcCall))
        return;
    status.allCount++;
    status.isCount++;

    uint16_t type = pkgType(packet.info);
    if (type & FILTER_MESSAGE)
    {
        handleIncomingAPRS(raw);
    }
    int idx = pkgListUpdate(history, srcCall, raw, type, 1);
    if constexpr (fw::display::present)
        if (idx >= 0 && config.dispINET)
            pushRxDisp(raw, rawSize, type);
    // History and display have consumed the original Internet line.
    if (fw::aprs::sendDownlink(raw, rawSize, type))
    {
        if constexpr (fw::display::present)
        {
            char sts[50];
            snprintf(sts, sizeof(sts), "--SRC CALL--\n%s\n", srcCall);
            pushTxDisp(TXCH_3PTY, "TX INET->RF", sts);
        }
        log_d("INET2RF: %s\n", raw);
    }
}

// Rebuilds the station when its gateway stays silent.
static void checkGateway()
{
    if (!fw::network::probeGateway(sampleLinks()))
        return;
    log_d("Ping WiFi to %s\n", WiFi.gatewayIP().toString().c_str());
    IPAddress wifiIP;
    wifiIP.fromString(String(WiFi.gatewayIP().toString()));
    if (ping_start(wifiIP, 2, 0, 0, 10) == true)
    {
        log_d("Ping WiFi GW Success!!\n");
    }
    else
    {
        log_d("Ping WiFi Fail!\n");
        wifiConnection();
        health.stationRebuilt(millis());
    }
}

void taskNetwork(void *pvParameters)
{
    log_d("Task Network has been start");
    manualWiFi = false;

    // Listen for modem events
    fw::network::listenToEvents();

    const uint8_t wifiMode = wifiModeEffective();
    startWifi(wifiMode);

    health.restart(millis(), HealthCheck::firstMs);

    resetPppStatus();
    PppRestart pppRestart;
    if constexpr (fw::feature::pppos)
        pppRestart.request(fw::settings::serialSettings().externalUart, fw::network::PppReason::Boot);

    if (modemEnabled() || (wifiMode & WIFI_AP_STA_FIX))
        webService();
    bool retryBluetooth = !bluetooth_init();
    uint32_t bluetoothAttempt = retryBluetooth ? millis() : 0;

    char raw[300];
    static fw::aprs::HistoryWorkspace isHistory; // Only taskNetwork uses it.
    for (;;)
    {
        timerNetwork = micros() - timerNetwork_old;
        networkIdle = true;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        while (!networkIdle.exchange(false))
            vTaskDelay(1);
        timerNetwork_old = micros();

        // Retry after the idle claim. Only this task starts the stack.
        if (retryBluetooth && uint32_t(millis() - bluetoothAttempt) >= 5000)
        {
            retryBluetooth = !bluetooth_init();
            bluetoothAttempt = millis();
        }

        // Revoke uplink even when the offline path skips the service loop.
        const bool linkUp = fw::network::online(sampleLinks());
        if (!config.igate_en || !linkUp)
            aprsClient.stop();
        // In every pass with the state of the link. The part below also waits for
        // the station, which stays down in AP mode until the mode is applied.
        fw::network::mqttLink.service(linkUp);
        if constexpr (fw::feature::syslog)
            fw::network::syslogService(linkUp);

        // Apply WiFi settings saved from the web UI. A short delay lets the
        // HTTP response reach the browser before a possible reconnect.
        if (wifiConfigChanged && (millis() - wifiConfigChangedTime > 1500))
        {
            wifiConfigChanged = false;
            wifiApplyConfig();
        }

        serveRequests();
        pppRestart.service();
        serviceForcedAp();

        // A client of the access point keeps the task off the air until there is an uplink.
        if ((wifiModeEffective() & WIFI_AP_FIX) && WiFi.softAPgetStationNum() > 0 &&
            !fw::network::online(sampleLinks()))
        {
            vTaskDelay(9 / portTICK_PERIOD_MS);
            continue;
        }
        const bool stationUp = serviceStation();
        if (!fw::network::modemUp())
            health.modemDown();
        if (!stationUp && !fw::network::modemUp())
            continue;
        serviceClock();
        if constexpr (fw::feature::vpn)
            fw::network::vpnService();
        serviceAprsIs(raw, isHistory);
        if (health.due(millis()))
            checkGateway();
        if (health.modemDue(millis()))
            checkModemLink(pppRestart);
    } // for loop
}
