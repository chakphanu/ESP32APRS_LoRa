#pragma once

#ifdef SDCARD
extern bool sdCardMounted;
extern bool lastState;
void initSdCard();
void checkSDCard();
#endif
