#pragma once

#include <stddef.h>
#include <stdint.h>

#define FILTER_ALL 0				// Packet is disable all packet
#define FILTER_OBJECT (1 << 0)		// packet is an object
#define FILTER_ITEM (1 << 1)		// packet is an item
#define FILTER_MESSAGE (1 << 2)		// packet is a message
#define FILTER_WX (1 << 3)			// packet is WX data
#define FILTER_TELEMETRY (1 << 4)	// packet is telemetry
#define FILTER_QUERY (1 << 5)		// packet is a query
#define FILTER_STATUS (1 << 6)		// packet is status
#define FILTER_POSITION (1 << 7)	// packet is postion
#define FILTER_BUOY (1 << 8)		// packet is buoy
#define FILTER_MICE (1 << 9)		// packet is MIC-E
#define FILTER_THIRDPARTY (1 << 10) // packet is 3rd-party packet from INET2RF
#define FILTER_KINDS 0x7ff			// every kind above
#define FILTER_ENABLE_ALL (1 << 15)			// Packet is enable all packet

// Classify the APRS information field using the firmware FILTER_* flags.
// Keep the non-throwing contract visible to callers in other translation units.
uint16_t pkgType(const char *raw) noexcept;

// The byte count excludes the terminating NUL. Embedded NULs end the
// information field for classification, just as in the C string overload.
uint16_t pkgType(const char *raw, size_t length) noexcept;
