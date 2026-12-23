#include "devices.h"
#include "pulse.h"
#include "sensor_drivers.h"
#include "publication.h"
#include "row_table.h"
#include "sensors/lifecycle.h"
#include "sensors/support.h"
#include "config.h"
#include "config_persistence.h"
#include "board/power_state.h"
#include "board/bus_pins.h"
#include "board/i2c.h"
#include "board/profile.h"
#include <Arduino.h>
#include <freertos/task.h>

namespace {

using namespace fw::sensor;

// The worker keeps this snapshot across park and worker recreation so that
// unchanged rain accumulators survive both warm and full initialization.
SensorInputs activeInputs;
bool inputsReceived = false;
SensorCore workerCore(sen);

// Access this candidate and its version under the settings guard. Immutable
// boot settings use version one without inspecting the worker's candidate.
uint32_t candidateVersion = 0;

struct InputDifferences {
    SensorRowChanges rows{};
    uint16_t rowsToCopy = 0;
    uint16_t enabled = 0;
    bool changed = false;
};

// The rows that the worker reads. The others of the settings stay as they are.
bool toRead(const SensorInfo &row)
{
    return row.enable && portSupported(row.port);
}

// Compare precisely the sensor inputs consumed at a transaction boundary.
// Both readers and the worker use this rule under the same settings guard.
InputDifferences compareInputs(const SensorInputs &active, const decltype(config) &nextConfig,
                               const fw::settings::SerialSettings &serial, uint64_t controlPins,
                               bool received)
{
    InputDifferences diff;
    const bool bus0Changed =
        active.i2c_enable != fw::board::primaryI2cEnabled(nextConfig.i2c_enable, nextConfig.oled_enable) ||
        active.i2c_sda_pin != nextConfig.i2c_sda_pin || active.i2c_sck_pin != nextConfig.i2c_sck_pin ||
        active.i2c_freq != nextConfig.i2c_freq;
    const bool bus1Changed = active.i2c1_enable != nextConfig.i2c1_enable ||
        active.i2c1_sda_pin != nextConfig.i2c1_sda_pin || active.i2c1_sck_pin != nextConfig.i2c1_sck_pin ||
        active.i2c1_freq != nextConfig.i2c1_freq;
    const bool modbusChanged = !sameModbusTransport(active.serial, serial) ||
        active.modbus_de_gpio != nextConfig.modbus_de_gpio;
    const bool gnssChanged = active.gnss_enable != nextConfig.gnss_enable;
    const bool onewireChanged = active.onewire_enable != nextConfig.onewire_enable;
    diff.changed = !received || bus0Changed || bus1Changed || modbusChanged || gnssChanged || onewireChanged ||
        active.modbus_address != nextConfig.modbus_address || active.controlPins != controlPins;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const SensorInfo &next = nextConfig.sensor[i];
        const SensorInfo &previous = active.sensor[i];
        const uint16_t bit = uint16_t{1} << i;
        if (toRead(next))
            diff.enabled |= bit;
        const bool rowChanged = !sameSensorIdentity(previous, next);
        const bool transportChanged = (bus0Changed && sensorI2cController(next.port) == 0) ||
            (bus1Changed && sensorI2cController(next.port) == 1) || (modbusChanged && usesSensorModbus(next.port)) ||
            (gnssChanged && (next.port == PORT_SAT_NUM || next.port == PORT_SAT_HDOP)) ||
            (onewireChanged && next.port == PORT_DS1820);
        if (received && (rowChanged || transportChanged))
        {
            diff.rows.identity |= bit;
            // Changing pulse calibration affects future rainfall. A retained
            // cumulative measurement still belongs to the same source.
            if (!transportChanged && next.type == SENSOR_RAIN &&
                (next.port == PORT_CNT_0 || next.port == PORT_CNT_1) && sameSensorSource(previous, next))
                diff.rows.preserveRain |= bit;
        }
        if (!received || rowChanged || !sameSensorTimingAndName(previous, next))
        {
            diff.rowsToCopy |= bit;
            diff.changed = true;
        }
    }
    return diff;
}

bool refreshInputs(bool &reset, SensorRowChanges &rowChanges, bool &changed,
                   uint16_t &enabled, bool acceptReset = true)
{
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return false;

    reset = false;
    if (fw::sensor::resetRequested())
    {
        if (!acceptReset)
            return false;
        // Leave no eligibility gap between consuming the request and
        // publishing the accepted invalidation, even for immutable settings.
        beginResetPublication();
        if (!fw::sensor::takeReset(read, reset))
            return false;
    }
    rowChanges = {};
    changed = false;
    enabled = 0;
    if (!read && inputsReceived)
    {
        // No settings mutex was created at boot, so the boot values are
        // immutable. Reuse their snapshot even across worker recreation.
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            if (toRead(activeInputs.sensor[i]))
                enabled |= uint16_t{1} << i;
        candidateVersion = 1;
        return true;
    }

    const auto serial = fw::settings::serialSettings();
    const uint64_t controlPins = fw::board::configuredControlPins();
    const auto diff = compareInputs(activeInputs, config, serial, controlPins, inputsReceived);
    changed = diff.changed;
    enabled = diff.enabled;
    rowChanges = diff.rows;
    activeInputs.serial = serial;
    if (changed)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
            if (diff.rowsToCopy & (uint16_t{1} << i))
                activeInputs.sensor[i] = config.sensor[i];
        activeInputs.controlPins = controlPins;
        activeInputs.i2c_enable = fw::board::primaryI2cEnabled(config.i2c_enable, config.oled_enable);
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
        if (++candidateVersion == 0)
            ++candidateVersion;
    }
    if (!read)
        candidateVersion = 1;
    inputsReceived = true;
    return true;
}

