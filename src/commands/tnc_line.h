#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include "aprs/telemetry_owner.h"

namespace fw::tnc {

// A line of an external device is taken only with a valid TNC2 header. Gives its
// information and the station that sent it.
inline bool tncPacket(std::string_view line, fw::aprs::Tnc2Payload &payload, char (&call)[10])
{
    payload = fw::aprs::tnc2Payload(line.data(), line.size(), false);
    return fw::aprs::sourceCall(payload, call);
}

// The stamp of a Yaesu record is the " [" after SOURCE>DESTINATION[,PATH]. Gives its
// position, or npos when the text before the first " [" is no such header.
inline size_t yaesuStamp(std::string_view record)
{
    const size_t stamp = record.find(" [");
    const std::string_view header = record.substr(0, stamp);
    const size_t gt = header.find('>');
    // A space or ':' tells that the " [" is within the information of a packet.
    if (stamp == std::string_view::npos || gt == std::string_view::npos || gt + 1 == header.size() ||
        header.find_first_of(" :") != std::string_view::npos)
        return std::string_view::npos;
    const fw::aprs::Tnc2Payload address{header.data(), header.data() + gt, nullptr, nullptr};
    char call[10];
    return fw::aprs::sourceCall(address, call) ? stamp : std::string_view::npos;
}

// The lines of an external TNC, built from the bytes as they arrive. A line exists when
// CR or LF has ended it, and empty lines are skipped.
class LineAssembler {
public:
    // The 299 bytes of the longest accepted packet and the Yaesu stamp within them.
    static constexpr size_t kCapacity = 400;
    // A line without a byte for this long was cut: the time of a full buffer at
    // 1200 baud, the slowest rate that a TNC port is expected to have.
    static constexpr uint32_t kSilenceMs = kCapacity * 10 * 1000 / 1200;

    // silenceEnds: for a sender that may leave the terminator out. Silence then ends
    // its line and does not drop it.
    explicit LineAssembler(uint32_t silenceMs = kSilenceMs, bool silenceEnds = false)
        : silenceMs_(silenceMs), silenceEnds_(silenceEnds) {}

    void reset()
    {
        length_ = header_ = 0;
        overflow_ = ready_ = false;
    }

    // True when this byte ends a line, which data() holds until the next call.
    // yaesu: a line that ends with ">:" gets the information from the line after it.
    bool feed(char byte, uint32_t nowMs, bool yaesu)
    {
        if (ready_)
            reset();
        lastMs_ = nowMs;
        if (byte != '\r' && byte != '\n')
        {
            // A line that does not fit is dropped up to its terminator.
            if (length_ == kCapacity)
                overflow_ = true;
            else
                line_[length_++] = byte;
            return false;
        }
        if (overflow_)
        {
            reset();
            return false;
        }
        const size_t added = length_ - header_;
        if (added == 0)
            return false;
        if (yaesu && added < kCapacity && isHeader({line_ + header_, added}))
        {
            // A header that follows one without information replaces it.
            std::memmove(line_, line_ + header_, added);
            line_[added] = '\n';
            length_ = header_ = added + 1;
            return false;
        }
        ready_ = true;
        return true;
    }

    // Call when the port has nothing to read. Bytes that wait in the driver are never late.
    // True when the silence has ended a line, which data() holds until the next call.
    bool idle(uint32_t nowMs)
    {
        if (nowMs - lastMs_ < silenceMs_)
            return false;
        if (silenceEnds_ && !ready_ && !overflow_ && length_ > header_)
            return ready_ = true;
        reset();
        return false;
    }

    const char *data() const { return line_; }
    size_t size() const { return length_; }

private:
    static bool isHeader(std::string_view line)
    {
        return yaesuStamp(line) != std::string_view::npos && line.find(">:") == line.size() - 2;
    }

    const uint32_t silenceMs_;
    const bool silenceEnds_;
    char line_[kCapacity];
    size_t length_ = 0;
    size_t header_ = 0; // Bytes of a Yaesu header that waits for its information.
    uint32_t lastMs_ = 0;
    bool overflow_ = false;
    bool ready_ = false;
};

} // namespace fw::tnc
