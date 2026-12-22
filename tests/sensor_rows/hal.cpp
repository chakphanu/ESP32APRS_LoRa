#include "hal.h"
#include "../../src/sensors/pulse.h"

#include "bus/uart.h"
#include "bus/i2c.h"
#include <esp32-hal-i2c.h>
#include <cassert>

std::vector<Event> events;
unsigned long now_ms = 0, stop_ms = 0;
void (*delay_hook)() = nullptr;
void (*io_hook)(const char *, int) = nullptr;
void (*critical_exit_hook)() = nullptr;
portMUX_TYPE *pulseHookMux = nullptr;
void (*interrupts[64])() = {};
bool settingsHeld = false, simulatedExternalWriter = false, ioUnderSettings = false;
bool ccsError = false, inaError = false;
float VBat = 0, TempNTC = 0;
bool VBat_Flag = false, VbatRead = true;
Semaphore lock0{0}, lock1{1};
TwoWire Wire{0, lock0}, Wire1{1, lock1};
HardwareSerial Serial0{1}, Serial1{2}, Serial2{3};
HardwareSerial &Serial = Serial0;
ModbusMaster modbus;
namespace fw::sensor { bool parkRequested() { return false; } }
TinyGPSPlus gps;

unsigned clockReads = 0;
bool advancingClock = false;
void (*clockHook)() = nullptr;

unsigned long adapterClock()
{
    if (clockHook)
        clockHook();
    ++clockReads;
    const unsigned long now = now_ms;
    if (advancingClock)
        ++now_ms;
    return now;
}

// The row fixtures do not configure any command-based I2C sensors.
esp_err_t i2cWrite(uint8_t, uint16_t, const uint8_t *, size_t, uint32_t)
{
    assert(false);
    return ESP_FAIL;
}
esp_err_t i2cRead(uint8_t, uint16_t, uint8_t *, size_t, uint32_t, size_t *)
{
    assert(false);
    return ESP_FAIL;
}

// These tests exercise the adapter under an available UART owner. All I2C
// transactions are refused; I2C lifecycle is exercised by sensor_inputs.
bool modbusActive = false;
namespace fw::bus {
ModbusLease::ModbusLease(const settings::SerialSettings &, int de)
{
    assert(de == -1 && !modbusActive);
    modbusActive = true;
    stream_ = &Serial2;
}
ModbusLease::~ModbusLease()
{
    assert(modbusActive);
    modbusActive = false;
}
void ModbusLease::setTransmit(bool) { assert(false); }

I2cLease::I2cLease(int, uint32_t) {}
I2cLease::I2cLease(int, uint32_t, Access) {}
I2cLease::I2cLease(int, uint32_t, bool, int, int) {}
I2cLease::~I2cLease() {}
TwoWire *I2cLease::wire() const { return nullptr; }
uint32_t I2cLease::generation() const { return 0; }
} // namespace fw::bus

void makeReady(fw::sensor::SensorCore &core, const SensorInputs &inputs, uint16_t enabled)
{
    using namespace fw::sensor;
    assert(core.start(0));
    assert(core.fixedSetupComplete(0));
    assert(core.acceptInputs(enabled, true, true, 0, 0, 0) == InputsOutcome::BeginInit);
    assert(releaseChangedPulses(planPulses(inputs)));
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!core.needsInit(i))
            continue;
        Ticket init;
        assert(core.issueInit(i, 0, init));
        const auto outcome = initializeDevice(inputs, i);
        assert(core.finishInit(init, outcome, 0));
    }
    assert(core.completeInit(0));
}
