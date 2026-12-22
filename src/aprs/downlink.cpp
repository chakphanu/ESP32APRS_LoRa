#include "downlink.h"
#include "downlink_rules.h"
#include "app/statistics.h"
#include "app/task_mutex.h"
#include "aprs/packet_type.h"
#include "aprs/tx.h"
#include "config.h"
#include "igate_downlink.h"
#include <esp_timer.h>
#include <mutex>

namespace fw::aprs {

namespace {

TaskMutex heardMutex; // taskAPRS writes, taskNetwork reads.
HeardStations heardStations; // Empty after every start.

// Unlike millis() this does not start again after 49 days.
uint32_t uptimeS() { return static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

bool transmits(const RadioConfig &radio)
{
    return radio.en && (radio.mode == RF_MODE_LoRa || radio.mode == RF_MODE_G3RUH || radio.mode == RF_MODE_GFSK);
}

Downlink judge(std::string_view line, uint16_t type)
{
    if (!(type & FILTER_MESSAGE))
        return Downlink::Send;
    const std::string_view info = line.substr(std::min(line.find(':'), line.size() - 1) + 1);
    const std::lock_guard<TaskMutex> guard(heardMutex);
    return judgeMessage(info, heardStations, uptimeS());
}

} // namespace

void noteHeard(const AX25Msg &packet)
{
    char call[10];
    const std::string_view station = heardStation(packet, call);
    if (station.empty())
        return;
    const std::lock_guard<TaskMutex> guard(heardMutex);
    heardStations.add(station, uptimeS());
}

bool sendDownlink(char (&line)[300], size_t length, uint16_t type)
{
    // The operator's packet filter and the primary RF route.
    if (!config.inet2rf || !(type & config.inet2rfFilter) || !transmits(config.rf))
        return false;
    switch (judge({line, length}, type))
    {
    case Downlink::NotHeard:
        ++status.inet2rfNotHeard;
        return false;
    case Downlink::Send:
        break;
    }
    const size_t packet = formatIgateDownlink(line, length, sizeof(ax25frame::data), config.igate_mycall, config.igate_ssid);
    if (!packet || packet >= sizeof(txQueueType::Info) || !pkgTxPush(line, packet, 0, RF_CHANNEL))
        return false;
    ++status.inet2rf;
    return true;
}

} // namespace fw::aprs
