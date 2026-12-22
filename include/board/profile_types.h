#pragma once

#include <stdint.h>

#include "radio/chips.h"

// What a board has. Its header in board/profiles fills in one Profile; the pins are GPIO
// numbers and -1 is none. All of this goes into the settings of a new device. After that
// the settings count: code that runs asks them for a pin and never the profile.
namespace fw::board {

struct RadioPins {
    int8_t cs = -1, sclk = -1, miso = -1, mosi = -1, reset = -1;
    int8_t dio0 = -1; // BUSY of an SX126x
    int8_t dio1 = -1, dio2 = -1;
    int8_t rxEnable = -1; // Of an LNA, high in RX
    bool txLevel = true;  // Of the pin that switches TX, if the user names one.
};

enum class Pa : uint8_t {
    None,    // None behind the chip, as far as the schematic or the maker tells.
    Fitted,  // On the board, for good.
    Own,     // The user has chosen the radio module, which may have one.
    Unknown, // Nobody has told.
};

struct DrivePoint {
    float chip, output;
};

// More than any chip gives: only the limit of the chip counts.
inline constexpr int8_t chipLimit = 127;

// The power to set in the chip, in dBm, and what comes out behind it. See radio_drive.h.
struct RadioDrive {
    Pa pa = Pa::Unknown;
    int8_t factory = 10;        // Of a new device.
    int8_t highest = chipLimit; // Only if the PA stands less than the chip gives.
    // Straight lines between the points, nothing outside. None: not known.
    const DrivePoint *curve = nullptr;
    uint8_t points = 0;
};

struct Radio {
    uint8_t chip = 0; // See radio/chips.h. 0: not known, the user has to choose.
    RadioPins pins = {};
    bool on = true;
    bool vhf = false;   // Slow and narrow, for the 2 m band
    int32_t offset = 0; // Hz
    RadioDrive drive = {};
    // As the user can set them: dB of a PA, the most behind it in dBm, dB of an LNA.
    int8_t gain = 0, maxOutput = 22, rxGain = 0;
};

struct Uart {
    int8_t rx = -1, tx = -1;
    bool on = false;
    uint32_t baud = 0; // 0: as on every board
};

struct I2c {
    int8_t sda = -1, scl = -1;
    bool on = true;
};

struct Supply {
    int8_t pin = -1;
    bool level = true; // That switches it on
};

struct Profile {
    const char *name;
    const char *file = ""; // Of its firmware on the server of the author, if there is one.
    const char *accessPoint = nullptr; // The name of its Wi-Fi. nullptr: as on every board
    Radio radio[2] = {};
    Uart uart0 = {}, uart1 = {};
    bool gnss = false; // On uart1
    I2c i2c = {}, i2c1 = {};
    Supply power = {};
    bool display = true; // On, in a build that has one
    uint8_t atPort = 0;  // Where AT commands come in: 1 to 3 UART0 to UART2, 4 USB
};

} // namespace fw::board
