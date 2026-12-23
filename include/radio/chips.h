#pragma once

// The radio chips by the number that the settings have for them. A saved file has these
// numbers: never change one.
#define RF_SX1231 1
#define RF_SX1233 2
#define RF_SX1261 3
#define RF_SX1262 4
#define RF_SX1268 5
#define RF_SX1272 6
#define RF_SX1273 7
#define RF_SX1276 8
#define RF_SX1278 9
#define RF_SX1279 10
#define RF_SX1280 11
#define RF_SX1281 12
#define RF_SX1282 13

#define RF_SX123x 21
#define RF_SX126x 22
#define RF_SX127x 23
#define RF_SX128x 24

// The modulation, by the number that the settings have for it.
#define RF_MODE_OFF 0
#define RF_MODE_LoRa 1
#define RF_MODE_G3RUH 2
#define RF_MODE_AIS 3
#define RF_MODE_GFSK 4
#define RF_MODE_DPRS 5

// Approximate sensitivity gain of the SX126x Rx boosted gain mode. It is
// removed from the measured RSSI so the displayed value is the level at the
// antenna before amplification.
#define RF_RX_BOOST_GAIN_DB 2.0f
