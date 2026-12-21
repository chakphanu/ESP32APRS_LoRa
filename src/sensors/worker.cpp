#include "devices.h"
#include "pulse.h"
#include "sensors/lifecycle.h"
#include "config.h"
#include "config_persistence.h"
#include "board/power_state.h"
#include "board/bus_pins.h"
#include <Arduino.h>
#include <freertos/task.h>

namespace {

using namespace fw::sensor;

// The worker keeps this snapshot across park and worker recreation so that
// unchanged rain accumulators survive both warm and full initialization.
SensorInputs activeInputs;
bool inputsReceived = false;
SensorCore workerCore(sen);

bool refreshInputs(bool &reset, SensorRowChanges &rowChanges, bool &changed,
                   uint16_t &enabled, bool acceptReset = true)
{
    const fw::settings::Read read;
    if (!acceptReset && fw::sensor::resetRequested())
        return false;
    if (!fw::sensor::takeReset(read, reset))
        return false;
    rowChanges = {};
    changed = false;
    enabled = 0;
    if (!read && inputsReceived)
    {
        // No settings mutex was created at boot, so the boot values are
        // immutable. Reuse their snapshot even across worker recreation.
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            if (activeInputs.sensor[i].enable)
                enabled |= uint16_t{1} << i;
        return true;
    }

    const bool bus0Changed = activeInputs.i2c_enable != config.i2c_enable ||
        activeInputs.i2c_sda_pin != config.i2c_sda_pin || activeInputs.i2c_sck_pin != config.i2c_sck_pin ||
        activeInputs.i2c_freq != config.i2c_freq;
    const bool bus1Changed = activeInputs.i2c1_enable != config.i2c1_enable ||
        activeInputs.i2c1_sda_pin != config.i2c1_sda_pin || activeInputs.i2c1_sck_pin != config.i2c1_sck_pin ||
        activeInputs.i2c1_freq != config.i2c1_freq;
    const auto serial = fw::settings::serialSettings();
    const uint64_t controlPins = fw::board::configuredControlPins();
    const bool modbusChanged = !sameModbusTransport(activeInputs.serial, serial) ||
        activeInputs.modbus_de_gpio != config.modbus_de_gpio;
    activeInputs.serial = serial;
    const bool gnssChanged = activeInputs.gnss_enable != config.gnss_enable;
    const bool onewireChanged = activeInputs.onewire_enable != config.onewire_enable;
    changed = !inputsReceived || bus0Changed || bus1Changed || modbusChanged || gnssChanged || onewireChanged ||
        activeInputs.modbus_address != config.modbus_address || activeInputs.controlPins != controlPins;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const SensorInfo &next = config.sensor[i];
        SensorInfo &previous = activeInputs.sensor[i];
        if (next.enable)
            enabled |= uint16_t{1} << i;
        const bool rowChanged = !sameSensorIdentity(previous, next);
        const bool transportChanged = (bus0Changed && sensorI2cController(next.port) == 0) ||
            (bus1Changed && sensorI2cController(next.port) == 1) || (modbusChanged && usesSensorModbus(next.port)) ||
            (gnssChanged && (next.port == PORT_SAT_NUM || next.port == PORT_SAT_HDOP)) ||
            (onewireChanged && next.port == PORT_DS1820);
        if (inputsReceived && (rowChanged || transportChanged))
        {
            const uint16_t bit = uint16_t(1) << i;
            rowChanges.identity |= bit;
            // Changing the pulse calibration changes future rainfall, while
            // the measured cumulative rainfall is still in the same unit.
            if (!transportChanged && next.type == SENSOR_RAIN &&
                (next.port == PORT_CNT_0 || next.port == PORT_CNT_1) && sameSensorSource(previous, next))
                rowChanges.preserveRain |= bit;
        }
        if (!inputsReceived || rowChanged || !sameSensorTimingAndName(previous, next))
        {
            previous = next;
            changed = true;
        }
    }
    if (changed)
    {
        activeInputs.controlPins = controlPins;
        activeInputs.i2c_enable = config.i2c_enable;
        activeInputs.i2c_sda_pin = config.i2c_sda_pin;
        activeInputs.i2c_sck_pin = config.i2c_sck_pin;
        activeInputs.i2c_freq = config.i2c_freq;
        activeInputs.i2c1_enable = config.i2c1_enable;
        activeInputs.i2c1_sda_pin = config.i2c1_sda_pin;
        activeInputs.i2c1_sck_pin = config.i2c1_sck_pin;
        activeInputs.i2c1_freq = config.i2c1_freq;
        activeInputs.modbus_de_gpio = config.modbus_de_gpio;
        activeInputs.modbus_address = config.modbus_address;
        activeInputs.gnss_enable = config.gnss_enable;
        activeInputs.onewire_enable = config.onewire_enable;
    }
    inputsReceived = true;
    return true;
}

