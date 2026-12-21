#include <Arduino.h>
#include "board/bus_pins.h"
#include "board/i2c.h"
#include "config.h"
#include "pmu_pins.h"
#include <soc/soc_caps.h>

#ifdef IP5306
#include "ip5306.h"
#endif

namespace {

using fw::bus::I2cStatus;
using fw::bus::I2cDevice;
using fw::bus::I2cLease;

#ifdef PMU_I2C_CONTROLLER
constexpr int earlyPmuController = PMU_I2C_CONTROLLER;
#else
constexpr int earlyPmuController = -1;
#endif

#if defined(APRS_LORA_HT) && defined(IP5306)
constexpr int ip5306Sda = 21;
constexpr int ip5306Scl = 47;
#endif

#ifdef T_BEAM_S3_1W
// Fixed board connections beyond the RF/power pins in reservedPin().
// Keep these exclusions specific to serial bindings.
constexpr uint64_t fixedNonUartPins =
    (uint64_t{1} << 0) |  // BOOT button
    (uint64_t{1} << 4) |  // Battery ADC
    (uint64_t{1} << 7) |  // GNSS PPS output
    (uint64_t{1} << 8) |  // OLED and QWIIC SDA
    (uint64_t{1} << 9) |  // OLED and QWIIC SCL
    (uint64_t{1} << 10) | // SD CS
    (uint64_t{1} << 14) | // NTC ADC
    (uint64_t{1} << 16) | // GNSS wake-up
    (uint64_t{1} << 17) | // Button 2
    (uint64_t{1} << 18);  // On-board LED
#endif

#ifdef OLED
int8_t displaySda = -1;
int8_t displayScl = -1;
#endif

bool reservedPin(int controller, int pin)
{
    if (pin < 0)
        return false;

#ifdef PMU_I2C_SDA
    if (controller != earlyPmuController && (pin == PMU_I2C_SDA || pin == PMU_I2C_SCL))
        return true;
#else
    (void)controller;
#endif

#ifdef T_BEAM_S3_1W
    // Fixed SX1262 module, LNA control, LDO enable and fan connections.
    // The board can power the module even when software RF is disabled.
    switch (pin) {
    case 1:  // DIO1
    case 3:  // Reset
    case 11: // MOSI
    case 12: // MISO
    case 13: // SCK
    case 15: // CS
    case 21: // LNA control
    case 38: // BUSY
    case 40: // LDO enable
    case 41: // Fan PWM
        return true;
    }
#endif

    if (pin == config.pwr_gpio)
        return true;

    if (config.rf_en &&
        (pin == config.rf_tx_gpio || pin == config.rf_rx_gpio ||
         pin == config.rf_nss_gpio || pin == config.rf_reset_gpio ||
         pin == config.rf_dio0_gpio || pin == config.rf_dio1_gpio))
        return true;

    bool radioSpiEnabled = config.rf_en;
#ifdef RF2
    if (config.rf1_en &&
        (pin == config.rf1_tx_gpio || pin == config.rf1_rx_gpio ||
         pin == config.rf1_nss_gpio || pin == config.rf1_reset_gpio ||
         pin == config.rf1_dio0_gpio || pin == config.rf1_dio1_gpio))
        return true;

    // Both radio slots use the primary radio's SPI pin configuration.
    radioSpiEnabled = radioSpiEnabled || config.rf1_en;
#endif

    return radioSpiEnabled &&
           (pin == config.rf_sclk_gpio || pin == config.rf_mosi_gpio ||
            pin == config.rf_miso_gpio);
}

I2cStatus approveBootBus(int controller, bool enabled, int sda, int scl, uint32_t clockHz)
{
    if (!enabled)
        return I2cStatus::Disabled;
    if (reservedPin(controller, sda) || reservedPin(controller, scl))
        return I2cStatus::PinConflict;

    if (controller == earlyPmuController) {
        // PMU setup already approved its fixed bus before loading settings.
        // Check the requested mapping without restarting that controller.
        uint32_t startupClock = 0;
        I2cStatus status;
        {
            I2cLease lease(controller, 0, enabled, sda, scl);
            status = lease.status();
            if (lease)
                startupClock = lease.startupClockHz();
        }
        if (status == I2cStatus::Ready && startupClock != clockHz)
            log_d("I2C%d retains PMU startup clock %lu Hz (requested %lu Hz)",
                  controller, static_cast<unsigned long>(startupClock),
                  static_cast<unsigned long>(clockHz));
        return status;
    }

    return fw::bus::approveI2c(controller, enabled, sda, scl, clockHz);
}

void reportStatus(int controller, I2cStatus status)
{
    if (status != I2cStatus::Ready && status != I2cStatus::Disabled)
        log_e("I2C%d unavailable at boot (status %u)", controller, static_cast<unsigned>(status));
}

#if defined(OLED) || (defined(IP5306) && defined(APRS_LORA_HT))
bool hasBootMapping(I2cStatus status, int sda, int scl)
{
    // A pin claim can prevent startup after the owner has reserved the
    // requested pair. Distinguish that case from a rejected mapping.
    if (status == I2cStatus::PinConflict &&
        !reservedPin(0, sda) && !reservedPin(0, scl)) {
        I2cLease lease(0, 0, true, sda, scl);
        status = lease.status();
    }

    // A reserved mapping can become usable after an explicit owner recovery.
    // The device lease still has to verify readiness on every acquisition.
    return status == I2cStatus::Ready || status == I2cStatus::BeginFailed ||
           status == I2cStatus::RecoveryRequired || status == I2cStatus::BusLost ||
           status == I2cStatus::HardwareUnverified;
}
#endif

} // namespace

