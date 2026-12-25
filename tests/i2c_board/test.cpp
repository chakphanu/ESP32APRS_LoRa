#include "Arduino.h"
#include "board/boot.h"
#include "board/i2c.h"
#include "board/bus_pins.h"
#include "board/analog_pins.h"
#include "board/boot_pin.h"
#include "board/power.h"
#include "bus/i2c_device.h"
#include "config.h"
#include "ip5306.h"
#include "board/rtc.h"
#include "pcf85063.h"
#include "Wire.h"
#include "esp32-hal-i2c.h"
#include "esp32-hal-periman.h"
#include "freertos/semphr.h"
#include "TimeLib.h"

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cinttypes>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
#include <sys/time.h>

using namespace fw::bus;

BoardConfig config;
#ifdef TEST_FACTORY_CONFIG
#endif

namespace {
struct Pin {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    int8_t controller = -1;
};
struct Bus {
    bool running = false;
    bool beginOk = true;
    unsigned begins = 0;
    int sda = -1;
    int scl = -1;
    uint32_t clock = 0;
    uint8_t registers[128][256]{};
};
struct Transfer {
    uint8_t controller;
    uint16_t address;
    uint8_t reg;
    bool read;
    size_t size;
};
enum class Result { Success, Nack, Timeout, ShortRead };
Pin pins[SOC_GPIO_PIN_COUNT];
Bus buses[TEST_CONTROLLERS];
StaticSemaphore_t *mutexes[TEST_CONTROLLERS]{};
unsigned mutexCreates = 0;
bool failCreate = false;
unsigned takes = 0;
unsigned gives = 0;
TickType_t lastWait = 0;
int taskOne;
[[maybe_unused]] int taskTwo;
TaskHandle_t task = &taskOne;
Transfer trace[32]{};
unsigned transfers = 0;
I2cStatus primaryBootError = I2cStatus::Ready;
unsigned failTransfer = 0;
Result result = Result::Success;
void (*duringRead)() = nullptr;
time_t wallClock = 0;
#if FW_HAS_PCF85063
constexpr time_t knownUtc = 1709249696;
constexpr uint8_t clockBytes[7] = {0x56, 0x34, 0x23, 4, 0x29, 0x02, 0x24};
#endif

#if defined(NAWS4)
constexpr int pmuBus = 0, pmuSda = 13, pmuScl = 14;
#elif defined(T_BEAM_S3_BPF)
constexpr int pmuBus = 0, pmuSda = 8, pmuScl = 9;
#elif defined(T_BEAM_S3_SUPREME)
constexpr int pmuBus = 1, pmuSda = 42, pmuScl = 41;
#elif defined(TTGO_T_Beam_V1_2)
constexpr int pmuBus = 1, pmuSda = 21, pmuScl = 22;
#else
constexpr int pmuBus = -1;
#endif

uint64_t pinBit(int pin)
{
    return pin >= 0 && pin < 64 ? uint64_t{1} << pin : 0;
}

uint64_t serialPins()
{
    const auto beforeTakes = takes;
    const auto beforeTransfers = transfers;
    unsigned beforeBegins = 0;
    for (const auto &bus : buses)
        beforeBegins += bus.begins;
    const auto mask = fw::board::reservedSerialPins();
    assert(mask == fw::board::reservedSerialPins());
    unsigned afterBegins = 0;
    for (const auto &bus : buses)
        afterBegins += bus.begins;
    assert(takes == beforeTakes && transfers == beforeTransfers && afterBegins == beforeBegins);
    return mask;
}

uint64_t adcPins()
{
    const auto beforeTakes = takes;
    const auto beforeTransfers = transfers;
    unsigned beforeBegins = 0;
    for (const auto &bus : buses)
        beforeBegins += bus.begins;
    const auto mask = fw::board::reservedAdcPins();
    assert(mask == fw::board::reservedAdcPins());
    unsigned afterBegins = 0;
    for (const auto &bus : buses)
        afterBegins += bus.begins;
    assert(takes == beforeTakes && transfers == beforeTransfers && afterBegins == beforeBegins);
    return mask;
}

void expectPmuPins(uint64_t mask)
{
#if defined(NAWS4)
    assert((mask & (pinBit(13) | pinBit(14))) == (pinBit(13) | pinBit(14)));
#elif defined(T_BEAM_S3_BPF)
    const auto pmu = pinBit(8) | pinBit(9) | pinBit(4);
    assert((mask & pmu) == pmu);
#elif defined(T_BEAM_S3_SUPREME)
    const auto pmu = pinBit(42) | pinBit(41) | pinBit(40);
    assert((mask & pmu) == pmu);
#elif defined(TTGO_T_Beam_V1_2)
    const auto pmu = pinBit(21) | pinBit(22) | pinBit(35);
    assert((mask & pmu) == pmu);
#elif FW_HAS_IP5306
    assert((mask & (pinBit(21) | pinBit(47))) == (pinBit(21) | pinBit(47)));
#else
    (void)mask;
#endif
}

void clean()
{
    for (auto mutex : mutexes)
        assert(!mutex || !mutex->holder);
    assert(takes == gives);
}

void held(int controller)
{
    assert(controller >= 0 && controller < TEST_CONTROLLERS);
    assert(mutexes[controller] && mutexes[controller]->holder == task);
}

void expectDisplay(bool bound, bool ready)
{
    auto endpoint = fw::board::displayDevice(0x3C);
    assert(endpoint.isBound() == bound);
    {
        I2cVendorLease lease(endpoint, 200);
        assert(static_cast<bool>(lease) == ready);
        if (ready)
            assert(lease.wire() == &Wire && lease.address() == 0x3C);
    }
    assert(!fw::board::displayDevice(0x78).isBound());
    clean();
}

void factorySettings()
{
#if defined(NAWS4)
    config.i2c_sda_pin = 13;
    config.i2c_sck_pin = 14;
    config.oled_enable = false;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 21;
    config.i2c1_sck_pin = 47;
#elif defined(T_BEAM_S3_SUPREME)
    config.i2c_sda_pin = 17;
    config.i2c_sck_pin = 18;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 42;
    config.i2c1_sck_pin = 41;
#elif defined(TTGO_T_Beam_V1_2)
    config.i2c_sda_pin = 13;
    config.i2c_sck_pin = 14;
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 21;
    config.i2c1_sck_pin = 22;
#elif defined(APRS_LORA_HT)
    config.i2c_sda_pin = 21;
    config.i2c_sck_pin = 47;
#elif defined(BV5DJ_BOARD)
    config.i2c_enable = false;
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 6;
    config.i2c1_sck_pin = 7;
#endif
}

void initBuses()
{
    // The settings stay as loaded. A trial of signed commands compares them with the saved ones.
    const auto loaded = config;
    initPrimaryI2c();
    initSecondaryI2c();
    assert(!memcmp(static_cast<const void *>(&config), static_cast<const void *>(&loaded), sizeof(config)));
    clean();
}

#if FW_HAS_PCF85063
void rtcChecks()
{
    auto *regs = buses[0].registers[PCF85063_I2C_ADDRESS];
    regs[0] = 0x35;
    std::memcpy(regs + 2, clockBytes, sizeof(clockBytes));
    unsigned before = transfers;
    // The STOP bit is cleared without touching the other control bits.
    restoreRtcClock();
    assert(regs[0] == 0x15);
    assert(transfers == before + 3);
    assert(trace[before].read && trace[before].reg == 0 && trace[before].size == 1);
    assert(!trace[before + 1].read && trace[before + 1].reg == 0);
    assert(trace[before + 2].read && trace[before + 2].reg == 2 && trace[before + 2].size == 7);
    for (unsigned i = before; i < transfers; ++i)
        assert(trace[i].controller == 0 && trace[i].address == 0x51);
    assert(wallClock == knownUtc && now() == knownUtc);
    clean();

    time_t utc = -1;
    assert(pcf85063ReadTime(utc) && utc == knownUtc && lastWait == 20);
    regs[2] |= 0x80;
    utc = -1;
    assert(!pcf85063ReadTime(utc) && utc == -1);
    assert(pcf85063WriteTime(knownUtc));
    assert(std::memcmp(regs + 2, clockBytes, sizeof(clockBytes)) == 0);
    regs[4] = 0x52;
    assert(pcf85063ReadTime(utc) && utc == 1709166896);
    regs[4] = 0x72;
    assert(pcf85063ReadTime(utc) && utc == 1709210096);

    const auto originalTakes = takes;
    for (Result failure : {Result::Nack, Result::Timeout, Result::ShortRead}) {
        result = failure;
        failTransfer = transfers + 1;
        utc = -1;
        assert(!pcf85063ReadTime(utc) && utc == -1);
        clean();
    }
    assert(takes == originalTakes + 3);
    regs[0] = 0x35;
    before = takes;
    failTransfer = transfers + 2;
    result = Result::Nack;
    assert(!pcf85063Begin(I2cDevice::approved(0, PCF85063_I2C_ADDRESS)));
    assert(regs[0] == 0x35 && takes == before + 1);
    clean();

    before = takes;
    duringRead = [] {
        task = &taskTwo;
        time_t value = -1;
        assert(!pcf85063ReadTime(value) && value == -1);
        task = &taskOne;
    };
    assert(pcf85063Begin(I2cDevice::approved(0, PCF85063_I2C_ADDRESS)));
    assert(regs[0] == 0x15 && takes == before + 1);
    clean();
    before = transfers;
    assert(!pcf85063WriteTime(1577836799));
    assert(transfers == before);
    wallClock = knownUtc;
    assert(fw::board::keepTime());
    assert(std::memcmp(regs + 2, clockBytes, sizeof(clockBytes)) == 0);
    clean();
}
#endif

#if FW_HAS_IP5306
void ipChecks()
{
    auto *regs = buses[0].registers[IP5306_I2C_ADDRESS];
    assert(regs[0] == 0xB3);
    assert(transfers == 3);
    assert(trace[0].read && trace[1].read && !trace[2].read);
    for (unsigned i = 0; i < transfers; ++i)
        assert(trace[i].reg == 0 && trace[i].controller == 0 && trace[i].address == 0x75);

    const auto before = takes;
    duringRead = [] {
        task = &taskTwo;
        assert(!ip5306WriteRegister(IP5306_REG_SYS_CTL0, 0));
        task = &taskOne;
    };
    assert(ip5306SetBoostOutputEnable(false));
    assert(regs[0] == 0xB1 && takes == before + 1 && lastWait == 20);
    clean();
    assert(ip5306SetBoostOutputEnable(true) && regs[0] == 0xB3);
    const auto after = transfers;
    assert(ip5306SetBoostOutputEnable(true) && transfers == after + 1);
    for (Result failure : {Result::Nack, Result::ShortRead, Result::Timeout}) {
        failTransfer = transfers + 1;
        result = failure;
        uint8_t value = 0xCD;
        assert(!ip5306ReadRegister(0, value) && value == 0xCD);
        clean();
    }
    failTransfer = transfers + 2;
    result = Result::Timeout;
    assert(!ip5306SetBoostOutputEnable(false) && regs[0] == 0xB3);
    assert(ip5306IsPresent());
    clean();
}
#endif

void normal()
{
    factorySettings();
#if FW_HAS_IP5306
    buses[0].registers[IP5306_I2C_ADDRESS][0] = 0xB1;
    config.i2c_enable = false;
#endif
    initBuses();
    const auto mask = serialPins();
    expectPmuPins(mask);
    for (const auto &bus : buses) {
        if (bus.running) {
            assert(mask & pinBit(bus.sda));
            assert(mask & pinBit(bus.scl));
        }
    }
    // A factory reset can replace both requested pairs after I2C init.
    const auto oldConfig = config;
    config.i2c_enable = config.i2c1_enable = false;
    config.i2c_sda_pin = 32;
    config.i2c_sck_pin = 33;
    config.i2c1_sda_pin = 34;
    config.i2c1_sck_pin = 36;
    assert(serialPins() == mask);
    config = oldConfig;
#ifdef OLED
    expectDisplay(true, true);
    // Runtime edits must not rebind the boot display.
    config.i2c_enable = false;
    config.oled_enable = false;
    config.i2c_sda_pin = 30;
    expectDisplay(true, true);
#else
    expectDisplay(false, false);
#endif
    assert(buses[0].begins == 1);
    if (pmuBus >= 0)
        assert(buses[pmuBus].begins == 1 && buses[pmuBus].clock == 100000);
    if (config.i2c1_enable) {
        if (TEST_CONTROLLERS == 2)
            assert(buses[1].begins == 1 && buses[1].sda == config.i2c1_sda_pin);
    }
#ifdef BV5DJ_BOARD
    assert(buses[0].sda == 21 && buses[0].scl == 22);
    assert(config.i2c_sck_pin == -1);
#endif
#if FW_HAS_PCF85063
    rtcChecks();
#endif
#if FW_HAS_IP5306
    ipChecks();
#endif
}

void disabled()
{
    factorySettings();
    config.oled_enable = false;
    config.i2c_enable = false;
    config.i2c1_enable = false;
    initBuses();
    expectDisplay(false, false);
#if FW_HAS_IP5306
    assert(buses[0].running);
#else
    assert(buses[0].running == (pmuBus == 0));
#endif
    if (pmuBus >= 0) {
        I2cLease power(pmuBus, 200);
        assert(power);
    }
#if FW_HAS_PCF85063
    rtcChecks();
#endif
}

void conflict()
{
    factorySettings();
    if (pmuBus == 1) {
        config.i2c1_sda_pin = 26;
        config.i2c1_sck_pin = 27;
    } else if (pmuBus == 0) {
        config.i2c_sda_pin = 26;
        config.i2c_sck_pin = 27;
    } else {
        config.i2c_sda_pin = 22;
        config.i2c_sck_pin = 23;
        config.i2c1_enable = true;
        config.i2c1_sda_pin = 22;
        config.i2c1_sck_pin = 23;
    }
    initBuses();
    if (pmuBus >= 0) {
        assert(buses[pmuBus].begins == 1 && buses[pmuBus].clock == 100000);
        I2cLease pmu(pmuBus, 200);
        assert(pmu);
    }
#if defined(T_BEAM_S3_BPF) || defined(NAWS4)
    expectDisplay(false, false);
#endif
#if FW_HAS_PCF85063
    rtcChecks();
#endif
#if FW_HAS_IP5306
    assert(transfers == 0);
    assert(!ip5306IsPresent());
    assert(transfers == 0);
    expectPmuPins(serialPins());
    assert(!(serialPins() & (pinBit(43) | pinBit(44))));
#endif
    if (pmuBus < 0 && TEST_CONTROLLERS == 2)
        assert(buses[1].begins == 0);
}

void beginFailure()
{
    factorySettings();
    initBuses();
    const int failedBus = pmuBus == 1 ? 1 : 0;
    assert(buses[failedBus].begins == 1 && !buses[failedBus].running);
    const auto mask = serialPins();
#ifdef BV5DJ_BOARD
    assert((mask & (pinBit(21) | pinBit(22))) == (pinBit(21) | pinBit(22)));
#else
    const int sda = failedBus == 1 ? config.i2c1_sda_pin : config.i2c_sda_pin;
    const int scl = failedBus == 1 ? config.i2c1_sck_pin : config.i2c_sck_pin;
    assert(mask & pinBit(sda));
    assert(mask & pinBit(scl));
#endif
#if defined(OLED) && !defined(T_BEAM_S3_SUPREME) && !defined(TTGO_T_Beam_V1_2)
    expectDisplay(true, false);
#endif
    assert((adcPins() & approvedI2cPins()) == approvedI2cPins());
    buses[failedBus].beginOk = true;
    assert(recoverI2c(failedBus, 200) == I2cStatus::Ready);
    assert(serialPins() == mask);
#if defined(OLED) && !defined(T_BEAM_S3_SUPREME) && !defined(TTGO_T_Beam_V1_2)
    expectDisplay(true, true);
#endif
#if FW_HAS_IP5306
    assert(ip5306IsPresent());
#endif
#if FW_HAS_PCF85063
    rtcChecks();
#endif
}

void noMutex()
{
    factorySettings();
    initBuses();
    expectPmuPins(serialPins());
    expectDisplay(false, false);
    assert(buses[0].begins == 0 && transfers == 0);
#if FW_HAS_IP5306
    assert(!ip5306IsPresent());
#endif
#if FW_HAS_PCF85063
    restoreRtcClock();
    assert(!fw::board::keepTime());
#endif
    assert(transfers == 0);
}

void reserved()
{
    factorySettings();
    if (pmuBus == 0) {
        config.i2c1_enable = true;
        config.i2c1_sda_pin = 30;
        config.i2c1_sck_pin = 31;
        config.pwr_gpio = 30;
    } else {
        config.i2c_sda_pin = 30;
        config.i2c_sck_pin = 31;
        config.pwr_gpio = 30;
    }
#ifdef T_BEAM_S3_1W
    config.pwr_gpio = -1;
    config.i2c_sda_pin = 40;
    config.i2c_sck_pin = 41;
#endif
    initBuses();
    const auto mask = serialPins();
    assert(mask & pinBit(config.pwr_gpio < 0 ? 40 : config.pwr_gpio));
    assert(!(mask & pinBit(31)));
    if (pmuBus == 0)
        assert(!buses[1].running);
    else {
        assert(!buses[0].running);
        expectDisplay(false, false);
    }
}

void negative()
{
    factorySettings();
    config.i2c_enable = true;
    config.i2c_sda_pin = -1;
    config.i2c_sck_pin = -1;
    initBuses();
#ifdef BV5DJ_BOARD
    expectDisplay(true, true);
    assert(buses[0].sda == 21 && buses[0].scl == 22);
#else
    expectDisplay(false, false);
    assert(buses[0].running == (pmuBus == 0));
#endif
}

void pinClaim()
{
    factorySettings();
    const int pin = config.i2c_sda_pin < 0 ? 21 : config.i2c_sda_pin;
    pins[pin] = {ESP32_BUS_TYPE_GPIO, -1};
    initBuses();
    assert(!buses[0].running);
    const auto mask = serialPins();
    assert(mask & pinBit(pin));
#ifdef OLED
    expectDisplay(true, false);
#endif
    pins[pin] = {};
    assert(recoverI2c(0, 200) == I2cStatus::Ready);
    assert(serialPins() == mask);
#ifdef OLED
    expectDisplay(true, true);
#endif
#if FW_HAS_IP5306
    assert(ip5306IsPresent());
#endif
}

void radioPins(bool radioEnabled)
{
    factorySettings();
    int controller = pmuBus == 0 ? 1 : 0;
    if (controller == 1) {
        config.i2c1_enable = true;
        config.i2c1_sda_pin = 30;
        config.i2c1_sck_pin = 31;
    } else {
        config.i2c_sda_pin = 30;
        config.i2c_sck_pin = 31;
    }
    config.rf.en = radioEnabled;
    config.rf.nss_gpio = 30;
    config.rf.reset_gpio = 32;
    config.rf.tx_gpio = 65;
    config.rf.rx_gpio = -1;
    initBuses();
    assert(buses[controller].running == !radioEnabled);
    const auto mask = serialPins();
    assert(static_cast<bool>(mask & pinBit(32)) == radioEnabled);
    assert(mask & pinBit(30));
    assert(static_cast<bool>(mask & pinBit(31)) == !radioEnabled);
    assert(!(mask & pinBit(63)));
#ifndef T_BEAM_S3_1W
    assert(!(mask & pinBit(1)));
#endif
}

#ifdef RF2
void radio2SpiAlias()
{
    factorySettings();
    config.i2c1_enable = true;
    config.i2c1_sda_pin = 30;
    config.i2c1_sck_pin = 31;
    config.rf.en = false;
    config.rf1.en = true;
    config.rf.sclk_gpio = 30;
    config.rf1.sclk_gpio = 32;
    initBuses();
    assert(!buses[1].running);
    const auto mask = serialPins();
    assert(mask & pinBit(30));
    assert(!(mask & (pinBit(31) | pinBit(32))));
}
#endif

void invalidConfiguredPin()
{
    config.oled_enable = false;
    config.i2c_enable = true;
    config.i2c_sda_pin = 65;
    config.i2c_sck_pin = 31;
    config.rf.en = true;
    config.rf.tx_gpio = 65;
    initBuses();
    assert(!buses[0].running && buses[0].begins == 0);
    assert(primaryBootError == I2cStatus::PinConflict);
}

void configuredControls()
{
    factorySettings();
    config.pwr_gpio = 46;
    config.rf.en = false;
    config.rf.nss_gpio = 45;
    config.rf.sclk_gpio = 25;
    config.rf.mosi_gpio = 26;
    config.rf.miso_gpio = 27;
    initBuses();

    const uint64_t spi = pinBit(25) | pinBit(26) | pinBit(27);
#ifdef SDCARD
    const uint64_t sd = spi;
    // SD-only SPI is an ADC conflict, but was not reserved for serial.
    assert((adcPins() & spi) == spi);
    assert((serialPins() & spi) == 0);
#else
    const uint64_t sd = 0;
#endif
    assert(fw::board::configuredControlPins() == (pinBit(46) | sd));

    config.rf.dio1_gpio = 5;
    config.pwr_en = true;
    config.pwr_mode = MODE_B;
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    assert(fw::board::configuredControlPins() == (pinBit(46) | sd));
#else
    assert(fw::board::configuredControlPins() == (pinBit(46) | sd | pinBit(5)));
#endif
    config.pwr_en = false;
    assert(fw::board::configuredControlPins() == (pinBit(46) | sd));

    config.pwr_gpio = 36;
    config.rf.en = true;
    config.rf.tx_gpio = 30;
    config.rf.rx_gpio = 31;
    config.rf.nss_gpio = 32;
    config.rf.reset_gpio = 33;
    config.rf.dio0_gpio = 34;
    config.rf.dio1_gpio = 35;
    config.rf.dio2_gpio = 28;
    constexpr uint64_t radio1 = uint64_t{0x3f} << 30;
    const uint64_t power = pinBit(36);
    assert(fw::board::configuredControlPins() == (radio1 | spi | power));

#ifdef RF2
    config.rf1.en = true;
    config.rf1.tx_gpio = 20;
    config.rf1.rx_gpio = 22;
    config.rf1.nss_gpio = 23;
    config.rf1.reset_gpio = 24;
    config.rf1.dio0_gpio = 29;
    config.rf1.dio1_gpio = 37;
    config.rf1.dio2_gpio = 44;
    config.rf1.sclk_gpio = 39;
    config.rf1.mosi_gpio = 42;
    config.rf1.miso_gpio = 43;
    const uint64_t radio2 = pinBit(20) | pinBit(22) | pinBit(23) |
                           pinBit(24) | pinBit(29) | pinBit(37);
    assert(fw::board::configuredControlPins() == (radio1 | radio2 | spi | power));
    config.rf.en = false;
    assert(fw::board::configuredControlPins() == (radio2 | spi | power));
    config.rf1.en = false;
#endif

    config.rf.en = false;
    assert(fw::board::configuredControlPins() == (power | sd));

    // The chip stays wired when its radio is off.
    for (int pin : {25, 26, 27, 28, 30, 31, 32, 33, 34, 35})
        assert(fw::board::radioUsesPin(pin));
#ifdef RF2
    for (int pin : {20, 22, 23, 24, 29, 37, 44})
        assert(fw::board::radioUsesPin(pin));
#endif
    for (int pin : {-1, 3, 36})
        assert(!fw::board::radioUsesPin(pin));

    config.rf.en = true;
    config.pwr_gpio = 65;
    config.rf.tx_gpio = -1;
    config.rf.rx_gpio = 65;
    config.rf.sclk_gpio = -1;
    config.rf.mosi_gpio = 65;
    config.rf.miso_gpio = 49; // Outside the mocked SoC range.
    assert(fw::board::configuredControlPins() ==
           (pinBit(32) | pinBit(33) | pinBit(34) | pinBit(35)));

    // Only the boot wiring, not the current configured pin set, remembers
    // the original power connection.
    assert((adcPins() & pinBit(46)) != 0);
    assert((fw::board::configuredControlPins() & pinBit(46)) == 0);
}

#ifdef SDCARD
void sdOnlyI2c()
{
    config.oled_enable = false;
    config.i2c_enable = true;
    config.i2c_sda_pin = 30;
    config.i2c_sck_pin = 31;
    config.rf.en = false;
    config.rf.sclk_gpio = 30;
    config.rf.mosi_gpio = 32;
    config.rf.miso_gpio = 33;
    initBuses();
    assert(buses[0].running);
    const uint64_t sd = pinBit(30) | pinBit(32) | pinBit(33);
    assert(fw::board::configuredControlPins() == sd);
    assert((serialPins() & sd) == pinBit(30));
    assert((adcPins() & sd) == sd);
}
#endif

void bootPowerAndI2c()
{
    factorySettings();
    config.oled_enable = false;
    config.i2c_enable = true;
    config.i2c_sda_pin = 25;
    config.i2c_sck_pin = 26;
    config.pwr_gpio = 27;
    initBuses();
    assert(approvedI2cPins() & pinBit(25));
    config.i2c_sda_pin = 28;
    config.i2c_sck_pin = 29;
    config.pwr_gpio = 32;
    const auto mask = adcPins();
    const auto expected = pinBit(25) | pinBit(26) | pinBit(27) | pinBit(32);
    assert((mask & expected) == expected);
    assert(!(mask & (pinBit(28) | pinBit(29))));
}

void gateConflict(int pin)
{
    factorySettings();
    config.rf.en = true;
    config.rf.nss_gpio = pin;
    initBuses();
    assert(adcPins() & pinBit(pin));
    assert(!fw::board::batteryGateAvailable());
}

void fixedAnalogPin(int controller, int pin)
{
    // I2C must reject a reserved analog connection before claiming a pair.
    // Clear the GPIO mock to also cover an unclaimed input or gate.
    factorySettings();
    pins[pin] = {};
    const int other = TEST_CONTROLLERS == 1 ? 6 : 30;
    config.oled_enable = false;
    config.i2c_enable = controller == 0;
    config.i2c1_enable = controller == 1;
    if (controller == 0) {
        config.i2c_sda_pin = pin;
        config.i2c_sck_pin = other;
    } else {
        config.i2c1_sda_pin = pin;
        config.i2c1_sck_pin = other;
    }
    initBuses();
    assert(buses[controller].begins == 0 && !buses[controller].running);
    assert(!(approvedI2cPins() & (pinBit(pin) | pinBit(other))));
    assert(serialPins() & pinBit(pin));
}
#ifdef T_BEAM_S3_1W
void oneWRadioPin(int controller, int pin, bool rfEnabled)
{
    factorySettings();
    config.rf.en = rfEnabled;
    config.pwr_gpio = 40;
    // The RF-enabled case deliberately moves the mutable pin settings away
    // from the physical module pins. The disabled case keeps factory pins.
    config.rf.dio1_gpio = rfEnabled ? 17 : 1;
    config.rf.reset_gpio = rfEnabled ? 18 : 3;
    config.rf.mosi_gpio = rfEnabled ? 25 : 11;
    config.rf.miso_gpio = rfEnabled ? 26 : 12;
    config.rf.sclk_gpio = rfEnabled ? 27 : 13;
    config.rf.nss_gpio = rfEnabled ? 28 : 15;
    config.rf.rx_gpio = rfEnabled ? 29 : 21;
    config.rf.dio0_gpio = rfEnabled ? 31 : 38;
    if (controller == 0) {
        config.i2c_sda_pin = pin;
        config.i2c_sck_pin = 30;
    } else {
        config.i2c1_enable = true;
        config.i2c1_sda_pin = 30;
        config.i2c1_sck_pin = pin;
    }
    initBuses();
    assert(!buses[controller].running && buses[controller].begins == 0);
    expectDisplay(controller == 1, controller == 1);
    const auto mask = serialPins();
    assert(mask & pinBit(pin));
    assert(mask & pinBit(7));
    assert(!(mask & (pinBit(5) | pinBit(6) | pinBit(30) | pinBit(43) | pinBit(44))));
}

void oneWDisabledSerialPins()
{
    factorySettings();
    config.oled_enable = false;
    config.i2c_enable = false;
    config.i2c1_enable = false;
    config.rf.en = false;
    config.pwr_gpio = -1;
    initBuses();
    assert(approvedI2cPins() == 0);

    // All permanent non-UART connections remain excluded even when their
    // owning drivers are disabled. In particular GPIO7 carries GNSS PPS.
    uint64_t expected = 0;
    for (const int pin : {0, 1, 3, 4, 7, 8, 9, 10, 11, 12, 13,
                          14, 15, 16, 17, 18, 21, 38, 40, 41})
        expected |= pinBit(pin);
    assert(serialPins() == expected);
    const auto adcExpected = (expected & ~(pinBit(4) | pinBit(14))) |
                             pinBit(5) | pinBit(6);
    assert(adcPins() == adcExpected);
}

void oneWAnalogConflict(bool i2c)
{
    factorySettings();
    config.oled_enable = false;
    config.i2c_enable = false;
    config.rf.en = !i2c;
    config.rf.nss_gpio = 4;
    config.rf.dio1_gpio = 14;
    if (i2c) {
        // An approved pair remains a conflict even if board metadata changes.
        buses[0].beginOk = false;
        assert(approveI2c(0, true, 4, 14, 100000) == I2cStatus::BeginFailed);
    }
    initBuses();
    const auto expected = pinBit(4) | pinBit(14);
    assert((adcPins() & expected) == expected);
}

void oneWSerialOnlyPin(int controller, int pin)
{
    // The serial-only exclusion must preserve the existing I2C approval
    // rule. The host mock has no external hardware attached to these pins.
    factorySettings();
    config.oled_enable = false;
    config.i2c_enable = controller == 0;
    config.i2c1_enable = controller == 1;
    config.i2c_sda_pin = config.i2c1_sda_pin = pin;
    config.i2c_sck_pin = config.i2c1_sck_pin = 30;
    initBuses();
    assert(buses[controller].running && buses[controller].begins == 1);
    assert(buses[controller].sda == pin && buses[controller].scl == 30);
    const auto mask = serialPins();
    assert((mask & (pinBit(pin) | pinBit(30))) == (pinBit(pin) | pinBit(30)));
}
#endif

#ifdef TEST_FACTORY_CONFIG
void expectAdcProfile(uint64_t serialMask)
{
    using fw::board::batteryAdcPin;
    using fw::board::batteryGatePin;
    using fw::board::fanAdcPin;
    const auto adc = adcPins();
    expectPmuPins(adc);
    assert((adc & approvedI2cPins()) == approvedI2cPins());
    assert(adc & pinBit(BOOT_PIN));
    if (config.pwr_gpio >= 0)
        assert(adc & pinBit(config.pwr_gpio));
    if (config.rf.en) {
        for (const int pin : {config.rf.nss_gpio, config.rf.reset_gpio,
                              config.rf.dio0_gpio, config.rf.dio1_gpio})
            assert(pin < 0 || (adc & pinBit(pin)));
    }
    bool radioSpiEnabled = config.rf.en;
#ifdef RF2
    radioSpiEnabled = radioSpiEnabled || config.rf1.en;
    if (config.rf1.en)
        for (const int pin : {config.rf1.nss_gpio, config.rf1.reset_gpio,
                              config.rf1.dio0_gpio, config.rf1.dio1_gpio})
            assert(pin < 0 || (adc & pinBit(pin)));
#endif
#ifdef SDCARD
    radioSpiEnabled = true;
#endif
    if (radioSpiEnabled)
        for (const int pin : {config.rf.sclk_gpio, config.rf.mosi_gpio, config.rf.miso_gpio})
            assert(pin < 0 || (adc & pinBit(pin)));

#if defined(T_BEAM_S3_1W)
    assert(batteryAdcPin == 4 && batteryGatePin == -1 && fanAdcPin == 14);
    assert(!(adc & (pinBit(4) | pinBit(14))));
    assert((serialMask & (pinBit(4) | pinBit(14))) == (pinBit(4) | pinBit(14)));
    for (const int pin : {0, 1, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 17, 18, 21, 38, 40, 41})
        assert(adc & pinBit(pin));
#elif defined(HELTEC_V3_GPS)
    assert(batteryAdcPin == 1 && batteryGatePin == 37 && fanAdcPin == -1);
    assert(fw::board::batteryGateAvailable());
    assert(adc & pinBit(35));
    assert(!(adc & (pinBit(1) | pinBit(19) | pinBit(20))));
#elif defined(HELTEC_HTIT_TRACKER)
    assert(batteryAdcPin == 1 && batteryGatePin == 2 && fanAdcPin == -1);
    assert(fw::board::batteryGateAvailable());
    assert(adc & pinBit(18));
    assert(!(adc & pinBit(1)));
#elif defined(APRS_LORA_HT)
    assert(batteryAdcPin == 3 && batteryGatePin == -1 && fanAdcPin == -1);
    for (const int pin : {1, 2})
        assert(adc & pinBit(pin));
    // Other early HT GPIOs remain claimed in periman before ADC starts.
    for (const int pin : {12, 13, 38, 39, 40, 45, 48})
        assert(pins[pin].type == ESP32_BUS_TYPE_GPIO);
    assert(!(adc & pinBit(3)));
#elif defined(BUOY)
    assert(batteryAdcPin == 0 && batteryGatePin == -1 && fanAdcPin == -1);
    assert(!(adc & pinBit(0)));
#if defined(ESP32C3_MINI)
    assert(static_cast<bool>(adc & pinBit(1)) == config.rf.en);
#elif defined(HT_CT62)
    assert(!(adc & pinBit(1)));
#elif defined(LORA_TRACKER)
    assert(adc & pinBit(1));
#endif
#else
    assert(batteryAdcPin == -1 && batteryGatePin == -1 && fanAdcPin == -1);
#endif
    if (batteryAdcPin >= 0)
        assert(serialMask & pinBit(batteryAdcPin));
    if (batteryGatePin >= 0) {
        assert(serialMask & pinBit(batteryGatePin));
        assert(adc & pinBit(batteryGatePin));
    } else
        assert(!fw::board::batteryGateAvailable());

#if defined(LORA_TRACKER)
    assert(!(adc & pinBit(0)));
#endif
#if defined(ESP32C3_MINI) && !defined(BUOY)
    if (!config.rf.en)
        assert(!(adc & (pinBit(0) | pinBit(1) | pinBit(3) | pinBit(4))));
#endif
#if defined(NAWS4)
    assert(adc & pinBit(3));
    if (!config.rf.en && config.rf1.en)
        assert(!(adc & (pinBit(7) | pinBit(9) | pinBit(17))));
#elif defined(T_BEAM_S3_BPF)
    assert(adc & pinBit(16));
#elif defined(BV5DJ_BOARD)
    for (const int pin : {12, 13, 25, 26, 27, 32, 34, 35})
        assert(adc & pinBit(pin));
#endif
#if FW_HAS_PIXELS
    assert(adc & pinBit(fw::board::profile.pixels.pin));
#endif
#if defined(CONFIG_IDF_TARGET_ESP32S3) && ARDUINO_USB_CDC_ON_BOOT
    assert((adc & (pinBit(19) | pinBit(20))) == (pinBit(19) | pinBit(20)));
#endif
#if defined(ST7735_160x80)
    if (config.oled_enable) {
        for (const int pin : {38, 39, 40, 41, 42})
            assert(adc & pinBit(pin));
#ifdef HELTEC_HTIT_TRACKER
        assert(adc & pinBit(21));
#elif defined(APRS_LORA_DONGLE)
        assert(adc & pinBit(16));
#endif
    }
#endif
#if defined(OLED) && !defined(SH1106) && defined(HELTEC_V3_GPS)
    if (config.oled_enable)
        assert(adc & pinBit(21));
#endif
}

void factoryProfile(char **argv)
{
    config.message_commands = fw::CommandMode::Insecure;
    defaultConfig(config);
    assert(config.message_commands == fw::CommandMode::Off); // No board lets messages run commands from the start.
#ifdef T_BEAM_S3_1W
    // Check the factory mapping against the schematic, independent of the
    // aggregate pin mask, which cannot detect swapped signal names.
    assert(config.rf.type == RF_SX1262 && config.rf.en);
    assert(config.rf.rx_gpio == 21 && config.rf.tx_gpio == -1);
    assert(config.rf.dio1_gpio == 1 && config.rf.dio0_gpio == 38);
    assert(config.rf.reset_gpio == 3 && config.rf.nss_gpio == 15);
    assert(config.rf.sclk_gpio == 13 && config.rf.miso_gpio == 12 && config.rf.mosi_gpio == 11);
    assert(config.pwr_gpio == 40 && config.pwr_active);
#endif
    if (std::strcmp(argv[1], "factory_radio_off") == 0) {
        config.rf.en = false;
#ifdef RF2
        config.rf1.en = false;
#endif
    }
#ifdef RF2
    if (std::strcmp(argv[1], "factory_rf1_only") == 0) {
        assert(config.rf1.en);
        config.rf.en = false;
    }
#endif
    const int primarySda = std::atoi(argv[2]);
    const int primaryScl = std::atoi(argv[3]);
    const int secondarySda = std::atoi(argv[4]);
    const int secondaryScl = std::atoi(argv[5]);
    initBuses();

    assert(buses[0].running == (primarySda >= 0));
    assert(buses[0].sda == primarySda && buses[0].scl == primaryScl);
    assert(buses[0].begins == (primarySda >= 0 ? 1U : 0U));
    if (TEST_CONTROLLERS == 2) {
        assert(buses[1].running == (secondarySda >= 0));
        assert(buses[1].sda == secondarySda && buses[1].scl == secondaryScl);
        assert(buses[1].begins == (secondarySda >= 0 ? 1U : 0U));
    } else {
        assert(secondarySda < 0 && secondaryScl < 0);
    }
#ifdef OLED
    expectDisplay(config.oled_enable && primarySda >= 0, config.oled_enable && primarySda >= 0);
#else
    expectDisplay(false, false);
#endif
    if (pmuBus >= 0)
        assert(buses[pmuBus].clock == 100000);
    const auto mask = serialPins();
    expectPmuPins(mask);
    expectAdcProfile(mask);
    std::printf("%013" PRIx64 " %013" PRIx64 " %d\n", mask, adcPins(), int(fw::board::batteryGateAvailable()));
    assert(!(mask & pinBit(config.gnss_pps_gpio)) || !config.gnss_enable);
    bool enabled[] = {config.uart0_enable, config.uart1_enable, config.uart2_enable};
#ifdef PPPOS
    if (config.ppp_enable) {
        assert(config.ppp_serial < 3);
        enabled[config.ppp_serial] = false;
        assert(!(mask & (pinBit(config.ppp_rx_gpio) | pinBit(config.ppp_tx_gpio) |
                         pinBit(config.ppp_rst_gpio) | pinBit(config.ppp_pwr_gpio))));
    }
#endif
    const int rx[] = {config.uart0_rx_gpio, config.uart1_rx_gpio, config.uart2_rx_gpio};
    const int tx[] = {config.uart0_tx_gpio, config.uart1_tx_gpio, config.uart2_tx_gpio};
    for (int controller = 0; controller < 3; ++controller) {
        if (enabled[controller])
            assert(!(mask & (pinBit(rx[controller]) | pinBit(tx[controller]))));
    }
    if (config.modbus_enable)
        assert(!(mask & pinBit(config.modbus_de_gpio)));
#if FW_HAS_IP5306
    assert(buses[0].registers[IP5306_I2C_ADDRESS][0] & IP5306_SYS_CTL0_BOOST_OUTPUT_EN);
#endif
}
#endif

Result currentResult()
{
    ++transfers;
    if (transfers != failTransfer)
        return Result::Success;
    return result;
}
} // namespace

