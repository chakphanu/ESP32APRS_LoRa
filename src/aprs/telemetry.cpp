#include "telemetry_internal.h"
#include "telemetry_frame.h"
#include "aprs/path.h"
#include "aprs/tx.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include <WiFi.h>
#include <lwip/netif.h>
#include <cmath>
#include <cstring>
#include "wireguard_vpn.h"

#ifdef PPPOS
#include <PPP.h>
#include "network/ppp.h"
#endif

extern statusType statOld;

namespace {

std::string_view boundedText(const char *text, size_t capacity)
{
    return std::string_view(text, strnlen(text, capacity));
}

void enqueueTelemetry(const char *frame, size_t length, int delay, uint8_t sendMode)
{
    if (!length)
    {
        log_w("Telemetry frame format failed");
        return;
    }
    pkgTxPush(frame, length, delay, sendMode);
}

void queueTelemetry(std::string_view source, uint8_t ssid, uint8_t pathIndex,
                    std::string_view name, const char *raw, bool metadata,
                    int delay, uint8_t sendMode)
{
    if (!sendMode)
        return;

    const fw::aprs::TelemetryAddress address{
        source, ssid, pathIndex, fw::aprs::getPathView(pathIndex), name
    };
    char frame[sizeof(txQueueType::Info)];
    const size_t length = fw::aprs::formatTelemetryFrame(address, metadata, raw, frame, sizeof(frame));
    enqueueTelemetry(frame, length, delay, sendMode);
}

uint8_t systemTelemetryMode()
{
    uint8_t sendMode = 0;
    if (config.tlm0_2rf)
        sendMode |= RF_CHANNEL;
    if (config.tlm0_2inet)
        sendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.tlm0_2rf2)
        sendMode |= RF2_CHANNEL;
#endif
    return sendMode;
}

fw::aprs::TelemetryAddress systemTelemetryAddress()
{
    const uint8_t pathIndex = config.tlm0_path;
    return {boundedText(config.tlm0_mycall, sizeof(config.tlm0_mycall)),
            config.tlm0_ssid, pathIndex, fw::aprs::getPathView(pathIndex), {}};
}

size_t formatSystemLabels(bool units, char *frame, size_t cap)
{
    std::string_view fields[13];
    for (size_t i = 0; i < 13; ++i)
    {
        fields[i] = units ? boundedText(config.tlm0_UNIT[i], sizeof(config.tlm0_UNIT[i]))
                          : boundedText(config.tlm0_PARM[i], sizeof(config.tlm0_PARM[i]));
    }
    return fw::aprs::formatTelemetryLabels(systemTelemetryAddress(), units, fields, frame, cap);
}

} // namespace

fw::aprs::PositionTelemetryChannels fw::aprs::selectPositionTelemetryChannels(
    const uint8_t (&selectors)[telemetryBase91Channels])
{
    PositionTelemetryChannels channels{};
    for (uint8_t slot = 0; slot < telemetryBase91Channels; ++slot)
    {
        const uint8_t sensorId = selectors[slot];
        if (sensorId != 0)
            channels.entries[channels.count++] = {slot, sensorId};
    }
    return channels;
}

void fw::aprs::appendPositionTelemetry(String &comment, uint16_t sequence, const PositionTelemetryChannels &channels,
                                       const uint8_t (&precision)[telemetryBase91Channels],
                                       const float (&offset)[telemetryBase91Channels])
{
    if (channels.count == 0 || channels.count > telemetryBase91Channels)
        return;

    uint16_t values[telemetryBase91Channels];
    for (uint8_t i = 0; i < channels.count; ++i)
    {
        const auto &channel = channels.entries[i];
        if (channel.slot >= telemetryBase91Channels || channel.sensorId == 0 || channel.sensorId > SENSOR_NUMBER)
            return;
        const auto &sensor = sen[channel.sensorId - 1];
        if (!sensor.visable)
            return;

        const double data = sensor.sample;
        const double scale = pow(10.0, static_cast<double>(precision[channel.slot]));
        double value = (data + offset[channel.slot]) * scale;
        if (!std::isfinite(value))
            return;
        if (value < 0)
            value = 0;
        else if (value > telemetryBase91Max)
            value = telemetryBase91Max;
        values[i] = static_cast<uint16_t>(value);
    }

    char encoded[telemetryBase91Capacity];
    const size_t length = encodeTelemetryBase91(sequence, values, channels.count, encoded, sizeof(encoded));
    // String::concat preserves the existing comment if reserve fails.
    if (length)
        comment.concat(encoded, length);
}

