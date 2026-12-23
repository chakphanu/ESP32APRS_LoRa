#pragma once

#include <stdint.h>

struct AX25FrameView;
namespace fw::radio {
struct RadioSettings;
}

// Services the radio library takes from the application. The firmware
// implements them in src/ (LED in src/board/led.cpp, frame callbacks in src/aprs,
// statistics in src/radio/hooks.cpp); host tests and the radio oracle
// provide their own. The library includes no application header.

// Status LED colour; called from the poll task under radioMutex.
void LED_Status(uint8_t r, uint8_t g, uint8_t b);
// A decoded RF frame; the view is valid only during the call.
void aprs_rf_callback(const AX25FrameView &frame);
// An RF1 transmit finished; success is false when the HAL failed.
void aprs_tx_callback(bool success);
// A TNC2 packet was handed to a radio queue (true) or dropped (false).
void radioNoteTxQueued(bool queued);
// Calls apply() with the settings of each radio of the build, RF1 first, when they
// changed since *seen and stores the new settings generation in *seen. Takes no
// lock while nothing changed. Must not block: returns false without calling apply()
// while another task edits the settings, and leaves *seen for the next call.
bool radioReadSettings(uint32_t *seen, void (*apply)(const fw::radio::RadioSettings *settings));
