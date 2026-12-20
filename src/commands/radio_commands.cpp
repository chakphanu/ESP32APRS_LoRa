#include "radio_commands.h"
#include <cstdlib>

namespace fw::at {
namespace {

// Borrow the selected modem's settings for this call. No duplicated state.
struct Modem
{
    bool &enabled;
    uint8_t &type, &mode;
    float &frequency;
    int32_t &offset;
    float &bandwidth, &bitrate;
    uint8_t &sf, &cr, &sync;
    int8_t &power;
    uint8_t &preamble, &lna;
    bool &ax25;
    uint8_t &shaping, &encoding;
    bool &rxBoost, &cad;
};

String flag(bool &field, const char *value)
{
    if (!value)
        return field ? "1" : "0";
    if (std::strcmp(value, "0") && std::strcmp(value, "1"))
        return "ERR";
    field = *value == '1';
    return "OK";
}

template <typename T>
String integer(T &field, const char *value)
{
    if (!value)
        return String(field);
    field = static_cast<T>(std::atol(value));
    return "OK";
}

String decimal(float &field, const char *value, unsigned digits)
{
    if (!value)
        return String(field, digits);
    field = static_cast<float>(std::atof(value));
    return "OK";
}

String frequencyOffset(int32_t &field, const char *value)
{
    if (!value)
        return String(field);
    const long offset = std::atol(value);
    field = constrain(offset, -RF_FREQ_OFFSET_MAX, RF_FREQ_OFFSET_MAX);
    return "OK";
}

std::optional<String> apply(const Modem &radio, std::string_view key, const char *value)
{
    if (key == "EN")          return flag(radio.enabled, value);
    if (key == "TYPE")        return integer(radio.type, value);
    if (key == "MODE")        return integer(radio.mode, value);
    if (key == "FREQ")        return decimal(radio.frequency, value, 5);
    if (key == "FREQ_OFFSET") return frequencyOffset(radio.offset, value);
    if (key == "BW")          return decimal(radio.bandwidth, value, 2);
    if (key == "BR")          return decimal(radio.bitrate, value, 2);
    if (key == "SF")          return integer(radio.sf, value);
    if (key == "CR")          return integer(radio.cr, value);
    if (key == "SYNC")        return integer(radio.sync, value);
    if (key == "POWER")       return integer(radio.power, value);
    // PREAMABLE is the spelling on the wire.
    if (key == "PREAMABLE")   return integer(radio.preamble, value);
    if (key == "LNA")         return integer(radio.lna, value);
    if (key == "AX25")        return flag(radio.ax25, value);
    if (key == "SHAPING")     return integer(radio.shaping, value);
    if (key == "ENCODING")    return integer(radio.encoding, value);
    if (key == "RX_BOOST")    return flag(radio.rxBoost, value);
    if (key == "CAD")         return flag(radio.cad, value);
    return std::nullopt;
}

} // namespace

std::optional<String> radioCommand(const Request &request, Configuration &settings)
{
    if (request.form != Form::Query && request.form != Form::Set)
        return std::nullopt;

    auto key = request.name;
    constexpr std::string_view primary = "RF_";
    if (key.substr(0, primary.size()) == primary)
    {
        key.remove_prefix(primary.size());
        const Modem radio{
            settings.rf_en, settings.rf_type, settings.rf_mode,
            settings.rf_freq, settings.rf_freq_offset, settings.rf_bw, settings.rf_br,
            settings.rf_sf, settings.rf_cr, settings.rf_sync, settings.rf_power,
            settings.rf_preamable, settings.rf_lna, settings.rf_ax25,
            settings.rf_shaping, settings.rf_encoding, settings.rf_rx_boost, settings.rf_cad};
        return apply(radio, key, request.value);
    }
#ifdef RF2
    constexpr std::string_view secondary = "RF1_";
    if (key.substr(0, secondary.size()) == secondary)
    {
        key.remove_prefix(secondary.size());
        const Modem radio{
            settings.rf1_en, settings.rf1_type, settings.rf1_mode,
            settings.rf1_freq, settings.rf1_freq_offset, settings.rf1_bw, settings.rf1_br,
            settings.rf1_sf, settings.rf1_cr, settings.rf1_sync, settings.rf1_power,
            settings.rf1_preamable, settings.rf1_lna, settings.rf1_ax25,
            settings.rf1_shaping, settings.rf1_encoding, settings.rf1_rx_boost, settings.rf1_cad};
        return apply(radio, key, request.value);
    }
#endif
    return std::nullopt;
}

} // namespace fw::at
