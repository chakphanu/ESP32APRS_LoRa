#pragma once

#include <stdint.h>

// What other tasks may know about a radio. Nothing in the library decides by it.
namespace fw::radio {

// Paused: the receiver is disarmed and the poll owns the chip. A pass must
// not end in Paused; every path leaves it by arming, transmitting or closing.
// Failed: a driver exists, but its chip is lost or not completely set up. The
// radio neither receives nor transmits until a new setup succeeds.
// A frame held back by a CAD backoff is not a state: cadGate() knows it.
enum class LinkState : uint8_t { Off, Listening, Paused, Transmitting, Failed };

// A setup shows Off with the code of the last failure until its result is known.
// An RF2 frame on air shows Transmitting to its end, also when RF2 is disabled.
struct RadioStatus {
    LinkState state;
    bool receiveOnly; // The setup refused the TX power: frames to send are dropped.
    int16_t code;     // RadioLib code that explains Failed or receiveOnly, else 0.
    bool lost = false; // It has failed and not received since: Failed, or Off after that.
};

} // namespace fw::radio

// Any task, never waits. Channel 1 or 2; Off for a radio this build does not have.
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel);
