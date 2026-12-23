#include "devices.h"
#include "i2c_binding.h"
#include "modbus/m701.h"
#include "modbus/m702.h"
#include "modbus/pzem.h"
#include "sensors/monitor.h"
#include "sensors/support.h"
#include "board/profile.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

using fw::sensor::measurementTargets;

namespace {

unsigned checks = 0;

void expect(const SensorInputs &inputs, int trigger, uint16_t expected)
{
    ++checks;
    const uint16_t actual = measurementTargets(inputs, trigger);
    if (actual != expected) {
        const int port = trigger >= 0 && trigger < SENSOR_NUMBER ? inputs.sensor[trigger].port : -1;
        const int type = trigger >= 0 && trigger < SENSOR_NUMBER ? inputs.sensor[trigger].type : -1;
        std::fprintf(stderr, "port=%d type=%d trigger=%d: expected %03x, got %03x\n",
                     port, type, trigger, unsigned(expected), unsigned(actual));
        std::exit(1);
    }
}

SensorInputs uniform(uint8_t port, uint16_t type, uint16_t address = 5)
{
    SensorInputs inputs{};
    for (auto &row : inputs.sensor) {
        row.enable = true;
        row.port = port;
        row.type = type;
        row.address = address;
    }
    return inputs;
}

bool contains(std::initializer_list<uint16_t> types, uint16_t type)
{
    for (const auto allowed : types) {
        if (type == allowed)
            return true;
    }
    return false;
}

void typeGroups()
{
    // Independent channel lists from the legacy driver dispatch.
    struct Group {
        uint8_t port;
        std::initializer_list<uint16_t> types;
    };
    const Group groups[] = {
        // A voltage can stand for anything but rain, which adds up.
        {PORT_ADC, {SENSOR_CO2, SENSOR_CH2O, SENSOR_TVOC, SENSOR_PM25, SENSOR_PM100, SENSOR_TEMPERATURE, SENSOR_HUMIDITY,
                    SENSOR_PRESSURE, SENSOR_WIND_SPD, SENSOR_WIND_DIR, SENSOR_LUMINOSITY, SENSOR_SOIL_TEMPERATURE,
                    SENSOR_SOIL_MOISTURE, SENSOR_WATER_TEMPERATURE, SENSOR_WATER_TDS, SENSOR_WATER_LEVEL,
                    SENSOR_WATER_FLOW, SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER, SENSOR_ENERGY, SENSOR_FREQ,
                    SENSOR_PF, SENSOR_SAT_NUM, SENSOR_SAT_HDOP, SENSOR_BAT_VOLTAGE, SENSOR_BAT_PERCENT}},
        {PORT_M701, {SENSOR_CO2, SENSOR_CH2O, SENSOR_TVOC, SENSOR_PM25, SENSOR_PM100,
                     SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_M702, {SENSOR_TVOC, SENSOR_PM25, SENSOR_PM100, SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_BME280_I2C0, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY, SENSOR_PRESSURE}},
        {PORT_BME280_I2C1, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY, SENSOR_PRESSURE}},
        {PORT_BMP280_I2C0, {SENSOR_TEMPERATURE, SENSOR_PRESSURE}},
        {PORT_BMP280_I2C1, {SENSOR_TEMPERATURE, SENSOR_PRESSURE}},
        {PORT_SI7021_I2C0, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_SI7021_I2C1, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_CCS811_I2C0, {SENSOR_CO2, SENSOR_TVOC}},
        {PORT_CCS811_I2C1, {SENSOR_CO2, SENSOR_TVOC}},
        {PORT_SAT_NUM, {SENSOR_SAT_NUM, SENSOR_SAT_HDOP}},
        {PORT_SAT_HDOP, {SENSOR_SAT_NUM, SENSOR_SAT_HDOP}},
        {PORT_SHT_I2C0, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_SHT_I2C1, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_PZEM, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER, SENSOR_ENERGY, SENSOR_FREQ, SENSOR_PF}},
        {PORT_INA219_I2C0, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER}},
        {PORT_INA219_I2C1, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER}},
        {PORT_CPU_TEMP, {SENSOR_TEMPERATURE}},
        {PORT_AHT20_I2C0, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
        {PORT_AHT20_I2C1, {SENSOR_TEMPERATURE, SENSOR_HUMIDITY}},
    };
    for (const auto &group : groups) {
        for (uint16_t type = SENSOR_NONE; type <= SENSOR_BAT_PERCENT; ++type) {
            const bool supported = contains(group.types, type);
            auto inputs = uniform(group.port, type);
            expect(inputs, 0, supported ? 0x3ff : 0);
            inputs.sensor[1].enable = false;
            inputs.sensor[9].enable = false;
            inputs.sensor[5].type = UINT16_MAX;
            expect(inputs, 0, supported ? 0x1dd : 0);
        }
        expect(uniform(group.port, UINT16_MAX), 9, 0);
    }
}

