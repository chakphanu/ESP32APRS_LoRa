// The settings of older firmware on their whole way: converted at the start, saved
// once, then kept by a trial of signed commands. Nothing converts them again.
#include "config.h"
#include "config_persistence.h"
#include "config_paths.h"
#include "LITTLEFS.h"
#include <ArduinoJson.h>
#include <cmath>

using namespace fw::settings;

fs::LITTLEFSFS LITTLEFS;
Configuration config;

static bool hasKey()
{
    JsonDocument doc;
    assert(!deserializeJson(doc, LITTLEFS.files.at(fw::config_paths::primaryFile)));
    return doc["sensorUnits"] == 1;
}

static void check(const Configuration &settings, unsigned interval)
{
    const SensorInfo &row = settings.sensor[0];
    assert(row.eqns[1] == 1.02f && std::fabs(row.eqns[2] - 0.005f) < 1e-7f && !strcmp(row.unit, "A"));
    assert(settings.trk_tlm_precision[0] == 4 && settings.trk_interval == interval);
}

static void checkFile(unsigned interval)
{
    static Configuration loaded;
    bool converted = true;
    assert(loadConfiguration(fw::config_paths::primaryFile, loaded, &converted) && !converted);
    check(loaded, interval);
}

int main()
{
    config.sensor[0].enable = true;
    config.sensor[0].port = PORT_INA219_I2C0;
    config.sensor[0].type = SENSOR_CURRENT;
    config.sensor[0].eqns[1] = 1.02f;
    config.sensor[0].eqns[2] = 5;
    strcpy(config.sensor[0].unit, "mA");
    config.trk_tlm_sensor[0] = config.trk_tlm_precision[0] = 1;
    config.trk_interval = 60;
    assert(saveConfiguration(fw::config_paths::primaryFile, config));
    JsonDocument doc;
    assert(!deserializeJson(doc, LITTLEFS.files.at(fw::config_paths::primaryFile)));
    doc.remove("sensorUnits");
    LITTLEFS = {};
    serializeJson(doc, LITTLEFS.files[fw::config_paths::primaryFile]);

    bool converted = false;
    assert(loadConfiguration(fw::config_paths::primaryFile, config, &converted) && converted);
    assert(initialize(converted));
    check(config, 60);
    assert(!hasKey() && !lockIfSaved());
    service();
    assert(hasKey());
    checkFile(60);

    // The trial changes a setting, and the confirmation saves the copy of that time.
    assert(lockIfSaved());
    {
        Edit edit;
        config.trk_interval = 90;
    }
    assert(copySettings(Copy::Trial));
    checkFile(60);
    assert(saveAndUnlock() && hasKey());
    checkFile(90);
    assert(reload() == ReloadResult::Loaded);
    check(config, 90);
    assert(settingsUntouched());
    puts("Converted settings survive a trial");
}
