#include "local_inputs.h"
#include "board/adc.h"
#include "board/battery_state.h"
#include <cassert>
#include <cstdio>
#include <cstring>

std::vector<Event> events;
unsigned long now_ms = 11000;
void (*io_hook)(const char *, int) = nullptr;
void (*critical_exit_hook)() = nullptr;
portMUX_TYPE *pulseHookMux = nullptr;
bool settingsHeld = false, simulatedExternalWriter = false, ioUnderSettings = false;
float VBat = 3.75F, TempNTC = 0;
bool VBat_Flag = true, VbatRead = false;

namespace {

using namespace fw::sensor;

#if defined(TTGO_T_Beam_S3_SUPREME_V3)
constexpr bool legacy = true;
#else
constexpr bool legacy = false;
#endif
#if defined(T_BEAM_S3_1W)
constexpr bool cached = true;
#else
constexpr bool cached = false;
#endif
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
constexpr bool heltec = true;
#else
constexpr bool heltec = false;
#endif

unsigned adcReads, voltageReads, percentReads;
void (*clockHook)() = nullptr;
void (*readHook)() = nullptr;
SensorCore *cancelCore = nullptr;
const Ticket *cancelTicket = nullptr;

void cancelPending()
{
    assert(cancelCore && cancelTicket);
    assert(cancelCore->cancel(*cancelTicket, now_ms));
    cancelCore = nullptr;
    cancelTicket = nullptr;
    readHook = nullptr;
}

unsigned conversions()
{
    return adcReads + voltageReads + percentReads;
}

float rawVoltage(unsigned ordinal)
{
    if (cached)
        return 3.75F;
    if (legacy)
        return double(3950 + ordinal) / 1000;
    if (heltec)
        return double(740 + ordinal) / 204.08F;
    return double(740 + ordinal) / 595.24F;
}

double rowVoltage(float raw)
{
    return heltec ? raw + 0.285F : raw;
}

bool sameRow(const SensorData &a, const SensorData &b)
{
    return a.visable == b.visable && a.sample == b.sample &&
           a.average == b.average && a.sum == b.sum && a.counter == b.counter &&
           a.timeSample == b.timeSample && a.timeAvg == b.timeAvg && a.timeTick == b.timeTick;
}

struct Fixture {
    SensorInputs inputs{};
    SensorData rows[SENSOR_NUMBER]{};
    SensorCore core{rows};
    SensorData previous[SENSOR_NUMBER]{};

    Fixture()
    {
        for (int i = 0; i < 5; ++i) {
            auto &row = inputs.sensor[i];
            row.enable = i != 2 && i != 3;
            row.port = i == 3 ? PORT_UART0 : PORT_BATTERY;
            row.type = i == 3 ? SENSOR_BAT_PERCENT : i == 4 ? SENSOR_TEMPERATURE : SENSOR_BAT_VOLTAGE;
            row.address = i;
            row.eqns[1] = i == 1 ? 2 : 1;
            row.samplerate = i == 0 ? 5 : 60;
            row.averagerate = 600;
        }
        assert(core.start(0) && core.fixedSetupComplete(0));
        assert(core.acceptInputs(0x13, true, true, 0, 0, 0) == InputsOutcome::BeginInit);
        for (int i = 0; i < SENSOR_NUMBER; ++i) {
            if (!core.needsInit(i))
                continue;
            Ticket init;
            assert(core.issueInit(i, 0, init) && core.finishInit(init, InitOutcome::Attempted, 0));
        }
        assert(core.completeInit(0));
        for (int i = 0; i < SENSOR_NUMBER; ++i) {
            auto &row = rows[i];
            row.visable = true;
            row.sample = 70 + i;
            row.average = 80 + i;
            row.sum = 90 + i;
            row.counter = 1;
            row.timeSample = 20;
            row.timeAvg = 10;
            row.timeTick = 10000;
            previous[i] = row;
        }
    }

    Ticket issue(int trigger = 0, bool empty = false)
    {
        const uint16_t targets = measurementTargets(inputs, trigger);
        assert(targets == (legacy ? 0xf : 0x7));
        Ticket ticket;
        assert(core.issueRead(trigger, now_ms, empty ? 0 : targets, now_ms, ticket));
        return ticket;
    }

    void checkRows(uint16_t resolved = 0)
    {
        unsigned ordinal = 0;
        for (int i = 0; i < SENSOR_NUMBER; ++i) {
            if (resolved & (uint16_t{1} << i)) {
                assert(rows[i].sample == (i == 3 ? 72 : rowVoltage(rawVoltage(++ordinal)) *
                                                          inputs.sensor[i].eqns[1]));
                assert(rows[i].counter == previous[i].counter + 1);
                assert(rows[i].sum == previous[i].sum + rows[i].sample);
                assert(rows[i].timeSample >= 11000);
                assert(rows[i].timeTick == rows[i].timeSample +
                                           uint32_t(inputs.sensor[i].samplerate) * 1000);
            } else {
                assert(sameRow(rows[i], previous[i]));
            }
        }
        const unsigned expected = cached ? 0 : ordinal + (legacy && (resolved & 8) ? 1 : 0);
        assert(conversions() == expected);
    }

