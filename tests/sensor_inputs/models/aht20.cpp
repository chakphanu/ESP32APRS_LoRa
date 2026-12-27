#include "commands.h"
#include "devices.h"
#include <cstring>

namespace sensor_test {
namespace {
constexpr int address = 0x38;

void configure(int row, uint8_t port)
{
    setupRow(row, port, 0, 1);
    setupRow(row + 1, port, 0, 1);
    config.sensor[row].type = SENSOR_TEMPERATURE;
    config.sensor[row + 1].type = SENSOR_HUMIDITY;
}

void trigger(int bus)
{
    send(bus, address, {0xac, 0x33, 0x00});
    receive(bus, address, {0x08}, 80);
}
} // namespace

void ahtStartup(int bus)
{
    send(bus, address, {});
    send(bus, address, {0xba}, 0);
    receive(bus, address, {0x80}, 20);
    receive(bus, address, {0x00}, 10);
    send(bus, address, {0xbe, 0x08, 0x00}, 0);
    receive(bus, address, {0x88}, 10);
    receive(bus, address, {0x88}, 10);
    receive(bus, address, {0x08}, 10);
}

void ahtSample(int bus)
{
    trigger(bus);
    if (bus)
        receive(bus, address, {0x08, 0x12, 0x34, 0x5a, 0xbc, 0xde}, 0);
    else
        receive(bus, address, {0x08, 0x80, 0, 0x06, 0, 0}, 0);
}

bool testAht(const std::string &test)
{
    configure(0, PORT_AHT20_I2C0);
    if (test == "aht_retry" || test == "aht_init_nack") {
        for (int row = 0; row < 2; ++row) {
            if (test == "aht_retry") {
                send(0, address, {}, -1, false);
            } else {
                send(0, address, {});
                send(0, address, {0xba}, 0);
                receive(0, address, {0x00}, 20);
                send(0, address, {0xbe, 0x08, 0x00}, 0, false);
            }
        }
        initialize(true);
        if (!complete() || sen[0].visable) return false;
        ahtStartup(0);
        ahtSample(0);
        return sampleRow(0) && sen[0].sample == 25 && sen[1].sample == 50;
    }

    if (test == "aht_calibration") {
        send(0, address, {});
        send(0, address, {0xba}, 0);
        receive(0, address, {0x08}, 20);
        // Already calibrated. Do not send another initialization command.
    } else {
        ahtStartup(0);
    }
    if (test == "aht_dual") {
        configure(2, PORT_AHT20_I2C1);
#if SOC_I2C_NUM > 1
        ahtStartup(1);
#endif
    }
    initialize(true);
    if (!complete() || events.size() < 2 || std::strcmp(events[0].kind, "take") ||
        std::strcmp(events[1].kind, "i2c.probe") || events[0].bus != 0 ||
        events[0].value != 500 || events[1].time - events[0].time != 40) return false;
    ahtSample(0);
    if (!sampleRow(0) || !sen[0].visable || !sen[1].visable ||
        sen[0].sample != 25 || sen[1].sample != 50) return false;

    if (test == "aht_dual") {
#if SOC_I2C_NUM > 1
        ahtSample(1);
        return sampleRow(2) && sen[2].sample == 84.2220306396484375 &&
            sen[3].sample == 7.111072540283203125 && sen[0].counter == 1;
#else
        return !sampleRow(2) && !sen[2].visable && !sen[3].visable;
#endif
    }
    if (test == "aht_calibration") return true;
    if (test == "aht_reactivate") {
        config.sensor[0].enable = config.sensor[1].enable = false;
        initialize(false);
        config.sensor[0].enable = config.sensor[1].enable = true;
    } else if (test == "aht_edit") {
        config.sensor[0].eqns[1] = 2;
        ahtSample(0);
        return sampleRow(0) && sen[0].sample == 50 && sen[1].sample == 50;
    } else if (test == "aht_generation") {
        recoverController(0);
    } else if (test == "aht_wake") {
        fw::sensor::invalidateI2cDevices();
    } else if (test == "aht_busy" || test == "aht_no_status" || test == "aht_short" ||
               test == "aht_frame_busy" || test == "aht_frame_uncalibrated") {
        auto temperature = sen[0];
        const auto humidity = sen[1];
        if (test == "aht_frame_busy" || test == "aht_frame_uncalibrated") {
            trigger(0);
            const uint8_t status = test == "aht_frame_busy" ? 0x88 : 0x00;
            receive(0, address, {status, 0x40, 0, 0x08, 0, 0}, 0);
        } else if (test == "aht_short") {
            trigger(0);
            receive(0, address, {0x08, 0x12, 0x34, 0x5a, 0xbc}, 0, 6);
        } else {
            send(0, address, {0xac, 0x33, 0x00});
            for (int i = 0; i <= 12; ++i) {
                if (test == "aht_busy") receive(0, address, {0x88}, i ? 10 : 80);
                else receive(0, address, {}, i ? 10 : 80, 1);
            }
        }
        if (sampleRow(0) || !complete()) return false;
        temperature.timeTick = millis() + 30000;
        if (!sameRuntime(sen[0], temperature) || !sameRuntime(sen[1], humidity)) return false;
    } else {
        return false;
    }
    ahtStartup(0);
    ahtSample(0);
    return sampleRow(0) && sen[0].sample == 25 && sen[1].sample == 50;
}

} // namespace sensor_test
