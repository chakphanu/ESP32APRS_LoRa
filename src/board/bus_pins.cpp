#include <Arduino.h>
#include "board/bus_pins.h"
#include "board/analog_pins.h"
#include "board/profile.h"
#include "board/boot_pin.h"
#include "bus/i2c.h"
#include "config.h"
#include "core/features.h"
#include "config/second_radio.h"
#include "bus_pins_internal.h"
#include "display/present.h"
#include <soc/soc_caps.h>

#if ARDUINO_USB_CDC_ON_BOOT || (!ARDUINO_USB_MODE && (ARDUINO_USB_MSC_ON_BOOT || ARDUINO_USB_DFU_ON_BOOT))
#include <soc/io_mux_reg.h>
#endif

namespace {

using namespace fw::board::detail;

constexpr uint64_t pinBit(int pin)
{
    return pin >= 0 && pin < SOC_GPIO_PIN_COUNT && pin < 64 ? uint64_t{1} << pin : 0;
}

constexpr uint64_t fixedAnalogPins =
    pinBit(fw::board::batteryAdcPin) | pinBit(fw::board::batteryGatePin) |
    pinBit(fw::board::fanAdcPin);

// Power and display may already have configured pins before the factory
// reset replaces config. Preserve the boot wiring through that reset.
uint64_t bootAdcExclusions = 0;

template <typename Include>
void visitSpiPins(Include include)
{
    include(config.rf.sclk_gpio);
    include(config.rf.miso_gpio);
    include(config.rf.mosi_gpio);
}

template <typename Include>
void visitRadioControls(const RadioConfig &radio, Include include)
{
    include(radio.tx_gpio);
    include(radio.rx_gpio);
    include(radio.nss_gpio);
    include(radio.reset_gpio);
    include(radio.dio0_gpio);
    include(radio.dio1_gpio);
}

template <typename Include>
void visitConfiguredControls(bool sdUsesSpi, Include include)
{
    include(config.pwr_gpio);
    bool spiEnabled = sdUsesSpi || config.rf.en;
    if (config.rf.en)
        visitRadioControls(config.rf, include);

    if (const RadioConfig *const second = secondRadio(config); second && second->en) {
        visitRadioControls(*second, include);
        // Both radio slots use the primary radio's SPI configuration.
        spiEnabled = true;
    }
    if (spiEnabled)
        visitSpiPins(include);
}

uint64_t configuredControlMask(bool sdUsesSpi)
{
    uint64_t mask = 0;
    visitConfiguredControls(sdUsesSpi, [&](int pin) { mask |= pinBit(pin); });
    return mask;
}

uint64_t fixedReservedPins(int controller)
{
    uint64_t mask = fw::board::profile.taken;
    if (controller != fw::board::profile.pmu.bus)
        mask |= pinBit(fw::board::pmuI2c.sda) | pinBit(fw::board::pmuI2c.scl);
    return mask;
}

uint64_t commonReservedPins(bool sdUsesSpi)
{
    // Serial pins cannot be bound to the PMU's own I2C controller.
    uint64_t mask = fw::bus::approvedI2cPins() | fixedReservedPins(-1) |
                    configuredControlMask(sdUsesSpi) | pinBit(fw::board::profile.pmu.irq);
    if (FW_HAS_IP5306)
        mask |= pinBit(fw::board::profile.i2c.sda) | pinBit(fw::board::profile.i2c.scl);
    return mask;
}

constexpr bool sdUsesSpi = fw::feature::sdCard;

uint64_t bootDisplayPins()
{
    // The driver is initialized only when oled_enable was true at boot.
    if (!fw::display::present || !config.oled_enable)
        return 0;
    constexpr const fw::board::Panel &panel = fw::board::profile.panel;
    return pinBit(panel.cs) | pinBit(panel.reset) | pinBit(panel.dc) | pinBit(panel.sclk) | pinBit(panel.mosi) |
           pinBit(panel.light);
}

uint64_t adcExclusions()
{
    constexpr const fw::board::Profile &board = fw::board::profile;
    uint64_t mask = commonReservedPins(sdUsesSpi) | bootAdcExclusions |
                    pinBit(BOOT_PIN) | pinBit(board.leds.tx) | pinBit(board.leds.rx) |
                    pinBit(board.radioEnable) | pinBit(board.pmuReset) |
                    board.pullUps | board.notSerial | board.notAnalog;
    // Encoder interrupts are attached after starting the worker tasks.
    mask |= pinBit(board.encoder.a) | pinBit(board.encoder.b) | pinBit(board.encoder.button);
    mask |= pinBit(board.pixels.pin);
    if (sdUsesSpi)
        mask |= pinBit(board.sd.cs) | pinBit(board.sd.detect);
#ifdef USB_INT_PHY0_DM_GPIO_NUM
#if ARDUINO_USB_CDC_ON_BOOT || (!ARDUINO_USB_MODE && (ARDUINO_USB_MSC_ON_BOOT || ARDUINO_USB_DFU_ON_BOOT))
    mask |= pinBit(USB_INT_PHY0_DM_GPIO_NUM) | pinBit(USB_INT_PHY0_DP_GPIO_NUM);
#endif
#endif
    return mask;
}

} // namespace

uint64_t fw::board::reservedSerialPins()
{
    return commonReservedPins(false) | fixedAnalogPins | profile.notSerial;
}

uint64_t fw::board::reservedAdcPins()
{
    return adcExclusions() | pinBit(batteryGatePin);
}

bool fw::board::batteryGateAvailable()
{
    return batteryGatePin >= 0 && !(adcExclusions() & pinBit(batteryGatePin));
}

uint64_t fw::board::configuredControlPins()
{
    uint64_t mask = configuredControlMask(sdUsesSpi);
    // Mode B still uses the radio DIO1 wake pin when RF is disabled.
    if (fw::board::profile.pmu.irq < 0 && config.pwr_en && config.pwr_mode == MODE_B)
        mask |= pinBit(config.rf.dio1_gpio);
    return mask;
}

bool fw::board::radioUsesPin(int pin)
{
    bool used = false;
    const auto look = [&](int other) { used = used || (pin >= 0 && pin == other); };
    visitSpiPins(look);
    visitRadioControls(config.rf, look);
    look(config.rf.dio2_gpio);
    if (const RadioConfig *const second = secondRadio(config))
    {
        visitRadioControls(*second, look);
        look(second->dio2_gpio);
    }
    return used;
}

void fw::board::captureBootAdcExclusions()
{
    bootAdcExclusions |= pinBit(config.pwr_gpio) | bootDisplayPins();
    if (sdUsesSpi)
        visitSpiPins([](int pin) { bootAdcExclusions |= pinBit(pin); });
}

bool fw::board::detail::reservedI2cPair(int controller, int sda, int scl)
{
    if ((fixedReservedPins(controller) | fixedAnalogPins) &
        (pinBit(sda) | pinBit(scl)))
        return true;

    // Preserve the boot rejection of a configured control even if its
    // GPIO value is invalid. Only masks discard invalid pin numbers.
    bool conflict = false;
    visitConfiguredControls(false, [&](int pin) {
        conflict = conflict || (pin >= 0 && (pin == sda || pin == scl));
    });
    return conflict;
}
