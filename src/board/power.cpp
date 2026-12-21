#include <Arduino.h>
#include "main.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/pmu.h"
#include "pmu_pins.h"
#include <Wire.h>
#include "sensor.h"

#ifdef NAWS4
static bool pmuReady = false;

bool setupPower()
{
    Wire.begin(PMU_I2C_SDA, PMU_I2C_SCL, 100000);
    delay(10);
    Wire.beginTransmission(0x30);
    byte error = Wire.endTransmission();
    if (error != 0)
    {
        pinMode(3, OUTPUT);
        log_d("AXP152 Power OFF");
        digitalWrite(3, LOW);
        delay(7000);
        digitalWrite(3, HIGH);
        delay(1000);
        log_d("AXP152 Power ON");
        digitalWrite(3, LOW);
        delay(1000);
        digitalWrite(3, HIGH);
    }
    //     log_d("Scanning...");
    //     byte error, address;
    //     int nDevices = 0;
    //     Wire.begin(PMU_I2C_SDA, PMU_I2C_SCL,100000);
    // for (address = 1; address < 127; address++) {
    // Wire.beginTransmission(address);
    // error = Wire.endTransmission();

    // if (error == 0) {
    //     log_d("I2C device found at address 0x");
    // //if (address < 16) Serial.print("0");
    // switch(address) {
    //     case 0x30:
    //         log_d("30 (AXP152 PMU)");
    //         break;
    //     case 0x40:
    //         log_d("40 (INA219 Power Monitor)");
    //         break;
    //     case 0x68:
    //         log_d("68 (MCP3424 ADC)");
    //         break;
    //     default:
    //         log_d("Found=%02X", address);
    //         break;
    // }
    // nDevices++;
    // } else if (error == 4) {
    //     log_d("Unknown error at address 0x");
    // if (address < 16) Serial.print("0");
    // log_d("Found=%0X", address);
    // }
    // }
    // delay(1000);
    // Initialize the PMU with I2C communication
    // AXP152_SLAVE_ADDRESS is the I2C address for the AXP152 PMU
    // PMU_I2C_SDA and PMU_I2C_SCL are the GPIO pins used for I2C communication
    bool result = PMU.begin(Wire, AXP152_SLAVE_ADDRESS, PMU_I2C_SDA, PMU_I2C_SCL);
    pmuReady = result;
    if (result == false)
    {
        // while (1)
        //{
        log_d("PMU is not online...");
        // delay(500);
        // }
        return false;
    }
    else
    {
        delay(1000);
        log_d("PMU is online");
        PMU.writeRegister(0x32, 0b00000100); // Power off
        PMU.writeRegister(0x36, 0);          // PEK parameter
        PMU.writeRegister(0x93, 0b00001001); // GPIO3
        // PMU.disablePwrOk();               // Disable PWR_OK pin, not used
        PMU.setSysPowerDownVoltage(2600); // Set VSYS off voltage as 2800mV, Adjustment range 2600mV ~ 3300mV
        // PMU.setPowerKeyPressOnTime(0b10010101);
        PMU.setDC1Voltage(3300); // Set DC1 voltage to 3300mV
        PMU.enableDC1();         // Enable DC1
        PMU.setDC3Voltage(3500); // Set DC3 voltage to 3500mV ,VRF_V
        PMU.enableDC3();         // Enable DC3
        PMU.setDC4Voltage(3500); // Set DC4 voltage to 3500mV ,VRF_U
        PMU.enableDC4();         // Enable DC4
        PMU.setALDO1Voltage(3000); // Set ALDO1 voltage to 3000mV
        PMU.enableALDO1();         // Enable ALDO1
        PMU.setALDO2Voltage(3300); // Set ALDO2 voltage to 3300mV
        PMU.enableALDO2();         // Enable ALDO2
        PMU.setDLDO1Voltage(3300);           // Set DLDO1 voltage to 3300mV
        PMU.enableDLDO1();         // Enable DLDO1
        PMU.setDLDO2Voltage(3300);           // Set DLDO2 voltage to 3300mV
        PMU.enableDLDO2();         // Enable DLDO2
        PMU.writeRegister(0x90, 0b00000001); // GPIO0 GSM_PWR
        PMU.writeRegister(0x91, 0b00000011); // GPIO1
        PMU.writeRegister(0x92, 0b00000011); // GPIO2
        // PMU.writeRegister(0x93, 0b00001000); // GPIO3
        PMU.writeRegister(0x81, 0);
        PMU.writeRegister(0x36, 0b00001000); // PEK parameter
        PMU.writeRegister(0x28, 0xFF);
        PMU.setLDO0Voltage(5000); // Set LDO0 voltage to 5000mV
        PMU.enableLDO0();         // Enable LDO0
        //PMU.writeRegister(0x12, 0xBF);

        delay(200);
        log_d("DCDC=======================================================================");
        log_d("DC1  : %s   Voltage:%u mV \n", PMU.isEnableDC1() ? "+" : "-", PMU.getDC1Voltage());
        // log_d("DC2  : %s   Voltage:%u mV \n", PMU.isEnableDC2() ? "+" : "-", PMU.getDC2Voltage());
        log_d("DC3  : %s   Voltage:%u mV \n", PMU.isEnableDC3() ? "+" : "-", PMU.getDC3Voltage());
        log_d("DC4  : %s   Voltage:%u mV \n", PMU.isEnableDC4() ? "+" : "-", PMU.getDC4Voltage());
        log_d("ALDO=======================================================================");
        log_d("ALDO1: %s   Voltage:%u mV\n", PMU.isEnableALDO1() ? "+" : "-", PMU.getALDO1Voltage());
        log_d("ALDO2: %s   Voltage:%u mV\n", PMU.isEnableALDO2() ? "+" : "-", PMU.getALDO2Voltage());
        log_d("LDO0 : %s   Voltage:%u mV\n", PMU.isEnableLDO0() ? "+" : "-", PMU.getLDO0Voltage());
        log_d("BLDO=======================================================================");
        log_d("BLDO1: %s   Voltage:%u mV\n", PMU.isEnableDLDO1() ? "+" : "-", PMU.getDLDO1Voltage());
        log_d("BLDO2: %s   Voltage:%u mV\n", PMU.isEnableDLDO2() ? "+" : "-", PMU.getDLDO2Voltage());
        log_d("===========================================================================");
        return true;
    }
    return false;
}
#endif

