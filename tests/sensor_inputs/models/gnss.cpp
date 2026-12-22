#include "worker.h"
#include "config_persistence.h"
#include "gnss/quality.h"
#include "sensors/snapshot.h"
#include <cstring>

namespace {

bool published(fw::sensor::Readings &out)
{
    uint32_t version;
    {
        const fw::settings::Read read;
        version = fw::sensor::requestedInputsVersion();
    }
    fw::sensor::SensorSnapshot snapshot;
    if (fw::sensor::copyLatest(snapshot, version) != fw::data::ReadStatus::Ok)
        return false;
    out = snapshot.value;
    return true;
}

// The receiver loses SAT/HDOP and gets it back. A neighbor of another family
// keeps its last sample through a failed read, as before.
bool lostQuality()
{
    using namespace fw::gnss::fake;
    setupRow(3, PORT_CPU_TEMP, 0, 1);
    config.sensor[3].type = SENSOR_TEMPERATURE;
    for (int row = 0; row < 4; ++row)
        config.sensor[row].averagerate = 1;
    initialize(true);
    fw::sensor::Readings before, lost, back;
    current = {8, 90};
    if (!sampleRow(3) || !sampleRow(0) || !published(before) || before.visible != 0xf ||
        before.averaged != 0xf || before.rows[0].average != 8)
        return false;

    const SensorData neighbor = sen[3];
    status = fw::data::ReadStatus::Empty;
    current = {77, 7777};
    if (sampleRow(0) || !published(lost) || !sameRuntime(neighbor, sen[3]))
        return false;
    for (int row = 0; row < 3; ++row)
        if (lost.valid(row) || lost.hasAverage(row) || lost.rows[row].averagedMs != 0 ||
            lost.rows[row].sample != 0 || lost.rows[row].average != 0 ||
            lost.rows[row].sampleSeq != before.rows[row].sampleSeq ||
            sen[row].visable || sen[row].timeTick != millis() + 30000)
            return false;
    if (!lost.valid(3) || !lost.hasAverage(3) || lost.rows[3].sample != before.rows[3].sample)
        return false;

    // The first reading after the gap starts a new average.
    status = fw::data::ReadStatus::Ok;
    current = {5, 200};
    return sampleRow(0) && published(back) && back.visible == 0xf &&
           back.rows[0].sample == 5 && back.rows[0].average == 5 &&
           back.rows[1].sample == 2 && back.rows[1].average == 2;
}

} // namespace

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
    if (test == "gnss_lost")
        return lostQuality();
    if (test == "gnss_busy" || test == "gnss_empty") {
        // Neither is a zero sample. Busy keeps the last one, Empty (no
        // publication or no current reading) makes the rows invalid.
        current = {8, 90};
        if (!sampleRow(0) || sen[0].sample != 8 || sen[1].sample != 0.9)
            return false;
        status = test == "gnss_busy" ? fw::data::ReadStatus::Busy : fw::data::ReadStatus::Empty;
        current = {12, 432};
        const bool sampled = sampleRow(0);
        const bool busy = test == "gnss_busy";
        const bool ok = !sampled && snapshots == 2 && sen[0].visable == busy &&
                        sen[1].visable == busy && sen[0].sample == (busy ? 8 : 0) &&
                        sen[1].sample == (busy ? 0.9 : 0) && sen[0].timeTick == millis() + 30000;
        status = fw::data::ReadStatus::Ok;
        return ok;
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
