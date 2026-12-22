// The real display code together with the real power_lifecycle: a sleep or a shutdown whose cut
// of the supply fails, and one that cuts the supply of the panel by a pin. The rest of the board
// comes from the test of the power code.
#include "panel.h"
#include "board/display_supply.h"
#include "board/i2c_recovery.h"
#include "board/pmu_bus.h"
#include "display/runtime.h"
#include <Arduino.h>

#define darkenDisplay recordDarkened
#define noteDisplayPowerOff recordRailOff
#define restoreI2cDevices recordDevicesRestored
#define tryPowerOff recordPowerOff
#define msgBox ignoreBox
#define selectDisplayPage ignorePage
#define pressDisplayButton ignoreButton
#define main powerMain
void recordDarkened(bool forGood);
void ignoreBox(String);
void ignorePage();
bool ignoreButton();
namespace fw::board {
void recordRailOff();
void recordDevicesRestored();
bool recordPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest);
}
#include "../power_lifecycle/test.cpp"
#undef darkenDisplay
#undef noteDisplayPowerOff
#undef restoreI2cDevices
#undef tryPowerOff
#undef msgBox
#undef selectDisplayPage
#undef pressDisplayButton
#undef main

static bool railWasCut = false;
void darkenDisplay(bool forGood)
{
    recordDarkened(forGood);
    panelDarken(forGood);
    check(!panelShows(), "The panel is still lit before the cut");
}
void fw::board::noteDisplayPowerOff()
{
    recordRailOff();
    railWasCut = true;
    panelSupplyLost();
}
void fw::board::restoreI2cDevices()
{
    recordDevicesRestored();
    panelSupplyBack();
}
// As src/board/power.cpp does it.
bool fw::board::tryPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest)
{
    if (!recordPowerOff(control, rest))
        return false;
    if (displaySupply(control.gpio) == DisplaySupply::ControlPin)
        panelSupplyLost();
    return true;
}
void msgBox(String) { showPanelBox("BOX"); }
void selectDisplayPage() { panelSelect(); }
bool pressDisplayButton() { return panelPress(); }

// The time until the panel shows this, with the passes of loop().
static uint32_t until(char wanted, uint32_t limit)
{
    const uint32_t before = now;
    while (panelShows() != wanted)
    {
        check(now - before < limit, "The panel does not show it in time");
        now += 10;
        panelPass();
        servicePower();
    }
    return now - before;
}

// The page is in view for a second, and then the device wants to sleep.
static void showPage(int mode)
{
    begin(mode);
    startPanel();
    fw::power::noteStandbyActivity(5000);
    until('P', 20);
    for (const uint32_t start = now; now - start < 1000; now += 10)
        panelPass(); // One of the 60 seconds of the page.
    fw::power::setStandbyDeadline(0);
    timeSleep = 0;
}

static void showRest(uint32_t limit, uint32_t least)
{
    const uint32_t back = until('P', limit);
    check(back >= least, "The box of the button was gone at once");
    const uint32_t shown = until(0, 60000);
    check(shown >= 57000 && shown <= 59100, "The page did not go on with the rest of its time");
    check(awake() && !gateHeld && !pauseHeld && !radioRests, "The device did not go on");
}

// Mode A with a pin that feeds the panel, too: it is set up again when the device wakes.
static void pinCut(int pin)
{
    config.pwr_gpio = pin;
    showPage(MODE_A);
    servicePower();
    check(fw::power::isPowerSaving() && !pwr_status, "The supply was not cut");
    for (const uint32_t start = now; now - start < 3000; now += 10)
    {
        panelPass();
        check(!panelShows(), "The panel is lit without its supply");
    }
    advance(10);
    config.pwr_en = false; // No other sleep.
    showRest(30, 0); // Without a new setup its picture would not count.
}

static void failedCut(int mode, bool button, bool rail)
{
    showPage(mode);
    if (rail)
    {
        PMU.failedDisable = 4; // After the one of the panel on the Supreme.
        PMU.failedRail = anyRail;
    }
    else
        boardOffAllowed = false;
#ifndef BUOY
    if (button)
    {
        curTab = 4;
        pressButton(201);
    }
    else
#endif
        servicePower();
    check(count(button ? Event::DisplayDarkForGood : Event::DisplayDark) == 1 && !count(Event::DeepSleep) && !count(Event::LightSleep), "Not a failed cut");
    check(railWasCut == rail, "Another rail was cut");
    if (rail)
    {
        for (const uint32_t start = now; now - start < 3000; now += 10)
        {
            panelPass();
            servicePower();
            check(!panelShows(), "The panel is lit without its supply");
        }
        PMU.failedRail = PMU.failedDisable = -1;
    }
    boardOffAllowed = true;
    config.pwr_en = false; // No other sleep.
    const bool box = panelShows() == 'x'; // Only an OLED has it. It must be long enough to be read.
    showRest(box ? 3100 : rail ? 1200 : 30, box ? 2900 : 0);
}

int main(int argc, char **argv)
{
    const std::string test = argc == 2 ? argv[1] : "";
    try
    {
        const int mode = test.back() == 'b' ? MODE_B : test.back() == 'c' ? MODE_C : MODE_A;
        if (test.rfind("pin", 0) == 0)
            pinCut(std::stoi(test.substr(3)));
        else
            failedCut(mode, test == "button", test.rfind("rail", 0) == 0);
        printf("PASS %s\n", argv[1]);
        return 0;
    }
    catch (const DeepSleep &) { printf("FAIL %s: deep sleep\n", argv[1]); }
    catch (const std::runtime_error &error) { printf("FAIL %s: %s\n", argv[1], error.what()); }
    return 1;
}