void sourceGroups()
{
    // ADC and the unaddressed devices retain fanout across channels.
    const struct {
        uint8_t port;
        uint16_t type;
    } groups[] = {
        {PORT_ADC, SENSOR_VOLTAGE}, {PORT_M701, SENSOR_CO2},
        {PORT_M702, SENSOR_TVOC}, {PORT_PZEM, SENSOR_POWER},
        {PORT_SI7021_I2C0, SENSOR_HUMIDITY}, {PORT_SI7021_I2C1, SENSOR_TEMPERATURE},
        {PORT_SHT_I2C0, SENSOR_HUMIDITY}, {PORT_SHT_I2C1, SENSOR_TEMPERATURE},
        {PORT_AHT20_I2C0, SENSOR_HUMIDITY}, {PORT_AHT20_I2C1, SENSOR_TEMPERATURE},
        {PORT_INA219_I2C0, SENSOR_CURRENT}, {PORT_INA219_I2C1, SENSOR_VOLTAGE},
        {PORT_CPU_TEMP, SENSOR_TEMPERATURE},
    };
    for (const auto &group : groups) {
        auto inputs = uniform(group.port, group.type);
        inputs.sensor[0].type = UINT16_MAX;
        inputs.sensor[1].port = PORT_UART0;
        inputs.sensor[2].enable = false;
        inputs.sensor[3].address = 6;
        inputs.sensor[4].address = 0x106;
        const bool modbus = group.port == PORT_M701 || group.port == PORT_M702 || group.port == PORT_PZEM;
        expect(inputs, 0, modbus ? 0x3e0 : 0x3f8);
    }

    for (const auto &group : groups) {
        if (group.port != PORT_M701 && group.port != PORT_M702 && group.port != PORT_PZEM)
            continue;
        auto inputs = uniform(group.port, group.type);
        inputs.sensor[1].address = 0x105;
        inputs.sensor[2].address = 0x105;
        inputs.sensor[3].address = 0;
        inputs.sensor[4].enable = false;
        inputs.sensor[5].port = group.port == PORT_M701 ? PORT_M702 : PORT_M701;
        expect(inputs, 0, 0x3c1);
        expect(inputs, 1, 0x006);
        expect(inputs, 3, 0x008);
    }

    const struct {
        uint8_t port;
        uint16_t type;
    } addressed[] = {
        {PORT_BME280_I2C0, SENSOR_TEMPERATURE}, {PORT_BME280_I2C1, SENSOR_HUMIDITY},
        {PORT_BMP280_I2C0, SENSOR_PRESSURE}, {PORT_BMP280_I2C1, SENSOR_TEMPERATURE},
        {PORT_CCS811_I2C0, SENSOR_CO2}, {PORT_CCS811_I2C1, SENSOR_TVOC},
    };
    for (const auto &group : addressed) {
        auto inputs = uniform(group.port, group.type, 0x76);
        inputs.sensor[1].enable = false;
        inputs.sensor[2].address = 0x77;
        inputs.sensor[3].port = PORT_UART1;
        inputs.sensor[4].address = 0x176;
        inputs.sensor[5].type = SENSOR_NONE;
        inputs.sensor[6].type = UINT16_MAX;
        expect(inputs, 0, 0x381);
        // The driver may reject a binding for the trigger address later.
        expect(inputs, 2, 0x004);
        expect(inputs, 4, 0x010);
        // An unsupported trigger type still permits other recipients.
        expect(inputs, 5, 0x381);
    }
}

