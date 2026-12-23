#pragma once

// Only of the part sd.
extern bool sdCardMounted;
void initSdCard();
// Mounts and unmounts the card as it comes and goes. loopTask only.
void serviceSdCard();
