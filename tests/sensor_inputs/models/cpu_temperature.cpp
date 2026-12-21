#include "worker.h"
#include "board/tsens.h"

namespace sensor_test {

bool testCpuTemperature(const std::string &test)
{
    using namespace fw::board::fake;
    setupRow(0, PORT_CPU_TEMP, 0, 5);
    config.sensor[0].type = SENSOR_TEMPERATURE;
    if (test == "cpu_no_recipient") {
        config.sensor[0].type = SENSOR_CURRENT;
        initialize(true);
        return !sampleRow(0) && !chipReads && !sen[0].visable &&
               sen[0].timeTick == millis() + 30000;
    }
    if (test == "cpu_single") {
        initialize(true);
        return sampleRow(0) && sen[0].visable && sen[0].sample == 37.5 &&
               sen[0].timeTick == millis() + 5000 && chipReads == 1;
    }

    setupRow(1, PORT_CPU_TEMP, 1, 60);
    config.sensor[1].type = SENSOR_TEMPERATURE;
    config.sensor[1].eqns[1] = 2.0f;
    config.sensor[1].eqns[2] = -5.0f;
    if (test == "cpu_unsupported") {
        config.sensor[0].type = SENSOR_CURRENT;
        initialize(true);
        return !sampleRow(0) && !sen[0].visable && sen[0].timeTick == millis() + 30000 &&
               sen[1].sample == 70 && sen[1].timeTick == millis() + 60000 && chipReads == 1;
    }
    initialize(true);
    if (!sampleRow(0) || !sen[0].visable || !sen[1].visable ||
        sen[0].timeTick != millis() + 5000 || sen[1].timeTick != millis() + 60000 ||
        sen[0].sample != 37.5 || sen[1].sample != 70 || chipReads != 1 || ioUnderSettings)
        return false;
    if (test == "cpu_pair") return true;
    if (test != "cpu_retry" && test != "cpu_nonfinite") return false;
    auto before0 = sen[0];
    auto before1 = sen[1];
    if (test == "cpu_retry") tempAvailable = false;
    else chipCelsius = NAN;
    if (sampleRow(0) || chipReads != 2) return false;
    before0.timeTick = before1.timeTick = millis() + 30000;
    if (!sameRuntime(sen[0], before0) || !sameRuntime(sen[1], before1)) return false;
    tempAvailable = true;
    chipCelsius = 40;
    return sampleRow(1) && chipReads == 3 && sen[0].sample == 40 && sen[1].sample == 75 &&
           sen[0].timeTick == millis() + 5000 && sen[1].timeTick == millis() + 60000;
}

} // namespace sensor_test