void resetRuntime(bool resetAll)
{
    fw::sensor::invalidateRows(sen);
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
    const auto phase = workerCore.phase();
    if (phase != WorkerPhase::AwaitInputs && phase != WorkerPhase::Initializing &&
        phase != WorkerPhase::Ready)
        return false;

    bool reset = false;
    SensorRowChanges rowChanges{};
    uint16_t enabled = 0;
    if (!refreshInputs(reset, rowChanges, changed, enabled, acceptReset))
        return false;
    static bool digitalReleasePending = false;
    const bool selectPins = changed || reset || digitalReleasePending ||
                            workerCore.phase() == WorkerPhase::AwaitInputs;
    PulsePlan pulses;
    uint16_t replaced = 0;
    if (selectPins) {
        if constexpr (selected::pulse) {
            pulses = planPulses(activeInputs);
            // The aggregate can change even if its first recipient did not.
            replaced = changedPulseRows(pulses);
        }
        // Keep previously published rainfall on an unchanged row. Raw
        // counts from an earlier set of inputs are discarded separately.
        rowChanges.preserveRain |= replaced & pulses.rainRows & ~rowChanges.identity;
        rowChanges.identity |= replaced;
    }

    const auto outcome = workerCore.acceptInputs(enabled, changed, reset, rowChanges.identity,
                                                  rowChanges.preserveRain, millis());
    if (outcome == InputsOutcome::Rejected)
        return false;

    const bool beginInit = outcome == InputsOutcome::BeginInit;
    const bool resetAll = beginInit && workerCore.initMode() != InitMode::Warm;
    if (beginInit)
        resetRuntime(resetAll);

    // The core has accepted the input version even when pin synchronization
    // needs another attempt. Publish only values still valid for that version.
    // The accumulated total can survive a changed set of counter pins,
    // but a reader must not subtract totals from different physical sets.
    const uint16_t continuous = rowChanges.preserveRain & ~replaced;
    acceptSnapshotInputs(candidateVersion, rowChanges.identity, continuous, beginInit, resetAll);
    flushSnapshots();

    if (changed || outcome == InputsOutcome::BeginInit)
        syncI2cInputs(activeInputs);

    // Release obsolete digital inputs before transferring pins to ADC.
    if (selectPins) {
        bool releasedLogic = true, releasedPulses = true;
        if constexpr (selected::logic)
            releasedLogic = releaseUnusedLogicInput(activeInputs);
        if constexpr (selected::pulse)
            releasedPulses = releaseChangedPulses(pulses);
        digitalReleasePending = !releasedLogic || !releasedPulses;
    }
    static bool adcSyncPending = false;
    if (selectPins || adcSyncPending) {
        if constexpr (selected::adc)
            adcSyncPending = !syncAdcInputs(activeInputs);
        if (!adcSyncPending) {
            // An unattempted row must still wait for its normal init order.
            const uint16_t eligible = workerCore.phase() == WorkerPhase::Ready ?
                enabled : (enabled & workerCore.snapshot().attempted);
            if constexpr (selected::pulse)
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
        if constexpr (selected::pulse)
            restartPulseTimes();
        withdrawSnapshots();
        invalidateI2cDevices();
        return true;
    }
    workerCore.cancelPark(millis());
    return false;
}

// A counter has to run for a while before it gives a rate.
bool tooEarly(const SensorInfo &sensor)
{
    if constexpr (selected::pulse)
        return tooEarlyForRate(sensor, millis());
    else
        return false;
}

bool finishMeasurement(const Ticket &ticket, uint16_t sampleSeconds, bool success)
{
    ReadChanges changes;
    if (!workerCore.finishRead(ticket, sampleSeconds, success, millis(), &changes))
        return false;
    recordSnapshotRead(changes);
    flushSnapshots();
    return true;
}

} // namespace

uint32_t fw::sensor::requestedInputsVersion()
{
    // The caller already owns the settings guard. Never acquire it again.
    if (resetRequested() || resetPublicationPending())
        return 0;
    if (!fw::settings::editsAvailable())
        return 1;
    if (!inputsReceived)
        return 0;
    const auto diff = compareInputs(activeInputs, config, fw::settings::serialSettings(),
                                    fw::board::configuredControlPins(), true);
    return diff.changed ? 0 : candidateVersion;
}

void sensorInvalidate()
{
    // The loop may touch runtime data only while owning a parked/stopped worker.
    fw::sensor::invalidateRows(sen);
    fw::sensor::invalidateSnapshotRows();
    fw::sensor::flushSnapshots();
}

void initModbus()
{
    // Boot calls this before the worker starts. Leave a pending reset for
    // the worker to consume with its inputs during initialization.
    bool reset = false, changed = false;
    SensorRowChanges rowChanges{};
    uint16_t enabled = 0;
    if (refreshInputs(reset, rowChanges, changed, enabled, false))
        if constexpr (selected::modbus)
            prepareModbus(activeInputs);
}

void taskSensor(void *pvParameters)
{
    withdrawSnapshots();
    workerCore.start(millis());
    if constexpr (selected::pulse)
        restartPulseTimes();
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
            if (fw::board::hasFan && parkAtBoundary())
                continue; // With a fan, a park request is taken here too.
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

        if constexpr (fw::board::hasFan)
        {
            fanTask(); // Temperature controlled cooling fan (1 Hz).
            if (parkAtBoundary())
                continue;
        }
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
            if (!(coveredRows & (uint16_t{1} << i)) && workerCore.due(i, tick) &&
                !tooEarly(activeInputs.sensor[i]))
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
                if (!finishMeasurement(ticket, activeInputs.sensor[i].samplerate, success))
                    break;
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
