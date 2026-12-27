#include "sensor.h"
#include "../../src/sensors/ntc.h"
#include "board/analog_pins.h"
#include <TinyGPS++.h>
#include "sensors/lifecycle.h"
#include <freertos/semphr.h>
#include "config_persistence.h"
#include "config.h"
#include "bus/i2c_device.h"
#include "bus/uart.h"
#include "board/pmu_bus.h"
#include "board/adc.h"
#include "board/tsens.h"
#include "board/power_state.h"
#include "drivers.h"
#include "models/commands.h"
#include "pulse.h"
#include "models/ads1115.h"
#include <esp32-hal-i2c.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "../../src/weather/core.h"
#include <string>

std::vector<Event> events;
unsigned long now_ms = 0, stop_ms = 0;
int64_t esp_timer_get_time() { return int64_t(now_ms) * 1000; }
void (*delay_hook)() = nullptr;
Semaphore lock0{0}, lock1{1};
SemaphoreHandle_t testMutex0 = &lock0, testMutex1 = &lock1;
TwoWire Wire{0, lock0}, Wire1{1, lock1};
bool pwr_status = true;
bool ccsError = false, inaError = false;
float VBat = 0, TempNTC = 0;
bool VBat_Flag = false;

Configuration config{};
HardwareSerial Serial0{1}, Serial1{2}, Serial2{3};
#if ARDUINO_USB_CDC_ON_BOOT
HardwareSerial Serial{10};
#else
HardwareSerial &Serial = Serial0;
#endif
extern ModbusMaster modbus;
TinyGPSPlus gps;
bool settingsHeld = false;
bool simulatedExternalWriter = false;
bool settingsAvailable = true;
bool ioUnderSettings = false;
void (*io_hook)(const char *, int) = nullptr;
void (*critical_exit_hook)() = nullptr;
portMUX_TYPE *pulseHookMux = nullptr;
void (*interrupts[64])() = {};
unsigned int editGeneration = 0;
Configuration reloadConfig{};
static uint64_t controlPins;
namespace fw::board {
uint64_t configuredControlPins() { return controlPins; }
}


// Stand-in for the board-owned controller API. The device handle and
// vendor lease are linked from production. Board boot approval is already
// complete when the worker is started.
namespace fw::bus {
// Model the board API's approved profile, single active master and DE
// permission. The real board admission logic is covered by uart_owner.
static settings::SerialSettings approvedSerial{};
static bool modbusActive = false;
static unsigned modbusLeaseAttempts;
static bool uartConflict = false;
static bool uartLost = false;
static bool modbusReserved[3]{};
static int lastGnssChannel = 0;
static int forbiddenDe = -2;

ModbusLease::ModbusLease(const settings::SerialSettings &s, int de) {
    ++modbusLeaseAttempts;
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6)
    constexpr int uartCount = 2;
#else
    constexpr int uartCount = 3;
#endif
    const int controller = s.modbusChannel - 1;
    if (modbusActive || uartConflict || uartLost || controller < 0 || controller >= uartCount ||
        (controller == 0 && !ARDUINO_USB_CDC_ON_BOOT) ||
        (!modbusReserved[controller] && s.gnssChannel == s.modbusChannel) ||
        de < -1 || de == forbiddenDe)
        return;
    const auto &wanted = s.uart[controller];
    const auto &approved = approvedSerial.uart[controller];
    if (!approved.enabled || !wanted.enabled || wanted.rx < 0 || wanted.tx < 0 ||
        wanted.baud != approved.baud || wanted.rx != approved.rx || wanted.tx != approved.tx)
        return;
    for (const auto &uart : approvedSerial.uart) {
        if (uart.enabled && de >= 0 && (de == uart.rx || de == uart.tx))
            return;
    }
    modbusActive = true;
    modbusReserved[controller] = true;
    lastGnssChannel = s.gnssChannel;
    Stream *const ports[] = {&Serial0, &Serial1, &Serial2};
    stream_ = ports[controller];
    de_ = de;
    if (de_ >= 0) {
        pinMode(de_, OUTPUT);
        digitalWrite(de_, 0);
    }
}
ModbusLease::~ModbusLease() {
    if (!stream_)
        return;
    if (de_ >= 0)
        digitalWrite(de_, 0);
    modbusActive = false;
}
void ModbusLease::setTransmit(bool active) {
    if (stream_ && de_ >= 0)
        digitalWrite(de_, active ? 1 : 0);
}

struct I2cOwner {
    TwoWire *wire;
    SemaphoreHandle_t &mutex;
    int sda, scl;
    bool ready;
    uint32_t generation = 1;
};
static I2cOwner owners[] = {{&Wire, testMutex0, 5, 6, true},
                           {&Wire1, testMutex1, 16, 17, true}};
I2cStatus I2cLease::take(int controller, uint32_t timeoutMs, Access) {
    if (controller < 0 || controller >= SOC_I2C_NUM)
        return I2cStatus::Unsupported;
    auto &owner = owners[controller];
    if (!owner.mutex)
        return I2cStatus::MutexUnavailable;
    if (lock0.held || lock1.held)
        return I2cStatus::NestedLease;
    if (!xSemaphoreTake(owner.mutex, timeoutMs))
        return I2cStatus::Busy;
    owner_ = &owner;
    return I2cStatus::Ready;
}
void I2cLease::acquire(int controller, uint32_t timeoutMs, bool checkPins, int sda, int scl, Access access) {
    status_ = take(controller, timeoutMs, access);
    if (status_ != I2cStatus::Ready)
        return;
    if (checkPins && (owner_->sda != sda || owner_->scl != scl))
        status_ = I2cStatus::PinConflict;
    else if (!owner_->ready)
        status_ = I2cStatus::RecoveryRequired;
    if (status_ != I2cStatus::Ready)
        release();
}
I2cLease::I2cLease(int controller, uint32_t timeoutMs) {
    acquire(controller, timeoutMs, false, 0, 0);
}
I2cLease::I2cLease(int controller, uint32_t timeoutMs, Access access) {
    acquire(controller, timeoutMs, false, 0, 0, access);
}
I2cLease::I2cLease(int controller, uint32_t timeoutMs, bool enabled, int sda, int scl) {
    if (enabled)
        acquire(controller, timeoutMs, true, sda, scl);
    else
        status_ = I2cStatus::Disabled;
}
TwoWire *I2cLease::wire() const {
    return owner_ && status_ == I2cStatus::Ready && owner_->mutex->held ? owner_->wire : nullptr;
}
uint32_t I2cLease::generation() const {
    return wire() ? owner_->generation : 0;
}
void I2cLease::release() {
    if (owner_) {
        auto *mutex = owner_->mutex;
        xSemaphoreGive(mutex);
        owner_ = nullptr;
        if (sensor_test::afterRelease) sensor_test::afterRelease(mutex->bus);
    }
}
I2cLease::~I2cLease() { release(); }
}
namespace fw::board {
bool readPmuBattery(uint16_t *millivolts, int *percent) {
#if defined(T_BEAM_S3_BPF)
    constexpr int controller = 0;
#else
    constexpr int controller = 1;
#endif
    fw::bus::I2cVendorLease lease(fw::bus::I2cDevice::power(controller, 0x34), 500);
    if (!lease) return false;
    const auto &wire = *lease.wire();
    if (millivolts) {
        events.push_back({"pmu.mv", wire.bus, 4000, wire.mutex.held, millis()});
        *millivolts = 4000;
    }
    if (percent) {
        events.push_back({"pmu.pct", wire.bus, 80, wire.mutex.held, millis()});
        *percent = 80;
    }
    return true;
}
}
void recoverController(int bus) {
    ++fw::bus::owners[bus].generation;
}
esp_err_t i2cWriteReadNonStop(uint8_t, uint16_t, const uint8_t *, size_t,
                            uint8_t *, size_t, uint32_t, size_t *) {
    return ESP_FAIL;
}

namespace fw::settings {
Edit::Edit() : Edit(true) {}
Edit::Edit(bool wait) {
    locked_ = settingsAvailable && !settingsHeld;
    if (locked_) {
        settingsHeld = true;
        publishesSettings_ = wait;
        if (wait) ++editGeneration;
    }
}
Edit::~Edit() { unlock(); }
void Edit::unlock() {
    if (locked_) {
        if (publishesSettings_) publishSerialSettings();
        settingsHeld = false;
        locked_ = false;
    }
}
bool Edit::save() {
    const bool ownership = locked_;
    unlock();
    return ownership;
}
bool editsAvailable() { return settingsAvailable; }
ReloadResult reload() {
    Edit edit;
    if (!edit) return ReloadResult::Busy;
    config = reloadConfig;
    return ReloadResult::Loaded;
}
} // namespace fw::settings


// Drive the real owner and device adapter at a chosen due time. The isolated
// driver controls omit the task delay loop but still require valid requests.
bool loadInputs() {
    using namespace fw::sensor;
    if (workerCore.phase() == WorkerPhase::Boot &&
        (!workerCore.start(millis()) || !workerCore.fixedSetupComplete(millis()))) return false;
    bool changed = false;
    if (!acceptInputs(changed)) return false;
    if (workerCore.phase() == WorkerPhase::Initializing && !initializeRows()) return false;
    return workerCore.phase() == WorkerPhase::Ready;
}
void initialize(bool reset) {
    if (reset) fw::sensor::requestReset();
    if (!loadInputs()) throw StopTask{};
}
bool sampleRow(int row) {
    using namespace fw::sensor;
    if (!loadInputs()) return false;
    now_ms = std::max(now_ms, sen[row].timeTick + 1);
    Ticket ticket{};
    uint16_t coveredRows = 0;
    const auto targets = measurementTargets(activeInputs, row, workerCore, millis(), coveredRows);
    if (!workerCore.issueRead(row, millis(), targets, millis(), ticket))
        return false;
    const Reading reading(activeInputs, workerCore, ticket);
    const bool success = readDevice(reading);
    if (!finishMeasurement(ticket, activeInputs.sensor[row].samplerate, success))
        throw StopTask{};
    return success;
}

void setupRow(int row, uint8_t port, int address, int seconds) {
    SensorInfo entry{};
    entry.enable = true;
    entry.port = port;
    entry.type = SENSOR_VOLTAGE;
    entry.address = address;
    entry.samplerate = seconds;
    entry.averagerate = 60;
    entry.eqns[1] = 1.0f;
    config.sensor[row] = entry;
}
int count(const char *kind, int bus = -2, int value = -2) {
    return std::count_if(events.begin(), events.end(), [&](const Event &e) {
        return std::strcmp(e.kind, kind) == 0 &&
            (bus == -2 || e.bus == bus) && (value == -2 || e.value == value);
    });
}
int unlocked(const char *kind) {
    return std::count_if(events.begin(), events.end(), [&](const Event &e) {
        return std::strcmp(e.kind, kind) == 0 && !e.locked;
    });
}
bool workerFor(unsigned long duration) {
    fw::sensor::prepareStart();
    stop_ms = millis() + duration;
    try {
        taskSensor(nullptr);
        return false;
    } catch (const StopTask &) {
        fw::sensor::withdrawSnapshots();
        fw::sensor::stopped();
        stop_ms = 0;
        return true;
    }
}
void pulsePin(int pin, int number) {
    if (!interrupts[pin]) return;
    for (int i = 0; i < number; ++i) interrupts[pin]();
}
// Only the worker normally consumes the counts. Inspect them under the
// same mux without inventing an input pin for an unconfigured channel.
bool countersDrained() {
    critical_exit_hook = nullptr;
    return fw::sensor::pendingPulses(0) == 0 && fw::sensor::pendingPulses(1) == 0;
}
bool sameRuntime(const SensorData &a, const SensorData &b) {
    return a.visable == b.visable && a.sample == b.sample &&
        a.average == b.average && a.sum == b.sum && a.counter == b.counter &&
        a.timeSample == b.timeSample && a.timeAvg == b.timeAvg && a.timeTick == b.timeTick;
}
bool mutated = false;
bool mutationSucceeded = false;
SensorData atBoundary[SENSOR_NUMBER]{};
bool boundaryCaptured = false;
void captureBoundary() {
    if (mutated && !boundaryCaptured) {
        std::copy(sen, sen + SENSOR_NUMBER, atBoundary);
        boundaryCaptured = true;
    }
}
void setupModbus(int dePin = 20, bool transportEnabled = true, int channel = 2,
                 int uart1Tx = 33) {
    config.uart0_enable = config.uart1_enable = config.uart2_enable = true;
    config.uart0_baudrate = config.uart1_baudrate = config.uart2_baudrate = 9600;
    config.uart0_rx_gpio = 30;
    config.uart0_tx_gpio = 31;
    config.uart1_rx_gpio = 32;
    config.uart1_tx_gpio = uart1Tx;
    config.uart2_rx_gpio = 34;
    config.uart2_tx_gpio = 35;
    config.modbus_enable = transportEnabled;
    config.modbus_channel = channel;
    config.modbus_address = 5;
    config.modbus_de_gpio = dePin;
    setupRow(0, PORT_M702, 5, 1);
    setupRow(1, PORT_M702, 5, 2);
    config.sensor[0].type = SENSOR_TVOC;
    config.sensor[1].type = SENSOR_PM25;
    fw::settings::publishSerialSettings();
    fw::bus::approvedSerial = fw::settings::serialSettings();
    initModbus(); // Boot entry, before launching taskSensor.
}
bool sameSample(const SensorData &row, double sample, unsigned long period) {
    return row.visable && row.sample == sample &&
           row.timeTick == row.timeSample + period * 1000 && row.counter == 1;
}
// The fixed 1W fan reads GPIO14 independently of configurable sensor rows.
std::vector<int> adcSensorReads() {
    std::vector<int> pins;
    for (const Event &event : events)
        if (!std::strcmp(event.kind, "adc") && event.bus != 14)
            pins.push_back(event.bus);
    return pins;
}
bool adcRuntime(const SensorData &row, double sample, unsigned long time,
                unsigned long period, uint32_t counter, double sum,
                double average = 0, unsigned long averageTime = 0) {
    return row.visable && row.sample == sample && row.timeSample == time &&
        row.timeTick == uint32_t(time + period * 1000) && row.counter == counter &&
        row.sum == sum && row.average == average && row.timeAvg == averageTime;
}
bool deReleasedOnSamePin(int pin) {
    bool high = false;
    for (const Event &event : events) {
        if (std::strcmp(event.kind, "write") != 0) continue;
        if (event.bus == pin && event.value == 1) high = true;
        else if (high) return event.bus == pin && event.value == 0;
    }
    return false;
}
void showBoundary() {
    for (int i = 0; i < 3; ++i)
        std::printf("boundary row=%d visible=%d sample=%.2f sum=%.2f counter=%u at=%lu tick=%lu\n",
                    i, atBoundary[i].visable, atBoundary[i].sample, atBoundary[i].sum,
                    atBoundary[i].counter, atBoundary[i].timeSample, atBoundary[i].timeTick);
}
bool modbusSourceGroups(uint8_t port) {
    setupModbus();
    config.sensor[0].port = config.sensor[1].port = port;
    config.sensor[1].address = 6;
    const unsigned reg = port == PORT_M701 ? 2 : port == PORT_M702 ? 6 : 0;
    const unsigned words = port == PORT_M701 ? 7 : port == PORT_M702 ? 5 : 9;
    const double first = port == PORT_PZEM ? 100.0 * 0.1F : 100.0;
    const double second = port == PORT_PZEM ? 207.0 * 0.1F : 201.0;
    if (port == PORT_M701) {
        config.sensor[0].type = SENSOR_CO2;
        config.sensor[1].type = SENSOR_CH2O;
    } else if (port == PORT_PZEM) {
        config.sensor[0].type = SENSOR_VOLTAGE;
        config.sensor[1].type = SENSOR_FREQ;
    }
    config.sensor[2] = config.sensor[0];
    config.sensor[2].samplerate = 5;
    config.sensor[3] = config.sensor[1];
    config.sensor[3].enable = false;

    static SensorData beforeSecondRead[SENSOR_NUMBER]{};
    static bool secondReadCaptured;
    io_hook = [](const char *point, int slave) {
        if (std::strcmp(point, "mb.flush") != 0) return;
        if (slave == 6 && !boundaryCaptured) {
            std::copy(sen, sen + SENSOR_NUMBER, atBoundary);
            boundaryCaptured = true;
        } else if (slave == 5 && boundaryCaptured && !secondReadCaptured) {
            std::copy(sen, sen + SENSOR_NUMBER, beforeSecondRead);
            secondReadCaptured = true;
        }
    };
    const bool stopped = workerFor(12800);
    showBoundary();
    return stopped && boundaryCaptured && secondReadCaptured &&
        count("mb.read", 5, reg) == 2 && count("mb.read", 6, reg) == 1 &&
        count("mb.length", 5, words) == 2 && count("mb.length", 6, words) == 1 &&
        sameSample(atBoundary[0], first, 1) && !atBoundary[1].visable &&
        sameSample(atBoundary[2], first, 5) &&
        sameRuntime(beforeSecondRead[0], atBoundary[0]) &&
        sameRuntime(beforeSecondRead[2], atBoundary[2]) &&
        sameSample(sen[1], second, 2) && sameRuntime(sen[1], beforeSecondRead[1]) &&
        sen[0].counter == 2 && sen[2].counter == 2 && sen[2].sample == first &&
        sen[2].timeSample == sen[0].timeSample &&
        sen[2].timeTick == sen[2].timeSample + 5000 && !sen[3].visable &&
        !ioUnderSettings && deReleasedOnSamePin(20);
}

bool modbusAddressGuards(bool transportEnabled) {
    setupModbus(20, transportEnabled);
    config.sensor[1].enable = false;
    config.modbus_address = 0;
    events.clear();
    initModbus();
    bool ok = count("mb.begin", 2, 0) == int(transportEnabled) && count("mb.read") == 0;
    for (const uint8_t port : {PORT_M701, PORT_M702, PORT_PZEM, PORT_MODBUS_16, PORT_MODBUS_32}) {
        const bool packed = port == PORT_MODBUS_16 || port == PORT_MODBUS_32;
        const uint16_t invalid[] = {0, uint16_t(packed ? 999 : 261)};
        for (const uint16_t address : invalid) {
            setupRow(0, port, address, 1);
            events.clear();
            const unsigned attempts = fw::bus::modbusLeaseAttempts;
            ok &= !sampleRow(0) && events.empty() && !sen[0].visable &&
                fw::bus::modbusLeaseAttempts == attempts && sen[0].timeTick == millis() + 30000 &&
                !fw::bus::modbusActive && !modbus.pre && !modbus.post;
        }
    }
    return ok;
}

bool modbusQueryBoundaries() {
    setupModbus(-1);
    config.sensor[1].enable = false;
    bool ok = true;
    for (const uint8_t port : {PORT_M701, PORT_M702, PORT_PZEM, PORT_MODBUS_16, PORT_MODBUS_32}) {
        const bool packed = port == PORT_MODBUS_16 || port == PORT_MODBUS_32;
        const uint16_t addresses[] = {uint16_t(packed ? 1000 : 248), uint16_t(packed ? 1999 : 255),
                                      uint16_t(packed ? 65535 : 1)};
        const uint16_t types[] = {SENSOR_CO2, SENSOR_TVOC, SENSOR_VOLTAGE};
        const uint16_t type = port == PORT_M701 ? types[0] : port == PORT_M702 ? types[1] : types[2];
        for (const uint16_t address : addresses) {
            setupRow(0, port, address, 1);
            config.sensor[0].type = type;
            const uint16_t reg = packed ? address % 1000 : port == PORT_M701 ? 2 : port == PORT_M702 ? 6 : 0;
            const uint16_t slave = packed ? address / 1000 : address;
            const unsigned length = port == PORT_M701 ? 7 : port == PORT_M702 ? 5 :
                                    port == PORT_PZEM ? 9 : port == PORT_MODBUS_32 ? 2 : 1;
            events.clear();
            ok &= sampleRow(0) && sen[0].visable &&
                count("mb.begin", 2, slave) == 1 && count("mb.read", slave, reg) == 1 &&
                count("mb.length", slave, length) == 1 && count("write") == 0;
        }
    }
    return ok;
}

bool modbusSourceEdit() {
    setupModbus();
    config.sensor[2] = config.sensor[1];
    config.sensor[2].address = 6;
    io_hook = [](const char *point, int slave) {
        if (mutated || std::strcmp(point, "mb.flush") || slave != 5) return;
        fw::settings::Edit edit;
        mutated = true;
        if (!edit) return;
        mutationSucceeded = true;
        config.sensor[1].address = 6;
        config.sensor[2].address = 5;
    };
    bool ok = sampleRow(0) && mutationSucceeded && sameSample(sen[0], 100, 1) &&
        sameSample(sen[1], 101, 2) && !sen[2].visable;
    ok &= sampleRow(2) && sen[0].counter == 2 && sameSample(sen[2], 101, 2) && !sen[1].visable;
    const auto first = sen[0];
    const auto third = sen[2];
    ok &= sampleRow(1) && sameSample(sen[1], 201, 2) &&
        sameRuntime(first, sen[0]) && sameRuntime(third, sen[2]) &&
        count("mb.read", 5, 6) == 2 && count("mb.read", 6, 6) == 1 &&
        !ioUnderSettings && deReleasedOnSamePin(20);
    return ok;
}

