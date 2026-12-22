#pragma once

#ifndef BOOT_PIN
#ifdef __XTENSA__
#define BOOT_PIN 0
#else
#define BOOT_PIN 9
#endif
#endif
