#include <cassert>
#include <cstdint>
#include <cstdio>

constexpr int BOOT_PIN = 0, INPUT_PULLUP = 0;
struct { bool gnss_enable = false; int pwr_stanby_delay = 0; } config;
uint8_t curTab;

// The first attachInterrupt() installs the GPIO ISR service on its own core,
// which then serves every GPIO interrupt, the one of the radio too.
static int isrCore = -1;
static void attach(int core) { if (isrCore < 0) isrCore = core; }

namespace fw { namespace power { void initActivity(uint32_t, int) {} } }
uint32_t millis() { return 0; }
void sendGnssBootCommand() {}
// taskAPRS on core 0 may set up the radio before setup() goes on.
void startBootTasks() { attach(0); }
void startEncoder() { attach(1); } // setup() runs on core 1.
void pinMode(int, int) {}
void initMaintenanceTimers() {}
void setEncoderPage(uint8_t) {}

#include "production.h"

int main()
{
    endOfSetup();
    // Core 1, where the encoder of the board has it when setup() wins the race.
    assert(isrCore == 1);
    puts("boot_order: ok");
}
