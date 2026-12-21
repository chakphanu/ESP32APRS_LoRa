#pragma once

#ifdef OLED
#if defined(SH1106)
#define OLED_RESET -1
#elif defined(TTGO_LORA32_V1)
#define OLED_RESET 16 // Reset pin (-1 if sharing Arduino reset pin)
#elif defined(HELTEC_V3_GPS)
#define OLED_RESET 21
#else
#define OLED_RESET -1
#endif
#endif

#if defined(ST7735_160x80) || defined(NV3022B3)
// Heltec Wireless Tracker V1.1 TFT pins from HT_st7735.h.
#define ST7735_CS_Pin 38
#define ST7735_REST_Pin 39
#define ST7735_DC_Pin 40
#define ST7735_SCLK_Pin 41
#define ST7735_MOSI_Pin 42
#define ST7735_VTFT_CTRL_Pin 3
#endif

#ifndef ST7735_LED_K_Pin
#if defined(HELTEC_HTIT_TRACKER)
#define ST7735_LED_K_Pin 21
#elif defined(APRS_LORA_DONGLE)
#define ST7735_LED_K_Pin 16
#endif
#endif
