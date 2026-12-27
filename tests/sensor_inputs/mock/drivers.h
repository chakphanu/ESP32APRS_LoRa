#pragma once
#include "Wire.h"
#include <new>
// Opt-in address and lifecycle oracle for the three addressed driver families.
struct AddressedDriverMock {
    bool distinctValues = false;
    bool beginSucceeds = true;
    bool bmeBurstOk = true;
    uint8_t ccsMode = 0x10;
    int tvoc = 0; // Of a CCS811, in ppb.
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

// The BME280 adapter uses checked BusIO transfers.
enum {
    BME280_REGISTER_CHIPID = 0xd0, BME280_REGISTER_SOFTRESET = 0xe0,
    BME280_REGISTER_STATUS = 0xf3, BME280_REGISTER_CONTROL = 0xf4,
    BME280_REGISTER_CONTROLHUMID = 0xf2, BME280_REGISTER_CONFIG = 0xf5,
    BME280_REGISTER_DIG_T1 = 0x88, BME280_REGISTER_DIG_H2 = 0xe1,
    BME280_REGISTER_PRESSUREDATA = 0xf7
};

extern bool ccsError;
inline constexpr uint8_t CCS811_MEAS_MODE = 0x01, CCS811_DRIVE_MODE_1SEC = 1;
inline constexpr uint8_t CCS811_ALG_RESULT_DATA = 0x02;
inline constexpr uint8_t CCS811_FW_APP_VERSION = 0x24, CCS811_ERROR_ID = 0xe0, CCS811_STATUS = 0;

struct Adafruit_I2CDevice {
    int address;
    TwoWire *wire;
    bool ready = false;
    Adafruit_I2CDevice(uint8_t addr, TwoWire *w) : address(addr), wire(w) {}
    bool begin() {
        events.push_back({"bme.begin", wire->bus, address, wire->mutex.held, millis()});
        ioPoint("bme.begin", address);
        return ready = addressedMock.beginSucceeds;
    }
    bool write_then_read(const uint8_t *reg, size_t, uint8_t *data, size_t count) {
        if (*reg == CCS811_MEAS_MODE && count == 1) {
            data[0] = addressedMock.ccsMode;
            return true;
        }
        if (*reg == CCS811_FW_APP_VERSION && count == 2) {
            data[0] = 0x20;
            data[1] = 0;
            return true;
        }
        if (*reg == CCS811_ERROR_ID && count == 1) {
            data[0] = ccsError;
            ccsError = false;
            return true;
        }
        if (*reg == CCS811_ALG_RESULT_DATA && count == 8) {
            data[4] = ccsError ? 0x81 : 0x88;
            if (!ccsError) {
                events.push_back({"ccs.read", wire->bus, addressedMock.distinctValues ? address : 0,
                                  wire->mutex.held, millis()});
                ioPoint("ccs.read", address);
            }
            const int co2 = 420 + addressedMock.offset(address, 0x5a, wire);
            data[0] = uint8_t(co2 >> 8);
            data[1] = uint8_t(co2);
            data[2] = uint8_t(addressedMock.tvoc >> 8);
            data[3] = uint8_t(addressedMock.tvoc);
            return true;
        }
        for (size_t i = 0; i < count; ++i)
            data[i] = *reg == BME280_REGISTER_CHIPID ? 0x60 : 0;
        if (*reg == BME280_REGISTER_DIG_T1 && count == 26) {
            // T2 = 20480 makes the temperature MSB equal whole degrees.
            data[3] = 0x50;
            data[7] = 0x80; // P1 = 32768
        }
        if (*reg == BME280_REGISTER_CONTROL && count == 1)
            data[0] = 0x4c; // x2, x4, returned to sleep
        if (*reg == BME280_REGISTER_PRESSUREDATA && count == 8) {
            events.push_back({ready ? "bme.read" : "bme.unready", wire->bus,
                              addressedMock.distinctValues ? address : 0, wire->mutex.held, millis()});
            ioPoint("bme.read", address);
            if (!addressedMock.bmeBurstOk) return false;
            data[0] = 0x40;
            data[3] = 25 + addressedMock.offset(address, 0x76, wire);
        }
        return ready;
    }
    bool write(const uint8_t *, size_t) { return ready; }
};

struct Adafruit_BME280 : AddressedAllocation {
    enum { MODE_SLEEP = 0, MODE_FORCED = 1, MODE_NORMAL = 3, SAMPLING_X2 = 2,
           SAMPLING_X4 = 3, SAMPLING_X16 = 5, FILTER_X16 = 4 };
    Adafruit_I2CDevice *i2c_dev = nullptr;
    int _sensorID = 0;
    struct {
        int dig_T1, dig_T2, dig_T3, dig_P1, dig_P2, dig_P3, dig_P4, dig_P5, dig_P6;
        int dig_P7, dig_P8, dig_P9, dig_H1, dig_H2, dig_H3, dig_H4, dig_H5, dig_H6;
    } _bme280_calib;

