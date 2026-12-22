#pragma once

#include "sensors/quantity.h"

namespace fw::sensor {

// A value with its unit, from a source that knows it. The names say what the source gives;
// the value is always in the unit of the firmware. A bare number does not convert to it.
class Measured {
public:
    static constexpr Measured celsius(double value) { return {Unit::Celsius, value}; }
    static constexpr Measured relativeHumidity(double percent) { return {Unit::RelativeHumidity, percent}; }
    static constexpr Measured pascal(double value) { return {Unit::Hectopascal, value / 100}; }
    static constexpr Measured volt(double value) { return {Unit::Volt, value}; }
    static constexpr Measured millivolt(double value) { return {Unit::Volt, value / 1000}; }
    static constexpr Measured ampere(double value) { return {Unit::Ampere, value}; }
    static constexpr Measured watt(double value) { return {Unit::Watt, value}; }
    static constexpr Measured percent(double value) { return {Unit::Percent, value}; }
    static constexpr Measured ppm(double value) { return {Unit::Ppm, value}; }
    static constexpr Measured microgramPerM3(double value) { return {Unit::MicrogramPerM3, value}; }
    static constexpr Measured count(double value) { return {Unit::None, value}; }
    // For a table that names the unit of the firmware beside the scale of each register.
    static constexpr Measured in(Unit unit, double value) { return {unit, value}; }

    constexpr Unit unit() const { return unit_; }
    constexpr double value() const { return value_; }
    // At the end of what the chip can measure, so the true value can be larger.
    constexpr Measured orMore(bool atLimit) const
    {
        Measured out = *this;
        out.atLimit_ = atLimit;
        return out;
    }
    constexpr bool atLimit() const { return atLimit_; }

private:
    constexpr Measured(Unit unit, double value) : value_(value), unit_(unit) {}

    double value_;
    Unit unit_;
    bool atLimit_ = false;
};

} // namespace fw::sensor
