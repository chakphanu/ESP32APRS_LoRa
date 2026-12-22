#include "main.h"
#include "board/i2c.h"
#include "display/driver.h"
#include "display/queue_internal.h"
#include "display/ui.h"
#include "display/fonts.h"
#include "board/pmu_bus.h"
#include <LITTLEFS.h>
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
time_t systemUptime = 0;
std::vector<std::string> printed;
int pmuReads = 0;
int deniedAt = 0;
bool wrongWire = false;
bool bindingPresent = true;
uint8_t probeResult = 0;
int probes = 0;
bool probeActive = false;

TwoWire Wire, otherWire;
int timeHalfSec = 0;
unsigned long timeSec = 0;
long oledSleepTimeout = 0;
bool showDisp = false;
uint8_t curTab = 0;
Configuration config;
const GFXfont FreeSansBold9pt7b{}, FreeSerifItalic9pt7b{}, Seven_Segment24pt7b{};
const uint8_t LOGO[] = {0};
#ifdef SH1106
Adafruit_SH1106 display;
#elif defined(OLED)
Adafruit_SSD1306 display;
#else
GFXBuffer_t display;
SPIClass TFT_SPI;
#endif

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
}
uint8_t TwoWire::endTransmission(bool stop) {
    assert(leased && this == &Wire && probeActive && stop);
    probeActive = false;
    ++probes;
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
namespace fw::settings { void service() { assert(!leased); } }

std::deque<DisplayPacket> queued;
std::deque<txDisp> txQueued;
bool hasRxDisplayPacket() { return !queued.empty(); }
bool peekDisplayPacket(DisplayPacket &packet) {
    assert(!leased);
    if (queued.empty()) return false;
    packet = queued.front();
    return true;
}
bool receiveDisplayPacket(DisplayPacket &packet) {
    assert(!leased);
    if (!peekDisplayPacket(packet)) return false;
    queued.pop_front();
    return true;
}
bool hasTxDisplayPacket() { return !txQueued.empty(); }
bool peekTxDisplayPacket(txDisp &packet) {
    assert(!leased);
    if (txQueued.empty()) return false;
    packet = txQueued.front();
    return true;
}
bool receiveTxDisplayPacket(txDisp &packet) {
    if (!peekTxDisplayPacket(packet)) return false;
    txQueued.pop_front();
    return true;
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
    const auto deadline = millis() + config.dispDelay * 1000;
    display.clearDisplay();
    if (!flushDisplay()) return PopupResult::Deferred;
    timeHalfSec = deadline;
    return PopupResult::Rendered;
}
bool gpsDisp() { display.clearDisplay(); return flushDisplay(); }
bool radioDisp() { return gpsDisp(); }

bool statisticsDisp() { return gpsDisp(); }
bool pkgLastDisp() { return gpsDisp(); }
bool pkgCountDisp() { return gpsDisp(); }
bool sensorDisp() { return gpsDisp(); }
bool wifiDisp() { return gpsDisp(); }

int main(int argc, char **argv) {
    assert(argc == 2);
    std::string scenario = argv[1];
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
        assert(showDisp);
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
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        allowLease = false;
        serviceDisplay();
        assert(showDisp && flushCalls == 1);
        allowLease = true;
        serviceDisplay();
        assert(!showDisp && flushCalls == 2);
        // A valid lease for a different Wire controller cannot authorize this driver.
        wrongWire = true;
        assert(!sendOledCommand(0xE4) && !flushDisplay());
        assert(commandCalls == 0 && flushCalls == 2);
    } else if (scenario == "system_page") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        curTab = 4;
        serviceDisplay();
        assert(flushCalls == 2 && !showDisp);
#ifndef SSD1306_72x40
        assert(pmuReads == 1);
        assert(std::find(printed.begin(), printed.end(), "4.00V(75%)") != printed.end());
        printed.clear();
        deniedAt = acquisitions + 1;
        showDisp = true;
        serviceDisplay();
        assert(pmuReads == 1 && flushCalls == 3);
        assert(std::find(printed.begin(), printed.end(), "--") != printed.end());
#else
        assert(pmuReads == 0);
#endif
    } else if (scenario == "popup_page") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        allowLease = false;
        serviceDisplay();
        assert(showDisp && flushCalls == 1);
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        allowLease = true;
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && commandCalls == 1 && flushCalls == 2);
        assert(showDisp && timeHalfSec == static_cast<int>(clockMs + 3000));
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && flushCalls == 2);
        clockMs += 3000;
        serviceDisplay();
        assert(queued.empty() && flushCalls == 3 && showDisp);
        clockMs += 10;
        serviceDisplay();
        assert(flushCalls == 3 && showDisp);
        clockMs += 3000;
        serviceDisplay();
        assert(flushCalls == 4 && !showDisp);
    } else if (scenario == "popup_restore") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        invalidateOledPower();
        assert(restoreOled() && showDisp && flushCalls == 1);
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        serviceDisplay();
        assert(queued.size() == 1 && commandCalls == 1 && flushCalls == 2);
        assert(showDisp && timeHalfSec == static_cast<int>(clockMs + 3000));
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && flushCalls == 2);
    } else if (scenario == "popup_denied") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        queued.push_back({"RX1"});
        allowLease = false;
        serviceDisplay();
        assert(queued.size() == 1 && showDisp && flushCalls == 1);
        const int deadline = timeHalfSec;
        allowLease = true;
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && flushCalls == 1 && timeHalfSec == deadline);
        clockMs += 3000;
        deniedAt = acquisitions + 2; // Command runs, flush is refused.
        serviceDisplay();
        assert(queued.size() == 1 && commandCalls == 1 && flushCalls == 1 && showDisp);
        const int flushDeadline = timeHalfSec;
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && flushCalls == 1 && timeHalfSec == flushDeadline);
        clockMs += 3000;
        serviceDisplay();
        assert(queued.empty() && commandCalls == 2 && flushCalls == 2 && showDisp);
    } else if (scenario == "popup_skipped") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        queued.push_back({"SKIP"});
        serviceDisplay();
        assert(queued.empty() && commandCalls == 0 && flushCalls == 2 && !showDisp);
    } else if (scenario == "popup_manual") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        serviceDisplay();
        assert(queued.size() == 1 && flushCalls == 2 && showDisp);
        clockMs += 10;
        requestDisplayPage();
        assert(timeHalfSec == static_cast<int>(clockMs));
        allowLease = false;
        serviceDisplay();
        assert(queued.size() == 1 && showDisp && flushCalls == 2);
        allowLease = true;
        clockMs += 10;
        serviceDisplay();
        assert(queued.size() == 1 && !showDisp && flushCalls == 3);
        clockMs += 10;
        serviceDisplay();
        assert(queued.empty() && flushCalls == 4);
    } else if (scenario == "popup_tx") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        txQueued.push_back({});
        serviceDisplay();
        assert(txQueued.empty() && flushCalls == 2 && showDisp);
        assert(timeHalfSec > static_cast<int>(clockMs));
        clockMs += 10;
        serviceDisplay();
        assert(flushCalls == 2 && showDisp);
        clockMs += 3000;
        serviceDisplay();
        assert(flushCalls == 3 && !showDisp);
        showDisp = true;
        txDisp skipped = {};
        strcpy(skipped.name, "SKIP");
        txQueued.push_back(skipped);
        serviceDisplay();
        assert(txQueued.empty() && flushCalls == 4 && !showDisp);
    } else if (scenario == "popup_filtered") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        showDisp = false;
        timeSec = millis() + 100000;
        // Packets without a popup do not hold back the next one.
        queued.push_back({"SKIP"});
        queued.push_back({"SKIP"});
        queued.push_back({"RX1"});
        const int flushed = flushCalls;
        for (int i = 0; i < 3; ++i) {
            clockMs += 10;
            serviceDisplay();
        }
        assert(queued.empty() && flushCalls == flushed + 1);
        assert(timeHalfSec == static_cast<int>(clockMs + 3000));
        // They do not keep the panel on either, nor wake it.
        clockMs += 4000;
        oledSleepTimeout = millis() + 5;
        const long sleepAt = oledSleepTimeout;
        queued.push_back({"SKIP"});
        serviceDisplay();
        assert(queued.empty() && oledSleepTimeout == sleepAt);
        clockMs += 10;
        serviceDisplay();
        assert(oledSleepTimeout == 0 && flushCalls == flushed + 2);
        queued.push_back({"SKIP"});
        serviceDisplay();
        clockMs += 100000;
        serviceDisplay();
        assert(queued.empty() && oledSleepTimeout == 0 && !showDisp && flushCalls == flushed + 2);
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
        clockMs += 4000;
        serviceDisplay();
        msgBox("TEST");
        assert(flushCalls == 9);
        clockMs += 4000;
        oledSleepTimeout = millis() - 1;
        timeSec = millis() + 1000;
        showDisp = false;
        serviceDisplay();
        assert(oledSleepTimeout == 0 && flushCalls == 10 && marks == flushCalls);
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
    } else if (scenario == "traffic") {
        initBootDisplay(ESP_RST_DEEPSLEEP);
        finishBootDisplay();
        showDisp = false;
        queued.push_back({"RX1"});
        queued.push_back({"RX2"});
        allowLease = false;
        serviceDisplay();
        assert(queued.size() == 2 && commandCalls == 0);
        assert(timeHalfSec == static_cast<int>(clockMs + 3000));
        assert(oledSleepTimeout == static_cast<long>(clockMs + 60000));
        serviceDisplay();
        assert(queued.size() == 2 && commandCalls == 0);
        allowLease = true;
        clockMs += 4000;
        // Command granted, frame transfer denied.
        deniedAt = acquisitions + 2;
        serviceDisplay();
        assert(queued.size() == 2 && commandCalls == 1 && flushCalls == 1);
        clockMs += 4000;
        serviceDisplay();
        assert(queued.size() == 1 && commandCalls == 2 && flushCalls == 2);
        clockMs += 4000;
        serviceDisplay();
        assert(queued.empty() && commandCalls == 3 && flushCalls == 3);
        txQueued.push_back({});
        allowLease = false;
        const int previousDeadline = timeHalfSec;
        serviceDisplay();
        assert(txQueued.size() == 1 && flushCalls == 3 && timeHalfSec == previousDeadline);
        allowLease = true;
        serviceDisplay();
        assert(txQueued.empty() && flushCalls == 4);
        clockMs += 4000;
        oledSleepTimeout = millis() - 1;
        timeSec = millis() + 1000;
        allowLease = false;
        serviceDisplay();
        assert(oledSleepTimeout > 0 && flushCalls == 4);
        allowLease = true;
        serviceDisplay();
        assert(oledSleepTimeout == 0 && flushCalls == 5);
    }
