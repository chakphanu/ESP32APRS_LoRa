#pragma once

// The display warns as long as every station may command this device, which is
// CommandMode::Insecure. Both do nothing in the other modes.

// A mark in the upper right corner. flushDisplay() draws it on top of every
// screen and popup, also when the display is blank to save it.
void drawWarningMark();
// The whole text for some seconds, once at the start.
void showStartWarning();
