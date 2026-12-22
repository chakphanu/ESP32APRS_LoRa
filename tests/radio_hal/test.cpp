// Compiles the production RadioHal.cpp against a recording RadioLib fake.
#include "../../lib/LibAPRS_LoRa/RadioHal.cpp"
#include <cassert>
#include <cstdio>

// Declared but never defined in production; Clang needs the key function.
bool IRadioHal::fifoGet(volatile uint8_t *, int, volatile int *) { return false; }

#if defined(T_BEAM_S3_1W)
constexpr int expectedRamp = RADIOLIB_SX126X_PA_RAMP_1700U;
#else
constexpr int expectedRamp = RADIOLIB_SX126X_PA_RAMP_200U;
#endif

static void check(IRadioHal &hal, bool fsk, int8_t power)
{
    calls.clear();
    ramp = -1;
    const int state = fsk ? hal.beginFSK(433.0F, 9.6F, 2.4F, 25.0F, power)
                          : hal.begin(433.0F, 125.0F, 12, 5, 0x12, power, 8, 1, 3.0F);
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

int main()
{
    SPIClass spi;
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
    std::puts("RadioHal passed: SX1262 PA ramp, receiver start");
}
