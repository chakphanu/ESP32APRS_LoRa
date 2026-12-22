#include "radio_commands.h"
#include <cstdlib>

namespace fw::at {
namespace {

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

std::optional<String> apply(RadioConfig &radio, std::string_view key, const char *value)
{
    if (key == "EN")          return flag(radio.en, value);
    if (key == "TYPE")        return integer(radio.type, value);
    if (key == "MODE")        return integer(radio.mode, value);
    if (key == "FREQ")        return decimal(radio.freq, value, 5);
    if (key == "FREQ_OFFSET") return frequencyOffset(radio.freq_offset, value);
    if (key == "BW")          return decimal(radio.bw, value, 2);
    if (key == "BR")          return decimal(radio.br, value, 2);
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
    if (key == "RX_BOOST")    return flag(radio.rx_boost, value);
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
        return apply(settings.rf, key, request.value);
    }
#ifdef RF2
    constexpr std::string_view secondary = "RF1_";
    if (key.substr(0, secondary.size()) == secondary)
    {
        key.remove_prefix(secondary.size());
        return apply(settings.rf1, key, request.value);
    }
#endif
    return std::nullopt;
}

} // namespace fw::at