void sendTelemetry_0_metadata()
{
    char frame[sizeof(txQueueType::Info)];
    uint8_t sendMode = systemTelemetryMode();
    if (sendMode)
    {
        const size_t length = formatSystemLabels(false, frame, sizeof(frame));
        enqueueTelemetry(frame, length, 0, sendMode);
    }

    sendMode = systemTelemetryMode();
    if (sendMode)
    {
        const size_t length = formatSystemLabels(true, frame, sizeof(frame));
        enqueueTelemetry(frame, length, 0, sendMode);
    }

    sendMode = systemTelemetryMode();
    if (sendMode)
    {
        const size_t length = fw::aprs::formatTelemetryEqns(systemTelemetryAddress(), config.tlm0_EQNS,
                                                          frame, sizeof(frame));
        enqueueTelemetry(frame, length, 0, sendMode);
    }

    sendMode = systemTelemetryMode();
    if (sendMode)
    {
        const size_t length = fw::aprs::formatTelemetryBits(systemTelemetryAddress(), config.tlm0_BITS_Active,
                                                          boundedText(config.tlm0_comment, sizeof(config.tlm0_comment)),
                                                          frame, sizeof(frame));
        enqueueTelemetry(frame, length, 0, sendMode);
    }
}

void sendTelemetry_0_data()
{
    const uint8_t sendMode = systemTelemetryMode();
    if (!sendMode)
        return;

    const uint8_t values[] = {systemTLM.A1, systemTLM.A2, systemTLM.A3, systemTLM.A4, systemTLM.A5};
    char frame[sizeof(txQueueType::Info)];
    const size_t length = fw::aprs::formatTelemetryData(systemTelemetryAddress(), systemTLM.Sequence, values,
                                                      systemTLM.BITS, config.tlm0_BITS_Active,
                                                      frame, sizeof(frame));
    enqueueTelemetry(frame, length, 0, sendMode);
}

void sendTelemetry_trk(char *raw, int dly_ms)
{
    uint8_t sendMode = 0;
    if (config.trk_loc2rf)
        sendMode |= RF_CHANNEL;
    if (config.trk_loc2inet)
        sendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.trk_loc2rf2)
        sendMode |= RF2_CHANNEL;
#endif
    queueTelemetry(boundedText(config.trk_mycall, sizeof(config.trk_mycall)),
                   config.trk_ssid, config.trk_path, boundedText(config.trk_item, sizeof(config.trk_item)),
                   raw, true, dly_ms, sendMode);
}

void sendTelemetry_igate(char *raw, int dly_ms)
{
    uint8_t sendMode = 0;
    if (config.igate_loc2rf)
        sendMode |= RF_CHANNEL;
    if (config.igate_loc2inet)
        sendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.igate_loc2rf2)
        sendMode |= RF2_CHANNEL;
#endif
    queueTelemetry(boundedText(config.igate_mycall, sizeof(config.igate_mycall)),
                   config.igate_ssid, config.igate_path, boundedText(config.igate_object, sizeof(config.igate_object)),
                   raw, true, dly_ms, sendMode);
}

void sendTelemetry_digi(char *raw, int dly_ms)
{
    uint8_t sendMode = 0;
    if (config.digi_loc2rf)
        sendMode |= RF_CHANNEL;
    if (config.digi_loc2inet)
        sendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.digi_loc2rf2)
        sendMode |= RF2_CHANNEL;
#endif
    queueTelemetry(boundedText(config.digi_mycall, sizeof(config.digi_mycall)),
                   config.digi_ssid, config.digi_path, {}, raw, true, dly_ms, sendMode);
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
