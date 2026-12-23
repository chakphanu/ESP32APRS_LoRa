// The AXP2101: its object, its state and its setup at the start.
#include <Arduino.h>
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/pmu_rails.h"
#include "board/power.h"
#include "board/profile.h"

XPowersAXP2101 PMU;

namespace {

enum class PmuAvailability : uint8_t { Unknown, Missing, Incomplete, Online };
PmuAvailability pmuAvailability = PmuAvailability::Unknown;

bool beginPmu()
{
    const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
    if (!lease)
    {
        log_e("PMU I2C lease unavailable");
        pmuAvailability = PmuAvailability::Unknown;
        return false;
    }
    const bool result = PMU.begin(*lease.wire(), lease.address(), fw::board::pmuI2c.sda, fw::board::pmuI2c.scl);
    pmuAvailability = result ? PmuAvailability::Incomplete : PmuAvailability::Missing;
    return result;
}

[[noreturn]] void awaitMissingPmu()
{
    while (1)
    {
        log_d("PMU is not online...");
        delay(500);
    }
}
} // namespace

bool fw::board::pmuOnline()
{
    return pmuAvailability == PmuAvailability::Online;
}

void setupPower()
{
    constexpr const fw::board::Pmu &board = fw::board::profile.pmu;
    pmuAvailability = PmuAvailability::Unknown;
    if (fw::board::approvePmuBus() != fw::bus::I2cStatus::Ready || !beginPmu())
        awaitMissingPmu();

    const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 500);
    if (!lease)
        awaitMissingPmu();

    // Set the minimum common working voltage of the PMU VBUS input,
    // below this value will turn off the PMU
    PMU.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_3V88);

    // Set the maximum current of the PMU VBUS input,
    // higher than this value will turn off the PMU
    PMU.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);

    // Get the VSYS shutdown voltage
    uint16_t vol = PMU.getSysPowerDownVoltage();
    log_d("->  getSysPowerDownVoltage:%u\n", vol);

    // Set VSY off voltage, Adjustment range 2600mV ~ 3300mV
    PMU.setSysPowerDownVoltage(board.offBelow);

    //! DC1 ESP32S3 Core VDD , Don't change
    if constexpr (board.setsDc1)
    {
        PMU.setDC1Voltage(3300);
        PMU.enableDC1();
    }

    fw::board::setUpPmuRails();
    fw::board::cutUnusedPmuRails();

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
    PMU.setChargingLedMode(board.ledBlinks ? XPOWERS_CHG_LED_BLINK_1HZ : XPOWERS_CHG_LED_CTRL_CHG);

    pinMode(board.irq, board.irqPullUp ? INPUT_PULLUP : INPUT);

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
    if constexpr (board.irqLevel >= 0)
        PMU.setIrqLevel(board.irqLevel);

    // Set the precharge charging current
    static_assert(board.prechargeMa == 150 || board.prechargeMa == 200);
    PMU.setPrechargeCurr(board.prechargeMa == 150 ? XPOWERS_AXP2101_PRECHARGE_150MA : XPOWERS_AXP2101_PRECHARGE_200MA);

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
    pmuAvailability = PmuAvailability::Online;
}
