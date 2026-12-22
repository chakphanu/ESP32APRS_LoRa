#include "config/serial_settings.h"
#include "config.h"
#include <memory>

Configuration config;
void defaultConfig();

constexpr int ESP_RST_DEEPSLEEP = 8;
constexpr int BOOT_PIN = 0;
constexpr int INPUT_PULLUP = 2;
constexpr int LOW = 0;
static bool buttonPressed = false;

void pinMode(int, int) {}
int digitalRead(int)
{
    const bool pressed = buttonPressed;
    buttonPressed = false;
    return pressed ? LOW : 1;
}
void delay(unsigned) {}
void LED_Status(int, int, int) {}
void log_d(const char *) {}
void log_e(const char *) {}
static unsigned keysForgotten = 0;
namespace fw::signed_at {
bool forgetKey()
{
    ++keysForgotten;
    return true;
}
} // namespace fw::signed_at

#include "factory_reset.inc"

void initUarts()
{
    using fw::settings::serialSettings;
    assert(config.ppp_enable);
    assert(config.ppp_serial == 2);
    const auto snapshot = serialSettings();
    assert(snapshot.pppUart == 2);
    assert(snapshot.uart[2].baud == 9600 && snapshot.uart[2].rx == 38);
}

static void boot(int BootReason)
{
    // These calls come from the real setup() in the same order.
#include "boot.inc"
}

int main()
{
    // The defaults switch on UART2 and the modem on it. The bus owner gives the port to
    // the modem, and the start of the device leaves the settings as they are: a trial of
    // signed commands compares them with the saved ones.
    defaultConfig();
    assert(config.ppp_enable && config.uart2_enable);
    const auto loaded = std::make_unique<Configuration>(config);
    boot(0);
    assert(!memcmp(static_cast<void *>(&config), static_cast<void *>(loaded.get()), sizeof(config)));

    assert(!keysForgotten);

    // A pressed reset button restores the board defaults.
    config.uart2_enable = false;
    buttonPressed = true;
    boot(0);
    assert(!buttonPressed && config.uart2_enable);
    assert(keysForgotten == 1); // The next owner does not take commands of this one.
    puts("NAWS4 factory reset and start with PPP on UART2 passed");
}