TwoWire Wire(0);
#if TEST_CONTROLLERS == 2
TwoWire Wire1(1);
#endif

bool TwoWire::begin(int sda, int scl, uint32_t clockHz)
{
    held(controller_);
    auto &bus = buses[controller_];
    ++bus.begins;
    if (!bus.beginOk)
        return false;
    bus.running = true;
    bus.sda = sda;
    bus.scl = scl;
    bus.clock = clockHz;
    pins[sda] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, static_cast<int8_t>(controller_)};
    pins[scl] = {ESP32_BUS_TYPE_I2C_MASTER_SCL, static_cast<int8_t>(controller_)};
    return true;
}
uint32_t TwoWire::getClock()
{
    held(controller_);
    return buses[controller_].clock;
}
uint16_t TwoWire::getTimeOut()
{
    held(controller_);
    return 50;
}

bool i2cIsInit(uint8_t controller)
{
    held(controller);
    return buses[controller].running;
}

esp_err_t i2cWrite(uint8_t controller, uint16_t address, const uint8_t *data,
                   size_t size, uint32_t timeout)
{
    held(controller);
    assert(buses[controller].running && timeout == 50 && size >= 2 && size <= 8);
    assert(transfers < sizeof(trace) / sizeof(trace[0]));
    trace[transfers] = {controller, address, data[0], false, size - 1};
    const auto status = currentResult();
    if (status != Result::Success)
        return status == Result::Timeout ? ESP_ERR_TIMEOUT : ESP_FAIL;
    std::memcpy(buses[controller].registers[address] + data[0], data + 1, size - 1);
    return ESP_OK;
}
esp_err_t i2cRead(uint8_t, uint16_t, uint8_t *, size_t, uint32_t, size_t *)
{
    assert(false);
    return ESP_FAIL;
}
esp_err_t i2cWriteReadNonStop(uint8_t controller, uint16_t address,
                              const uint8_t *data, size_t size,
                              uint8_t *output, size_t requested,
                              uint32_t timeout, size_t *count)
{
    held(controller);
    assert(buses[controller].running && timeout == 50 && size == 1 && requested <= 7);
    assert(transfers < sizeof(trace) / sizeof(trace[0]));
    trace[transfers] = {controller, address, data[0], true, requested};
    const auto status = currentResult();
    if (duringRead) {
        auto callback = duringRead;
        duringRead = nullptr;
        callback();
        held(controller);
    }
    if (status == Result::Nack || status == Result::Timeout)
        return status == Result::Timeout ? ESP_ERR_TIMEOUT : ESP_FAIL;
    *count = status == Result::ShortRead ? requested - 1 : requested;
    std::memcpy(output, buses[controller].registers[address] + data[0], *count);
    return ESP_OK;
}

