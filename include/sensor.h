#ifndef SENSOR_H
#define SENSOR_H

#include <stdint.h>
#include "sensors/data.h"
#include "sensors/quantity.h"

// web/text.js has the words for the numbers of the types and the inputs.
#define SENSOR_NONE     0
//Module
// #define SENSOR_BAT      1
// #define SENSOR_NTC      2
// #define SENSOR_DS18B20  3
// #define SENSOR_BME280   4
// #define SENSOR_M701     5
// #define SENSOR_M702     6
//Node
#define SENSOR_CO2      1
#define SENSOR_CH2O      2
#define SENSOR_TVOC      3
#define SENSOR_PM25      4
#define SENSOR_PM100      5
#define SENSOR_TEMPERATURE      6
#define SENSOR_HUMIDITY      7
#define SENSOR_PRESSURE      8
#define SENSOR_WIND_SPD      9
#define SENSOR_WIND_DIR      10
#define SENSOR_RAIN      11
#define SENSOR_LUMINOSITY      12
#define SENSOR_SOIL_TEMPERATURE      13
#define SENSOR_SOIL_MOISTURE      14
#define SENSOR_WATER_TEMPERATURE      15
#define SENSOR_WATER_TDS      16
#define SENSOR_WATER_LEVEL      17
#define SENSOR_WATER_FLOW      18
#define SENSOR_VOLTAGE      19
#define SENSOR_CURRENT      20
#define SENSOR_POWER      21
#define SENSOR_ENERGY      22
#define SENSOR_FREQ      23
#define SENSOR_PF      24
#define SENSOR_SAT_NUM      25
#define SENSOR_SAT_HDOP      26
#define SENSOR_BAT_VOLTAGE    27
#define SENSOR_BAT_PERCENT  28
#define SENSOR_UV  29
#define SENSOR_SOUND  30
#define SENSOR_SNOW  31
#define SENSOR_OTHER  32
#define SENSOR_NAME_NUM 33

#define PORT_UART0  0
#define PORT_UART1  1
#define PORT_ADC    2
#define PORT_I2C0   3
#define PORT_I2C1   4
#define PORT_CNT_0  5
#define PORT_CNT_1  6
#define PORT_LOGIC  7
#define PORT_M701   8
#define PORT_M702   9
#define PORT_BME280_I2C0   10
#define PORT_BME280_I2C1   11
#define PORT_BMP280_I2C0   12
#define PORT_BMP280_I2C1   13
#define PORT_SI7021_I2C0   14
#define PORT_SI7021_I2C1   15
#define PORT_CCS811_I2C0   16
#define PORT_CCS811_I2C1   17
#define PORT_SAT_NUM   18
#define PORT_SAT_HDOP   19
#define PORT_SHT_I2C0   20
#define PORT_SHT_I2C1   21
#define PORT_BATTERY   22
#define PORT_PZEM   23
#define PORT_MODBUS_16 24
#define PORT_MODBUS_32 25
#define PORT_DS1820 26
#define PORT_INA219_I2C0 27
#define PORT_INA219_I2C1 28
#define PORT_MCP342x_I2C0 29
#define PORT_CPU_TEMP 30
#define PORT_ADS1115_I2C0   31
#define PORT_ADS1115_I2C1   32
#define PORT_AHT20_I2C0   33
#define PORT_AHT20_I2C1   34
#define SENSOR_PORT_NUM 34+1 // +1 for start from 0



typedef struct SensorInfo_Struct
{
    bool enable;
    uint16_t type;          // Type of sensor
    uint8_t port;           // Port or Channel of Sensor
    uint16_t address;       // Address registor
    uint16_t samplerate;    // Sample rate Sec.
    uint16_t averagerate;   // Average rate Sec.
    float eqns[3];          // Equation av^2+bv+c
    char unit[10];           // Unit text of sensor
    char parm[15];          // Parameter/name text of sensor
} SensorInfo;

namespace fw::sensor {

static_assert(quantityCount == SENSOR_NAME_NUM);

// One bit for each row that a log shows with thousandths. The others have two digits after
// the point there, also where people see fewer, so that an average keeps them.
inline uint16_t thousandthRows(const SensorInfo (&rows)[SENSOR_NUMBER])
{
    uint16_t mask = 0;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        if (quantityOf(rows[row].type).digits == 3)
            mask |= uint16_t{1} << row;
    return mask;
}

} // namespace fw::sensor

void taskSensor(void *pvParameters);
void sensorInvalidate();
void initModbus();

#include "sensors/fan.h"
#endif
