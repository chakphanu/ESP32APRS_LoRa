#pragma once
#include "command_mode.h"
#include <cstdint>

constexpr int MODE_A = 0, MODE_B = 1, MODE_C = 2;
constexpr uint8_t ACTIVATE_OFF = 0, ACTIVATE_WIFI = 1 << 7;

struct Settings
{
    fw::CommandMode message_commands = fw::CommandMode::Off;
    bool pwr_en = true, gnss_enable = false, ext_tnc_enable = false;
    struct { int8_t dio1_gpio = 14; } rf;
    struct { bool en = true; } rf1;
    uint8_t pwr_mode = MODE_A;
    uint16_t pwr_sleep_interval = 2, pwr_stanby_delay = 2;
    int8_t pwr_gpio = 40;
    bool pwr_active = true;
    uint8_t disp_brightness = 25;
    bool trk_en = false, trk_gps = false, igate_gps = false, digi_en = false, digi_gps = false;
    int trk_slowinterval = 60, trk_interval = 60, igate_interval = 60, digi_interval = 60;
    int trk_maxinterval = 60, trk_mininterval = 60, wx_interval = 60, tlm0_data_interval = 60, tlm0_info_interval = 60;
    bool igate_en = true;
    char igate_mycall[10] = "HS5TQA";
    char igate_filter[30] = "r/12/101/25";
    int igate_ssid = 10, aprs_port = 14580;
    char igate_host[21] = "mock";
};
extern Settings config;