uint64_t fw::board::reservedSerialPins()
{
    uint64_t mask = fw::bus::approvedI2cPins();
#ifdef T_BEAM_S3_1W
    mask |= fixedNonUartPins;
#endif
    for (int pin = 0; pin < SOC_GPIO_PIN_COUNT && pin < 64; ++pin) {
        // A serial binding is never the PMU's own I2C controller.
        bool reserved = reservedPin(-1, pin);
#ifdef PMU_IRQ
        reserved = reserved || pin == PMU_IRQ;
#endif
#if defined(APRS_LORA_HT) && defined(IP5306)
        reserved = reserved || pin == ip5306Sda || pin == ip5306Scl;
#endif
        if (reserved)
            mask |= uint64_t{1} << pin;
    }
    return mask;
}

void initPrimaryI2c()
{
#ifdef IP5306
    // The IP5306 is wired to I2C0, so the bus has to be enabled.
    config.i2c_enable = true;
#endif
#ifdef OLED
    if (config.oled_enable)
        config.i2c_enable = true;
#endif

    int sda = config.i2c_sda_pin;
    int scl = config.i2c_sck_pin;
#ifdef BV5DJ_BOARD
    // This legacy profile leaves both pins at -1 and uses the esp32dev
    // variant's SDA=21 and SCL=22 defaults. Resolve them before approval.
    if (sda == -1)
        sda = 21;
    if (scl == -1)
        scl = 22;
#endif

    const auto status = approveBootBus(0, config.i2c_enable, sda, scl, config.i2c_freq);
    reportStatus(0, status);

#ifdef OLED
    if (config.oled_enable && hasBootMapping(status, sda, scl)) {
        displaySda = static_cast<int8_t>(sda);
        displayScl = static_cast<int8_t>(scl);
    }
#endif

#ifdef IP5306
    // The APRS LoRa HT has the IP5306 on SDA=21 and SCL=47. An unrelated
    // user-configured I2C mapping must not receive power-management writes.
    I2cDevice device;
#ifdef APRS_LORA_HT
    if (sda == ip5306Sda && scl == ip5306Scl && hasBootMapping(status, sda, scl))
        device = I2cDevice::approved(0, IP5306_I2C_ADDRESS);
#endif
    ip5306Begin(device);
#endif
}

void initSecondaryI2c()
{
    const auto status = approveBootBus(1, config.i2c1_enable, config.i2c1_sda_pin,
                                      config.i2c1_sck_pin, config.i2c1_freq);
    reportStatus(1, status);
}

fw::bus::I2cDevice fw::board::displayDevice(int address)
{
#ifdef OLED
    return I2cDevice::requested(0, address, true, displaySda, displayScl);
#else
    (void)address;
    return {};
#endif
}
