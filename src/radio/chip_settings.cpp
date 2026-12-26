#include "chip_settings.h"

#include "radio/chips.h"

namespace fw::radio {

RadioSettings chipSettings(const Configuration &c, uint8_t channel)
{
    const RadioConfig &radio = c.*storedRadio[channel - 1], &bus = c.rf;
    // APRS over FSK is AX.25 (APRS101). Text on its own has nothing that ends a frame
    // and nothing that checks it.
    const bool ax25 = radio.ax25 || radio.mode == RF_MODE_GFSK || radio.mode == RF_MODE_G3RUH;
    return {radio.en, radio.type, radio.mode, ax25, radio.truncate, radio.cad, radio.dio1_gpio,
            static_cast<float>(radio.lna_ext), radio.rx_boost, radio.bw,
            bus.sclk_gpio, bus.miso_gpio, bus.mosi_gpio,
            radio.nss_gpio, radio.dio0_gpio, radio.reset_gpio, radio.rx_gpio, radio.tx_gpio,
            radio.freq, radio.freq_offset, radio.br, radio.sf, radio.cr, radio.sync, radio.power,
            radio.preamble, radio.shaping, radio.encoding};
}

} // namespace fw::radio