#ifdef T_BEAM_S3_SUPREME
void setupPower()
{
    bool result = PMU.begin(Wire1, AXP2101_SLAVE_ADDRESS, PMU_I2C_SDA, PMU_I2C_SCL);
    if (result == false)
    {
        while (1)
        {
            log_d("PMU is not online...");
            delay(500);
        }
    }

    // Set the minimum common working voltage of the PMU VBUS input,
    // below this value will turn off the PMU
    PMU.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_3V88);

    // Set the maximum current of the PMU VBUS input,
    // higher than this value will turn off the PMU
    PMU.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);

    // Get the VSYS shutdown voltage
    uint16_t vol = PMU.getSysPowerDownVoltage();
    log_d("->  getSysPowerDownVoltage:%u\n", vol);

    // Set VSY off voltage as 2600mV , Adjustment range 2600mV ~ 3300mV
    PMU.setSysPowerDownVoltage(2800);

    //! DC1 ESP32S3 Core VDD , Don't change
    // PMU.setDC1Voltage(3300);

    //! DC3 Radio & Pixels VDD , Don't change
    PMU.setDC3Voltage(3300);

    //! ALDO2 MICRO TF Card VDD, Don't change
    PMU.setALDO2Voltage(3300);

    //! ALDO4 GNSS VDD, Don't change
    PMU.setALDO4Voltage(3300);

    //! BLDO1 MIC VDD, Don't change
    PMU.setBLDO1Voltage(3300);

    //! The following supply voltages can be controlled by the user
    // DC5 IMAX=2A
    // 1200mV
    // 1400~3700mV,100mV/step,24steps
    PMU.setDC5Voltage(3300);

    // ALDO1 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO1Voltage(3300);

    // ALDO3 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO3Voltage(3300);

    // BLDO2 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setBLDO2Voltage(3300);

    //! END

    // Turn on the power that needs to be used
    //! DC1 ESP32S3 Core VDD , Don't change
    // PMU.enableDC3();

    //! External pin power supply
    PMU.enableDC5();
    PMU.enableALDO1();
    PMU.enableALDO3();
    PMU.enableBLDO2();

    //! ALDO2 MICRO TF Card VDD
    PMU.enableALDO2();

    //! ALDO4 GNSS VDD
    PMU.enableALDO4();

    //! BLDO1 MIC VDD
    PMU.enableBLDO1();

    //! DC3 Radio & Pixels VDD
    PMU.enableDC3();

    // power off when not in use
    PMU.disableDC2();
    PMU.disableDC4();
    PMU.disableCPUSLDO();
    PMU.disableDLDO1();
    PMU.disableDLDO2();

    log_d("DCDC=======================================================================");
    log_d("DC1  : %s   Voltage:%u mV \n", PMU.isEnableDC1() ? "+" : "-", PMU.getDC1Voltage());
    log_d("DC2  : %s   Voltage:%u mV \n", PMU.isEnableDC2() ? "+" : "-", PMU.getDC2Voltage());
    log_d("DC3  : %s   Voltage:%u mV \n", PMU.isEnableDC3() ? "+" : "-", PMU.getDC3Voltage());
    log_d("DC4  : %s   Voltage:%u mV \n", PMU.isEnableDC4() ? "+" : "-", PMU.getDC4Voltage());
    log_d("DC5  : %s   Voltage:%u mV \n", PMU.isEnableDC5() ? "+" : "-", PMU.getDC5Voltage());
    log_d("ALDO=======================================================================");
    log_d("ALDO1: %s   Voltage:%u mV\n", PMU.isEnableALDO1() ? "+" : "-", PMU.getALDO1Voltage());
    log_d("ALDO2: %s   Voltage:%u mV\n", PMU.isEnableALDO2() ? "+" : "-", PMU.getALDO2Voltage());
    log_d("ALDO3: %s   Voltage:%u mV\n", PMU.isEnableALDO3() ? "+" : "-", PMU.getALDO3Voltage());
    log_d("ALDO4: %s   Voltage:%u mV\n", PMU.isEnableALDO4() ? "+" : "-", PMU.getALDO4Voltage());
    log_d("BLDO=======================================================================");
    log_d("BLDO1: %s   Voltage:%u mV\n", PMU.isEnableBLDO1() ? "+" : "-", PMU.getBLDO1Voltage());
    log_d("BLDO2: %s   Voltage:%u mV\n", PMU.isEnableBLDO2() ? "+" : "-", PMU.getBLDO2Voltage());
    log_d("===========================================================================");

    // Set the time of pressing the button to turn off
    PMU.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);
    uint8_t opt = PMU.getPowerKeyPressOffTime();
    log_d("PowerKeyPressOffTime:");
    switch (opt)
    {
    case XPOWERS_POWEROFF_4S:
        log_d("4 Second");
        break;
    case XPOWERS_POWEROFF_6S:
        log_d("6 Second");
        break;
    case XPOWERS_POWEROFF_8S:
        log_d("8 Second");
        break;
    case XPOWERS_POWEROFF_10S:
        log_d("10 Second");
        break;
    default:
        break;
    }
    // Set the button power-on press time
    PMU.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    opt = PMU.getPowerKeyPressOnTime();
    log_d("PowerKeyPressOnTime:");
    switch (opt)
    {
    case XPOWERS_POWERON_128MS:
        log_d("128 Ms");
        break;
    case XPOWERS_POWERON_512MS:
        log_d("512 Ms");
        break;
    case XPOWERS_POWERON_1S:
        log_d("1 Second");
        break;
    case XPOWERS_POWERON_2S:
        log_d("2 Second");
        break;
    default:
        break;
    }

    log_d("===========================================================================");
    // It is necessary to disable the detection function of the TS pin on the board
    // without the battery temperature detection function, otherwise it will cause abnormal charging
    PMU.disableTSPinMeasure();

    // Enable internal ADC detection
    PMU.enableBattDetection();
    PMU.enableVbusVoltageMeasure();
    PMU.enableBattVoltageMeasure();
    PMU.enableSystemVoltageMeasure();

    /*
      The default setting is CHGLED is automatically controlled by the PMU.
    - XPOWERS_CHG_LED_OFF,
    - XPOWERS_CHG_LED_BLINK_1HZ,
    - XPOWERS_CHG_LED_BLINK_4HZ,
    - XPOWERS_CHG_LED_ON,
    - XPOWERS_CHG_LED_CTRL_CHG,
    * */
    // PMU.setChargingLedMode(XPOWERS_CHG_LED_BLINK_1HZ);
    PMU.setChargingLedMode(XPOWERS_CHG_LED_CTRL_CHG);

    // Force add pull-up
    pinMode(PMU_IRQ, INPUT);
    // attachInterrupt(PMU_IRQ, setFlag, FALLING);

    // Disable all interrupts
    PMU.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    // Clear all interrupt flags
    PMU.clearIrqStatus();
    // Enable the required interrupt function
    PMU.enableIRQ(
        XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ |    // BATTERY
        XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |  // VBUS
        XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |     // POWER KEY
        XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ // CHARGE
    );
    PMU.setIrqLevel(2);

    // Set the precharge charging current
    PMU.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_200MA);

    // Set constant current charge current limit
    //! Using inferior USB cables and adapters will not reach the maximum charging current.
    //! Please pay attention to add a suitable heat sink above the PMU when setting the charging current to 1A
    PMU.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_1000MA);

    // Set stop charging termination current
    PMU.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_150MA);

    // Set charge cut-off voltage
    PMU.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);

    // Disable the PMU long press shutdown function
    // PMU.disableLongPressShutdown();
    PMU.enableLongPressShutdown();

    // Get charging target current
    const uint16_t currTable[] = {
        0, 0, 0, 0, 100, 125, 150, 175, 200, 300, 400, 500, 600, 700, 800, 900, 1000};
    uint8_t val = PMU.getChargerConstantCurr();
    log_d("Val = %d", val);
    log_d("Setting Charge Target Current : %d", currTable[val]);

    // Get charging target voltage
    const uint16_t tableVoltage[] = {
        0, 4000, 4100, 4200, 4350, 4400, 255};
    val = PMU.getChargeTargetVoltage();
    log_d("Setting Charge Target Voltage : %d", tableVoltage[val]);
}
#endif

