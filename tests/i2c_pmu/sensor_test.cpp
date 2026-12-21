#include "board/battery_state.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "devices.h"
#include "i2c/axp2101.h"
#include "mock_bus.h"

#include <cassert>
#include <cstdio>

namespace {

using namespace fw::sensor;

struct SensorFixture {
    SensorData rows[SENSOR_NUMBER]{};
    SensorInputs inputs{};
    SensorCore core{rows};

    void setRow(int row, uint16_t type, uint16_t address, uint16_t seconds)
    {
        auto &entry = inputs.sensor[row];
        entry.enable = true;
        entry.port = PORT_BATTERY;
        entry.type = type;
        entry.address = address;
        entry.samplerate = seconds;
        entry.averagerate = 60;
        entry.eqns[1] = 1;
    }

    void initialize()
    {
        uint16_t enabled = 0;
        for (int row = 0; row < SENSOR_NUMBER; ++row)
            if (inputs.sensor[row].enable)
                enabled |= uint16_t{1} << row;
        assert(core.start(test::nowMs));
        assert(core.fixedSetupComplete(test::nowMs));
        assert(core.acceptInputs(enabled, true, false, enabled, 0, test::nowMs) == InputsOutcome::BeginInit);
        for (int row = 0; row < SENSOR_NUMBER; ++row) {
            if (!core.needsInit(row))
                continue;
            Ticket ticket;
            assert(core.issueInit(row, test::nowMs, ticket));
            assert(core.finishInit(ticket, InitOutcome::Attempted, test::nowMs));
        }
        assert(core.completeInit(test::nowMs));
        test::nowMs += 10001;
    }

    Ticket issue(int trigger, uint16_t targets)
    {
        Ticket ticket;
        assert(core.issueRead(trigger, test::nowMs, targets, test::nowMs, ticket));
        return ticket;
    }

    bool sample(int trigger, uint16_t expectedTargets)
    {
        uint16_t coveredRows = 0;
        const auto targets = measurementTargets(inputs, trigger, core, test::nowMs, coveredRows);
        assert(targets == expectedTargets && coveredRows == expectedTargets);
        const auto ticket = issue(trigger, targets);
        const Reading reading(inputs, core, ticket);
        const bool success = readAxp2101Battery(reading);
        assert(core.finishRead(ticket, inputs.sensor[trigger].samplerate, success, test::nowMs));
        return success;
    }
};

struct BusCounts {
    unsigned voltage = test::voltageReads;
    unsigned percent = test::percentReads;
    unsigned takes[2] = {test::takeAttempts[0], test::takeAttempts[1]};

    void expect(unsigned controller, unsigned leaseAttempts, unsigned mv, unsigned pct) const
    {
        assert(test::takeAttempts[controller] == takes[controller] + leaseAttempts);
        assert(test::takeAttempts[1 - controller] == takes[1 - controller]);
        assert(test::voltageReads == voltage + mv && test::percentReads == percent + pct);
    }
};

void expectRetained(const SensorData &row, const SensorData &old, uint32_t deadline)
{
    assert(row.visable == old.visable && row.sample == old.sample && row.average == old.average);
    assert(row.sum == old.sum && row.counter == old.counter &&
           row.timeSample == old.timeSample && row.timeAvg == old.timeAvg);
    assert(row.timeTick == deadline);
}

void testGuards(unsigned controller)
{
    SensorFixture fixture;
    fixture.setRow(0, SENSOR_BAT_VOLTAGE, 0, 5);
    fixture.setRow(1, SENSOR_BAT_PERCENT, 0, 5);
    fixture.setRow(2, SENSOR_BAT_VOLTAGE, 0, 5);
    fixture.inputs.sensor[2].enable = false;
    fixture.setRow(3, SENSOR_BAT_PERCENT, 0, 5);
    fixture.inputs.sensor[3].port = PORT_UART0;
    fixture.setRow(4, SENSOR_TEMPERATURE, 0, 5);
    fixture.initialize();
    const BusCounts before;

    const Ticket empty = fixture.issue(0, 0);
    assert(!readAxp2101Battery(Reading(fixture.inputs, fixture.core, empty)));
    assert(fixture.core.cancel(empty, test::nowMs));

    const Ticket canceled = fixture.issue(0, 3);
    const Reading stale(fixture.inputs, fixture.core, canceled);
    assert(fixture.core.cancel(canceled, test::nowMs));
    assert(!readAxp2101Battery(stale));

    const Ticket wrongTrigger = fixture.issue(4, 0x1f);
    assert(!readAxp2101Battery(Reading(fixture.inputs, fixture.core, wrongTrigger)));
    assert(fixture.core.cancel(wrongTrigger, test::nowMs));

    const Ticket active = fixture.issue(0, 3);
    assert(!readAxp2101Battery(stale));
    SensorInputs disabled = fixture.inputs;
    disabled.sensor[0].enable = false;
    assert(!readAxp2101Battery(Reading(disabled, fixture.core, active)));
    const Reading resolved(fixture.inputs, fixture.core, active);
    assert(resolved.sample(0, 1.25));
    assert(!readAxp2101Battery(resolved)); // Trigger resolved, another recipient pending.
    assert(!fixture.rows[1].visable);
    assert(fixture.core.finishRead(active, 5, true, test::nowMs));
    assert(!readAxp2101Battery(resolved));
    before.expect(controller, 0, 0, 0);

    // A malformed mask cannot route reads outside enabled AXP2101 rows.
    const Ticket excess = fixture.issue(1, 0x1e);
    assert(readAxp2101Battery(Reading(fixture.inputs, fixture.core, excess)));
    assert(fixture.rows[1].sample == PMU.batteryPercent);
    for (int row = 2; row <= 4; ++row)
        assert(!fixture.rows[row].visable);
    before.expect(controller, 1, 0, 1);
    assert(fixture.core.finishRead(excess, 5, true, test::nowMs));

    const SensorInputs old = fixture.inputs;
    fixture.inputs.sensor[0].address = 0x35;
    assert(fixture.core.acceptInputs(0x1b, true, false, 1, 0, test::nowMs) == InputsOutcome::Accepted);
    test::nowMs = fixture.rows[0].timeTick + 1;
    const Ticket next = fixture.issue(0, 3);
    assert(next.generation != active.generation);
    assert(!readAxp2101Battery(Reading(old, fixture.core, active)));
    before.expect(controller, 1, 0, 1);
    assert(fixture.core.cancel(next, test::nowMs));
    test::checkClean();
}

} // namespace

