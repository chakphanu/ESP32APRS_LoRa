#pragma once

#include "settings/schema.h"
#include "display/present.h"

// The tables of the settings. One file in src/settings owns each group.
namespace fw::settings {

// One radio; the draft is a RadioConfig. Both radios use this table.
extern const Group radioGroup;
// The delay between two transmissions of either radio; the draft is
// Configuration::tx_timeslot.
extern const Group transmitGroup;
// The APRS-IS server. The draft starts at Configuration::aprs_port.
extern const Group serverGroup;
// The weather station: who reports, how often, from where and by which way. The
// draft starts at Configuration::wx_en.
extern const Group weatherGroup;
// The sensor of each weather field, in the order of the WX flags. The keys also
// name the fields in the API. The live side is the whole Configuration.
extern const Group weatherSourcesGroup;
// One row of the sensors; the draft is a SensorInfo.
extern const Group sensorGroup;

// The IGate and its own reports. The live side of both is the whole Configuration.
extern const Group igateGroup;
extern const Group igateBeaconGroup;
// The digipeater and its own reports, as for the IGate.
extern const Group digiGroup;
extern const Group digiBeaconGroup;
// The tracker: its reports, and where and when it sends them.
extern const Group trackerGroup;
extern const Group trackerPositionGroup;
// The telemetry of the device itself, and one of its numbers or bits. The live side
// of all three is the whole Configuration.
extern const Group telemetryGroup;
extern const Group telemetryNumberGroup;
extern const Group telemetryBitGroup;
inline constexpr uint8_t telemetryNumbers = 5, telemetryBits = 8;
// Which packets pass. The live side is the 16 bits of a filter. Only the way to the
// Internet can pass all.
extern const Group filterGroup;
extern const Group uplinkFilterGroup;
// One of five telemetry channels in a position report. The live side starts at
// igate_tlm_avg, digi_tlm_avg or trk_tlm_avg.
extern const Group channelGroup;
inline constexpr uint8_t channelCount = 5;


// WiFi: the networks of others that the device joins, one row for each, and its own
// network. The live side is the whole Configuration, and a wifiSTA for a row.
// Raw inputs must be checked before the group readers clamp older saved values.
extern const Options wifiPowerOptions, blePowerOptions;
extern const Group wifiGroup;
extern const Group wifiStationGroup;
extern const Group wifiOwnGroup;
// A group of a feature is declared always and defined only with the feature.
// The live side is the whole Configuration.
extern const Group vpnGroup;
// The broker, and what goes to it and comes from it. As for the VPN.
extern const Group mqttGroup;
extern const Group mqttTopicsGroup;
// The server that takes the log. As for the VPN.
extern const Group syslogGroup;
extern const Group bluetoothGroup;

// The hardware. The UARTs and the I2C buses are lists. The live side is the whole
// Configuration, and a RadioConfig for the pins of a radio.
extern const Group uartGroup;
extern const Group i2cGroup;
extern const Group gnssGroup;
extern const Group modbusGroup;
extern const Group tncGroup;
extern const Group commandsGroup;
extern const Group messageGroup;
extern const Group radioPinsGroup;
extern const Group radio2PinsGroup;
extern const Group wiringGroup;
extern const Group modemGroup;

// The device itself. The live side is the whole Configuration, except for one own path,
// for the byte with what the device waits for, and for the bits of the log.
extern const Group deviceGroup;
extern const Group loginGroup;
extern const Group webGroup;
extern const Group clockGroup;
extern const Group ownPathGroup;
inline constexpr uint8_t ownPaths = 4;
extern const Group powerGroup;
extern const Group waitGroup;
extern const Group logGroup;
extern const Group displayGroup;

} // namespace fw::settings
