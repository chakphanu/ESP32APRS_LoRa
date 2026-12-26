#pragma once

#include <stdint.h>

// Timing rules of the radio poll. They take the time and the observed radio
// facts as arguments and leave every HAL call to the LibAPRS adapter.
namespace fw::radio {

// Listen-before-talk with LoRa CAD. Each radio owns one gate, written only
// by the poll task under radioMutex.
inline constexpr uint32_t cadBackoffMinMs = 200;
inline constexpr uint32_t cadBackoffMaxMs = 800;
inline constexpr uint32_t cadWaitTimeoutMs = 3000;

// A scan takes 2 symbols on an SX126x or SX127x and 8 on an SX128x, and about one
// more to evaluate them. The limit only ends the wait for a chip that died.
constexpr uint32_t cadScanLimitMs(uint8_t spreadingFactor, float bandwidthKhz)
{
    return 10 + static_cast<uint32_t>(16 * (1UL << spreadingFactor) / bandwidthKhz);
}

enum class CadScan : uint8_t { Free, Busy, Failed };
enum class CadStep : uint8_t { Wait, Scan, GiveUp };

class CadGate {
public:
    // True while a backoff after a busy scan is still running.
    bool deferred(uint32_t nowMs) const;
    // Decides whether to scan now. After cadWaitTimeoutMs of waiting it gives
    // up holding the frame back and clears the gate.
    CadStep beforeScan(uint32_t nowMs);
    // Returns true when the frame may be sent. A busy channel starts a
    // backoff of backoffMs from nowMs; a failed scan never blocks.
    bool afterScan(CadScan scan, uint32_t nowMs, uint32_t backoffMs);
    void reset(); // Keeps the scan limit.
    // The setup sets the limit for the modulation that the chip really has.
    void setScanLimit(uint32_t limitMs) { scanLimitMs_ = limitMs; }
    uint32_t scanLimitMs() const { return scanLimitMs_; }

private:
    uint32_t waitSince_ = 0; // Start of the first scan. Zero is a valid timestamp.
    uint32_t nextScanMs_ = 0; // From waitSince_, including previous scans and backoffs.
    uint32_t scanLimitMs_ = 0;
};

// A frame being received, as far as the chip tells. A CAD or a transmit ends the
// reception. Preamble: no LoRa header yet, which may be noise. Header: it follows.
enum class Reception : uint8_t { None, Preamble, Header };

// The header follows the preamble by 12.25 symbols. The rest of the margin is for
// a sender with a longer preamble than ours.
constexpr uint32_t rxHeaderLimitMs(uint8_t spreadingFactor, float bandwidthKhz, uint16_t preamble)
{
    return 10 + static_cast<uint32_t>((preamble + 32U) * static_cast<float>(1UL << spreadingFactor) / bandwidthKhz);
}

// Keeps a frame to send back while another one is received, never for longer than
// the limits. Each radio owns one, written only by the poll task under radioMutex.
class RxHold {
public:
    // True: start no CAD and no transmit. forget: the wait is over although the
    // chip still reports a reception, so its flags are stale and have to be cleared.
    bool holds(Reception seen, uint32_t nowMs, bool &forget);
    void reset() { holding_ = header_ = false; }
    // The setup sets the limits for the modulation that the chip really has.
    void setLimits(uint32_t headerMs, uint32_t frameMs)
    {
        headerLimitMs_ = headerMs;
        frameLimitMs_ = frameMs;
    }

private:
    uint32_t sinceMs_ = 0; // Of the preamble, or of the header once one is seen.
    uint32_t headerLimitMs_ = 0;
    uint32_t frameLimitMs_ = 0;
    bool holding_ = false;
    bool header_ = false;
};

// Receive watchdog. Arming a receiver restarts its window; when a radio sees no
// frame before the deadline and has nothing to send, the poll re-creates it.
inline constexpr uint32_t rxListenWindowMs = 900000;
inline constexpr uint32_t rxG3ruhWindowMs = 60000;

// How often the poll asks the chip whether it still receives. A chip that lost its
// supply for a moment is silent and gives no error.
inline constexpr uint32_t rxCheckMs = 5000;

// Wait after a failed setup before the poll tries again. A supply that was gone for a
// moment is found by the short waits; a dead radio costs one try in initRetryMs.
inline constexpr uint32_t initRetryMs = 30000;
constexpr uint32_t retryWaitMs(unsigned failedBefore)
{
    constexpr uint32_t first[] = {1000, 2000, 5000, 10000};
    return failedBefore < sizeof(first) / sizeof(first[0]) ? first[failedBefore] : initRetryMs;
}

// A frame that a setup lets go within this time is worth waiting for before a sleep.
// The power machine asks again at this pace.
inline constexpr uint32_t txSoonMs = 1000;

// Signed difference keeps deadlines valid across a millis() wrap.
constexpr bool deadlinePassed(uint32_t nowMs, uint32_t deadlineMs)
{
    return static_cast<int32_t>(nowMs - deadlineMs) >= 0;
}

constexpr uint32_t listenWindowMs(bool g3ruh)
{
    return g3ruh ? rxG3ruhWindowMs : rxListenWindowMs;
}

// Preamble of an FSK frame in bits. The receivers of RadioLib look for 16 bits, so
// the stored default of 8 is never heard. An SX128x has at most 32.
constexpr uint8_t fskPreambleBits(uint8_t stored, bool sx128x)
{
    return stored < 32 || sx128x ? 32 : stored;
}

// No packet is sent later than this after it was queued, whether it waits in the
// queue of taskAPRS or already with a radio.
inline constexpr uint32_t txAgeLimitMs = 60000;
constexpr bool txExpired(uint32_t nowMs, uint32_t queuedMs) { return nowMs - queuedMs > txAgeLimitMs; }
// A frame to send waits for one being received only until this age. The rest of the
// limit is for the CAD: at SF12 and a narrow bandwidth a long frame, or the stale
// flag of one, would otherwise let it expire.
constexpr bool txMayWaitForRx(uint32_t nowMs, uint32_t queuedMs) { return nowMs - queuedMs < txAgeLimitMs - 10000; }

// Preamble and payload of a LoRa frame. bits is what the blocks have to carry, and
// lowRate the low data rate optimization. codingRate is 5 to 8 for 4/5 to 4/8.
constexpr float loraFrameMs(int32_t bits, uint8_t spreadingFactor, float symbolMs, bool lowRate, uint8_t codingRate, uint8_t preamble)
{
    const int32_t perBlock = 4 * (spreadingFactor - (lowRate ? 2 : 0));
    const int32_t blocks = bits > 0 ? (bits + perBlock - 1) / perBlock : 0;
    return (preamble + (spreadingFactor < 7 ? 14.25f : 12.25f) + blocks * codingRate) * symbolMs;
}

// Time on air of a frame from the settings, never less than the chip needs. RadioLib
// asks the chip for its modem to work that out, and one wrong answer then divides by
// zero. codingRate is 5 to 8 for 4/5 to 4/8.
constexpr float loraOnAirMs(uint32_t bytes, uint8_t spreadingFactor, float bandwidthKhz, uint8_t codingRate, uint8_t preamble)
{
    // With a header and a CRC, and with the low data rate optimization wherever one of
    // the chips uses it. SF5 and SF6 have 8 bits less, which are not taken off here.
    const float symbolMs = static_cast<float>(1UL << spreadingFactor) / bandwidthKhz;
    const int32_t bits = static_cast<int32_t>(8 * bytes) + 44 - 4 * spreadingFactor;
    return loraFrameMs(bits, spreadingFactor, symbolMs, spreadingFactor > 10 || symbolMs >= 16, codingRate, preamble);
}

// The coding rate field of a received LoRa header is 1 to 4 for 4/5 to 4/8. Returns
// 5 to 8, or 0 when the field holds none of these.
constexpr uint8_t headerCodingRate(uint8_t field)
{
    return field >= 1 && field <= 4 ? field + 4 : 0;
}

// Time on air of a received LoRa frame, with the preamble that we are set to: its own
// is not known. 0 = unknown, also without the coding rate of its header.
constexpr uint32_t rxAirtimeMs(int bytes, uint8_t spreadingFactor, float bandwidthKhz, uint8_t codingRate, uint8_t preamble)
{
    if (bytes <= 0 || !spreadingFactor || !(bandwidthKhz > 0) || !codingRate)
        return 0;
    // Not loraOnAirMs(): that one must not be too short, this one has to be right. A frame
    // that arrives uses the optimization of our own setting, from a symbol of 16 ms on.
    const float symbolMs = static_cast<float>(1UL << spreadingFactor) / bandwidthKhz;
    const int32_t bits = 8 * bytes + (spreadingFactor < 7 ? 36 : 44) - 4 * spreadingFactor;
    return static_cast<uint32_t>(loraFrameMs(bits, spreadingFactor, symbolMs, symbolMs >= 16, codingRate, preamble) + 0.5f);
}

// With 16 bytes for sync word, length and CRC. Manchester sends each bit twice.
constexpr float fskOnAirMs(uint32_t bytes, float kbps, uint8_t preambleBits, bool manchester)
{
    return (8 * (bytes + 16) + preambleBits) * (manchester ? 2 : 1) / kbps;
}

// How long to wait for the end of a transmit, from the moment that the chip has
// started it. A frame must never be cut, so the margin is wide: 3 % for the rounding
// of the rates and 100 ms, of which a T-Beam 1W used 10 ms from SetTx to the end.
constexpr uint32_t txLimitMs(float onAirMs) { return 100 + static_cast<uint32_t>(onAirMs * 1.03f); }

// Time on air of the longest frame that can arrive: 255 bytes at 4/8. The header
// of a frame names its coding rate, which may differ from ours.
constexpr uint32_t rxFrameLimitMs(uint8_t spreadingFactor, float bandwidthKhz, uint8_t preamble)
{
    return txLimitMs(loraOnAirMs(255, spreadingFactor, bandwidthKhz, 8, preamble));
}

// Fixed-length FSK transmit on RF1: time for the FIFO worker to prime a long
// SX127x frame, and the hold after transmit() before the receiver returns.
inline constexpr uint32_t txFifoPrimeMs = 10;
inline constexpr uint32_t txHoldMs = 100;

} // namespace fw::radio
