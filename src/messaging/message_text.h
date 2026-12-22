#pragma once

#include "aprs/line.h"

// The text of APRS messages (APRS101 chapter 14) without settings or I/O.
namespace fw::messages {

// "CALL>APE32L,PATH::ADDRESSEE:", the start of a message and of its ack.
void appendAddressee(fw::aprs::LineWriter &line, const fw::aprs::Route &route, std::string_view addressee);

// Views into the received line.
struct Incoming
{
    std::string_view from;
    std::string_view to;
    std::string_view text;
    // Empty if the sender wants no ACK. What follows '{', or "ack" or "rej" when this is one of these answers.
    std::string_view number;
    bool ack;
    bool rejected; // The addressee cannot accept the message.

    bool isTo(std::string_view call) const;

    // Reads leading digits only. The line must end with a NUL.
    uint16_t id() const;
};

// The number that names the message, without what a reply-ACK adds to it.
std::string_view messageNumber(std::string_view number);

// The message of ours that an answer names. False if none of ours has this number.
bool ownId(std::string_view number, uint16_t &id);

// False when the line holds no message, or a message of a station to itself.
bool parseMessage(std::string_view line, Incoming &out);

std::string_view trim(std::string_view text);

} // namespace fw::messages
