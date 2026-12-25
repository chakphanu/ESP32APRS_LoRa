#pragma once
#include <cassert>
extern bool coreLocked;
#define LOCK_TCPIP_CORE() (assert(!coreLocked), coreLocked = true)
#define UNLOCK_TCPIP_CORE() (assert(coreLocked), coreLocked = false)
