#include "config/serial_settings.h"
#include "config.h"
#include "config_persistence.h"
#include "display/present.h"
#include <memory>

Configuration config;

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
void showFactoryResetMessage(); // This board has no display.
void log_d(const char *) {}
static unsigned errors = 0;
void log_e(const char *) { ++errors; }
static unsigned keysForgotten = 0;
namespace fw::signed_at {
bool forgetKey()
{
    ++keysForgotten;
    return true;
}
enum class Switched { Ok, NotSaved };
static bool saveWorks = true;
static std::unique_ptr<Configuration> flash; // What the last save has stored.
Switched setMode(CommandMode mode)
{
    config.message_commands = mode;
    if (saveWorks)
        flash = std::make_unique<Configuration>(config);
    return saveWorks ? Switched::Ok : Switched::NotSaved;
}
} // namespace fw::signed_at
static unsigned dropped = 0;
void fw::settings::dropOwedSave() { ++dropped; }

#include "factory_reset.inc"

void initUarts()
{
    using fw::settings::serialSettings;
    assert(config.ppp_enable);
    assert(config.ppp_serial == 2);
    const auto snapshot = serialSettings();
    assert(snapshot.externalUart == 2);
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
    defaultConfig(config);
    assert(config.ppp_enable && config.uart2_enable);
    const auto loaded = std::make_unique<Configuration>(config);
    boot(0);
    assert(!memcmp(static_cast<void *>(&config), static_cast<void *>(loaded.get()), sizeof(config)));

    assert(!keysForgotten && !dropped);

    // A pressed reset button restores the board defaults.
    config.uart2_enable = false;
    buttonPressed = true;
    boot(0);
    assert(!buttonPressed && config.uart2_enable);
    assert(dropped == 1); // No later save of a conversion may write them.
    assert(keysForgotten == 1); // The next owner does not take commands of this one.
    assert(!fw::signed_at::flash && !errors); // Only in RAM.

    // Off is stored, with the settings of before and not with the factory ones.
    for (const fw::CommandMode mode : {fw::CommandMode::Signed, fw::CommandMode::Insecure})
    {
        config.message_commands = mode;
        config.uart2_enable = false;
        buttonPressed = true;
        boot(0);
        assert(config.message_commands == fw::CommandMode::Off && config.uart2_enable && !errors);
        const auto stored = std::move(fw::signed_at::flash);
        assert(stored && stored->message_commands == fw::CommandMode::Off && !stored->uart2_enable);
    }
    fw::signed_at::saveWorks = false;
    config.message_commands = fw::CommandMode::Insecure;
    buttonPressed = true;
    boot(0);
    assert(config.message_commands == fw::CommandMode::Off && errors == 1);
    puts("NAWS4 factory reset and start with PPP on UART2 passed");
}