void i2cRouting()
{
    // The persisted port table is shared by dispatch, binding and reload.
    for (unsigned port = 0; port <= UINT8_MAX; ++port) {
        SensorInfo row{};
        row.port = static_cast<uint8_t>(port);
        int expected = -1;
        for (const auto p : {PORT_BME280_I2C0, PORT_BMP280_I2C0, PORT_SI7021_I2C0,
                             PORT_CCS811_I2C0, PORT_SHT_I2C0, PORT_INA219_I2C0,
                             PORT_AHT20_I2C0, PORT_MCP342x_I2C0, PORT_ADS1115_I2C0})
            if (int(port) == p) expected = 0;
        for (const auto p : {PORT_BME280_I2C1, PORT_BMP280_I2C1, PORT_SI7021_I2C1,
                             PORT_CCS811_I2C1, PORT_SHT_I2C1, PORT_INA219_I2C1,
                             PORT_AHT20_I2C1, PORT_ADS1115_I2C1})
            if (int(port) == p) expected = 1;
        const auto source = fw::sensor::i2cSensorSource(row);
        if (sensorI2cController(row.port) != expected || source.controller != expected ||
            (source.family == fw::sensor::Family::none) != (expected < 0))
            std::exit(1);
        ++checks;
    }
}

void firstAndSingle()
{
    for (uint8_t port : {PORT_CNT_0, PORT_CNT_1, PORT_LOGIC}) {
        auto inputs = uniform(port, UINT16_MAX);
        expect(inputs, 9, 0x001);
        for (int row = 0; row < 7; ++row)
            inputs.sensor[row].enable = false;
        inputs.sensor[7].address = 21;
        inputs.sensor[8].type = SENSOR_RAIN;
        expect(inputs, 9, 0x080);
        inputs.sensor[7].port = PORT_ADC;
        expect(inputs, 9, 0x100);
    }
    for (uint8_t port : {PORT_MODBUS_16, PORT_MODBUS_32, PORT_MCP342x_I2C0,
                         PORT_ADS1115_I2C0, PORT_ADS1115_I2C1}) {
        auto inputs = uniform(port, UINT16_MAX, 0x102);
        for (int trigger = 0; trigger < SENSOR_NUMBER; ++trigger)
            expect(inputs, trigger, uint16_t{1} << trigger);
        // The I2C adapter rejects invalid channels before touching the bus.
        inputs.sensor[9].address = 4;
        expect(inputs, 9, 0x200);
    }
}

void satelliteGroups()
{
    for (uint8_t port : {PORT_SAT_NUM, PORT_SAT_HDOP}) {
        auto inputs = uniform(port, SENSOR_NONE);
        inputs.sensor[1].type = SENSOR_SAT_NUM;
        inputs.sensor[1].port = PORT_ADC;
        inputs.sensor[2].type = SENSOR_SAT_HDOP;
        inputs.sensor[2].port = PORT_LOGIC;
        inputs.sensor[3].type = SENSOR_SAT_HDOP;
        inputs.sensor[3].enable = false;
        inputs.sensor[4].type = SENSOR_SAT_NUM;
        inputs.sensor[4].address = 0xffff;
        inputs.gnss_enable = false;
        expect(inputs, 0, 0x016);
        inputs.gnss_enable = true;
        expect(inputs, 0, 0x016);
    }
}

void batteryGroups()
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    // Only enabled SYS_BAT voltage and percentage rows can trigger or receive.
    auto mixed = uniform(PORT_BATTERY, SENSOR_BAT_VOLTAGE);
    mixed.sensor[0].type = SENSOR_BAT_PERCENT;
    mixed.sensor[1].type = SENSOR_BAT_PERCENT;
    mixed.sensor[1].enable = false;
    mixed.sensor[2].port = PORT_UART0;
    mixed.sensor[3].type = SENSOR_NONE;
    mixed.sensor[4].address = UINT16_MAX;
    mixed.sensor[5].type = SENSOR_BAT_PERCENT;
    mixed.sensor[5].address = 0x35;
    expect(mixed, 0, 0x3f1);
    expect(mixed, 4, 0x3f1);
    expect(mixed, 5, 0x3f1);
    expect(mixed, 1, 0);
    expect(mixed, 3, 0);
    for (uint16_t type = SENSOR_NONE; type <= SENSOR_BAT_PERCENT; ++type)
        expect(uniform(PORT_BATTERY, type), 9,
               type == SENSOR_BAT_VOLTAGE || type == SENSOR_BAT_PERCENT ? 0x3ff : 0);
