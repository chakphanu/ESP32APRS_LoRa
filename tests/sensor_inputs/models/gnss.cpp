#include "worker.h"
#include "gnss/quality.h"
#include <cstring>

namespace sensor_test {

bool testGnss(const std::string &test)
{
    using namespace fw::gnss::fake;
    config.gnss_enable = test != "gnss_disabled";
    setupRow(0, PORT_SAT_NUM, 0, 2);
    setupRow(1, PORT_SAT_HDOP, 0, 5);
    setupRow(2, PORT_SAT_HDOP, 0, 3);
    setupRow(3, PORT_SAT_NUM, 0, 1);
    config.sensor[0].type = SENSOR_SAT_NUM;
    config.sensor[1].type = config.sensor[2].type = SENSOR_SAT_HDOP;
    config.sensor[2].eqns[1] = 2;
    config.sensor[3].type = SENSOR_SAT_NUM;
    config.sensor[3].enable = false;
    initialize(true);
    if (!config.gnss_enable)
        return !sampleRow(0) && snapshots == 0 && !sen[0].visable &&
               sen[0].timeTick == millis() + 30000;

    status = fw::data::ReadStatus::Ok;
    if (test == "gnss_busy" || test == "gnss_empty") {
        // Busy or no publication yet: a failed read, never a zero sample.
        current = {8, 90};
        if (!sampleRow(0) || sen[0].sample != 8 || sen[1].sample != 0.9)
            return false;
        status = test == "gnss_busy" ? fw::data::ReadStatus::Busy : fw::data::ReadStatus::Empty;
        current = {12, 432};
        const bool sampled = sampleRow(0);
        const bool kept = !sampled && snapshots == 2 && sen[0].visable && sen[1].visable &&
                          sen[0].sample == 8 && sen[1].sample == 0.9 &&
                          sen[0].timeTick == millis() + 30000;
        status = fw::data::ReadStatus::Ok;
        return kept;
    }

    if (test == "gnss_before_fix") {
        // A GGA without a fix is a reading (qualityValid): zero satellites
        // are sampled. Before any GGA the producer returns Empty instead.
        if (!sampleRow(0) || snapshots != 1 || !sen[0].visable ||
            !sen[1].visable || sen[0].sample != 0 || sen[1].sample != 0)
            return false;
        current = {0, 9999};
        return sampleRow(1) && snapshots == 2 && sen[0].sample == 0 && sen[1].sample == 99.99;
    }

    current = {8, 90};
    io_hook = [](const char *point, int) {
        if (!std::strcmp(point, "gnss.quality"))
            current = {12, 432};
    };
    if (!sampleRow(0) || snapshots != 1 || sen[0].sample != 8 || sen[1].sample != 0.9 ||
        sen[2].sample != 1.8 || sen[3].visable || sen[0].timeTick != millis() + 2000 ||
        sen[1].timeTick != millis() + 5000 || sen[2].timeTick != millis() + 3000)
        return false;
    io_hook = nullptr;
    return test == "gnss_pair" && sampleRow(1) && snapshots == 2 &&
           sen[0].sample == 12 && sen[1].sample == 4.32 && sen[2].sample == 8.64 &&
           !ioUnderSettings;
}

} // namespace sensor_test
