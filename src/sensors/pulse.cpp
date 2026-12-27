/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "local_inputs.h"
#include "pulse.h"
#include "board/digital_input.h"
#include "config/standby_delay.h"
#include <Arduino.h>
#include <algorithm>

using fw::sensor::Reading;
using fw::sensor::ReadingMode;
using fw::sensor::InitOutcome;

static portMUX_TYPE pulseMux = portMUX_INITIALIZER_UNLOCKED;
static RTC_DATA_ATTR volatile unsigned long cnt0, cnt1;

/* Count RPM Function - takes first timestamp and last timestamp,
number of pulses, and pulses per revolution */
int countRPM(int firstTime, int lastTime, int pulseTotal, int pulsePerRev)
{
    int timeDelta = (lastTime - firstTime); // lastTime - firstTime
    if (timeDelta <= 0)
    { // This means we've gotten something wrong
        return -1;
    }
    return ((60000 * (pulseTotal / pulsePerRev)) / timeDelta);
}

static void ARDUINO_ISR_ATTR pulse_ch0(void *)
{
    portENTER_CRITICAL_ISR(&pulseMux);
    cnt0 = cnt0 + 1;
    portEXIT_CRITICAL_ISR(&pulseMux);
}

static void ARDUINO_ISR_ATTR pulse_ch1(void *)
{
    portENTER_CRITICAL_ISR(&pulseMux);
    cnt1 = cnt1 + 1;
    portEXIT_CRITICAL_ISR(&pulseMux);
}

namespace fw::sensor {
namespace {

struct Channel {
    uint64_t requested = 0;
    uint64_t attached = 0;
    unsigned long beforeAttach = 0;
    // A rate counts the pulses from this time on. The count can hold older ones: it
    // survives a deep sleep, and nobody knows how long they took.
    uint32_t sinceMs = 0;
    unsigned long older = 0;
    bool restarted = true; // No read since the last start.
    bool retiring = false;
    bool failed = false;
};

// One pulse more or less must not matter much. The first rate stands for a whole period, so
// it takes longer, as after a cold start. A whole period can be longer than the device is awake,
// and so can ten seconds: then it takes half of the standby delay, which leaves time to boot.
constexpr uint32_t shortestRateMs = 1000, shortestFirstRateMs = 10000;

Channel channels[2];
bool configured = false;

volatile unsigned long &counter(unsigned channel)
{
    return channel == 0 ? cnt0 : cnt1;
}

void restartTime(unsigned channel)
{
    channels[channel].older = pendingPulses(channel);
    channels[channel].sinceMs = millis();
    channels[channel].restarted = true;
}

uint16_t firstPin(uint64_t mask)
{
    return static_cast<uint16_t>(__builtin_ctzll(mask));
}

void preservePendingForRebind(unsigned channel)
{
    auto &state = channels[channel];
    // Keep the pending total from a complete binding. If cleanup is already
    // in progress, its rollback point also excludes pulses from a partial set.
    if (!state.retiring && state.attached == state.requested)
        state.beforeAttach = pendingPulses(channel);
}

bool retire(unsigned channel)
{
    auto &state = channels[channel];
    if (!state.retiring)
        return true;
    for (uint64_t pins = state.attached; pins; pins &= pins - 1) {
        const auto pin = firstPin(pins);
        if (board::releasePulseInput(pin))
            state.attached &= ~(uint64_t{1} << pin);
    }
    if (state.attached)
        return false;

    // Roll back to the pending total before this attach or recovery.
    // A real change of physical source explicitly resets beforeAttach.
    portENTER_CRITICAL(&pulseMux);
    counter(channel) = state.beforeAttach;
    portEXIT_CRITICAL(&pulseMux);
    state.retiring = false;
    return true;
}

bool attach(unsigned channel, uint16_t pin)
{
    auto &state = channels[channel];
    if (pin >= 64 || state.retiring || state.failed)
        return false;
    const auto bit = uint64_t{1} << pin;
    if (!(state.requested & bit))
        return false;
    if (!state.attached)
        state.beforeAttach = pendingPulses(channel);
    if (state.attached & bit) {
        if (board::pulseInputReady(pin))
            return true;
        preservePendingForRebind(channel);
    } else if (!(channels[1 - channel].attached & bit)) {
        // Include partial claims in cleanup, even on an attach error.
        state.attached |= bit;
        if (board::attachPulseInput(pin, channel == 0 ? pulse_ch0 : pulse_ch1)) {
            if (state.attached == state.requested) {
                state.beforeAttach = 0;
                restartTime(channel);
            }
            return true;
        }
    }

    // Do not start collecting from just the rows after the failed pin.
    state.failed = true;
    state.retiring = true;
    retire(channel);
    return false;
}

bool ready(unsigned channel)
{
    const auto &state = channels[channel];
    if (!state.requested || state.retiring || state.requested != state.attached)
        return false;
    for (uint64_t pins = state.attached; pins; pins &= pins - 1) {
        if (!board::pulseInputReady(firstPin(pins)))
            return false;
    }
    return true;
}

} // namespace

void restartPulseTimes()
{
    restartTime(0);
    restartTime(1);
}

bool tooEarlyForRate(const SensorInfo &sensor, uint32_t nowMs)
{
    if ((sensor.port != PORT_CNT_0 && sensor.port != PORT_CNT_1) || sensor.type == SENSOR_RAIN)
        return false;
    const Channel &channel = channels[sensor.port == PORT_CNT_0 ? 0 : 1];
    uint32_t shortest = shortestRateMs;
    if (channel.restarted) {
        const uint32_t wanted = std::min(uint32_t(sensor.samplerate) * 1000, fw::settings::standbyDelayMs() / 2);
        shortest = std::clamp(wanted, shortestRateMs, shortestFirstRateMs);
    }
    return nowMs - channel.sinceMs < shortest;
}

uint16_t changedPulseRows(const PulsePlan &next)
{
    uint16_t affected = 0;
    if (configured) {
        for (unsigned i = 0; i < 2; ++i) {
            if (next.pins[i] != channels[i].requested)
                affected |= next.rows[i];
        }
    }
    return affected;
}

bool releaseChangedPulses(const PulsePlan &next)
{
    // Release both directions of a swap before granting either new claim.
    bool released = true;
    for (unsigned i = 0; i < 2; ++i) {
        auto &state = channels[i];
        if (configured && next.pins[i] != state.requested) {
            state.beforeAttach = 0;
            state.retiring = true;
        }
        state.failed = false;
        state.requested = next.pins[i];
        if (!retire(i))
            released = false;
    }
    configured = true;
    return released;
}

InitOutcome initializePulse(const SensorInfo &sensor)
{
    const unsigned channel = sensor.port == PORT_CNT_0 ? 0 : 1;
    return attach(channel, sensor.address) ? InitOutcome::Succeeded : InitOutcome::Failed;
}

void bindPulseRows(const SensorInputs &inputs, uint16_t eligible)
{
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row) {
        const auto &sensor = inputs.sensor[row];
        if ((eligible & (uint16_t{1} << row)) && sensor.enable &&
            (sensor.port == PORT_CNT_0 || sensor.port == PORT_CNT_1))
            initializePulse(sensor);
    }
}