#if defined(T_BEAM_S3_BPF)
void setupPower()
{
    bool result = PMU.begin(Wire, AXP2101_SLAVE_ADDRESS, PMU_I2C_SDA, PMU_I2C_SCL);
    if (result == false)
    {
        while (1)
        {
            log_d("PMU is not online...");
            delay(500);
        }
    }

    // Set the minimum common working voltage of the PMU VBUS input,
    // below this value will turn off the PMU
    PMU.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_3V88);

    // Set the maximum current of the PMU VBUS input,
    // higher than this value will turn off the PMU
    PMU.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);

    // Get the VSYS shutdown voltage
    uint16_t vol = PMU.getSysPowerDownVoltage();
    log_d("->  getSysPowerDownVoltage:%u\n", vol);

    // Set VSY off voltage as 2600mV , Adjustment range 2600mV ~ 3300mV
    PMU.setSysPowerDownVoltage(3000);

    //! DC1 ESP32S3 Core VDD , Don't change
    PMU.setDC1Voltage(3300); // ESP32-S3
    PMU.enableDC1();         // Enable DC1

    //! DC3 Radio & Pixels VDD , Don't change
    PMU.setDC3Voltage(3300); // External pin header

    //! ALDO2 MICRO TF Card VDD, Don't change
    PMU.setALDO2Voltage(3300); // SD Card

    //! ALDO4 GNSS VDD, Don't change
    PMU.setALDO4Voltage(3300); // GNSS

    //! BLDO1 MIC VDD, Don't change
    PMU.setBLDO1Voltage(3300);

    //! The following supply voltages can be controlled by the user
    // DC5 IMAX=2A
    // 1200mV
    // 1400~3700mV,100mV/step,24steps
    PMU.setDC5Voltage(3300); // External pin header

    // ALDO1 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO1Voltage(3300); // External pin header

    // ALDO3 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO3Voltage(3300); // External pin header

    // BLDO2 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setBLDO2Voltage(3300); // External pin header

    //! END

    // Turn on the power that needs to be used
    //! DC1 ESP32S3 Core VDD , Don't change
    // PMU.enableDC3();

    //! External pin power supply
    PMU.enableDC5();
    PMU.enableALDO1();
    PMU.enableALDO3();
    PMU.enableBLDO2(); // SD Card

    //! ALDO2 MICRO TF Card VDD
    PMU.enableALDO2();

    //! ALDO4 GNSS VDD
    PMU.enableALDO4(); // GNSS

    PMU.enableBLDO2();

    //! DC3 Radio & Pixels VDD
    PMU.enableDC3();

    // power off when not in use
    PMU.disableDC2();
    PMU.disableDC4();
    PMU.disableCPUSLDO();
    PMU.disableDLDO1();
    PMU.disableDLDO2();

    log_d("DCDC=======================================================================");
    log_d("DC1  : %s   Voltage:%u mV \n", PMU.isEnableDC1() ? "+" : "-", PMU.getDC1Voltage());
    log_d("DC2  : %s   Voltage:%u mV \n", PMU.isEnableDC2() ? "+" : "-", PMU.getDC2Voltage());
    log_d("DC3  : %s   Voltage:%u mV \n", PMU.isEnableDC3() ? "+" : "-", PMU.getDC3Voltage());
    log_d("DC4  : %s   Voltage:%u mV \n", PMU.isEnableDC4() ? "+" : "-", PMU.getDC4Voltage());
    log_d("DC5  : %s   Voltage:%u mV \n", PMU.isEnableDC5() ? "+" : "-", PMU.getDC5Voltage());
    log_d("ALDO=======================================================================");
    log_d("ALDO1: %s   Voltage:%u mV\n", PMU.isEnableALDO1() ? "+" : "-", PMU.getALDO1Voltage());
    log_d("ALDO2: %s   Voltage:%u mV\n", PMU.isEnableALDO2() ? "+" : "-", PMU.getALDO2Voltage());
    log_d("ALDO3: %s   Voltage:%u mV\n", PMU.isEnableALDO3() ? "+" : "-", PMU.getALDO3Voltage());
    log_d("ALDO4: %s   Voltage:%u mV\n", PMU.isEnableALDO4() ? "+" : "-", PMU.getALDO4Voltage());
    log_d("BLDO=======================================================================");
    log_d("BLDO1: %s   Voltage:%u mV\n", PMU.isEnableBLDO1() ? "+" : "-", PMU.getBLDO1Voltage());
    log_d("BLDO2: %s   Voltage:%u mV\n", PMU.isEnableBLDO2() ? "+" : "-", PMU.getBLDO2Voltage());
    log_d("===========================================================================");

    // Set the time of pressing the button to turn off
    PMU.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);
    uint8_t opt = PMU.getPowerKeyPressOffTime();
    log_d("PowerKeyPressOffTime:");
    switch (opt)
    {
    case XPOWERS_POWEROFF_4S:
        log_d("4 Second");
        break;
    case XPOWERS_POWEROFF_6S:
        log_d("6 Second");
        break;
    case XPOWERS_POWEROFF_8S:
        log_d("8 Second");
        break;
    case XPOWERS_POWEROFF_10S:
        log_d("10 Second");
        break;
    default:
        break;
    }
    // Set the button power-on press time
    PMU.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    opt = PMU.getPowerKeyPressOnTime();
    log_d("PowerKeyPressOnTime:");
    switch (opt)
    {
    case XPOWERS_POWERON_128MS:
        log_d("128 Ms");
        break;
    case XPOWERS_POWERON_512MS:
        log_d("512 Ms");
        break;
    case XPOWERS_POWERON_1S:
        log_d("1 Second");
        break;
    case XPOWERS_POWERON_2S:
        log_d("2 Second");
        break;
    default:
        break;
    }

    log_d("===========================================================================");
    // It is necessary to disable the detection function of the TS pin on the board
    // without the battery temperature detection function, otherwise it will cause abnormal charging
    PMU.disableTSPinMeasure();

    // Enable internal ADC detection
    PMU.enableBattDetection();
    PMU.enableVbusVoltageMeasure();
    PMU.enableBattVoltageMeasure();
    PMU.enableSystemVoltageMeasure();

    /*
      The default setting is CHGLED is automatically controlled by the PMU.
    - XPOWERS_CHG_LED_OFF,
    - XPOWERS_CHG_LED_BLINK_1HZ,
    - XPOWERS_CHG_LED_BLINK_4HZ,
    - XPOWERS_CHG_LED_ON,
    - XPOWERS_CHG_LED_CTRL_CHG,
    * */
    // PMU.setChargingLedMode(XPOWERS_CHG_LED_BLINK_1HZ);
    PMU.setChargingLedMode(XPOWERS_CHG_LED_CTRL_CHG);

    // Force add pull-up
    pinMode(PMU_IRQ, INPUT);
    // attachInterrupt(PMU_IRQ, setFlag, FALLING);

    // Disable all interrupts
    PMU.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    // Clear all interrupt flags
    PMU.clearIrqStatus();
    // Enable the required interrupt function
    PMU.enableIRQ(
        XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ |    // BATTERY
        XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |  // VBUS
        XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |     // POWER KEY
        XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ // CHARGE
    );
    PMU.setIrqLevel(2);

    // Set the precharge charging current
    PMU.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_200MA);

    // Set constant current charge current limit
    //! Using inferior USB cables and adapters will not reach the maximum charging current.
    //! Please pay attention to add a suitable heat sink above the PMU when setting the charging current to 1A
    PMU.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_1000MA);

    // Set stop charging termination current
    PMU.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_150MA);

    // Set charge cut-off voltage
    PMU.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);

    // Disable the PMU long press shutdown function
    // PMU.disableLongPressShutdown();
    PMU.enableLongPressShutdown();

    // Get charging target current
    const uint16_t currTable[] = {
        0, 0, 0, 0, 100, 125, 150, 175, 200, 300, 400, 500, 600, 700, 800, 900, 1000};
    uint8_t val = PMU.getChargerConstantCurr();
    log_d("Val = %d", val);
    log_d("Setting Charge Target Current : %d", currTable[val]);

    // Get charging target voltage
    const uint16_t tableVoltage[] = {
        0, 4000, 4100, 4200, 4350, 4400, 255};
    val = PMU.getChargeTargetVoltage();
    log_d("Setting Charge Target Voltage : %d", tableVoltage[val]);
}
#endif

