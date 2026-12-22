#pragma once

#include <cstdint>
#include "network/retry.h"

namespace fw::network {

// When the owner of the MQTT client connects and serves it. No I/O: the owner
// supplies the time and the state of the socket.
class MqttSession
{
public:
    enum class Step : uint8_t { None, Connect, Serve, Close };

    Step next(uint32_t now, bool enabled, bool linkUp, bool connected)
    {
        if (!enabled || !linkUp)
        {
            restart();
            online_ = connected;
            return connected && !enabled ? Step::Close : Step::None;
        }
        if (!connected && online_)
            failed(now); // Lost while the link was up.
        online_ = connected;
        if (connected)
            return Step::Serve;
        return now - sinceMs_ >= retryMs_ ? Step::Connect : Step::None;
    }

    void connected()
    {
        online_ = true;
        retryMs_ = 0;
    }

    void failed(uint32_t now)
    {
        online_ = false;
        sinceMs_ = now;
        retryMs_ = nextRetryMs(retryMs_);
    }

    // Connect at once on the next occasion.
    void restart()
    {
        online_ = false;
        retryMs_ = 0;
    }

private:
    uint32_t sinceMs_ = 0, retryMs_ = 0;
    bool online_ = false;
};

} // namespace fw::network
