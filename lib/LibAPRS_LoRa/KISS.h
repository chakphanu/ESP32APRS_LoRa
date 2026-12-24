#pragma once

#include "AX25.h"

// Standard KISS omits FCS. Set to 1 only for peers that append it on RX.
#ifndef KISS_RX_WITH_FCS
#define KISS_RX_WITH_FCS 0
#endif

// Two delimiters, one command byte and up to two bytes per body byte.
constexpr size_t KISS_MAX_PACKET_LEN = 3 + 2 * AX25_MAX_FRAME_LEN;

#define FEND 0xC0
#define FESC 0xDB
#define TFEND 0xDC
#define TFESC 0xDD

#define CMD_UNKNOWN 0xFE
#define CMD_DATA 0x00
#define CMD_TXDELAY 0x01
#define CMD_P 0x02
#define CMD_SLOTTIME 0x03
#define CMD_TXTAIL 0x04
#define CMD_FULLDUPLEX 0x05
#define CMD_SETHARDWARE 0x06
#define CMD_RETURN 0xFF

// Takes the frames that a TNC has received.
void aprs_msg_callback(const AX25FrameView &frame);

size_t kiss_wrapper(uint8_t (&output)[KISS_MAX_PACKET_LEN], const AX25Body &body);

// One instance per input stream. A partial escape belongs to that stream. The hook takes
// its frames: received by a TNC, or of an app that wants them sent.
class KissParser
{
    uint8_t data[AX25_MAX_FRAME_LEN]{};
    uint16_t length = 0;
    uint8_t command = CMD_UNKNOWN;
    bool inFrame = false;
    bool escaped = false;
    ax25_callback_t hook;

public:
    explicit KissParser(ax25_callback_t taker = aprs_msg_callback) : hook(taker) {}

    uint16_t preambleMs = 350;
    uint16_t tailMs = 50;
    uint16_t slotTimeMs = 200;
    uint8_t persistence = 63;

    // Discard data from a previous input without changing modem parameters.
    void discardPartialFrame()
    {
        length = 0;
        command = CMD_UNKNOWN;
        inFrame = false;
        escaped = false;
    }

    void feed(uint8_t byte);
};
