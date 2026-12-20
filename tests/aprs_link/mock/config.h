#pragma once

struct Settings {
    bool igate_en = true;
    char igate_mycall[10] = "HS5TQA";
    char igate_filter[30] = "r/12/101/25";
    int igate_ssid = 10, aprs_port = 14580;
    char igate_host[21] = "mock";
};
extern Settings config;
