#pragma once
#include "Wire.h"
#include <new>
struct sensors_event_t { float temperature, relative_humidity; };
// Opt-in address and lifecycle oracle for the three addressed driver families.
struct AddressedDriverMock {
    bool distinctValues = false;
    bool beginSucceeds = true;
    bool failAllocation = false;
    int allocations[3]{};
    int releases[3]{};
    int live = 0;
    int peak = 0;
    int allocationsWithoutLease = 0;
    int releasesUnderLease = 0;

    void allocate(int family) {
        ++allocations[family];
        if (++live > peak) peak = live;
        if (!Wire.mutex.held && !Wire1.mutex.held)
            ++allocationsWithoutLease;
    }
    void release(int family) {
        ++releases[family];
        --live;
        if (Wire.mutex.held || Wire1.mutex.held)
            ++releasesUnderLease;
    }
    int offset(int address, int baseline, const TwoWire *wire) const {
        return distinctValues ? address - baseline + 10 * wire->bus : 0;
    }
};
inline AddressedDriverMock addressedMock;

struct AddressedAllocation {
    static void *operator new(size_t size, const std::nothrow_t &) noexcept {
        return addressedMock.failAllocation ? nullptr : ::operator new(size, std::nothrow);
    }
    static void operator delete(void *pointer) noexcept { ::operator delete(pointer); }
    static void operator delete(void *pointer, const std::nothrow_t &) noexcept {
        ::operator delete(pointer);
    }
};

struct Adafruit_BME280 : AddressedAllocation {
    enum { MODE_FORCED, SAMPLING_X2, SAMPLING_X4, FILTER_X16 };
    TwoWire *wire = nullptr;
    int address = 0;
    bool ready = false;

    Adafruit_BME280() { addressedMock.allocate(0); }
    ~Adafruit_BME280() { addressedMock.release(0); }

    bool begin(int addr, TwoWire *w) {
        wire = w;
        address = addr;
        events.push_back({"bme.begin", wire->bus, address, wire->mutex.held, millis()});
        ioPoint("bme.begin", address);
        return ready = addressedMock.beginSucceeds;
    }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() {
        events.push_back({ready ? "bme.read" : "bme.unready", wire->bus,
                          addressedMock.distinctValues ? address : 0, wire->mutex.held, millis()});
        ioPoint("bme.read", address);
        return ready;
    }
    float readTemperature() { return 25 + addressedMock.offset(address, 0x76, wire); }
    float readHumidity() { return 0; }
    float readPressure() { return 0; }
};
struct Adafruit_BMP280 : AddressedAllocation {
    enum { MODE_FORCED, SAMPLING_X16, FILTER_OFF, STANDBY_MS_1 };
    TwoWire *wire;
    int address = 0;
    bool ready = false;

    Adafruit_BMP280(TwoWire *w) : wire(w) { addressedMock.allocate(1); }
    ~Adafruit_BMP280() { addressedMock.release(1); }

    bool begin(int addr) {
        address = addr;
        events.push_back({"bmp.begin", wire->bus, address, wire->mutex.held, millis()});
        ioPoint("bmp.begin", address);
        return ready = addressedMock.beginSucceeds;
    }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() {
        events.push_back({ready ? "bmp.read" : "bmp.unready", wire->bus,
                          addressedMock.distinctValues ? address : 0, wire->mutex.held, millis()});
        ioPoint("bmp.read", address);
        return ready;
    }
    float readTemperature() { return 20 + addressedMock.offset(address, 0x76, wire); }
    float readPressure() { return 100000; }
};
// The fixed-address libraries keep the Wire selected at construction or
// first begin. Per-operation failures and distinct readings are opt-in.
struct FixedDriverMock {
    bool distinctValues = false;
    bool failAllocation = false;
    bool siBegin[2]{true, true};
    bool inaBegin[2]{true, true};
    bool inaBeginStatus[2]{true, true};
    bool inaCalibrationStatus[2]{true, true};
    bool siReadStatus[2][2]{{true, true}, {true, true}};
    bool inaReadStatus[2][3]{{true, true, true}, {true, true, true}};
    bool inaFinite[2][3]{{true, true, true}, {true, true, true}};
    int allocations[2][2]{};
    int allocationsWithoutLease = 0;
    int releases = 0;

    void allocate(int family) {
        if (Wire.mutex.held == Wire1.mutex.held)
            ++allocationsWithoutLease;
        else
            ++allocations[family][Wire1.mutex.held ? 1 : 0];
        ioPoint("fixed.allocate", family);
    }
};
inline FixedDriverMock fixedMock;

struct FixedAllocation {
    static void *operator new(size_t size, const std::nothrow_t &) noexcept {
        return fixedMock.failAllocation ? nullptr : ::operator new(size, std::nothrow);
    }
    static void operator delete(void *pointer) noexcept { ::operator delete(pointer); }
    static void operator delete(void *pointer, const std::nothrow_t &) noexcept {
        ::operator delete(pointer);
    }
};

