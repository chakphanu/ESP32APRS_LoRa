// Compiles the production radio_hal.cpp against a recording RadioLib fake.
#include "../../lib/LibAPRS_LoRa/radio_hal.cpp"
#include <cassert>
#include <cstdio>

// Declared but never defined in production; Clang needs the key function.
bool IRadioHal::fifoGet(volatile uint8_t *, int, volatile int *) { return false; }

#if defined(T_BEAM_S3_1W)
constexpr int expectedRamp = RADIOLIB_SX126X_PA_RAMP_1700U;
#else
constexpr int expectedRamp = RADIOLIB_SX126X_PA_RAMP_200U;
#endif

static int begin(IRadioHal &hal, bool fsk, int8_t power)
{
    return fsk ? hal.beginFSK(433.0F, 9.6F, 2.4F, 25.0F, power)
               : hal.begin(433.0F, 125.0F, 12, 5, 0x12, power, 8, 1, 3.0F);
}

// The PA must not send before the chip has taken the switch and the ramp: any
// refusal fails the begin, also one that only the next status shows.
template<typename Chip>
static void checkPa(SPIClass &spi)
{
    constexpr bool hasRamp = expectedRamp != RADIOLIB_SX126X_PA_RAMP_200U;
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    for (const bool fsk : {false, true}) {
        switched = false;
        assert(begin(hal, fsk, 10) == 0 && switched);
        for (int *result : {&switchResult, &rampResult, &streamResult}) {
            *result = -707;
            assert(begin(hal, fsk, 10) == (result == &rampResult && !hasRamp ? 0 : -707));
            *result = 0;
        }
    }
}

static void check(IRadioHal &hal, bool fsk, int8_t power)
{
    calls.clear();
    ramp = -1;
    const int state = begin(hal, fsk, power);
    assert(state == beginResult);
    assert(calls.front() == (fsk ? Call::BeginFsk : Call::BeginLora));
    // A failed begin must not touch the chip again.
    const bool ok = beginResult == RADIOLIB_ERR_NONE;
    assert(ramp == (ok ? expectedRamp : RADIOLIB_SX126X_PA_RAMP_200U));
    assert(calls.size() == (ok && expectedRamp != RADIOLIB_SX126X_PA_RAMP_200U ? 2U : 1U));
}

// An SX126x or SX128x tells only with the next command that it could not enter
// receive mode. An SX127x reads its mode back itself.
template<typename Chip>
static void checkReceive(SPIClass &spi, bool asks)
{
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    for (const int started : {0, -16, -707})
        for (const int status : {0, -705, -706, -707}) {
            receiveResult = started;
            streamResult = status;
            Module::streamChecks = 0;
            assert(hal.startReceive() == (started ? started : asks ? status : 0));
            assert(Module::streamChecks == (asks && !started));
        }
    receiveResult = streamResult = 0;
}

using fw::radio::Reception;

// Preamble and header are latched as flags, which must not reach the interrupt
// pin. Only those two are cleared: an RX_DONE must stay.
template<typename Chip>
static void checkReception(SPIClass &spi, uint16_t preamble, uint16_t header, uint8_t command)
{
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    assert(hal.startReceive() == 0);
    assert((rxFlags & preamble) && (rxFlags & header) && !(rxMask & (preamble | header)));
    irqStatus = 0x02;
    assert(hal.reception() == Reception::None);
    irqStatus = preamble;
    assert(hal.reception() == Reception::Preamble);
    irqStatus = preamble | header;
    assert(hal.reception() == Reception::Header);
    clearCommand = clearedFlags = 0;
    hal.clearReception();
    assert(clearCommand == command && clearedFlags == (preamble | header));
    irqStatus = 0;
}