peripheral_bus_type_t perimanGetPinBusType(uint8_t pin) { return pins[pin].type; }
int8_t perimanGetPinBusNum(uint8_t pin) { return pins[pin].controller; }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    if (failCreate)
        return nullptr;
    assert(mutexCreates < TEST_CONTROLLERS);
    mutexes[mutexCreates++] = storage;
    return storage;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait)
{
    assert(mutex);
    lastWait = wait;
    if (mutex->holder)
        return pdFALSE;
    mutex->holder = task;
    ++takes;
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex && mutex->holder == task);
    mutex->holder = nullptr;
    ++gives;
    return pdTRUE;
}
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t mutex) { return mutex->holder; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return task; }
void pinMode(int pin, int) { pins[pin] = {ESP32_BUS_TYPE_GPIO, -1}; }
void digitalWrite(int, int) {}
void analogReadResolution(int) {}
void analogSetAttenuation(int) {}
void setCpuFrequencyMhz(int) {}
uint32_t millis() { return 0; }
void testLog(const char *format, ...)
{
    clean();
    if (std::strcmp(format, "I2C%d unavailable at boot (status %u)") == 0) {
        va_list args;
        va_start(args, format);
        const int controller = va_arg(args, int);
        const auto status = static_cast<I2cStatus>(va_arg(args, unsigned));
        va_end(args);
        if (controller == 0)
            primaryBootError = status;
    }
}
bool getLocalTime(struct tm *out, uint32_t) { clean(); return gmtime_r(&wallClock, out) != nullptr; }
extern "C" int settimeofday(const timeval *tv, const struct timezone *) noexcept
{
    clean();
    wallClock = tv->tv_sec;
    return 0;
}
extern "C" time_t time(time_t *result) noexcept
{
    if (result)
        *result = wallClock;
    return wallClock;
}

