#pragma once

#include "Wire.h"
#include "mock_bus.h"
#include <cassert>
#include <cstdint>

constexpr int AXP152_SLAVE_ADDRESS = 0x30;
constexpr int AXP2101_SLAVE_ADDRESS = 0x34;

constexpr int XPOWERS_AXP2101_ALL_IRQ = 0;
constexpr int XPOWERS_AXP2101_BAT_CHG_DONE_IRQ = 1;
constexpr int XPOWERS_AXP2101_BAT_CHG_START_IRQ = 2;
constexpr int XPOWERS_AXP2101_BAT_INSERT_IRQ = 3;
constexpr int XPOWERS_AXP2101_BAT_REMOVE_IRQ = 4;
constexpr int XPOWERS_AXP2101_CHG_CUR_1000MA = 5;
constexpr int XPOWERS_AXP2101_CHG_ITERM_150MA = 6;
constexpr int XPOWERS_AXP2101_CHG_VOL_4V2 = 7;
constexpr int XPOWERS_AXP2101_PKEY_LONG_IRQ = 8;
constexpr int XPOWERS_AXP2101_PKEY_SHORT_IRQ = 9;
constexpr int XPOWERS_AXP2101_PRECHARGE_150MA = 10;
constexpr int XPOWERS_AXP2101_PRECHARGE_200MA = 11;
constexpr int XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA = 12;
constexpr int XPOWERS_AXP2101_VBUS_INSERT_IRQ = 13;
constexpr int XPOWERS_AXP2101_VBUS_REMOVE_IRQ = 14;
constexpr int XPOWERS_AXP2101_VBUS_VOL_LIM_3V88 = 15;
constexpr int XPOWERS_CHG_LED_BLINK_1HZ = 16;
constexpr int XPOWERS_CHG_LED_CTRL_CHG = 17;
constexpr int XPOWERS_POWEROFF_10S = 18;
constexpr int XPOWERS_POWEROFF_4S = 19;
constexpr int XPOWERS_POWEROFF_6S = 20;
constexpr int XPOWERS_POWEROFF_8S = 21;
constexpr int XPOWERS_POWERON_128MS = 22;
constexpr int XPOWERS_POWERON_1S = 23;
constexpr int XPOWERS_POWERON_2S = 24;
constexpr int XPOWERS_POWERON_512MS = 25;

// Bits of MockPmu::rails
enum Rail : unsigned { DC2, DC3, DC4, DC5, ALDO1, ALDO2, ALDO3, ALDO4, BLDO1, BLDO2, CPUSLDO, DLDO1, DLDO2 };

struct MockPmu {
    unsigned rails = 0x1fff; // On at the start, so that a test sees which ones nobody touches.
    uint16_t millivolts[13] = {};
    bool online = true;
    int failedRail = -1;
    int failedRegister = -1;
    int failedDisableRail = -1;
    unsigned beginCalls = 0;
    uint16_t batteryMillivolts = 3950;
    int batteryPercent = 72;
    int address = -1;
    TwoWire *wire = nullptr;

