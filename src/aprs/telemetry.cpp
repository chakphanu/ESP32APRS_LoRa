#include "telemetry_internal.h"
#include "aprs/path.h"
#include "aprs/tx.h"
#include "app/statistics.h"
#include "board/battery_state.h"
#include "board/tsens.h"
#include "config_persistence.h"
#include "sensors/snapshot.h"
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

struct PositionMetadataConfig
{
    const char (&source)[10];
    const uint8_t &ssid;
    const uint8_t &pathIndex;
    const char (*name)[10];
    const bool &rf;
    const bool &inet;
#ifdef RF2
    const bool &rf2;
#endif
    const char (&parm)[5][10];
    const char (&unit)[5][8];
    const float (&eqns)[5][3];
    int delays[3];
};

uint8_t positionTelemetryMode(const PositionMetadataConfig &role)
{
    uint8_t sendMode = 0;
    if (role.rf)
        sendMode |= RF_CHANNEL;
    if (role.inet)
        sendMode |= INET_CHANNEL;
#ifdef RF2
    if (role.rf2)
        sendMode |= RF2_CHANNEL;
#endif
    return sendMode;
}

fw::aprs::TelemetryAddress positionTelemetryAddress(const PositionMetadataConfig &role)
{
    const uint8_t pathIndex = role.pathIndex;
    return {boundedText(role.source, sizeof(role.source)), role.ssid,
            pathIndex, fw::aprs::getPathView(pathIndex),
            role.name ? boundedText(*role.name, sizeof(*role.name)) : std::string_view{}};
}

size_t formatPositionLabels(const PositionMetadataConfig &role,
                            const fw::aprs::PositionTelemetryChannels &channels,
                            bool units, char *frame, size_t cap)
{
    std::string_view fields[13]{};
    for (size_t i = 0; i < channels.count; ++i)
    {
        const uint8_t slot = channels.entries[i].slot;
        fields[i] = units ? boundedText(role.unit[slot], sizeof(role.unit[slot]))
                          : boundedText(role.parm[slot], sizeof(role.parm[slot]));
    }
    return fw::aprs::formatTelemetryLabels(positionTelemetryAddress(role), units, fields, frame, cap);
}

