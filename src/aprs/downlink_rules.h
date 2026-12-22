#pragma once

#include <AX25.h>
#include <cstddef>
#include <cstdint>
#include <string_view>

// What may go from APRS-IS to RF, besides the packet filter of the operator. No I/O and no
// clock: every time is in seconds since the start.
namespace fw::aprs {

enum class Downlink : uint8_t
{
    Send,
    OwnCall,  // The message is for this device, which has taken it already.
    NotHeard, // The addressee of a message was not heard on RF.
    Repeated, // The same line went out a moment ago.
};

// The stations heard on RF. The table of the web pages cannot tell: it has a row for each type
// of packet, 20 or 30 in all, and those from APRS-IS push out the ones from RF.
class HeardStations
{
public:
    static constexpr size_t capacity = 64; // The one heard longest ago gives way.
    static constexpr uint32_t keptS = 30 * 60;

    void add(std::string_view call, uint32_t now);
    bool has(std::string_view call, uint32_t now) const;

private:
    struct Row
    {
        char call[10]; // With its SSID. Empty: free.
        uint32_t seen;
    };
    Row rows[capacity]{};
};

// "CALL-SSID" of the station that made the packet, directly or through a digipeater. Empty if
// it came over the Internet. The station inside a third-party packet was not heard.
std::string_view heardStation(const AX25Msg &packet, char (&call)[10]);

// The addressee of a message, also of an ack or rej, without the filling blanks. Empty if
// the information field holds none.
std::string_view addresseeOf(std::string_view info);

// The call signs of this device, each with its SSID.
struct OwnCalls
{
    static constexpr size_t capacity = 6; // Messages, IGate, digipeater, tracker, weather, telemetry.
    char calls[capacity][10]{};
    size_t count = 0;

    void add(std::string_view callAndSsid);
    void add(const char *call, unsigned ssid);
    bool has(std::string_view call) const;
};

// The lines sent on RF a moment ago. A line is its source, destination and information field:
// the same packet can come again over another path.
class SentLines
{
public:
    static constexpr size_t capacity = 32; // The oldest gives way.
    static constexpr uint32_t keptS = 30;

    // Take it before the line is rewritten for RF.
    static uint64_t keyOf(std::string_view line);
    bool has(uint64_t key, uint32_t now) const;
    void add(uint64_t key, uint32_t now);

private:
    struct Row
    {
        uint64_t key; // 0: free.
        uint32_t sent;
    };
    Row rows[capacity]{};
};

Downlink judgeMessage(std::string_view info, const OwnCalls &own, const HeardStations &heard, uint32_t now);

} // namespace fw::aprs
