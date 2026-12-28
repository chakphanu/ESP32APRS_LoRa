#include "main.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "board/i2c.h"
#include "display/driver.h"
#include "display/queue_internal.h"
#include "display/ui.h"
#include "display/fonts.h"
#include "board/pmu_bus.h"
#include <LITTLEFS.h>
#include "storage/flash_gate.h"
#include <algorithm>
#include <deque>
#include <cstring>
#include <cstdio>

unsigned long clockMs = 100;
bool leased = false;
bool allowLease = true;
bool beginSuccess = true;
bool framebuffer = false;
int marks = 0;
int resetReason = 1;
int esp_reset_reason() { return resetReason; }
int beginCalls = 0, flushCalls = 0, commandCalls = 0, drawCalls = 0, unauthorized = 0;
int acquisitions = 0;
MockEsp ESP;
MockFS LITTLEFS;
std::vector<std::string> printed;
int pmuReads = 0;
int deniedAt = 0;
bool wrongWire = false;
bool bindingPresent = true;
uint8_t probeResult = 0;
int probes = 0, switchOrders = 0;
bool probeActive = false;
std::string wireBytes;

TwoWire Wire, otherWire;
uint8_t curTab = 0;
Configuration config;
const GFXfont FreeSansBold9pt7b{}, FreeSerifItalic9pt7b{}, Seven_Segment24pt7b{};

unsigned long millis() { return clockMs; }
void delay(unsigned long ms) { assert(!leased); clockMs += ms; }
void LED_Status(int, int, int) { assert(!leased); }
fw::bus::I2cDevice fw::board::displayDevice(int address) {
    assert(address == 0x3C);
    return {bindingPresent ? address : 0};
}
fw::bus::I2cVendorLease::I2cVendorLease(I2cDevice device, uint32_t ms)
    : granted(device.isBound() && allowLease && ++acquisitions != deniedAt), address_(device.address) {
    assert(ms == 200 && !leased);
    leased = granted;
}
fw::bus::I2cVendorLease::~I2cVendorLease() { if (granted) leased = false; }
TwoWire *fw::bus::I2cVendorLease::wire() const { return granted ? (wrongWire ? &otherWire : &Wire) : nullptr; }
void TwoWire::beginTransmission(uint8_t address) {
    assert(leased && this == &Wire && address == 0x3C && !probeActive);
    probeActive = true;
    wireBytes.clear();
}
size_t TwoWire::write(uint8_t value) {
    assert(leased && probeActive);
    wireBytes += char(value);
    return 1;
}
uint8_t TwoWire::endTransmission(bool stop) {
    assert(leased && this == &Wire && probeActive && stop);
    probeActive = false;
    ++(wireBytes.empty() ? probes : switchOrders);
#ifdef OLED
    if (!wireBytes.empty()) {
        assert(wireBytes == std::string("\0\xAF", 2));
        display.panelOn |= probeResult == 0;
    }
#endif
    return probeResult;
}

bool fw::board::readPmuBattery(uint16_t *mv, int *percent)
{
    fw::bus::I2cVendorLease lease({0x34}, 200);
    if (!lease)
        return false;
    ++pmuReads;
    *mv = 4000;
    *percent = 75;
    return true;
}

bool fwPowerSaving = false;
namespace fw::power { bool isPowerSaving() { return fwPowerSaving; } }