#ifdef NAWS4
bool setupPower() { return approveI2c(pmuBus, true, pmuSda, pmuScl, 100000) == I2cStatus::Ready; }
#elif defined(T_BEAM_S3_BPF) || defined(T_BEAM_S3_SUPREME) || defined(TTGO_T_Beam_V1_2)
void setupPower() { approveI2c(pmuBus, true, pmuSda, pmuScl, 100000); }
#endif

int main(int argc, char **argv)
{
    assert(argc >= 2);
    assert(!fw::board::displayDevice(0x3C).isBound());
    const char *scenario = argv[1];
    failCreate = std::strcmp(scenario, "no_mutex") == 0;
    assert(initializeI2cOwners() != failCreate);
    if (std::strcmp(scenario, "begin_failure") == 0)
        buses[pmuBus == 1 ? 1 : 0].beginOk = false;
    if (std::strcmp(scenario, "pin_claim") == 0 && pmuBus == 0) {
#if defined(NAWS4) || defined(T_BEAM_S3_BPF)
        pins[pmuSda] = {ESP32_BUS_TYPE_GPIO, -1};
#endif
    }
    initEarlyHardware();
#ifdef NAWS4
    // Its reset pin can belong to a radio, which only the settings tell.
    assert(!buses[pmuBus].running);
#endif
    initPowerAfterSettings();
    if (std::strcmp(scenario, "normal") == 0) normal();
    else if (std::strcmp(scenario, "disabled") == 0) disabled();
    else if (std::strcmp(scenario, "conflict") == 0) conflict();
    else if (std::strcmp(scenario, "begin_failure") == 0) beginFailure();
    else if (std::strcmp(scenario, "no_mutex") == 0) noMutex();
    else if (std::strcmp(scenario, "reserved") == 0) reserved();
    else if (std::strcmp(scenario, "negative") == 0) negative();
    else if (std::strcmp(scenario, "pin_claim") == 0) pinClaim();
    else if (std::strcmp(scenario, "radio_enabled") == 0) radioPins(true);
    else if (std::strcmp(scenario, "radio_disabled") == 0) radioPins(false);
    else if (std::strcmp(scenario, "invalid_configured_pin") == 0) invalidConfiguredPin();
    else if (std::strcmp(scenario, "configured_controls") == 0) configuredControls();
#ifdef SDCARD
    else if (std::strcmp(scenario, "sd_only_i2c") == 0) sdOnlyI2c();
#endif
    else if (std::strcmp(scenario, "boot_power_and_i2c") == 0) bootPowerAndI2c();
    else if (std::strcmp(scenario, "gate_conflict") == 0) {
        assert(argc == 3);
        gateConflict(std::atoi(argv[2]));
    }
    else if (std::strcmp(scenario, "fixed_analog_pin") == 0) {
        assert(argc == 4);
        fixedAnalogPin(std::atoi(argv[2]), std::atoi(argv[3]));
    }
#ifdef RF2
    else if (std::strcmp(scenario, "radio2_spi") == 0) radio2SpiAlias();
#endif
#ifdef T_BEAM_S3_1W
    else if (std::strcmp(scenario, "one_w_radio_pin") == 0) {
        assert(argc == 5);
        oneWRadioPin(std::atoi(argv[2]), std::atoi(argv[3]), std::atoi(argv[4]) != 0);
    }
    else if (std::strcmp(scenario, "one_w_disabled_serial_pins") == 0)
        oneWDisabledSerialPins();
    else if (std::strcmp(scenario, "one_w_analog_conflict") == 0) {
        assert(argc == 3);
        oneWAnalogConflict(std::atoi(argv[2]) != 0);
    }
    else if (std::strcmp(scenario, "one_w_serial_only_pin") == 0) {
        assert(argc == 4);
        oneWSerialOnlyPin(std::atoi(argv[2]), std::atoi(argv[3]));
    }
#endif
#ifdef TEST_FACTORY_CONFIG
    else if (std::strcmp(scenario, "factory") == 0 ||
             std::strcmp(scenario, "factory_radio_off") == 0 ||
             std::strcmp(scenario, "factory_rf1_only") == 0) {
        assert(argc == 6);
        factoryProfile(argv);
    }
#endif
    else assert(false);
    clean();
}
