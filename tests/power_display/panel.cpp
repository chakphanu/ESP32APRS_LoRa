#include "main.h"
#include "board/i2c.h"
#include "display/driver.h"
#include "display/fonts.h"
#include "display/queue_internal.h"
#include "display/ui.h"
#include "panel.h"

extern uint32_t now; // The clock of the power test.
bool leased = false, beginSuccess = true, framebuffer = false;
int marks, beginCalls, flushCalls, commandCalls, drawCalls, unauthorized;
std::vector<std::string> printed;
MockEsp ESP;
time_t systemUptime = 0;
Configuration config;
const GFXfont FreeSansBold9pt7b{}, FreeSerifItalic9pt7b{}, Seven_Segment24pt7b{};
const uint8_t LOGO[] = {0};
TwoWire Wire;
#ifdef OLED
Adafruit_SSD1306 display;
#else
GFXBuffer_t display;
SPIClass TFT_SPI;
#endif

static bool supplied = true;
static int setUps = 0;    // Of the panel, when it lost its supply.
static bool drawn = false; // Since the panel lost its supply.
static char picture = 0;

unsigned long millis() { return now; }
void delay(unsigned long ms) { assert(!leased); now += ms; }
void LED_Status(int, int, int) {}
int esp_reset_reason() { return ESP_RST_DEEPSLEEP; }
fw::bus::I2cDevice fw::board::displayDevice(int address) { return {address}; }
fw::bus::I2cVendorLease::I2cVendorLease(I2cDevice device, uint32_t) : granted(true), address_(device.address)
{
    assert(!leased && supplied); // The panel feeds the pull-ups of its bus.
    leased = true;
}
fw::bus::I2cVendorLease::~I2cVendorLease() { leased = false; }
TwoWire *fw::bus::I2cVendorLease::wire() const { return &Wire; }
void TwoWire::beginTransmission(uint8_t) {}
size_t TwoWire::write(uint8_t) { return 1; }
uint8_t TwoWire::endTransmission(bool)
{
#ifdef OLED
    display.panelOn = true; // Also after a probe, which only begin() follows here.
#endif
    return 0;
}

uint32_t peekDisplayPacket(DisplayPacket &) { return 0; }
void removeDisplayPacket(uint32_t) {}
uint32_t peekTxDisplayPacket(txDisp &) { return 0; }
void removeTxDisplayPacket(uint32_t) {}
void dropDisplayPackets() {}
PopupResult dispWindow(const char *) { return PopupResult::Skipped; }
PopupResult dispTxWindow(txDisp) { return PopupResult::Skipped; }

static bool drawPage()
{
    display.clearDisplay();
    if (!flushDisplay())
        return false;
    picture = 'P';
    drawn = true;
    return true;
}
bool gpsDisp() { return drawPage(); }
bool radioDisp() { return drawPage(); }
bool statisticsDisp() { return drawPage(); }
bool pkgLastDisp() { return drawPage(); }
bool pkgCountDisp() { return drawPage(); }
bool sensorDisp() { return drawPage(); }
bool wifiDisp() { return drawPage(); }
bool systemDisp() { return drawPage(); }

void startPanel()
{
    initBootDisplay(ESP_RST_DEEPSLEEP);
    finishBootDisplay();
}
void panelPass() { serviceDisplay(); }
void panelSupplyLost()
{
    supplied = drawn = false;
    setUps = beginCalls;
#ifdef OLED
    display.panelOn = false;
    invalidateOledPower();
#else
    invalidateTftPower();
#endif
}
void panelSupplyBack()
{
    supplied = true;
#ifdef OLED
    if (!oledInitialized())
        assert(restoreOled());
#endif
}
void showPanelBox(const char *text)
{
    const int before = flushCalls;
    msgBox(text);
    if (flushCalls != before)
        picture = 'x';
}
char panelShows()
{
#ifdef OLED
    const bool lit = display.panelOn;
#else
    const bool lit = backlight > 0;
#endif
    if (!lit)
        return 0;
    return supplied && (drawn || !setUps) && (setUps == 0 || beginCalls > setUps) ? picture : '?';
}
