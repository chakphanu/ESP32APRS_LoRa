#pragma once
#include <cstdint>

// The real display code with a panel behind it, for the test of the power code.
void startPanel();
void panelPass(); // One of loop().
void panelSupplyLost();
void panelSupplyBack(); // And its bus.
void showPanelBox(const char *text);
void panelDarken(bool forGood);
void panelSelect();
bool panelPress();
// What the owner sees: 'P' a page, 'x' the box of a button, 0 a dark panel, '?' no valid picture.
char panelShows();