#ifdef TTGO_T_Beam_V1_2
void setupPower()
{
    bool result = PMU.begin(Wire1, AXP2101_SLAVE_ADDRESS, PMU_I2C_SDA, PMU_I2C_SCL);
    if (result == false)
    {
        while (1)
        {
            log_d("PMU is not online...");
            delay(500);
        }
    }

    // Set the minimum common working voltage of the PMU VBUS input,
    // below this value will turn off the PMU
    PMU.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_3V88);

    // Set the maximum current of the PMU VBUS input,
    // higher than this value will turn off the PMU
    PMU.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);

    // Get the VSYS shutdown voltage
    uint16_t vol = PMU.getSysPowerDownVoltage();
    log_d("->  getSysPowerDownVoltage:%u\n", vol);

    // Set VSY off voltage as 2600mV , Adjustment range 2600mV ~ 3300mV
    PMU.setSysPowerDownVoltage(2600);

    //! DC1 ESP32S3 Core VDD , Don't change
    // PMU.setDC1Voltage(3300);

    //! DC3 Radio & Pixels VDD , Don't change
    PMU.setDC3Voltage(3300);

    //! ALDO2 MICRO TF Card VDD, Don't change
    PMU.setALDO2Voltage(3300);

    //! ALDO4 GNSS VDD, Don't change
    PMU.setALDO4Voltage(3300);

    //! BLDO1 MIC VDD, Don't change
    PMU.setBLDO1Voltage(3300);

    //! The following supply voltages can be controlled by the user
    // DC5 IMAX=2A
    // 1200mV
    // 1400~3700mV,100mV/step,24steps
    PMU.setDC5Voltage(3300);

    // ALDO1 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO1Voltage(3300);

    // ALDO3 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setALDO3Voltage(3300);

    // BLDO2 IMAX=300mA
    // 500~3500mV, 100mV/step,31steps
    PMU.setBLDO2Voltage(3300);

    //! END

    // Turn on the power that needs to be used
    //! DC1 ESP32S3 Core VDD , Don't change
    // PMU.enableDC3();

    //! External pin power supply
    PMU.enableDC5();
    PMU.enableALDO1();
    PMU.enableALDO3();
    PMU.enableBLDO2();

    //! ALDO2 MICRO TF Card VDD
    PMU.enableALDO2();

    //! ALDO4 GNSS VDD
    PMU.enableALDO4();

    //! BLDO1 MIC VDD
    PMU.enableBLDO1();

    //! DC3 Radio & Pixels VDD
    PMU.enableDC3();

    // power off when not in use
    PMU.disableALDO1();
    PMU.disableALDO4();
    PMU.disableBLDO1();
    PMU.disableBLDO2();
    PMU.disableDC2();
    PMU.disableDC4();
    PMU.disableCPUSLDO();
    PMU.disableDLDO1();
    PMU.disableDLDO2();

    // log_d("DCDC=======================================================================");
    // log_d("DC1  : %s   Voltage:%u mV \n", PMU.isEnableDC1() ? "+" : "-", PMU.getDC1Voltage());
    // log_d("DC2  : %s   Voltage:%u mV \n", PMU.isEnableDC2() ? "+" : "-", PMU.getDC2Voltage());
    // log_d("DC3  : %s   Voltage:%u mV \n", PMU.isEnableDC3() ? "+" : "-", PMU.getDC3Voltage());
    // log_d("DC4  : %s   Voltage:%u mV \n", PMU.isEnableDC4() ? "+" : "-", PMU.getDC4Voltage());
    // log_d("DC5  : %s   Voltage:%u mV \n", PMU.isEnableDC5() ? "+" : "-", PMU.getDC5Voltage());
    // log_d("ALDO=======================================================================");
    // log_d("ALDO1: %s   Voltage:%u mV\n", PMU.isEnableALDO1() ? "+" : "-", PMU.getALDO1Voltage());
    // log_d("ALDO2: %s   Voltage:%u mV\n", PMU.isEnableALDO2() ? "+" : "-", PMU.getALDO2Voltage());
    // log_d("ALDO3: %s   Voltage:%u mV\n", PMU.isEnableALDO3() ? "+" : "-", PMU.getALDO3Voltage());
    // log_d("ALDO4: %s   Voltage:%u mV\n", PMU.isEnableALDO4() ? "+" : "-", PMU.getALDO4Voltage());
    // log_d("BLDO=======================================================================");
    // log_d("BLDO1: %s   Voltage:%u mV\n", PMU.isEnableBLDO1() ? "+" : "-", PMU.getBLDO1Voltage());
    // log_d("BLDO2: %s   Voltage:%u mV\n", PMU.isEnableBLDO2() ? "+" : "-", PMU.getBLDO2Voltage());
    // log_d("===========================================================================");

    // Set the time of pressing the button to turn off
    PMU.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);
    uint8_t opt = PMU.getPowerKeyPressOffTime();
    log_d("PowerKeyPressOffTime:");
    switch (opt)
    {
    case XPOWERS_POWEROFF_4S:
        log_d("4 Second");
        break;
    case XPOWERS_POWEROFF_6S:
        log_d("6 Second");
        break;
    case XPOWERS_POWEROFF_8S:
        log_d("8 Second");
        break;
    case XPOWERS_POWEROFF_10S:
        log_d("10 Second");
        break;
    default:
        break;
    }
    // Set the button power-on press time
    PMU.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    opt = PMU.getPowerKeyPressOnTime();
    log_d("PowerKeyPressOnTime:");
    switch (opt)
    {
    case XPOWERS_POWERON_128MS:
        log_d("128 Ms");
        break;
    case XPOWERS_POWERON_512MS:
        log_d("512 Ms");
        break;
    case XPOWERS_POWERON_1S:
        log_d("1 Second");
        break;
    case XPOWERS_POWERON_2S:
        log_d("2 Second");
        break;
    default:
        break;
    }

    log_d("===========================================================================");
    // It is necessary to disable the detection function of the TS pin on the board
    // without the battery temperature detection function, otherwise it will cause abnormal charging
    PMU.disableTSPinMeasure();

    // Enable internal ADC detection
    PMU.enableBattDetection();
    PMU.enableVbusVoltageMeasure();
    PMU.enableBattVoltageMeasure();
    PMU.enableSystemVoltageMeasure();

    /*
      The default setting is CHGLED is automatically controlled by the PMU.
    - XPOWERS_CHG_LED_OFF,
    - XPOWERS_CHG_LED_BLINK_1HZ,
    - XPOWERS_CHG_LED_BLINK_4HZ,
    - XPOWERS_CHG_LED_ON,
    - XPOWERS_CHG_LED_CTRL_CHG,
    * */
    PMU.setChargingLedMode(XPOWERS_CHG_LED_BLINK_1HZ);

    // Force add pull-up
    pinMode(PMU_IRQ, INPUT_PULLUP);
    // attachInterrupt(PMU_IRQ, setFlag, FALLING);

    // Disable all interrupts
    PMU.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    // Clear all interrupt flags
    PMU.clearIrqStatus();
    // Enable the required interrupt function
    PMU.enableIRQ(
        XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ |    // BATTERY
        XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |  // VBUS
        XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |     // POWER KEY
        XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ // CHARGE
    );

    // Set the precharge charging current
    PMU.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_150MA);

    // Set constant current charge current limit
    //! Using inferior USB cables and adapters will not reach the maximum charging current.
    //! Please pay attention to add a suitable heat sink above the PMU when setting the charging current to 1A
    PMU.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_1000MA);

    // Set stop charging termination current
    PMU.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_150MA);

    // Set charge cut-off voltage
    PMU.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);

    // Disable the PMU long press shutdown function
    // PMU.disableLongPressShutdown();
    PMU.enableLongPressShutdown();

    // Get charging target current
    const uint16_t currTable[] = {
        0, 0, 0, 0, 100, 125, 150, 175, 200, 300, 400, 500, 600, 700, 800, 900, 1000};
    uint8_t val = PMU.getChargerConstantCurr();
    log_d("Val = %d", val);
    log_d("Setting Charge Target Current : %d", currTable[val]);

    // Get charging target voltage
    const uint16_t tableVoltage[] = {
        0, 4000, 4100, 4200, 4350, 4400, 255};
    val = PMU.getChargeTargetVoltage();
    log_d("Setting Charge Target Voltage : %d", tableVoltage[val]);
}
#endif

