#pragma once

#include "sensor.h"

// The measurement rows. The sensor worker owns them; other domains read the
// published fw::sensor::copyLatest snapshot instead. Only src/sensors and host
// tests of the sensor domain may include this header.
extern SensorData sen[SENSOR_NUMBER];