void queuePositionMetadata(const PositionMetadataConfig &role,
                           const fw::aprs::PositionTelemetryChannels &channels)
{
    if (!channels.count || channels.count > fw::aprs::telemetryBase91Channels)
        return;
    for (size_t i = 0; i < channels.count; ++i)
        if (channels.entries[i].slot >= fw::aprs::telemetryBase91Channels)
            return;

    char frame[sizeof(txQueueType::Info)];
    for (size_t i = 0; i < 3; ++i)
    {
        const uint8_t sendMode = positionTelemetryMode(role);
        if (!sendMode)
            continue;
        const size_t length = i == 2
            ? fw::aprs::formatTelemetryEqns(positionTelemetryAddress(role), role.eqns,
                                          frame, sizeof(frame), &channels)
            : formatPositionLabels(role, channels, i == 1, frame, sizeof(frame));
        enqueueTelemetry(frame, length, role.delays[i], sendMode);
    }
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

bool fw::aprs::capturePositionTelemetryPlan(
    PositionTelemetryPlan &plan,
    const uint8_t (&selectors)[telemetryBase91Channels],
    const uint8_t (&precision)[telemetryBase91Channels],
    const float (&factor)[telemetryBase91Channels],
    const float (&offset)[telemetryBase91Channels])
{
    plan = {};
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return false;

    plan.channels = selectPositionTelemetryChannels(selectors);
    if (plan.channels.count)
    {
        memcpy(plan.precision, precision, sizeof(plan.precision));
        memcpy(plan.factor, factor, sizeof(plan.factor));
        memcpy(plan.offset, offset, sizeof(plan.offset));
        plan.inputsVersion = fw::sensor::requestedInputsVersion();
    }
    return true;
}

void fw::aprs::appendPositionTelemetry(LineWriter &line, uint16_t sequence, const PositionTelemetryPlan &plan)
{
    const auto &channels = plan.channels;
    if (channels.count == 0 || channels.count > telemetryBase91Channels)
        return;

    fw::sensor::SampleSnapshot snapshot;
    if (fw::sensor::copyCurrent(snapshot, plan.inputsVersion) != fw::data::ReadStatus::Ok)
        return;

    uint16_t values[telemetryBase91Channels];
    for (uint8_t i = 0; i < channels.count; ++i)
    {
        const auto &channel = channels.entries[i];
        if (channel.slot >= telemetryBase91Channels || channel.sensorId == 0 || channel.sensorId > SENSOR_NUMBER)
            return;
        const unsigned row = channel.sensorId - 1;
        if (!snapshot.value.valid(row))
            return;

        const double data = snapshot.value.sample[row];
        const double scale = pow(10.0, static_cast<double>(plan.precision[channel.slot]));
        double value = (data * plan.factor[channel.slot] + plan.offset[channel.slot]) * scale;
        if (!std::isfinite(value))
            return;
        if (value < 0)
            value = 0;
        else if (value > telemetryBase91Max)
            value = telemetryBase91Max;
        values[i] = static_cast<uint16_t>(std::lround(value));
    }

    char encoded[telemetryBase91Capacity];
    const size_t length = encodeTelemetryBase91(sequence, values, channels.count, encoded, sizeof(encoded));
    line.append(std::string_view(encoded, length));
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

void sendTelemetry_trk_metadata(const fw::aprs::PositionTelemetryChannels &channels)
{
    const PositionMetadataConfig role{
        config.trk_mycall, config.trk_ssid, config.trk_path, &config.trk_item,
        config.trk_loc2rf, config.trk_loc2inet,
#ifdef RF2
        config.trk_loc2rf2,
#endif
        config.trk_tlm_PARM, config.trk_tlm_UNIT, config.trk_tlm_EQNS, {5000, 10000, 15000}
    };
    queuePositionMetadata(role, channels);
}

void sendTelemetry_igate_metadata(const fw::aprs::PositionTelemetryChannels &channels)
{
    const PositionMetadataConfig role{
        config.igate_mycall, config.igate_ssid, config.igate_path, &config.igate_object,
        config.igate_loc2rf, config.igate_loc2inet,
#ifdef RF2
        config.igate_loc2rf2,
#endif
        config.igate_tlm_PARM, config.igate_tlm_UNIT, config.igate_tlm_EQNS, {3000, 6000, 9000}
    };
    queuePositionMetadata(role, channels);
}

void sendTelemetry_digi_metadata(const fw::aprs::PositionTelemetryChannels &channels)
{
    const PositionMetadataConfig role{
        config.digi_mycall, config.digi_ssid, config.digi_path, nullptr,
        config.digi_loc2rf, config.digi_loc2inet,
#ifdef RF2
        config.digi_loc2rf2,
#endif
        config.digi_tlm_PARM, config.digi_tlm_UNIT, config.digi_tlm_EQNS, {6000, 11000, 16000}
    };
    queuePositionMetadata(role, channels);
}

// statOld is retained and status is not. The difference of the two wraps around zero and
// so carries the counts that are not reported yet across any number of sleeps.
void keepTelemetryCounts()
{
    statOld.allCount -= status.allCount;
    statOld.rf2inet -= status.rf2inet;
    statOld.inet2rf -= status.inet2rf;
    statOld.digiCount -= status.digiCount;
    statOld.dropCount -= status.dropCount;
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
        val = (int)(fw::board::batterySnapshot().voltage * 10.0f);
        break;
    case 8: // CPU temperature, degree C
    {
        float temperature;
        if (fw::board::readChipTemperature(temperature, fw::board::TemperatureUse::Telemetry) &&
            std::isfinite(temperature))
        {
            if (temperature >= 255)
                val = 255;
            else if (temperature > 0)
                val = static_cast<int>(temperature);
        }
        break;
    }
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
        if (fw::network::mqttConnected())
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
