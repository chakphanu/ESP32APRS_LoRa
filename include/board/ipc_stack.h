#pragma once

#include <cstdint>

// The least stack of an IPC task on a chip with two cores, see src/board/ipc_stack.cpp.
inline constexpr uint32_t ipcStackBytes = 2048;