void resetRuntime(bool resetAll)
{
    sensorInvalidate();
    if (resetAll)
    {
        for (auto &row : sen)
            fw::sensor::resetRow(row, true, millis());
    }
}

// Only accept inputs at transaction boundaries. The settings lock has been
// released before the core changes rows or any device is called.
bool acceptInputs(bool &changed, bool acceptReset = true)
{
    bool reset = false;
    SensorRowChanges rowChanges{};
    uint16_t enabled = 0;
    if (!refreshInputs(reset, rowChanges, changed, enabled, acceptReset))
        return false;
    static bool digitalReleasePending = false;
    const bool selectPins = changed || reset || digitalReleasePending ||
                            workerCore.phase() == WorkerPhase::AwaitInputs;
    PulsePlan pulses;
    if (selectPins) {
        pulses = planPulses(activeInputs);
        // The aggregate can change even if its first recipient did not.
        const auto replaced = changedPulseRows(pulses);
        // Keep previously published rainfall on an unchanged row. Raw
        // counts from an earlier set of inputs are discarded separately.
        rowChanges.preserveRain |= replaced & pulses.rainRows & ~rowChanges.identity;
        rowChanges.identity |= replaced;
    }

    const auto outcome = workerCore.acceptInputs(enabled, changed, reset, rowChanges.identity,
                                                  rowChanges.preserveRain, millis());
    if (outcome == InputsOutcome::BeginInit)
        resetRuntime(workerCore.initMode() != InitMode::Warm);
    if (outcome == InputsOutcome::Rejected)
        return false;

    if (changed || outcome == InputsOutcome::BeginInit)
        syncI2cInputs(activeInputs);

    // Release obsolete digital inputs before transferring pins to ADC.
    if (selectPins) {
        const bool releasedLogic = releaseUnusedLogicInput(activeInputs);
        const bool releasedPulses = releaseChangedPulses(pulses);
        digitalReleasePending = !releasedLogic || !releasedPulses;
    }
    static bool adcSyncPending = false;
    if (selectPins || adcSyncPending) {
        adcSyncPending = !syncAdcInputs(activeInputs);
        if (!adcSyncPending) {
            // An unattempted row must still wait for its normal init order.
            const uint16_t eligible = workerCore.phase() == WorkerPhase::Ready ?
                enabled : (enabled & workerCore.snapshot().attempted);
            if (eligible)
                bindPulseRows(activeInputs, eligible);
        }
    }
    return !adcSyncPending;
}

bool initializeRows()
{
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (fw::sensor::resetRequested())
            return false;
        if (!workerCore.needsInit(i))
            continue;

        Ticket ticket;
        if (!workerCore.issueInit(i, millis(), ticket))
            return false;
        const auto outcome = initializeDevice(activeInputs, i);
        if (!workerCore.finishInit(ticket, outcome, millis()))
            return false;

        // The device has returned every resource. An edit can enable an
        // earlier row; a reset still owes a separate full initialization.
        bool changed = false;
        if (!acceptInputs(changed, false))
            return false;
        if (changed)
            i = -1;
    }
    return workerCore.completeInit(millis());
}

bool parkAtBoundary()
{
    // Publish the core state before the handoff can acknowledge a stop.
    // Mode B may delete the worker as soon as the ACK becomes visible.
    if (!fw::sensor::parkRequested() || !workerCore.park(millis()))
        return false;
    if (fw::sensor::waitAtBoundary())
    {
        workerCore.wake(millis());
        invalidateI2cDevices();
        return true;
    }
    workerCore.cancelPark(millis());
    return false;
}

} // namespace

void sensorInvalidate()
{
    // The loop may touch runtime data only while owning a parked/stopped worker.
    fw::sensor::invalidateRows(sen);
}

