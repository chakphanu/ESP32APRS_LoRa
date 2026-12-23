#pragma once

// As include/pcf85063.h: without the chip there is nothing to copy to.
#ifdef PCF85063
bool pcf85063SaveSystemTime();
#else
inline bool pcf85063SaveSystemTime() { return false; }
#endif
