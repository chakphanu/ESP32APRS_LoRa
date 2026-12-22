#include "board/bus_pins.h"
#include "config.h"
#include <cassert>

// No I2C owner, HAL, scheduler or clock symbols are linked into this test.
// Dead boot functions are discarded by the linker.
BoardConfig config;

int main()
{
    config.rf.en = true;
    config.rf.tx_gpio = -1;
    config.rf.rx_gpio = 65;
    config.rf.nss_gpio = 48;
    config.rf.reset_gpio = 49;
    config.rf.dio0_gpio = -1;
    config.rf.dio1_gpio = 65;
    config.rf.dio2_gpio = 1;
    config.rf.sclk_gpio = 2;
    config.rf.miso_gpio = -1;
    config.rf.mosi_gpio = 65;
    config.pwr_gpio = 0;
    assert(fw::board::configuredControlPins() == 0x1000000000005ULL);
    config.rf.en = false;
    config.pwr_gpio = 65;
#ifdef SDCARD
    assert(fw::board::configuredControlPins() == 4);
#else
    assert(fw::board::configuredControlPins() == 0);
#endif
}