unsigned long pendingPulses(unsigned channel)
{
    if (channel > 1)
        return 0;
    portENTER_CRITICAL(&pulseMux);
    const unsigned long value = counter(channel);
    portEXIT_CRITICAL(&pulseMux);
    return value;
}

bool readPulse(const Reading &reading, uint8_t port)
{
    const unsigned channel = port == PORT_CNT_0 ? 0 : 1;
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i))
            continue;
        const auto &sensor = reading.inputs.sensor[i];
        if (!ready(channel)) {
            // Restore only this source. No measurement was observed during
            // the outage, so a successful reattach is not a sample of zero.
            if (!reading.fail(i))
                return false;
            auto &state = channels[channel];
            if (state.attached) {
                preservePendingForRebind(channel);
                state.retiring = true;
            }
            if (retire(channel)) {
                state.failed = false;
                for (const auto &row : reading.inputs.sensor)
                    if (row.enable && row.port == port && initializePulse(row) == InitOutcome::Failed)
                        break;
            }
            return false;
        }
        if (sensor.port != port || sensor.address >= 64 ||
            !(channels[channel].attached & (uint64_t{1} << sensor.address)))
            return false;

        // The worker is the only consumer. Subtract exactly what the core
        // accepted, keeping interrupts during calibration for the next read.
        const unsigned long pulses = pendingPulses(channel);
        const uint32_t nowMs = millis();
        auto &state = channels[channel];
        if (sensor.type == SENSOR_RAIN) {
            if (!reading.publishRaw(i, pulses, ReadingMode::Accumulate))
                return false;
        } else {
            // Another row of this channel can ask too early. The pulses wait for the next read.
            if (tooEarlyForRate(sensor, nowMs))
                return reading.canSample(i);
            if (!reading.publishRaw(i, (pulses - state.older) * 1000.0 / uint32_t(nowMs - state.sinceMs)))
                return false;
        }
        state.sinceMs = nowMs;
        state.older = 0;
        state.restarted = false;
        if (pulses) {
            portENTER_CRITICAL(&pulseMux);
            auto &count = counter(channel);
            count = count - pulses;
            portEXIT_CRITICAL(&pulseMux);
        }
        return true;
    }
    return false;
}

} // namespace fw::sensor