bool modbusResponseValues() {
    setupModbus(-1);
    constexpr uint16_t response[] = {65535, 2, 0x8001, 65535, 3, 65535, 5, 237, 98};
    modbus.responseWords = response;
    static std::vector<int> bufferReads;
    io_hook = [](const char *point, int index) {
        if (std::strcmp(point, "mb.buffer") == 0)
            bufferReads.push_back(index);
    };
    bool ok = true;
    const struct {
        uint8_t port;
        std::vector<uint16_t> types;
        std::vector<double> samples;
        std::vector<int> indices;
    } cases[] = {
        {PORT_M701, {SENSOR_CO2, SENSOR_CH2O, SENSOR_TVOC, SENSOR_PM25, SENSOR_PM100,
                     SENSOR_TEMPERATURE, SENSOR_HUMIDITY},
                    {65535, 2, 32769, 65535, 3, -1, 5}, {0, 1, 2, 3, 4, 5, 6}},
        {PORT_M702, {SENSOR_TVOC, SENSOR_PM25, SENSOR_PM100, SENSOR_TEMPERATURE, SENSOR_HUMIDITY},
                    {65535, 2, 32769, -0.1, 0.3}, {0, 1, 2, 3, 4}},
        {PORT_PZEM, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER, SENSOR_ENERGY, SENSOR_FREQ, SENSOR_PF},
                    {65535.0 * 0.1F, 2147549186.0 * 0.001F, 262143.0 * 0.1F, 393215,
                     237.0 * 0.1F, 98.0 * 0.01F}, {0, 2, 1, 4, 3, 6, 5, 7, 8}},
        {PORT_MODBUS_16, {SENSOR_NONE}, {65535}, {0}},
        {PORT_MODBUS_32, {SENSOR_NONE}, {4294901762.0}, {0, 1}},
    };
    for (const auto &test : cases) {
        for (auto &row : config.sensor)
            row.enable = false;
        for (unsigned i = 0; i < test.types.size(); ++i) {
            const uint16_t addr = test.port == PORT_MODBUS_16 || test.port == PORT_MODBUS_32 ? 1000 : 5;
            setupRow(i, test.port, addr, i + 1);
            config.sensor[i].type = test.types[i];
        }
        bufferReads.clear();
        ok &= sampleRow(0) && bufferReads == test.indices;
        for (unsigned i = 0; i < test.types.size(); ++i)
            ok &= sen[i].visable && sen[i].sample == test.samples[i];
    }
    modbus.responseWords = nullptr;
    return ok;
}

bool modbusGroupRetry() {
    setupModbus();
    static unsigned reads;
    io_hook = [](const char *point, int slave) {
        if (std::strcmp(point, "mb.response") != 0 || slave != 5) return;
        modbus.result = reads++ == 0 ? 0xe2 : ModbusMaster::ku8MBSuccess;
        if (reads == 2) {
            std::copy(sen, sen + SENSOR_NUMBER, atBoundary);
            boundaryCaptured = true;
        }
    };
    const bool stopped = workerFor(11800);
    showBoundary();
    return stopped && boundaryCaptured && reads == 2 &&
        !atBoundary[0].visable && !atBoundary[1].visable &&
        atBoundary[0].timeTick == 41200 && atBoundary[1].timeTick == 11100 &&
        sameSample(sen[0], 100, 1) && sameSample(sen[1], 101, 2) &&
        count("mb.read", 5, 6) == 2 && count("write", 20, 1) == 2 &&
        deReleasedOnSamePin(20);
}

// What the modules at the slave addresses answer to a read function.
uint8_t pzemAnswer(int slave, int function) {
    switch (slave) {
    case 5: return function == 4 ? ModbusMaster::ku8MBSuccess : ModbusMaster::ku8MBIllegalDataAddress;
    case 6: return function == 3 ? ModbusMaster::ku8MBSuccess : ModbusMaster::ku8MBIllegalFunction;
    case 7: return function == 3 ? ModbusMaster::ku8MBSuccess : ModbusMaster::ku8MBIllegalDataAddress;
    case 8: return ModbusMaster::ku8MBIllegalFunction;
    case 9: return 4; // Another exception: the function is not the reason.
    default: return ModbusMaster::ku8MBResponseTimedOut;
    }
}

bool modbusPzemFunction() {
    setupModbus();
    config.sensor[1].enable = false;
    config.sensor[0].type = SENSOR_VOLTAGE;
    modbus.answer = pzemAnswer;
    bool ok = true;
    // Reads of one row: whether it succeeds, and the functions that are sent.
    const auto reads = [&](uint8_t port, uint16_t slave, bool success, std::vector<int> functions) {
        config.sensor[0].port = port;
        config.sensor[0].address = slave;
        events.clear();
        ok &= sampleRow(0) == success && !fw::bus::modbusActive && !modbus.pre && !modbus.post;
        std::vector<int> sent;
        int de = 0;
        for (const Event &event : events) {
            if (!std::strcmp(event.kind, "mb.function")) sent.push_back(event.value);
            if (!std::strcmp(event.kind, "write") && event.bus == 20) {
                ok &= !(event.value && de); // Released before the next request.
                de = event.value;
            }
        }
        ok &= sent == functions && de == 0 && count("write", 20, 1) == functions.size() &&
              count("mb.length", slave, 9) == functions.size();
        if (!ok) std::printf("PZEM slave %d\n", slave);
    };
    reads(PORT_PZEM, 5, true, {4});
    reads(PORT_PZEM, 6, true, {4, 3});
    reads(PORT_PZEM, 7, true, {4, 3});
    // Each slave keeps its own function.
    reads(PORT_PZEM, 6, true, {3});
    reads(PORT_PZEM, 5, true, {4});
    reads(PORT_PZEM, 7, true, {3});
    // Neither works: one request each. No answer at all: one repeat, and not the other function.
    reads(PORT_PZEM, 8, false, {4, 3});
    reads(PORT_PZEM, 8, false, {4, 3});
    reads(PORT_PZEM, 9, false, {4});
    reads(PORT_PZEM, 10, false, {4, 4});
    // Another module at a known address.
    modbus.answer = [](int, int function) { return pzemAnswer(5, function); };
    reads(PORT_PZEM, 6, true, {3, 4});
    reads(PORT_PZEM, 6, true, {4});
    modbus.answer = [](int, int function) { return pzemAnswer(6, function); };
    for (const uint8_t port : {PORT_M701, PORT_M702, PORT_MODBUS_16, PORT_MODBUS_32}) {
        config.sensor[0].port = port;
        config.sensor[0].address = 5000;
        if (port == PORT_M701 || port == PORT_M702) {
            config.sensor[0].address = 5;
            config.sensor[0].type = SENSOR_TVOC;
        }
        events.clear();
        ok &= sampleRow(0) && count("mb.function") == 1 && count("mb.function", 5, 3) == 1;
        modbus.answer = [](int, int) -> uint8_t { return ModbusMaster::ku8MBIllegalFunction; };
        events.clear();
        ok &= !sampleRow(0) && count("mb.function") == 1;
        modbus.answer = [](int, int function) { return pzemAnswer(6, function); };
    }
    modbus.answer = nullptr;
    return ok;
}

// Only a temperature of a known module is below zero in a register. What a generic register
// means is known to its equation alone.
bool modbusSigned() {
    setupModbus(-1);
    config.sensor[1].enable = false;
    const uint16_t words[] = {0xffce, 0xffce, 0xffce, 0xffce, 0xffce, 0xffce, 0xffce};
    modbus.responseWords = words;
    bool ok = true;
    const auto reads = [&](uint8_t port, uint16_t type, double value) {
        setupRow(0, port, port == PORT_M701 || port == PORT_M702 ? 5 : 5000, 1);
        config.sensor[0].type = type;
        const bool same = sampleRow(0) && std::fabs(sen[0].sample - value) < 1e-6;
        if (!same) std::printf("port %d type %d: %g\n", port, type, sen[0].sample);
        ok &= same;
    };
    reads(PORT_M701, SENSOR_TEMPERATURE, -50);
    reads(PORT_M702, SENSOR_TEMPERATURE, -5);
    for (const uint16_t type : {SENSOR_TEMPERATURE, SENSOR_SOIL_TEMPERATURE, SENSOR_WATER_TEMPERATURE}) {
        reads(PORT_MODBUS_16, type, 65486);
        reads(PORT_MODBUS_32, type, 0xffceffce);
    }
    reads(PORT_M701, SENSOR_CO2, 65486);
    reads(PORT_M702, SENSOR_HUMIDITY, 6548.6);
    reads(PORT_MODBUS_16, SENSOR_WATER_LEVEL, 65486);
    reads(PORT_MODBUS_32, SENSOR_VOLTAGE, 0xffceffce);
    // A module with 0.01 degrees a step from -400 on uses the upper half.
    const uint16_t offset[] = {42500};
    modbus.responseWords = offset;
    setupRow(0, PORT_MODBUS_16, 5000, 1);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    config.sensor[0].eqns[1] = 0.01f;
    config.sensor[0].eqns[2] = -400;
    ok &= sampleRow(0) && std::fabs(sen[0].sample - 25) < 1e-4;
    modbus.responseWords = nullptr;
    return ok;
}

bool stageRead(int trigger, uint16_t targets, fw::sensor::Ticket &ticket)
{
    now_ms = std::max(now_ms, sen[trigger].timeTick + 1);
    return workerCore.issueRead(trigger, millis(), targets, millis(), ticket);
}

// What a driver may hand over: the unit of the row, and a number.
bool readingBoundary() {
    using namespace fw::sensor;
    setupRow(0, PORT_BME280_I2C0, 0x76, 5);
    setupRow(1, PORT_BME280_I2C0, 0x76, 5);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    config.sensor[1].type = SENSOR_PRESSURE;
    config.sensor[1].eqns[0] = 1e30f;
    initialize(true);
    bool ok = sampleRow(0) && sen[0].visable && sen[1].visable;
    const SensorData before[] = {sen[0], sen[1]};
    const auto offer = [&](int row, bool accepted, auto give) {
        Ticket ticket;
        ok &= stageRead(row, 3, ticket);
        const Reading reading(activeInputs, workerCore, ticket);
        ok &= give(reading) == accepted;
        // The driver may report success, since the transfer was right.
        ok &= finishMeasurement(ticket, 5, true);
        ok &= accepted ? sen[row].timeTick == millis() + 5000
                       : sen[row].timeTick == millis() + 30000 && sen[row].sample == before[row].sample &&
                             sen[row].timeSample == before[row].timeSample;
        if (!ok) std::printf("row %d accepted %d\n", row, accepted);
    };
    for (const double value : {double(NAN), double(INFINITY), -double(INFINITY)}) {
        offer(0, false, [&](const Reading &reading) { return reading.publish(0, Measured::celsius(value)); });
        offer(0, false, [&](const Reading &reading) { return reading.publishRaw(0, value); });
    }
    offer(1, false, [](const Reading &reading) { return reading.publish(1, Measured::pascal(1e300)); }); // Too large after the equation.
    offer(0, false, [](const Reading &reading) { return reading.publish(0, Measured::pascal(101325)); });
    offer(0, false, [](const Reading &reading) { return reading.publish(0, Measured::volt(3)); });
    offer(0, true, [](const Reading &reading) { return reading.publish(0, Measured::celsius(-7.5)); });
    ok &= sen[0].sample == -7.5;
    // A failed register burst must not replace the last good sample.
    addressedMock.bmeBurstOk = false;
    sampleRow(0);
    ok &= sen[0].sample == -7.5 && sen[0].timeTick == millis() + 30000;
    addressedMock.bmeBurstOk = true;
    ok &= sampleRow(0) && sen[0].sample == 25;
    // Every temperature is one, wherever it is measured.
    for (const uint16_t type : {SENSOR_SOIL_TEMPERATURE, SENSOR_WATER_TEMPERATURE})
        ok &= quantityOf(type).unit == Measured::celsius(0).unit();
    return ok;
}

// The chip counts parts, and the row has a mass.
bool ccsTvoc() {
    setupRow(0, PORT_CCS811_I2C0, 0x5a, 5);
    config.sensor[0].type = SENSOR_TVOC;
    initialize(true);
    addressedMock.tvoc = 1000;
    bool ok = sampleRow(0) && sen[0].sample == 4500;
    addressedMock.tvoc = 0;
    return ok && sampleRow(0) && sen[0].sample == 0;
}

bool modbusUnsupportedTrigger() {
    setupModbus();
    config.sensor[0].type = SENSOR_NONE;
    const bool stopped = workerFor(11800);
    return stopped && !sen[0].visable && sen[0].timeTick == 12200 &&
        sameSample(sen[1], 101, 2) && count("mb.read", 5, 6) == 1;
}

bool modbusGenericTargets() {
    setupModbus(-1);
    bool ok = true;
    for (const uint8_t port : {PORT_MODBUS_16, PORT_MODBUS_32}) {
        setupRow(0, port, 1999, 1);
        setupRow(1, port, 1999, 5);
        const double expected = port == PORT_MODBUS_16 ? 100 : 6553701;
        events.clear();
        ok &= sampleRow(0) && sameSample(sen[0], expected, 1) && !sen[1].visable;
        const SensorData first = sen[0];
        ok &= sampleRow(1) && sameSample(sen[1], expected, 5) && sameRuntime(sen[0], first) &&
            count("mb.read", 1, 999) == 2;
    }
    return ok;
}

struct AddressedFamily {
    uint8_t port[2];
    int address;
    uint16_t type;
    int value;
    const char *begin;
    const char *read;
    const char *unready;
};

static constexpr AddressedFamily addressedFamilies[] = {
    {{PORT_BME280_I2C0, PORT_BME280_I2C1}, 0x76, SENSOR_TEMPERATURE, 25,
     "bme.begin", "bme.read", "bme.unready"},
    {{PORT_BMP280_I2C0, PORT_BMP280_I2C1}, 0x76, SENSOR_TEMPERATURE, 20,
     "bmp.begin", "bmp.read", "bmp.unready"},
    {{PORT_CCS811_I2C0, PORT_CCS811_I2C1}, 0x5a, SENSOR_CO2, 420,
     "ccs.begin", "ccs.read", "ccs.unready"},
};

void setupAddressed(int row, const AddressedFamily &family, int bus = 0, int offset = 0)
{
    setupRow(row, family.port[bus], family.address + offset, 1);
    config.sensor[row].type = family.type;
}

bool releaseAddressedRows()
{
    for (auto &row : config.sensor)
        row.enable = false;
    return loadInputs() && addressedMock.live == 0;
}

bool addressedRetryTest()
{
    addressedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 3; ++f) {
        const auto &family = addressedFamilies[f];
        events.clear();
        setupAddressed(0, family);
        lock0.available = false;
        initialize(true);
        ok &= addressedMock.live == 0 && count(family.begin) == 0;
        ok &= !sampleRow(0) && !sen[0].visable && addressedMock.live == 0;
        lock0.available = true;
        addressedMock.failAllocation = true;
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 0 &&
              addressedMock.live == 0;
        addressedMock.failAllocation = false;
        addressedMock.beginSucceeds = false;
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 1 &&
              count(family.read) == 0 && addressedMock.live == 1;
        lock0.available = false;
        ok &= !sampleRow(0) && count(family.begin) == 1;
        lock0.available = true;
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 2 &&
              addressedMock.allocations[f] == 1 && addressedMock.releases[f] == 0;

        addressedMock.beginSucceeds = true;
        events.clear();
        ok &= sampleRow(0) && sen[0].visable && sen[0].sample == family.value &&
              count(family.begin, 0, family.address) == 1 &&
              count(family.read, 0, family.address) == 1 && count(family.unready) == 0 &&
              unlocked(family.begin) == 0 && unlocked(family.read) == 0 &&
              count("take", 0, 500) == 1 && count("give", 0) == 1;
        if (f == 2)
            ok &= count("ccs.offset", 0, 0) == 1 && unlocked("ccs.offset") == 0;
        ok &= sampleRow(0) && count(family.begin) == 1 && count(family.read) == 2 &&
              addressedMock.allocations[f] == 1;
        ok &= releaseAddressedRows() && addressedMock.releases[f] == 1;
    }
    return ok && !addressedMock.allocationsWithoutLease && !addressedMock.releasesUnderLease;
}

bool addressedInitOutcomeTest()
{
    using namespace fw::sensor;
    SensorInputs inputs{};
    inputs.i2c_enable = true;
    inputs.i2c_sda_pin = 5;
    inputs.i2c_sck_pin = 6;
    bool ok = true;
    for (int f = 0; f < 3; ++f) {
        const auto &family = addressedFamilies[f];
        events.clear();
        setupAddressed(0, family);
        inputs.sensor[0] = config.sensor[0];
        lock0.available = false;
        ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Attempted;
        lock0.available = true;
        addressedMock.failAllocation = true;
        ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Attempted &&
              count(family.begin) == 0 && addressedMock.live == 0;
        addressedMock.failAllocation = false;
        addressedMock.beginSucceeds = false;
        ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Failed &&
              count(family.begin, 0, family.address) == 1 && addressedMock.live == 1;
        addressedMock.beginSucceeds = true;
        ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Succeeded &&
              initializeI2cSensor(inputs, 0) == InitOutcome::Succeeded &&
              count(family.begin, 0, family.address) == 2 &&
              addressedMock.allocations[f] == 1;
        inputs.sensor[0].enable = false;
        syncI2cInputs(inputs);
        ok &= addressedMock.live == 0 && addressedMock.releases[f] == 1;
    }
    return ok && !addressedMock.allocationsWithoutLease && !addressedMock.releasesUnderLease;
}

bool addressedGenerationTest()
{
    addressedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 3; ++f) {
        const auto &family = addressedFamilies[f];
        events.clear();
        setupAddressed(0, family);
        setupAddressed(1, family, 0, 1);
#if SOC_I2C_NUM > 1
        setupAddressed(2, family, 1);
        setupAddressed(3, family, 1, 1);
#endif
        initialize(true);
        ok &= sampleRow(0) && sen[0].sample == family.value &&
              !sen[1].visable && count(family.read, 0, family.address + 1) == 0;
        ok &= sampleRow(1) && sen[1].sample == family.value + 1;
#if SOC_I2C_NUM > 1
        ok &= sampleRow(2) && sen[2].sample == family.value + 10;
        ok &= sampleRow(3) && sen[3].sample == family.value + 11;
        ++fw::bus::owners[1].generation;
        ok &= sampleRow(0) && count(family.begin, 0, family.address) == 1;
        ok &= sampleRow(2) && count(family.begin, 1, family.address) == 2 &&
              count(family.begin, 1, family.address + 1) == 1;
        ok &= sampleRow(3) && count(family.begin, 1, family.address + 1) == 2;
#endif
        ++fw::bus::owners[0].generation;
        addressedMock.beginSucceeds = false;
        const auto before = sen[0].timeSample;
        ok &= !sampleRow(0) && sen[0].timeSample == before && count(family.unready) == 0;
        addressedMock.beginSucceeds = true;
        ok &= sampleRow(0) && sen[0].sample == family.value &&
              count(family.begin, 0, family.address) == 3 &&
              count(family.begin, 0, family.address + 1) == 1;
        ok &= sampleRow(1) && count(family.begin, 0, family.address + 1) == 2;
#if SOC_I2C_NUM > 1
        ok &= sampleRow(2) && count(family.begin, 1, family.address) == 2;
#endif
        ok &= addressedMock.allocations[f] == 2 * SOC_I2C_NUM &&
              addressedMock.releases[f] == 0 && count(family.unready) == 0 &&
              unlocked(family.read) == 0 && unlocked(family.begin) == 0;
        ok &= releaseAddressedRows();
    }
    return ok && !addressedMock.allocationsWithoutLease && !addressedMock.releasesUnderLease;
}

bool addressedLifetimeTest()
{
    addressedMock.distinctValues = true;
    bool ok = true;
    // Ten distinct keys mixed across driver families. Rotate all rows without
    // changing the set of physical devices or reallocating their wrappers.
    for (int i = 0; i < SENSOR_NUMBER; ++i)
        setupAddressed(i, addressedFamilies[i % 3], 0, -(i / 3));
    initialize(true);
    ok &= addressedMock.live == SENSOR_NUMBER;
    std::rotate(config.sensor, config.sensor + 3, config.sensor + SENSOR_NUMBER);
    ok &= loadInputs() && addressedMock.live == SENSOR_NUMBER;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
        ok &= sampleRow(i);
    int totalAllocations = 0;
    for (int n : addressedMock.allocations) totalAllocations += n;
    ok &= totalAllocations == SENSOR_NUMBER;

    // Replace all keys repeatedly while the table is full.
    for (int cycle = 1; cycle <= 20; ++cycle) {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            setupAddressed(i, addressedFamilies[i % 3], 0, -(i / 3) - 4 * (cycle % 3));
        ok &= loadInputs() && addressedMock.live == 0;
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            ok &= sampleRow(i);
        ok &= addressedMock.live == SENSOR_NUMBER && addressedMock.peak == SENSOR_NUMBER;
    }
    totalAllocations = 0;
    int totalReleases = 0;
    for (int n : addressedMock.allocations) totalAllocations += n;
    for (int n : addressedMock.releases) totalReleases += n;
    ok &= totalAllocations == 21 * SENSOR_NUMBER && totalReleases == 20 * SENSOR_NUMBER;
    const int beforeDuplicate = addressedMock.live;
    config.sensor[1] = config.sensor[0];
    ok &= loadInputs() && addressedMock.live == beforeDuplicate - 1;
    config.sensor[0].enable = false;
    ok &= loadInputs() && addressedMock.live == beforeDuplicate - 1 && sampleRow(1);
    config.sensor[1].enable = false;
    ok &= loadInputs() && addressedMock.live == beforeDuplicate - 2;

    config.i2c_enable = false;
    ok &= loadInputs() && addressedMock.live == 0;
    events.clear();
    ok &= !sampleRow(2) && count("take") == 0 && addressedMock.live == 0;
    config.i2c_enable = true;
    ok &= sampleRow(2) && addressedMock.live == 1;
    ok &= releaseAddressedRows();
    for (int f = 0; f < 3; ++f)
        ok &= addressedMock.allocations[f] == addressedMock.releases[f];
    return ok && !addressedMock.allocationsWithoutLease && !addressedMock.releasesUnderLease &&
           !ioUnderSettings && count("wire.begin") == 0;
}