namespace {

#ifdef NAWS4
constexpr bool (XPowersAXP152::*powerRails[])() = {
    &XPowersAXP152::enableLDO0,  // RS485 power
    &XPowersAXP152::enableDLDO2, // RS485 module
    &XPowersAXP152::enableDLDO1, // Gyro sensor
    &XPowersAXP152::enableALDO1, // Pyranometer sensor
    &XPowersAXP152::enableALDO2  // Anemometer sensor
};
#endif

} // namespace

void PowerOnDisplay(uint8_t brightness)
{
    log_d("PowerOn");
#ifdef ST7735_LED_K_Pin
    ledcWrite(ST7735_LED_K_Pin, (uint32_t)brightness);
#else
    (void)brightness;
#endif
}

void PowerOnGPIO(const PowerControl &control)
{
    // Power ON
    if (control.gpio >= 0)
    {
        pinMode(control.gpio, control.active ? OUTPUT : OUTPUT_OPEN_DRAIN);
        digitalWrite(control.gpio, control.active ? HIGH : LOW);
    }
    pwr_status = true;
}

void PowerOn()
{
    PowerOnDisplay(config.disp_brightness);
#ifdef NAWS4
    if (pmuReady)
    {
        for (auto rail : powerRails)
            (PMU.*rail)();
    }
#endif
    const PowerControl control{config.pwr_gpio, config.pwr_active};
    PowerOnGPIO(control);
    if (control.gpio >= 0)
        log_d("Power GPIO %d set %s", control.gpio, control.active ? "HIGH" : "LOW");
}

