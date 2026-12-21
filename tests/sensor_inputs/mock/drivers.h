#pragma once
#include "Wire.h"
struct sensors_event_t { float temperature, relative_humidity; };
struct Adafruit_BME280 {
    enum { MODE_FORCED, SAMPLING_X2, SAMPLING_X4, FILTER_X16 };
    bool begin(int, TwoWire *) { return false; }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() { return false; }
    float readTemperature() { return 0; }
    float readHumidity() { return 0; }
    float readPressure() { return 0; }
};
struct Adafruit_BMP280 {
    enum { MODE_FORCED, SAMPLING_X16, FILTER_OFF, STANDBY_MS_1 };
    Adafruit_BMP280(TwoWire *) {}
    bool begin(int) { return false; }
    int sensorID() { return 0; }
    void setSampling(int, int, int, int, int) {}
    bool takeForcedMeasurement() { return false; }
    float readTemperature() { return 0; }
    float readPressure() { return 0; }
};
struct Adafruit_Si7021 {
    TwoWire *wire;
    Adafruit_Si7021(TwoWire *w) : wire(w) {}
    bool begin() {
        events.push_back({"si.begin", wire->bus, 0, wire->mutex.held, millis()});
        return true;
    }
    float readTemperature() { return 25; }
    float readHumidity() { return 50; }
};
struct Adafruit_CCS811 {
    bool begin(int, TwoWire *) { return false; }
    void setTempOffset(int) {}
    bool readData() { return true; }
    bool available() { return false; }
    bool checkError() { return false; }
    int geteCO2() { return 0; }
    int getTVOC() { return 0; }
};
struct Adafruit_INA219 {
    bool begin(TwoWire *) { return false; }
    void setCalibration_32V_2A() {}
    bool success() { return false; }
    float getBusVoltage_V() { return 0; }
    float getCurrent_mA() { return 0; }
    float getPower_mW() { return 0; }
};
struct SHTSensor {
    enum { SHT_ACCURACY_MEDIUM };
    bool init(TwoWire &) { return false; }
    void setAccuracy(int) {}
    bool readSample() { return false; }
    float getTemperature() { return 0; }
    float getHumidity() { return 0; }
};
struct MCP342x {
    enum Channel { channel1, channel2, channel3, channel4 };
    enum { oneShot, resolution18, gain1 };
    struct Config {};
    MCP342x(int) {}
    static void generalCallReset() {}
    uint8_t convertAndRead(Channel, int, int, int, int, long &, Config &) {
        return 1;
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
    bool begin(TwoWire *) { return false; }
    void getEvent(sensors_event_t *humidity, sensors_event_t *temp) {
        *humidity = {}; *temp = {};
    }
};
struct ModbusMaster {
    static constexpr int ku8MBSuccess = 0;
    int slave = 0;
    HardwareSerial *stream = nullptr;
    void (*pre)() = nullptr;
    void (*post)() = nullptr;
    void begin(int value, HardwareSerial &serial) {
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
        return ku8MBSuccess;
    }
    uint16_t getResponseBuffer(int i) {
        ioPoint("mb.buffer", i);
        return (slave == 6 ? 200 : 100) + i;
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