#else
    auto inputs = uniform(PORT_BATTERY, SENSOR_BAT_VOLTAGE);
    inputs.sensor[0].type = SENSOR_NONE;
    for (int row = 1; row < SENSOR_NUMBER; ++row)
        inputs.sensor[row].enable = false;
#if defined(HELTEC_HTIT_TRACKER) || \
    defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(T_BEAM_S3_1W) || defined(BUOY)
    expect(inputs, 0, 0x3fe);
#else
    expect(inputs, 0, 0);
#endif
    auto percent = uniform(PORT_ADC, SENSOR_BAT_PERCENT);
    percent.sensor[0].port = PORT_BATTERY;
    percent.sensor[1].port = PORT_UART0;
    percent.sensor[1].enable = false;
    percent.sensor[2].port = PORT_UART1;
    percent.sensor[3].type = SENSOR_BAT_VOLTAGE;
    percent.sensor[3].port = PORT_UART0;
    for (int row = 4; row < SENSOR_NUMBER; ++row)
        percent.sensor[row].enable = false;
    expect(percent, 0, 0);
    for (uint16_t type = SENSOR_NONE; type <= SENSOR_BAT_PERCENT; ++type) {
        uint16_t expected = 0;
#if defined(HELTEC_HTIT_TRACKER) || \
    defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(T_BEAM_S3_1W) || defined(BUOY)
        if (type == SENSOR_BAT_VOLTAGE)
            expected = 0x3ff;
#endif
        expect(uniform(PORT_BATTERY, type), 9, expected);
    }
#endif
}

void invalidInputs()
{
    auto inputs = uniform(PORT_ADC, SENSOR_VOLTAGE);
    for (int trigger : {INT_MIN, -1, SENSOR_NUMBER, 16, INT_MAX})
        expect(inputs, trigger, 0);
    for (uint8_t port : {PORT_UART0, PORT_UART1, PORT_I2C0, PORT_I2C1,
                         PORT_DS1820, 35, 255}) {
        inputs.sensor[0].port = port;
        expect(inputs, 0, 0);
    }
}

void responseRegisters()
{
    const int m701[] = {-1, 0, 1, 2, 3, 4, 5, 6};
    const int m702[] = {-1, -1, -1, 0, 1, 2, 3, 4};
    for (uint16_t type = SENSOR_NONE; type <= SENSOR_BAT_PERCENT; ++type) {
        const int expected701 = type < 8 ? m701[type] : -1;
        const int expected702 = type < 8 ? m702[type] : -1;
        if (fw::sensor::m701::measurement(type).firstRegister != expected701 ||
            fw::sensor::m702::measurement(type).firstRegister != expected702) {
            std::fprintf(stderr, "incorrect response register for type %u\n", unsigned(type));
            std::exit(1);
        }
        checks += 2;
    }
    if (fw::sensor::m701::measurement(UINT16_MAX).firstRegister != -1 ||
        fw::sensor::m702::measurement(UINT16_MAX).firstRegister != -1 ||
        fw::sensor::pzem::measurement(SENSOR_TVOC).firstRegister != -1)
        std::exit(1);
    checks += 3;
}

// Each port has at most one family, and binding groups the rows of a module by the
// types of its register map.
void identity()
{
    using namespace fw::sensor;
    for (unsigned port = 0; port <= UINT8_MAX; ++port) {
        unsigned owners = 0;
        for (const auto &family : families)
            for (unsigned index = 0; index < family.portCount; ++index)
                owners += family.ports[index] == port;
        bool unserved = port >= SENSOR_PORT_NUM;
        for (const auto free : {PORT_UART0, PORT_UART1, PORT_I2C0, PORT_I2C1, PORT_DS1820})
            unserved |= int(port) == free;
        if (owners != (unserved ? 0u : 1u) || (familyOfPort(port) == Family::none) != unserved) {
            std::fprintf(stderr, "port %u has %u families\n", port, owners);
            std::exit(1);
        }
        ++checks;
    }
    for (uint16_t type = SENSOR_NONE; type < SENSOR_NAME_NUM; ++type) {
        const uint64_t bit = uint64_t{1} << type;
        if (bool(m701::quantities & bit) != (m701::measurement(type).firstRegister >= 0) ||
            bool(m702::quantities & bit) != (m702::measurement(type).firstRegister >= 0) ||
            bool(pzem::quantities & bit) != (pzem::measurement(type).firstRegister >= 0))
            std::exit(1);
        checks += 3;
    }
}

