#pragma once

#include "config.h"
#include <cstring>

namespace fw::settings {

constexpr char factoryPassword[] = "admin";

// Everybody knows this password, so whoever logs in with it is a stranger. An
// empty one is not better. The caller holds the settings or reads one value.
inline bool strangersCanLogIn()
{
    return !config.http_password[0] || !strcmp(config.http_password, factoryPassword);
}

} // namespace fw::settings
