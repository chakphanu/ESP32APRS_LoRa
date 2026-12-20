#pragma once

#include <stdint.h>

typedef struct pppStruct
{
	char manufacturer[20];
	char model[20];
	char imei[16];
	char oper[20];
	char imsi[16];
	uint32_t ip;
	uint32_t dns;
	uint32_t gateway;
	uint32_t netmask;
	int rssi;
} pppType;

#ifdef PPPOS
extern pppType pppStatus;
void reservePppUart();
#endif
