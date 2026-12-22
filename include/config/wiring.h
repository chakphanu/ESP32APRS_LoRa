#pragma once

#include "board/profile.h"
#include "config.h"
#include <cstddef>

// Which pins in the settings the board has wired, by its profile. With the setting
// custom_wiring the user has wired something else and all pins are free. Without it the
// stored pins are those of the board, and neither a command nor a page changes them.
namespace fw::settings {

// All of them have one byte in the configuration.
struct WiredPin
{
    size_t offset;
    int8_t value;
};

struct WiredPins
{
    WiredPin items[40] = {};
    unsigned count = 0;

    constexpr const WiredPin *begin() const { return items; }
    constexpr const WiredPin *end() const { return items + count; }
    // A pin that the board leaves open stays free.
    constexpr void add(size_t offset, int8_t pin)
    {
        if (pin >= 0)
            items[count++] = {offset, pin};
    }
    // Nor can a radio of the maker get a pin that it does not have. Another pin of the board
    // in its place, such as that of the LNA, would switch at the wrong time.
    constexpr void addRadio(size_t offset, int8_t pin) { items[count++] = {offset, pin}; }
};

inline constexpr WiredPins wiredPins = [] {
    using board::Wired;
    constexpr const board::Profile &board = board::profile;
    WiredPins out;
    const auto addRadio = [&](size_t radio, const board::RadioPins &pins) {
        out.addRadio(radio + offsetof(RadioConfig, nss_gpio), pins.cs);
        out.addRadio(radio + offsetof(RadioConfig, sclk_gpio), pins.sclk);
        out.addRadio(radio + offsetof(RadioConfig, miso_gpio), pins.miso);
        out.addRadio(radio + offsetof(RadioConfig, mosi_gpio), pins.mosi);
        out.addRadio(radio + offsetof(RadioConfig, reset_gpio), pins.reset);
        out.addRadio(radio + offsetof(RadioConfig, dio0_gpio), pins.dio0);
        out.addRadio(radio + offsetof(RadioConfig, dio1_gpio), pins.dio1);
        out.addRadio(radio + offsetof(RadioConfig, dio2_gpio), pins.dio2);
        out.addRadio(radio + offsetof(RadioConfig, rx_gpio), pins.rxEnable);
        out.addRadio(radio + offsetof(RadioConfig, tx_gpio), -1); // The chip switches TX, or the LNA pin does.
    };
    if (board.wired & Wired::Radio)
        addRadio(offsetof(Configuration, rf), board.radio[0].pins);
    if (board.wired & Wired::Uart0)
    {
        out.add(offsetof(Configuration, uart0_rx_gpio), board.uart0.rx);
        out.add(offsetof(Configuration, uart0_tx_gpio), board.uart0.tx);
    }
    if (board.wired & Wired::Uart1)
    {
        out.add(offsetof(Configuration, uart1_rx_gpio), board.uart1.rx);
        out.add(offsetof(Configuration, uart1_tx_gpio), board.uart1.tx);
    }
    if (board.wired & Wired::I2c)
    {
        out.add(offsetof(Configuration, i2c_sda_pin), board.i2c.sda);
        out.add(offsetof(Configuration, i2c_sck_pin), board.i2c.scl);
    }
    if (board.wired & Wired::I2c1)
    {
        out.add(offsetof(Configuration, i2c1_sda_pin), board.i2c1.sda);
        out.add(offsetof(Configuration, i2c1_sck_pin), board.i2c1.scl);
    }
    if (board.wired & Wired::Power)
    {
        out.add(offsetof(Configuration, pwr_gpio), board.power.pin);
        out.add(offsetof(Configuration, pwr_active), board.power.level); // Its level belongs to it.
    }
    return out;
}();

// offset is in the configuration.
constexpr bool isWired(size_t offset)
{
    for (const WiredPin &pin : wiredPins)
        if (pin.offset == offset)
            return true;
    return false;
}

inline int8_t storedPin(const Configuration &config, const WiredPin &pin)
{
    return reinterpret_cast<const int8_t *>(&config)[pin.offset];
}

// Whether a stored pin is not the one of the board.
inline bool wiredOtherwise(const Configuration &config)
{
    for (const WiredPin &pin : wiredPins)
        if (storedPin(config, pin) != pin.value)
            return true;
    return false;
}

inline void restoreWiring(Configuration &config)
{
    for (const WiredPin &pin : wiredPins)
        reinterpret_cast<int8_t *>(&config)[pin.offset] = pin.value;
}

} // namespace fw::settings