struct Adafruit_Si7021 : FixedAllocation {
    TwoWire *wire;
    bool ready = false;
    Adafruit_Si7021(TwoWire *w) : wire(w) { fixedMock.allocate(0); }
    ~Adafruit_Si7021() { ++fixedMock.releases; }
    bool begin() {
        events.push_back({"si.begin", wire->bus, 0, wire->mutex.held, millis()});
        ioPoint("si.begin", wire->bus);
        return ready = fixedMock.siBegin[wire->bus];
    }
    float measure(int field, float value) {
        events.push_back({ready ? "si.read" : "si.unready", wire->bus, field,
                          wire->mutex.held, millis()});
        ioPoint("si.read", field);
        if (!ready || !fixedMock.siReadStatus[wire->bus][field]) return NAN;
        return value + (fixedMock.distinctValues ? 10 * wire->bus : 0);
    }
    float readTemperature() { return measure(0, 25); }
    float readHumidity() { return measure(1, 50); }
};
extern bool ccsError, inaError;
struct Adafruit_CCS811 : AddressedAllocation {
    TwoWire *wire = nullptr;
    int address = 0;
    bool ready = false;

    Adafruit_CCS811() { addressedMock.allocate(2); }
    ~Adafruit_CCS811() { addressedMock.release(2); }

