#include "telemetry_internal.h"
#include "aprs/path.h"
#include "aprs/tx.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include <WiFi.h>
#include <lwip/netif.h>
#include "wireguard_vpn.h"

#ifdef PPPOS
#include <PPP.h>
#include "network/ppp.h"
#endif

extern statusType statOld;

void sendTelemetry_0(char *raw, bool header)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (config.tlm0_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.tlm0_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.tlm0_mycall, config.tlm0_ssid);

    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (header)
    {
        if (config.tlm0_ssid == 0)
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.tlm0_mycall, config.tlm0_path, call, raw);
                else
                    snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.tlm0_mycall, call, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.tlm0_mycall, getPath(config.tlm0_path).c_str(), call, raw);
            }
        }
        else
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, call, raw);
                else
                    snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, call, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, getPath(config.tlm0_path).c_str(), call, raw);
            }
        }
    }
    else
    {
        if (config.tlm0_ssid == 0)
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s>APE32L-%d:%s", config.tlm0_mycall, config.tlm0_path, raw);
                else
                    snprintf(str, sizeof(str), "%s>APE32L:%s", config.tlm0_mycall, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s>APE32L,%s:%s", config.tlm0_mycall, getPath(config.tlm0_path).c_str(), raw);
            }
        }
        else
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s-%d>APE32L-%d:%s", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, raw);
                else
                    snprintf(str, sizeof(str), "%s-%d>APE32L:%s", config.tlm0_mycall, config.tlm0_ssid, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s-%d>APE32L,%s:%s", config.tlm0_mycall, config.tlm0_ssid, getPath(config.tlm0_path).c_str(), raw);
            }
        }
    }

    uint8_t SendMode = 0;
    if (config.tlm0_2rf)
        SendMode |= RF_CHANNEL;
    if (config.tlm0_2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.tlm0_2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), 0, SendMode);

#if 1
    if (config.tlm0_2rf)
    { // TLM SEND TO RF
        SendMode |= RF_CHANNEL;
        // char *rawP = (char *)malloc(rawData.length());
        //  rawData.toCharArray(rawP, rawData.length());
        // memcpy(rawP, rawData.c_str(), rawData.length());
        pkgTxPush(str, strlen(str), 0, RF_CHANNEL);
        // pushTxDisp(TXCH_RF, "TX DIGI POS", sts);
        // free(rawP);
    }
    if (config.tlm0_2inet)
        aprsWriteLine(str);
#endif
}

