// The events of the modem link. Runs in the event task.
#include "main.h"
#include "ppp_events.h"

#ifdef PPPOS
#include "ppp_control.h"
#include <IPAddress.h>

ModemEvent onPppEvent(arduino_event_id_t event, const arduino_event_info_t &info)
{
    switch (event)
    {
    case ARDUINO_EVENT_PPP_START:
        log_d("PPP Started");
        break;
    case ARDUINO_EVENT_PPP_CONNECTED:
        log_d("PPP Connected");
        publishPppUp(true);
        return ModemEvent::Connected;
    case ARDUINO_EVENT_PPP_GOT_IP:
    {
        const auto &address = info.got_ip.ip_info;
        publishPppAddress(address.ip.addr, address.gw.addr, address.netmask.addr);
        log_d("PPP Got IP");
        log_d("PPP IP: %s", IPAddress(address.ip.addr).toString().c_str());
        log_d("PPP Gateway: %s", IPAddress(address.gw.addr).toString().c_str());
        log_d("PPP Subnet: %s", IPAddress(address.netmask.addr).toString().c_str());
        return ModemEvent::ShareStart;
    }
    case ARDUINO_EVENT_PPP_LOST_IP:
        log_d("PPP Lost IP");
        publishPppAddress(0, 0, 0);
        publishPppUp(false);
        deferPppRestart(60 * 1000);
        return ModemEvent::ShareStop;
    case ARDUINO_EVENT_PPP_DISCONNECTED:
        log_d("PPP Disconnected");
        publishPppAddress(0, 0, 0);
        publishPppUp(false);
        deferPppRestart(60 * 1000);
        return ModemEvent::ShareStop;
    case ARDUINO_EVENT_PPP_STOP:
        log_d("PPP Stopped");
        publishPppAddress(0, 0, 0);
        publishPppUp(false);
        return ModemEvent::ShareStop;
    default:
        break;
    }
    return ModemEvent::None;
}
#endif