std::deque<DisplayPacket> queued;
std::deque<txDisp> txQueued;
uint32_t peekDisplayPacket(DisplayPacket &packet) {
    assert(!leased);
    if (queued.empty()) return 0;
    packet = queued.front();
    return 5;
}
void removeDisplayPacket(uint32_t ticket) {
    assert(!leased && ticket == 5);
    queued.pop_front();
}
uint32_t peekTxDisplayPacket(txDisp &packet) {
    assert(!leased);
    if (txQueued.empty()) return 0;
    packet = txQueued.front();
    return 7;
}
void removeTxDisplayPacket(uint32_t ticket) {
    assert(!leased && ticket == 7);
    txQueued.pop_front();
}
void dropDisplayPackets() {
    queued.erase(std::remove_if(queued.begin(), queued.end(), [](const DisplayPacket &packet) { return !packet.toUs; }), queued.end());
    txQueued.clear();
}
PopupResult dispWindow(const char *line) {
    if (!strcmp(line, "SKIP")) return PopupResult::Skipped;
#ifdef OLED
    if (!sendOledCommand(0xE4)) return PopupResult::Deferred;
    delay(10);
#endif
    display.clearDisplay();
    return flushDisplay() ? PopupResult::Rendered : PopupResult::Deferred;
}
PopupResult dispTxWindow(txDisp packet) {
    if (!strcmp(packet.name, "SKIP")) return PopupResult::Skipped;
    display.clearDisplay();
    return flushDisplay() ? PopupResult::Rendered : PopupResult::Deferred;
}
int64_t esp_timer_get_time() { return ((50 * 24 + 3) * 3600 + 4 * 60 + 5) * 1000000LL; }
bool gpsDisp() { display.clearDisplay(); return flushDisplay(); }
bool radioDisp() { return gpsDisp(); }

bool statisticsDisp() { return gpsDisp(); }
int snapshotStations(StationRow (&rows)[6], bool byCount) {
    const uint16_t heard[] = {FILTER_MESSAGE, FILTER_WX, FILTER_POSITION | FILTER_WX,
                              FILTER_OBJECT | FILTER_WX, FILTER_MICE | FILTER_POSITION};
    const uint16_t top[] = {FILTER_THIRDPARTY | FILTER_MESSAGE, FILTER_ITEM, FILTER_QUERY,
                            FILTER_THIRDPARTY | FILTER_TELEMETRY, FILTER_STATUS};
    for (int i = 0; i < 5; ++i)
        rows[i] = {100, 42, byCount ? top[i] : heard[i], "W1AW"};
    return 5;
}
bool sensorDisp() { return gpsDisp(); }
bool wifiDisp() { return gpsDisp(); }

// The loop for some time, one pass every 10 ms.
static void run(unsigned long ms) {
    for (const unsigned long until = clockMs + ms; clockMs < until; clockMs += 10)
        serviceDisplay();
}
// How long until the next picture.
static unsigned long untilDrawn() {
    const unsigned long begin = clockMs;
    for (const int before = flushCalls; flushCalls == before; clockMs += 10) {
        assert(clockMs - begin < 200000);
        serviceDisplay();
    }
    return clockMs - begin;
}
[[maybe_unused]] static void boot() {
    initBootDisplay(ESP_RST_DEEPSLEEP);
    finishBootDisplay();
}
// Dark, with nothing more to draw.
static void toDark() {
    run(70000);
    const int before = flushCalls;
    run(70000);
    assert(flushCalls == before);
    const bool warns = config.message_commands == fw::CommandMode::Insecure;
#ifdef OLED
    assert(display.panelOn == warns);
#else
    assert(backlight == (warns ? 5 : 0));
#endif
}

