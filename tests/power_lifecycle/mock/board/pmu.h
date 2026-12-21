#pragma once
#include <cstdint>

#ifdef NAWS4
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
struct FakePMU
{
    bool charging = false;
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
    void setRail(unsigned, bool);
    int failedRail = -1;
    bool enableRail(unsigned);
    bool enableDC5() { return enableRail(0); }
    bool enableALDO1() { return enableRail(1); }
    bool enableALDO3() { return enableRail(2); }
    bool enableBLDO2() { return enableRail(3); }
    bool enableALDO2() { return enableRail(4); }
    bool enableALDO4() { return enableRail(5); }
    bool enableBLDO1() { return enableRail(6); }
    bool enableDC3() { return enableRail(7); }
    void disableDC5() { setRail(0, false); }
    void disableALDO1() { setRail(1, false); }
    void disableALDO3() { setRail(2, false); }
    void disableBLDO2() { setRail(3, false); }
    void disableALDO2() { setRail(4, false); }
    void disableALDO4() { setRail(5, false); }
    void disableBLDO1() { setRail(6, false); }
    void disableDC3() { setRail(7, false); }
};
extern FakePMU PMU;
#endif