// An SX127x reports the live state of its modem, which nothing can clear.
template<typename Chip>
static void checkModemStatus(SPIClass &spi)
{
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    for (const uint8_t status : {0x00, 0x04, 0x10, 0x14}) { // Receiving, clear.
        modemStatus = status;
        assert(hal.reception() == Reception::None);
    }
    for (const uint8_t status : {0x01, 0x03, 0x07}) {
        modemStatus = status;
        assert(hal.reception() == Reception::Preamble);
    }
    for (const uint8_t status : {0x08, 0x0F}) {
        modemStatus = status;
        assert(hal.reception() == Reception::Header);
    }
    clearCommand = 0;
    hal.clearReception();
    assert(clearCommand == 0);
    modemStatus = 0;
}

// The coding rate of the header of the frame at hand: bits 7:5 of the modem
// status of an SX127x, bits 6:4 of a register of an SX126x. 5 to 8, 0 unknown.
template<typename Chip>
static void checkCodingRate(SPIClass &spi, bool sx127x, bool sx126x)
{
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    for (int field = 0; field < 8; ++field)
    {
        const uint8_t expected = field >= 1 && field <= 4 ? field + 4 : 0;
        // The other bits of both must not matter.
        modemStatus = field << 5 | 0x1F;
        headerRegister = 0x8F | field << 4;
        irqStatus = 0x02 | 0x40; // Done, with a CRC error.
        assert(hal.rxCodingRate() == (sx127x || sx126x ? expected : 0));
    }
    // After a header error the register of an SX126x is of an earlier frame.
    headerRegister = 0x10;
    modemStatus = 0x20;
    irqStatus = 0x20;
    assert(hal.rxCodingRate() == (sx127x ? 5 : 0));
    modemStatus = headerRegister = 0;
    irqStatus = 0;
}

// The scan ends with the interrupt, or with an error when the chip died and
// gives none. RadioLib would wait for ever.
template<typename Chip>
static void checkScan(SPIClass &spi, bool sx127x)
{
    constexpr int irq = 2, gpio = 4;
    RadioHal<Chip> hal(spi, 1, irq, 3, gpio);
    for (const uint32_t start : {1000u, UINT32_MAX - 20}) {
        const auto scan = [&](uint32_t irqAfter, uint32_t gpioAfter) {
            clockMs = start;
            highFrom[irq] = start + irqAfter;
            highFrom[gpio] = start + gpioAfter;
            return hal.scanChannel(100);
        };
        scanStart = 0;
        for (const int result : {RADIOLIB_CHANNEL_FREE, RADIOLIB_PREAMBLE_DETECTED, -702}) {
            scanResult = result;
            // CadDone alone requires a read of the IRQ flags on all chips.
            assert(scan(68, 9999) == result);
            assert(clockMs == start + 68);
            assert(scan(68, 30) == (sx127x ? RADIOLIB_PREAMBLE_DETECTED : result));
            assert(scan(100, 9999) == result);
            if (sx127x && result == RADIOLIB_PREAMBLE_DETECTED)
                assert(scan(68, 68) == RADIOLIB_PREAMBLE_DETECTED);
        }
        assert(scan(9999, 9999) == RADIOLIB_ERR_SPI_CMD_TIMEOUT);
        assert(clockMs - start >= 100 && clockMs - start <= 102);
        // The task was paused past the limit, but the interrupt came in time.
        stallMs = 500;
        scanResult = RADIOLIB_CHANNEL_FREE;
        assert(scan(68, 9999) == RADIOLIB_CHANNEL_FREE && stallMs == 0);
        scanStart = -707;
        assert(scan(9999, 9999) == -707 && clockMs == start);
    }
    // An SX127x without DIO1 has no second pin.
    RadioHal<Chip> single(spi, 1, irq, 3, -1);
    scanStart = 0;
    for (const int result : {RADIOLIB_CHANNEL_FREE, RADIOLIB_PREAMBLE_DETECTED}) {
        clockMs = 1000;
        highFrom[irq] = 1068;
        scanResult = result;
        assert(single.scanChannel(100) == result && clockMs == 1068);
    }
    highFrom[irq] = clockMs + 200;
    assert(single.scanChannel(100) == RADIOLIB_ERR_SPI_CMD_TIMEOUT);
}