bool addressedGuardsTest()
{
    addressedMock.distinctValues = true;
    bool ok = true;
    for (const auto &family : addressedFamilies) {
        events.clear();
        for (int address : {0, 7, 0x78, 0x176, 0xffff}) {
            setupAddressed(0, family);
            config.sensor[0].address = address;
            initialize(true);
            ok &= !sampleRow(0) && !sen[0].visable && addressedMock.live == 0;
        }
        setupAddressed(0, family);
        config.i2c_sda_pin = 7;
        initialize(true);
        ok &= !sampleRow(0) && addressedMock.live == 0;
        config.i2c_sda_pin = 5;
        fw::bus::owners[0].ready = false;
        ok &= !sampleRow(0) && addressedMock.live == 0;
        fw::bus::owners[0].ready = true;
        testMutex0 = nullptr;
        ok &= !sampleRow(0) && addressedMock.live == 0;
        testMutex0 = &lock0;
#if SOC_I2C_NUM == 1
        setupAddressed(0, family, 1);
        ok &= !sampleRow(0) && addressedMock.live == 0;
        setupAddressed(0, family);
#endif
        ok &= count(family.begin) == 0 && count(family.read) == 0;
        ok &= sampleRow(0) && count(family.begin, 0, family.address) == 1 &&
              count(family.read, 0, family.address) == 1;
        ok &= releaseAddressedRows();
    }
    return ok && !addressedMock.allocationsWithoutLease && !addressedMock.releasesUnderLease;
}

bool addressedCaptureTest(bool reload)
{
    static bool reloadSettings = reload;
    addressedMock.distinctValues = true;
    setupAddressed(0, addressedFamilies[0]);
    addressedMock.beginSucceeds = false;
    initialize(true);
    bool ok = !sen[0].visable && addressedMock.live == 1;
    addressedMock.beginSucceeds = true;
    events.clear();
    io_hook = [](const char *point, int address) {
        if (mutated || std::strcmp(point, "bme.begin") || address != 0x76)
            return;
        mutated = true;
        if (reloadSettings) {
            reloadConfig = config;
            reloadConfig.sensor[0].address = 0x77;
            mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
        } else {
            fw::settings::Edit edit;
            if (!edit) return;
            config.sensor[0].address = 0x77;
            fw::sensor::requestReset();
            mutationSucceeded = edit.save();
        }
    };
    ok &= sampleRow(0) && mutationSucceeded && sen[0].sample == 25 &&
          count("bme.read", 0, 0x76) == 1 && count("bme.read", 0, 0x77) == 0 &&
          addressedMock.live == 1 && addressedMock.releases[0] == 0 &&
          count("take", 0, 500) == 1;
    events.clear();
    io_hook = nullptr;
    {
        fw::settings::Edit writer;
        ok &= bool(writer);
        simulatedExternalWriter = true;
        ok &= !sampleRow(0) && events.empty() && addressedMock.releases[0] == 0;
        simulatedExternalWriter = false;
    }
    ok &= sampleRow(0) && sen[0].sample == 26 && count("bme.begin", 0, 0x77) == 1 &&
          count("bme.read", 0, 0x77) == 1 && count("bme.read", 0, 0x76) == 0 &&
          addressedMock.releases[0] == 1 && addressedMock.allocations[0] == 2;
    // A full reset for an unchanged key must retain a ready driver.
    initialize(true);
    ok &= sampleRow(0) && count("bme.begin", 0, 0x77) == 1 &&
          addressedMock.allocations[0] == 2;
    return ok && releaseAddressedRows() && !ioUnderSettings &&
           !addressedMock.releasesUnderLease;
}

bool addressedWakeTest(bool recreate, bool post)
{
    static bool postOnWake = post;
    addressedMock.distinctValues = true;
    setupAddressed(0, addressedFamilies[0]);
    setupAddressed(1, addressedFamilies[1], 0, 1);
    setupAddressed(2, addressedFamilies[2]);
    bool ok = true;
    if (recreate) {
        ok &= workerFor(11800) && addressedMock.live == 3;
        sensorInvalidate();
        ok &= workerFor(11800);
    } else {
        delay_hook = [] {
            if (millis() >= 10800 && !mutationSucceeded) mutationSucceeded = fw::sensor::requestPark();
            if (millis() >= 11500 && fw::sensor::parked()) {
                sensorInvalidate();
                if (postOnWake) fw::sensor::requestReset();
                fw::sensor::wake();
            }
        };
        ok &= workerFor(post ? 21800 : 11800) && mutationSucceeded;
    }
    for (int f = 0; f < 3; ++f) {
        const auto &family = addressedFamilies[f];
        ok &= count(family.begin, 0, family.address + (f == 1)) == 2 &&
              count(family.read, 0) == (recreate ? 2 : 1) &&
              sen[f].visable && addressedMock.allocations[f] == 1 &&
              addressedMock.releases[f] == 0 && count(family.unready) == 0;
    }
    return ok && !ioUnderSettings && addressedMock.live == 3;
}

bool ccsRecoveryTest()
{
    addressedMock.distinctValues = true;
    setupAddressed(0, addressedFamilies[2]);
#if SOC_I2C_NUM > 1
    setupAddressed(1, addressedFamilies[2], 1);
#endif
    initialize(true);
#if SOC_I2C_NUM > 1
    ccsError = true;
    bool ok = !sampleRow(1) && count("ccs.begin", 1) == 1 && !sen[1].visable && !ccsError;
    ok &= sampleRow(1) && sen[1].visable && count("ccs.begin", 1) == 1;
#else
    bool ok = true;
#endif
    ccsError = true;
    addressedMock.beginSucceeds = false;
    ok &= !sampleRow(0) && count("ccs.begin", 0) == 2 && !sen[0].visable &&
          count("ccs.offset", 0) == 1 && count("ccs.read", 0) == 0;
    addressedMock.beginSucceeds = true;
    ok &= sampleRow(0) && sen[0].sample == 420 && count("ccs.begin", 0) == 3 &&
          count("ccs.offset", 0) == 2 && count("ccs.unready") == 0;
    ccsError = true;
    ok &= !sampleRow(0) && count("ccs.offset", 0) == 3 && count("ccs.begin", 0) == 4;
    ok &= sampleRow(0) && count("ccs.begin", 0) == 4 && count("ccs.read", 0) == 2;
    // A mode mismatch must leave the slot eligible for another begin.
    ++fw::bus::owners[0].generation;
    const auto previous = sen[0].timeSample;
    addressedMock.ccsMode = 0;
    ok &= !sampleRow(0) && count("ccs.begin", 0) == 5 && count("ccs.read", 0) == 2 &&
          sen[0].timeSample == previous;
    addressedMock.ccsMode = 0x10;
    ok &= sampleRow(0) && count("ccs.begin", 0) == 6 && count("ccs.read", 0) == 3;
    return ok && addressedMock.allocations[2] == SOC_I2C_NUM && releaseAddressedRows() &&
           !unlocked("ccs.offset") && !unlocked("ccs.read") && !unlocked("ccs.begin");
}

struct FixedFamily {
    uint8_t port[2];
    uint16_t type;
    double value;
    const char *begin;
    const char *read;
};

static constexpr FixedFamily fixedFamilies[] = {
    {{PORT_SI7021_I2C0, PORT_SI7021_I2C1}, SENSOR_TEMPERATURE, 25, "si.begin", "si.read"},
    {{PORT_INA219_I2C0, PORT_INA219_I2C1}, SENSOR_VOLTAGE, 4, "ina.begin", "ina.read"},
};

void setupFixedRow(int row, int family, int bus = 0)
{
    setupRow(row, fixedFamilies[family].port[bus], 0xffff, 1);
    config.sensor[row].type = fixedFamilies[family].type;
    config.sensor[row].averagerate = 3600;
}

bool fixedTraceClean()
{
    return !ioUnderSettings && !fixedMock.allocationsWithoutLease && !fixedMock.releases &&
           !unlocked("si.begin") && !unlocked("si.read") &&
           !unlocked("ina.begin") && !unlocked("ina.read") && !unlocked("ina.calibrate") &&
           !count("si.unready") && !count("ina.unready") && !count("wire.begin");
}

bool fixedRetryTest()
{
    fixedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        bool &begin = f == 0 ? fixedMock.siBegin[0] : fixedMock.inaBegin[0];
        events.clear();
        setupFixedRow(0, f);
        lock0.available = false;
        initialize(true);
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 0 &&
              fixedMock.allocations[f][0] == 0;
        lock0.available = true;
        fixedMock.failAllocation = true;
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 0 &&
              fixedMock.allocations[f][0] == 0;
        fixedMock.failAllocation = false;
        begin = false;
        ok &= !sampleRow(0) && !sen[0].visable && count(family.begin) == 1 &&
              count(family.read) == 0 && fixedMock.allocations[f][0] == 1;
        ok &= !sampleRow(0) && sen[0].timeTick == millis() + 30000 && count(family.begin) == 2 &&
              count(family.read) == 0;
        begin = true;
        events.clear();
        ok &= sampleRow(0) && sameSample(sen[0], family.value, 1) &&
              count(family.begin, 0) == 1 && count(family.read, 0) == 1 &&
              count("take", 0, 500) == 1 && count("give", 0) == 1 &&
              fixedMock.allocations[f][0] == 1;
        ok &= sampleRow(0) && count(family.begin) == 1 && count(family.read) == 2;
        config.sensor[0].enable = false;
        ok &= loadInputs() && fixedTraceClean();
    }
    return ok;
}

bool fixedInitialFailureTest()
{
    fixedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        bool &begin = f == 0 ? fixedMock.siBegin[0] : fixedMock.inaBegin[0];
        events.clear();
        setupFixedRow(0, f);
        begin = false;
        initialize(true);
        ok &= count(family.begin, 0) == 1 && fixedMock.allocations[f][0] == 1 &&
              !sen[0].visable;
        ok &= !sampleRow(0) && count(family.begin, 0) == 2 && count(family.read) == 0 &&
              sen[0].timeTick == millis() + 30000;
        begin = true;
        ok &= sampleRow(0) && sameSample(sen[0], family.value, 1) &&
              count(family.begin, 0) == 3 && count(family.read, 0) == 1 &&
              fixedMock.allocations[f][0] == 1;
        config.sensor[0].enable = false;
        ok &= loadInputs() && fixedTraceClean();
    }
    return ok;
}

bool fixedGuardsTest()
{
    fixedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        events.clear();
        setupFixedRow(0, f);
        config.i2c_enable = false;
        initialize(true);
        ok &= !sampleRow(0) && count("take") == 0;
        config.i2c_enable = true;
        config.i2c_sda_pin = 7;
        ok &= !sampleRow(0);
        config.i2c_sda_pin = 5;
        fw::bus::owners[0].ready = false;
        ok &= !sampleRow(0);
        fw::bus::owners[0].ready = true;
        testMutex0 = nullptr;
        ok &= !sampleRow(0);
        testMutex0 = &lock0;
        fw::bus::owners[0].generation = 0;
        ok &= !sampleRow(0);
        fw::bus::owners[0].generation = 1;
#if SOC_I2C_NUM == 1
        setupFixedRow(0, f, 1);
        ok &= !sampleRow(0) && fixedMock.allocations[f][1] == 0;
        setupFixedRow(0, f);
#endif
        ok &= count(family.begin) == 0 && count(family.read) == 0 &&
              fixedMock.allocations[f][0] == 0 && !sen[0].visable;
        ok &= sampleRow(0) && count(family.begin, 0) == 1 &&
              fixedMock.allocations[f][0] == 1;
        config.i2c_enable = false;
        events.clear();
        ok &= loadInputs() && events.empty() && !sampleRow(0) && count(family.read) == 0;
        config.i2c_enable = true;
        ok &= sampleRow(0) && sen[0].sample == family.value && count(family.begin, 0) == 1 &&
              fixedMock.allocations[f][0] == 1;
        config.sensor[0].enable = false;
        ok &= loadInputs() && fixedTraceClean();
    }
    return ok;
}

bool fixedInitStatusTest()
{
    using namespace fw::sensor;
    setupFixedRow(0, 1);
    SensorInputs inputs{};
    inputs.i2c_enable = true;
    inputs.i2c_sda_pin = 5;
    inputs.i2c_sck_pin = 6;
    inputs.sensor[0] = config.sensor[0];
    fixedMock.distinctValues = true;
    fixedMock.inaBeginStatus[0] = false;
    bool ok = initializeI2cSensor(inputs, 0) == InitOutcome::Failed &&
              count("ina.begin", 0) == 1 && count("ina.calibrate") == 0;
    fixedMock.inaBeginStatus[0] = true;
    fixedMock.inaCalibrationStatus[0] = false;
    ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Failed &&
          count("ina.begin", 0) == 2 && count("ina.calibrate", 0) == 1;
    fixedMock.inaCalibrationStatus[0] = true;
    ok &= initializeI2cSensor(inputs, 0) == InitOutcome::Succeeded &&
          initializeI2cSensor(inputs, 0) == InitOutcome::Succeeded &&
          count("ina.begin", 0) == 3 && count("ina.calibrate", 0) == 2 &&
          fixedMock.allocations[1][0] == 1;
    return ok && fixedTraceClean();
}

bool fixedGenerationTest()
{
    fixedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        bool &begin = f == 0 ? fixedMock.siBegin[0] : fixedMock.inaBegin[0];
        events.clear();
        setupFixedRow(0, f);
#if SOC_I2C_NUM > 1
        setupFixedRow(1, f, 1);
#endif
        initialize(true);
        ok &= sampleRow(0) && sameSample(sen[0], family.value, 1);
#if SOC_I2C_NUM > 1
        ok &= !sen[1].visable && sampleRow(1) && sameSample(sen[1], family.value + 10, 1);
        ++fw::bus::owners[1].generation;
        ok &= sampleRow(0) && count(family.begin, 0) == 1;
        ok &= sampleRow(1) && count(family.begin, 1) == 2 && fixedMock.allocations[f][1] == 1;
#endif
        ++fw::bus::owners[0].generation;
        begin = false;
        const auto before = sen[0];
        ok &= !sampleRow(0) && count(family.begin, 0) == 2 &&
              sen[0].timeTick == millis() + 30000;
        auto expected = before;
        expected.timeTick = sen[0].timeTick;
        ok &= sameRuntime(sen[0], expected);
        begin = true;
        ok &= sampleRow(0) && sen[0].sample == family.value &&
              count(family.begin, 0) == 3 && fixedMock.allocations[f][0] == 1;
        config.sensor[0].enable = config.sensor[1].enable = false;
        ok &= loadInputs() && fixedTraceClean();
    }
    return ok;
}

bool fixedLifetimeTest()
{
    fixedMock.distinctValues = true;
    // Keep two rows of each family. Row order, units and calibration can
    // change while the physical binding stays live.
    setupFixedRow(0, 0);
    setupFixedRow(1, 0);
    setupFixedRow(2, 1);
    setupFixedRow(3, 1);
    config.sensor[1].type = SENSOR_HUMIDITY;
    config.sensor[3].type = SENSOR_CURRENT;
    initialize(true);
    bool ok = sampleRow(0) && sampleRow(2) && sen[1].sample == 50 && sen[3].sample == 0.1505;
    std::strcpy(config.sensor[1].parm, "Humidity");
    std::strcpy(config.sensor[3].unit, "mA");
    config.sensor[3].eqns[1] = 2;
    config.sensor[0].enable = config.sensor[2].enable = false;
    initialize(true);
    ok &= sampleRow(1) && sampleRow(3) && count("si.begin", 0) == 1 && count("ina.begin", 0) == 1;
    for (int cycle = 0; cycle < 24; ++cycle) {
        int bus = cycle % SOC_I2C_NUM;
        config.sensor[1].enable = config.sensor[3].enable = false;
        events.clear();
        ok &= loadInputs() && events.empty();
        reloadConfig = config;
        reloadConfig.sensor[1].enable = reloadConfig.sensor[3].enable = true;
        reloadConfig.sensor[1].port = fixedFamilies[0].port[bus];
        reloadConfig.sensor[3].port = fixedFamilies[1].port[bus];
        ok &= fw::settings::reload() == fw::settings::ReloadResult::Loaded;
        ok &= loadInputs() && events.empty();
        ok &= sampleRow(1) && sampleRow(3) && count("si.begin", bus) == 1 &&
              count("ina.begin", bus) == 1 && fixedMock.allocations[0][bus] == 1 &&
              fixedMock.allocations[1][bus] == 1 && fixedTraceClean();
    }
    for (int bus = 0; bus < SOC_I2C_NUM; ++bus)
        ok &= fixedMock.allocations[0][bus] == 1 && fixedMock.allocations[1][bus] == 1;
    return ok;
}

bool fixedCaptureTest()
{
    fixedMock.distinctValues = true;
    setupFixedRow(0, 0);
    setupFixedRow(1, 1);
    io_hook = [](const char *point, int bus) {
        if (mutated || std::strcmp(point, "si.begin") || bus != 0) return;
        mutated = true;
        reloadConfig = config;
        reloadConfig.sensor[0].port = PORT_SI7021_I2C1;
        reloadConfig.sensor[1].port = PORT_INA219_I2C1;
        mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
    };
    initialize(true);
    bool ok = mutationSucceeded && count("si.begin", 0) == 1 && count("ina.begin", 0) == 0;
#if SOC_I2C_NUM > 1
    ok &= sampleRow(0) && sampleRow(1) && sen[0].sample == 35 && sen[1].sample == 14 &&
          count("si.begin", 1) == 1 && count("ina.begin", 1) == 1 && count("si.read", 0) == 0;
#else
    ok &= !sampleRow(0) && !sampleRow(1) && count("si.begin", 1) == 0 && count("ina.begin", 1) == 0;
#endif
    setupFixedRow(0, 0);
    setupFixedRow(1, 1);
    ok &= sampleRow(0) && sampleRow(1) && sen[0].sample == 25 && sen[1].sample == 4 &&
          count("si.begin", 0) == 2 && count("ina.begin", 0) == 1 &&
          fixedMock.allocations[0][0] == 1 && fixedMock.allocations[1][0] == 1;
    return ok && fixedTraceClean();
}

bool fixedInaCaptureTest()
{
    fixedMock.distinctValues = true;
    setupFixedRow(0, 1);
    io_hook = [](const char *point, int bus) {
        if (mutated || std::strcmp(point, "ina.begin") || bus != 0) return;
        mutated = true;
        reloadConfig = config;
        reloadConfig.sensor[0].port = PORT_INA219_I2C1;
        mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
    };
    initialize(true);
    bool ok = mutationSucceeded && count("ina.begin", 0) == 1;
#if SOC_I2C_NUM > 1
    ok &= sampleRow(0) && sameSample(sen[0], 14, 1) && count("ina.begin", 1) == 1 &&
          count("ina.read", 0) == 0 && count("ina.read", 1) == 1;
#else
    ok &= !sampleRow(0) && !sen[0].visable && count("ina.begin", 1) == 0;
#endif
    setupFixedRow(0, 1);
    ok &= sampleRow(0) && sen[0].sample == 4 && count("ina.begin", 0) == 2 &&
          count("ina.read", 0) == 1 && fixedMock.allocations[1][0] == 1;
    return ok && fixedTraceClean();
}

bool fixedWakeTest(bool recreate, bool post)
{
    static bool postOnWake = post;
    fixedMock.distinctValues = true;
    setupFixedRow(0, 0);
    setupFixedRow(1, 1);
    bool ok = true;
    if (recreate) {
        ok &= workerFor(11800);
        sensorInvalidate();
        ok &= workerFor(11800);
    } else {
        delay_hook = [] {
            if (millis() == 10800) mutationSucceeded = fw::sensor::requestPark();
            if (millis() == 11500 && fw::sensor::parked()) {
                sensorInvalidate();
                if (postOnWake) fw::sensor::requestReset();
                fw::sensor::wake();
            }
        };
        ok &= workerFor(post ? 21800 : 11800) && mutationSucceeded;
    }
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        ok &= count(family.begin, 0) == 2 && count(family.read, 0) == (recreate ? 2 : 1) &&
              sen[f].visable && fixedMock.allocations[f][0] == 1;
    }
    return ok && fixedTraceClean();
}

bool fixedUnsupportedTriggerTest()
{
    fixedMock.distinctValues = true;
    bool ok = true;
    for (int f = 0; f < 2; ++f) {
        const auto &family = fixedFamilies[f];
        events.clear();
        setupFixedRow(0, f);
        config.sensor[0].type = SENSOR_CO2;
        initialize(true);
        ok &= sampleRow(0) && !sen[0].visable && count(family.read) == 0 &&
              sen[0].timeTick == millis() + 1000;
        setupFixedRow(1, f);
        ok &= sampleRow(0) && !sen[0].visable && sameSample(sen[1], family.value, 1) &&
              count(family.read, 0) == 1 && sen[0].timeTick == millis() + 1000;
        config.sensor[0].enable = config.sensor[1].enable = false;
        ok &= loadInputs() && fixedTraceClean();
    }
    return ok;
}

bool fixedReadRetryTest()
{
    fixedMock.distinctValues = true;
    setupFixedRow(0, 1);
    initialize(true);
    bool ok = sampleRow(0) && sameSample(sen[0], 4, 1);
    fixedMock.inaReadStatus[0][0] = false;
    ok &= !sampleRow(0) && sen[0].timeTick == millis() + 30000 && sen[0].counter == 1 &&
          count("ina.begin", 0) == 1 && count("ina.read", 0) == 2;
    fixedMock.inaReadStatus[0][0] = true;
    events.clear();
    ok &= sampleRow(0) && sen[0].sample == 4 && sen[0].counter == 2 &&
          count("ina.begin", 0) == 1 && count("ina.calibrate", 0) == 1 &&
          count("ina.read", 0) == 1 && count("take", 0, 500) == 1 && count("give", 0) == 1 &&
          fixedMock.allocations[1][0] == 1;
    return ok && fixedTraceClean();
}

