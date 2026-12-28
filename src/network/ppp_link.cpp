// The modem link as the network task and the consumers of its state use it.
#include "ppp_control.h"

#include "config.h"
#include <Arduino.h>
#include <PPP.h>
#include <atomic>
#include <cstring>
#include <freertos/FreeRTOS.h>

namespace {

portMUX_TYPE statusMux = portMUX_INITIALIZER_UNLOCKED;
fw::network::ModemInfo statusSnapshot = idleModem;
fw::network::PppStatus stateSnapshot;

// modemUp() answers from this: PPP.end() frees what PPP.connected() reads.
constexpr uint8_t linkUpBit = 1, linkClosedBit = 2;
std::atomic<uint8_t> linkBits{0};

class StatusGuard
{
public:
    StatusGuard() { portENTER_CRITICAL(&statusMux); }
    ~StatusGuard() { portEXIT_CRITICAL(&statusMux); }
    StatusGuard(const StatusGuard &) = delete;
    StatusGuard &operator=(const StatusGuard &) = delete;
};

} // namespace

namespace fw::network {

bool modemUp() { return linkBits.load() == linkUpBit; }

ModemState modemState()
{
    PppStatus status;
    {
        const StatusGuard guard;
        status = stateSnapshot;
    }
    return {pppPhaseName(status.phase), pppReasonName(status.reason), status.retrySeconds(millis())};
}

int modemRssi()
{
    const StatusGuard guard;
    return statusSnapshot.rssi;
}

ModemInfo modemInfo()
{
    const StatusGuard guard;
    return statusSnapshot;
}

} // namespace fw::network

bool modemEnabled() { return config.ppp_enable; }

void publishPppUp(bool up)
{
    if (up)
        linkBits.fetch_or(linkUpBit);
    else
        linkBits.fetch_and(static_cast<uint8_t>(~linkUpBit));
}

void closePppLink() { linkBits.store(linkClosedBit); }

void openPppLink() { linkBits.store(0); }

void publishPppState(const fw::network::PppStatus &status)
{
    const StatusGuard guard;
    stateSnapshot = status;
}

void resetPppStatus()
{
    const StatusGuard guard;
    statusSnapshot = idleModem;
}

void publishPppDetails(const fw::network::ModemInfo &details)
{
    const StatusGuard guard;
    memcpy(statusSnapshot.manufacturer, details.manufacturer, sizeof(details.manufacturer));
    memcpy(statusSnapshot.model, details.model, sizeof(details.model));
    memcpy(statusSnapshot.imei, details.imei, sizeof(details.imei));
    memcpy(statusSnapshot.imsi, details.imsi, sizeof(details.imsi));
    memcpy(statusSnapshot.oper, details.oper, sizeof(details.oper));
    statusSnapshot.rssi = details.rssi;
}

void publishPppAddress(uint32_t ip, uint32_t gateway, uint32_t netmask)
{
    const StatusGuard guard;
    statusSnapshot.ip = ip;
    statusSnapshot.gateway = gateway;
    statusSnapshot.netmask = netmask;
}

fw::network::Interface modemInterface(bool enabled) { return {enabled, PPP.linkUp(), PPP.connected()}; }
