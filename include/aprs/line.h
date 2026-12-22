#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace fw::aprs {

// Bounded writer of one text line into storage of the caller. The first part
// that does not fit clears the line and ends it: later calls do nothing and
// length() is zero, so a cut line can never be sent by mistake.
class LineWriter
{
public:
    // The capacity includes the NUL. No storage behaves like a full line.
    LineWriter(char *out, size_t capacity);

    LineWriter &append(std::string_view text);
    LineWriter &append(char c) { return append(std::string_view(&c, 1)); }
    // A NUL written by %c ends the text of that call.
    LineWriter &format(const char *format, ...) __attribute__((format(printf, 2, 3)));
    void fail();

    bool ok() const { return ok_; }
    // Characters written so far, or zero after a failure.
    size_t length() const { return length_; }

    // For a formatter that writes into the rest of the line by itself.
    char *tail() { return out_ + length_; }
    size_t space() const { return ok_ ? capacity_ - length_ : 0; }
    void advance(size_t written);

private:
    char *out_;
    size_t capacity_;
    size_t length_ = 0;
    bool ok_;
};

// Origin and route of a line sent by this station. Views are borrowed only
// for the duration of a call.
struct Route
{
    std::string_view call;
    uint8_t ssid;
    // 0 no path, 1 to 4 a trace count in the destination SSID, 5 and up `path`.
    uint8_t pathIndex;
    std::string_view path;
};

// "CALL-SSID"
void appendStation(LineWriter &line, const Route &route);

// "CALL-SSID>DEST-n,PATH:" The single place that knows this rule.
void appendHeader(LineWriter &line, const Route &route, std::string_view destination);

} // namespace fw::aprs
