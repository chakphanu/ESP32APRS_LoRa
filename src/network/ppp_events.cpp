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
        return ModemEvent::Connected;
    case ARDUINO_EVENT_PPP_GOT_IP:
        pppStatus.ip = info.got_ip.ip_info.ip.addr;
        pppStatus.gateway = info.got_ip.ip_info.gw.addr;
        pppStatus.netmask = info.got_ip.ip_info.netmask.addr;
        log_d("PPP Got IP");
        log_d("PPP IP: %s", IPAddress(pppStatus.ip).toString().c_str());
        log_d("PPP Gateway: %s", IPAddress(pppStatus.gateway).toString().c_str());
        log_d("PPP Subnet: %s", IPAddress(pppStatus.netmask).toString().c_str());
        return ModemEvent::ShareStart;
    case ARDUINO_EVENT_PPP_LOST_IP:
        log_d("PPP Lost IP");
        deferPppRestart(60 * 1000);
        return ModemEvent::ShareStop;
    case ARDUINO_EVENT_PPP_DISCONNECTED:
        log_d("PPP Disconnected");
        deferPppRestart(60 * 1000);
        return ModemEvent::ShareStop;
    case ARDUINO_EVENT_PPP_STOP:
        log_d("PPP Stopped");
        break;
    default:
        break;
    }
    return ModemEvent::None;
}
#endif
