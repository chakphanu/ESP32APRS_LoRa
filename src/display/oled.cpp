#include "driver.h"
#include "display/runtime.h"
#include "app/memory_ledger.h"
#include "board/i2c.h"
#include "bus/i2c_device.h"
#include <Wire.h>

#ifdef SH1106
Adafruit_SH1106 display(fw::board::profile.panel.reset);
#else
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, fw::board::profile.panel.reset);
#endif

namespace {
constexpr uint32_t displayTimeoutMs = 200;
bool initialized = false;
bool bootRequested = false;
uint8_t savedRotation = 0;
bool switchedOff = true; // No order to switch the panel on is known to have reached it since.

#ifdef SH1106
// The library has the picture as a static buffer.
[[maybe_unused]] const bool noted =
    (fw::memory::noteMemory("Display picture", fw::memory::Kind::Fixed, SCREEN_WIDTH * SCREEN_HEIGHT / 8), true);

void sendCommand(uint8_t command) { display.SH1106_command(command); }

bool beginPanel(uint8_t address)
{
    // The legacy SH1106 driver owns a static buffer and begins Wire internally.
    // Its void initialization routine cannot report device acknowledgement.
    display.begin(SH1106_SWITCHCAPVCC, address, fw::board::profile.panel.reset > -1);
    return true;
}
#else
void sendCommand(uint8_t command) { display.ssd1306_command(command); }

bool beginPanel(uint8_t address)
{
    return display.begin(SSD1306_SWITCHCAPVCC, address, fw::board::profile.panel.reset > -1, false);
}
#endif

// The vendor function does not tell whether the panel has answered.
bool switchOn(TwoWire &wire)
{
    wire.beginTransmission(static_cast<uint8_t>(SCREEN_ADDRESS));
    wire.write(static_cast<uint8_t>(0)); // A command follows.
    wire.write(static_cast<uint8_t>(0xAF));
    return wire.endTransmission(true) == 0;
}

bool beginWithLease(bool probe)
{
    const auto device = fw::board::displayDevice(SCREEN_ADDRESS);
    if (!device.isBound())
        return false;

    fw::bus::I2cVendorLease lease(device, displayTimeoutMs);
    // Both vendor constructors are bound to Wire. Verify the acquired controller.
    auto *wire = lease.wire();
    if (wire != &Wire)
        return false;

    const uint8_t address = lease.address();
    if (probe)
    {
        // Only the previously approved panel address; write no data bytes.
        wire->beginTransmission(address);
        if (wire->endTransmission(true) != 0)
            return false;
    }

    // begin() switches the panel on, but does not tell whether the order has arrived.
    switchedOff = true;
    const bool began = beginPanel(address);
#ifndef SH1106
    // The library takes it at the first start and keeps it.
    fw::memory::noteBlock("Display picture", display.getBuffer(), SCREEN_WIDTH * ((SCREEN_HEIGHT + 7) / 8));
#endif
    return began;
}
} // namespace

bool initializeOled(uint8_t rotation)
{
    bootRequested = true;
    savedRotation = rotation;
    initialized = beginWithLease(false);
    return initialized;
}

void invalidateOledPower()
{
    if (initialized)
        savedRotation = display.getRotation();
    initialized = false;
}

bool restoreOled()
{
    if (initialized)
        return true;
    if (!bootRequested || !beginWithLease(true))
        return false;

    // SSD1306 begin may draw a splash into RAM; SH1106 keeps its old buffer.
    // Restore a clean UI buffer after releasing the bus, then redraw normally.
    display.setRotation(savedRotation);
    display.clearDisplay();
    display.setFont();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    initialized = true;
    displayContentLost();
    return true;
}

bool oledInitialized()
{
    return initialized;
}

bool flushDisplay()
{
    if (!initialized)
        return false;
    drawWarningMark();
    fw::bus::I2cVendorLease lease(fw::board::displayDevice(SCREEN_ADDRESS), displayTimeoutMs);
    if (lease.wire() != &Wire)
        return false;
    display.display();
    if (switchedOff && !switchOn(Wire))
        return false;
    switchedOff = false;
    return true;
}

bool switchOledOff()
{
    if (!sendOledCommand(0xAE))
        return false;
    switchedOff = true;
    return true;
}

bool sendOledCommand(uint8_t command)
{
    if (!initialized)
        return false;
    fw::bus::I2cVendorLease lease(fw::board::displayDevice(SCREEN_ADDRESS), displayTimeoutMs);
    if (lease.wire() != &Wire)
        return false;
    sendCommand(command);
    return true;
}