void sendTelemetry_trk(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (strlen(config.trk_item) > 3)
    {
        snprintf(call, sizeof(call), "%s", config.trk_item);
    }
    else
    {
        if (config.trk_ssid == 0)
            snprintf(call, sizeof(call), "%s", config.trk_mycall);
        else
            snprintf(call, sizeof(call), "%s-%d", config.trk_mycall, config.trk_ssid);
    }
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.trk_ssid == 0)
    {
        if (config.trk_path < 5)
        {
            if (config.trk_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.trk_mycall, config.trk_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.trk_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.trk_mycall, getPath(config.trk_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.trk_path < 5)
        {
            if (config.trk_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.trk_mycall, config.trk_ssid, config.trk_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.trk_mycall, config.trk_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.trk_mycall, config.trk_ssid, getPath(config.trk_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.trk_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.trk_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.trk_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);

    // if (config.trk_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.trk_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

void sendTelemetry_igate(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (strlen(config.igate_object) > 3)
    {
        snprintf(call, sizeof(call), "%s", config.igate_object);
    }
    else
    {
        if (config.igate_ssid == 0)
            snprintf(call, sizeof(call), "%s", config.igate_mycall);
        else
            snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    }
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.igate_ssid == 0)
    {
        if (config.igate_path < 5)
        {
            if (config.igate_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.igate_mycall, config.igate_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.igate_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.igate_mycall, getPath(config.igate_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.igate_path < 5)
        {
            if (config.igate_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.igate_mycall, config.igate_ssid, config.igate_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.igate_mycall, config.igate_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.igate_mycall, config.igate_ssid, getPath(config.igate_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.igate_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.igate_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.igate_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);
    // if (config.igate_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.igate_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

void sendTelemetry_digi(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);

    if (config.digi_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.digi_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.digi_mycall, config.digi_ssid);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.digi_ssid == 0)
    {
        if (config.digi_path < 5)
        {
            if (config.digi_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.digi_mycall, config.digi_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.digi_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.digi_mycall, getPath(config.digi_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.digi_path < 5)
        {
            if (config.digi_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.digi_mycall, config.digi_ssid, config.digi_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.digi_mycall, config.digi_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.digi_mycall, config.digi_ssid, getPath(config.digi_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.digi_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.digi_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.digi_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);
    // if (config.digi_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.digi_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

uint8_t getState(int ch)
{
    int val = 0;
    switch (ch)
    {
    case 0: // none
        val = 0;
        break;
    case 1: // allCount
        val = status.allCount - statOld.allCount;
        statOld.allCount = status.allCount;
        break;
    case 2: // rf2inet
        val = status.rf2inet - statOld.rf2inet;
        statOld.rf2inet = status.rf2inet;
        break;
    case 3: // inet2rf
        val = status.inet2rf - statOld.inet2rf;
        statOld.inet2rf = status.inet2rf;
        break;
    case 4: // digi
        val = status.digiCount - statOld.digiCount;
        statOld.digiCount = status.digiCount;
        break;
    case 5: // Drop
        val = status.dropCount - statOld.dropCount;
        statOld.dropCount = status.dropCount;
        break;
    case 6: // free internal RAM, KB
        val = ESP.getFreeHeap() / 1024;
        break;
    case 7: // battery voltage x10 (4.12V -> 41, use EQNS b=0.1)
        val = (int)(VBat * 10.0f);
        break;
    case 8: // CPU temperature, degree C
        val = (int)temperatureRead();
        break;
    case 9: // WiFi RSSI, positive magnitude (-67dBm -> 67, use EQNS b=-1)
        val = WiFi.isConnected() ? -(int)WiFi.RSSI() : 0;
        break;
#ifdef PPPOS
    case 10: // GSM/PPP RSSI, positive magnitude (-127 means unknown)
        val = (pppStatus.rssi <= -127 || pppStatus.rssi >= 0) ? 0 : -pppStatus.rssi;
        break;
#endif
    }
    if (val < 0)
        val = 0;
    else if (val > 255)
        val = 255;
    return val;
}

bool getBits(int ch)
{
    bool val = false;
    switch (ch)
    {
    case 0: // none
        val = 0;
        break;
    case 1: // IGATE Enable
        val = config.igate_en;
        break;
    case 2: // DIGI Enable
        val = config.digi_en;
        break;
    case 3: // WX Enable
        val = config.wx_en;
        break;
    case 4: // Sat Enable
        val = 0;
        break;
    case 5: // APRS-IS Status
        if (aprsFeedActive())
            val = 1;
        break;
    case 6: // VPN Status
        val = wireguard_active();
        break;
    case 7: // 4G LTE
#ifdef PPPOS
        if (PPP.connected())
            val = 1;
        else
#endif
            val = 0;
        break;
    case 8: // MQTT
#if defined(MQTT)
        if (clientMQTT.connected())
            val = 1;
        else
            val = 0;
        break;
#else
        val = 0;
#endif
        break;
    }
    return val;
}

void getTelemetry_0()
{
    systemTLM.A1 = getState(config.tml0_data_channel[0]);
    systemTLM.A2 = getState(config.tml0_data_channel[1]);
    systemTLM.A3 = getState(config.tml0_data_channel[2]);
    systemTLM.A4 = getState(config.tml0_data_channel[3]);
    systemTLM.A5 = getState(config.tml0_data_channel[4]);
    systemTLM.BITS = 0;
    if (getBits(config.tml0_data_channel[5]))
        systemTLM.BITS |= 0x01;
    if (getBits(config.tml0_data_channel[6]))
        systemTLM.BITS |= 0x02;
    if (getBits(config.tml0_data_channel[7]))
        systemTLM.BITS |= 0x04;
    if (getBits(config.tml0_data_channel[8]))
        systemTLM.BITS |= 0x08;
    if (getBits(config.tml0_data_channel[9]))
        systemTLM.BITS |= 0x10;
    if (getBits(config.tml0_data_channel[10]))
        systemTLM.BITS |= 0x20;
    if (getBits(config.tml0_data_channel[11]))
        systemTLM.BITS |= 0x40;
    if (getBits(config.tml0_data_channel[12]))
        systemTLM.BITS |= 0x80;
}
