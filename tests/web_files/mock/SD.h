#pragma once
#include <FS.h>
enum { CARD_NONE, CARD_MMC, CARD_SD, CARD_SDHC };
struct Card : fs::FS
{
    int type = CARD_SDHC;
    int cardType() { return type; }
    uint64_t cardSize() { return 32000000000; }
};
extern Card SD;
