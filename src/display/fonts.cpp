#include "fonts.h"

#if defined OLED || defined ST7735_160x80
// Prior extern declarations give these vendor font definitions external linkage.
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSerifItalic9pt7b.h>
#include "Font/Seven_Segment24pt7b.h"
#endif