#else
    allowLease = false;
    initBootDisplay(0);
    finishBootDisplay();
    assert(beginCalls == 1 && flushCalls == 5);
    showDisp = false;
    queued.push_back({"RX1"});
    serviceDisplay();
    assert(queued.empty() && flushCalls == 6);
    txQueued.push_back({});
    clockMs += 4000;
    serviceDisplay();
    assert(txQueued.empty() && flushCalls == 7);
    assert(acquisitions == 0 && commandCalls == 0);
    allowLease = true;
    curTab = 4;
    requestDisplayPage();
    serviceDisplay();
    assert(pmuReads == 1 && flushCalls == 8);
    assert(std::find(printed.begin(), printed.end(), "3.91V(75%)") != printed.end());
    curTab = 0;
    clockMs += 10;
    showDisp = true;
    queued.push_back({"RX2"});
    queued.push_back({"RX3"});
    serviceDisplay();
    assert(queued.size() == 1 && flushCalls == 9 && showDisp);
    assert(timeHalfSec == static_cast<int>(clockMs + 3000));
    clockMs += 10;
    serviceDisplay();
    assert(queued.size() == 1 && flushCalls == 9);
    requestDisplayPage();
    serviceDisplay();
    assert(queued.size() == 1 && flushCalls == 10 && !showDisp);
    assert(!marks);
    config.message_commands = fw::CommandMode::Insecure;
    const int before = flushCalls;
    finishBootDisplay();
    msgBox("TEST");
    requestDisplayPage();
    serviceDisplay();
    assert(marks == flushCalls - before - 1); // The last clearing of the start does not go through flushDisplay().
#endif
    assert(!leased && unauthorized == 0);
    printf("PASS %s\n", scenario.c_str());
}