    void rememberRows()
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            previous[i] = rows[i];
    }
};

bool invoke(const Reading &reading, const char *mode)
{
    const bool success = readBattery(reading);
    std::printf("%s success=%d, ADC=%u, PMU voltage=%u, PMU percent=%u, retained=%.7f\n",
                mode, success, adcReads, voltageReads, percentReads, double(VBat));
    std::fflush(stdout);
    return success;
}

void checkRetained(float expected)
{
    const auto battery = fw::board::batterySnapshot();
    assert(battery.voltage == expected && battery.maintenanceValid);
    assert(!VbatRead);
}

} // namespace

unsigned long adapterClock()
{
    if (clockHook) {
        auto hook = clockHook;
        clockHook = nullptr;
        hook();
    }
    return now_ms;
}

namespace fw::board {
bool readPmuBattery(uint16_t *millivolts, int *percent)
{
    if (millivolts)
        *millivolts = 3950 + ++voltageReads;
    if (percent) {
        ++percentReads;
        *percent = 72;
    }
    if (readHook)
        readHook();
    return true;
}
} // namespace fw::board

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *mode = argv[1];
    fw::board::adcReadHook = [](uint16_t pin, uint32_t &millivolts) {
        assert(pin == fw::board::batteryAdcPin);
        millivolts = 740 + ++adcReads;
        if (readHook)
            readHook();
        return true;
    };
    Fixture fixture;
    const bool empty = std::strcmp(mode, "empty") == 0;
    const int trigger = std::strcmp(mode, "recipient_only") == 0 ? 4 : 0;
    const auto ticket = fixture.issue(trigger, empty);
    const Reading reading(fixture.inputs, fixture.core, ticket);
    const uint16_t targets = ticket.targets;

    if (std::strcmp(mode, "full_battery") == 0) {
        // 4.2 V at the pin of a BUOY. The cut-off is below 3.3 V, whatever the row makes of it.
        fw::board::adcReadHook = [](uint16_t, uint32_t &millivolts) {
            ++adcReads;
            millivolts = 1500;
            return true;
        };
        fixture.inputs.sensor[0].eqns[1] = 0.1F;
        assert(invoke(reading, mode));
        assert(fw::board::batterySnapshot().voltage >= 3.3F);
    } else if (std::strcmp(mode, "canceled") == 0) {
        assert(fixture.core.cancel(ticket, now_ms));
        assert(!invoke(reading, mode));
        fixture.checkRows();
        checkRetained(3.75F);
    } else if (std::strcmp(mode, "resolved") == 0) {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            if (reading.accepts(i))
                assert(reading.publishRaw(i, 42));
        fixture.rememberRows();
        assert(!invoke(reading, mode));
        fixture.checkRows();
        checkRetained(3.75F);
    } else if (std::strcmp(mode, "partial") == 0) {
        assert(reading.publishRaw(0, 42));
        // Skip a resolved percentage row as well on the legacy PMU.
        if (legacy)
            assert(reading.publishRaw(3, 42));
        fixture.rememberRows();
        const uint16_t remaining = targets & ~(legacy ? 9 : 1);
        assert(invoke(reading, mode));
        fixture.checkRows(remaining);
        checkRetained(3.75F);
    } else if (std::strcmp(mode, "inflight") == 0) {
        cancelCore = &fixture.core;
        cancelTicket = &ticket;
        if (cached)
            clockHook = cancelPending; // Reading::sample reads the clock before applying the value.
        else
            readHook = cancelPending;
        assert(!invoke(reading, mode));
        assert(!cancelCore && !cancelTicket && !clockHook);
        assert(conversions() == (cached ? 0U : 1U));
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            assert(sameRow(fixture.rows[i], fixture.previous[i]));
        checkRetained(3.75F);
    } else {
        assert(invoke(reading, mode));
        fixture.checkRows(targets);
        checkRetained(3.75F);
        if (std::strcmp(mode, "duplicate") == 0) {
            fixture.rememberRows();
            VBat = 3.25F;
            const auto before = conversions();
            assert(!invoke(reading, mode));
            assert(conversions() == before);
            for (int i = 0; i < SENSOR_NUMBER; ++i)
                assert(sameRow(fixture.rows[i], fixture.previous[i]));
            checkRetained(3.25F);
        }
        assert(fixture.core.finishRead(ticket, fixture.inputs.sensor[trigger].samplerate, true, now_ms));
    }
    assert(!ioUnderSettings);
    std::printf("%s passed (%u ADC, %u PMU voltage, %u PMU percent)\n",
                mode, adcReads, voltageReads, percentReads);
}