// The driver sets the power it is given. It must not choose a higher one.
template<typename Chip>
static void checkPower(SPIClass &spi)
{
    RadioHal<Chip> hal(spi, 1, 2, 3, 4);
    for (int dBm = 2; dBm <= 20; dBm++) {
        assert(hal.setOutputPower(dBm) == RADIOLIB_ERR_NONE && sentPower == dBm);
    }
}

int main()
{
    SPIClass spi;
    {
        RadioHal<SX1278> fsk(spi, 1, 2, 3, 4);
        for (const int length : {0, 64, 65, 255})
            assert(fsk.fixedPacketLengthMode(length) == 0 && fixedBytes == length);
    }
    checkScan<SX1272>(spi, true);
    checkScan<SX1273>(spi, true);
    checkScan<SX1276>(spi, true);
    checkScan<SX1278>(spi, true);
    checkScan<SX1279>(spi, true);
    checkScan<SX1262>(spi, false);
    checkScan<SX1268>(spi, false);
    checkScan<SX1280>(spi, false);
    checkScan<SX1281>(spi, false);
    checkScan<SX1282>(spi, false);
    checkPower<SX1272>(spi);
    checkPower<SX1273>(spi);
    checkPower<SX1276>(spi);
    checkPower<SX1278>(spi);
    checkPower<SX1279>(spi);
    checkReceive<SX1272>(spi, false);
    checkReceive<SX1273>(spi, false);
    checkReceive<SX1276>(spi, false);
    checkReceive<SX1278>(spi, false);
    checkReceive<SX1279>(spi, false);
    checkReceive<SX1262>(spi, true);
    checkReceive<SX1268>(spi, true);
    checkReceive<SX1280>(spi, true);
    checkReceive<SX1281>(spi, true);
    checkReceive<SX1282>(spi, true);
    checkModemStatus<SX1272>(spi);
    checkModemStatus<SX1273>(spi);
    checkModemStatus<SX1276>(spi);
    checkModemStatus<SX1278>(spi);
    checkModemStatus<SX1279>(spi);
    checkCodingRate<SX1272>(spi, true, false);
    checkCodingRate<SX1273>(spi, true, false);
    checkCodingRate<SX1276>(spi, true, false);
    checkCodingRate<SX1278>(spi, true, false);
    checkCodingRate<SX1279>(spi, true, false);
    checkCodingRate<SX1262>(spi, false, true);
    checkCodingRate<SX1268>(spi, false, true);
    checkCodingRate<SX1280>(spi, false, false);
    checkCodingRate<SX1281>(spi, false, false);
    checkCodingRate<SX1282>(spi, false, false);
    checkReception<SX1262>(spi, 0x04, 0x10, 0x02);
    checkReception<SX1268>(spi, 0x04, 0x10, 0x02);
    checkReception<SX1280>(spi, 0x8000, 0x10, 0x97);
    checkReception<SX1281>(spi, 0x8000, 0x10, 0x97);
    checkReception<SX1282>(spi, 0x8000, 0x10, 0x97);
    checkPa<SX1262>(spi);
    checkPa<SX1268>(spi);
    RadioHal<SX1262> hal(spi, 1, 2, 3, 4);
    for (int result : {RADIOLIB_ERR_NONE, -2}) {
        beginResult = result;
        for (int8_t power : {-9, 10, 22}) {
            check(hal, false, power);
            check(hal, true, power);
            check(hal, false, power); // Mode change on a live radio.
        }
    }
    // Setup repeats a begin whose power was refused with another power.
    beginResult = -13;
    check(hal, false, 23);
    beginResult = RADIOLIB_ERR_NONE;
    check(hal, false, 10);
    // The output power call after begin must not reset the ramp.
    beginResult = RADIOLIB_ERR_NONE;
    check(hal, true, 22);
    const auto count = calls.size();
    hal.setOutputPower(22);
    assert(ramp == expectedRamp && calls.size() == count);
    std::puts("RadioHal passed: SX1262 PA ramp, receiver start, channel scan, reception");
}
