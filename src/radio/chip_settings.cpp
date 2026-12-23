#include "chip_settings.h"

namespace fw::radio {

RadioSettings chipSettings(const Configuration &c, uint8_t channel)
{
    const RadioConfig &radio = c.*storedRadio[channel - 1], &bus = c.rf;
    return {radio.en, radio.type, radio.mode, radio.ax25, radio.cad, radio.dio1_gpio,
            static_cast<float>(radio.lna_ext), radio.rx_boost, radio.bw,
            bus.sclk_gpio, bus.miso_gpio, bus.mosi_gpio,
            radio.nss_gpio, radio.dio0_gpio, radio.reset_gpio, radio.rx_gpio, radio.tx_gpio,
            radio.freq, radio.freq_offset, radio.br, radio.sf, radio.cr, radio.sync, radio.power,
            radio.preamble, radio.shaping, radio.encoding};
}

} // namespace fw::radio
