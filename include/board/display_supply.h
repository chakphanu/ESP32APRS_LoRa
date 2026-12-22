#pragma once

#include <stdint.h>

namespace fw::board {

// What a sleep switches off that feeds the panel. After that it has to be set up again.
enum class DisplaySupply : uint8_t {
    None,       // Nothing, as far as known.
    ControlPin, // pwr_gpio
    PmuRail     // ALDO1 of the AXP2101
};

constexpr DisplaySupply displaySupply([[maybe_unused]] int8_t controlPin)
{
#if defined(T_BEAM_S3_SUPREME)
    return DisplaySupply::PmuRail; // It also feeds the magnetometer and the BME280.
#elif defined(HELTEC_HTIT_TRACKER)
    return controlPin == 3 ? DisplaySupply::ControlPin : DisplaySupply::None; // Also the GNSS.
#elif defined(HELTEC_V3_GPS)
    // Pin 36 switches a supply, but it is not confirmed that the panel hangs on it. To set
    // it up once more does no harm.
    return controlPin == 36 ? DisplaySupply::ControlPin : DisplaySupply::None;
#else
    return DisplaySupply::None;
#endif
}

} // namespace fw::board
