#include "message_text.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <strings.h>

namespace fw::messages {

constexpr size_t addresseeWidth = 9;

void appendAddressee(fw::aprs::LineWriter &line, const fw::aprs::Route &route, std::string_view addressee)
{
    appendHeader(line, route, "APE32L");
    addressee = addressee.substr(0, addresseeWidth);
    line.format(":%-*.*s:", int(addresseeWidth), int(addressee.size()), addressee.data());
}

std::string_view trim(std::string_view text)
{
    while (!text.empty() && isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return text;
}

static bool sameCall(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && !strncasecmp(a.data(), b.data(), a.size());
}

// An IGate sends messages from APRS-IS as third-party packets. The station that
// wrote the message is in the inner header (APRS101 page 86). Unwraps one packet.
// False if the inner one names no station, or is not a message itself.
static bool unwrapThirdParty(std::string_view &line)
{
    const size_t information = line.find(':');
    if (information == std::string_view::npos || line.substr(information + 1, 1) != "}")
        return true;
    line.remove_prefix(information + 2);
    constexpr size_t longestCall = 9;
    size_t size = 0;
    while (size < line.size() && (isalnum(static_cast<unsigned char>(line[size])) || line[size] == '-'))
        ++size;
    const size_t inner = line.find(':');
    return size && size <= longestCall && line[0] != '-' && line.substr(size, 1) == ">" && inner != std::string_view::npos &&
           line.substr(inner + 1, 1) == ":";
}

bool parseMessage(std::string_view line, Incoming &out)
{
    if (!unwrapThirdParty(line))
        return false;
    const size_t start = line.find("::");
    if (start == std::string_view::npos || !start)
        return false;
    const std::string_view body = line.substr(start + 2);
    if (body.size() <= addresseeWidth)
        return false;
    out.from = line.substr(0, line.find('>'));
    out.to = trim(body.substr(0, addresseeWidth));
    const size_t colon = body.find(':', addresseeWidth);
    if (colon == std::string_view::npos || sameCall(out.from, out.to))
        return false;

    out.text = trim(body.substr(colon + 1));
    out.number = {};
    // The last one starts the number. Other stations may send more in the text.
    const size_t brace = out.text.rfind('{');
    if (brace != std::string_view::npos && brace + 1 < out.text.size())
    {
        out.number = out.text.substr(brace + 1);
        out.text = trim(out.text.substr(0, brace));
    }
    out.ack = out.text.substr(0, 3) == "ack";
    if (out.ack)
        out.number = out.text.substr(3);
    // Only the whole form "rej12345", so that a text may begin with these letters.
    const std::string_view rejectedNumber = out.text.substr(0, 3) == "rej" ? out.text.substr(3) : std::string_view();
    out.rejected = out.number.empty() && !rejectedNumber.empty() && rejectedNumber.size() <= 5 &&
                   std::all_of(rejectedNumber.begin(), rejectedNumber.end(),
                               [](unsigned char c) { return isalnum(c); });
    if (out.rejected)
        out.number = rejectedNumber;
    return true;
}

uint16_t Incoming::id() const { return number.empty() ? 0 : atol(number.data()); }

} // namespace fw::messages
