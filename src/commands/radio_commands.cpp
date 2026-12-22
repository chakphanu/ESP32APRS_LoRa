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
            settings.rf.en, settings.rf.type, settings.rf.mode,
            settings.rf.freq, settings.rf.freq_offset, settings.rf.bw, settings.rf.br,
            settings.rf.sf, settings.rf.cr, settings.rf.sync, settings.rf.power,
            settings.rf.preamble, settings.rf.lna, settings.rf.ax25,
            settings.rf.shaping, settings.rf.encoding, settings.rf.rx_boost, settings.rf.cad};
        return apply(radio, key, request.value);
    }
#ifdef RF2
    constexpr std::string_view secondary = "RF1_";
    if (key.substr(0, secondary.size()) == secondary)
    {
        key.remove_prefix(secondary.size());
        const Modem radio{
            settings.rf1.en, settings.rf1.type, settings.rf1.mode,
            settings.rf1.freq, settings.rf1.freq_offset, settings.rf1.bw, settings.rf1.br,
            settings.rf1.sf, settings.rf1.cr, settings.rf1.sync, settings.rf1.power,
            settings.rf1.preamble, settings.rf1.lna, settings.rf1.ax25,
            settings.rf1.shaping, settings.rf1.encoding, settings.rf1.rx_boost, settings.rf1.cad};
        return apply(radio, key, request.value);
    }
#endif
    return std::nullopt;
}

} // namespace fw::at
