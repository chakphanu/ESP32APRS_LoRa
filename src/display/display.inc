// Private rendering code shares the display instance and board-specific fonts.
#if defined OLED || defined ST7735_160x80
#include "compass.inc"
#include "popup.inc"
#include "screens/statistics.inc"
#include "screens/last_heard.inc"
#include "screens/packet_count.inc"
#include "screens/system.inc"
#include "screens/wifi.inc"
#include "screens/radio.inc"
#include "screens/sensors.inc"
#include "screens/gps.inc"
#endif