void checkSensorOffline()
{
    SensorFixture fixture;
    fixture.setRow(0, SENSOR_BAT_VOLTAGE, 0, 5);
    fixture.setRow(1, SENSOR_BAT_PERCENT, 0, 60);
    fixture.initialize();
    const BusCounts before;
    assert(!fixture.sample(0, 3));
    for (int row = 0; row < 2; ++row)
        assert(!fixture.rows[row].visable && fixture.rows[row].timeTick == test::nowMs + 30000);
    before.expect(0, 0, 0, 0);
}

void checkSensor(unsigned controller)
{
    testGuards(controller);

    SensorFixture fixture;
    fixture.setRow(0, SENSOR_BAT_VOLTAGE, 0, 5);
    fixture.setRow(1, SENSOR_BAT_PERCENT, 0x35, 60);
    fixture.setRow(2, SENSOR_BAT_VOLTAGE, UINT16_MAX, 5);
    fixture.inputs.sensor[0].eqns[1] = 2;
    fixture.inputs.sensor[0].eqns[2] = 0.5F;
    fixture.setRow(3, SENSOR_BAT_PERCENT, 0, 5);
    fixture.inputs.sensor[3].enable = false;
    fixture.setRow(4, SENSOR_BAT_PERCENT, 0, 5);
    fixture.inputs.sensor[4].port = PORT_UART0;
    fixture.setRow(5, SENSOR_CURRENT, 0, 5);
    // User I2C settings and row addresses cannot replace the board PMU binding.
    fixture.inputs.i2c_enable = fixture.inputs.i2c1_enable = false;
    fixture.inputs.i2c_sda_pin = fixture.inputs.i2c1_sda_pin = 1;
    fixture.inputs.i2c_sck_pin = fixture.inputs.i2c1_sck_pin = 1;
    fixture.initialize();

    const auto retained = fw::board::batterySnapshot();
    const BusCounts initial;
    assert(fixture.sample(0, 7));
    initial.expect(controller, 1, 1, 1);
    const double volts = static_cast<float>(3950.0 / 1000);
    assert(fixture.rows[0].sample == volts * 2 + 0.5);
    assert(fixture.rows[1].sample == 72 && fixture.rows[2].sample == volts);
    assert(fixture.rows[0].timeTick == test::nowMs + 5000);
    assert(fixture.rows[1].timeTick == test::nowMs + 60000);
    for (int row = 3; row <= 5; ++row)
        assert(!fixture.rows[row].visable);
    test::checkClean();

    // A short sample period does not move the deadline of the slow row.
    const auto previousPercent = fixture.rows[1];
    const BusCounts fast;
    test::nowMs += 5001;
    PMU.batteryMillivolts = 4150;
    PMU.batteryPercent = 80;
    assert(fixture.sample(0, 5));
    fast.expect(controller, 1, 1, 0);
    expectRetained(fixture.rows[1], previousPercent, previousPercent.timeTick);
    assert(fixture.rows[2].sample == static_cast<float>(4150.0 / 1000));

    test::nowMs = fixture.rows[1].timeTick + 1;
    PMU.batteryMillivolts = 0;
    PMU.batteryPercent = 100;
    const auto previousVoltage = fixture.rows[0];
    const auto previousSecond = fixture.rows[2];
    const BusCounts partialVoltage;
    assert(!fixture.sample(0, 7));
    partialVoltage.expect(controller, 1, 1, 1);
    expectRetained(fixture.rows[0], previousVoltage, test::nowMs + 30000);
    expectRetained(fixture.rows[2], previousSecond, test::nowMs + 30000);
    assert(fixture.rows[1].sample == 100 && fixture.rows[1].timeTick == test::nowMs + 60000);

    test::nowMs = fixture.rows[1].timeTick + 1;
    PMU.batteryMillivolts = 3981;
    PMU.batteryPercent = -1;
    const auto goodPercent = fixture.rows[1];
    const BusCounts partialPercent;
    assert(fixture.sample(0, 7)); // Successful trigger despite a failed recipient.
    partialPercent.expect(controller, 1, 1, 1);
    expectRetained(fixture.rows[1], goodPercent, test::nowMs + 30000);
    assert(fixture.rows[2].sample == static_cast<float>(3981.0 / 1000));

    // Reverse trigger order: valid voltage recipients still publish.
    for (int invalid : {-1, 101, 255}) {
        test::nowMs = fixture.rows[1].timeTick + 1;
        PMU.batteryPercent = invalid;
        const auto oldPercent = fixture.rows[1];
        const BusCounts failure;
        assert(!fixture.sample(1, 7));
        failure.expect(controller, 1, 1, 1);
        expectRetained(fixture.rows[1], oldPercent, test::nowMs + 30000);
        assert(fixture.rows[2].timeSample == test::nowMs);
    }

    test::nowMs = fixture.rows[1].timeTick + 1;
    PMU.batteryPercent = 0;
    assert(fixture.sample(1, 7));
    assert(fixture.rows[1].sample == 0);

    test::nowMs = fixture.rows[1].timeTick + 1;
    const auto lastVoltage = fixture.rows[0];
    const auto lastPercent = fixture.rows[1];
    PMU.batteryMillivolts = 0;
    PMU.batteryPercent = -1;
    const BusCounts absent;
    assert(!fixture.sample(0, 7));
    absent.expect(controller, 1, 1, 1);
    expectRetained(fixture.rows[0], lastVoltage, test::nowMs + 30000);
    expectRetained(fixture.rows[1], lastPercent, test::nowMs + 30000);

    // Contention with another task must release no resource owned by it.
    PMU.batteryMillivolts = 3950;
    PMU.batteryPercent = 72;
    test::nowMs += 30001;
    {
        fw::bus::I2cVendorLease held(fw::board::pmuDevice(), 500);
        assert(held);
        test::otherTask = true;
        const BusCounts busy;
        assert(!fixture.sample(0, 7));
        busy.expect(controller, 1, 0, 0);
        test::otherTask = false;
        test::checkHeld(controller);
    }
    test::checkClean();
    expectRetained(fixture.rows[0], lastVoltage, test::nowMs + 30000);
    expectRetained(fixture.rows[1], lastPercent, test::nowMs + 30000);

    test::nowMs += 30001;
    {
        fw::bus::I2cPause pause;
        assert(pause);
        pause.commit();
        test::otherTask = true;
        const BusCounts paused;
        assert(!fixture.sample(1, 7));
        paused.expect(controller, 0, 0, 0);
        test::otherTask = false;
        assert(fw::bus::resumeI2c());
    }
    test::checkClean();
    expectRetained(fixture.rows[0], lastVoltage, test::nowMs + 30000);
    expectRetained(fixture.rows[1], lastPercent, test::nowMs + 30000);

    test::nowMs += 30001;
    test::loseBus(controller);
    const BusCounts lost;
    assert(!fixture.sample(0, 7));
    lost.expect(controller, 1, 0, 0);
    test::checkClean();
    assert(fw::bus::recoverI2c(controller, 500) == fw::bus::I2cStatus::Ready);
    test::nowMs += 30001;
    const BusCounts recovered;
    assert(fixture.sample(1, 7));
    recovered.expect(controller, 1, 1, 1);
    assert(fixture.rows[0].sample == volts * 2 + 0.5 && fixture.rows[1].sample == 72);
    test::checkClean();

    const auto snapshot = fw::board::batterySnapshot();
    assert(snapshot.voltage == retained.voltage && snapshot.maintenanceValid == retained.maintenanceValid);
    puts("AXP2101 SYS_BAT guards, partial reads, due recipients and recovery passed");
}