    bool begin(int addr, TwoWire *w) {
        wire = w;
        address = addr;
        events.push_back({"ccs.begin", wire->bus, address, wire->mutex.held, millis()});
        ioPoint("ccs.begin", address);
        ccsError = false;
        return ready = addressedMock.beginSucceeds;
    }
    void setTempOffset(int offset) {
        if (addressedMock.distinctValues)
            events.push_back({"ccs.offset", wire->bus, offset, wire->mutex.held, millis()});
    }
    bool readData() {
        events.push_back({ready ? "ccs.read" : "ccs.unready", wire->bus,
                          addressedMock.distinctValues ? address : 0, wire->mutex.held, millis()});
        ioPoint("ccs.read", address);
        return !ready;
    }
    bool available() {
        if (!ready)
            events.push_back({"ccs.unready", wire->bus, address, wire->mutex.held, millis()});
        return ready && !ccsError;
    }
    bool checkError() {
        if (!ready)
            events.push_back({"ccs.unready", wire->bus, address, wire->mutex.held, millis()});
        return ready && ccsError;
    }
    int geteCO2() { return 420 + addressedMock.offset(address, 0x5a, wire); }
    int getTVOC() { return 0; }
};
struct Adafruit_INA219 : FixedAllocation {
    TwoWire *wire = nullptr;
    bool ready = false;
    bool status = false;
    Adafruit_INA219() { fixedMock.allocate(1); }
    ~Adafruit_INA219() { ++fixedMock.releases; }
    bool begin(TwoWire *w) {
        // Real INA219 retains its first I2CDevice, even when begin is called again.
        if (!wire) wire = w;
        events.push_back({"ina.begin", wire->bus, 0x40, wire->mutex.held, millis()});
        ioPoint("ina.begin", wire->bus);
        inaError = false;
        ready = fixedMock.inaBegin[wire->bus];
        status = ready && fixedMock.inaBeginStatus[wire->bus];
        return ready;
    }
    void setCalibration_32V_2A() {
        if (fixedMock.distinctValues)
            events.push_back({"ina.calibrate", wire->bus, 0, wire->mutex.held, millis()});
        ioPoint("ina.calibrate", wire->bus);
        status = ready && fixedMock.inaCalibrationStatus[wire->bus];
    }
    bool success() { return status && !inaError; }
    float measure(int field, float value) {
        if (field == 0 || fixedMock.distinctValues)
            events.push_back({ready ? "ina.read" : "ina.unready", wire->bus,
                              field, wire->mutex.held, millis()});
        ioPoint("ina.read", field);
        status = ready && fixedMock.inaReadStatus[wire->bus][field];
        if (!status) return 999;
        if (!fixedMock.inaFinite[wire->bus][field]) return NAN;
        return value + (fixedMock.distinctValues ? 10 * wire->bus : 0);
    }
    float getBusVoltage_V() { return measure(0, 4); }
    float getCurrent_mA() { return measure(1, 0); }
    float getPower_mW() { return measure(2, 0); }
};
struct SHTSensor {
    enum { SHT_ACCURACY_MEDIUM };
    enum SHTSensorType { SHT4X, SHT2X, SHT3X, SHT3X_ALT, SHTC1 };
    SHTSensorType mSensorType;
    explicit SHTSensor(SHTSensorType type) : mSensorType(type) {
        events.push_back({"sht.new", -1, type, false, millis()});
    }
    ~SHTSensor() {
        events.push_back({"sht.delete", -1, mSensorType, false, millis()});
    }
    TwoWire *wire = nullptr;
    bool init(TwoWire &w) {
        wire = &w;
        events.push_back({"sht.probe", wire->bus, mSensorType, wire->mutex.held, millis()});
        ioPoint("sht.probe", mSensorType);
        return readSample();
    }
    void setAccuracy(int) {}
    bool readSample() {
        events.push_back({"sht.read", wire->bus, mSensorType, wire->mutex.held, millis()});
        return mSensorType == SHT3X_ALT;
    }
    float getTemperature() { return 20; }
    float getHumidity() { return 0; }
};
struct MCP342x {
    enum Channel { channel1, channel2, channel3, channel4 };
    enum { oneShot, resolution18, gain1 };
    struct Config {};
    MCP342x(int address) {
        events.push_back({"mcp.new", 0, address, Wire.mutex.held, millis()});
    }
    static uint8_t generalCallReset() {
        events.push_back({"mcp.reset", 0, 0, Wire.mutex.held, millis()});
        ioPoint("mcp.reset", 0);
        return 0;
    }
    uint8_t convertAndRead(Channel ch, int, int, int, int, long &result, Config &) {
        events.push_back({"mcp.read", 0, ch, Wire.mutex.held, millis()});
        result = 123;
        return 0;
    }
};
enum adsGain_t { GAIN_ONE, GAIN_TWO };
extern bool ads_present[2];
struct Adafruit_ADS1115 {
    TwoWire *wire = nullptr;
    bool ready = false;
    adsGain_t gain = GAIN_ONE;
    Adafruit_ADS1115() { events.push_back({"ads.new", -1, 0, false, millis()}); }
    ~Adafruit_ADS1115() { events.push_back({"ads.delete", -1, 0, false, millis()}); }
    bool begin(uint8_t addr = 0x48, TwoWire *w = &Wire) {
        wire = w;
        events.push_back({"ads.begin", wire->bus, addr, wire->mutex.held, millis()});
        ioPoint("ads.begin", wire->bus);
        ready = ads_present[wire->bus] && addr == 0x48;
        return ready;
    }
    void setGain(adsGain_t value) {
        gain = value;
        events.push_back({"ads.gain", wire->bus, value, wire->mutex.held, millis()});
    }
    int16_t readADC_SingleEnded(uint8_t ch) {
        events.push_back({ready ? "ads.read" : "ads.unready", wire->bus,
                          ch, wire->mutex.held, millis()});
        ioPoint("ads.read", ch);
        return ready && ch <= 3 ? 16000 : 0;
    }
    float computeVolts(int16_t counts) {
        return counts * (gain == GAIN_TWO ? 2.048f : 4.096f) / 32768;
    }
};
struct Adafruit_AHTX0 {
    TwoWire *wire = nullptr;
    bool begin(TwoWire *w) {
        wire = w;
        events.push_back({"aht.begin", wire->bus, 0x38, wire->mutex.held, millis()});
        return true;
    }
    bool getEvent(sensors_event_t *humidity, sensors_event_t *temp) {
        events.push_back({"aht.read", wire->bus, 0, wire->mutex.held, millis()});
        *humidity = {}; *temp = {};
        temp->temperature = 20;
        return true;
    }
};
struct ModbusMaster {
    static constexpr int ku8MBSuccess = 0;
    uint8_t result = ku8MBSuccess;
    int slave = 0;
    const uint16_t *responseWords = nullptr;
    Stream *stream = nullptr;
    void (*pre)() = nullptr;
    void (*post)() = nullptr;
    void begin(uint8_t value, Stream &serial) {
        slave = value;
        stream = &serial;
        events.push_back({"mb.begin", serial.channel, slave, false, millis()});
        ioPoint("mb.begin", slave);
    }
    void preTransmission(void (*callback)()) { pre = callback; }
    void postTransmission(void (*callback)()) { post = callback; }
    uint8_t readHoldingRegisters(int address, int length) {
        events.push_back({"mb.read", slave, address, false, millis()});
        events.push_back({"mb.length", slave, length, false, millis()});
        if (pre) pre();
        ioPoint("mb.flush", slave);
        if (post) post();
        ioPoint("mb.response", slave);
        return result;
    }
    uint16_t getResponseBuffer(int i) {
        ioPoint("mb.buffer", i);
        return responseWords ? responseWords[i] : (slave == 6 ? 200 : 100) + i;
    }
};
struct ESPCPUTemp {
    bool begin() { return false; }
    float getTemp() { return 0; }
};
struct TinyGPSPlus {
    struct { int value() { return 0; } } satellites;
    struct { float hdop() { return 0; } } hdop;
};
struct XPowersAXP2101 {
    int getBattVoltage() { return 0; }
    int getBatteryPercent() { return 0; }
};
