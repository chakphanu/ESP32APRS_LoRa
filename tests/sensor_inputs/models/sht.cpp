#include "commands.h"
#include "devices.h"
#include <cstring>

extern SemaphoreHandle_t testMutex0;

namespace sensor_test {
namespace {

enum Probe { Four, Two, Three, Alt, C1, Missing };

void discovery(int bus, Probe match, bool confirm = true)
{
    // Test the exact order, including the two different commands to 0x44.
    send(bus, 0x44, {0xfd}, -1, match == Four);
    if (match >= Two) send(bus, 0x40, {0xf3}, 40, match == Two);
    if (match >= Three) send(bus, 0x44, {0x24, 0x00}, 40, match == Three);
    if (match >= Alt) send(bus, 0x45, {0x24, 0x00}, 40, match == Alt);
    if (match >= C1) send(bus, 0x70, {0x78, 0x66}, 40, match == C1);
    if (match == Missing) return;

    for (int pass = 0; pass < 2; ++pass) {
        if (match == Two) {
            if (pass) send(bus, 0x40, {0xf3}, 0);
            receive(bus, 0x40, {0x66, 0x64, 0x70}, 85);
            send(bus, 0x40, {0xf5}, 0);
            receive(bus, 0x40, {0x7b, 0x5e, 0x40}, 85);
            continue;
        }
        const int address = match == Alt ? 0x45 : match == C1 ? 0x70 : 0x44;
        if (pass) {
            if (match == Four) send(bus, address, {0xfd}, 0, confirm);
            else if (match == C1) send(bus, address, {0x78, 0x66}, 0, confirm);
            else send(bus, address, {0x24, 0x00}, 0, confirm);
            if (!confirm) return;
        }
        receive(bus, address, {0x66, 0x64, 0xf1, 0x7b, 0x5e, 0xc1}, match == Four ? 10 : 15);
    }
}

void sample(int bus, Probe profile)
{
    if (profile == Two) {
        send(bus, 0x40, {0xf3});
        receive(bus, 0x40, {0x61, 0xd8, 0x1c}, 85);
        send(bus, 0x40, {0xf5}, 0);
        receive(bus, 0x40, {0x32, 0x7a, 0x48}, 85);
        return;
    }
    const int address = profile == Alt ? 0x45 : profile == C1 ? 0x70 : 0x44;
    if (profile == Four) send(bus, address, {0xf6});
    else if (profile == C1) send(bus, address, {0x78, 0x66});
    else send(bus, address, {0x24, 0x0b});
    receive(bus, address, {0x61, 0xd8, 0x9d, 0x32, 0x7a, 0xc9},
            profile == Four ? 4 : profile == C1 ? 15 : 6);
}

uint32_t bits(float value)
{
    uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

bool values(int row, Probe profile)
{
    return sen[row].visable && sen[row + 1].visable &&
        bits(sen[row].sample) == (profile == Two ? 0x41a27c08U : 0x41af1758U) &&
        bits(sen[row + 1].sample) == (profile == Two ? 0x419524c0U :
                                      profile == Four ? 0x41952d55U : 0x419dbddeU);
}

void configure(int row, uint8_t port)
{
    setupRow(row, port, 0, 1);
    config.sensor[row].type = SENSOR_TEMPERATURE;
    setupRow(row + 1, port, 0, 1);
    config.sensor[row + 1].type = SENSOR_HUMIDITY;
}

bool missingOrUnconfirmed(bool missing)
{
    setupRow(0, PORT_SHT_I2C0, 0, 1);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    discovery(0, missing ? Missing : Four, false);
    initialize(true);
    if (!complete() || sen[0].visable) return false;
    discovery(0, Three);
    sample(0, Three);
    return sampleRow(0) && sen[0].visable && bits(sen[0].sample) == 0x41af1758;
}

// A NACK belongs to one controller generation. A restart while
// settling for the next candidate makes the earlier probe inconclusive.
bool betweenProbes(bool twice)
{
    setupRow(0, PORT_SHT_I2C0, 0, 1);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    static size_t recovered = 0;
    static const size_t failures = twice ? 2 : 1;
    send(0, 0x44, {0xfd}, -1, false);
    if (twice) send(0, 0x44, {0xfd}, 80, false);
    afterRelease = [](int bus) {
        if (completed <= failures && recovered < completed) {
            recoverController(bus);
            ++recovered;
        }
    };
    if (!twice) discovery(0, Four);
    initialize(true);
    afterRelease = nullptr;
    if (!complete() || recovered != failures || sen[0].visable) return false;
    if (twice) discovery(0, Four);
    sample(0, Four);
    return sampleRow(0) && sen[0].visable && bits(sen[0].sample) == 0x41af1758;
}

bool probeAlt(bool interrupt)
{
    setupRow(0, PORT_SHT_I2C0, 0, 1);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    if (interrupt) {
        send(0, 0x44, {0xfd}, -1, false);
        io_hook = [](const char *point, int) {
            if (!std::strcmp(point, "i2c.send")) testMutex0->available = false;
        };
        initialize(true);
        if (!complete() || sampleRow(0) || sen[0].visable) return false;
        io_hook = nullptr;
        testMutex0->available = true;
    }
    const size_t start = events.size();
    unsigned long lastGive = millis();
    discovery(0, Alt);
    initialize(true);
    sample(0, Alt);
    if (!sampleRow(0) || !sen[0].visable) return false;
    int acquisitions = 0;
    for (size_t i = start; i < events.size(); ++i) {
        const Event &event = events[i];
        if (!std::strcmp(event.kind, "give")) lastGive = event.time;
        if (!std::strcmp(event.kind, "take") && acquisitions++ < 4 &&
            event.time != lastGive + 40) return false;
    }
    return acquisitions == 5;
}

} // namespace

bool testSht(const std::string &test)
{
    if (test == "sht_epoch_between" || test == "sht_epoch_repeated")
        return betweenProbes(test == "sht_epoch_repeated");
    if (test == "sht_probe" || test == "sht_busy_between_probes")
        return probeAlt(test == "sht_busy_between_probes");
    if (test == "sht_missing" || test == "sht_confirm")
        return missingOrUnconfirmed(test == "sht_missing");
    const Probe model = test == "sht_2x" || test == "sht_status" ? Two :
        test == "sht_3x" ? Three : test == "sht_c1" ? C1 : Four;
    configure(0, PORT_SHT_I2C0);
    discovery(0, model);
    if (test == "sht_dual") {
        configure(2, PORT_SHT_I2C1);
#if SOC_I2C_NUM > 1
        discovery(1, Three);
#endif
    }
    initialize(true);
    if (!complete()) return false;
    sample(0, model);
    if (!sampleRow(0) || !values(0, model)) return false;
    if (test == "sht_dual") {
#if SOC_I2C_NUM > 1
        sample(1, Three);
        return sampleRow(3) && values(2, Three) && sen[0].counter == 1;
#else
        return !sampleRow(3) && !sen[2].visable && !sen[3].visable;
#endif
    }
    if (test == "sht_generation" || test == "sht_wake") {
        if (test == "sht_wake") fw::sensor::invalidateI2cDevices();
        else recoverController(0);
        discovery(0, Alt);
        sample(0, Alt);
        return sampleRow(0) && values(0, Alt);
    }
    if (test == "sht_crc" || test == "sht_short" || test == "sht_status") {
        auto temperature = sen[0];
        const auto humidity = sen[1];
        if (test == "sht_status") {
            // Correct CRC, but the second word repeats the temperature status.
            send(0, 0x40, {0xf3});
            receive(0, 0x40, {0x66, 0x64, 0x70}, 85);
            send(0, 0x40, {0xf5}, 0);
            receive(0, 0x40, {0x61, 0xd8, 0x1c}, 85);
        } else {
            send(0, 0x44, {0xf6});
            if (test == "sht_short") receive(0, 0x44, {0x66, 0x64, 0xf1}, 4, 6);
            else receive(0, 0x44, {0x66, 0x64, 0xf1, 0x7b, 0x5e, 0xc0}, 4);
        }
        if (sampleRow(0) || !complete()) return false;
        temperature.timeTick = millis() + 30000;
        if (!sameRuntime(sen[0], temperature) || !sameRuntime(sen[1], humidity)) return false;
        if (test == "sht_short") discovery(0, model);
        sample(0, model);
        return sampleRow(0) && values(0, model);
    }
    return test == "sht_2x" || test == "sht_3x" || test == "sht_4x" || test == "sht_c1";
}

} // namespace sensor_test
