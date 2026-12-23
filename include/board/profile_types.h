#pragma once

#include <stdint.h>

#include "../radio/chips.h"

// What a board has. Its header in board/profiles fills in one Profile; the pins are GPIO
// numbers and -1 is none. What the user can set goes into the settings of a new device. After
// that the settings count: code that runs asks them for a pin and not the profile.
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
    bool lnaWasTx = false; // Older builds had the pin of the LNA as the one for TX.
    // Only for an SX126x.
    float tcxo = 1.6F;        // V, as most modules want it
    float currentLimit = 120; // mA
    bool slowRamp = false;    // The PA needs more than the 200 us that RadioLib gives it.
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

// The SIM module of a build with PPPOS.
enum class Modem : uint8_t { Sim800, Sim7000 };

struct Pmu {
    int8_t bus = -1; // 0: on i2c, 1: on i2c1
    int8_t irq = -1;
    // From here on only for an AXP2101, as its boards have always been set up.
    uint16_t offBelow = 2600;    // mV of the system voltage
    uint16_t prechargeMa = 200;  // Or 150
    int8_t irqLevel = -1;        // -1: as the chip has it
    bool irqPullUp = false;
    bool ledBlinks = false;      // Else the PMU shows the charging with it.
    bool setsDc1 = false;        // To 3.3 V. The others leave it as the chip starts.
};

// The outputs of an AXP2101 that a board may use. DC1 is not among them: it feeds the ESP32.
enum class PmuOutput : uint8_t { DC3, DC5, ALDO1, ALDO2, ALDO3, ALDO4, BLDO1, BLDO2 };

// Only what a sleep has to tell apart.
enum class RailUse : uint8_t {
    Other,
    Radio,
    Gnss,
    Panel,
    Header // Off in a deep sleep only: nobody knows what hangs on it.
};

struct PmuRail {
    PmuOutput output = {};
    RailUse use = RailUse::Other;
};

struct Supply {
    int8_t pin = -1;
    bool level = true; // That switches it on
};

// The parts from here on are on the board for good. No setting has their pins.

struct BatteryAdc {
    int8_t pin = -1;
    int8_t gate = -1; // Connects the divider
    // mV at the pin for each V of the battery. Not checked with a voltmeter on any board yet.
    double scale = 0;
    bool early = false; // The pin is made an analog input before the ADC starts.
    // From the V in a sensor row of an older file to the V now, where the scale was another.
    double oldFactor = 1, oldOffset = 0;
};

struct Fan {
    int8_t pwm = -1, ntc = -1;
};

struct Leds {
    int8_t tx = -1, rx = -1;
};

struct Pixels { // WS2812
    int8_t pin = -1;
    uint8_t count = 1;
    bool announces = false; // White at the start, blue at each position of the GNSS
};

// SPI pins of a colour display. An OLED is on i2c and has at most the reset.
struct Panel {
    int8_t cs = -1, reset = -1, dc = -1, sclk = -1, mosi = -1;
    int8_t light = -1; // Behind it, with PWM
};

struct SdCard {
    int8_t cs = -1;
    int8_t detect = -1; // Low with a card in it
};

struct Encoder {
    int8_t a = -1, b = -1, button = -1;
};

// Which pins of the settings the maker has wired, so that nobody can have others without a
// soldering iron. Only what a schematic or a data sheet shows.
struct Wired {
    enum : uint8_t { Radio = 1, Uart0 = 2, Uart1 = 4, I2c = 8, I2c1 = 16, Power = 32 };
};

using PinMask = uint64_t;

template <typename... Pins>
constexpr PinMask pinMask(Pins... pins) { return ((pins < 0 ? 0 : PinMask{1} << pins) | ... | 0); }

// What a new device of the board is set to beyond its parts, see config/board_defaults.cpp.
enum class Preset : uint8_t { None, LoraTracker, Naws4, NoRadioBus };

struct Profile {
    const char *name;
    const char *file = ""; // Of its firmware on the server of the author, if there is one.
    const char *accessPoint = nullptr; // The name of its Wi-Fi. nullptr: as on every board
    Radio radio[2] = {};
    Uart uart0 = {}, uart1 = {};
    bool gnss = false; // On uart1
    bool gnssSoldered = false; // Nothing else may have the pins of uart1.
    I2c i2c = {}, i2c1 = {};
    I2c unsetI2c = {}; // For i2c if the settings name no pins
    Modem modem = Modem::Sim800;
    Pmu pmu = {};
    Supply power = {};
    bool display = true; // On, in a build that has one
    uint8_t wired = 0;   // Bits of Wired. 0: a board that the user wires, or not known
    uint8_t atPort = 0;  // Where AT commands come in: 1 to 3 UART0 to UART2, 4 USB

    BatteryAdc battery = {};
    Fan fan = {};
    Leds leds = {};
    Pixels pixels = {};
    Panel panel = {};
    SdCard sd = {};
    Encoder encoder = {};
    int8_t radioEnable = -1; // Supply of the radio, high from its start on
    // What pwr_gpio switches off if it is this pin.
    int8_t radioSupply = -1, panelSupply = -1;
    // In the order in which they are switched, all with 3.3 V. The PMU keeps the others off.
    PmuRail rails[8] = {};
    uint8_t railCount = 0;
    int8_t pmuReset = -1;
    uint8_t bmeAddress = 0x76; // The web page proposes it for a BME280.
    uint16_t cpuMhz = 0; // Set at the start. 0: as the build has it
    // What happens to other pins at the start.
    PinMask pullUps = 0; // Buttons and other inputs
    PinMask inputs = 0;
    PinMask low = 0;
    // Pins with a part on them that no user may take. The parts above are held back anyway.
    PinMask taken = 0;     // For nothing: no I2C, UART or analog input
    PinMask notSerial = 0; // Only for I2C
    PinMask notAnalog = 0; // Not for an analog input
    // The pins that the maker or a devkit leaves to the user. 0: nobody has told.
    PinMask header = 0;
    Preset preset = Preset::None;

    constexpr bool hasRailFor(RailUse use) const
    {
        for (uint8_t i = 0; i < railCount; ++i)
            if (rails[i].use == use)
                return true;
        return false;
    }
};

} // namespace fw::board
