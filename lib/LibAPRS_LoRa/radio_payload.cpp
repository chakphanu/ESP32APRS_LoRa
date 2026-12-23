#include "radio_payload.h"
#include "hdlc_decode.h"
#include "modem_bits.h"

namespace fw::radio {
namespace {

Payload decodeAx25(PollWorkspace &work, uint8_t *raw, size_t length)
{
    size_t decoded = 0;
    hdlcDecodeAX25(work.scratch, decoded, raw, length);
    if (decoded <= 10)
        return {};
    return {PayloadKind::Ax25, work.scratch, decoded};
}

// The old per-character text append skipped every NUL, including embedded ones.
Payload compactText(uint8_t *frame, size_t start, size_t length)
{
    size_t written = 0;
    for (size_t i = start; i < length; ++i)
        if (frame[i] != 0)
            frame[written++] = frame[i];
    if (!written)
        return {};
    return {PayloadKind::Tnc2, frame, written};
}

} // namespace

Payload decodeLora(PollWorkspace &work, size_t length)
{
    if (length <= 10 || length > packetCapacity)
        return {};
    if (work.frame[0] == 0x7e)
        return decodeAx25(work, work.frame, length);
    if (work.frame[0] == '<' && work.frame[1] == 0xff && work.frame[2] == 0x01)
        return compactText(work.frame, 3, length);
    return {};
}

Payload decodeGfsk(PollWorkspace &work, size_t length, bool ax25)
{
    if (!length || length > packetCapacity)
        return {};
    if (ax25)
        return decodeAx25(work, work.frame, length);
    return compactText(work.frame, 0, length);
}

Payload decodeG3ruh(PollWorkspace &work, size_t length)
{
    if (length > packetCapacity)
        return {};

    // Each attempt needs the original bit-reversed input and fresh modem state.
    for (size_t offset = 0; offset < length && offset < 10; ++offset)
    {
        const size_t remaining = length - offset;
        lfsr_descramble(work.frame + offset, work.scratch, static_cast<int>(remaining));
        NRZIDecode(work.scratch, work.scratch, remaining);
        const Payload result = decodeAx25(work, work.scratch, remaining);
        if (result.kind == PayloadKind::Ax25)
            return result;
    }
    return {};
}

void prepareAis(uint8_t *bytes, size_t length)
{
    if (!bytes || length > packetCapacity)
        return;
    flipBit(bytes, bytes, length);
    NRZIDecode(bytes, bytes, length);
}

AisFrame nextAis(uint8_t *bytes, size_t length)
{
    if (!bytes || !length || length > packetCapacity)
        return {};

    size_t decoded = 0;
    // Reuse the last input byte at the next offset. HDLC writes behind
    // its read position, leaving that byte and the following data intact.
    const size_t consumed = hdlcDecodeAX25(bytes, decoded, bytes, length);
    if (decoded <= 2)
        return {nullptr, 0, consumed};
    return {bytes, decoded - 2, consumed};
}

void encodeG3ruh(uint8_t *bytes, size_t length)
{
    if (!bytes || length > txCapacity)
        return;
    NRZIEncode(bytes, bytes, length);
    lfsr_scramble(bytes, bytes, static_cast<int>(length));
    flipBit(bytes, bytes, length);
}

void encodeGfsk(uint8_t *bytes, size_t length)
{
    if (bytes && length <= txCapacity)
        flipBit(bytes, bytes, length);
}

} // namespace fw::radio
