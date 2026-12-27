#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "KISS.h"
#if KISS_RX_WITH_FCS
#include "CRC-CCIT.h"
#endif

size_t kiss_wrapper(uint8_t (&output)[KISS_MAX_PACKET_LEN], const AX25Body &body)
{
    if (body.length > sizeof(body.data))
        return 0;
    uint8_t *ptr = output;
    *ptr++ = FEND;
    *ptr++ = CMD_DATA;
    for (size_t i = 0; i < body.length; ++i)
    {
        const uint8_t byte = body.data[i];
        if (byte == FEND || byte == FESC)
        {
            *ptr++ = FESC;
            *ptr++ = byte == FEND ? TFEND : TFESC;
        }
        else
            *ptr++ = byte;
    }
    *ptr++ = FEND;
    return ptr - output;
}

void KissParser::feed(uint8_t byte)
{
    if (byte == FEND)
    {
        // FEND also starts the next frame, even after a dangling escape.
        const bool complete = inFrame && command == CMD_DATA && !escaped;
        inFrame = true;
        escaped = false;
        command = CMD_UNKNOWN;
        const size_t bytes = length;
        length = 0;
        if (!complete)
            return;
        // Standard KISS omits the FCS. Never infer its presence from payload.
#if KISS_RX_WITH_FCS
        if (bytes < AX25_MIN_FRAME_LEN)
            return;
        const size_t bodyLength = bytes - 2;
        const uint16_t expected = fcs_calc(data, bodyLength);
        if (data[bodyLength] != (expected & 0xff) || data[bodyLength + 1] != (expected >> 8))
            return;
#else
        const size_t bodyLength = bytes;
#endif
        log_d("[KISS] Received packet! %u bytes", (unsigned)bodyLength);
        ax25_decode_body(data, bodyLength, hook, AX25_MAX_INFO_LEN);
        return;
    }
    if (!inFrame)
        return;
    if (length == sizeof(data))
    {
        // A valid prefix must never stand in for an oversized frame.
        discardPartialFrame();
        return;
    }
    if (command == CMD_UNKNOWN)
        command = byte & 0x0F;
    else if (command == CMD_DATA)
    {
        if (byte == FESC)
        {
            escaped = true;
            return;
        }
        if (escaped)
        {
            if (byte == TFEND)
                byte = FEND;
            else if (byte == TFESC)
                byte = FESC;
            escaped = false;
        }
        data[length++] = byte;
    }
    else if (command == CMD_TXDELAY)
        preambleMs = byte * 10;
    else if (command == CMD_TXTAIL)
        tailMs = byte * 10;
    else if (command == CMD_SLOTTIME)
        slotTimeMs = byte * 10;
    else if (command == CMD_P)
        persistence = byte;
}
