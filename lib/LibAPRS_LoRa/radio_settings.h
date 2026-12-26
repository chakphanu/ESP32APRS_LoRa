#pragma once

#include <atomic>
#include <stdint.h>

namespace fw::radio {

// The settings of one radio. LibAPRS keeps one copy per radio, taken as a whole by
// APRS_init and by the poll after a completed settings edit that leaves
// the radios alone. A setup that the poll repeats by itself uses this copy: the live
// configuration can be in the middle of a change.
// Writers hold radioMutex and fifoMutex; readers hold either one.
struct RadioSettings {
    bool enabled = false;
    uint8_t type = 0;
    uint8_t mode = 0;
    bool ax25 = false;
    bool truncate = false;
    bool cad = false;
    int8_t dio1 = -1;
    float lnaExtDb = 0;
    bool rxBoost = false;
    float bandwidthKhz = 0;

    // Only for the setup of the driver. Both radios share the bus pins of RF1.
    int8_t sclk = -1, miso = -1, mosi = -1;
    int8_t nss = -1, dio0 = -1, reset = -1, rxEn = -1, txEn = -1;
    float freq = 0;
    int32_t freqOffset = 0;
    float br = 0;
    uint8_t sf = 0, cr = 0, sync = 0;
    int8_t power = 0;
    uint8_t preamble = 0, shaping = 0, encoding = 0;
};

// What a task that queues a frame has to know of the settings above. One word, since
// that task must not wait for the locks: the poll holds them for a whole frame.
struct FrameFormat {
    uint8_t type = 0;
    uint8_t mode = 0;
    bool ax25 = false;
    bool enabled : 1;
    bool fifoRefill : 1; // DIO1 is there to ask for the rest of a long frame.
    bool truncate : 1;   // Cut the information of a frame that the FIFO cannot hold.
    constexpr FrameFormat() : enabled(false), fifoRefill(false), truncate(false) {}
    explicit FrameFormat(const RadioSettings &s)
        : type(s.type), mode(s.mode), ax25(s.ax25), enabled(s.enabled), fifoRefill(s.dio1 > -1),
          truncate(s.truncate) {}
    // A frame made for the one can be sent with the other.
    bool encodesLike(const FrameFormat &other) const
    {
        return type == other.type && mode == other.mode && ax25 == other.ax25 && fifoRefill == other.fifoRefill;
    }
};
// Not is_always_lock_free: the ESP32 builds deny it for want of a compare-exchange.
// In the firmware load and store are one plain l32i and s32i on Xtensa, lw and sw on
// RISC-V, with barriers and without a call of __atomic_load_4 that takes a lock.
static_assert(sizeof(std::atomic<FrameFormat>) == 4 && alignof(std::atomic<FrameFormat>) == 4, "One word");

} // namespace fw::radio
