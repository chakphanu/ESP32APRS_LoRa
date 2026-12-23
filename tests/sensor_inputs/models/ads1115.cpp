#include "ads1115.h"
#include "commands.h"
#include "devices.h"
#include <cmath>
#include <Wire.h>
#include <algorithm>
#include <cassert>
#include <cstring>

namespace sensor_test {
namespace {

struct AdsState {
    AdsStep next = AdsStep::None;
    size_t released = 0;
    bool probed = false;
};

// A probe or a failed transfer can discard the host command sequence, but
// neither changes the converter's registers or its ongoing measurement.
struct AdsHardware {
    uint16_t config = 0x8583;
    uint16_t result = 0;
    unsigned channel = 0;
    uint32_t start = 0;
    uint32_t duration = 0;
    bool converting = false;
};

AdsState state[2];
AdsHardware hardware[2];
bool releasedBeforePublish = false;

void observeRelease(int bus)
{
    if (bus == 0 && state[bus].next == AdsStep::None &&
        !sen[0].visable && !Wire.mutex.held)
        releasedBeforePublish = true;
}

int countEvent(const char *kind, int bus = 0, int value = -1)
{
    return std::count_if(events.begin(), events.end(), [&](const Event &event) {
        return !std::strcmp(event.kind, kind) && event.bus == bus &&
               (value < 0 || event.value == value);
    });
}

void record(const char *kind, int bus, int value)
{
    events.push_back({kind, bus, value, (bus ? Wire1 : Wire).mutex.held, millis()});
}

void updateHardware(int bus)
{
    auto &chip = hardware[bus];
    const auto &control = adsMock[bus];
    if (chip.converting && !control.stuck && uint32_t(millis()) - chip.start >= chip.duration) {
        chip.converting = false;
        chip.result = uint16_t(control.samples[chip.channel]);
    }
}

void startConversion(int bus, uint16_t config)
{
    auto &chip = hardware[bus];
    chip.config = config;
    // An OS=1 write while a conversion is active does not start another
    // conversion. The old channel continues and supplies the next result.
    if (chip.converting) {
        record("ads.ignored_start", bus, config);
        return;
    }
    chip.channel = (config >> 12) & 3;
    chip.start = uint32_t(millis());
    chip.duration = adsMock[bus].readyAfterMs;
    chip.converting = true;
}

void checkLease(uint8_t bus, uint32_t timeout)
{
    assert(bus < SOC_I2C_NUM && timeout == 50);
    assert((bus ? Wire1 : Wire).mutex.held);
    assert(!(bus ? Wire : Wire1).mutex.held);
    assert(!settingsHeld || simulatedExternalWriter);
}

void checkConversionLease(int bus)
{
    assert(state[bus].probed && state[bus].released == size_t(countEvent("give", bus)));
}

// A failed HAL call may have filled a receive buffer. Its return status
// and byte count must still prevent publishing any of those bytes.
esp_err_t faultAt(int bus, AdsStep step, size_t *received = nullptr)
{
    auto &control = adsMock[bus];
    if (control.failAt != step || control.fault == AdsFault::None)
        return ESP_OK;
    auto &device = state[bus];
    device.next = AdsStep::None;
    device.probed = false;
    const AdsFault fault = control.fault;
    control.failAt = AdsStep::None;
    control.fault = AdsFault::None;
    record("ads.fault", bus, int(step));
    if (fault == AdsFault::ShortRead) {
        assert(received);
        *received = 1;
        return ESP_OK;
    }
    if (fault == AdsFault::Timeout) {
        delay(50);
        return ESP_ERR_TIMEOUT;
    }
    return ESP_FAIL;
}

bool unchangedAfterFailure(SensorData before)
{
    before.timeTick = uint32_t(millis()) + 30000;
    return sameRuntime(before, sen[0]);
}

double volts(int16_t counts)
{
    // Known vendor gain on controller 0: binary32 full scale / 32768.
    return counts * (2.048f / 32768.0f);
}

bool traceClean()
{
    return !ioUnderSettings && countEvent("wire.begin", 0) == 0 &&
           countEvent("wire.begin", 1) == 0 && !Wire.mutex.held && !Wire1.mutex.held;
}

bool faultTests()
{
    auto &device = adsMock[0];
    struct Failure {
        AdsStep step;
        AdsFault fault;
        int transfers;
    };
    const Failure failures[] = {
        {AdsStep::Config, AdsFault::Nack, 1},
        {AdsStep::HighThreshold, AdsFault::Nack, 2},
        {AdsStep::LowThreshold, AdsFault::Nack, 3},
        {AdsStep::StatusPointer, AdsFault::Nack, 4},
        {AdsStep::StatusRead, AdsFault::Nack, 5},
        {AdsStep::StatusRead, AdsFault::Timeout, 5},
        {AdsStep::StatusRead, AdsFault::ShortRead, 5},
        {AdsStep::ResultPointer, AdsFault::Nack, 6},
        {AdsStep::ResultRead, AdsFault::Nack, 7},
        {AdsStep::ResultRead, AdsFault::Timeout, 7},
        {AdsStep::ResultRead, AdsFault::ShortRead, 7},
    };
    int probes = 1;
    for (const auto &failure : failures) {
        const auto before = sen[0];
        const int previousTransfers = countEvent("ads.send") + countEvent("ads.receive");
        device.samples[1] += 1;
        device.failAt = failure.step;
        device.fault = failure.fault;
        if (sampleRow(0) || !unchangedAfterFailure(before) || !traceClean() ||
            device.fault != AdsFault::None || countEvent("ads.begin") != probes ||
            countEvent("ads.send") + countEvent("ads.receive") != previousTransfers + failure.transfers)
            return false;
        if (!sampleRow(0) || sen[0].sample != volts(device.samples[1]) ||
            countEvent("ads.begin") != ++probes || !traceClean())
            return false;
    }
    // A new epoch requires a probe and a preflight, whose pointer and
    // status transfers can fail before any new conversion starts.
    const Failure preflightFailures[] = {
        {AdsStep::PreflightPointer, AdsFault::Nack, 1},
        {AdsStep::PreflightRead, AdsFault::Nack, 2},
        {AdsStep::PreflightRead, AdsFault::Timeout, 2},
        {AdsStep::PreflightRead, AdsFault::ShortRead, 2},
    };
    for (const auto &failure : preflightFailures) {
        const auto before = sen[0];
        const int previousTransfers = countEvent("ads.send") + countEvent("ads.receive");
        const int previousStarts = countEvent("ads.config");
        recoverController(0);
        device.failAt = failure.step;
        device.fault = failure.fault;
        if (sampleRow(0) || !unchangedAfterFailure(before) || !traceClean() ||
            device.fault != AdsFault::None || countEvent("ads.begin") != ++probes ||
            countEvent("ads.config") != previousStarts ||
            countEvent("ads.send") + countEvent("ads.receive") != previousTransfers + failure.transfers)
            return false;
        if (!sampleRow(0) || countEvent("ads.begin") != ++probes ||
            countEvent("ads.config") != previousStarts + 1 || !traceClean())
            return false;
    }
    return countEvent("ads.fault") ==
           int(sizeof(failures) / sizeof(failures[0]) + sizeof(preflightFailures) / sizeof(preflightFailures[0]));
}

bool adjacentTests(bool stuck)
{
    setupRow(0, PORT_ADS1115_I2C0, 0, 1);
    setupRow(1, PORT_ADS1115_I2C0, 1, 1);
    auto &device = adsMock[0];
    device.readyAfterMs = 8;
    device.samples[0] = 1;
    device.samples[1] = 12345;
    initialize(true);

    // These failures happen after the first channel's start was accepted.
    // The next due row reads another channel before that conversion ends.
    const AdsStep failures[] = {AdsStep::HighThreshold, AdsStep::LowThreshold,
                                AdsStep::StatusPointer, AdsStep::StatusRead};
    for (const auto step : failures) {
        const auto first = sen[0];
        const auto second = sen[1];
        const int starts = countEvent("ads.config");
        const int results = countEvent("ads.result");
        const int probes = countEvent("ads.begin");
        const int preflights = countEvent("ads.preflight");
        device.failAt = step;
        device.fault = AdsFault::Nack;
        device.stuck = stuck;
        if (sampleRow(0) || !unchangedAfterFailure(first) || !hardware[0].converting ||
            !traceClean() || countEvent("ads.config") != starts + 1 ||
            countEvent("ads.result") != results || countEvent("ads.begin") != probes ||
            !sameRuntime(sen[1], second))
            return false;

        const unsigned long start = millis();
        const bool sampled = sampleRow(1);
        if (stuck) {
            auto expected = second;
            expected.timeTick = uint32_t(millis()) + 30000;
            if (sampled || !sameRuntime(sen[1], expected) || millis() - start != 20 ||
                countEvent("ads.config") != starts + 1 || countEvent("ads.result") != results ||
                countEvent("ads.begin") != probes + 1 ||
                countEvent("ads.preflight") != preflights + 21 || !traceClean())
                return false;
            device.stuck = false;
            return sampleRow(1) && sen[1].sample == volts(12345) &&
                   countEvent("ads.begin") == probes + 2 &&
                   countEvent("ads.config") == starts + 2 && traceClean();
        }
        if (!sampled || sen[1].sample != volts(12345) || countEvent("ads.ignored_start") ||
            millis() - start != 16 || countEvent("ads.config") != starts + 2 ||
            countEvent("ads.result") != results + 1 || countEvent("ads.begin") != probes + 1 ||
            countEvent("ads.preflight") != preflights + (starts == 0 ? 10 : 9) ||
            !traceClean())
            return false;
    }
    return true;
}

bool pollingTests(bool wrap)
{
    auto &device = adsMock[0];
    device.readyAfterMs = 8;
    if (wrap)
    {
        // The jump stands for a run of 49 days: the row is due just before it.
        now_ms = UINT32_MAX - 4;
        sen[0].timeTick = UINT32_MAX - 5;
    }
    const int previousPolls = countEvent("ads.poll");
    const int previousReads = countEvent("ads.read");
    const uint32_t start = uint32_t(std::max(now_ms, sen[0].timeTick + 1));
    // The returned data becomes available on the ninth status poll.
    // Publication must happen after the last I2C lease is released.
    afterRelease = observeRelease;
    const bool sampled = sampleRow(0);
    afterRelease = nullptr;
    if (!sampled || !releasedBeforePublish || countEvent("ads.preflight") != 1 ||
        uint32_t(millis()) - start != 8 ||
        uint32_t(sen[0].timeSample) != start + 8 ||
        uint32_t(sen[0].timeTick) != start + 1008 ||
        countEvent("ads.poll") != previousPolls + 9 ||
        countEvent("ads.read") != previousReads + 1 || !traceClean())
        return false;

    uint32_t nextTime = start;
    int polls = 0;
    for (const auto &event : events) {
        if (!std::strcmp(event.kind, "ads.poll") &&
            uint32_t(event.time) == nextTime) {
            ++nextTime;
            ++polls;
        }
    }
    if (polls != 9) return false;
    if (wrap) return true;

    const auto before = sen[0];
    const auto due = sen[0].timeTick + 1;
    const int reads = countEvent("ads.result");
    const int busyPolls = countEvent("ads.poll");
    device.stuck = true;
    device.samples[1] = 200;
    if (sampleRow(0) || !unchangedAfterFailure(before) ||
        millis() - due != 20 || countEvent("ads.poll") != busyPolls + 20 ||
        countEvent("ads.result") != reads || countEvent("ads.begin") != 1 || !traceClean())
        return false;
    device.stuck = false;
    return sampleRow(0) && sen[0].sample == volts(200) && countEvent("ads.begin") == 2;
}

} // namespace

esp_err_t adsWrite(uint8_t bus, uint16_t address, const uint8_t *data,
                   size_t length, uint32_t timeout)
{
    checkLease(bus, timeout);
    updateHardware(bus);
    auto &device = state[bus];
    auto &control = adsMock[bus];
    if (length == 0) {
        assert(!data);
        record("ads.begin", bus, address);
        ioPoint("ads.begin", bus);
        device.next = AdsStep::None;
        device.probed = control.present && address == control.address;
        return device.probed ? ESP_OK : ESP_FAIL;
    }
    assert(data && address == control.address);
    record("ads.send", bus, data[0]);
    if (!control.present) {
        device.next = AdsStep::None;
        device.probed = false;
        return ESP_FAIL;
    }

    if (device.next == AdsStep::None) {
        assert(device.probed);
        device.released = countEvent("give", bus);
        device.next = length == 1 ? AdsStep::PreflightPointer : AdsStep::Config;
    }
    checkConversionLease(bus);
    const auto step = device.next;
    switch (step) {
    case AdsStep::PreflightPointer:
        assert(length == 1 && data[0] == 1);
        device.next = AdsStep::PreflightRead;
        break;
    case AdsStep::Config: {
        assert(length == 3 && data[0] == 1);
        const uint16_t config = (uint16_t(data[1]) << 8) | data[2];
        const unsigned channel = (config >> 12) & 3;
        const uint16_t expected = (bus ? 0xc380 : 0xc580) | (channel << 12);
        assert(config == expected);
        record("ads.read", bus, channel);
        ioPoint("ads.read", channel);
        record("ads.config", bus, config);
        device.next = AdsStep::HighThreshold;
        const auto result = faultAt(bus, step);
        if (result == ESP_OK) {
            updateHardware(bus);
            startConversion(bus, config);
        }
        return result;
    }
    case AdsStep::HighThreshold:
        assert(length == 3 && data[0] == 3 && data[1] == 0x80 && data[2] == 0);
        device.next = AdsStep::LowThreshold;
        break;
    case AdsStep::LowThreshold:
        assert(length == 3 && data[0] == 2 && data[1] == 0 && data[2] == 0);
        device.next = AdsStep::StatusPointer;
        break;
    case AdsStep::StatusPointer:
        assert(length == 1 && data[0] == 1);
        device.next = AdsStep::StatusRead;
        break;
    case AdsStep::ResultPointer:
        assert(length == 1 && data[0] == 0);
        device.next = AdsStep::ResultRead;
        break;
    default:
        assert(false);
    }
    return faultAt(bus, step);
}

esp_err_t adsRead(uint8_t bus, uint16_t address, uint8_t *data, size_t length,
                  uint32_t timeout, size_t *received)
{
    checkLease(bus, timeout);
    checkConversionLease(bus);
    updateHardware(bus);
    auto &device = state[bus];
    const auto &chip = hardware[bus];
    const auto &control = adsMock[bus];
    assert(address == control.address && data && received && length == 2);
    if (!control.present) {
        device.next = AdsStep::None;
        device.probed = false;
        *received = 0;
        return ESP_FAIL;
    }
    const auto step = device.next;
    uint16_t value;
    if (step == AdsStep::PreflightRead || step == AdsStep::StatusRead) {
        const bool ready = !chip.converting;
        value = ready ? chip.config | 0x8000 : chip.config & 0x7fff;
        if (step == AdsStep::PreflightRead) {
            device.next = ready ? AdsStep::Config : AdsStep::PreflightPointer;
            record("ads.preflight", bus, ready);
        } else {
            device.next = ready ? AdsStep::ResultPointer : AdsStep::StatusPointer;
            record("ads.poll", bus, ready);
        }
    } else {
        assert(step == AdsStep::ResultRead && !chip.converting);
        value = chip.result;
        device.next = AdsStep::None;
        record("ads.result", bus, value);
    }
    data[0] = value >> 8;
    data[1] = value & 0xff;
    *received = 2;
    record("ads.receive", bus, value);
    return faultAt(bus, step, received);
}

bool testAds(const std::string &test)
{
    setupRow(0, PORT_ADS1115_I2C0, 1, 1);
    auto &device = adsMock[0];
    if (test == "ads_adjacent" || test == "ads_adjacent_stuck")
        return adjacentTests(test == "ads_adjacent_stuck");

    if (test == "ads_channels") {
        const int16_t samples[] = {1, 12345, 32767, 42};
        for (int channel = 0; channel != 4; ++channel) {
            setupRow(channel, PORT_ADS1115_I2C0, channel, 1);
            device.samples[channel] = samples[channel];
        }
        setupRow(4, PORT_ADS1115_I2C0, 4, 1);
        initialize(true);
        if (countEvent("ads.send") != 0 || countEvent("ads.receive") != 0)
            return false;
        for (int channel = 0; channel != 4; ++channel) {
            if (!sampleRow(channel) || !sen[channel].visable ||
                sen[channel].sample != volts(samples[channel]) ||
                countEvent("ads.config", 0, 0xc580 | (channel << 12)) != 1)
                return false;
        }
        config.sensor[1].type = SENSOR_CURRENT;
        return sampleRow(1) && sen[1].sample == volts(samples[1]) && // In V for every type.
               !sampleRow(4) && !sen[4].visable && countEvent("ads.begin") == 1 &&
               countEvent("ads.read") == 5 && countEvent("ads.result") == 5 &&
               countEvent("ads.preflight") == 1 && traceClean();
    }

    if (test == "ads_dual_init" || test == "ads_dual_read") {
        setupRow(1, PORT_ADS1115_I2C1, 2, 1);
        adsMock[1].samples[2] = 8192;
        initialize(true);
        if (countEvent("ads.begin", 0, 0x48) != 1 ||
            countEvent("ads.begin", 1, 0x48) != (SOC_I2C_NUM > 1 ? 1 : 0) ||
            !sampleRow(0) || !traceClean())
            return false;
#if SOC_I2C_NUM > 1
        if (test == "ads_dual_read") {
            const auto local = sen[0];
            for (int channel = 0; channel < 4; ++channel) {
                config.sensor[1].address = channel;
                const auto counts = adsMock[1].samples[channel];
                if (!sampleRow(1) || !sen[1].visable ||
                    sen[1].sample != counts * (4.096f / 32768.0f) ||
                    countEvent("ads.config", 1, 0xc380 | (channel << 12)) != 1 ||
                    !sameRuntime(sen[0], local)) return false;
            }
            config.sensor[1].type = SENSOR_CURRENT;
            return sampleRow(1) && sen[1].sample == adsMock[1].samples[3] * (4.096f / 32768.0f) &&
                   countEvent("ads.read", 0) == 1 && countEvent("ads.read", 1) == 5 &&
                   countEvent("ads.begin", 1) == 1 && countEvent("ads.begin", 1, 0x72) == 0 &&
                   traceClean();
        }
        recoverController(1);
        initialize(true);
        return countEvent("ads.begin", 0) == 1 && countEvent("ads.begin", 1, 0x48) == 2;
#else
        return !sampleRow(1) && !sen[1].visable &&
               countEvent("ads.begin", 1) == 0 && countEvent("ads.send", 1) == 0;
#endif
    }
    if (test == "ads1_address") {
        setupRow(0, PORT_ADS1115_I2C1, 0, 1);
        // Only a different slave responds. Never select it in place of the ADC.
        adsMock[1].address = 0x72;
        initialize(true);
        return !sampleRow(0) && !sen[0].visable && traceClean() &&
               countEvent("ads.begin", 1, 0x48) == (SOC_I2C_NUM > 1 ? 2 : 0) &&
               countEvent("ads.begin", 1, 0x72) == 0 && countEvent("ads.read") == 0;
    }
    if (test == "ads_bus_edit") {
        initialize(true);
        if (!sampleRow(0) || sen[0].sample != volts(16000)) return false;
        config.sensor[0].port = PORT_ADS1115_I2C1;
        adsMock[1].samples[1] = 10000;
#if SOC_I2C_NUM > 1
        if (!sampleRow(0) || sen[0].sample != 10000 * (4.096f / 32768.0f) ||
            countEvent("ads.config", 1, 0xd380) != 1) return false;
#else
        if (sampleRow(0) || sen[0].visable || countEvent("ads.begin", 1)) return false;
#endif
        config.sensor[0].port = PORT_ADS1115_I2C0;
        return sampleRow(0) && sen[0].sample == volts(16000) &&
               countEvent("ads.begin", 0, 0x48) == 2 && traceClean();
    }

    if (test == "ads_poll" || test == "ads_poll_wrap") {
        initialize(true);
        return pollingTests(test == "ads_poll_wrap");
    }

    initialize(true);
    if (!sampleRow(0) || !sen[0].visable || sen[0].sample != volts(16000) ||
        countEvent("ads.begin") != 1 || !traceClean())
        return false;

    if (test == "ads_faults") {
        return faultTests();
    } else if (test == "ads_numeric") {
        // Below the rated input range: nothing a single-ended input can have.
        for (int16_t sample : {int16_t(-10000), int16_t(INT16_MIN)}) {
            const auto before = sen[0];
            device.samples[1] = sample;
            if (sampleRow(0) || !unchangedAfterFailure(before) ||
                countEvent("ads.begin") != 1 || !traceClean())
                return false;
        }
        // An input at ground reads 0, or a little less for the offset of the chip.
        for (const uint8_t type : {SENSOR_VOLTAGE, SENSOR_CURRENT}) {
            config.sensor[0].type = type;
            for (int16_t sample : {int16_t(0), int16_t(-1), int16_t(-20)}) {
                sen[0].sample = 7;
                device.samples[1] = sample;
                if (!sampleRow(0) || sen[0].sample != 0 || std::signbit(sen[0].sample) ||
                    countEvent("ads.begin") != 1 || !traceClean())
                    return false;
            }
        }
        config.sensor[0].type = SENSOR_VOLTAGE;
        device.samples[1] = 12345;
        return sampleRow(0) && sen[0].sample == volts(12345) && countEvent("ads.begin") == 1;
    } else if (test == "ads_removed") {
        const auto before = sen[0];
        device.present = false;
        if (sampleRow(0) || !unchangedAfterFailure(before) || countEvent("ads.begin") != 1 ||
            sampleRow(0) || !unchangedAfterFailure(before) || countEvent("ads.begin") != 2)
            return false;
        device.present = true;
        device.samples[1] = 42;
        return sampleRow(0) && sen[0].sample == volts(42) && countEvent("ads.begin") == 3 && traceClean();
    } else if (test == "ads_generation") {
        recoverController(0);
    } else if (test == "ads_reactivate") {
        config.sensor[0].enable = false;
        initialize(false);
        config.sensor[0].enable = true;
    } else {
        return false;
    }
    device.samples[1] = 12345;
    return sampleRow(0) && sen[0].sample == volts(12345) && countEvent("ads.begin") == 2 &&
           countEvent("ads.preflight") == 2 && traceClean();
}

} // namespace sensor_test