void initModbus()
{
    // Boot calls this before the worker starts. Leave a pending reset for
    // the worker to consume with its inputs during initialization.
    bool reset = false, changed = false;
    SensorRowChanges rowChanges{};
    uint16_t enabled = 0;
    if (refreshInputs(reset, rowChanges, changed, enabled, false))
        prepareModbus(activeInputs);
}

void taskSensor(void *pvParameters)
{
    workerCore.start(millis());
    invalidateI2cDevices();
    int dp = 0;
    log_d("Sensor Task Init");

    for (;;)
    {
        vTaskDelay(100 / portTICK_PERIOD_MS);
        parkAtBoundary();
        if (!pwr_status)
            continue;

        if (workerCore.phase() == WorkerPhase::Boot)
        {
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            if (parkAtBoundary() || !pwr_status)
                continue;
            setupFixedSensors();
#if defined(T_BEAM_S3_1W)
            if (parkAtBoundary())
                continue;
#endif
            workerCore.fixedSetupComplete(millis());
        }

        bool changed = false;
        if (workerCore.initMode() == InitMode::Cold && workerCore.phase() != WorkerPhase::Ready)
        {
            if (acceptInputs(changed))
            {
                const bool initialized = initializeRows();
                if (initialized)
                    log_d("Sensor Initialize successfully");
                if (parkAtBoundary() || initialized)
                    continue;
            }
        }

#if defined(T_BEAM_S3_1W)
        fanTask(); // Temperature controlled cooling fan (1 Hz).
        if (parkAtBoundary())
            continue;
#endif
        // A busy writer must not prevent fixed setup, fan work or parking.
        // No new sensor transaction starts until a settings Read succeeds.
        if (workerCore.initMode() == InitMode::Cold && workerCore.phase() != WorkerPhase::Ready)
            continue;
        if (!acceptInputs(changed))
            continue;

        if (workerCore.phase() == WorkerPhase::Initializing)
        {
            const bool initialized = initializeRows();
            if (parkAtBoundary())
                continue;
            if (!initialized || workerCore.initMode() == InitMode::Full || fw::sensor::resetRequested())
                continue;
            // Warm initialization preserves the schedule. Check the inputs
            // again after the driver calls and read any already due row.
            if (!acceptInputs(changed))
                continue;
            if (workerCore.phase() == WorkerPhase::Initializing)
            {
                initializeRows();
                parkAtBoundary();
                continue;
            }
            if (changed)
                continue;
        }

        const uint32_t tick = millis();
        bool completedTransaction = false;
        uint16_t coveredRows = 0;
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (fw::sensor::resetRequested())
                break;
            if (!(coveredRows & (uint16_t{1} << i)) && workerCore.due(i, tick))
            {
                // A driver may run for seconds. Check the inputs again
                // before issuing another transaction from this scan.
                if (completedTransaction)
                {
                    if (!acceptInputs(changed))
                        break;
                    if (workerCore.phase() == WorkerPhase::Initializing)
                    {
                        initializeRows();
                        parkAtBoundary();
                        break;
                    }
                    if (changed)
                        break;
                }

                const auto targets = measurementTargets(activeInputs, i, workerCore, tick, coveredRows);
                Ticket ticket;
                if (!workerCore.issueRead(i, tick, targets, millis(), ticket))
                    break;
                const Reading reading(activeInputs, workerCore, ticket);
                const bool success = readDevice(reading);
                // A wrapped retry timestamp can look due against the old
                // scan tick. Never resample a repaired channel in this scan.
                if (!success)
                    coveredRows |= sharedRetryTriggers(activeInputs, i);
                workerCore.finishRead(ticket, activeInputs.sensor[i].samplerate, success, millis());
                log_d("Request getSensor [%d] for %s timeTick=%d/%d", i, activeInputs.sensor[i].parm, tick, sen[i].timeTick);
                completedTransaction = true;
            }
            // The driver, gates and runtime update have finished.
            if (parkAtBoundary())
                break;
        }
        if (workerCore.phase() == WorkerPhase::AwaitInputs || fw::sensor::resetRequested())
            continue;
        if (++dp > 100)
        {
            dp = 0;
            dumpSensorData(activeInputs);
        }
        parkAtBoundary();
    }
}
