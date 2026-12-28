#include "Arduino.h"
#include "at_command.h"
#include "radio_commands.h"
#include "setting_commands.h"
#include "commands/log_commands.h"
#include <optional>
#include <utility>
#include "config.h"
#include "config_persistence.h"
#include "core/chip_id.h"
#include "core/time_zone.h"
#include "main.h"
#include "messaging/owner_acts.h"
#include "network/wifi.h"
#include "network/wifi_scan.h"
#include <WiFi.h>


// Settings that never did anything. For a switch old scripts still get the answers of a
// device that has just started. The other two are refused, with the reason.
static const char *unusedSetting(const char *cmd, AtSource source)
{
    for (const char *name : {"AT+WX_TLM_INTERVAL", "AT+IGATE_MONICALL"})
        if (const size_t length = strlen(name); !strncmp(cmd, name, length) && (cmd[length] == '=' || !strcmp(cmd + length, "?")))
            return source == AtSource::Message ? "ERR" : "ERR: this setting is gone"; // The run of a message stops at the bare word.
    for (const char *name : {"AT+TITLE", "AT+MODEM", "AT+TRK_SAT", "AT+TRK_DX"})
    {
        const size_t length = strlen(name);
        if (strncmp(cmd, name, length))
            continue;
        if (!strcmp(cmd + length, "?"))
            return "0";
        if (!strcmp(cmd + length, "=0") || !strcmp(cmd + length, "=1"))
            return "OK";
    }
    return nullptr;
}

// "2026-12-20 12:34:56", also in quotes or without the seconds.
static bool readTime(const char *text, tmElements_t &time)
{
    if (*text == '"')
        ++text;
    int year, month, day, hour, minute, second = 0, used = 0;
    if (sscanf(text, "%4d-%2d-%2d %2d:%2d%n", &year, &month, &day, &hour, &minute, &used) != 5)
        return false;
    text += used;
    if (*text == ':')
    {
        if (sscanf(text, ":%2d%n", &second, &used) != 1)
            return false;
        text += used;
    }
    if (*text && strcmp(text, "\""))
        return false;
    if (year < 2024 || year > 2099 || month < 1 || month > 12)
        return false;
    static constexpr uint8_t daysOf[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int days = daysOf[month - 1] + (month == 2 && year % 4 == 0); // Right up to 2099.
    if (day < 1 || day > days || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return false;
    time = {};
    time.Year = year - 1970;
    time.Month = month;
    time.Day = day;
    time.Hour = hour;
    time.Minute = minute;
    time.Second = second;
    return true;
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
        systemRestart("user request (AT command)");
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
        char id[13];
        fw::chip::formatId(ESP.getEfuseMac(), id);
        return id;
    }

    // An order of the owner ends a trial that a stranger has started. The end of the trial
    // would take the order back.
    std::optional<fw::signed_at::OwnerActs> owner;

    if(cmd == "AT+SAVECONFIG")
    {
        if (source != AtSource::Message)
            owner.emplace();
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
        const fw::network::ScanLease scan;
        if (!scan)
            return "ERR: WiFi busy";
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

    const auto request = fw::at::parse(cmd.c_str());
    if (auto reply = fw::at::radioCommand(request))
        return std::move(*reply);

    if constexpr (fw::feature::logFile)
    {
        if (auto reply = fw::at::logCommand(cmd, replyLimit))
            return std::move(*reply);
    }

    if (source != AtSource::Message && cmd.indexOf('=') > 0)
        owner.emplace();
    if (const char *reply = unusedSetting(cmd.c_str(), source))
        return reply;

    // Setting the clock only reads the configured time zone.
    if (request.form == fw::at::Form::Set && request.name != "TIME")
    {
        fw::settings::Edit edit;
        if (!edit)
            return "ERR";
        if (auto reply = fw::at::settingCommand(request, config, source))
            return std::move(*reply);
        return "ERR";
    }

    fw::settings::Read read(fw::settings::Read::Mode::Wait);
    if (!read)
        return "ERR";
    if (request.form == fw::at::Form::Query)
    {
        if (auto reply = fw::at::settingCommand(request, config, source))
            return std::move(*reply);
    }

    if (cmd == "AT+WIFI?")
    {
        const auto wifiMode = wifiModeEffective();
        read.unlock();
        String mode = "";
        if (wifiMode == WIFI_AP_FIX)
            mode = "AP";
        else if (wifiMode == WIFI_STA_FIX)
            mode = "STA";
        else if (wifiMode == WIFI_AP_STA_FIX)
            mode = "AP+STA";
        else
            mode = "OFF";
        // Arduino 3.3.13 gives the configured name also while the station is not connected.
        const String ssid = WiFi.isConnected() ? WiFi.SSID() : String();
        mode = "Mode:" + mode + ",SSID:" + ssid + ",RSSI:" + String(WiFi.RSSI()) + "dBm";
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
        tmElements_t time;
        if (!readTime(cmd.c_str() + strlen("AT+TIME="), time))
            return "ERR";
        const time_t rtc = makeTime(time) - fw::zoneSeconds(config.timeZone);
        read.unlock();
        timeval tv = {rtc, 0};
        timezone tz = {(0) + DST_MN, 0};
        settimeofday(&tv, &tz);
        char answer[32];
        snprintf(answer, sizeof(answer), "Set Time: %d-%02d-%02d %02d:%02d:%02d", time.Year + 1970, time.Month, time.Day, time.Hour, time.Minute, time.Second);
        return answer;
    }

    if (cmd == "AT+AT_CMD_MSG?")
        return String(static_cast<int>(config.message_commands)); // Only the web page changes it.

    return "ERR";
}
