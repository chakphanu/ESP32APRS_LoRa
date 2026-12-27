#pragma once

#include <cstdint>

namespace fw::network {

// When the WiFi station connects again after it lost its access point. No I/O:
// the user supplies the time and serializes the calls.
class StationRetry
{
public:
    enum class Request : uint8_t { None, Reconnect, Rebuild };

    // At most one attempt in five seconds. After more than ten drops the whole
    // interface is rebuilt, once until the station is up again. True if this
    // drop asks for an attempt.
    bool dropped(uint32_t now)
    {
        ++drops_;
        if (now - lastMs_ <= 5000)
            return false;
        lastMs_ = now;
        if (!rebuilding_ && drops_ > 10)
        {
            drops_ = 0;
            rebuilding_ = true;
            request_ = Request::Rebuild;
        }
        else if (request_ != Request::Rebuild)
        {
            request_ = Request::Reconnect;
        }
        return true;
    }

    void connected()
    {
        drops_ = 0;
        rebuilding_ = false;
        request_ = Request::None;
    }

    // New settings: count from zero, and do not wait for the last attempt.
    void restart()
    {
        connected();
        lastMs_ = 0;
    }

    Request take()
    {
        const Request request = request_;
        request_ = Request::None;
        return request;
    }

private:
    uint32_t lastMs_ = 0;
    uint16_t drops_ = 0;
    bool rebuilding_ = false;
    Request request_ = Request::None;
};

} // namespace fw::network
