// The table of quantities against the types of the settings.
#include <Arduino.h>
#include "config.h"
#include "sensor.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace fw::sensor;

int main()
{
    const struct { uint16_t type; const char *name, *unit; int digits; } known[] = {
        {SENSOR_NONE, "", "", 2}, {SENSOR_CO2, "Co2", "ppm", 0}, {SENSOR_PM100, "PM10.0", "\u00b5g/m\u00b3", 0},
        {SENSOR_TEMPERATURE, "Temperature", "\u00b0C", 2}, {SENSOR_WIND_DIR, "WindCourse", "\u00b0", 0},
        {SENSOR_RAIN, "Rain", "mm", 1}, {SENSOR_LUMINOSITY, "Luminosity", "W/m\u00b2", 0}, {SENSOR_WATER_FLOW, "WaterFlow", "L/min", 2},
        {SENSOR_CURRENT, "Current", "A", 3}, {SENSOR_POWER, "Power", "W", 3}, {SENSOR_ENERGY, "Energy", "Wh", 0},
        {SENSOR_PF, "PF", "", 2}, {SENSOR_SAT_NUM, "Satellite", "", 0}, {SENSOR_BAT_PERCENT, "BattLevel", "%", 0},
        {SENSOR_UV, "UV", "", 0}, {SENSOR_SOUND, "Sound", "dB", 0}, {SENSOR_SNOW, "Snow", "mm", 0}, {SENSOR_OTHER, "Other", "", 2},
        {SENSOR_NAME_NUM, "", "", 2}, {UINT16_MAX, "", "", 2},
    };
    for (const auto &row : known)
    {
        const Quantity &quantity = quantityOf(row.type);
        assert(!std::strcmp(quantity.name, row.name) && !std::strcmp(unitText(quantity.unit), row.unit) && quantity.digits == row.digits);
    }
    for (const auto &quantity : quantities)
    {
        assert(std::strlen(quantity.name) < sizeof(SensorInfo::parm) && std::strlen(unitText(quantity.unit)) <= 7);
        assert(quantity.digits <= 3);
    }
    assert(quantityOf(SENSOR_HUMIDITY).inRange(100.3) && !quantityOf(SENSOR_HUMIDITY).inRange(-0.1));
    assert(!quantityOf(SENSOR_PRESSURE).inRange(101325) && quantityOf(SENSOR_PRESSURE).inRange(1013.25));
    assert(quantityOf(SENSOR_RAIN).inRange(1e9) && !quantityOf(SENSOR_RAIN).inRange(-1) && quantityOf(SENSOR_OTHER).inRange(-1e30));
    SensorInfo rows[SENSOR_NUMBER]{};
    rows[1].type = SENSOR_CURRENT;
    rows[2].type = SENSOR_ENERGY;
    rows[9].type = SENSOR_POWER;
    assert(thousandthRows(rows) == ((1u << 1) | (1u << 9)));
    std::puts("Sensor quantities passed");
}
