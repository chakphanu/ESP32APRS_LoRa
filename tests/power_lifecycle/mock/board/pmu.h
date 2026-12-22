#pragma once
#include <cstdint>

#if defined(NAWS4) && !defined(POWER_LIFECYCLE_APP_TEST)
#include "Wire.h"

constexpr int AXP152_SLAVE_ADDRESS = 0x30;
struct XPowersAXP152
{
    bool online = true;
    int failedRail = -1;
    bool begin(FakeWire &, int, int, int) { return online; }
    void writeRegister(int, int) {}
    void setSysPowerDownVoltage(int) {}
    void setDC1Voltage(int) {}
    void setDC3Voltage(int) {}
    void setDC4Voltage(int) {}
    void enableDC1() {}
    void enableDC3() {}
    void enableDC4() {}
    void setLDO0Voltage(int) {}
    void setDLDO2Voltage(int) {}
    void setDLDO1Voltage(int) {}
    void setALDO1Voltage(int) {}
    void setALDO2Voltage(int) {}
    bool enableRail(unsigned);
    void disableRail(unsigned);
    bool enableLDO0() { return enableRail(0); }
    bool enableDLDO2() { return enableRail(1); }
    bool enableDLDO1() { return enableRail(2); }
    bool enableALDO1() { return enableRail(3); }
    bool enableALDO2() { return enableRail(4); }
    void disableLDO0() { disableRail(0); }
    void disableDLDO2() { disableRail(1); }
    void disableDLDO1() { disableRail(2); }
    void disableALDO1() { disableRail(3); }
    void disableALDO2() { disableRail(4); }
};
extern XPowersAXP152 PMU;
#else
inline void (*onChargingRead)() = nullptr;
constexpr uint8_t XPOWERS_AXP2101_STATUS2 = 0x01;
struct FakePMU
{
    bool charging = false;
    bool statusReadFailed = false;
    uint8_t rails = 0xff;
    bool isCharging() const
    {
        if (onChargingRead)
        {
            const auto hook = onChargingRead;
            onChargingRead = nullptr;
            hook();
        }
        return charging;
    }
    int readRegister(uint8_t reg) const;
    void clearIrqStatus();
    void setRail(unsigned, bool);
    int failedRail = -1;
    int failedDisable = -1;
    bool failedDisableAfterWrite = false;
    bool enableRail(unsigned);
    bool disableRail(unsigned);
    bool setDC5Voltage(uint16_t) { return true; }
    uint16_t getDC5Voltage() { return 3300; }
    bool setALDO1Voltage(uint16_t) { return true; }
    uint16_t getALDO1Voltage() { return 3300; }
    bool setALDO3Voltage(uint16_t) { return true; }
    uint16_t getALDO3Voltage() { return 3300; }
    bool setBLDO2Voltage(uint16_t) { return true; }
    uint16_t getBLDO2Voltage() { return 3300; }
    bool setALDO2Voltage(uint16_t) { return true; }
    uint16_t getALDO2Voltage() { return 3300; }
    bool setALDO4Voltage(uint16_t) { return true; }
    uint16_t getALDO4Voltage() { return 3300; }
    bool setBLDO1Voltage(uint16_t) { return true; }
    uint16_t getBLDO1Voltage() { return 3300; }
    bool setDC3Voltage(uint16_t) { return true; }
    uint16_t getDC3Voltage() { return 3300; }
    bool enableDC5() { return enableRail(0); }
    bool enableALDO1() { return enableRail(1); }
    bool enableALDO3() { return enableRail(2); }
    bool enableBLDO2() { return enableRail(3); }
    bool enableALDO2() { return enableRail(4); }
    bool enableALDO4() { return enableRail(5); }
    bool enableBLDO1() { return enableRail(6); }
    bool enableDC3() { return enableRail(7); }
    bool disableDC5() { return disableRail(0); }
    bool disableALDO1() { return disableRail(1); }
    bool disableALDO3() { return disableRail(2); }
    bool disableBLDO2() { return disableRail(3); }
    bool disableALDO2() { return disableRail(4); }
    bool disableALDO4() { return disableRail(5); }
    bool disableBLDO1() { return disableRail(6); }
    bool disableDC3() { return disableRail(7); }
};
extern FakePMU PMU;
#endif