bool fixedReadStatusTest()
{
    fixedMock.distinctValues = true;
    setupFixedRow(0, 0);
    setupFixedRow(1, 0);
    setupFixedRow(2, 1);
    setupFixedRow(3, 1);
    setupFixedRow(4, 1);
    config.sensor[1].type = SENSOR_HUMIDITY;
    config.sensor[3].type = SENSOR_CURRENT;
    config.sensor[4].type = SENSOR_POWER;
    initialize(true);
    bool ok = sampleRow(0) && sampleRow(2);
    const auto oldTemperature = sen[0], oldHumidity = sen[1], oldCurrent = sen[3];
    fixedMock.siReadStatus[0][0] = false;
    ok &= !sampleRow(0) && sen[1].counter == 2 && sen[1].sample == 50;
    auto expected = oldTemperature;
    expected.timeTick = millis() + 30000;
    ok &= sameRuntime(sen[0], expected);
    fixedMock.siReadStatus[0][0] = true;
    fixedMock.siReadStatus[0][1] = false;
    const auto secondHumidity = sen[1];
    ok &= sampleRow(0) && sen[0].sample == 25 && count("si.begin") == 1;
    expected = secondHumidity;
    expected.timeTick = millis() + 30000;
    ok &= sameRuntime(sen[1], expected) && oldHumidity.sample == sen[1].sample;

    // Without the shunt there is still a voltage, but neither current nor power.
    fixedMock.inaReadStatus[0][1] = false;
    const auto oldPower = sen[4];
    ok &= !sampleRow(3) && sen[2].sample == 4 && sen[2].counter == 2 && count("ina.begin") == 1;
    expected = oldCurrent;
    expected.timeTick = millis() + 30000;
    ok &= sameRuntime(sen[3], expected);
    expected = oldPower;
    expected.timeTick = millis() + 30000;
    ok &= sameRuntime(sen[4], expected);
    fixedMock.inaReadStatus[0][1] = true;
    ok &= sampleRow(3) && sen[3].sample == 0.1505 && sen[3].counter == 2 &&
          sen[4].sample == 4 * 0.1505 && count("ina.begin") == 2;

    fixedMock.inaReadStatus[0][0] = false;
    const auto oldVoltage = sen[2];
    ok &= !sampleRow(2) && sen[3].counter == 2 && sen[4].counter == 2;
    expected = oldVoltage;
    expected.timeTick = millis() + 30000;
    ok &= sameRuntime(sen[2], expected);
    fixedMock.inaReadStatus[0][0] = true;
    const int reads = count("ina.read");
    fixedMock.inaCalibrationStatus[0] = false;
    ok &= !sampleRow(2) && count("ina.begin") == 3 && count("ina.read") == reads;
    fixedMock.inaCalibrationStatus[0] = true;
    ok &= sampleRow(2) && count("ina.begin") == 4 && count("ina.read") == reads + 2;
    return ok && fixedTraceClean();
}

namespace {

using SnapshotStatus = fw::data::ReadStatus;
using fw::sensor::SensorSnapshot;

uint32_t captureVersion()
{
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return 0;
    return fw::sensor::requestedInputsVersion();
}

SnapshotStatus copyCurrent(SensorSnapshot &snapshot)
{
    return fw::sensor::copyLatest(snapshot, captureVersion());
}

bool snapshotTransaction()
{
    using namespace fw::sensor;
    SensorSnapshot before{}, after{};
    if (captureVersion() != 0 || copyCurrent(before) != SnapshotStatus::Empty)
        return false;
    setupRow(0, PORT_ADC, 4, 1);
    setupRow(1, PORT_ADC, 5, 1);
    config.sensor[0].averagerate = config.sensor[1].averagerate = 1;
    initialize(true);
    bool ok = copyCurrent(before) == SnapshotStatus::Ok && !before.value.visible &&
        !before.value.averaged && before.value.inputsVersion == captureVersion();
    Ticket ticket;
    ok &= stageRead(0, 3, ticket);
    const Reading reading(activeInputs, workerCore, ticket);
    ok &= reading.fail(0) && reading.publishRaw(1, 7);
    ok &= copyCurrent(after) == SnapshotStatus::Ok && after.revision == before.revision &&
        !after.value.visible;
    ok &= finishMeasurement(ticket, 1, false);
    ok &= copyCurrent(after) == SnapshotStatus::Ok && after.revision != before.revision &&
        !after.value.valid(0) && after.value.valid(1) && !after.value.hasAverage(0) &&
        after.value.hasAverage(1) && after.value.rows[1].sample == 7 &&
        after.value.rows[1].average == 7 && after.value.rows[1].sampleSeq == 1 &&
        after.value.rows[1].sampledMs == now_ms &&
        after.value.rows[1].sampledS == now_ms / 1000 &&
        after.value.rows[1].averagedMs == now_ms && after.value.rows[0].sampleSeq == 0;
    before = after;
    ok &= !finishMeasurement(ticket, 1, false);
    ok &= stageRead(1, 2, ticket);
    const Reading failed(activeInputs, workerCore, ticket);
    ok &= failed.fail(1) && finishMeasurement(ticket, 1, false);
    ok &= copyCurrent(after) == SnapshotStatus::Ok && after.revision == before.revision &&
        after.value.rows[1].sampledMs == before.value.rows[1].sampledMs &&
        after.value.rows[1].sampleSeq == before.value.rows[1].sampleSeq;
    ok &= stageRead(0, 1, ticket);
    const Reading next(activeInputs, workerCore, ticket);
    ok &= next.publishRaw(0, 9) && finishMeasurement(ticket, 1, true);
    ok &= copyCurrent(after) == SnapshotStatus::Ok && after.revision != before.revision &&
        after.value.valid(0) && after.value.valid(1) && after.value.rows[0].sampleSeq == 1 &&
        after.value.rows[1].sampleSeq == 1 && after.value.rows[1].sample == 7 &&
        after.value.rows[1].sampledMs == before.value.rows[1].sampledMs;
    return ok;
}

bool snapshotVersions()
{
    using namespace fw::sensor;
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_ADC, 5, 1);
    config.sensor[0].type = SENSOR_RAIN;
    config.sensor[0].averagerate = 1;
    initialize(true);
    Ticket ticket;
    bool ok = stageRead(0, 1, ticket);
    const Reading firstRain(activeInputs, workerCore, ticket);
    ok &= firstRain.publishRaw(0, 6, ReadingMode::Accumulate) && finishMeasurement(ticket, 1, true);
    ok &= sampleRow(1);
    SensorSnapshot initial{}, snapshot{};
    ok &= copyCurrent(initial) == SnapshotStatus::Ok;
    const uint32_t version = captureVersion();
    const auto epoch = initial.value.rows[0].sourceEpoch;
    const auto sequence = initial.value.rows[0].sampleSeq;
    const uint32_t revision = initial.revision;
    {
        fw::settings::Edit edit;
        config.wx_flage ^= 1;
        // A semantic comparison ignores label padding after its terminator.
        config.sensor[0].parm[sizeof(config.sensor[0].parm) - 1] = 'x';
    }
    const auto cleanTakes = publicationTakes;
    ok &= captureVersion() == version && loadInputs() && publicationTakes == cleanTakes;
    ok &= copyCurrent(snapshot) == SnapshotStatus::Ok && snapshot.revision == revision;
    {
        fw::settings::Edit edit;
        std::strcpy(config.sensor[0].parm, "Rain");
        config.sensor[0].samplerate = 3;
    }
    ok &= captureVersion() == 0 && copyCurrent(snapshot) == SnapshotStatus::ConfigChanged &&
        snapshot.revision == revision;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.value.inputsVersion != version && snapshot.value.valid(0) &&
        snapshot.value.rows[0].sampleSeq == sequence && snapshot.value.rows[0].sourceEpoch == epoch &&
        snapshot.value.rows[0].sampledMs == initial.value.rows[0].sampledMs;
    {
        fw::settings::Edit edit;
        config.sensor[0].eqns[1] = 2;
    }
    ok &= captureVersion() == 0 && loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        !snapshot.value.valid(0) && !snapshot.value.hasAverage(0) &&
        snapshot.value.rows[0].sample == 6 && snapshot.value.rows[0].sampleSeq == sequence &&
        snapshot.value.rows[0].sourceEpoch == epoch &&
        snapshot.value.valid(1) && snapshot.value.rows[1].sampleSeq == initial.value.rows[1].sampleSeq;
    ok &= stageRead(0, 1, ticket);
    const Reading recalibrated(activeInputs, workerCore, ticket);
    ok &= recalibrated.publishRaw(0, 2, ReadingMode::Accumulate) && finishMeasurement(ticket, 3, true);
    ok &= copyCurrent(snapshot) == SnapshotStatus::Ok && snapshot.value.rows[0].sample == 10 &&
        snapshot.value.rows[0].sourceEpoch == epoch && snapshot.value.rows[0].sampleSeq == sequence + 1;
    {
        fw::settings::Edit edit;
        config.sensor[0].address = 9;
    }
    fw::board::adcInputsHook = [](uint64_t, uint64_t) { return false; };
    ok &= !loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        !snapshot.value.valid(0) && snapshot.value.rows[0].sample == 0 &&
        snapshot.value.rows[0].sourceEpoch != epoch &&
        snapshot.value.rows[0].sampleSeq == sequence + 1 && snapshot.value.valid(1);
    const uint32_t pendingRevision = snapshot.revision;
    fw::board::adcInputsHook = nullptr;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.revision == pendingRevision;
    return ok;
}

bool snapshotContention()
{
    using namespace fw::sensor;
    setupRow(0, PORT_ADC, 4, 1);
    setupRow(1, PORT_ADC, 5, 1);
    initialize(true);
    SensorSnapshot before{}, snapshot{};
    bool ok = copyCurrent(before) == SnapshotStatus::Ok;
    snapshotTestMutex->available = false;
    for (const int row : {0, 0, 1})
    {
        Ticket ticket;
        ok &= stageRead(row, uint16_t{1} << row, ticket);
        const Reading reading(activeInputs, workerCore, ticket);
        ok &= reading.publishRaw(row, row + 5) && finishMeasurement(ticket, 1, true);
    }
    ok &= copyCurrent(snapshot) == SnapshotStatus::Busy;
    snapshotTestMutex->available = true;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.revision == before.revision + 1 && snapshot.value.rows[0].sampleSeq == 2 &&
        snapshot.value.rows[1].sampleSeq == 1 && snapshot.value.visible == 3;
    const auto first = snapshot;
    snapshotTestMutex->available = false;
    {
        fw::settings::Edit edit;
        config.sensor[0].address = 6;
    }
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Empty;
    const auto middleVersion = captureVersion();
    {
        fw::settings::Edit edit;
        config.sensor[0].address = 4;
    }
    ok &= loadInputs() && captureVersion() != middleVersion;
    snapshotTestMutex->available = true;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.value.inputsVersion != first.value.inputsVersion &&
        !snapshot.value.valid(0) && snapshot.value.valid(1) &&
        snapshot.value.rows[0].sourceEpoch == first.value.rows[0].sourceEpoch + 2 &&
        snapshot.value.rows[0].sampleSeq == 2 && snapshot.value.rows[1].sampleSeq == 1;
    const auto last = snapshot;
    snapshotTestMutex->available = false;
    sensorInvalidate();
    ok &= copyCurrent(snapshot) == SnapshotStatus::Empty;
    snapshotTestMutex->available = true;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        !snapshot.value.visible && snapshot.value.rows[1].sampledMs == 0 &&
        snapshot.value.rows[1].sampleSeq == last.value.rows[1].sampleSeq &&
        snapshot.value.rows[1].sourceEpoch == last.value.rows[1].sourceEpoch;
    withdrawSnapshots();
    ok &= copyCurrent(snapshot) == SnapshotStatus::Empty;
    return ok;
}

bool snapshotReset()
{
    using namespace fw::sensor;
    setupRow(0, PORT_ADC, 4, 1);
    initialize(true);
    bool ok = sampleRow(0);
    SensorSnapshot first{}, snapshot{};
    ok &= copyCurrent(first) == SnapshotStatus::Ok && first.value.valid(0);
    const uint32_t version = captureVersion();
    {
        fw::settings::Edit edit;
        requestReset();
    }
    ok &= captureVersion() == 0 && copyLatest(snapshot, version) == SnapshotStatus::ConfigChanged;
    snapshotTestMutex->available = false;
    static bool observedPending = false;
    beforePublicationTake = [] {
        observedPending = !resetRequested() && captureVersion() == 0;
    };
    ok &= loadInputs() && observedPending && captureVersion() == 0 &&
        copyLatest(snapshot, version) == SnapshotStatus::Empty;
    {
        fw::settings::Edit edit;
        requestReset();
    }
    snapshotTestMutex->available = true;
    ok &= loadInputs() && captureVersion() == version && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        !snapshot.value.visible && snapshot.value.rows[0].sample == first.value.rows[0].sample &&
        snapshot.value.rows[0].sampleSeq == first.value.rows[0].sampleSeq &&
        snapshot.value.rows[0].sourceEpoch == first.value.rows[0].sourceEpoch;
    ok &= sampleRow(0) && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.value.rows[0].sampleSeq == first.value.rows[0].sampleSeq + 1;
    // A settings edit can occur between accepting inputs and the publication.
    const uint32_t accepted = captureVersion();
    beforePublicationTake = [] {
        fw::settings::Edit edit;
        config.sensor[0].address = 6;
    };
    ok &= sampleRow(0) && copyLatest(snapshot, accepted) == SnapshotStatus::Ok &&
        captureVersion() == 0 && copyCurrent(snapshot) == SnapshotStatus::ConfigChanged;
    ok &= loadInputs() && copyCurrent(snapshot) == SnapshotStatus::Ok && !snapshot.value.valid(0);
    return ok;
}

bool snapshotPhysical()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].type = SENSOR_RAIN;
    config.sensor[0].averagerate = 1;
    initialize(false);
    pulsePin(8, 4);
    SensorSnapshot current{};
    if (!sampleRow(0) || copyCurrent(current) != SnapshotStatus::Ok ||
        current.value.rows[0].sample != 4)
        return false;
    const auto first = current.value.rows[0].sourceEpoch;
    {
        fw::settings::Edit edit;
        setupRow(1, PORT_CNT_0, 9, 1);
    }
    if (!loadInputs() || copyCurrent(current) != SnapshotStatus::Ok ||
        first == current.value.rows[0].sourceEpoch)
        return false;
    const auto second = current.value.rows[0].sourceEpoch;
    pulsePin(8, 2);
    pulsePin(9, 3);
    if (!sampleRow(0) || copyCurrent(current) != SnapshotStatus::Ok ||
        current.value.rows[0].sample != 9 || current.value.rows[0].sourceEpoch != second)
        return false;

    fw::sensor::SampleSnapshot compact{};
    if (fw::sensor::copyCurrent(compact, captureVersion()) != SnapshotStatus::Ok ||
        compact.publishedMs != current.publishedMs || compact.revision != current.revision ||
        compact.value.visible != current.value.visible || !compact.value.valid(0) ||
        compact.value.sample[0] != 9 || compact.value.valid(SENSOR_NUMBER))
        return false;
    const auto previousVersion = compact.value.inputsVersion;
    {
        fw::settings::Edit edit;
        config.sensor[0].eqns[1] = 2;
    }
    if (!loadInputs() || copyCurrent(current) != SnapshotStatus::Ok ||
        current.value.rows[0].sourceEpoch != second ||
        fw::sensor::copyCurrent(compact, previousVersion) != SnapshotStatus::ConfigChanged ||
        compact.value.sample[0] != 9 || compact.value.inputsVersion != previousVersion)
        return false;
    {
        fw::settings::Edit edit;
        config.sensor[0].eqns[1] = 3;
        config.sensor[1].enable = false;
    }
    return loadInputs() && copyCurrent(current) == SnapshotStatus::Ok &&
           current.value.rows[0].sourceEpoch != second;
}

// The copy for reports and the screen hides a row whose sample is overdue. It is back
// with the next sample, and the copy for the web page never lost it.
bool snapshotCurrent()
{
    using fw::sensor::SampleSnapshot;
    setupRow(0, PORT_ADC, 4, 10);
    setupRow(1, PORT_ADC, 5, 600);
    initialize(false);
    SensorSnapshot sent{}, shown{};
    SampleSnapshot numbers{};
    const auto visible = [&](uint16_t rows) {
        const auto version = captureVersion();
        return fw::sensor::copyCurrent(sent, version) == SnapshotStatus::Ok &&
               fw::sensor::copyCurrent(numbers, version) == SnapshotStatus::Ok &&
               copyLatest(shown, version) == SnapshotStatus::Ok &&
               sent.value.visible == rows && numbers.value.visible == rows &&
               shown.value.visible == 3 &&
               sent.value.rows[0].sample == shown.value.rows[0].sample;
    };
    if (!sampleRow(0) || !sampleRow(1))
        return false;
    now_ms = sen[0].timeSample + 40000;
    bool ok = visible(3);
    ++now_ms;
    ok &= visible(2);
    {
        // A longer period counts from the next sample on, and so does a shorter one.
        fw::settings::Edit edit;
        config.sensor[0].samplerate = 600;
        config.sensor[1].samplerate = 10;
    }
    ok &= loadInputs() && visible(2);
    ok &= sampleRow(0) && visible(3);
    now_ms = sen[1].timeSample + 630001;
    ok &= sent.value.rows[0].sampleSeconds == 600 && visible(1);
    // Refused like the copies of all rows.
    ok &= fw::sensor::copyCurrent(sent, 0) == SnapshotStatus::ConfigChanged;
    return ok;
}

