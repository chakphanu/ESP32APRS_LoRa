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
    uint32_t deferUntil_ = 0; // Zero denotes no outstanding backoff.
    uint32_t waitSince_ = 0;  // Zero denotes no wait in progress.
    uint32_t scanLimitMs_ = 0;
};

// Receive watchdog. Arming a receiver restarts its window; when a radio sees no
// frame before the deadline and has nothing to send, the poll re-creates it.
inline constexpr uint32_t rxListenWindowMs = 900000;
inline constexpr uint32_t rxG3ruhWindowMs = 60000;

// How often the poll asks the chip whether it still receives. A chip that lost its
// supply for a moment is silent and gives no error.
inline constexpr uint32_t rxCheckMs = 5000;

// Wait after a failed setup before the poll tries again.
inline constexpr uint32_t initRetryMs = 30000;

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

// How long to wait for the end of an RF1 transmit before the PA is turned off. At
// least 1.5 times the time on air and 1 s. RadioLib asks the chip for its modem to
// work that out, and one wrong answer then divides by zero.
constexpr uint32_t txLimitMs(float onAirMs) { return 1000 + static_cast<uint32_t>(onAirMs * 1.5f); }

// The longest coding (4/8) with low data rate optimization, whatever the chip uses.
constexpr uint32_t loraTxLimitMs(uint32_t bytes, uint8_t spreadingFactor, float bandwidthKhz, uint8_t preamble)
{
    const uint32_t perBlock = 4 * (spreadingFactor - 2);
    const uint32_t symbols = preamble + 15 + (8 * bytes + 44 + perBlock - 1) / perBlock * 8;
    return txLimitMs(symbols * static_cast<float>(1UL << spreadingFactor) / bandwidthKhz);
}

// With 16 bytes for preamble, sync word, length and CRC.
constexpr uint32_t fskTxLimitMs(uint32_t bytes, float kbps, uint8_t preambleBits)
{
    return txLimitMs((8 * (bytes + 16) + preambleBits) / kbps);
}

// Fixed-length FSK transmit on RF1: time for the FIFO worker to prime a long
// SX127x frame, and the hold after transmit() before the receiver returns.
inline constexpr uint32_t txFifoPrimeMs = 10;
inline constexpr uint32_t txHoldMs = 100;

// Asynchronous RF2 transmit. The DIO ISR reports completion; the poll stops
// waiting once more than rf2TxTimeoutMs passed since the start.
inline constexpr uint32_t rf2TxTimeoutMs = 30000;

enum class TxProgress : uint8_t { Sending, Done, TimedOut };

constexpr TxProgress asyncTxProgress(bool done, uint32_t nowMs, uint32_t startMs)
{
    if (done)
        return TxProgress::Done;
    return nowMs - startMs > rf2TxTimeoutMs ? TxProgress::TimedOut : TxProgress::Sending;
}

} // namespace fw::radio
