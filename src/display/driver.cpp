#ifdef OLED
#include "driver.h"
#include "display/runtime.h"
#include "board/i2c.h"
#include "bus/i2c_device.h"
#include <Wire.h>

namespace {
constexpr uint32_t displayTimeoutMs = 200;
bool initialized = false;
bool bootRequested = false;
uint8_t savedRotation = 0;
bool switchedOff = false;

void sendCommand(uint8_t command)
{
#ifdef SH1106
    display.SH1106_command(command);
#else
    display.ssd1306_command(command);
#endif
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

#ifdef SH1106
    // The legacy SH1106 driver owns a static buffer and begins Wire internally.
    // Its void initialization routine cannot report device acknowledgement.
    display.begin(SH1106_SWITCHCAPVCC, address, OLED_RESET > -1);
    return true;
#else
    return display.begin(SSD1306_SWITCHCAPVCC, address, OLED_RESET > -1, false);
#endif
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
    if (switchedOff)
        sendCommand(0xAF);
    switchedOff = false;
    return true;
}

bool switchOledOff()
{
    return switchedOff = switchedOff || sendOledCommand(0xAE);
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
#endif
