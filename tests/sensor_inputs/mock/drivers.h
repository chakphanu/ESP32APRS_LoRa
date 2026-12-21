#pragma once
#include "Wire.h"
struct sensors_event_t { float temperature, relative_humidity; };
struct Adafruit_BME280 {
    enum { MODE_FORCED, SAMPLING_X2, SAMPLING_X4, FILTER_X16 };
    TwoWire *wire = nullptr;
    bool begin(int address, TwoWire *w) {
        wire = w;
        events.push_back({"bme.begin", wire->bus, address, wire->mutex.held, millis()});
        return true;
    }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() {
        events.push_back({"bme.read", wire->bus, 0, wire->mutex.held, millis()});
        return true;
    }
    float readTemperature() { return 25; }
    float readHumidity() { return 0; }
    float readPressure() { return 0; }
};
struct Adafruit_BMP280 {
    enum { MODE_FORCED, SAMPLING_X16, FILTER_OFF, STANDBY_MS_1 };
    TwoWire *wire;
    Adafruit_BMP280(TwoWire *w) : wire(w) {}
    bool begin(int address) {
        events.push_back({"bmp.begin", wire->bus, address, wire->mutex.held, millis()});
        return true;
    }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() {
        events.push_back({"bmp.read", wire->bus, 0, wire->mutex.held, millis()});
        return true;
    }
    float readTemperature() { return 20; }
    float readPressure() { return 100000; }
};
struct Adafruit_Si7021 {
    TwoWire *wire;
    Adafruit_Si7021(TwoWire *w) : wire(w) {}
    bool begin() {
        events.push_back({"si.begin", wire->bus, 0, wire->mutex.held, millis()});
        return true;
    }
    float readTemperature() {
        events.push_back({"si.read", wire->bus, 0, wire->mutex.held, millis()});
        return 25;
    }
    float readHumidity() {
        events.push_back({"si.read", wire->bus, 1, wire->mutex.held, millis()});
        return 50;
    }
};
extern bool ccsError, inaError;
struct Adafruit_CCS811 {
    TwoWire *wire = nullptr;
    bool begin(int address, TwoWire *w) {
        wire = w;
        events.push_back({"ccs.begin", wire->bus, address, wire->mutex.held, millis()});
        ccsError = false;
        return true;
    }
    void setTempOffset(int) {}
    bool readData() {
        events.push_back({"ccs.read", wire->bus, 0, wire->mutex.held, millis()});
        return false;
    }
    bool available() { return !ccsError; }
    bool checkError() { return ccsError; }
    int geteCO2() { return 420; }
    int getTVOC() { return 0; }
};
struct Adafruit_INA219 {
    TwoWire *wire = nullptr;
    bool begin(TwoWire *w) {
        // Real INA219 retains its first I2CDevice, even when begin is called again.
        if (!wire) wire = w;
        events.push_back({"ina.begin", wire->bus, 0x40, wire->mutex.held, millis()});
        inaError = false;
        return true;
    }
    void setCalibration_32V_2A() {}
    bool success() { return !inaError; }
    float getBusVoltage_V() {
        events.push_back({"ina.read", wire->bus, 0, wire->mutex.held, millis()});
        return 4;
    }
    float getCurrent_mA() { return 0; }
    float getPower_mW() { return 0; }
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