// What a form is told about each family.
void inputs()
{
    using namespace fw::sensor;
    const auto check = [](bool good, unsigned index) {
        ++checks;
        if (!good) {
            std::fprintf(stderr, "input family %u\n", index);
            std::exit(1);
        }
    };
    check(inputFamilyCount() == familyCount, familyCount);
    for (unsigned i = 0; i < inputFamilyCount(); ++i) {
        const InputFamily input = inputFamily(i);
        const Family family = Family(i);
        const bool i2c = !std::strcmp(input.address, "i2c");
        const bool channel = !std::strcmp(input.address, "channel");
        // A new row gets an address that the family takes. unit, register and pin have no
        // range here, tools/product.py keeps those of the catalog in theirs.
        check(input.supported && (!input.highest || !input.usual ||
                                  (input.usual >= input.lowest && input.usual <= input.highest)), i);
        check(input.portCount == families[i].portCount && familyOfPort(input.ports[0]) == family &&
              familyOfPort(input.ports[input.portCount - 1]) == family, i);
        check(input.lowest == (i2c ? 0x08 : 0) && input.highest == (i2c ? 0x77 : channel ? 3 : 0), i);
    }
    // The values of the families that there are. A new family needs no line here.
    const uint16_t bme = fw::board::profile.bmeAddress;
    const struct { Family family; uint16_t usual; } known[] = {
        {Family::adc, 0},     {Family::pulse, 0},  {Family::logic, 0},  {Family::gnss_sensor, 0},
        {Family::battery, 0}, {Family::cpu_temperature, 0},             {Family::modbus, 1000},
        {Family::m701, 0},    {Family::m702, 0},   {Family::pzem, 1},   {Family::bme280, bme},
        {Family::bmp280, bme}, {Family::ccs811, 90}, {Family::si7021, 0}, {Family::ina219, 0},
        {Family::sht, 0},     {Family::aht20, 0},  {Family::mcp342x, 0}, {Family::ads1115, 0}};
    for (const auto &row : known)
        check(inputFamily(unsigned(row.family)).usual == row.usual, unsigned(row.family));
    check(!std::strcmp(inputFamily(unsigned(Family::mcp342x)).address, "channel"), 0);
    check(!std::strcmp(inputFamily(unsigned(Family::m702)).address, "unit"), 0);
    check(!std::strcmp(inputFamily(unsigned(Family::battery)).address, "unused"), 0);
}

void served()
{
    const auto check = [](const SensorInputs &inputs, uint16_t expected) {
        ++checks;
        const uint16_t actual = fw::sensor::servedRows(inputs.sensor);
        if (actual != expected) {
            std::fprintf(stderr, "served rows: expected %03x, got %03x\n", unsigned(expected), unsigned(actual));
            std::exit(1);
        }
    };
    check(uniform(PORT_ADC, SENSOR_VOLTAGE), 0x3ff);
    check(uniform(PORT_ADC, SENSOR_SOIL_MOISTURE), 0x3ff);
    check(uniform(PORT_ADC, SENSOR_RAIN), 0);
    check(uniform(PORT_DS1820, SENSOR_TEMPERATURE), 0);
    check(uniform(PORT_CNT_0, SENSOR_RAIN), 1); // One row has the counter.
    check(uniform(PORT_MODBUS_16, SENSOR_CO2), 0x3ff);
    auto mixed = uniform(PORT_ADC, SENSOR_VOLTAGE);
    mixed.sensor[2].port = PORT_UART0;
    mixed.sensor[4].enable = false;
    mixed.sensor[9].port = PORT_SAT_NUM; // A satellite row fills rows on any input.
    mixed.sensor[2].type = SENSOR_SAT_HDOP;
    check(mixed, 0x1ef);
    mixed.sensor[9].enable = false;
    check(mixed, 0x1eb);
}

} // namespace

int main()
{
    inputs();
    served();
    typeGroups();
    sourceGroups();
    i2cRouting();
    firstAndSingle();
    satelliteGroups();
    batteryGroups();
    invalidInputs();
    responseRegisters();
    identity();
    std::printf("%u recipient/register checks passed\n", checks);
}
