#pragma once

#ifdef NAWS4
#define SD_CS 18
// #define SD_MOSI 10
// #define SD_MISO 15
// #define SD_SCK 11
#define SD_SW 48
#endif

#ifdef BV5DJ_BOARD
#define SD_CS 13      // MicroSD card SlaveSelect
#define SD_SW -1      // The pin of the card switch is not known.
#endif
