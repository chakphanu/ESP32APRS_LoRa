#pragma once

// What src/radio/setup.cpp and the radio library tell about the two radios.
#include "radio/setup.h"
#include <RadioStatus.hpp>

inline struct RadioState
{
    const char *unfit = nullptr;
    bool held = false, pending = false;
    fw::radio::RadioStatus status{fw::radio::LinkState::Listening, false, 0};
} radioState[2];

const char *fw::radio::unfitSetting(uint8_t channel) { return radioState[channel - 1].unfit; }
bool fw::radio::setupHeld(uint8_t channel) { return radioState[channel - 1].held; }
bool fw::radio::setupPending(uint8_t channel) { return radioState[channel - 1].pending; }
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel) { return radioState[channel - 1].status; }
