#include "aprs/beacon.h"
#include "config.h"
#include "intervals.h"
#include "smartbeacon.h"

uint16_t trk_interval = 15;

char EVENT_TX_POSITION = 0;
unsigned char SB_SPEED = 0, SB_SPEED_OLD = 0;
int16_t SB_HEADING = 0;
uint16_t tx_interval = 0; // How often we transmit, in seconds
unsigned int tx_counter;  // Incremented every second
int16_t last_heading = 0; // Reference course in degrees
std::atomic<bool> igateBeaconRequest{false};

void smartbeacon(void)
{
    // Adaptive beacon rate
    if (SB_SPEED >= config.trk_hspeed)
    {
        tx_interval = fw::aprs::movingInterval();
    }
    else
    {
        if (SB_SPEED <= config.trk_lspeed)
        {
            // Speed is below lower limit - use minimum rate
            tx_interval = fw::aprs::standingInterval();
        }
        else
        {
            // In between, do SmartBeaconing calculations
            if (SB_SPEED <= 0)
                SB_SPEED = 1;
            tx_interval = (trk_interval * config.trk_hspeed) / SB_SPEED;
            if (tx_interval < 5)
                tx_interval = 5;
            if (tx_interval > fw::aprs::movingInterval())
                tx_interval = fw::aprs::movingInterval();

            // Corner pegging uses the course recorded at the last beacon.
            if (headingChangeDegrees(last_heading, SB_HEADING) > config.trk_minangle)
            {
                if ((tx_counter > fw::aprs::turnInterval()) && (SB_SPEED > 1))
                {
                    EVENT_TX_POSITION = 3;
                }
                else
                {
                    tx_interval = fw::aprs::turnInterval();
                }
            }
        }
    }
}
