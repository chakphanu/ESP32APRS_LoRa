#pragma once

#include <stddef.h>

class AsyncWebSocket;
extern AsyncWebSocket ws_gnss;

void handle_ws_gnss(char *nmea, size_t size);
