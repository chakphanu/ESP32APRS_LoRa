#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace fw {

// Which AT commands of APRS messages this device runs. Only the web page changes
// it, after a login. Insecure means without knowing who sent them, so the device
// warns about it all the time. See docs/firmware/signed-at.md.
enum class CommandMode : uint8_t { Off, Signed, Insecure };

// As the settings file and the web page have them.
constexpr const char *commandModeWords[] = {"off", "signed", "insecure"};
static_assert(sizeof(commandModeWords) / sizeof(*commandModeWords) == static_cast<unsigned>(CommandMode::Insecure) + 1);

constexpr const char *wordOf(CommandMode mode) { return commandModeWords[static_cast<unsigned>(mode)]; }

// False for any other word. The mode is Off then.
inline bool readCommandMode(const char *word, CommandMode &out)
{
    for (const CommandMode mode : {CommandMode::Off, CommandMode::Signed, CommandMode::Insecure})
        if (!strcmp(word, wordOf(mode)))
        {
            out = mode;
            return true;
        }
    out = CommandMode::Off;
    return false;
}

} // namespace fw
