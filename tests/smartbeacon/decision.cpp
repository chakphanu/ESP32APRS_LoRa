#include "smartbeacon.h"
#include "aprs/beacon.h"
#include "aprs/intervals.h"
#include "config.h"
#include <cassert>
#include <cstdio>

Configuration config;
unsigned char SB_SPEED;
char EVENT_TX_POSITION;
int16_t last_heading, SB_HEADING;
uint16_t tx_interval;
unsigned tx_counter;

static bool turn(int from, int to, unsigned seconds, unsigned speed = 40)
{
    last_heading = from;
    SB_HEADING = to;
    SB_SPEED = speed;
    tx_counter = seconds;
    EVENT_TX_POSITION = 0;
    smartbeacon();
    assert(last_heading == from);
    return EVENT_TX_POSITION == 3;
}

// Whatever the settings hold, nobody sends without a pause.
static void checkShortest()
{
    using namespace fw::aprs;
    for (const unsigned value : {0u, 1u, 255u})
    {
        config.igate_interval = config.digi_interval = config.wx_interval = config.trk_interval = value;
        config.tlm0_data_interval = config.tlm0_info_interval = value;
        config.trk_slowinterval = config.trk_maxinterval = config.trk_mininterval = value;
        for (const uint32_t interval : {igateInterval(), digiInterval(), weatherInterval(), telemetryInterval(), telemetryNamesInterval(), movingInterval()})
            assert(interval == (value < 10 ? 10 : value));
        assert(trackerInterval() == (value < 5 ? 5 : value) && standingInterval() == (value < 60 ? 60 : value));
        assert(turnInterval() == (value ? value : 1));
    }
    config.igate_interval = 65535;
    assert(igateInterval() * 1000 == 65535000);
    // The tracker with zeros in all three settings: standing, moving, fast and in a turn.
    config.trk_slowinterval = config.trk_maxinterval = config.trk_mininterval = 0;
    assert(!turn(0, 0, 100, 0) && tx_interval == 60);
    assert(!turn(0, 0, 100, 79) && tx_interval >= 5);
    assert(!turn(0, 0, 100, 90) && tx_interval == 10);
    assert(!turn(0, 90, 1) && tx_interval == 1);
}

int main()
{
    config.trk_lspeed = 5;
    config.trk_hspeed = 80;
    config.trk_minangle = 25;
    config.trk_mininterval = 5;
    config.trk_maxinterval = 120;
    config.trk_slowinterval = 300;
    assert(!turn(350, 15, 6) && tx_interval == 30);
    assert(!turn(350, 16, 5) && tx_interval == 5);
    assert(turn(350, 16, 6) && turn(16, 350, 6));
    assert(turn(350, 30, 6) && turn(0, 180, 6));
    assert(!turn(359, 0, 6));
    assert(!turn(350, 30, 6, 5) && tx_interval == 300);
    assert(!turn(350, 30, 6, 80) && tx_interval == 120);
    checkShortest();
    puts("SmartBeacon decision boundaries passed");
}