    bool begin(TwoWire &bus, int addr, int sda, int scl)
    {
        wire = &bus;
        address = addr;
        check();
        assert(test::buses[bus.controller()].sda == sda);
        assert(test::buses[bus.controller()].scl == scl);
        if (beginCalls == 0)
            bus.begin(sda, scl);
        ++beginCalls;
        return online;
    }
    void check()
    {
        assert(wire);
        test::checkHeld(wire->controller());
        ++test::pmuCalls;
    }
    bool enableRail(unsigned rail)
    {
        check();
        if (test::railHook) test::railHook(rail, true);
        return static_cast<int>(rail) != failedRail;
    }
    bool disableRail(unsigned rail)
    {
        check();
        if (test::railHook) test::railHook(rail, false);
        return static_cast<int>(rail) != failedDisableRail;
    }
    bool set(Rail rail, bool on)
    {
        rails = on ? rails | 1u << rail : rails & ~(1u << rail);
        return true;
    }
    bool setVoltage(Rail rail, uint16_t mv)
    {
        check();
        millivolts[rail] = mv;
        return true;
    }
    uint16_t getBattVoltage() { check(); ++test::voltageReads; return batteryMillivolts; }
    int getBatteryPercent() { check(); ++test::percentReads; return batteryPercent; }
    bool clearIrqStatus() { check(); return true; }
    bool disableALDO1() { return disableRail(3) && set(ALDO1, false); }
    bool disableALDO2() { return disableRail(4) && set(ALDO2, false); }
    bool disableDC3() { check(); return set(DC3, false); }
    bool disableDC5() { check(); return set(DC5, false); }
    bool disableALDO3() { check(); return set(ALDO3, false); }
    bool disableALDO4() { check(); return set(ALDO4, false); }
    bool disableBLDO1() { check(); return set(BLDO1, false); }
    bool disableBLDO2() { check(); return set(BLDO2, false); }
    bool disableCPUSLDO() { check(); return set(CPUSLDO, false); }
    bool disableDC2() { check(); return set(DC2, false); }
    bool disableDC4() { check(); return set(DC4, false); }
    bool disableDLDO1() { return disableRail(2) && set(DLDO1, false); }
    bool disableDLDO2() { return disableRail(1) && set(DLDO2, false); }
    void disableIRQ(int) { check(); }
    bool disableLDO0() { return disableRail(0); }
    bool disableTSPinMeasure() { check(); return true; }
    bool enableALDO1() { return enableRail(3) && set(ALDO1, true); }
    bool enableALDO2() { return enableRail(4) && set(ALDO2, true); }
    bool enableALDO3() { check(); return set(ALDO3, true); }
    bool enableALDO4() { check(); return set(ALDO4, true); }
    bool enableBLDO1() { check(); return set(BLDO1, true); }
    bool enableBLDO2() { check(); return set(BLDO2, true); }
    bool enableBattDetection() { check(); return true; }
    bool enableBattVoltageMeasure() { check(); return true; }
    bool enableDC1() { check(); return true; }
    bool enableDC3() { check(); return set(DC3, true); }
    bool enableDC4() { check(); return set(DC4, true); }
    bool enableDC5() { check(); return set(DC5, true); }
    bool enableDLDO1() { return enableRail(2) && set(DLDO1, true); }
    bool enableDLDO2() { return enableRail(1) && set(DLDO2, true); }
    void enableIRQ(int) { check(); }
    bool enableLDO0() { return enableRail(0); }
    bool enableLongPressShutdown() { check(); return true; }
    bool enableSystemVoltageMeasure() { check(); return true; }
    bool enableVbusVoltageMeasure() { check(); return true; }
    uint16_t getALDO1Voltage() { check(); return millivolts[ALDO1]; }
    uint16_t getALDO2Voltage() { check(); return millivolts[ALDO2]; }
    uint16_t getALDO3Voltage() { check(); return millivolts[ALDO3]; }
    uint16_t getALDO4Voltage() { check(); return millivolts[ALDO4]; }
    uint16_t getBLDO1Voltage() { check(); return millivolts[BLDO1]; }
    uint16_t getBLDO2Voltage() { check(); return millivolts[BLDO2]; }
    int getChargeTargetVoltage() { check(); return 0; }
    int getChargerConstantCurr() { check(); return 0; }
    int getDC1Voltage() { check(); return 0; }
    uint16_t getDC2Voltage() { check(); return millivolts[DC2]; }
    uint16_t getDC3Voltage() { check(); return millivolts[DC3]; }
    uint16_t getDC4Voltage() { check(); return millivolts[DC4]; }
    uint16_t getDC5Voltage() { check(); return millivolts[DC5]; }
    uint16_t getDLDO1Voltage() { check(); return millivolts[DLDO1]; }
    uint16_t getDLDO2Voltage() { check(); return millivolts[DLDO2]; }
    int getLDO0Voltage() { check(); return 0; }
    int getPowerKeyPressOffTime() { check(); return 0; }
    int getPowerKeyPressOnTime() { check(); return 0; }
    int getSysPowerDownVoltage() { check(); return 0; }
    int isEnableALDO1() { check(); return 0; }
    int isEnableALDO2() { check(); return 0; }
    int isEnableALDO3() { check(); return 0; }
    int isEnableALDO4() { check(); return 0; }
    int isEnableBLDO1() { check(); return 0; }
    int isEnableBLDO2() { check(); return 0; }
    int isEnableDC1() { check(); return 0; }
    int isEnableDC2() { check(); return 0; }
    int isEnableDC3() { check(); return 0; }
    int isEnableDC4() { check(); return 0; }
    int isEnableDC5() { check(); return 0; }
    int isEnableDLDO1() { check(); return 0; }
    int isEnableDLDO2() { check(); return 0; }
    int isEnableLDO0() { check(); return 0; }
    bool setALDO1Voltage(uint16_t mv) { return setVoltage(ALDO1, mv); }
    bool setALDO2Voltage(uint16_t mv) { return setVoltage(ALDO2, mv); }
    bool setALDO3Voltage(uint16_t mv) { return setVoltage(ALDO3, mv); }
    bool setALDO4Voltage(uint16_t mv) { return setVoltage(ALDO4, mv); }
    bool setBLDO1Voltage(uint16_t mv) { return setVoltage(BLDO1, mv); }
    bool setBLDO2Voltage(uint16_t mv) { return setVoltage(BLDO2, mv); }
    void setChargeTargetVoltage(int) { check(); }
    void setChargerConstantCurr(int) { check(); }
    void setChargerTerminationCurr(int) { check(); }
    void setChargingLedMode(int) { check(); }
    bool setDC1Voltage(int) { check(); return true; }
    bool setDC3Voltage(uint16_t mv) { return setVoltage(DC3, mv); }
    bool setDC4Voltage(uint16_t mv) { return setVoltage(DC4, mv); }
    bool setDC5Voltage(uint16_t mv) { return setVoltage(DC5, mv); }
    bool setDLDO1Voltage(uint16_t mv) { return setVoltage(DLDO1, mv); }
    bool setDLDO2Voltage(uint16_t mv) { return setVoltage(DLDO2, mv); }
    void setIrqLevel(int) { check(); }
    bool setLDO0Voltage(int mv) { check(); assert(mv == 5000); return true; }
    void setPowerKeyPressOffTime(int) { check(); }
    void setPowerKeyPressOnTime(int) { check(); }
    void setPrechargeCurr(int) { check(); }
    bool setSysPowerDownVoltage(int) { check(); return true; }
    void setVbusCurrentLimit(int) { check(); }
    void setVbusVoltageLimit(int) { check(); }
    int writeRegister(int reg, int) { check(); return reg == failedRegister ? -1 : 0; }
};
using XPowersAXP152 = MockPmu;
using XPowersAXP2101 = MockPmu;
