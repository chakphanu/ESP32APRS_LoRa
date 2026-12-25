#include "downlink.h"
#include "downlink_rules.h"
#include "app/memory_ledger.h"
#include "app/statistics.h"
#include "app/task_mutex.h"
#include "aprs/packet_type.h"
#include "aprs/tx.h"
#include "config.h"
#include "igate_downlink.h"
#include <esp_timer.h>
#include <cstring>
#include <mutex>

namespace fw::aprs {

namespace {

TaskMutex heardMutex; // taskAPRS writes, taskNetwork reads.
HeardStations heardStations; // Empty after every start.
SentLines sentLines; // Of taskNetwork alone.
[[maybe_unused]] const bool noted = (fw::memory::noteMemory("Heard stations (IGate)", fw::memory::Kind::Fixed,
                                                           sizeof(heardStations) + sizeof(sentLines)), true);

// Unlike millis() this does not start again after 49 days.
uint32_t uptimeS() { return static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

// The radio for the lines from APRS-IS. A station heard only on the other one could not
// receive them. The choice is made here and nowhere else.
struct DownlinkRadio
{
    uint8_t number; // As in rfRxInfoType::rfch.
    uint8_t queueChannel;
    const RadioConfig &settings;
};
DownlinkRadio downlinkRadio() { return {1, RF_CHANNEL, config.rf}; }

bool transmits(const RadioConfig &radio)
{
    return radio.en && (radio.mode == RF_MODE_LoRa || radio.mode == RF_MODE_G3RUH || radio.mode == RF_MODE_GFSK);
}

// What this device answers to, and sends as. The other calls in the settings may be those of
// another device of the owner, which is on RF.
OwnCalls ownCalls()
{
    OwnCalls own;
    own.add(config.igate_mycall, config.igate_ssid);
    if (config.msg_enable)
        own.add({config.msg_mycall, strnlen(config.msg_mycall, sizeof(config.msg_mycall))});
    if (config.digi_en)
        own.add(config.digi_mycall, config.digi_ssid);
    if (config.trk_en)
        own.add(config.trk_mycall, config.trk_ssid);
    if (config.wx_en)
        own.add(config.wx_mycall, config.wx_ssid);
    if (config.tlm0_en)
        own.add(config.tlm0_mycall, config.tlm0_ssid);
    return own;
}

Downlink judgeType(std::string_view line, uint16_t type)
{
    if (!(type & FILTER_MESSAGE))
        return Downlink::Send;
    const std::string_view info = line.substr(std::min(line.find(':'), line.size() - 1) + 1);
    const OwnCalls own = ownCalls();
    const std::lock_guard<TaskMutex> guard(heardMutex);
    return judgeMessage(info, own, heardStations, uptimeS());
}

Downlink judge(std::string_view line, uint16_t type, uint64_t key)
{
    const Downlink verdict = judgeType(line, type);
    return verdict == Downlink::Send && sentLines.has(key, uptimeS()) ? Downlink::Repeated : verdict;
}

} // namespace

void noteHeard(const AX25Msg &packet, uint8_t radio)
{
    if (radio != downlinkRadio().number)
        return;
    char call[10];
    const std::string_view station = heardStation(packet, call);
    if (station.empty())
        return;
    const std::lock_guard<TaskMutex> guard(heardMutex);
    heardStations.add(station, uptimeS());
}

bool sendDownlink(char (&line)[300], size_t length, uint16_t type)
{
    const DownlinkRadio radio = downlinkRadio();
    // The operator's packet filter and the radio.
    if (!config.inet2rf || !(type & config.inet2rfFilter) || !transmits(radio.settings))
        return false;
    const uint64_t key = SentLines::keyOf({line, length});
    switch (judge({line, length}, type, key))
    {
    case Downlink::OwnCall:
        ++status.inet2rfOwn;
        return false;
    case Downlink::NotHeard:
        ++status.inet2rfNotHeard;
        return false;
    case Downlink::Repeated:
        ++status.inet2rfRepeated;
        return false;
    case Downlink::Send:
        break;
    }
    const size_t packet = formatIgateDownlink(line, length, sizeof(ax25frame::data), config.igate_mycall, config.igate_ssid);
    if (!packet || packet >= sizeof(txQueueType::Info) || !pkgTxPush(line, packet, 0, radio.queueChannel))
        return false;
    sentLines.add(key, uptimeS());
    ++status.inet2rf;
    return true;
}

} // namespace fw::aprs
