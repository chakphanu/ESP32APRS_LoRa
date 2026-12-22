#pragma once

// The display warns as long as every station may command this device, which is
// CommandMode::Insecure. The drawings do nothing in the other modes.

bool displayWarns();
// A mark in the upper right corner. flushDisplay() draws it on top of every
// screen and popup, and of the black picture that a dark display shows for it.
void drawWarningMark();
// The whole text for some seconds, once at the start.
void showStartWarning();
