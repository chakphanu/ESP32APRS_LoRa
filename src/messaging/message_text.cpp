#include "message_text.h"
#include <algorithm>
#include <cctype>
#include <charconv>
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

// The number of a message has one to five letters or digits (APRS101 page 71).
// Stations with reply-ACKs append "}" and up to two more to theirs.
static bool isNumber(std::string_view text)
{
    const size_t reply = text.find('}');
    if (reply != std::string_view::npos && (reply != 2 || text.size() > 5))
        return false;
    return !text.empty() && text.size() <= 5 && std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return isalnum(c) || c == '}';
    });
}

bool parseMessage(std::string_view line, Incoming &out)
{
    if (!unwrapThirdParty(line))
        return false;
    const size_t start = line.find("::");
    if (start == std::string_view::npos || !start)
        return false;
    const std::string_view body = line.substr(start + 2);
    // APRS101 pp. 71-72: the separator must immediately follow the nine-byte field.
    if (body.size() <= addresseeWidth || body[addresseeWidth] != ':')
        return false;
    out.from = line.substr(0, line.find('>'));
    out.to = trim(body.substr(0, addresseeWidth));
    if (sameCall(out.from, out.to))
        return false;

    out.text = trim(body.substr(addresseeWidth + 1));
    out.number = {};
    // The last one starts the number. Other stations may send more in the text.
    const size_t brace = out.text.rfind('{');
    if (brace != std::string_view::npos && isNumber(out.text.substr(brace + 1)))
    {
        out.number = out.text.substr(brace + 1);
        out.text = trim(out.text.substr(0, brace));
    }
    // Only the whole form "ack12345" or "rej12345" is an answer. A text may begin
    // with these letters.
    const std::string_view word = out.text.substr(0, 3);
    const bool answer = out.number.empty() && isNumber(out.text.substr(std::min<size_t>(3, out.text.size())));
    out.ack = answer && word == "ack";
    out.rejected = answer && word == "rej";
    if (out.ack || out.rejected)
        out.number = out.text.substr(3);
    return true;
}

std::string_view messageNumber(std::string_view number) { return number.substr(0, number.find('}')); }

// We write our numbers in decimal without leading zeros, and an answer repeats
// the text of the number.
bool ownId(std::string_view number, uint16_t &id)
{
    number = messageNumber(number);
    const char *const end = number.data() + number.size();
    const auto read = std::from_chars(number.data(), end, id);
    return read.ec == std::errc() && read.ptr == end && (number[0] != '0' || number.size() == 1);
}

bool Incoming::isTo(std::string_view call) const { return sameCall(to, call); }
uint16_t Incoming::id() const { return number.empty() ? 0 : atol(number.data()); }

} // namespace fw::messages
