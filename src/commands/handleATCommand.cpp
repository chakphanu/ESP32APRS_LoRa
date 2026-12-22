#include "Arduino.h"
#include "handleATCommand.h"
#include "setting_commands.h"
#ifdef LOG_FILE
#include "commands/log_commands.h"
#endif
#include <utility>
#include "config.h"
#include "config_persistence.h"
#include "main.h"
#include "network/wifi.h"
#include <WiFi.h>


// Settings that never did anything. Old scripts still get the answers of a device that
// has just started.
static const char *unusedSetting(const char *cmd)
{
    static constexpr struct { const char *name, *value; bool flag; } unused[] = {
        {"AT+TITLE", "0", true}, {"AT+MODEM", "0", true}, {"AT+TRK_SAT", "0", true}, {"AT+TRK_DX", "0", true},
        {"AT+WX_TLM_INTERVAL", "0", false}, {"AT+IGATE_MONICALL", "", false}};

    for (const auto &item : unused)
    {
        if (strncmp(cmd, item.name, strlen(item.name)))
            continue;
        const char *rest = cmd + strlen(item.name);
        if (!strcmp(rest, "?"))
            return item.value;
        if (item.flag ? !strcmp(rest, "=0") || !strcmp(rest, "=1") : *rest == '=')
            return "OK";
    }
    return nullptr;
}

String handleATCommand(String cmd, AtSource source, size_t replyLimit)
{
    cmd.trim();
    if (!cmd.startsWith("AT"))
        return "";
    if (cmd == "AT")
        return "OK";

    if (cmd == "AT+RESET" || cmd == "AT+RESTART")
    {
        log_d("CMD Reset System");
        delay(3000);
        systemRestart("AT reset command");
    }

    // if(cmd == "AT+VERSION?")
    // {
    //     String ver = "Firmware Version: " + String(FIRMWARE_VERSION);
    //     ver += ", SDK Version: " + String(ESP.getSdkVersion());
    //     ver += ", Core Version: " + String(ARDUINO_ESP32_RELEASE);
    //     return ver;
    // }

    if(cmd == "AT+CHIPID?")
    {
        uint64_t chipid = ESP.getEfuseMac();
        String id = String((uint16_t)(chipid >> 32), HEX) + String((uint32_t)chipid, HEX);
        id.toUpperCase();
        return id;
    }

    if(cmd == "AT+SAVECONFIG")
    {
        if(fw::settings::save())
        {
            return "Configuration Saved";
        }
        else
        {
            return "Failed to Save Configuration";
        }
    }

    if(cmd == "AT+WIFI_DISCONNECT")
    {
        WiFi.disconnect(true);
        return "WiFi Disconnected";
    }

    if(cmd == "AT+WIFI_CONNECT")
    {
        WiFi.reconnect();
        return "WiFi Reconnecting";
    }

    if(cmd == "AT+WIFI_STATUS?")
    {
        String status = "WiFi Status: ";
        if (WiFi.status() == WL_CONNECTED)
        {
            status += "Connected";
        }
        else
        {
            status += "Disconnected";
        }
        return status;
    }


    if(cmd == "AT+WIFI_SCAN")
    {
        int16_t n = WiFi.scanNetworks();
        String scanResult = "Scan Complete: " + String(n) + " networks found.\n";
        for (int i = 0; i < n; ++i)
        {
            scanResult += String(i + 1) + ": ";
            scanResult += WiFi.SSID(i);
            scanResult += ", RSSI: " + String(WiFi.RSSI(i)) + "dBm";
            scanResult += ", BSSID: " + WiFi.BSSIDstr(i);
            scanResult += ", Channel: " + String(WiFi.channel(i));
            scanResult += ", Encryption: " + String((int)WiFi.encryptionType(i)) + "\n";
        }
        WiFi.scanDelete();
        return scanResult;
    }

    if (cmd == "AT+TIME?")
    {
        struct tm tmstruct;
        char strTime[20];
        tmstruct.tm_year = 0;
        getLocalTime(&tmstruct, 100);
        sprintf(strTime, "%d-%02d-%02d %02d:%02d:%02d", (tmstruct.tm_year) + 1900, (tmstruct.tm_mon) + 1, tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
        return String(strTime);
    }

#ifdef LOG_FILE
    if (auto reply = fw::at::logCommand(cmd, replyLimit))
        return std::move(*reply);
#endif

    fw::settings::Edit edit;
    if (!edit)
        return "ERR";

    if (auto reply = fw::at::settingCommand(fw::at::parse(cmd.c_str()), config, source))
        return std::move(*reply);

    if (const char *reply = unusedSetting(cmd.c_str()))
        return reply;

    if (cmd == "AT+WIFI?")
    {
        const auto wifiMode = wifiModeEffective();
        edit.unlock();
        String mode = "";
        if (wifiMode == WIFI_AP_FIX)
            mode = "AP";
        else if (wifiMode == WIFI_STA_FIX)
            mode = "STA";
        else if (wifiMode == WIFI_AP_STA_FIX)
            mode = "AP+STA";
        else
            mode = "OFF";
        mode = "Mode:" + mode + ",SSID:" + String(WiFi.SSID()) + ",RSSI:" + String(WiFi.RSSI()) + "dBm";
        return mode;
    }

    if(cmd == "AT+MODE?")
    {
        String mode = "MODE: ";
        if (config.igate_en)
            mode += "IGATE";
        if (config.digi_en)
            mode += ",DIGI";
        if (config.trk_en)
            mode += ",TRK";
        if (config.wx_en)
            mode += ",WX";
        if (config.tlm0_en)
            mode += ",TLM0";
        return mode;
    }

    if (cmd.startsWith("AT+TIME="))
    {
        cmd.remove(0, 8);
        cmd.replace("\"", "");
        char strTime[20];
        strlcpy(strTime, cmd.c_str(), sizeof(strTime));
        String date = getValue(strTime, ' ', 0);
        String time = getValue(strTime, ' ', 1);
        int yyyy = getValue(date, '-', 0).toInt();
        int mm = getValue(date, '-', 1).toInt();
        int dd = getValue(date, '-', 2).toInt();
        int hh = getValue(time, ':', 0).toInt();
        int ii = getValue(time, ':', 1).toInt();
        int ss = getValue(time, ':', 2).toInt();
        // int ss = 0;

        tmElements_t timeinfo;
        timeinfo.Year = yyyy - 1970;
        timeinfo.Month = mm;
        timeinfo.Day = dd;
        timeinfo.Hour = hh;
        timeinfo.Minute = ii;
        timeinfo.Second = ss;
        time_t timeStamp = makeTime(timeinfo);
        time_t rtc = timeStamp - (config.timeZone * 3600);
        edit.unlock();
        timeval tv = {rtc, 0};
        timezone tz = {(0) + DST_MN, 0};
        settimeofday(&tv, &tz);
        log_d("Set Time: %s", strTime);
        return "Set Time: " + String(strTime);
    }

    if (cmd == "AT+AT_CMD_MSG?")
        return String(static_cast<int>(config.message_commands)); // Only the web page changes it.

    return "ERR";
}
