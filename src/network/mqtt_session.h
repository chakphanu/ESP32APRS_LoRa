#pragma once

#include <cstdint>

namespace fw::network {

// When the owner of the MQTT client connects and serves it. No I/O.
class MqttSession
{
public:
    enum class Step : uint8_t { None, Connect, Serve };

    Step next(bool enabled, bool linkUp, bool connected) const
    {
        if (!enabled || !linkUp)
            return Step::None;
        return connected ? Step::Serve : Step::Connect;
    }
};

} // namespace fw::network
