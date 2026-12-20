int mqttRetry = 0;
long wifiTTL = 0;

// WiFi connect timeout per AP. Increase when connecting takes longer.
const uint32_t connectTimeoutMs = 5000;
uint8_t APStationNum = 0;

#ifdef PPPOS
pppType pppStatus;
long int pppTimeout = 0;
#endif

IPAddress ap_ip(192, 168, 4, 1);
IPAddress ap_mask(255, 255, 255, 0);
IPAddress ap_leaseStart(192, 168, 4, 2);
IPAddress ap_dns(8, 8, 8, 8);

uint8_t wifiStatus = WL_DISCONNECTED;
bool vpnConnected = false;
bool wifiDisconnecting = false;
uint16_t wifiDisCount = 0;
unsigned long vpnTimeout = 0;
unsigned long mitiWifiTimeout = 0;

// WiFi current AP tracking for stable reconnection
String currentAPSSID = "";
String currentAPPass = "";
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
void wifiReloadAPList()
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
void wifiTrackCurrentAP()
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
void wifiApplyConfig()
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

void wifiConnection()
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

void onEvent(arduino_event_id_t event, arduino_event_info_t info)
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
