#pragma once

// As include/pcf85063.h: without the chip there is nothing to copy to.
#if FW_HAS_PCF85063
bool pcf85063SaveSystemTime();
#else
inline bool pcf85063SaveSystemTime() { return false; }
#endif
