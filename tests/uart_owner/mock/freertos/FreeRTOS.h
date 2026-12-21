#pragma once
#include <cassert>
#include <mutex>
struct portMUX_TYPE { std::mutex mutex; };
#define portMUX_INITIALIZER_UNLOCKED {}
extern thread_local bool locked;
inline void portENTER_CRITICAL(portMUX_TYPE *mux) { assert(!locked); mux->mutex.lock(); locked = true; }
inline void portEXIT_CRITICAL(portMUX_TYPE *mux) { assert(locked); locked = false; mux->mutex.unlock(); }
