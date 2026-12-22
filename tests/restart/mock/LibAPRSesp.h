#pragma once
enum class RadioRest { None, Hold, Asleep };
enum class RestAnswer { Resting, OnAir, Receiving, Busy };
RestAnswer APRS_rest(RadioRest level);
void APRS_resume();
