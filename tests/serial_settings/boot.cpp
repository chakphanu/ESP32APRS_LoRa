#include "config/serial_settings.h"
#include "config.h"

Configuration config;
void defaultConfig();

#include "reserve.inc"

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
    assert(!config.uart2_enable);
    const auto snapshot = serialSettings();
    assert(snapshot.pppUart == 2);
    assert(!snapshot.uart[2].enabled);
    assert(snapshot.uart[2].baud == 9600 && snapshot.uart[2].rx == 38);
}

static void boot(int BootReason)
{
    // These calls come from the real setup() in the same order.
#include "boot.inc"
}

int main()
{
    // Loaded defaults enable UART2 before PPP reserves it.
    defaultConfig();
    assert(config.ppp_enable && config.uart2_enable);
    boot(0);

    assert(!keysForgotten);

    // The loaded configuration already reserves UART2 for PPP. A pressed
    // reset button restores the actual board defaults (UART2 enabled).
    assert(!config.uart2_enable);
    buttonPressed = true;
    boot(0);
    assert(!buttonPressed);
    assert(keysForgotten == 1); // The next owner does not take commands of this one.
    puts("NAWS4 factory reset and PPP UART2 reservation passed");
}
