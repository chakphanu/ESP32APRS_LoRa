#include <cassert>
#include <cstdio>
#include <string>

#define log_e(...) ((void)0)
constexpr unsigned long long uS_TO_S_FACTOR = 1000000;
enum { ESP_SLEEP_WAKEUP_ALL };

static std::string calls;
static bool pwr_status = true;
struct { int pwr_gpio = 0; bool pwr_active = false; } config;
namespace fw {
namespace radio { struct RestClaim { static int unasked() { return 0; } }; }
namespace board {
struct Control { int gpio; bool active; };
bool tryPowerOff(Control, int) { return true; }
} // namespace board
} // namespace fw
void restRadios() { calls += "rest "; }
void releaseRadios() { calls += "release "; }
void darkenDisplay(bool) {}
void esp_sleep_disable_wakeup_source(int) {}
void esp_sleep_enable_timer_wakeup(unsigned long long) {}
void keepLostInSleep() { calls += "lost "; }
void keepTelemetryCounts() { calls += "counts "; }
void esp_deep_sleep_start() { calls += "sleep "; }

#include "production.h"

int main()
{
    cutPower(BatteryShutdown::DeepSleep);
    // Queued packets first: the counts that are kept are the ones without them.
    assert(calls.find("rest lost counts sleep ") == 0);
    calls.clear();
    cutPower(BatteryShutdown::PowerOff); // Stays awake, so the queue stays.
    assert(calls == "rest release ");
    puts("battery_sleep: ok");
}
