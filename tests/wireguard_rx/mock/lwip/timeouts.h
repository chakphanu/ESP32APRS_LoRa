#pragma once
#include "lwip/arch.h"
void sys_timeout(u32_t ms, void (*handler)(void *), void *arg);
void sys_untimeout(void (*handler)(void *), void *arg);