    Adafruit_BME280() { addressedMock.allocate(0); }
    ~Adafruit_BME280() { delete i2c_dev; addressedMock.release(0); }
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
    bool inaReady[2]{};
    bool inaReadStatus[2][2]{{true, true}, {true, true}}; // Bus and shunt.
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
extern bool inaError;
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
        ready = fixedMock.inaReady[wire->bus] = fixedMock.inaBegin[wire->bus];
        status = ready && fixedMock.inaBeginStatus[wire->bus];
        return ready;
    }
    void setCalibration_32V_2A() {
        if (fixedMock.distinctValues)
            events.push_back({"ina.calibrate", wire->bus, 0, wire->mutex.held, millis()});
        ioPoint("ina.calibrate", wire->bus);
        status = ready && fixedMock.inaCalibrationStatus[wire->bus];
    }
    bool success() { return status; }
};
// 4 V, and 14 V on the second controller, with 150.5 mA.
inline uint8_t TwoWire::requestFrom(uint8_t address, uint8_t size, uint8_t) {
    const int field = pointer == 2 ? 0 : 1;
    if (field == 0 || fixedMock.distinctValues)
        events.push_back({fixedMock.inaReady[bus] && address == 0x40 && size == 2 ? "ina.read" : "ina.unready",
                          bus, field, mutex.held, millis()});
    ioPoint("ina.read", field);
    low = false;
    answer = field ? 1505 : uint16_t((fixedMock.distinctValues && bus ? 3500 : 1000) << 3 | 2);
    return !inaError && fixedMock.inaReadStatus[bus][field] ? size : 0;
}
struct ModbusMaster {
    static constexpr int ku8MBSuccess = 0;
    static constexpr int ku8MBIllegalFunction = 1;
    static constexpr int ku8MBIllegalDataAddress = 2;
    static constexpr int ku8MBInvalidSlaveID = 0xe0;
    static constexpr int ku8MBResponseTimedOut = 0xe2;
    static constexpr int ku8MBInvalidCRC = 0xe3;
    uint8_t result = ku8MBSuccess;
    uint8_t (*answer)(int slave, int function) = nullptr; // Overrides result.
    int slave = 0;
    const uint16_t *responseWords = nullptr;
    Stream *stream = nullptr;
    void (*pre)() = nullptr;
    void (*post)() = nullptr;
    void begin(uint8_t value, Stream &serial) {
        slave = value;
        stream = &serial;
        events.push_back({"mb.begin", serial.peek(), slave, false, millis()});
        ioPoint("mb.begin", slave);
    }
    void preTransmission(void (*callback)()) { pre = callback; }
    void postTransmission(void (*callback)()) { post = callback; }
    uint8_t readHoldingRegisters(int address, int length) { return transact(3, address, length); }
    uint8_t readInputRegisters(int address, int length) { return transact(4, address, length); }
    uint8_t transact(int function, int address, int length) {
        events.push_back({"mb.function", slave, function, false, millis()});
        events.push_back({"mb.read", slave, address, false, millis()});
        events.push_back({"mb.length", slave, length, false, millis()});
        if (pre) pre();
        ioPoint("mb.flush", slave);
        if (post) post();
        ioPoint("mb.response", slave);
        return answer ? answer(slave, function) : result;
    }
    uint16_t getResponseBuffer(int i) {
        ioPoint("mb.buffer", i);
        return responseWords ? responseWords[i] : (slave == 6 ? 200 : 100) + i;
    }
};
struct TinyGPSPlus {
    struct { int value() { return 0; } } satellites;
    struct { float hdop() { return 0; } } hdop;
};
struct XPowersAXP2101 {
    int getBattVoltage() { return 0; }
    int getBatteryPercent() { return 0; }
};
