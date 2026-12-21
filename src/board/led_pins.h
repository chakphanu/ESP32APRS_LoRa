#pragma once

#ifdef HELTEC_V3_GPS
#define LED_TX 35
#elif defined(TTGO_LORA32_V21)
#define LED_TX 25
#elif defined(HELTEC_HTIT_TRACKER)
#define LED_TX 18
#elif defined(TTGO_LORA32_V21)
#define LED_TX 25
#elif defined(HELTEC_HTIT_TRACKER)
#define LED_TX 18
#else
#define LED_TX -1
#endif

#if defined(HELTEC_HTIT_TRACKER)
#define LED_RX 18
#else
#define LED_RX -1
#endif

#ifdef APRS_LORA_DONGLE
#define PIXELS_PIN 45
#elif BV5DJ_BOARD
#define PIXELS_PIN 12
#endif
