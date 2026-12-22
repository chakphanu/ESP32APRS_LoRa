#include <Arduino.h>
#include "board/bus_pins.h"
#include "board/analog_pins.h"
#include "board/t_beam_1w_pins.h"
#include "board/boot_pin.h"
#include "bus/i2c.h"
#include "config.h"
#include "pmu_pins.h"
#include "bus_pins_internal.h"
#include "led_pins.h"
#include "display/pins.h"
#include "storage/sd_pins.h"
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

#ifdef T_BEAM_S3_1W
// Permanent non-analog connections beyond the RF and power controls.
constexpr uint64_t oneWNonAnalogPins =
    (uint64_t{1} << 0) |  // BOOT button
    (uint64_t{1} << 7) |  // GNSS PPS output
    (uint64_t{1} << 8) |  // OLED and QWIIC SDA
    (uint64_t{1} << 9) |  // OLED and QWIIC SCL
    (uint64_t{1} << 10) | // SD CS
    (uint64_t{1} << 16) | // GNSS wake-up
    (uint64_t{1} << 17) | // Button 2
    (uint64_t{1} << 18);  // On-board LED
#endif

// Power and display may already have configured pins before the factory
// reset replaces config. Preserve the boot wiring through that reset.
uint64_t bootAdcExclusions = 0;

#ifdef T_BEAM_S3_1W
// Fixed SX1262 module, LNA control, LDO enable and fan connections.
// The board can power the module even when software RF is disabled.
namespace pins = fw::board::tbeam1w;
constexpr uint64_t fixedControlPins =
    pinBit(pins::radioDio1) | pinBit(pins::radioReset) | pinBit(pins::radioMosi) |
    pinBit(pins::radioMiso) | pinBit(pins::radioSck) | pinBit(pins::radioCs) |
    pinBit(pins::radioLna) | pinBit(pins::radioBusy) | pinBit(pins::radioPower) |
    pinBit(pins::fanPwm);
#else
constexpr uint64_t fixedControlPins = 0;
#endif

template <typename Include>
void visitSpiPins(Include include)
{
    include(config.rf.sclk_gpio);
    include(config.rf.miso_gpio);
    include(config.rf.mosi_gpio);
}

template <typename Include>
void visitConfiguredControls(bool sdUsesSpi, Include include)
{
    include(config.pwr_gpio);
    bool spiEnabled = sdUsesSpi || config.rf.en;
    if (config.rf.en) {
        include(config.rf.tx_gpio);
        include(config.rf.rx_gpio);
        include(config.rf.nss_gpio);
        include(config.rf.reset_gpio);
        include(config.rf.dio0_gpio);
        include(config.rf.dio1_gpio);
    }

#ifdef RF2
    if (config.rf1.en) {
        include(config.rf1.tx_gpio);
        include(config.rf1.rx_gpio);
        include(config.rf1.nss_gpio);
        include(config.rf1.reset_gpio);
        include(config.rf1.dio0_gpio);
        include(config.rf1.dio1_gpio);
        // Both radio slots use the primary radio's SPI configuration.
        spiEnabled = true;
    }
#endif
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
    uint64_t mask = fixedControlPins;
#ifdef PMU_I2C_SDA
    if (controller != earlyPmuController)
        mask |= pinBit(PMU_I2C_SDA) | pinBit(PMU_I2C_SCL);
#else
    (void)controller;
#endif
    return mask;
}

uint64_t commonReservedPins(bool sdUsesSpi)
{
    // Serial pins cannot be bound to the PMU's own I2C controller.
    uint64_t mask = fw::bus::approvedI2cPins() | fixedReservedPins(-1) |
                    configuredControlMask(sdUsesSpi);
#ifdef PMU_IRQ
    mask |= pinBit(PMU_IRQ);
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
    mask |= pinBit(ip5306Sda) | pinBit(ip5306Scl);
#endif
    return mask;
}

#ifdef SDCARD
constexpr bool sdUsesSpi = true;
#else
constexpr bool sdUsesSpi = false;
#endif

uint64_t bootDisplayPins()
{
    // The driver is initialized only when oled_enable was true at boot.
    if (!config.oled_enable)
        return 0;

#ifdef OLED
    return pinBit(OLED_RESET);
#elif defined(ST7735_160x80)
    uint64_t mask = pinBit(ST7735_CS_Pin) | pinBit(ST7735_REST_Pin) |
                    pinBit(ST7735_DC_Pin) | pinBit(ST7735_SCLK_Pin) |
                    pinBit(ST7735_MOSI_Pin);
#ifdef ST7735_LED_K_Pin
    mask |= pinBit(ST7735_LED_K_Pin);
#endif
    return mask;
#else
    return 0;
#endif
}

uint64_t adcExclusions()
{
    uint64_t mask = commonReservedPins(sdUsesSpi) | bootAdcExclusions |
                    pinBit(BOOT_PIN) | pinBit(LED_TX) | pinBit(LED_RX);

#ifdef T_BEAM_S3_1W
    mask |= oneWNonAnalogPins | pinBit(5) | pinBit(6); // GNSS UART
#endif
#ifdef T_BEAM_S3_BPF
    mask |= pinBit(fw::board::bpfTaskOutputPin);
#endif
#ifdef NAWS4
    mask |= pinBit(fw::board::naws4PmuRecoveryPin);
#endif
#ifdef APRS_LORA_HT
    // Encoder interrupts are attached after starting the worker tasks.
    mask |= pinBit(ROTARY_ENCODER_A_PIN) | pinBit(ROTARY_ENCODER_B_PIN) |
            pinBit(ROTARY_ENCODER_BUTTON_PIN);
#endif
#ifdef BV5DJ_BOARD
    mask |= pinBit(BUTTON_LEFT) | pinBit(BUTTON_RIGHT) | pinBit(BUTTON_UP) |
            pinBit(BUTTON_DOWN) | pinBit(KEEP_ALIVE) | pinBit(GPS_PPS) |
            pinBit(SD_CS);
#endif
#ifdef STRIP_PIN
    mask |= pinBit(STRIP_PIN);
#elif defined(PIXELS_PIN)
    mask |= pinBit(PIXELS_PIN);
#endif
#ifdef SDCARD
#if defined(SD_CS) && !defined(BV5DJ_BOARD)
    mask |= pinBit(SD_CS);
#endif
#ifdef SD_SW
    mask |= pinBit(SD_SW);
#endif
#endif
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
    uint64_t mask = commonReservedPins(false) | fixedAnalogPins;
#ifdef T_BEAM_S3_1W
    mask |= oneWNonAnalogPins;
#endif
    return mask;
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
#if !defined(PMU_IRQ) || PMU_IRQ < 0
    // Mode B still uses the radio DIO1 wake pin when RF is disabled.
    if (config.pwr_en && config.pwr_mode == MODE_B)
        mask |= pinBit(config.rf.dio1_gpio);
#endif
    return mask;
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