bool snapshotImmutable()
{
    settingsAvailable = false;
    SensorSnapshot snapshot{};
    bool ok = captureVersion() == 1 && copyCurrent(snapshot) == SnapshotStatus::Empty;
    setupRow(0, PORT_ADC, 4, 1);
    initialize(false);
    ok &= sampleRow(0) && captureVersion() == 1 && copyCurrent(snapshot) == SnapshotStatus::Ok &&
        snapshot.value.valid(0) && snapshot.value.inputsVersion == 1;
    return ok;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    if (!fw::sensor::initializeSnapshots()) return 2;
    std::string test = argv[1];
    config.i2c_enable = true;
    config.i2c1_enable = true;
    config.i2c_sda_pin = 5;
    config.i2c_sck_pin = 6;
    config.i2c1_sda_pin = 16;
    config.i2c1_sck_pin = 17;
    bool ok = false;
    if (test == "snapshot_transaction") {
        ok = snapshotTransaction();
    } else if (test == "snapshot_versions") {
        ok = snapshotVersions();
    } else if (test == "snapshot_contention") {
        ok = snapshotContention();
    } else if (test == "snapshot_reset") {
        ok = snapshotReset();
    } else if (test == "snapshot_current") {
        ok = snapshotCurrent();
    } else if (test == "snapshot_physical") {
        ok = snapshotPhysical();
    } else if (test == "snapshot_immutable") {
        ok = snapshotImmutable();
    } else if (test.rfind("gnss_", 0) == 0) {
        ok = sensor_test::testGnss(test);
    } else if (test == "port_left_out") {
        // A row that this product cannot read is not tried, and the others work.
        setupRow(0, SENSOR_PORT_NUM, 1, 5);
        setupRow(1, PORT_CPU_TEMP, 0, 5);
        config.sensor[1].type = SENSOR_TEMPERATURE;
        const bool ran = workerFor(60000);
        ok = ran && sen[1].visable && !sen[0].visable && sen[0].timeTick <= 20000 &&
             !(workerCore.snapshot().attempted & 1) && config.sensor[0].enable &&
             fw::sensor::requestedInputsVersion() != 0;
    } else if (test == "cpu_canceled" || test == "cpu_resolved") {
        using namespace fw::sensor;
        setupRow(0, PORT_CPU_TEMP, 0, 5);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        now_ms = sen[0].timeTick + 1;
        Ticket ticket;
        ok = workerCore.issueRead(0, millis(), measurementTargets(activeInputs, 0), millis(), ticket);
        const Reading expired(activeInputs, workerCore, ticket);
        if (test == "cpu_canceled")
            ok &= workerCore.cancel(ticket, millis());
        else
            ok &= readDevice(expired) && fw::board::fake::chipReads == 1;
        const auto before = sen[0];
        const auto reads = fw::board::fake::chipReads;
        ok &= !readDevice(expired) && sameRuntime(before, sen[0]) && fw::board::fake::chipReads == reads;
    } else if (test.rfind("cpu_", 0) == 0) {
        ok = sensor_test::testCpuTemperature(test);
    } else if (test == "logic_canceled" || test == "logic_resolved") {
        using namespace fw::sensor;
        setupRow(0, PORT_LOGIC, 8, 1);
        initialize(true);
        now_ms = sen[0].timeTick + 1;
        const SensorInputs old = activeInputs;
        Ticket ticket;
        ok = workerCore.issueRead(0, millis(), 1, millis(), ticket);
        const Reading stale(old, workerCore, ticket);
        if (test == "logic_canceled") {
            ok &= workerCore.cancel(ticket, millis());
        } else {
            ok &= readDevice(stale);
            ok &= !readDevice(stale) && count("logic.read", 8) == 1;
            ok &= workerCore.finishRead(ticket, 1, true, millis());
        }
        config.sensor[0].address = 9;
        controlPins = uint64_t{1} << 8;
        ok &= loadInputs();
        const auto before = events.size();
        ok &= !readDevice(stale) && events.size() == before;
        ok &= sampleRow(0) && sampleRow(0) && count("logic.claim", 9) == 1;
    } else if (test == "logic_control") {
        setupRow(0, PORT_LOGIC, 8, 1);
        controlPins = uint64_t{1} << 8;
        initialize(true);
        ok = !sampleRow(0) && !sen[0].visable && !count("pin.mode", 8);
        controlPins = 0;
        ok &= sampleRow(0) && sen[0].sample == 1 && count("logic.claim", 8) == 1;
        controlPins = uint64_t{1} << 8;
        initialize(false);
        ok &= count("logic.release", 8) == 1 && !sampleRow(0) && count("logic.read", 8) == 1;
    } else if (test.rfind("logic_", 0) == 0) {
        ok = sensor_test::testLogic(test);
    } else if (test == "pulse_canceled") {
        using namespace fw::sensor;
        setupRow(0, PORT_CNT_0, 8, 1);
        initialize(false);
        now_ms = sen[0].timeTick + 1;
        Ticket ticket;
        ok = workerCore.issueRead(0, millis(), 1, millis(), ticket);
        const Reading stale(activeInputs, workerCore, ticket);
        ok &= workerCore.cancel(ticket, millis());
        pulsePin(8, 4);
        auto callback = interrupts[8];
        interrupts[8] = nullptr;
        ok &= !readDevice(stale);
        interrupts[8] = callback;
        pulsePin(8, 2);
        ok &= sampleRow(0) && sen[0].sample == 6 * 1000.0 / now_ms; // The counter started at 0.
    } else if (test == "pulse_control") {
        setupRow(0, PORT_CNT_0, 8, 1);
        initialize(true);
        pulsePin(8, 4);
        controlPins = uint64_t{1} << 8;
        initialize(false);
        ok = !interrupts[8] && !sampleRow(0) && !sen[0].visable;
        controlPins = 0;
        initialize(false);
        const auto attached = now_ms;
        pulsePin(8, 3);
        now_ms += 1000;
        ok &= interrupts[8] && sampleRow(0) && sen[0].sample == 3 * 1000.0 / (now_ms - attached);
    } else if (test.rfind("pulse_", 0) == 0) {
        ok = sensor_test::testPulse(test);
    } else if (test.rfind("aht_", 0) == 0) {
        ok = sensor_test::testAht(test);
    } else if (test == "addressed_retry") {
        ok = addressedRetryTest();
    } else if (test == "addressed_init_outcome") {
        ok = addressedInitOutcomeTest();
    } else if (test == "addressed_generation") {
        ok = addressedGenerationTest();
    } else if (test == "addressed_lifetime") {
        ok = addressedLifetimeTest();
    } else if (test == "addressed_guards") {
        ok = addressedGuardsTest();
    } else if (test == "addressed_capture" || test == "addressed_reload_capture") {
        ok = addressedCaptureTest(test == "addressed_reload_capture");
    } else if (test == "addressed_wake" || test == "addressed_recreate" || test == "addressed_wake_post") {
        ok = addressedWakeTest(test == "addressed_recreate", test == "addressed_wake_post");
    } else if (test == "ccs_recovery") {
        ok = ccsRecoveryTest();
    } else if (test == "fixed_retry") {
        ok = fixedRetryTest();
    } else if (test == "fixed_initial_failure") {
        ok = fixedInitialFailureTest();
    } else if (test == "fixed_guards") {
        ok = fixedGuardsTest();
    } else if (test == "fixed_init_status") {
        ok = fixedInitStatusTest();
    } else if (test == "fixed_generation") {
        ok = fixedGenerationTest();
    } else if (test == "fixed_lifetime") {
        ok = fixedLifetimeTest();
    } else if (test == "fixed_capture") {
        ok = fixedCaptureTest();
    } else if (test == "fixed_ina_capture") {
        ok = fixedInaCaptureTest();
    } else if (test == "fixed_wake" || test == "fixed_recreate" || test == "fixed_wake_post") {
        ok = fixedWakeTest(test == "fixed_recreate", test == "fixed_wake_post");
    } else if (test == "fixed_unsupported_trigger") {
        ok = fixedUnsupportedTriggerTest();
    } else if (test == "fixed_read_retry") {
        ok = fixedReadRetryTest();
    } else if (test == "fixed_read_status") {
        ok = fixedReadStatusTest();
    } else if (test == "other_i2c_drivers") {
        setupRow(0, PORT_BMP280_I2C0, 0x76, 1);
        setupRow(1, PORT_CCS811_I2C0, 0x5a, 1);
        setupRow(2, PORT_INA219_I2C0, 0, 1);
        setupRow(3, PORT_AHT20_I2C0, 0, 1);
        config.sensor[0].type = config.sensor[3].type = SENSOR_TEMPERATURE;
        config.sensor[1].type = SENSOR_CO2;
        sensor_test::ahtStartup(0);
        sensor_test::ahtSample(0);
        initialize(true);
        ok = true;
        for (int i = 0; i < 4; ++i)
            ok &= sampleRow(i) && sen[i].visable;
        ccsError = inaError = true;
        ok &= !sampleRow(1) && !sampleRow(2) && sampleRow(1) && sampleRow(2);
        ok &= count("bmp.begin", 0, 0x76) == 1 && count("ccs.begin", 0, 0x5a) == 2 &&
            count("ina.begin", 0, 0x40) == 2 && count("i2c.probe", 0, 0x38) == 1 &&
            unlocked("bmp.begin") == 0 && unlocked("ccs.begin") == 0 && unlocked("ina.begin") == 0 &&
            unlocked("i2c.probe") == 0 && unlocked("bmp.read") == 0 && unlocked("ccs.read") == 0 &&
            unlocked("ina.read") == 0 && unlocked("i2c.send") == 0 &&
            unlocked("i2c.receive") == 0;
    } else if (test.rfind("sht_", 0) == 0) {
        ok = sensor_test::testSht(test);
    } else if (test == "ads_channel_width" || test == "ads1_channel_width" ||
               test == "mcp_channel_width") {
        const uint8_t port = test == "mcp_channel_width" ? PORT_MCP342x_I2C0 :
            test == "ads1_channel_width" ? PORT_ADS1115_I2C1 : PORT_ADS1115_I2C0;
        const uint16_t invalid[] = {4, 255, 256, 257, 258, 259, UINT16_MAX};
        for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
            setupRow(i, port, invalid[i], 1);
        initialize(true);
        // Invalid channels must not start a device or reach I2C, even on init.
        ok = count("take") == 0 && count("mcp.reset") == 0 && count("ads.begin") == 0;
        for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
            ok &= !sampleRow(i) && !sen[i].visable && sen[i].counter == 0 &&
                  sen[i].timeTick == millis() + 30000;
        ok &= count("take") == 0 && count("i2c.send") == 0 && count("i2c.receive") == 0 &&
              count("ads.read") == 0;
    } else if (test.rfind("mcp_", 0) == 0) {
        ok = sensor_test::testMcp(test);
    } else if (test == "i2c_disabled" || test == "i2c_unready" || test == "i2c_init_busy") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        if (test == "i2c_disabled") config.i2c_enable = false;
        else if (test == "i2c_unready") fw::bus::owners[0].ready = false;
        else lock0.available = false;
        initialize(true);
        ok = !sampleRow(0) && !sen[0].visable && count("si.begin") == 0 && count("si.read") == 0;
    } else if (test == "i2c_missing_controller") {
        setupRow(0, PORT_SI7021_I2C1, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        ok = !sampleRow(0) && count("si.begin") == 0 && count("si.read") == 0;
    } else if (test == "axp_cadence" || test == "axp_scan_wrap") {
        setupRow(0, PORT_BATTERY, 0, 5);
        config.sensor[0].type = SENSOR_BAT_VOLTAGE;
        setupRow(1, PORT_BATTERY, 0x35, 60);
        config.sensor[1].type = SENSOR_BAT_PERCENT;
        setupRow(2, PORT_BATTERY, UINT16_MAX, 5);
        config.sensor[2].type = SENSOR_BAT_VOLTAGE;
        config.sensor[2].eqns[1] = 2;
        setupRow(3, PORT_BATTERY, 0, 5);
        config.sensor[3].type = SENSOR_BAT_PERCENT;
        config.sensor[3].enable = false;
        setupRow(4, PORT_UART0, 0, 5);
        config.sensor[4].type = SENSOR_BAT_PERCENT;
        setupRow(5, PORT_BATTERY, 0, 5);
        VBat = 3.25F;
        VBat_Flag = true;

        const bool wrap = test == "axp_scan_wrap";
        if (wrap) {
            delay_hook = [] {
                if (millis() == 11200) {
                    now_ms = UINT32_MAX - 500;
                    stop_ms = UINT32_MAX - 400;
                    // The jump stands for a run of 49 days: the rows are due just before it.
                    for (auto &row : sen)
                        row.timeTick = UINT32_MAX - 501;
                }
            };
        }
#if defined(T_BEAM_S3_BPF)
        constexpr int controller = 0;
#else
        constexpr int controller = 1;
#endif
        const unsigned long first = wrap ? UINT32_MAX - 500 : 11200;
        const unsigned long last = wrap ? first : 26500;
        const int reads = wrap ? 1 : 4;
        ok = workerFor(28000) && count("take", controller, 500) == reads &&
             count("pmu.mv", controller) == reads && count("pmu.pct", controller) == 1 &&
             count("take", 1 - controller, 500) == 0 && !unlocked("pmu.mv") && !unlocked("pmu.pct") &&
             sen[0].visable && sen[0].sample == 4 && sen[0].timeSample == last &&
             sen[1].visable && sen[1].sample == 80 && sen[1].timeSample == first &&
             sen[1].timeTick == static_cast<uint32_t>(first + 60000) &&
             sen[2].visable && sen[2].sample == 8 && sen[2].timeSample == last &&
             !sen[3].visable && !sen[4].visable && !sen[5].visable &&
             VBat == 3.25F && VBat_Flag && !ioUnderSettings;
    } else if (test == "axp_unsupported_profile") {
        setupRow(0, PORT_BATTERY, 0, 5);
        config.sensor[0].type = SENSOR_BAT_VOLTAGE;
        setupRow(1, PORT_BATTERY, 0, 60);
        config.sensor[1].type = SENSOR_BAT_PERCENT;
        ok = workerFor(11800) && !count("take") && !count("pmu.mv") &&
             !count("pmu.pct") && !sen[0].visable && !sen[1].visable;
    } else if (test == "pmu_busy") {
        setupRow(0, PORT_BATTERY, 0, 1);
        config.sensor[0].type = SENSOR_BAT_VOLTAGE;
        lock1.available = false;
        bool refused = !sampleRow(0) && !sen[0].visable;
        lock1.available = true;
        ok = refused && sampleRow(0) && sen[0].visable && sen[0].sample == 4;
    } else if (test == "si_dual_lock") {
        setupRow(0, PORT_SI7021_I2C1, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        ok = sampleRow(0) && count("si.begin", 1) == 1 &&
            count("si.read", 1) == 1 && unlocked("si.begin") == 0 &&
            unlocked("si.read") == 0;
    } else if (test == "si_conflict") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        setupRow(1, PORT_SI7021_I2C1, 0, 1);
        config.sensor[0].type = config.sensor[1].type = SENSOR_TEMPERATURE;
        fixedMock.distinctValues = true;
        initialize(true);
        ok = sampleRow(1) && sameSample(sen[1], 35, 1) && !sen[0].visable &&
            sampleRow(0) && sameSample(sen[0], 25, 1) &&
            count("si.begin", 0) == 1 && count("si.begin", 1) == 1 &&
            count("si.read", 0) == 1 && count("si.read", 1) == 1 && fixedTraceClean();
    } else if (test == "si_changed_binding") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        fixedMock.distinctValues = true;
        initialize(true);
        config.sensor[0].port = PORT_SI7021_I2C1;
        ok = sampleRow(0) && sameSample(sen[0], 35, 1) && count("si.read", 0) == 0 &&
             count("si.read", 1) == 1 && count("si.begin", 1) == 1 && fixedTraceClean();
    } else if (test == "si_reload_during_init") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        setupRow(1, PORT_ADS1115_I2C0, 1, 1);
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            reloadConfig = config;
            reloadConfig.sensor[0].port = PORT_SI7021_I2C1;
            mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
        };
        fixedMock.distinctValues = true;
        ok = workerFor(12000) && mutationSucceeded && count("si.begin", 0) == 1 &&
            count("si.begin", 1) == 1 && count("si.read", 0) == 0 && count("si.read", 1) == 1 &&
            sen[0].visable && sen[0].sample == 35 && sen[1].visable && fixedTraceClean();
    } else if (test == "si_ready_reload") {
        setupRow(0, PORT_SI7021_I2C0, 0x40, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        setupRow(1, PORT_SI7021_I2C0, 0, 1);
        config.sensor[1].type = SENSOR_HUMIDITY;
        ok = sampleRow(1) && sen[0].visable && sen[1].visable &&
             sen[0].sample == 25 && sen[1].sample == 50 &&
             count("si.begin", 0) == 1 && count("si.read", 0) == 2 &&
             unlocked("si.read") == 0;
    } else if (test == "bme_address_group") {
        setupRow(0, PORT_BME280_I2C0, 0x76, 1);
        setupRow(1, PORT_BME280_I2C0, 0x77, 1);
        setupRow(2, PORT_BME280_I2C0, 0x76, 1);
        config.sensor[0].type = config.sensor[1].type = config.sensor[2].type = SENSOR_TEMPERATURE;
        addressedMock.distinctValues = true;
        initialize(true);
        ok = sampleRow(0) && sameSample(sen[0], 25, 1) && !sen[1].visable &&
            sameSample(sen[2], 25, 1) && count("bme.read", 0, 0x77) == 0;
        const auto first = sen[0], duplicate = sen[2];
        ok &= sampleRow(1) && sameSample(sen[1], 26, 1) && sameRuntime(sen[0], first) &&
            sameRuntime(sen[2], duplicate) && count("bme.begin", 0, 0x76) == 1 &&
            count("bme.begin", 0, 0x77) == 1 && count("bme.read", 0, 0x76) == 1 &&
            count("bme.read", 0, 0x77) == 1 && unlocked("bme.read") == 0 &&
            addressedMock.live == 2 && addressedMock.allocations[0] == 2;
    } else if (test == "ads_channels" || test == "ads_faults" || test == "ads_numeric" ||
               test == "ads_poll" || test == "ads_poll_wrap" || test == "ads_generation" ||
               test == "ads_reactivate" || test == "ads_dual_init" || test == "ads_dual_read" ||
               test == "ads1_address" || test == "ads_bus_edit" || test == "ads_removed" ||
               test == "ads_adjacent" || test == "ads_adjacent_stuck") {
        ok = sensor_test::testAds(test);
    } else if (test == "ads_init_fail") {
        sensor_test::adsMock[0].present = false;
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        initialize(true);
        ok = !sampleRow(0) && !sen[0].visable && count("ads.begin", 0) == 2 && count("ads.read", 0) == 0 &&
            count("ads.send", 0) == 0;
        sensor_test::adsMock[0].present = true;
        ok &= sampleRow(0) && sen[0].visable && count("ads.begin", 0) == 3 &&
            count("ads.read", 0, 1) == 1;
    } else if (test == "i2c_nested") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        lock1.held = true;
        bool rejected = !sampleRow(0);
        lock1.held = false;
        ok = rejected && sampleRow(0) && count("si.read", 0) == 1;
    } else if (test == "i2c_pin_conflict") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        config.i2c_sda_pin = 7;
        ok = !sampleRow(0) && !sen[0].visable && count("si.read") == 0;
    } else if (test == "i2c_missing") {
        setupRow(0, PORT_SI7021_I2C0, 0, 1);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        initialize(true);
        testMutex0 = nullptr;
        ok = !sampleRow(0) && !sen[0].visable && count("si.read") == 0;
    } else if (test == "ads0") {
        setupRow(0, PORT_ADS1115_I2C0, 3, 1);
        initialize(true);
        bool sampled = sampleRow(0);
        ok = count("ads.begin", 0, 0x48) == 1 && count("ads.config", 0, 0xf580) == 1 &&
            count("ads.read", 0, 3) == 1 && sampled && sen[0].visable;
    } else if (test == "ads0_busy") {
        setupRow(0, PORT_ADS1115_I2C0, 3, 1);
        initialize(true);
        lock0.available = false;
        bool refused = !sampleRow(0);
        lock0.available = true;
        bool sampled = sampleRow(0);
        ok = refused && sampled && count("ads.read", 0, 3) == 1 &&
            count("ads.begin", 0, 0x48) == 1 && count("take", 0, 500) == 3;
    } else if (test == "startup") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        bool stopped = workerFor(1300);
        ok = stopped && count("wire.begin") == 0 &&
            count("ads.begin", 0, 0x48) == 1 && unlocked("ads.begin") == 0;
    } else if (test == "startup_wait_power") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        pwr_status = false;
        delay_hook = [] {
            if (millis() >= 300) pwr_status = true;
        };
        bool stopped = workerFor(1500);
        bool initializedAfterDelay = true;
        for (const Event &e : events) {
            if (std::strcmp(e.kind, "ads.begin") == 0 && e.time < 1300)
                initializedAfterDelay = false;
        }
        ok = stopped && initializedAfterDelay && count("wire.begin") == 0 && count("ads.begin", 0) == 1;
    } else if (test == "restart") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        bool first = workerFor(1300);
        bool second = workerFor(1300);
        ok = first && second && count("ads.begin", 0) == 2 &&
            count("wire.begin") == 0 &&
            sen[0].timeTick == 12400;
        std::printf("timeTick=%lu\n", sen[0].timeTick);
    } else if (test == "mb_commit" || test == "mb_disable_de" || test == "mb_post_response" || test == "mb_commit_next" || test == "mb_disable_de_next") {
        setupModbus();
        const bool noDe = test == "mb_disable_de" || test == "mb_disable_de_next";
        const bool postResponse = test == "mb_post_response";
        static bool disableDe = noDe, changeResponse = postResponse;
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, changeResponse ? "mb.buffer" : "mb.flush") ||
                arg != (changeResponse ? 0 : 5)) return;
            fw::settings::Edit edit;
            mutated = true;
            if (!edit) return;
            mutationSucceeded = true;
            config.modbus_de_gpio = disableDe ? -1 : 21;
            config.modbus_channel = 1;
            config.sensor[0].address = 6;
            config.sensor[0].eqns[1] = 3;
            config.sensor[0].samplerate = 5;
            config.sensor[1].enable = false;
            config.sensor[1].eqns[1] = 4;
        };
        delay_hook = captureBoundary;
        const bool next = test == "mb_commit_next" || test == "mb_disable_de_next";
        bool stopped = workerFor(next ? 24500 : 11800);
        showBoundary();
        ok = stopped && mutationSucceeded && boundaryCaptured && !ioUnderSettings &&
            count("write", 20, 1) == 1 && deReleasedOnSamePin(20) &&
            count("write", 21, 0) == 0 && count("write", -1, 0) == 0 && count("write", 255) == 0 &&
            count("mb.read", 5, 6) == 1 &&
            sameSample(atBoundary[0], 100, 1) && sameSample(atBoundary[1], 101, 2);
        if (next && !ARDUINO_USB_CDC_ON_BOOT) {
            ok = stopped && mutationSucceeded && !ioUnderSettings &&
                deReleasedOnSamePin(20) && count("mb.read", 5, 6) == 1 &&
                count("mb.read", 6, 6) == 0 && count("mb.begin", 1, 6) == 0 &&
                count("write", 21) == 0 && !sen[0].visable && !sen[1].visable;
        } else if (next) {
            ok = stopped && mutationSucceeded && !ioUnderSettings &&
                deReleasedOnSamePin(20) &&
                count("mb.read", 5, 6) == 1 && count("mb.read", 6, 6) >= 1 &&
                count("mb.begin", 1, 6) == count("mb.read", 6, 6) &&
                sen[0].visable && sen[0].sample == 600 &&
                sen[0].counter > 0 && sen[0].sum == 600 * sen[0].counter &&
                !sen[1].visable && count("write", -1, 0) == 0 && count("write", 255) == 0 &&
                count("write", -1, 1) == 0 &&
                count("write", 21, 1) == (noDe ? 0 : count("mb.read", 6, 6));
            if (!noDe) ok = ok && deReleasedOnSamePin(21);
        }
    } else if (test == "mb_disabled_guard") {
        setupModbus(20, false);
        bool stopped = workerFor(13500);
        ok = stopped && count("mb.begin") == 0 && count("mb.read") == 0 &&
            count("pin.mode", 20) == 0 && count("write", 20) == 0 &&
            !sen[0].visable && !sen[1].visable;
    } else if (test == "mb_physical") {
        setupModbus(20, true, 1);
        bool stopped = workerFor(11800);
        if (ARDUINO_USB_CDC_ON_BOOT) {
            ok = stopped && count("mb.begin", 1, 5) == 2 && count("mb.begin", 10) == 0 &&
                count("mb.read", 5, 6) == 1 && sen[0].visable;
        } else {
            ok = stopped && count("mb.begin") == 0 && count("mb.read") == 0 &&
                count("pin.mode", 20) == 0 && count("write", 20) == 0 && !sen[0].visable;
        }
    } else if (test == "mb_rx_only" || test == "mb_conflict" || test == "mb_de_conflict" ||
               test == "mb_invalid" || test == "mb_invalid_negative" || test == "mb_unsupported") {
        fw::bus::uartConflict = test == "mb_conflict";
        fw::bus::forbiddenDe = test == "mb_de_conflict" ? 20 : -2;
        int channel = 2;
        if (test == "mb_invalid") channel = 4;
        else if (test == "mb_invalid_negative") channel = -1;
        else if (test == "mb_unsupported") channel = 3;
        setupModbus(20, true, channel, test == "mb_rx_only" ? -1 : 33);
        bool stopped = workerFor(11800);
        ok = stopped && count("mb.begin") == 0 && count("mb.read") == 0 &&
            count("pin.mode", 20) == 0 && count("write", 20) == 0 && !sen[0].visable;
    } else if (test == "mb_profile_edit") {
        setupModbus();
        const bool initial = sampleRow(0);
        events.clear();
        {
            fw::settings::Edit edit;
            config.uart1_baudrate = 19200;
        }
        const bool wrongBaud = !sampleRow(0) && !sen[0].visable;
        {
            fw::settings::Edit edit;
            config.uart1_baudrate = 9600;
            config.uart1_rx_gpio = 30;
        }
        const bool wrongPin = !sampleRow(0);
        {
            fw::settings::Edit edit;
            config.uart1_rx_gpio = 32;
            config.uart1_enable = false;
        }
        const bool disabled = !sampleRow(0);
        const bool noIo = events.empty();
        {
            fw::settings::Edit edit;
            config.uart1_enable = true;
        }
        ok = initial && wrongBaud && wrongPin && disabled && noIo &&
            sampleRow(0) && count("mb.read", 5, 6) == 1 && deReleasedOnSamePin(20);
    } else if (test == "mb_route_edit") {
        config.gnss_enable = true;
        config.gnss_channel = 3;
        setupModbus();
        const bool initial = sampleRow(0);
        events.clear();
        // Changing another serial role on the selected controller must be
        // visible even when the Modbus profile and the GNSS enable are equal.
        {
            fw::settings::Edit edit;
            config.gnss_channel = 2;
        }
        const bool currentOwnerRetained = sampleRow(0) && fw::bus::lastGnssChannel == 2;
        {
            fw::settings::Edit edit;
            config.gnss_channel = 3;
        }
        ok = initial && currentOwnerRetained && sampleRow(0) &&
            fw::bus::lastGnssChannel == 3 && count("mb.read", 5, 6) == 2;
    } else if (test == "mb_nested" || test == "mb_nested_no_de") {
        const bool noDe = test == "mb_nested_no_de";
        setupModbus(noDe ? -1 : 20);
        static bool nestedRejected = false, leaseIntact = false;
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "mb.flush") || arg != 5) return;
            mutated = true;
            const auto pre = modbus.pre;
            const auto post = modbus.post;
            const auto eventCount = events.size();
            const auto before = workerCore.snapshot();
            fw::sensor::Ticket nested{};
            nestedRejected = !workerCore.issueRead(1, sen[1].timeTick + 1,
                fw::sensor::measurementTargets(activeInputs, 1), millis(), nested) &&
                nested.sequence == 0 && workerCore.phase() == fw::sensor::WorkerPhase::ReadPending &&
                workerCore.snapshot().generation == before.generation && events.size() == eventCount;
            leaseIntact = fw::bus::modbusActive && modbus.pre == pre && modbus.post == post;
        };
        ok = sampleRow(0) && nestedRejected && leaseIntact && count("mb.read", 5, 6) == 1 &&
            sen[0].visable && sen[1].visable && !fw::bus::modbusActive &&
            !modbus.pre && !modbus.post &&
            (noDe ? count("write") == 0 : deReleasedOnSamePin(20));
    } else if (test == "mb_timeout_loss") {
        setupModbus();
        modbus.result = 0xe2;
        const bool failed = !sampleRow(0) && !sen[0].visable && !fw::bus::modbusActive &&
            !modbus.pre && !modbus.post && deReleasedOnSamePin(20);
        modbus.result = modbus.ku8MBSuccess;
        const bool retried = sampleRow(0) && sen[0].visable;
        events.clear();
        fw::bus::uartLost = true;
        ok = failed && retried && !sampleRow(0) && events.empty();
    } else if (test == "mb_park") {
        setupModbus();
        static bool released = false;
        io_hook = [](const char *point, int arg) {
            if (!mutated && !std::strcmp(point, "mb.flush") && arg == 5) {
                mutated = fw::sensor::requestPark();
            }
        };
        delay_hook = [] {
            if (fw::sensor::parked()) {
                released = !fw::bus::modbusActive && !modbus.pre && !modbus.post &&
                    deReleasedOnSamePin(20) && sen[0].visable && sen[1].visable;
                {
                    fw::settings::Edit edit;
                    mutationSucceeded = bool(edit);
                    config.modbus_de_gpio = 21;
                }
                sensorInvalidate();
                fw::sensor::wake();
            }
        };
        const bool stopped = workerFor(24500);
        ok = stopped && mutated && released && mutationSucceeded && count("write", 20, 1) == 1 &&
            count("write", 21, 1) >= 1 && deReleasedOnSamePin(21) && sen[0].visable;
    } else if (test == "mb_wrong_slave" || test == "mb_wrong_slave_m701" || test == "mb_wrong_slave_pzem") {
        ok = modbusSourceGroups(test == "mb_wrong_slave" ? PORT_M702 :
                               test == "mb_wrong_slave_m701" ? PORT_M701 : PORT_PZEM);
    } else if (test == "mb_address_guards" || test == "mb_address_guards_disabled") {
        ok = modbusAddressGuards(test == "mb_address_guards");
    } else if (test == "mb_query_boundaries") {
        ok = modbusQueryBoundaries();
    } else if (test == "mb_source_edit") {
        ok = modbusSourceEdit();
    } else if (test == "mb_response_values") {
        ok = modbusResponseValues();
    } else if (test == "mb_group_retry") {
        ok = modbusGroupRetry();
    } else if (test == "mb_unsupported_trigger") {
        ok = modbusUnsupportedTrigger();
    } else if (test == "mb_pzem_function") {
        ok = modbusPzemFunction();
    } else if (test == "mb_signed") {
        ok = modbusSigned();
    } else if (test == "ccs_tvoc") {
        ok = ccsTvoc();
    } else if (test == "reading_boundary") {
        ok = readingBoundary();
    } else if (test == "mb_generic_targets") {
        ok = modbusGenericTargets();
    } else if (test == "mb_slave_ids") {
        setupModbus(-1);
        setupRow(0, PORT_M701, 6, 1);
        config.sensor[0].type = SENSOR_CO2;
        const bool m701 = sampleRow(0);
        setupRow(0, PORT_M702, 8, 1);
        config.sensor[0].type = SENSOR_TVOC;
        const bool m702 = sampleRow(0);
        setupRow(0, PORT_PZEM, 9, 1);
        const bool pzem = sampleRow(0);
        setupRow(0, PORT_MODBUS_16, 12345, 1);
        const bool mb16 = sampleRow(0);
        setupRow(0, PORT_MODBUS_32, 23456, 1);
        const bool mb32 = sampleRow(0);
        ok = m701 && m702 && pzem && mb16 && mb32 &&
            count("mb.begin", 2, 5) == 1 &&
            count("mb.read", 6) == 1 && count("mb.read", 8, 6) == 1 &&
            count("mb.read", 9, 0) == 1 && count("mb.read", 12, 345) == 1 &&
            count("mb.read", 23, 456) == 1 && count("mb.length", 12, 1) == 1 &&
            count("mb.length", 23, 2) == 1 && count("write") == 0;
    } else if (test == "mb_control") {
        setupModbus();
        bool stopped = workerFor(11800);
        ok = stopped && !ioUnderSettings && deReleasedOnSamePin(20) &&
            count("mb.read", 5, 6) == 1 &&
            sameSample(sen[0], 100, 1) && sameSample(sen[1], 101, 2);
    } else if (test == "analog_inputs") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 4, 5);
        setupRow(2, PORT_ADC, 7, 3);
        setupRow(3, PORT_ADC, 260, 1);
        setupRow(4, PORT_CNT_1, 11, 1);
        setupRow(5, PORT_LOGIC, 13, 1);
        setupRow(6, PORT_ADC, 15, 1);
        config.sensor[6].enable = false;
        config.modbus_enable = true;
        config.modbus_channel = 2;
        config.modbus_de_gpio = 16;
        fw::settings::publishSerialSettings();
        controlPins = uint64_t{1} << 22;
        static unsigned attempts;
        static uint64_t requested, reserved;
        fw::board::adcInputsHook = [](uint64_t use, uint64_t blocked) {
            ioUnderSettings |= settingsHeld;
            requested = use;
            reserved = blocked;
            return ++attempts != 1 && attempts != 3;
        };
        ok = !loadInputs() && !count("attachInterrupt") && !count("adc");
        ok &= loadInputs() && attempts == 2 && count("attachInterrupt", 11) == 1;
        ok &= requested == ((1ULL << 4) | (1ULL << 7)) &&
            reserved == ((1ULL << 11) | (1ULL << 13) | (1ULL << 16) | (1ULL << 22));
        ok &= loadInputs() && attempts == 2;
        controlPins = 1ULL << 23;
        ok &= !loadInputs() && attempts == 3;
        config.sensor[2].address = 10;
        ok &= loadInputs() && attempts == 4 && !ioUnderSettings;
        ok &= requested == ((1ULL << 4) | (1ULL << 10)) &&
            reserved == ((1ULL << 11) | (1ULL << 13) | (1ULL << 16) | (1ULL << 23));
        ok &= count("attachInterrupt", 11) == 1 && !count("adc");
    } else if (test == "analog_start") {
        static unsigned resumes, attempts;
        fw::board::adcResumeHook = [] { return ++resumes > 1; };
        fw::board::adcInputsHook = [](uint64_t, uint64_t) { return ++attempts > 1; };
        setupRow(0, PORT_ADC, 4, 1);
        fw::sensor::requestReset();
        ok = workerFor(11800) && attempts == 2 && resumes == 2 &&
            !fw::sensor::resetRequested() && !ioUnderSettings &&
            sameSample(sen[0], 1604, 1) && count("adc",4) == 1;
#ifdef T_BEAM_S3_1W
        ok &= !count("pin.mode", 14) && count("ledcAttach", 41) == 1;
#endif
    } else if (test == "analog_inactive") {
        fw::board::adcResumeHook = [] { return false; };
        setupRow(0, PORT_M702, 5, 1);
        setupModbus();
        ok = workerFor(11800) && count("mb.read", 5, 6) == 1 &&
            sameSample(sen[0], 100, 1) && sameSample(sen[1], 101, 2);
    } else if (test == "analog_fixed_de") {
        setupModbus(fw::board::batteryAdcPin);
        static uint64_t denied;
        fw::board::adcInputsHook = [](uint64_t, uint64_t reserved) {
            denied = reserved;
            return true;
        };
        ok = loadInputs() && denied == 0;
        const int pins[] = {fw::board::batteryAdcPin, fw::board::batteryGatePin,
                            fw::board::fanAdcPin};
        for (int pin : pins) {
            if (pin < 0)
                continue;
            config.modbus_de_gpio = pin;
            ok &= loadInputs() && denied == 0;
            // Actual radio and power wiring still take precedence.
            controlPins = uint64_t{1} << pin;
            ok &= loadInputs() && denied == controlPins;
            controlPins = 0;
            ok &= loadInputs() && denied == 0;
        }
    } else if (test == "analog_pin_conflict") {
        setupRow(0, PORT_CNT_0, fw::board::batteryAdcPin, 1);
        setupRow(1, PORT_CNT_1, 260, 1);
        setupRow(2, PORT_LOGIC, fw::board::batteryAdcPin, 1);
        initialize(true);
        ok = !count("attachInterrupt") && !count("pin.mode") &&
            !sampleRow(0) && !sampleRow(1) && !sampleRow(2) &&
            !sen[0].visable && !sen[1].visable && !sen[2].visable;
    } else if (test == "analog_battery") {
        setupRow(0, PORT_BATTERY, 0, 1);
        config.sensor[0].type = SENSOR_BAT_VOLTAGE;
        VBat = 3.75F;
        initialize(true);
        static unsigned calls;
        fw::board::adcReadHook = [](uint16_t, uint32_t &) { return ++calls > 1; };
        ok = !sampleRow(0) && !sen[0].visable && VBat == 3.75F && calls == 1;
        ok &= sampleRow(0) && sen[0].visable && calls == 2;
        const double mv = 1600 + fw::board::batteryAdcPin;
#if defined(HELTEC_V3_GPS) || defined(HELTEC_HTIT_TRACKER)
        const float measured = mv / 201.15357F;
        ok &= count("write", fw::board::batteryGatePin, HIGH) == 2 &&
            count("write", fw::board::batteryGatePin, LOW) == 2;
#elif defined(T_BEAM_S3_1W)
        const float measured = mv / 333.289F;
#elif defined(BUOY)
        const float measured = mv * 0.0028F;
#else
        const float measured = mv / 595.24F;
#endif
        ok &= VBat == measured && sen[0].sample == measured;
#ifdef T_BEAM_S3_1W
    } else if (test == "startup_fan") {
        const bool first = workerFor(1300);
        const bool second = workerFor(1300);
        ok = first && second && count("ledcAttach", 41) == 1 &&
            fanMock::frequency == 1000 && fanMock::resolution == 8 &&
            count("ledcWrite", 41, 0) == 2;
    } else if (test == "fan_policy") {
        static uint32_t mv = 1650;
        static unsigned reads;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = mv;
            ++reads;
            return pin == 14;
        };
        fw::sensor::fanInit();
        ok = !fw::sensor::fanSnapshot().ready && fanMock::duty == 0;
        fanTask();
        ok &= fw::sensor::fanSnapshot().ready && reads == 1 && count("ledcWrite") == 1;
        now_ms = 999;
        fanTask();
        ok &= reads == 1;
        // Raw PWM and timestamps are the original policy, including 25% requests.
        const uint32_t samples[] = {2150, 2200, 2050, 2090, 2300, 2600, 1650};
        for (uint32_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
            now_ms = (i + 1) * 1000;
            mv = samples[i];
            fanTask();
            const auto fan = fw::sensor::fanSnapshot();
            ok &= fan.ready && fan.temperature == float(getTempNTC(mv)) &&
                fan.temperature == getFanTemperature() && fan.duty == getFanDuty() &&
                fan.temperature == TempNTC;
        }
        const std::vector<std::pair<unsigned long, int>> expected = {
            {0, 0}, {1000, 255}, {1500, 86}, {2000, 104}, {3000, 0},
            {4000, 0}, {5000, 145}, {6000, 255}, {7000, 0}
        };
        std::vector<std::pair<unsigned long, int>> actual;
        for (const auto &event : events)
            if (std::strcmp(event.kind, "ledcWrite") == 0)
                actual.emplace_back(event.time, event.value);
        ok &= actual == expected && reads == 8 && fanMock::attachCalls == 1 && !ioUnderSettings;
    } else if (test == "fan_failures") {
        static uint32_t mv = 2150;
        static unsigned reads;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = mv;
            ++reads;
            return pin == 14;
        };
        fanMock::failAttach = true;
        fw::sensor::fanInit();
        ok = !fw::sensor::fanSnapshot().ready && !fanMock::writeCalls;
        fanTask();
        ok &= fanMock::attachCalls == 2 && !fw::sensor::fanSnapshot().ready;
        fanMock::failAttach = false;
        now_ms = 999;
        fanTask();
        ok &= reads == 1 && fanMock::attachCalls == 2;
        now_ms = 1000;
        fanMock::failWriteCall = 1;
        fanTask(); // A failed spin-up must not delay or report duty.
        ok &= millis() == 1000 && !fw::sensor::fanSnapshot().ready &&
            fw::sensor::fanSnapshot().duty == 0 && fanMock::attachCalls == 3;
        now_ms = 2000;
        fanMock::failWriteCall = 3;
        fanTask(); // Spin-up succeeded, final duty command failed.
        ok &= millis() == 2500 && !fw::sensor::fanSnapshot().ready &&
            fw::sensor::fanSnapshot().duty == 100 && fanMock::duty == 255;
        now_ms = 2999;
        fanTask();
        ok &= fanMock::writeCalls == 3 && reads == 3;
        now_ms = 3000;
        fanTask();
        auto fan = fw::sensor::fanSnapshot();
        ok &= fan.ready && fan.duty == 34 && fanMock::duty == 86 && fanMock::attachCalls == 3;
        // Invalid input preserves the last good temperature and duty.
        now_ms = 4000;
        const unsigned writes = fanMock::writeCalls;
        mv = 0;
        fanTask();
        auto invalid = fw::sensor::fanSnapshot();
        ok &= !invalid.ready && invalid.duty == fan.duty &&
            invalid.temperature == fan.temperature && fanMock::writeCalls == writes;
        now_ms = 5000;
        mv = 3300;
        fanTask();
        invalid = fw::sensor::fanSnapshot();
        ok &= !invalid.ready && invalid.temperature == fan.temperature &&
            fanMock::writeCalls == writes;
        now_ms = 6000;
        mv = 1650;
        fanTask();
        fan = fw::sensor::fanSnapshot();
        ok &= fan.ready && fan.duty == 0 && fan.temperature == float(getTempNTC(mv));
        // Re-init after a failed zero must verify the output at the next sample.
        fanMock::failWriteCall = fanMock::writeCalls + 1;
        fw::sensor::fanInit();
        ok &= !fw::sensor::fanSnapshot().ready && fanMock::attachCalls == 3;
        now_ms = 6100;
        fanTask();
        ok &= fw::sensor::fanSnapshot().ready && fanMock::duty == 0 && !ioUnderSettings;
    } else if (test == "fan_ownership") {
        static uint32_t mv = 2600;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = mv;
            return pin == 14;
        };
        fanMock::replace(ESP32_BUS_TYPE_GPIO, "Other");
        fw::sensor::fanInit();
        fanTask();
        ok = !fw::sensor::fanSnapshot().ready && !fanMock::attachCalls && !fanMock::writeCalls;
        fanMock::replace(ESP32_BUS_TYPE_INIT);
        now_ms = 1000;
        fanMock::failTag = true;
        fanTask();
        ok &= !fw::sensor::fanSnapshot().ready && fanMock::detachCalls == 1 &&
            fanMock::type == ESP32_BUS_TYPE_INIT && !fanMock::writeCalls;
        fanMock::failTag = false;
        now_ms = 2000;
        fanTask();
        ok &= fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 100 &&
            fanMock::attachCalls == 2;
        // Foreign LEDC can reuse the same Arduino bus address.
        fanMock::replace(ESP32_BUS_TYPE_LEDC, "Other PWM");
        now_ms = 2100;
        fanTask();
        ok &= !fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 100;
        fanStop();
        now_ms = 3000;
        fanTask();
        ok &= !fw::sensor::fanSnapshot().ready && fanMock::attachCalls == 2 &&
            fanMock::writeCalls == 1 && fanMock::detachCalls == 1;
        fanMock::replace(ESP32_BUS_TYPE_INIT);
        mv = 1650;
        now_ms = 4000;
        fanTask();
        ok &= fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 0 &&
            fanMock::attachCalls == 3 && fanMock::writeCalls == 2;
        fanStop();
        ok &= !fw::sensor::fanSnapshot().ready && fanMock::writeCalls == 3;
    } else if (test == "fan_wrap") {
        static unsigned reads;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            ++reads;
            value = 1650;
            return pin == 14;
        };
        now_ms = UINT32_MAX - 500;
        fw::sensor::fanInit();
        fanTask();
        now_ms = UINT32_MAX - 1;
        fanTask();
        now_ms = 0;
        fanTask();
        now_ms = 498;
        fanTask();
        ok = reads == 1;
        now_ms = 499;
        fanTask();
        ok &= reads == 2 && fw::sensor::fanSnapshot().ready;
    } else if (test == "fan_handoff") {
        static bool requested, stoppedFan, woke, consistent = true;
        static unsigned stopWrites;
        static uint32_t stopTime;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = 2200;
            return pin == 14;
        };
        delay_hook = [] {
            if (!requested && fw::sensor::fanSnapshot().ready)
                requested = fw::sensor::requestPark();
            if (fw::sensor::parked()) {
                if (!stoppedFan) {
                    fanStop();
                    stoppedFan = true;
                    stopTime = millis();
                    stopWrites = fanMock::writeCalls;
                }
                consistent &= !fw::sensor::fanSnapshot().ready &&
                    fw::sensor::fanSnapshot().duty == 0 && fanMock::writeCalls == stopWrites;
                if (millis() - stopTime >= 500) {
                    fw::sensor::wake();
                    woke = true;
                }
            }
        };
        ok = workerFor(5000) && requested && stoppedFan && woke && consistent &&
            fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 41 &&
            fanMock::attachCalls == 1 && fanMock::duty == 104;
        fanMock::failWriteCall = fanMock::writeCalls + 1;
        fanStop();
        ok &= !fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 41;
        fw::sensor::fanInit();
        ok &= !fw::sensor::fanSnapshot().ready && fw::sensor::fanSnapshot().duty == 0 &&
            fanMock::attachCalls == 1;
    } else if (test == "analog_fan") {
        static unsigned calls;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &raw) {
            ++calls;
            raw = 2000;
            return pin == 14 && calls > 1;
        };
        TempNTC = 7.25F;
        now_ms = 1000;
        fanTask();
        ok = calls == 1 && TempNTC == 7.25F && count("ledcWrite") == 0;
        now_ms = 1999;
        fanTask();
        ok &= calls == 1;
        now_ms = 2000;
        fanTask();
        ok &= calls == 2 && TempNTC == float(getTempNTC(2000));
