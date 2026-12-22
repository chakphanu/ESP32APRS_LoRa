#pragma once
// The mocks of the display and those of the power code have some names in common. This one goes
// before every file of the display (-include), so that both can be in one program.
#define config panelConfig
#define millis panelMillis
#define delay panelDelay
#define String PanelString
#define TwoWire PanelWire
#define I2cDevice PanelDevice
#define I2cVendorLease PanelLease
#define msgBox panelBox
#define darkenDisplay panelDarken
#define selectDisplayPage panelSelect
#define pressDisplayButton panelPress
