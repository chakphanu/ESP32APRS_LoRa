#pragma once

#include <stddef.h>
#include <stdint.h>

namespace fw::radio {

inline constexpr size_t packetCapacity = 255;
inline constexpr size_t txCapacity = 300;
inline constexpr size_t g3ruhPrefix = 7;

// The synchronous poll owner serializes both radios. These buffers never
// alias an armed FIFO receiver or a packet still owned by the TX producer.
struct PollWorkspace {
    uint8_t frame[txCapacity];
    uint8_t scratch[packetCapacity + 1];
};

enum class PayloadKind : uint8_t { Empty, Ax25, Tnc2 };
struct Payload {
    PayloadKind kind = PayloadKind::Empty;
    const uint8_t *bytes = nullptr;
    size_t size = 0;
};

// Results borrow the workspace until the next operation. FSK inputs have
// already been bit-reversed into frame so the radio may be rearmed first.
Payload decodeLora(PollWorkspace &work, size_t length);
Payload decodeGfsk(PollWorkspace &work, size_t length, bool ax25);
Payload decodeG3ruh(PollWorkspace &work, size_t length);
void prepareAis(uint8_t *bytes, size_t length);

// Each valid AIS result keeps the two original FCS bytes after its payload.
struct AisFrame {
    uint8_t *bytes;
    size_t size;
    size_t consumed;
};
AisFrame nextAis(uint8_t *bytes, size_t length);

// In-place conversions for an RF1 frame already read from the software FIFO.
// The caller has prepended g3ruhPrefix flags if required.
void encodeG3ruh(uint8_t *bytes, size_t length);
void encodeGfsk(uint8_t *bytes, size_t length);

} // namespace fw::radio