#endif
    } else if (test == "adc_failure_trigger" || test == "adc_failure_other") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 4, 2);
        setupRow(2, PORT_ADC, 5, 3);
        setupRow(3, PORT_ADC, 5, 4);
        initialize(true);
        const SensorData old = {15, 19, 21, 3, 9000, 8000, 11000, 0, true};
        sen[0] = sen[1] = sen[2] = sen[3] = old;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &) {
            delay(pin == 4 ? 7 : 11);
            return pin != 4;
        };
        now_ms = 12000;
        events.clear();
        const bool triggerFailed = test == "adc_failure_trigger";
        ok = sampleRow(triggerFailed ? 0 : 2) == !triggerFailed &&
            adcSensorReads() == std::vector<int>{4, 5};
        SensorData expected = old;
        expected.timeTick = triggerFailed ? 42018 : 42007;
        ok &= sameRuntime(sen[0], expected);
        expected.timeTick = 42007;
        ok &= sameRuntime(sen[1], expected);
        ok &= adcRuntime(sen[2], 1605, 12018, 3, 4, 1626, 19, 8000) &&
            adcRuntime(sen[3], 1605, 12018, 4, 4, 1626, 19, 8000) &&
            !workerCore.due(0, 42007) && workerCore.due(1, 42008);
        if (triggerFailed)
            ok &= !workerCore.due(0, 42018) && workerCore.due(0, 42019);

        // A failed physical pin is tried again only in a new transaction.
        fw::board::adcReadHook = nullptr;
        events.clear();
        now_ms = 42019;
        ok &= sampleRow(0) && adcSensorReads() == std::vector<int>{4, 5} &&
            adcRuntime(sen[0], 1604, 42019, 1, 4, 1625, 19, 8000) &&
            adcRuntime(sen[1], 1604, 42019, 2, 4, 1625, 19, 8000);
    } else if (test == "adc_ntc_range") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 4, 2);
        setupRow(2, PORT_ADC, 5, 3);
        setupRow(3, PORT_ADC, 5, 4);
        setupRow(4, PORT_ADC, 6, 5);
        setupRow(5, PORT_ADC, 7, 6);
        setupRow(6, PORT_ADC, 8, 7);
        setupRow(7, PORT_ADC, 9, 8);
        setupRow(8, PORT_ADC, 9, 9);
        config.sensor[0].type = SENSOR_TEMPERATURE;
        config.sensor[2].type = SENSOR_WATER_TEMPERATURE;
        config.sensor[4].type = SENSOR_TEMPERATURE;
        config.sensor[5].enable = false;
        config.sensor[6].type = SENSOR_RAIN;
        config.sensor[7].type = SENSOR_WATER_TEMPERATURE;
        initialize(true);
        const auto disabled = sen[5];
        const auto unsupported = sen[6];
        TempNTC = 12.5f;
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = pin == 4 ? 0 : (pin == 9 ? 3301 : 3300);
            return pin != 6;
        };
        now_ms = 12000;
        events.clear();
        ok = !sampleRow(0) && adcSensorReads() == std::vector<int>{4, 5, 6, 9} &&
            !sen[0].visable && sen[0].timeTick == 42000 &&
            adcRuntime(sen[1], 0, 12000, 2, 1, 0) &&
            !sen[2].visable && sen[2].timeTick == 42000 &&
            adcRuntime(sen[3], 3300, 12000, 4, 1, 3300) &&
            !sen[4].visable && sen[4].timeTick == 42000 &&
            sameRuntime(disabled, sen[5]) && sameRuntime(unsupported, sen[6]) &&
            !sen[7].visable && sen[7].timeTick == 42000 &&
            adcRuntime(sen[8], 3301, 12000, 9, 1, 3301) &&
            TempNTC == 12.5f;
        events.clear();
        ok &= sampleRow(6) && adcSensorReads().empty() && !sen[6].visable &&
            sen[6].timeTick == 19000;
    } else if (test == "adc_unsupported_trigger") {
        setupRow(0, PORT_ADC, 8, 1);
        setupRow(1, PORT_ADC, 4, 2);
        setupRow(2, PORT_ADC, 5, 3);
        config.sensor[0].type = SENSOR_RAIN;
        initialize(true);
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &value) {
            value = 0;
            return pin != 4;
        };
        now_ms = 12000;
        events.clear();
        ok = sampleRow(0) && adcSensorReads() == std::vector<int>{4, 5} &&
            !sen[0].visable && sen[0].timeTick == 13000 &&
            !sen[1].visable && sen[1].timeTick == 42000 &&
            adcRuntime(sen[2], 0, 12000, 3, 1, 0);
    } else if (test == "adc_full_address") {
        setupRow(0, PORT_ADC, 260, 1);
        setupRow(1, PORT_ADC, 4, 2);
        setupRow(2, PORT_ADC, 260, 3);
        initialize(true);
        now_ms = 12000;
        events.clear();
        ok = !sampleRow(0) && adcSensorReads() == std::vector<int>{260, 4} &&
            !sen[0].visable && sen[0].timeTick == 42000 &&
            adcRuntime(sen[1], 1604, 12000, 2, 1, 1604) &&
            !sen[2].visable && sen[2].timeTick == 42000;
    } else if (test == "adc_failure_snapshot" || test == "adc_failure_reset") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 5, 5);
        static const bool reset = test == "adc_failure_reset";
        fw::board::adcReadHook = [](uint16_t pin, uint32_t &) {
            return pin != 4;
        };
        io_hook = [](const char *point, int pin) {
            if (mutated || std::strcmp(point, "adc") || pin != 4)
                return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit)
                return;
            mutationSucceeded = true;
            config.sensor[0].address = 7;
            config.sensor[0].eqns[1] = 2;
            config.sensor[1].eqns[1] = 3;
            if (reset) {
                fw::sensor::requestReset();
                edit.save();
            }
        };
        delay_hook = captureBoundary;
        const bool stopped = workerFor(21800);
        ok = stopped && mutationSucceeded && boundaryCaptured && !ioUnderSettings &&
            !atBoundary[0].visable && atBoundary[0].timeTick == 41200 &&
            adcRuntime(atBoundary[1], 1605, 11200, 5, 1, 1605) &&
            count("adc", 4) == 1 && count("adc", 7) >= 1 &&
            sen[0].visable && sen[0].sample == 3214 &&
            sen[1].visable && sen[1].sample == 4815;
    } else if (test == "adc_same_pin") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 4, 1);
        config.sensor[1].eqns[1] = 2;
        bool stopped = workerFor(11800);
        ok = stopped && adcSensorReads() == std::vector<int>{4} &&
            adcRuntime(sen[0], 1604, 11200, 1, 1, 1604) &&
            adcRuntime(sen[1], 3208, 11200, 1, 1, 3208);
    } else if (test == "adc_cadence") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 5, 5);
        bool stopped = workerFor(16100);
        ok = stopped && adcSensorReads() == std::vector<int>{4, 5, 4, 4, 4, 4} &&
            adcRuntime(sen[0], 1604, 15600, 1, 5, 8020) &&
            adcRuntime(sen[1], 1605, 11200, 5, 1, 1605);
    } else if (test == "adc_same_pin_cadence") {
        setupRow(0, PORT_ADC, 4, 5);
        setupRow(1, PORT_ADC, 4, 1);
        setupRow(2, PORT_ADC, 5, 2);
        config.sensor[0].eqns[1] = 2;
        config.sensor[1].averagerate = 2;
        bool stopped = workerFor(16100);
        ok = stopped && adcSensorReads() == std::vector<int>{4, 5, 4, 5, 4, 4, 5, 4} &&
            adcRuntime(sen[0], 3208, 11200, 5, 1, 3208) &&
            adcRuntime(sen[1], 1604, 15600, 1, 0, 0, 1604, 15600) &&
            adcRuntime(sen[2], 1605, 15400, 2, 3, 4815);
    } else if (test == "adc_group_rows") {
        const int pins[] = {4, 5, 6, 5, 7, 8, 9, 6, 10, 11};
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            setupRow(i, PORT_ADC, pins[i], i + 1);
        config.sensor[3].type = SENSOR_WATER_TEMPERATURE;
        config.sensor[3].eqns[1] = 2;
        config.sensor[4].enable = false;
        config.sensor[5].type = SENSOR_RAIN;
        delay_hook = [] {
            if (millis() == 11200)
                sen[0].timeTick = 18000;
        };
        bool stopped = workerFor(11800);
#if defined(T_BEAM_S3_1W)
        constexpr double beta = 3380;
        const double resistance = 10000.0 * (3300 - 1605) / 1605;
#else
        constexpr double beta = 3950;
        const double resistance = 10000.0 * 1605 / (3300 - 1605);
#endif
        const float ntc = 1 / (1 / 298.15 + std::log(resistance / 10000.0) / beta) - 273.15F;
        ok = stopped && adcSensorReads() == std::vector<int>{5, 6, 9, 10, 11} &&
            !sen[0].visable && sen[0].timeTick == 18000 &&
            !sen[4].visable && sen[4].timeTick == 11100 &&
            !sen[5].visable && sen[5].timeTick == 17200;
        for (int i : {1, 2, 3, 6, 7, 8, 9}) {
            const double sample = i == 3 ? 2.0 * ntc : 1600 + pins[i];
            ok &= adcRuntime(sen[i], sample, 11200, i + 1, 1, sample);
        }
        ok &= TempNTC == ntc;
    } else if (test == "adc_max_rows") {
        std::vector<int> expected;
        for (int i = 0; i < SENSOR_NUMBER; ++i) {
            setupRow(i, PORT_ADC, i + 4, i + 1);
            expected.push_back(i + 4);
        }
        bool stopped = workerFor(11800);
        ok = stopped && adcSensorReads() == expected;
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            ok &= adcRuntime(sen[i], 1604 + i, 11200, i + 1, 1, 1604 + i);
    } else if (test == "adc_scan_wrap" || test == "adc_failure_wrap") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 5, 1);
        setupRow(2, PORT_ADC, 4, 1);
        const bool failure = test == "adc_failure_wrap";
        if (failure) {
            fw::board::adcReadHook = [](uint16_t pin, uint32_t &) {
                return pin != 4;
            };
        }
        delay_hook = [] {
            if (millis() == 11200) {
                now_ms = UINT32_MAX - 500;
                stop_ms = UINT32_MAX - 400;
                // The jump stands for a run of 49 days: the rows are due just before it.
                for (auto &row : sen)
                    row.timeTick = UINT32_MAX - 501;
            }
        };
        bool stopped = workerFor(11800);
        ok = stopped && adcSensorReads() == std::vector<int>{4, 5};
        for (int i = 0; i < 3; ++i) {
            const double sample = i == 1 ? 1605 : 1604;
            if (failure && i != 1)
                ok &= !sen[i].visable && sen[i].timeTick == 29499;
            else
                ok &= adcRuntime(sen[i], sample, UINT32_MAX - 500, 1, 0, 0, sample, UINT32_MAX - 500);
        }
    } else if (test == "adc_commit" || test == "adc_post_reset" || test == "adc_post_next" || test == "adc_commit_next" || test == "adc_reload_next") {
        setupRow(0, PORT_ADC, 4, 1);
        setupRow(1, PORT_ADC, 5, 5);
        setupRow(2, PORT_ADC, 6, 2);
        config.sensor[2].enable = false;
        static bool postReset = test == "adc_post_reset" || test == "adc_post_next";
        static bool reload = test == "adc_reload_next";
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "adc") || arg != 4) return;
            mutated = true;
            const auto changeRows = [](Configuration &settings) {
                settings.sensor[0].address = 7;
                settings.sensor[0].eqns[1] = 2;
                settings.sensor[0].samplerate = 3;
                settings.sensor[1].enable = false;
                settings.sensor[2].enable = true;
            };
            if (reload) {
                reloadConfig = config;
                changeRows(reloadConfig);
                mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
                return;
            }
            fw::settings::Edit edit;
            if (!edit) return;
            mutationSucceeded = true;
            changeRows(config);
            if (postReset) {
                fw::sensor::requestReset();
                edit.save();
            }
        };
        delay_hook = captureBoundary;
        bool stopped = workerFor(test == "adc_post_next" || test == "adc_commit_next" || test == "adc_reload_next" ? 21800 : 11800);
        showBoundary();
        ok = stopped && mutationSucceeded && boundaryCaptured && !ioUnderSettings &&
            count("adc", 4) == 1 && count("adc", 5) == 1 && count("adc", 6) == 0 &&
            sameSample(atBoundary[0], 1604, 1) && sameSample(atBoundary[1], 1605, 5) &&
            !atBoundary[2].visable;
        if (test == "adc_commit_next" || test == "adc_reload_next") {
            ok = stopped && mutationSucceeded && !ioUnderSettings &&
                sen[0].visable && sen[0].sample == 3214 && sen[0].counter > 0 &&
                sen[0].sum == 3214 * sen[0].counter &&
                sen[2].visable && sen[2].sample == 1606 && !sen[1].visable;
        } else if (test == "adc_post_next") {
            ok = stopped && mutationSucceeded && !ioUnderSettings &&
                sameSample(sen[0], 3214, 3) && sameSample(sen[2], 1606, 2) &&
                sen[0].sum == 3214 && sen[2].sum == 1606 && !sen[1].visable &&
                count("adc", 7) == 1;
        } else if (postReset) {
            ok = ok && !sen[0].visable && !sen[1].visable && !sen[2].visable &&
                sen[0].counter == 0 && sen[0].sum == 0 && sen[0].timeSample == 0;
        }
    } else if (test == "reset_during_ads") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_ADC, 4, 1);
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.read") || arg != 1) return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit) return;
            mutationSucceeded = true;
            fw::sensor::requestReset();
            edit.save();
        };
        delay_hook = captureBoundary;
        bool stopped = workerFor(11800);
        showBoundary();
        ok = stopped && mutationSucceeded && count("ads.read", 0, 1) == 1 &&
            count("adc", 4) == 0 && !sen[0].visable && !sen[1].visable &&
            sen[0].sum == 0 && sen[0].counter == 0 && !ioUnderSettings;
    } else if (test == "mb_aba" || test == "mb_aba_cycles") {
        setupModbus();
        static Configuration initial = config;
        static int stage = 0;
        static int cycles = 0;
        io_hook = [](const char *point, int arg) {
            if (arg != 5) return;
            if (!stage && !std::strcmp(point, "mb.flush")) {
                fw::settings::Edit edit;
                if (!edit) return;
                config.modbus_de_gpio = 21;
                config.modbus_channel = 1;
                config.sensor[0].eqns[1] = 3;
                config.sensor[0].address = 6;
                ++stage;
            } else if (stage == 1 && !std::strcmp(point, "mb.response")) {
                fw::settings::Edit edit;
                if (!edit) return;
                config = initial;
                stage = 0;
                ++cycles;
            }
        };
        bool many = test == "mb_aba_cycles";
        bool stopped = workerFor(many ? 25000 : 11800);
        ok = stopped && stage == 0 && cycles >= (many ? 12 : 1) &&
            count("mb.read", 5, 6) == cycles &&
            count("write", 20, 1) == cycles && count("write", 20, 0) >= cycles &&
            deReleasedOnSamePin(20) && count("write", 21, 0) == 0 &&
            sen[0].visable && sen[0].sample == 100 &&
            sen[0].sum == cycles * 100 && sen[0].counter == uint32_t(cycles) &&
            sen[1].visable && sen[1].sample == 101 &&
            sen[1].sum == cycles * 101 && sen[1].counter == uint32_t(cycles);
    } else if (test == "mb_alternating") {
        setupModbus();
        config.sensor[1].enable = false;
        config.sensor[0].averagerate = 600;
        static int rounds = 0;
        static bool allSamples = true;
        static unsigned long lastSample = 0;
        delay_hook = [] {
            if (!sen[0].visable || rounds == 12 || sen[0].timeSample == lastSample) return;
            lastSample = sen[0].timeSample;
            const bool usingA = rounds % 2 == 0;
            const double expected = usingA ? 100 : 600;
            allSamples = allSamples && sameSample(sen[0], expected, 1) && sen[0].sum == expected;
            ++rounds;
            fw::settings::Edit edit;
            if (!edit) { allSamples = false; return; }
            config.modbus_de_gpio = usingA ? 21 : 20;
            config.modbus_channel = usingA && ARDUINO_USB_CDC_ON_BOOT ? 1 : 2;
            config.sensor[0].eqns[1] = usingA ? 3 : 1;
            config.sensor[0].address = usingA ? 6 : 5;
        };
        bool stopped = workerFor(124000);
        ok = stopped && rounds == 12 && allSamples && !ioUnderSettings &&
            count("mb.read", 5, 6) == 6 && count("mb.read", 6, 6) == 6 &&
            count("write", 20, 1) == 6 && count("write", 20, 0) >= 6 &&
            count("write", 21, 1) == 6 && count("write", 21, 0) >= 6;
    } else if (test == "mb_de_transport_off" || test == "mb_de_transport_disable" ||
               test == "mb_de_transport_enable") {
        const bool initiallyEnabled = test == "mb_de_transport_disable";
        const bool toggles = test != "mb_de_transport_off";
        setupModbus(20, initiallyEnabled);
        if (initiallyEnabled) {
            io_hook = [](const char *point, int arg) {
                if (mutated || std::strcmp(point, "mb.flush") || arg != 5) return;
                fw::settings::Edit edit;
                mutated = true;
                if (!edit) return;
                mutationSucceeded = true;
                config.modbus_enable = false;
            };
            delay_hook = captureBoundary;
        } else if (toggles) {
            delay_hook = [] {
                if (mutated || millis() < 11700) return;
                fw::settings::Edit edit;
                mutated = true;
                if (!edit) return;
                mutationSucceeded = true;
                config.modbus_enable = true;
            };
        }
        bool stopped = workerFor(toggles ? 23500 : 13500);
        ok = stopped && !ioUnderSettings &&
            count("write", -1) == 0 && count("write", 255) == 0;
        if (initiallyEnabled) {
            ok = ok && mutationSucceeded && boundaryCaptured && sameSample(atBoundary[0], 100, 1) &&
                sameSample(atBoundary[1], 101, 2) && count("mb.read", 5, 6) == 1 &&
                count("write", 20, 1) == 1 && deReleasedOnSamePin(20) &&
                !sen[0].visable && !sen[1].visable;
        } else if (toggles) {
            ok = ok && mutationSucceeded && count("mb.read", 5, 6) >= 1 &&
                count("write", 20, 1) == count("mb.read", 5, 6) && deReleasedOnSamePin(20) &&
                sen[0].visable && sen[0].sample == 100;
        } else {
            ok = ok && count("mb.read") == 0 && count("mb.begin") == 0 &&
                count("pin.mode", 20) == 0 && count("write", 20) == 0;
        }
    } else if (test == "mb_enable_de") {
        setupModbus(-1);
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "mb.flush") || arg != 5) return;
            fw::settings::Edit edit;
            mutated = true;
            if (!edit) return;
            mutationSucceeded = true;
            config.modbus_de_gpio = 21;
        };
        bool stopped = workerFor(24500);
        ok = stopped && mutationSucceeded && count("mb.read", 5, 6) >= 2 &&
            count("write", 21, 1) >= 1 && deReleasedOnSamePin(21) &&
            count("write", 20, 1) == 0 && count("write", -1, 1) == 0;
    } else if (test == "name_only" || test == "unit_only" || test == "unrelated_edit" ||
               test == "row_identity" || test == "row_coeff" || test == "rate_only" ||
               test == "label_padding") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 3);
        config.sensor[0].averagerate = 1;
        std::strcpy(config.sensor[0].parm, "Input");
        std::strcpy(config.sensor[0].unit, "mV");
        setupRow(1, PORT_CNT_1, 8, 3);
        config.sensor[1].type = SENSOR_CURRENT;
        static std::string operation = test;
        delay_hook = [] {
            if (!mutated && sen[0].visable && sen[1].visable) {
                for (int i = 0; i < SENSOR_NUMBER; ++i) atBoundary[i] = sen[i];
                boundaryCaptured = true;
                mutated = true;
                fw::settings::Edit edit;
                if (!edit) return;
                mutationSucceeded = true;
                if (operation == "name_only") std::strcpy(config.sensor[0].parm, "Backup");
                else if (operation == "unit_only") std::strcpy(config.sensor[0].unit, "V");
                else if (operation == "rate_only") config.sensor[0].samplerate = 8;
                else if (operation == "label_padding") {
                    config.sensor[0].parm[14] = 'Q';
                    config.sensor[0].unit[9] = 'R';
                }
                else if (operation == "unrelated_edit") config.wx_flage ^= 1;
                else if (operation == "row_identity") config.sensor[0].address = 2;
                else config.sensor[0].eqns[1] = 3;
            }
            if (millis() == 1200) pulsePin(8, 5);
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && boundaryCaptured && sameRuntime(atBoundary[1], sen[1]) &&
            atBoundary[0].average > 0;
        if (test == "row_identity" || test == "row_coeff" || test == "unit_only") {
            ok = ok && !sen[0].visable && sen[0].sample == 0 && sen[0].average == 0 &&
                sen[0].sum == 0 && sen[0].counter == 0 && sen[0].timeAvg == 0 && sen[0].timeSample == 0;
        } else {
            ok = ok && sameRuntime(atBoundary[0], sen[0]);
        }
    } else if (test == "cold_writer") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        static fw::settings::Edit *writer = new fw::settings::Edit;
        if (!*writer) return 2;
        simulatedExternalWriter = true;
        static bool blocked = false;
        delay_hook = [] {
            if (millis() == 1500) {
                blocked = count("ads.begin") == 0 && !sen[0].visable;
#if defined(T_BEAM_S3_1W)
                blocked = blocked && count("ledcAttach", 41) == 1 &&
                    count("adc", 14) >= 1;
#endif
                delete writer;
                writer = nullptr;
                simulatedExternalWriter = false;
            }
        };
        const bool stopped = workerFor(11800);
        ok = stopped && blocked && !writer && count("ads.begin", 0) == 1 &&
            count("ads.read", 0, 1) == 1 && sen[0].visable &&
            sen[0].timeSample == 11600 && !ioUnderSettings;
        for (const Event &event : events)
            if (!std::strcmp(event.kind, "ads.begin")) ok &= event.time == 1500;
    } else if (test == "cancel_after_ack") {
        setupModbus();
        setupRow(2, PORT_CNT_0, 8, 1);
        static bool safe = false, cancelled = false;
        io_hook = [](const char *point, int arg) {
            if (!mutated && !std::strcmp(point, "mb.flush") && arg == 5)
                mutated = fw::sensor::requestPark();
        };
        delay_hook = [] {
            if (fw::sensor::parked()) {
                safe = workerCore.phase() == fw::sensor::WorkerPhase::Parked &&
                    !fw::bus::modbusActive && !modbus.pre && !modbus.post &&
                    deReleasedOnSamePin(20) && sen[0].timeSample == 11200 &&
                    sen[0].timeTick == 12200 && sen[1].timeTick == 13200;
                fw::sensor::cancelPark();
                cancelled = !fw::sensor::parked();
            }
        };
        const bool stopped = workerFor(12400);
        ok = stopped && mutated && safe && cancelled &&
            workerCore.phase() == fw::sensor::WorkerPhase::Ready &&
            count("attachInterrupt", 8) == 1 && count("mb.read", 5, 6) == 2 &&
            count("write", 20, 1) == 2 && sen[0].timeSample == 12300 &&
            sen[1].timeSample == 12300 && sen[2].timeSample == 11300 &&
            sen[2].timeTick == 12300;
    } else if (test == "completed_transaction_tick") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_LOGIC, 8, 1);
        delay_hook = [] {
            if (millis() == 11200) sen[1].timeTick = millis();
        };
        io_hook = [](const char *point, int) {
            if (!mutated && !std::strcmp(point, "ads.read")) {
                mutated = true;
                now_ms += 50;
            }
        };
        const bool stopped = workerFor(11500);
        ok = stopped && mutated && count("ads.read", 0, 1) == 1 &&
            sen[0].visable && sen[0].timeSample == 11250 && sen[0].timeTick == 12250 &&
            sen[1].visable && sen[1].timeSample == 11350 && sen[1].timeTick == 12350;
    } else if (test == "empty_read_refresh") {
        setupModbus();
        config.sensor[0].type = SENSOR_VOLTAGE;
        setupRow(1, PORT_ADC, 4, 1);
        static fw::settings::Edit *writer = nullptr;
        io_hook = [](const char *point, int arg) {
            if (!mutated && !std::strcmp(point, "mb.flush") && arg == 5) {
                mutated = true;
                writer = new fw::settings::Edit;
                mutationSucceeded = bool(*writer);
                simulatedExternalWriter = mutationSucceeded;
            }
        };
        delay_hook = [] {
            if (writer && millis() == 11400) {
                delete writer;
                writer = nullptr;
                simulatedExternalWriter = false;
            }
        };
        const bool stopped = workerFor(11500);
        ok = stopped && mutated && mutationSucceeded && !writer && !ioUnderSettings &&
            count("mb.read", 5, 6) == 1 && deReleasedOnSamePin(20) &&
            !sen[0].visable && sen[0].timeTick == 12200 &&
            count("adc", 4) == 1 && sen[1].visable && sen[1].timeSample == 11400;
    } else if (test == "dead_sensor_latch") {
        using namespace fw::sensor;
        static bool dead = false;
        fw::board::adcReadHook = [](uint16_t, uint32_t &) { return !dead; };
        setupRow(0, PORT_ADC, 4, 1);
        initialize(true);
        ok = sampleRow(0);
        SensorSnapshot snapshot;
        ok &= copyCurrent(snapshot) == SnapshotStatus::Ok && snapshot.value.current(millis()) == 1;
        const uint32_t sampled = snapshot.value.rows[0].sampledMs;
        const auto seq = snapshot.value.rows[0].sampleSeq;
        // millis() came round: the age of the sample looks small again.
        const uint32_t wrapped = sampled + 100;
        dead = true;
        ok &= !sampleRow(0) && copyCurrent(snapshot) == SnapshotStatus::Ok &&
            snapshot.value.current(wrapped) == 1; // One failure alone hides nothing.
        ok &= !sampleRow(0) && copyCurrent(snapshot) == SnapshotStatus::Ok &&
            millis() - sampled > 31000 && snapshot.value.rows[0].overdue(wrapped) &&
            !snapshot.value.current(wrapped) && snapshot.value.valid(0) &&
            snapshot.value.rows[0].sampleSeq == seq;
        dead = false;
        ok &= sampleRow(0) && copyCurrent(snapshot) == SnapshotStatus::Ok &&
            snapshot.value.current(millis()) == 1;
    } else if (test == "stale_reading") {
        using namespace fw::sensor;
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        initialize(true);
        now_ms = sen[0].timeTick + 1;
        const SensorInputs inputs = activeInputs;
        Ticket first{};
        ok = workerCore.issueRead(0, millis(), measurementTargets(inputs, 0), millis(), first);
        const Reading firstReading(inputs, workerCore, first);
        ok &= readDevice(firstReading);
        const SensorData measured = sen[0];
        ok &= !firstReading.publishRaw(0, 9) && !firstReading.publishRaw(-1, 9) &&
            !firstReading.publishRaw(SENSOR_NUMBER, 9) && !firstReading.publishRaw(1, 9) &&
            !firstReading.fail(0) && !firstReading.fail(-1) &&
            !firstReading.fail(SENSOR_NUMBER) && !firstReading.fail(1) &&
            sameRuntime(measured, sen[0]) && !sen[1].visable;
        ok &= workerCore.finishRead(first, inputs.sensor[0].samplerate, true, millis());
        ok &= !firstReading.publishRaw(0, 9) && !firstReading.fail(0);
        {
            fw::settings::Edit edit;
            config.sensor[0].eqns[1] = 2;
        }
        ok &= loadInputs();
        now_ms = sen[0].timeTick + 1;
        Ticket second{};
        ok &= workerCore.issueRead(0, millis(), measurementTargets(activeInputs, 0), millis(), second) &&
            second.sequence != first.sequence && second.generation != first.generation;
        const SensorData pending = sen[0];
        ok &= !firstReading.publishRaw(0, 9) && !firstReading.fail(0) &&
            !workerCore.finishRead(first, inputs.sensor[0].samplerate, false, millis()) &&
            workerCore.phase() == WorkerPhase::ReadPending && sameRuntime(pending, sen[0]);
        const Reading secondReading(activeInputs, workerCore, second);
        ok &= readDevice(secondReading);
        ok &= workerCore.finishRead(second, activeInputs.sensor[0].samplerate, true, millis()) &&
            count("ads.read", 0, 1) == 2 && sen[0].sample == measured.sample * 2;
    } else if (test == "settings_contention") {
        setupRow(0, PORT_ADC, 4, 1);
        static bool held = false, released = false;
        static fw::settings::Edit *writer = nullptr;
        delay_hook = [] {
            if (!held && millis() >= 11000) {
                held = true;
                writer = new fw::settings::Edit;
                if (!*writer) return;
                simulatedExternalWriter = true;
            } else if (held && !released && millis() >= 11500) {
                released = true;
                delete writer;
                writer = nullptr;
                simulatedExternalWriter = false;
            }
        };
        bool stopped = workerFor(11900);
        ok = stopped && released && count("adc", 4) == 1 &&
            sen[0].visable && sen[0].timeSample >= 11500 && !ioUnderSettings;
    } else if (test == "post_during_init") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_CNT_0, 8, 1);
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            {
                fw::settings::Edit edit;
                if (!edit) return;
                config.sensor[1].address = 9;
                fw::sensor::requestReset();
                edit.save();
            }
            {
                fw::settings::Edit edit;
                if (!edit) return;
                config.sensor[1].address = 10;
                fw::sensor::requestReset();
                edit.save();
                mutationSucceeded = true;
            }
        };
        bool stopped = workerFor(1500);
        ok = stopped && mutationSucceeded && count("attachInterrupt", 8) == 0 &&
            count("attachInterrupt", 9) == 0 && count("attachInterrupt", 10) == 1 &&
            sen[0].timeTick > 11100 && sen[1].timeTick == sen[0].timeTick &&
            !sen[0].visable && !sen[1].visable;
    } else if (test == "post_during_init_pulse" || test == "failed_post_during_init") {
        sensor_test::adsMock[0].present = test != "failed_post_during_init";
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_CNT_0, 8, 1);
        config.sensor[1].type = SENSOR_RAIN;
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit) return;
            config.sensor[1].address = 10;
            fw::sensor::requestReset();
            mutationSucceeded = edit.save();
        };
        delay_hook = [] {
            if (millis() == 1800) {
                pulsePin(8, 3);
                pulsePin(10, 2);
            }
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && count("attachInterrupt", 8) == 0 &&
            count("ads.begin", 0) == (test == "failed_post_during_init" ? 3 : 1) &&
            count("attachInterrupt", 10) == 1 && sen[1].visable && sen[1].sample == 2 &&
            sen[0].visable == (test != "failed_post_during_init") &&
            count("ads.read", 0) == (test != "failed_post_during_init");
    } else if (test == "post_during_init_si") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_SI7021_I2C0, 0x40, 1);
        config.sensor[1].type = SENSOR_TEMPERATURE;
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit) return;
            config.sensor[1].port = PORT_SI7021_I2C1;
            fw::sensor::requestReset();
            mutationSucceeded = edit.save();
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && count("si.begin", 0) == 0 && count("si.begin", 1) == 1 &&
            count("si.read", 0) == 0 && count("si.read", 1) == 1 &&
            unlocked("si.begin") == 0 && unlocked("si.read") == 0 &&
            sameSample(sen[1], 25, 1) && sen[1].timeSample == 11300;
    } else if (test == "edit_during_init_pulse" || test == "reload_during_init_pulse" ||
               test == "writer_during_init_pulse" || test == "writer_post_during_init" ||
               test == "unrelated_during_init") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_CNT_0, 8, 1);
        config.sensor[1].type = SENSOR_RAIN;
        static const bool reload = test == "reload_during_init_pulse";
        static const bool post = test == "writer_post_during_init";
        static const bool hold = test == "writer_during_init_pulse" || post;
        static const bool unrelated = test == "unrelated_during_init";
        static fw::settings::Edit *writer = nullptr;
        static bool released = false;
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            if (reload) {
                reloadConfig = config;
                reloadConfig.sensor[1].address = 10;
                mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
            } else if (hold) {
                writer = new fw::settings::Edit;
                if (!*writer) return;
                config.sensor[1].address = 10;
                if (post) fw::sensor::requestReset();
                simulatedExternalWriter = true;
                mutationSucceeded = true;
            } else {
                fw::settings::Edit edit;
                if (!edit) return;
                if (unrelated) config.wx_flage ^= 1;
                else config.sensor[1].address = 10;
                mutationSucceeded = edit.save();
            }
        };
        delay_hook = [] {
            if (writer && millis() >= 1400) {
                delete writer;
                writer = nullptr;
                simulatedExternalWriter = false;
                released = true;
            }
            if (millis() == 1800) {
                pulsePin(8, 3);
                pulsePin(10, 2);
            }
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && !ioUnderSettings && !writer && (!hold || released) &&
            count("ads.begin", 0) == 1 && sen[1].visable &&
            count("attachInterrupt", 8) == int(unrelated) && count("attachInterrupt", 10) == int(!unrelated) &&
            sen[1].sample == (unrelated ? 3 : 2);
        if (hold) {
            for (const Event &event : events) {
                if (!std::strcmp(event.kind, "attachInterrupt") && event.bus == 10)
                    ok = ok && event.time >= 1400;
            }
        }
        // The unchanged ADS row keeps the original full-init deadline while
        // the pending row waits for settings. Only a new POST resets it.
        ok = ok && sen[0].timeSample == (post ? 11500 : 11200);
    } else if (test == "edit_during_init_si" || test == "reload_during_init_si") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        setupRow(1, PORT_SI7021_I2C0, 0x40, 1);
        config.sensor[1].type = SENSOR_TEMPERATURE;
        static const bool reload = test == "reload_during_init_si";
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            if (reload) {
                reloadConfig = config;
                reloadConfig.sensor[1].port = PORT_SI7021_I2C1;
                mutationSucceeded = fw::settings::reload() == fw::settings::ReloadResult::Loaded;
            } else {
                fw::settings::Edit edit;
                if (!edit) return;
                config.sensor[1].port = PORT_SI7021_I2C1;
                mutationSucceeded = edit.save();
            }
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && !ioUnderSettings && count("ads.begin", 0) == 1 &&
            count("si.begin", 0) == 0 && count("si.begin", 1) == 1 &&
            count("si.read", 0) == 0 && count("si.read", 1) == 1 &&
            unlocked("si.begin") == 0 && unlocked("si.read") == 0 &&
            sameSample(sen[1], 25, 1) && sen[1].timeSample == 11200;
    } else if (test == "enable_earlier_row_init") {
        setupRow(0, PORT_CNT_0, 8, 1);
        config.sensor[0].type = SENSOR_RAIN;
        config.sensor[0].enable = false;
        setupRow(1, PORT_ADS1115_I2C0, 1, 1);
        io_hook = [](const char *point, int arg) {
            if (mutated || std::strcmp(point, "ads.begin") || arg != 0) return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit) return;
            config.sensor[0].enable = true;
            mutationSucceeded = edit.save();
        };
        delay_hook = [] {
            if (millis() == 1800) pulsePin(8, 3);
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && !ioUnderSettings && count("ads.begin", 0) == 1 && count("attachInterrupt", 8) == 1 &&
            sen[0].visable && sen[0].sample == 3;
    } else if (test == "ads_wake") {
        setupRow(0, PORT_ADS1115_I2C0, 1, 1);
        delay_hook = [] {
            if (millis() == 10800) mutationSucceeded = fw::sensor::requestPark();
            if (millis() == 11500 && fw::sensor::parked()) {
                sensorInvalidate();
                fw::sensor::wake();
            }
        };
        const bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && count("ads.begin", 0, 0x48) == 2 &&
            count("ads.preflight", 0) == 1 && count("ads.read", 0, 1) == 1 && sen[0].visable &&
            sen[0].timeSample == 11500 && sen[0].timeTick == 12500;
    } else if (test == "warm_due") {
        setupRow(0, PORT_ADC, 4, 1);
        delay_hook = [] {
            if (millis() == 10800) mutationSucceeded = fw::sensor::requestPark();
            if (millis() == 11500 && fw::sensor::parked()) {
                sensorInvalidate();
                fw::sensor::wake();
            }
        };
        bool stopped = workerFor(11800);
        ok = stopped && mutationSucceeded && sameSample(sen[0], 1604, 1) &&
            sen[0].timeSample == 11500 && sen[0].timeTick == 12500;
    } else if (test == "rain_wx_cal_post_ch0" || test == "rain_wx_cal_post_ch1") {
        static int pin = test == "rain_wx_cal_post_ch0" ? 8 : 9;
        setupRow(0, pin == 8 ? PORT_CNT_0 : PORT_CNT_1, pin, 1);
        config.sensor[0].type = SENSOR_RAIN;
        config.sensor[0].averagerate = 1;
        config.sensor[0].eqns[1] = 2;
        std::strcpy(config.sensor[0].unit, "mm");
        config.wx_sensor_enable[4] = true;
        config.wx_sensor_ch[4] = 1;
        config.wx_interval = 0;
        static fw::wx::History history{};
        static fw::wx::Summary summary{};
        static uint32_t rainCycle = 0;
        static fw::wx::RainEntry entries[fw::wx::rainCapacity]{};
        static WeatherData weather{};
        // One weather cycle from the published snapshot, as taskAPRS runs it.
        static const auto collectRain = [](int64_t seconds) {
            fw::wx::Plan plan{};
            plan.fields[4] = {config.wx_sensor_ch[4], false};
            SensorSnapshot input{};
            if (copyCurrent(input) != SnapshotStatus::Ok)
                return false;
            const bool advanced = fw::wx::advance(history, summary, plan, input,
                                                  {++rainCycle, seconds, 2023317, entries});
            fw::wx::project(weather, summary, plan, input, fw::wx::Report::Aprs);
            return advanced;
        };
        static int stage = 0;
        static bool recordedFirst = false;
        static bool collectedSecond = false;
        delay_hook = [] {
            if (stage == 0 && interrupts[pin]) {
                pulsePin(pin, 3);
                stage = 1;
            }
            if (stage == 1 && sen[0].visable) {
                recordedFirst = collectRain(1700000000) && sen[0].sample == 6 &&
                    weather.rain24hr == 6 && weather.rainmidnight == 6;
                fw::settings::Edit edit;
                if (!edit) return;
                config.sensor[0].eqns[1] = 3;
                fw::sensor::requestReset();
                mutationSucceeded = edit.save();
                pulsePin(pin, 2);
                stage = 2;
                return;
            }
            // The snapshot is withdrawn when the worker stops, so the second
            // cycle reads it while the worker still runs.
            SensorSnapshot published{};
            if (stage == 2 && copyCurrent(published) == SnapshotStatus::Ok &&
                published.value.rows[0].sample == 12)
            {
                collectedSecond = collectRain(1700000011);
                stage = 3;
            }
        };
        bool stopped = workerFor(21800);
        ok = stopped && collectedSecond && mutationSucceeded && stage == 3 && recordedFirst && sen[0].visable &&
            sen[0].sample == 12 && sen[0].average == 12 && weather.rain == 12 &&
            weather.rain24hr == 12 && weather.rainmidnight == 12 && countersDrained();
    } else if (test == "rain_cal_ch0" || test == "rain_cal_ch1") {
        static int pin = test == "rain_cal_ch0" ? 8 : 9;
        setupRow(0, pin == 8 ? PORT_CNT_0 : PORT_CNT_1, pin, 1);
        config.sensor[0].type = SENSOR_RAIN;
        config.sensor[0].averagerate = 1;
        config.sensor[0].eqns[1] = 2;
        static bool primed = false;
        delay_hook = [] {
            if (!primed && interrupts[pin]) {
                primed = true;
                pulsePin(pin, 3);
            }
            captureBoundary();
        };
        critical_exit_hook = [] {
            if (mutated) return;
            mutated = true;
            fw::settings::Edit edit;
            if (!edit) return;
            config.sensor[0].eqns[1] = 3;
            mutationSucceeded = true;
            pulsePin(pin, 2);
        };
        bool stopped = workerFor(24500);
        showBoundary();
        ok = stopped && mutationSucceeded && boundaryCaptured &&
            atBoundary[0].sample == 6 && atBoundary[0].average == 6 &&
            atBoundary[0].timeTick == atBoundary[0].timeSample + 1000 &&
            sen[0].visable && sen[0].sample == 12 && sen[0].average == 12 &&
            countersDrained();
    } else if (test == "rain_a_ch0" || test == "rain_a_ch1" || test == "rain_post_same") {
        static int pin = test == "rain_a_ch1" ? 9 : 8;
        static bool postSame = test == "rain_post_same";
        setupRow(0, pin == 8 ? PORT_CNT_0 : PORT_CNT_1, pin, 1);
        config.sensor[0].type = SENSOR_RAIN;
        config.sensor[0].averagerate = 1;
        config.sensor[0].eqns[1] = 2;
        static bool primed = false;
        static int stage = 0;
        delay_hook = [] {
            if (!primed && interrupts[pin]) {
                primed = true;
                pulsePin(pin, 3);
            }
            if (stage == 0 && sen[0].visable) {
                atBoundary[0] = sen[0];
                boundaryCaptured = true;
                if (postSame) {
                    fw::settings::Edit edit;
                    if (!edit) return;
                    fw::sensor::requestReset();
                    edit.save();
                    pulsePin(pin, 5);
                    stage = 2;
                } else if (fw::sensor::requestPark()) stage = 1;
            } else if (stage == 1 && fw::sensor::parked()) {
                sensorInvalidate();
                pulsePin(pin, 5);
                fw::sensor::wake();
                stage = 2;
            }
        };
        bool stopped = workerFor(postSame ? 21800 : 12600);
        ok = stopped && stage == 2 && boundaryCaptured &&
            atBoundary[0].sample == 6 && atBoundary[0].average == 6 &&
            sen[0].visable && sen[0].sample == 16 && sen[0].average == 16 &&
            (!postSame ? sen[0].timeSample == atBoundary[0].timeTick + 100 :
                         sen[0].timeSample >= atBoundary[0].timeSample + 10000) &&
            countersDrained();
    } else if (test == "rain_b_ch0" || test == "rain_b_ch1") {
        static int pin = test == "rain_b_ch0" ? 8 : 9;
        setupRow(0, pin == 8 ? PORT_CNT_0 : PORT_CNT_1, pin, 1);
        config.sensor[0].type = SENSOR_RAIN;
        config.sensor[0].averagerate = 1;
        config.sensor[0].eqns[1] = 2;
        static bool primed = false;
        delay_hook = [] {
            if (!primed && interrupts[pin]) {
                primed = true;
                pulsePin(pin, 3);
            }
        };
        bool first = workerFor(11800);
        bool retained = sen[0].visable && sen[0].sample == 6 && sen[0].average == 6;
        sensorInvalidate();
        pulsePin(pin, 5);
        bool second = workerFor(11800);
        ok = first && retained && second &&
            sen[0].visable && sen[0].sample == 16 && sen[0].average == 16 &&
            countersDrained();
    } else {
        return 2;
    }
    if (boundaryCaptured) {
        for (int i = 0; i < 3; ++i)
            std::printf("final row=%d visible=%d sample=%.2f sum=%.2f counter=%u at=%lu tick=%lu\n",
                        i, sen[i].visable, sen[i].sample, sen[i].sum, sen[i].counter,
                        sen[i].timeSample, sen[i].timeTick);
    }
    for (const auto &e : events) {
        std::printf("%lu %s bus/pin=%d val=%d locked=%d\n", e.time, e.kind,
                    e.bus, e.value, e.locked);
    }
    ok = ok && sensor_test::complete() && !fw::bus::modbusActive && !modbus.pre && !modbus.post;
    std::printf("%s %s\n", test.c_str(), ok && !lock0.held && !lock1.held && !settingsHeld ? "PASS" : "FAIL");
    return ok && !lock0.held && !lock1.held && !settingsHeld ? 0 : 1;
}