int main(int argc, char **argv) {
    assert(argc == 2);
    std::string scenario = argv[1];
    if (scenario == "station_badges") {
        boot();
        constexpr bool small = fw::display::panelKind == fw::display::PanelKind::SmallOled;
        display.characters.clear();
        assert(pkgLastDisp());
        assert(display.characters == (small ? "" : "MWWO*"));
        display.characters.clear();
        assert(pkgCountDisp());
        assert(display.characters == (small ? "" : "MIQTS"));
        assert(!leased && unauthorized == 0);
        printf("PASS station_badges\n");
        return 0;
    }
#ifdef OLED
    if (scenario == "denied") {
        allowLease = false;
        initBootDisplay(0);
        assert(beginCalls == 0);
        showFactoryResetMessage();
        msgBox("TEST");
        finishBootDisplay();
        serviceDisplay();
        assert(drawCalls == 0 && flushCalls == 0);
    } else if (scenario == "disabled") {
        config.oled_enable = false;
        initBootDisplay(0);
        showFactoryResetMessage();
        msgBox("TEST");
        config.oled_enable = true;
        finishBootDisplay();
        serviceDisplay();
        assert(beginCalls == 0 && drawCalls == 0 && flushCalls == 0);
        const int before = acquisitions;
        invalidateOledPower();
        assert(!restoreOled() && acquisitions == before && probes == 0);
    } else if (scenario == "boot_ok") {
        initBootDisplay(0);
        assert(beginCalls == 1 && flushCalls == 4 && unauthorized == 0);
        finishBootDisplay();
        assert(flushCalls == 5);
        showFactoryResetMessage();
        msgBox("TEST");
        assert(flushCalls == 7 && unauthorized == 0);
        allowLease = false;
        msgBox("TEST");
        assert(flushCalls == 7);
    } else if (scenario == "fail_begin") {
#ifndef SH1106
        beginSuccess = false;
        initBootDisplay(0);
        assert(beginCalls == 1 && drawCalls == 0 && flushCalls == 0);
        finishBootDisplay();
        msgBox("TEST");
        showFactoryResetMessage();
        serviceDisplay();
        assert(drawCalls == 0 && flushCalls == 0);
#endif
    } else if (scenario == "wrong_wire") {
        wrongWire = true;
        initBootDisplay(0);
        assert(beginCalls == 0 && !oledInitialized());
        wrongWire = false;
        serviceDisplay();
        msgBox("TEST");
        assert(drawCalls == 0 && flushCalls == 0);
    } else if (scenario == "restore_boot") {
        config.disp_flip = true;
        allowLease = false;
        initBootDisplay(0);
        assert(!oledInitialized() && beginCalls == 0);
        assert(!restoreOled() && probes == 0);
        allowLease = true;
        bindingPresent = false;
        assert(!restoreOled() && probes == 0 && beginCalls == 0);
        bindingPresent = true;
        wrongWire = true;
        assert(!restoreOled() && probes == 0 && beginCalls == 0);
        wrongWire = false;
        probeResult = 2;
        assert(!restoreOled() && probes == 1 && beginCalls == 0);
        msgBox("unavailable");
        assert(drawCalls == 0 && flushCalls == 0);
        probeResult = 5;
        assert(!restoreOled() && probes == 2 && beginCalls == 0);
        // Another sleep before a successful init must retain the requested flip.
        invalidateOledPower();
        probeResult = 0;
#ifndef SH1106
        beginSuccess = false;
        assert(!restoreOled() && probes == 3 && beginCalls == 1 && !oledInitialized());
        beginSuccess = true;
#endif
        const int previousBegins = beginCalls;
        assert(restoreOled() && oledInitialized() && beginCalls == previousBegins + 1);
        assert(display.getRotation() == 2 && flushCalls == 0);
        const int before = acquisitions;
        allowLease = false;
        assert(restoreOled() && acquisitions == before);
    } else if (scenario == "restore_rail") {
        config.disp_flip = true;
        initBootDisplay(0);
        finishBootDisplay();
        assert(display.getRotation() == 2 && oledInitialized());
        display.setRotation(0);
        invalidateOledPower();
        invalidateOledPower();
        assert(!oledInitialized());
        const int before = acquisitions;
        const int previousDraws = drawCalls;
        const int previousFlushes = flushCalls;
        msgBox("unavailable");
        showFactoryResetMessage();
        serviceDisplay();
        assert(!flushDisplay() && !sendOledCommand(0xE4));
        assert(acquisitions == before && drawCalls == previousDraws && flushCalls == previousFlushes);
        probeResult = 2;
        assert(!restoreOled() && probes == 1 && beginCalls == 1);
        probeResult = 0;
        assert(restoreOled() && probes == 2 && beginCalls == 2);
        assert(display.getRotation() == 0 && flushCalls == previousFlushes);
        assert(restoreOled() && probes == 2 && beginCalls == 2);
    } else if (scenario == "page_retry") {
        boot();
        allowLease = false;
        run(1000);
        assert(flushCalls == 1);
        allowLease = true;
        assert(untilDrawn() <= 110 && flushCalls == 2);
        // A valid lease for a different Wire controller cannot authorize this driver.
        wrongWire = true;
        assert(!sendOledCommand(0xE4) && !flushDisplay());
        assert(commandCalls == 0 && flushCalls == 2);
    } else if (scenario == "system_page") {
        boot();
        curTab = 4;
        serviceDisplay();
        assert(flushCalls == 2);
        // Longer than millis() and a month last.
        assert(std::find(printed.begin(), printed.end(), "50D 3:4:5") != printed.end());
#ifndef SSD1306_72x40
        assert(pmuReads == 1);
        assert(std::find(printed.begin(), printed.end(), "4.00V(75%)") != printed.end());
        printed.clear();
        deniedAt = acquisitions + 1;
        selectDisplayPage();
        serviceDisplay();
        assert(pmuReads == 1 && flushCalls == 3);
        assert(std::find(printed.begin(), printed.end(), "--") != printed.end());
        // A format holds the file system: nobody asks it for its room.
        const auto format = fw::storage::FlashClaim::take();
        const unsigned asked = LITTLEFS.asked;
        assert(asked > 0 && std::find(printed.begin(), printed.end(), "1.0/2.0KB") != printed.end());
        printed.clear();
        selectDisplayPage();
        serviceDisplay();
        assert(LITTLEFS.asked == asked && std::find(printed.begin(), printed.end(), "--") != printed.end());
#else
        assert(pmuReads == 0);
#endif
    } else if (scenario == "popups") {
        // A page every second, two popups after each other, and the page for the rest of its time.
        boot();
        assert(untilDrawn() == 10);
        run(10000);
        assert(flushCalls == 12);
        queued.push_back({"RX1"});
        txQueued.push_back({});
        assert(untilDrawn() <= 20 && queued.empty() && txQueued.size() == 1 && commandCalls == 1);
        const unsigned long shown = clockMs;
        assert(untilDrawn() >= 2990 && clockMs - shown <= 3020 && txQueued.empty());
        assert(untilDrawn() >= 2990 && flushCalls == 15);
        toDark();
        // On a dark panel nothing but the popup.
        const int before = flushCalls;
        queued.push_back({"RX2"});
        run(100000);
        assert(queued.empty() && flushCalls == before + 2);
        txQueued.push_back({});
        run(100000);
        assert(txQueued.empty() && flushCalls == before + 4);
        // A popup time of 0 is one second.
        config.dispDelay = 0;
        queued.push_back({"RX4"});
        untilDrawn();
        assert(untilDrawn() == 1000 && flushCalls == before + 6);
        config.dispDelay = 3;
        // A message to this station shows the page as well.
        queued.push_back({"RX3", true});
        run(20000);
        assert(queued.empty() && flushCalls > before + 8);
        toDark();
    } else if (scenario == "popup_denied") {
        boot();
        serviceDisplay();
        toDark();
        const int before = flushCalls;
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        allowLease = false;
        run(1000);
        assert(queued.size() == 2 && !commandCalls);
        allowLease = true;
        deniedAt = acquisitions + 2; // Command runs, flush is refused.
        while (!commandCalls)
            run(10);
        assert(queued.size() == 2 && flushCalls == before);
        assert(untilDrawn() <= 110 && queued.size() == 1 && commandCalls == 2);
        assert(untilDrawn() >= 2980 && queued.empty() && commandCalls == 3);
        // The same for a sent one, and for the black panel after it.
        txQueued.push_back({});
        run(2000);
        allowLease = false;
        run(5000);
        assert(txQueued.size() == 1 && flushCalls == before + 2);
        allowLease = true;
        run(210);
        assert(txQueued.empty());
        run(1000);
        const int shown = flushCalls;
        allowLease = false;
        run(5000);
        assert(flushCalls == shown);
        allowLease = true;
        assert(untilDrawn() <= 110);
        toDark();
        assert(flushCalls == shown + 1);
    } else if (scenario == "popup_skipped") {
        // Packets without a popup neither hold back the next one nor wake the panel.
        boot();
        serviceDisplay();
        toDark();
        const int before = flushCalls;
        txDisp skipped = {};
        strcpy(skipped.name, "SKIP");
        txQueued.push_back(skipped);
        queued.push_back({"SKIP"});
        queued.push_back({"SKIP", true});
        run(100);
        assert(queued.empty() && txQueued.empty() && flushCalls == before);
        queued.push_back({"SKIP"});
        queued.push_back({"RX1"});
        assert(untilDrawn() <= 30 && queued.empty());
        toDark();
        assert(flushCalls == before + 2);
    } else if (scenario == "button") {
        boot();
        serviceDisplay();
        assert(pressDisplayButton());
        serviceDisplay();
        assert(flushCalls == 3);
        run(3000);
        // It ends a popup, also when the bus is busy. What waits is dropped, but a message to us
        // comes when the page was there long enough to be read.
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        queued.push_back({"RX3", true});
        txQueued.push_back({});
        flushCalls = 3;
        run(100);
        assert(queued.size() == 2 && flushCalls == 4);
        assert(!pressDisplayButton());
        allowLease = false;
        run(100);
        allowLease = true;
        assert(untilDrawn() <= 110 && queued.size() == 1 && txQueued.empty() && flushCalls == 5);
        run(2980);
        assert(queued.size() == 1);
        run(30);
        assert(queued.empty());
        toDark();
        // On a dark panel it shows the page for the full time.
        const int before = flushCalls;
        assert(!pressDisplayButton());
        curTab = 1;
        run(59000);
        assert(flushCalls == before + 6);
        toDark();
        assert(flushCalls == before + 7);
        // Without a panel it always means the next page.
        config.oled_enable = false;
        serviceDisplay();
        assert(pressDisplayButton() && pressDisplayButton());
        config.oled_enable = true;
        invalidateOledPower();
        assert(pressDisplayButton());
        fwPowerSaving = true;
        assert(!pressDisplayButton());
    } else if (scenario == "box") {
        // It goes away again, also from a dark panel.
        boot();
        serviceDisplay();
        toDark();
        const int before = flushCalls;
        msgBox("TEST");
        run(2900);
        assert(flushCalls == before + 1);
        toDark();
        assert(flushCalls == before + 2);
        allowLease = false;
        msgBox("TEST");
        allowLease = true;
        toDark();
        assert(flushCalls == before + 2);
    } else if (scenario == "rest") {
        boot();
        serviceDisplay();
        queued.push_back({"RX1"});
        fwPowerSaving = true;
        const int before = flushCalls;
        run(100000);
        assert(flushCalls == before + 1 && queued.size() == 1 && !display.panelOn);
        msgBox("TEST"); // The button works, but shows nothing here.
        assert(flushCalls == before + 1 && !display.panelOn);
        // No power for the panel, as long as the rest lasts.
        invalidateOledPower();
        run(1000);
        assert(flushCalls == before + 1);
        assert(restoreOled());
        fwPowerSaving = false;
        assert(untilDrawn() == 20 && queued.empty() && display.panelOn);
        // The panel lost its power within one pass: the popup is over, the page is back.
        invalidateOledPower();
        assert(restoreOled());
        assert(untilDrawn() == 10 && untilDrawn() >= 990);
        toDark();
        const int dark = flushCalls;
        invalidateOledPower();
        assert(restoreOled());
        toDark();
        assert(flushCalls == dark + 1);
    } else if (scenario == "darken") {
        // The way into a sleep. It may end at once, without a pass in between, as mode B does.
        boot();
        serviceDisplay();
        for (const bool insecure : {false, true}) {
            config.message_commands = insecure ? fw::CommandMode::Insecure : fw::CommandMode::Off;
            pressDisplayButton();
            run(20000);
            const int shown = flushCalls, drawnMarks = marks;
            darkenDisplay();
            assert(flushCalls == shown + 1 && display.panelOn == insecure && marks == drawnMarks + insecure);
            darkenDisplay();
            assert(flushCalls == shown + 1);
            serviceDisplay();
            assert(flushCalls == shown + 2 && display.panelOn); // The page of before, for the time that it had left.
            run(35000);
            assert(display.panelOn);
            toDark();
            // A dark one stays dark. A shutdown takes the mark away, too, also out of a rest.
            darkenDisplay();
            run(1000);
            assert(display.panelOn == insecure);
            fwPowerSaving = true;
            run(1000);
            assert(display.panelOn == insecure);
            darkenDisplay(true);
            assert(!display.panelOn);
            fwPowerSaving = false;
            toDark();
        }
        // The black picture was refused a moment ago, or only now and then: there is no later pass.
        for (const bool before : {true, false}) {
            pressDisplayButton();
            serviceDisplay();
            assert(display.panelOn);
            config.message_commands = fw::CommandMode::Off;
            fwPowerSaving = before;
            allowLease = !before;
            if (before)
                serviceDisplay();
            allowLease = true;
            clockMs += 20;
            deniedAt = acquisitions + (before ? 2 : 1);
            darkenDisplay(true);
            assert(!display.panelOn);
            fwPowerSaving = false;
        }
        config.message_commands = fw::CommandMode::Insecure;
        pressDisplayButton();
        run(1000);
        // A busy bus holds nobody up.
        allowLease = false;
        const unsigned long before = clockMs;
        darkenDisplay();
        assert(clockMs == before && display.panelOn);
        allowLease = true;
        invalidateOledPower();
        darkenDisplay(true);
        assert(!oledInitialized());
    } else if (scenario == "switched_by_owner") {
        // The setting switches the panel off in every mode, and nothing switches it on again.
        boot();
        for (const auto mode : {fw::CommandMode::Off, fw::CommandMode::Insecure}) {
            config.message_commands = mode;
            curTab = 1;
            pressDisplayButton();
            run(1000);
            assert(display.panelOn);
            config.oled_enable = false;
            allowLease = false;
            run(1000);
            allowLease = true;
            run(200);
            assert(!display.panelOn);
            const int dark = flushCalls;
            msgBox("TEST");
            queued.push_back({"RX1", true});
            assert(pressDisplayButton());
            selectDisplayPage();
            run(100000);
            assert(flushCalls == dark && !display.panelOn);
            // A sleep and a change of the mode change nothing.
            darkenDisplay();
            fwPowerSaving = true;
            run(1000);
            fwPowerSaving = false;
            config.message_commands = fw::CommandMode::Insecure;
            run(100000);
            assert(!display.panelOn);
            queued.clear();
            config.oled_enable = true;
            run(20);
            assert(display.panelOn);
            run(59000);
            assert(flushCalls > dark + 5);
            toDark();
        }
        // From a dark panel the page comes as well.
        config.message_commands = fw::CommandMode::Off;
        toDark();
        config.oled_enable = false;
        run(1000);
        config.oled_enable = true;
        run(20);
        assert(display.panelOn);
    } else if (scenario == "switched_off") {
        // Whatever is drawn switches the panel on again.
        boot();
        serviceDisplay();
        assert(display.panelOn);
        toDark();
        // A failed wake keeps the popup queued until the panel acknowledges it.
        for (const bool sent : {false, true}) {
            const int before = switchOrders;
            probeResult = 2;
            if (sent)
                txQueued.push_back({});
            else
                queued.push_back({"RX1"});
            serviceDisplay();
            assert(switchOrders == before + 1 && !display.panelOn && !leased);
            assert(sent ? txQueued.size() == 1 : queued.size() == 1);
            probeResult = 0;
            assert(untilDrawn() <= 120 && display.panelOn && !leased);
            assert(switchOrders == before + 2 && queued.empty() && txQueued.empty());
            toDark();
        }
        queued.push_back({"RX1"});
        untilDrawn();
        assert(display.panelOn);
        toDark();
        msgBox("TEST");
        assert(display.panelOn);
        toDark();
        pressDisplayButton();
        curTab = 1;
        serviceDisplay();
        assert(display.panelOn);
        // The panel does not answer to the order: it comes with the next picture again.
        toDark();
        probeResult = 2;
        pressDisplayButton();
        run(2000);
        assert(!display.panelOn);
        probeResult = 0;
        untilDrawn();
        assert(display.panelOn);
        const int sent = switchOrders;
        run(20000);
        assert(switchOrders == sent);
        // The order of the setup is lost: the first picture brings it again.
        invalidateOledPower();
        assert(restoreOled());
        display.panelOn = false;
        untilDrawn();
        assert(display.panelOn);
        toDark();
        pressDisplayButton();
        serviceDisplay();
        // The bus is busy between the black picture and the switch: both again.
        run(59000);
        for (const int page = flushCalls; flushCalls == page; clockMs += 10) {
            deniedAt = acquisitions + 2;
            serviceDisplay();
        }
        assert(display.panelOn && deniedAt == acquisitions);
        toDark();
        // The same, but the settings get a longer time before the second try.
        pressDisplayButton();
        run(59000);
        for (const int page = flushCalls; flushCalls == page; clockMs += 10) {
            deniedAt = acquisitions + 2;
            serviceDisplay();
        }
        assert(display.panelOn && deniedAt == acquisitions);
        config.oled_timeout = 120;
        assert(untilDrawn() == 10 && display.panelOn);
        config.oled_timeout = 60;
        toDark();
        // The warning comes and goes while it is dark, also with a busy bus.
        for (int i = 0; i < 2; ++i) {
            const int before = flushCalls, shown = marks;
            config.message_commands = fw::CommandMode::Insecure;
            allowLease = false;
            run(1000);
            assert(!display.panelOn && flushCalls == before);
            allowLease = true;
            run(200);
            assert(display.panelOn && flushCalls == before + 1 && marks > shown);
            toDark();
            config.message_commands = i ? fw::CommandMode::Off : fw::CommandMode::Signed;
            run(200);
            assert(!display.panelOn);
            toDark();
        }
        // On a page the mark is there at once.
        pressDisplayButton();
        curTab = 1;
        serviceDisplay();
        const int shown = marks;
        config.message_commands = fw::CommandMode::Insecure;
        serviceDisplay();
        assert(marks == shown + 1);
    } else if (scenario == "insecure") {
        // Every picture has the mark: pages, popups, a box, and the blank display that saves the panel.
        config.message_commands = fw::CommandMode::Insecure;
        initBootDisplay(0);
        const unsigned long before = millis();
        printed.clear();
        finishBootDisplay();
        assert(millis() - before == 5000 && flushCalls == 6 && marks == flushCalls); // The text of the warning first.
        curTab = 4;
        serviceDisplay();
        queued.push_back({"RX1"});
        run(4000);
        assert(flushCalls == 9); // The page, the popup and the page again.
        msgBox("TEST");
        toDark();
        assert(marks == flushCalls);
        // Not again after each deep sleep, but the mark stays.
        resetReason = ESP_RST_DEEPSLEEP;
        const unsigned long woken = millis();
        finishBootDisplay();
        assert(millis() == woken && marks == flushCalls);
        for (const auto mode : {fw::CommandMode::Off, fw::CommandMode::Signed}) {
            config.message_commands = mode;
            resetReason = 1;
            const int shown = marks;
            finishBootDisplay();
            msgBox("TEST");
            assert(millis() == woken && marks == shown);
        }
    }
#else
    allowLease = false;
    initBootDisplay(0);
    finishBootDisplay();
    assert(beginCalls == 1 && flushCalls == 5);
    serviceDisplay();
    queued.push_back({"RX1"});
    txQueued.push_back({});
    assert(untilDrawn() == 10 && queued.empty());
    assert(untilDrawn() >= 2990 && txQueued.empty() && flushCalls == 8);
    toDark();
    // A popup raises the light, and a new brightness counts at once, but not on a dark panel.
    for (const uint8_t brightness : {40, 200}) {
        config.disp_brightness = brightness;
        run(1000);
        assert(backlight == 0);
        queued.push_back({"RX1"});
        untilDrawn();
        assert(backlight == brightness);
        const int drawn = flushCalls;
        config.disp_brightness = brightness / 2;
        serviceDisplay();
        assert(backlight == brightness / 2 && flushCalls == drawn);
        toDark();
    }
    flushCalls = 8;
    assert(acquisitions == 0 && commandCalls == 0);
    allowLease = true;
    curTab = 4;
    selectDisplayPage();
    serviceDisplay();
    assert(pmuReads == 1 && flushCalls == 9);
    assert(std::find(printed.begin(), printed.end(), "3.91V(75%)") != printed.end());
    // Dark is the light behind the panel. A page raises it again as a popup does.
    assert(backlight == config.disp_brightness);
    toDark();
    curTab = 0;
    assert(!pressDisplayButton());
    serviceDisplay();
    assert(backlight == config.disp_brightness);
    toDark();
    assert(!marks);
    config.message_commands = fw::CommandMode::Insecure;
    const int before = flushCalls;
    finishBootDisplay();
    msgBox("TEST");
    selectDisplayPage();
    serviceDisplay();
    assert(marks == flushCalls - before - 1); // The last clearing of the start does not go through flushDisplay().
    toDark();
    config.message_commands = fw::CommandMode::Off;
    toDark();
    config.message_commands = fw::CommandMode::Insecure;
    const int shown = marks;
    toDark();
    assert(marks == shown + 1);
    darkenDisplay();
    assert(backlight == 5);
    darkenDisplay(true);
    assert(backlight == 0);
    pressDisplayButton();
    serviceDisplay();
    assert(backlight == config.disp_brightness);
    // The light of the mark goes with the supply, and comes with it.
    fwPowerSaving = true;
    darkenDisplay();
    assert(backlight == 5);
    invalidateTftPower();
    run(1000);
    assert(backlight == 0);
    fwPowerSaving = false;
    toDark();
    assert(backlight == 5);
    // A sleep that cuts its supply: it is set up again when it has something to show, which
    // takes a second, and not while the supply is off.
    int setups = beginCalls;
    config.message_commands = fw::CommandMode::Off;
    pressDisplayButton();
    run(1000);
    fwPowerSaving = true;
    darkenDisplay();
    invalidateTftPower();
    const int cut = flushCalls;
    config.message_commands = fw::CommandMode::Insecure;
    run(1000);
    config.message_commands = fw::CommandMode::Off;
    run(1000);
    assert(beginCalls == setups && flushCalls == cut && backlight == 0);
    fwPowerSaving = false;
    serviceDisplay();
    assert(beginCalls == ++setups && flushCalls == cut + 1 && backlight == config.disp_brightness);
    toDark();
    for (int i = 0; i < 2; ++i) {
        fwPowerSaving = true;
        darkenDisplay();
        invalidateTftPower();
        const int dark = flushCalls;
        run(1000);
        fwPowerSaving = false;
        run(1000);
        assert(beginCalls == setups && flushCalls == dark && backlight == 0);
        if (i)
            config.message_commands = fw::CommandMode::Insecure;
        else
            queued.push_back({"RX1"});
        run(1000);
        assert(beginCalls == ++setups && flushCalls == dark + 1 && backlight == (i ? 5 : config.disp_brightness));
        toDark();
    }
    config.oled_enable = false;
    serviceDisplay();
    assert(backlight == 0);
    // One that was disabled at the start was never set up, so it is left alone.
    finishBootDisplay();
    config.oled_enable = true;
    const int unprepared = flushCalls;
    run(1000);
    darkenDisplay();
    assert(flushCalls == unprepared && backlight == 0);
#endif
    assert(!leased && unauthorized == 0);
    printf("PASS %s\n", scenario.c_str());
}