bool RestoreBoardRails(uint8_t &nextRail)
{
#ifdef NAWS4
    if (pmuReady)
    {
        while (nextRail < sizeof(powerRails) / sizeof(powerRails[0]))
        {
            if (!(PMU.*powerRails[nextRail])())
                return false;
            ++nextRail;
        }
    }
#else
    (void)nextRail;
#endif
    return true;
}

void PowerOff()
{
    PowerOff({config.pwr_gpio, config.pwr_active});
}

void PowerOff(const PowerControl &control)
{
    log_d("PowerOff");
#if defined(T_BEAM_S3_1W)
    fanStop(); // external cooling fan off while the system sleeps
#endif
#ifdef ST7735_LED_K_Pin
    ledcWrite(ST7735_LED_K_Pin, 0);
#endif
#ifdef NAWS4
    if (pmuReady)
    {
        PMU.disableLDO0(); // RS485 power
        PMU.disableDLDO2(); // RS485 module
        PMU.disableDLDO1(); // Gyro sensor
        PMU.disableALDO1(); // Pyranometer sensor
        PMU.disableALDO2(); // Anemometer sensor
    }
#endif
    // Power OFF
    if (control.gpio >= 0)
    {
        pinMode(control.gpio, control.active ? OUTPUT : OUTPUT_OPEN_DRAIN);
        digitalWrite(control.gpio, control.active ? LOW : HIGH);
    }
    pwr_status = false;
}
