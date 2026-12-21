#include "board/bus_pins.h"
#include "config.h"
#include <cassert>

// No I2C owner, HAL, scheduler or clock symbols are linked into this test.
// Dead boot functions are discarded by the linker.
BoardConfig config;

int main()
{
    config.rf_en = true;
    config.rf_tx_gpio = -1;
    config.rf_rx_gpio = 65;
    config.rf_nss_gpio = 48;
    config.rf_reset_gpio = 49;
    config.rf_dio0_gpio = -1;
    config.rf_dio1_gpio = 65;
    config.rf_dio2_gpio = 1;
    config.rf_sclk_gpio = 2;
    config.rf_miso_gpio = -1;
    config.rf_mosi_gpio = 65;
    config.pwr_gpio = 0;
    assert(fw::board::configuredControlPins() == 0x1000000000005ULL);
    config.rf_en = false;
    config.pwr_gpio = 65;
#ifdef SDCARD
    assert(fw::board::configuredControlPins() == 4);
#else
    assert(fw::board::configuredControlPins() == 0);
#endif
}
