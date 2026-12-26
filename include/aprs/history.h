#pragma once

#include <stddef.h>
#include "core/features.h"
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <memory>
#include "radio/rx_info.h"
#include "aprs/heard_signals.h"
#include "aprs/telemetry_owner.h"

// Board capacities; host tests can exercise smaller tables.
#ifndef TLMLISTSIZE
#define TLMLISTSIZE (fw::feature::psram ? 100 : 5)
#endif

// Stations of which the signal is kept, one for each radio that hears them.
#ifndef SIGNALLISTSIZE
#define SIGNALLISTSIZE (fw::feature::psram ? 30 : 20)
#endif

#ifndef PKGLISTSIZE
#define PKGLISTSIZE (fw::feature::psram ? 30 : 20)
#endif

typedef struct
{
	time_t time;
	char calsign[11];
	char object[10];
	char ssid[5];
	bool channel;
	unsigned int pkg;
	uint16_t type;
	uint8_t symbol;
	int16_t audio_level;
	float rssi;
	float snr;
	float freqErr;
	uint8_t rfch;
	uint8_t codingRate; // As in rfRxInfoType, like the airtime.
	bool lora; // As received, even if the radio changes mode.
	uint32_t airtimeMs;
	int8_t tlm; // Telemetry[] index holding this packet's telemetry, -1 = none
	char *raw;
	size_t length;     // With the NUL.
	uint16_t capacity; // Bytes behind raw in the live table; it only grows.
} pkgListType;

typedef struct Telemetry_struct
{
	time_t time;
	uint32_t seq;     // last telemetry sequence counter
	fw::aprs::TelemetryOwner owner;
	uint8_t ch_mask;  // bit i set when VAL[i] holds a channel value
	bool bits_valid;  // BITS holds a value
	uint8_t BITS;      // B1 is the most significant bit (0x80).
	uint8_t BITS_FLAG; // Bit sense uses the same B1 through B8 order.
	bool EQNS_FLAG;
	char PARM[5][10];
	char UNIT[5][10];
	float VAL[5];
	float RAW[5];
	float EQNS[15];
} TelemetryType;

// Channel indexes are zero-based: index 0 is B1, index 7 is B8.
namespace fw::aprs
{
constexpr bool telemetryBit(uint8_t bits, unsigned channel)
{
    return channel < 8 && (bits & (0x80u >> channel)) != 0;
}

// The value of a channel after the equation of the station, a*v*v + b*v + c
// (APRS101 page 70). False if there is no equation: the value is then the
// received one. Three zeros are no equation, or every value would be zero.
inline bool telemetryValue(const TelemetryType &row, unsigned channel, double &value)
{
    const double raw = row.VAL[channel];
    const float *const factor = &row.EQNS[channel * 3];
    value = raw;
    if (!row.EQNS_FLAG || (factor[0] == 0 && factor[1] == 0 && factor[2] == 0))
        return false;
    value = factor[0] * raw * raw + factor[1] * raw + factor[2];
    return true;
}
}

struct StationRow
{
    time_t time;
    unsigned pkg;
    uint16_t type;
    char calsign[11];
};

struct pbuf_t;

namespace fw::aprs
{
struct FreeDeleter
{
    void operator()(void *ptr) const { free(ptr); }
};

// Parser memory of one task that adds packets to the history. The first packet
// with telemetry allocates it and later packets use it again. Two tasks never
// share one, so it needs no lock. Keep it in static storage: a task that is
// deleted runs no destructors, and its successor continues with the same one.
struct HistoryWorkspace
{
    std::unique_ptr<pbuf_t, FreeDeleter> frame;
};
}

// The history copies call and raw. Nothing keeps a pointer into the workspace.
int pkgListUpdate(fw::aprs::HistoryWorkspace &workspace, const char *call, const char *raw,
                  uint16_t type, bool channel, const rfRxInfoStruct *rf = nullptr);

// Copies what the radio 1 or 2 has heard of a station. False when nothing is kept.
bool snapshotSignal(const char *call, uint8_t rfch, fw::aprs::HeardSignal &out);

// Changes with every packet that the history has taken.
uint32_t packetHistoryVersion();

bool snapshotPacket(int idx, pkgListType &out, char *raw, size_t capacity, TelemetryType *tlm = nullptr);
int snapshotStations(StationRow (&rows)[6], bool byCount);
// Overlay a parsed frame onto a caller-owned snapshot. The original raw
// bytes identify its owner because the parser edits its own buffer in place.
bool overlayTelemetry(TelemetryType &row, const char *raw, size_t length, const pbuf_t &frame);
bool displayTelemetry(TelemetryType &row, const char *raw, size_t length, const pbuf_t &frame);
