#include "config.h"
#include "app/memory_ledger.h"

// The settings the firmware runs with.
Configuration config;
[[maybe_unused]] static const bool noted = (fw::memory::noteMemory("Settings", fw::memory::Kind::Fixed, sizeof(config)), true);
