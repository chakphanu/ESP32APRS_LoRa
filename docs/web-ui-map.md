# Where the settings of the old web pages are

[ภาษาไทย](web-ui-map_TH.md)

The new pages keep the tabs, the sections and the labels of the old ones; the tabs stand in groups. This
table has every field of the old pages once. *Now* is empty where the label is still the
same. *Setting* is the name in the settings API (`/api/v1/settings/<group>`); a group with
several rows, such as the ten sensors, stands here once. tests/web_settings compares the
labels with `web/text.js`.

On every page: "Apply Change" saves a section and says so beside the button, "Undo" brings
back what is stored. A field that the device refuses is marked and explained.

## Other than before on purpose

| Page | What | Why |
|---|---|---|
| All | TX Channel, Location and similar groups of switches stand in one row | Shorter, and they belong together |
| All | A line at the bottom says when the device does not answer | The values on the page may be old then |
| Logging | A new tab of NAWS4 between File and Memory shows the debug log as it is written, with a filter and a download. It is there only while `Logging page` on the page System is on | It was on the serial port only |
| Memory | A new tab between File and About (after Logging on NAWS4) shows who has reserved how much RAM, and the stack of each task | The pages showed only used and free |
| All | LOG OUT opens the login window of the browser. Cancel it to stay logged out | Only this makes the browser forget the login |
| All | A menu for the language beside Theme: explanations, warnings and errors in Thai or English. The names stay English. The choice is stored in the device | The names are those of the manuals and of other users |
| All | The tabs stand in four groups with a color each: DashBoard and MSG, then the pages of the station, of the network and of the device | MSG is used often, and related pages are found together |
| All | A question before a page with unsaved changes is left | One tab too early lost the entries |
| MOD, WiFi | A line below Enable names what uses the port, bus or network although it is off | GNSS, the modem, the display and the start with power do not ask this switch |
| MOD, System | A line below a pin says what else has it, or that the board has wired it | Two parts on one pin do not work, and nothing told so |
| DashBoard | A card opens at each light of Modes Enabled and Network Status, by mouse, tap or keyboard | The details were on other pages, such as PPPoS Status on About |
| DashBoard | The card of PPPoS has a row Status: what the modem is doing, why and the seconds to the next try | Nothing told why the modem was not online |
| DashBoard | On a phone LAST HEARD has six columns; the rest opens with the call sign | More does not fit |
| DashBoard | A button on the heading of LAST HEARD gives the table the whole width; the cards beside it go away until it is pressed again. The browser remembers it. Not on a phone | The path of a packet broke into lines |
| DashBoard | LAST HEARD has a row for each radio and one for the Internet, so a station can stand twice | UHF and VHF are different links, and an Internet copy hid what the radio had heard |
| DashBoard | LAST HEARD has SNR and Airtime, Radio Info the received airtime and the CRC errors, and the page of a station has signal statistics | New: shows how a packet was received |
| DashBoard | LAST HEARD shows the day only if it is not today, and the units are in the heading | One line for each station |
| DashBoard | Both radios have the same labels: Modem and BW, not Modem Mode and Band Width | One word for one thing |
| Radio | Only the fields of the chosen modem are shown | The others are not in use |
| Radio, DashBoard | TX Power is that of the radio chip. "Output after external PA" stands below it where the board has one | The old number was the sum of both, with a wrong gain on some boards |
| Radio | PA and Max Power are not shown where the output of the board is known | The table of the maker takes their place |
| WX | "Weather now" is above the settings | New: shows what a report would carry, and it is what is looked at |
| DashBoard | VBat, IBat, Batt(%) and VSolar are in a card Power, not in the top row. A card Sensors shows the sensors in use; a row that Power shows is not in it | The top row is of the device; the readings were only on their own pages |
| IGATE | The counters of INET2RF are above the settings | What is looked at stands above what is set |
| WX | Sensors that are not in use are under "Show unused" | 26 rows, of which a station uses a few |
| IGATE, DIGI, TRACKER, TLM | The channels of the telemetry, CH A1 to A5 and B1 to B8, are closed at first | Long, and seldom changed |
| SENSOR | Sensors that are off are closed; a table of the values stands above | Ten long groups, of which a station uses a few |
| MSG | CHAT MESSAGE is above Message Configuration | People open the page to read and write |
| MSG | A warning below AES Key while Encryption is on with the key of a new device | That key is public |
| MSG | On a phone each message is a block with the text below the call sign | The text had one word in a line |
| VPN | The fields below Enable are folded under Manual fields, and a .conf file can fill them | Nobody has to type keys, and the usual way is a file |

## Radio

### Radio Module

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `radio.enable` |
| Chip Type |  | `radio.chip` |
| Modem |  | `radio.mode` |
| Frequency |  | `radio.freq` |
| Offset Freq |  | `radio.freq_offset` |
| PA |  | `radio.pa_gain` |
| Max Power |  | `radio.max_power` |
| TX Power | TX Power (internal PA) | `radio.power` |
| LNA |  | `radio.lna_gain` |
| RX Boost |  | `radio.rx_boost` |
| CAD |  | `radio.cad` |
| Preamble Length |  | `radio.preamble` |
| BW |  | `radio.bandwidth` |
| AX.25 Protocol |  | `radio.ax25` |
| (new) | Truncate Long Frames | `radio.truncate` |
| TX Time Slot |  | `transmit.tx_timeslot` |

### LoRa Modem Configuration

| Old label | Now | Setting |
|---|---|---|
| Spread Factor |  | `radio.sf` |
| Sync Word |  | `radio.sync` |
| Coding Rate |  | `radio.cr` |
| Buttons VHF, UHF, AS923 | The same buttons | - |

### GFSK Modem Configuration

| Old label | Now | Setting |
|---|---|---|
| Baud Rate |  | `radio.bitrate` |
| Shaping |  | `radio.shaping` |
| Encoding |  | `radio.encoding` |

### Radio Module 2

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `radio2.enable` |
| Chip Type |  | `radio2.chip` |
| Modem Mode |  | `radio2.mode` |
| Frequency |  | `radio2.freq` |
| Offset Freq |  | `radio2.freq_offset` |
| PA |  | `radio2.pa_gain` |
| Max Power |  | `radio2.max_power` |
| TX Power | TX Power (internal PA) | `radio2.power` |
| LNA |  | `radio2.lna_gain` |
| RX Boost |  | `radio2.rx_boost` |
| CAD |  | `radio2.cad` |
| Preamble Length |  | `radio2.preamble` |
| Band Width |  | `radio2.bandwidth` |
| AX.25 Protocol |  | `radio2.ax25` |
| (new) | Truncate Long Frames | `radio2.truncate` |

### LoRa Modem Configuration of radio 2

| Old label | Now | Setting |
|---|---|---|
| Spread Factor |  | `radio2.sf` |
| Sync Word |  | `radio2.sync` |
| Coding Rate |  | `radio2.cr` |
| Buttons VHF, UHF, AS923 | The same buttons | - |

### GFSK Modem Configuration of radio 2

| Old label | Now | Setting |
|---|---|---|
| Baud Rate |  | `radio2.bitrate` |
| Shaping |  | `radio2.shaping` |
| Encoding |  | `radio2.encoding` |

## IGATE

### [IGATE] Internet Gateway Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `igate.enable` |
| Station Callsign |  | `igate.callsign` |
| Station SSID |  | `igate.ssid` |
| Station Symbol: Table, Symbol | Station Symbol | `igate_beacon.symbol` |
| Item/Obj Name |  | `igate_beacon.object` |
| PATH |  | `igate_beacon.path` |
| Server Host |  | `server.server` |
| Server Port |  | `server.port` |
| Server Filter |  | `igate.server_filter` |
| Text Comment |  | `igate_beacon.comment` |
| Text Status |  | `igate_beacon.status` |
| Text Status: Interval | Text Status Interval | `igate_beacon.status_interval` |
| RF2INET |  | `igate.rf_to_inet` |
| INET2RF |  | `igate.inet_to_rf` |
| Time Stamp |  | `igate_beacon.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Beacon |  | `igate_beacon.beacon` |
| Interval |  | `igate_beacon.interval` |
| Location: Fix, GPS | Location | `igate_beacon.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `igate_beacon.via_rf` |
| TX Channel: RF2 | RF2 | `igate_beacon.via_rf2` |
| TX Channel: Internet | Internet | `igate_beacon.via_inet` |
| Latitude |  | `igate_beacon.latitude` |
| Longitude |  | `igate_beacon.longitude` |
| Altitude |  | `igate_beacon.altitude` |

### PHG

| Old label | Now | Setting |
|---|---|---|
| Radio TX Power, Antenna Gain, Height, Antenna/Direction | The same choices; they fill in PHG Text | - |
| PHG Text |  | `igate_beacon.phg` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `igate_beacon.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `igate_channel.sensor` |
| Name |  | `igate_channel.name` |
| Unit |  | `igate_channel.unit` |
| Precision |  | `igate_channel.precision` |
| EQNS a | a | `igate_channel.factor_a` |
| EQNS b | b | `igate_channel.factor_b` |
| EQNS c | c | `igate_channel.factor_c` |
| (new) | Factor | `igate_channel.factor` |
| Offset |  | `igate_channel.offset` |

### [IGATE] Filter: Filter RF to Internet

| Old label | Now | Setting |
|---|---|---|
| Message |  | `rf_to_inet.pass_message` |
| Status |  | `rf_to_inet.pass_status` |
| Telemetry |  | `rf_to_inet.pass_telemetry` |
| Weather |  | `rf_to_inet.pass_weather` |
| Object |  | `rf_to_inet.pass_object` |
| Item |  | `rf_to_inet.pass_item` |
| Query |  | `rf_to_inet.pass_query` |
| Buoy |  | `rf_to_inet.pass_buoy` |
| Position |  | `rf_to_inet.pass_position` |
| ALL |  | `rf_to_inet.pass_all` |
| (new) | Mic-E | `rf_to_inet.pass_mice` |
| (new) | Third party | `rf_to_inet.pass_thirdparty` |

### [IGATE] Filter: Filter Internet to RF

| Old label | Now | Setting |
|---|---|---|
| Message |  | `inet_to_rf.pass_message` |
| Status |  | `inet_to_rf.pass_status` |
| Telemetry |  | `inet_to_rf.pass_telemetry` |
| Weather |  | `inet_to_rf.pass_weather` |
| Object |  | `inet_to_rf.pass_object` |
| Item |  | `inet_to_rf.pass_item` |
| Query |  | `inet_to_rf.pass_query` |
| Buoy |  | `inet_to_rf.pass_buoy` |
| Position |  | `inet_to_rf.pass_position` |
| (new) | Mic-E | `inet_to_rf.pass_mice` |
| (new) | Third party | `inet_to_rf.pass_thirdparty` |

## WX

### [WX] Weather Station

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `weather.enable` |
| Station Callsign |  | `weather.callsign` |
| Station SSID |  | `weather.ssid` |
| Object Name |  | `weather.object` |
| PATH |  | `weather.path` |
| Text Comment |  | `weather.comment` |
| Time Stamp |  | `weather.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `weather.interval` |
| Location: Fix, GPS | Location | `weather.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `weather.via_rf` |
| TX Channel: RF2 | RF2 | `weather.via_rf2` |
| TX Channel: Internet | Internet | `weather.via_inet` |
| Latitude |  | `weather.latitude` |
| Longitude |  | `weather.longitude` |
| Altitude |  | `weather.altitude` |

### SENSOR: Selection

The switch, the sensor channel and Sample or Average of a field are one choice now, such as
"SENSOR#1 Temp (average)" or "NONE". Fields without a sensor are under "Show unused".

| Old label | Now | Setting |
|---|---|---|
| Wind Course |  | `weather_sources.wind_dir` |
| Wind Speed |  | `weather_sources.wind_speed` |
| Wind Gust |  | `weather_sources.wind_gust` |
| Temperature |  | `weather_sources.temperature` |
| Rain 1hr |  | `weather_sources.rain` |
| Rain 24hr |  | `weather_sources.rain_24h` |
| Rain Midnight |  | `weather_sources.rain_midnight` |
| Humidity |  | `weather_sources.humidity` |
| Barometric |  | `weather_sources.pressure` |
| Luminosity |  | `weather_sources.luminosity` |
| Snow |  | `weather_sources.snow` |
| Soil Temperature |  | `weather_sources.soil_temp` |
| Soil Humidity |  | `weather_sources.soil_moisture` |
| Water Temperature |  | `weather_sources.water_temp` |
| Water TDS |  | `weather_sources.water_tds` |
| Water Level |  | `weather_sources.water_level` |
| PM 2.5 |  | `weather_sources.pm25` |
| PM 10 |  | `weather_sources.pm10` |
| Co2 |  | `weather_sources.co2` |
| CH2O |  | `weather_sources.ch2o` |
| TVOC |  | `weather_sources.tvoc` |
| UV |  | `weather_sources.uv` |
| SOUND |  | `weather_sources.sound` |
| VBAT |  | `weather_sources.battery_volt` |
| IBAT |  | `weather_sources.battery_current` |
| VSOLAR |  | `weather_sources.solar_volt` |

## DIGI

### [DIGI] Digital Repeater Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `digi.enable` |
| Auto Enable |  | `digi.backup` |
| Station Callsign |  | `digi.callsign` |
| Station SSID |  | `digi.ssid` |
| Station Symbol: Table, Symbol | Station Symbol | `digi_beacon.symbol` |
| PATH |  | `digi_beacon.path` |
| Text Comment |  | `digi_beacon.comment` |
| Text Status |  | `digi_beacon.status` |
| Text Status: Interval | Text Status Interval | `digi_beacon.status_interval` |
| Repeat Delay |  | `digi.repeat_delay` |
| Time Stamp |  | `digi_beacon.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Beacon |  | `digi_beacon.beacon` |
| Interval |  | `digi_beacon.interval` |
| Location: Fix, GPS | Location | `digi_beacon.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `digi_beacon.via_rf` |
| TX Channel: RF2 | RF2 | `digi_beacon.via_rf2` |
| TX Channel: Internet | Internet | `digi_beacon.via_inet` |
| Latitude |  | `digi_beacon.latitude` |
| Longitude |  | `digi_beacon.longitude` |
| Altitude |  | `digi_beacon.altitude` |

### PHG

| Old label | Now | Setting |
|---|---|---|
| Radio TX Power, Antenna Gain, Height, Antenna/Direction | The same choices; they fill in PHG Text | - |
| PHG Text |  | `digi_beacon.phg` |

### Filter repeater

| Old label | Now | Setting |
|---|---|---|
| Message |  | `digi_filter.pass_message` |
| Status |  | `digi_filter.pass_status` |
| Telemetry |  | `digi_filter.pass_telemetry` |
| Weather |  | `digi_filter.pass_weather` |
| Object |  | `digi_filter.pass_object` |
| Item |  | `digi_filter.pass_item` |
| Query |  | `digi_filter.pass_query` |
| Buoy |  | `digi_filter.pass_buoy` |
| Position |  | `digi_filter.pass_position` |
| (new) | Mic-E | `digi_filter.pass_mice` |
| (new) | Third party | `digi_filter.pass_thirdparty` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `digi_beacon.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `digi_channel.sensor` |
| Name |  | `digi_channel.name` |
| Unit |  | `digi_channel.unit` |
| Precision |  | `digi_channel.precision` |
| EQNS a | a | `digi_channel.factor_a` |
| EQNS b | b | `digi_channel.factor_b` |
| EQNS c | c | `digi_channel.factor_c` |
| (new) | Factor | `digi_channel.factor` |
| Offset |  | `digi_channel.offset` |

## TRACKER

### [TRACKER] Tracker Position Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `tracker.enable` |
| Station Callsign |  | `tracker.callsign` |
| Station SSID |  | `tracker.ssid` |
| Item/Obj Name |  | `tracker.object` |
| PATH |  | `tracker.path` |
| Text Comment |  | `tracker.comment` |
| Text Status |  | `tracker.status` |
| Text Status: Interval | Text Status Interval | `tracker.status_interval` |
| Smart Beacon |  | `tracker_position.smart` |
| Compress |  | `tracker.compress` |
| Mic-E Type |  | `tracker.mice_type` |
| Time Stamp |  | `tracker.timestamp` |
| TX Channel: RF, RF1 | RF1 | `tracker.via_rf` |
| TX Channel: RF2 | RF2 | `tracker.via_rf2` |
| TX Channel: Internet | Internet | `tracker.via_inet` |
| Option: Telemetry | Removed: nothing read it. The interval under Telemetry turns the telemetry on | - |
| Option: Altutude | Altitude | `tracker.send_altitude` |
| RSSI Request |  | `tracker.ask_rssi` |
| SNR Request |  | `tracker.ask_snr` |
| Frequency Error Request |  | `tracker.ask_freq_error` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `tracker_position.interval` |
| Location: Fix, GPS | Location | `tracker_position.use_gnss` |
| Symbol Icon: Table, Symbol | Symbol Icon | `tracker_position.symbol` |
| Latitude |  | `tracker_position.latitude` |
| Longitude |  | `tracker_position.longitude` |
| Altitude |  | `tracker_position.altitude` |

### Smart beacon configuration

| Old label | Now | Setting |
|---|---|---|
| Move Symbol: Table, Symbol | Move Symbol | `tracker_position.symbol_moving` |
| Stop Symbol: Table, Symbol | Stop Symbol | `tracker_position.symbol_standing` |
| High Speed |  | `tracker_position.fast_speed` |
| Low Speed |  | `tracker_position.slow_speed` |
| Slow Interval |  | `tracker_position.standing_interval` |
| Max Interval |  | `tracker_position.moving_interval` |
| Min Interval |  | `tracker_position.turn_interval` |
| Min Angle |  | `tracker_position.turn_angle` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `tracker.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `tracker_channel.sensor` |
| Name |  | `tracker_channel.name` |
| Unit |  | `tracker_channel.unit` |
| Precision |  | `tracker_channel.precision` |
| EQNS a | a | `tracker_channel.factor_a` |
| EQNS b | b | `tracker_channel.factor_b` |
| EQNS c | c | `tracker_channel.factor_c` |
| (new) | Factor | `tracker_channel.factor` |
| Offset |  | `tracker_channel.offset` |

## TLM

### System Telemetry

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `telemetry.enable` |
| Station Callsign |  | `telemetry.callsign` |
| Station SSID |  | `telemetry.ssid` |
| PATH |  | `telemetry.path` |
| Text Comment |  | `telemetry.comment` |
| Info Interval |  | `telemetry.names_interval` |
| Data Interval |  | `telemetry.interval` |
| TX Channel: RF, RF1 | RF1 | `telemetry.via_rf` |
| TX Channel: RF2 | RF2 | `telemetry.via_rf2` |
| TX Channel: Internet | Internet | `telemetry.via_inet` |

### Channel A1 to A5

| Old label | Now | Setting |
|---|---|---|
| Sensor Type |  | `telemetry_number.counter` |
| Parameter |  | `telemetry_number.name` |
| Unit |  | `telemetry_number.unit` |
| EQNS a | a | `telemetry_number.factor_a` |
| EQNS b | b | `telemetry_number.factor_b` |
| EQNS c | c | `telemetry_number.factor_c` |

### Channel B1 to B8

| Old label | Now | Setting |
|---|---|---|
| Type |  | `telemetry_bit.state` |
| Parameter |  | `telemetry_bit.name` |
| Unit |  | `telemetry_bit.unit` |
| Active: LOW, HIGH | Active | `telemetry_bit.active_high` |

## SENSOR

### Sensor Config: SENSOR#1 to #10

The type decides on the unit, so Unit is there only for the type Other. The unit of the others stands beside EQNS.

| Old label | Now | Setting |
|---|---|---|
| SENSOR#n: switch | Enable | `sensor.enable` |
| Type |  | `sensor.type` |
| Name |  | `sensor.name` |
| Unit |  | `sensor.unit` |
| PORT |  | `sensor.input` |
| Addr/Reg/GPIO |  | `sensor.address` |
| Sample | Read every | `sensor.sample_time` |
| Average |  | `sensor.average_time` |
| EQNS a | a | `sensor.factor_a` |
| EQNS b | b | `sensor.factor_b` |
| EQNS c | c | `sensor.factor_c` |

## VPN

### Wireguard Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `vpn.enable` |
| Server Address |  | `vpn.server` |
| Server Port |  | `vpn.port` |
| Local Address |  | `vpn.vpn_address` |
| Netmask |  | `vpn.netmask` |
| Gateway |  | `vpn.gateway` |
| Public Server Key |  | `vpn.public_key` |
| Private Client Key |  | `vpn.private_key` |
| - | Preshared Key | `vpn.preshared_key` |
| - | Keepalive | `vpn.keepalive` |
| - | Allowed IPs | `vpn.allowed_ips` |
| - | MTU | `vpn.mtu` |

New on this page: the state of the tunnel with the button Reconnect, and the choice Setup (.conf file, Free service,
Manual). All fields below Enable are folded under Manual fields. A .conf file is read in the browser and saved by the
button Save and restart.

### Helper: Free VPN Wireguard for Web Service

| Old label | Now | Setting |
|---|---|---|
| New Register | The same button | - |
| Your External by AMPR URL, Fast Direct URL | Both links stand above the button | - |

## MQTT

### MQTT Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `mqtt.enable` |
| Server Address |  | `mqtt.server` |
| Server Port |  | `mqtt.port` |
| User |  | `mqtt.user` |
| Password |  | `mqtt.password` |
| Topic |  | `mqtt_topics.topic` |
| Topic Flag: TNC | TNC | `mqtt_topics.mqtt_packets` |
| Topic Flag: Weather | Weather | `mqtt_topics.mqtt_weather` |
| Topic Flag: Status, Telemetry, Sensor | Removed: nothing read it | - |
| Subscription |  | `mqtt_topics.subscribe` |
| Subscription Flag: AT-Command, TNC, Message | Removed: nothing read it | - |

## WiFi

### WiFi Access Point

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `wifi_own.enable` |
| WiFi AP SSID |  | `wifi_own.network` |
| WiFi AP PASSWORD |  | `wifi_own.wifi_password` |

### WiFi Multi Station

| Old label | Now | Setting |
|---|---|---|
| WiFi STA Enable |  | `wifi.enable` |
| WiFi RF Power |  | `wifi.wifi_power` |
| Station #1 to #5: Enable | Enable | `wifi_station.enable` |
| WiFi SSID |  | `wifi_station.network` |
| WiFi PASSWORD |  | `wifi_station.wifi_password` |

### Bluetooth Master (BLE)

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `bluetooth.enable` |
| NAME |  | `bluetooth.bt_name` |
| PIN |  | `bluetooth.bt_pin` |
| RF Power |  | `bluetooth.bt_power` |
| UUID |  | `bluetooth.bt_service` |
| UUID RX |  | `bluetooth.bt_receive` |
| UUID TX |  | `bluetooth.bt_send` |
| MODE |  | `bluetooth.bt_mode` |

## MOD

### Board Wiring

Only on boards whose wiring is known.

| Old label | Now | Setting |
|---|---|---|
| (new) | Custom wiring | `wiring.custom_wiring` |

### UART0, UART1 (and UART2) Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `uart.enable` |
| RX GPIO |  | `uart.rx_pin` |
| TX GPIO |  | `uart.tx_pin` |
| Baudrate |  | `uart.baud_rate` |
| RTS/DE GPIO | Removed: nothing reads it | - |

### 1-Wire Bus Modify

| Old label | Now | Setting |
|---|---|---|
| Enable, GPIO | Removed: the firmware has no driver for it yet | - |

### RF GPIO Modify

| Old label | Now | Setting |
|---|---|---|
| RX ANTENNA |  | `radio_pins.rx_switch_pin` |
| TX ANTENNA |  | `radio_pins.tx_switch_pin` |
| RESET GPIO |  | `radio_pins.reset_pin` |
| NSS/CS GPIO |  | `radio_pins.cs_pin` |
| Active LOW, HIGH of these four | Removed: nothing reads it | - |
| IRQ/DIO1 GPIO |  | `radio_pins.irq_pin` |
| BUSY/DIO0 GPIO |  | `radio_pins.busy_pin` |
| SCLK GPIO |  | `radio_pins.sclk_pin` |
| MISO GPIO |  | `radio_pins.miso_pin` |
| MOSI GPIO |  | `radio_pins.mosi_pin` |

### RF2 GPIO Modify

| Old label | Now | Setting |
|---|---|---|
| RX ANTENNA |  | `radio2_pins.rx_switch_pin` |
| TX ANTENNA |  | `radio2_pins.tx_switch_pin` |
| RESET GPIO |  | `radio2_pins.reset_pin` |
| NSS/CS GPIO |  | `radio2_pins.cs_pin` |
| Active LOW, HIGH of these four | Removed: nothing reads it | - |
| IRQ/DIO1 GPIO |  | `radio2_pins.irq_pin` |
| BUSY/DIO0 GPIO |  | `radio2_pins.busy_pin` |
| SCLK, MISO, MOSI GPIO | Removed: radio 2 uses the pins of radio 1 | - |

### I2C_0(OLED) and I2C_1 Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `i2c.enable` |
| SDA GPIO |  | `i2c.sda_pin` |
| SCL GPIO |  | `i2c.scl_pin` |
| Frequency |  | `i2c.clock` |

### Counter_0 and Counter_1 Modify

| Old label | Now | Setting |
|---|---|---|
| Enable, INPUT GPIO, Active | Removed: nothing reads it | - |

### GNSS Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `gnss.enable` |
| PORT |  | `gnss.gnss_port` |
| AT Command |  | `gnss.gnss_command` |
| TCP Host |  | `gnss.server` |
| TCP Port |  | `gnss.port` |

### MODBUS Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `modbus.enable` |
| PORT |  | `modbus.uart` |
| Address |  | `modbus.modbus_address` |
| DE |  | `modbus.de_pin` |

### External TNC Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `tnc.enable` |
| PORT |  | `tnc.uart_or_usb` |
| MODE |  | `tnc.protocol` |

### AT-COMMAND CHANNEL

| Old label | Now | Setting |
|---|---|---|
| MQTT |  | `commands.by_mqtt` |
| MESSAGE | On the page "Signed commands", which has a link here | - |
| BLUETOOTH |  | `commands.by_bluetooth` |
| UART PORT |  | `commands.uart_or_usb` |

### PPP Over Serial (GSM/4G-LTE)

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `modem.enable` |
| GNSS |  | `modem.modem_gnss` |
| NAPT |  | `modem.share` |
| APN |  | `modem.apn` |
| PIN |  | `modem.sim_pin` |
| RX GPIO |  | `modem.rx_pin` |
| TX GPIO |  | `modem.tx_pin` |
| RESET GPIO |  | `modem.reset_pin` |
| Active: LOW, HIGH | Active | `modem.reset_high` |
| RESET DELAY |  | `modem.reset_time` |
| PORT |  | `modem.modem_uart` |
| Baudrate |  | `modem.baud_rate` |

## System

### System Setting

| Old label | Now | Setting |
|---|---|---|
| Host Name |  | `device.host_name` |
| LOCAL DATE/TIME, Time Update | The button sets the clock to the time of the browser, so the time need not be typed | - |
| NTP Host |  | `clock.ntp_server` |
| Auto REBOOT |  | `device.restart_every` |
| Time Zone |  | `clock.time_zone` |
| SYSTEM CONTROL: REBOOT, Factory Reset, Load Default | The same buttons. Factory Reset now also saves and restarts | - |

### Web Authentication

| Old label | Now | Setting |
|---|---|---|
| Web USER |  | `web_login.web_user` |
| Web PASSWORD |  | `web_login.web_password` |
| - | Language | `web.language` |

### Power Save Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `power.enable` |
| PWR GPIO |  | `power.power_pin` |
| Output Active: LOW, HIGH | Output Active | `power.power_high` |
| Sleep Interval |  | `power.sleep_time` |
| StandBy Delay |  | `power.standby_delay` |
| Power Mode |  | `power.power_mode` |
| Event Activate: Tracker | Tracker | `wait.wait_tracker` |
| Telemetry |  | `wait.wait_telemetry` |
| Weather |  | `wait.wait_weather` |
| IGate |  | `wait.wait_igate` |
| Digi |  | `wait.wait_digi` |
| WiFi |  | `wait.wait_wifi` |
| Status, Query | Removed: nothing ends these two, so the device would never sleep | - |

### Syslog

| Old label | Now | Setting |
|---|---|---|
| - | Enable | `syslog.enable` |
| - | Server Address | `syslog.server` |
| - | Server Port | `syslog.port` |
| - | Level | `syslog.level` |
| - | Logging page | `syslog.log_page` |

### Log File

| Old label | Now | Setting |
|---|---|---|
| Activate: Tracker | Tracker | `log.log_tracker` |
| IGate |  | `log.log_igate` |
| DIGI |  | `log.log_digi` |
| Weather |  | `log.log_weather` |
| Save to flash |  | `log.log_flash` |

### PATH USER Define

| Old label | Now | Setting |
|---|---|---|
| PATH_1 to PATH_4 |  | `own_path.own_path` |

### Display Setting

| Old label | Now | Setting |
|---|---|---|
| OLED/TFT Enable |  | `display.enable` |
| Flip Rotate |  | `display.flip` |
| TX Display |  | `display.show_sent` |
| RX Display |  | `display.show_heard` |
| Head Up |  | `display.head_up` |
| TFT Brightness |  | `display.brightness` |
| Popup Delay |  | `display.popup_time` |
| OLED/TFT Sleep |  | `display.off_after` |
| RX Channel: RF | RF | `display.show_radio` |
| RX Channel: Internet | Internet | `display.show_inet` |
| Filter DX |  | `display.popup_distance` |

### Display Setting: Filter popup display

| Old label | Now | Setting |
|---|---|---|
| Message |  | `display_filter.pass_message` |
| Status |  | `display_filter.pass_status` |
| Telemetry |  | `display_filter.pass_telemetry` |
| Weather |  | `display_filter.pass_weather` |
| Object |  | `display_filter.pass_object` |
| Item |  | `display_filter.pass_item` |
| Query |  | `display_filter.pass_query` |
| Buoy |  | `display_filter.pass_buoy` |
| Position |  | `display_filter.pass_position` |
| (new) | Mic-E | `display_filter.pass_mice` |
| (new) | Third party | `display_filter.pass_thirdparty` |

## System, Signed commands

### (new)

The old MESSAGE switch under AT-COMMAND CHANNEL ran commands of anybody who knew the call sign.
"Run signed commands" takes its place. System and MOD have a link to the page, and it is no tab of its own.

## DashBoard

### (new)

The page shows values and changes nothing. Everybody may read it without login, but the name
of the network under WiFi, which is a secret, only after login. The same is true for the cards of the
lights of VPN, PPPoS and MQTT, with addresses and the numbers of the modem: "Show" asks for the login. The row
Status of the PPPoS card stands there without it.
Call signs and the rest of what goes on the air are shown to everybody.


### Top row

| Old label | Now | Setting |
|---|---|---|
| Up Time |  | - |
| RAM(KByte) | Used, free and total. Before: free and total | - |
| PSRAM(KByte) | Used, free and total. Before: free and total | - |
| SPIFFS(KByte) | Used, free and total. Before: used and total | - |
| SD Card(MByte) |  | - |
| CPU(Mhz) |  | - |
| CPU.Temp |  | - |

### Power

Only on a board with a battery.

| Old label | Now | Setting |
|---|---|---|
| VBat(V) | A sensor row bound as VBAT on the page WX wins over the measurement of the board | - |
| (new) | IBat(A): the sensor row bound as IBAT on the page WX | - |
| (new) | Batt(%): the gauge of an AXP2101 | - |
| (new) | VSolar(V): the sensor row bound as VSOLAR | - |

### Sensors

| Old label | Now | Setting |
|---|---|---|
| (new) | The sensors in use with their newest values, without those that Power shows | - |

### Modes Enabled

| Old label | Now | Setting |
|---|---|---|
| IGATE |  | - |
| DIGI |  | - |
| WX |  | - |
| TRACKER |  | - |

### Network Status

| Old label | Now | Setting |
|---|---|---|
| APRS-IS | Also "RX only" if the server takes no packets of this call sign | - |
| VPN | VPN (connecting) until its server answers | - |
| PPPoS |  | - |
| MQTT |  | - |

### STATISTICS

| Old label | Now | Setting |
|---|---|---|
| RADIO RX |  | - |
| PACKET RX |  | - |
| PACKET TX |  | - |
| RF2INET |  | - |
| INET2RF |  | - |
| DIGI |  | - |
| DROP/ERR |  | - |

### GPS Info [View]

| Old label | Now | Setting |
|---|---|---|
| LAT |  | - |
| LON |  | - |
| ALT |  | - |
| SAT |  | - |

### Radio Info, Radio#2 Info

| Old label | Now | Setting |
|---|---|---|
| Frequency |  | - |
| Modem, Modem Mode | Modem | - |
| BW, Band Width | BW | - |
| SF/CR |  | - |
| Baud Rate |  | - |
| TX Power | TX Power (internal PA) | - |
| RX Gain |  | - |
| Fan |  | - |
| - | RX airtime (60 min) | - |
| - | CRC error | - |

### APRS-IS SERVER

| Old label | Now | Setting |
|---|---|---|
| HOST |  | - |
| PORT |  | - |

### WiFi

| Old label | Now | Setting |
|---|---|---|
| MODE |  | - |
| SSID | Behind the button "Show" | - |
| RSSI |  | - |

### Bluetooth

| Old label | Now | Setting |
|---|---|---|
| Master |  | - |
| NAME |  | - |
| MODE |  | - |

### LAST HEARD [RAW]

| Old label | Now | Setting |
|---|---|---|
| Time | The time of the device, as before | - |
| ICON |  | - |
| Callsign |  | - |
| VIA LAST PATH |  | - |
| DX |  | - |
| PACKET |  | - |
| RSSI | RSSI (dBm) | - |
| - | SNR (dB) | - |
| FreqErr | FreqErr (Hz) | - |
| - | Airtime (s) | - |
| Page of a station (opened by Callsign) | A window on the same page. For a station heard by radio it also has the airtime, the coding rate, signal statistics. On a phone it has the path, the packets, the frequency error and the airtime, which the table leaves out | - |

## MSG

### Message Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `message.enable` |
| My Callsign |  | `message.message_call` |
| TX Channel: RF, RF1 | RF1 | `message.via_rf` |
| TX Channel: RF2 | RF2 | `message.via_rf2` |
| TX Channel: Internet | Internet | `message.via_inet` |
| Encryption |  | `message.encrypt` |
| AES Key |  | `message.aes_key` |
| Send Retry |  | `message.retries` |
| Send Timeout |  | `message.ack_timeout` |
| PATH |  | `message.path` |

### CHAT MESSAGE

The same table and colours, with the oldest message first. It stands above the settings. A received message shows its number as the
sender wrote it, also with letters. TO, MSG and Send are below it. A hint appears when the text has more
than 67 bytes in the air, because other radios may cut it. The device still sends up to 255.


## File

### Total space, Used space, Listing directory

The space is above the list of the files.

### RAM LOG

| Old label | Now | Setting |
|---|---|---|
| RAM LOG, ROWS, OLDEST, NEWEST |  | - |
| VIEW |  | - |
| DOWNLOAD |  | - |
| CLEAR RAM LOG |  | - |

### SD Card (boards with a slot)

| Old label | Now | Setting |
|---|---|---|
| Type, Size |  | - |
| SD FILE NAME, SIZE(Byte), DATE TIME | The same table as the files in flash | - |
| DELETE |  | - |
| DOWNLOAD | Works again: the old button had no address in the device | - |

### Files

| Old label | Now | Setting |
|---|---|---|
| DIRECTORY | The name of a directory ends with /. Every file is in the first one | - |
| FILE NAME |  | - |
| SIZE(Byte) |  | - |
| DATE TIME |  | - |
| DELETE | Asks before | - |
| DOWNLOAD | On a phone: press the name | - |

### UPLOAD FILE

| Old label | Now | Setting |
|---|---|---|
| File |  | - |
| UPLOAD |  | - |

## About

### System Information

| Old label | Now | Setting |
|---|---|---|
| Hardware Version |  | - |
| Firmware Version |  | - |
| RF Module |  | - |
| ESP32 Model |  | - |
| Revision |  | - |
| Chip ID |  | - |
| Flash |  | - |
| - | PSRAM in Chip (eFuse). The PSRAM in the package of the chip, also when the firmware does not use it | - |
| PSRAM | Used, free and total. Before: free and total | - |
| FILE SYSTEM | Used, free and total. Before: used and total | - |
| - | Last Restart. Why the device started | - |
| - | Last Crash. The task, the build and the addresses of the last crash | - |

### Developer/Support Information

| Old label | Now | Setting |
|---|---|---|
| Author |  | - |
| Callsign |  | - |
| Country |  | - |
| Github |  | - |
| Youtube |  | - |
| Facebook |  | - |
| Chat |  | - |
| Sponsors |  | - |
| Donate |  | - |

### WiFi Status

| Old label | Now | Setting |
|---|---|---|
| Mode |  | - |
| MAC |  | - |
| Channel |  | - |
| TX Power |  | - |
| SSID |  | - |
| Local IP |  | - |
| Gateway IP |  | - |
| DNS |  | - |

### PPPoS Status (boards with a modem)

| Old label | Now | Setting |
|---|---|---|
| Manufacturer |  | - |
| Model |  | - |
| IMEI |  | - |
| IMSI |  | - |
| Operator |  | - |
| RSSI |  | - |
| IP |  | - |
| Gateway |  | - |

### Manual Firmware Update

| Old label | Now | Setting |
|---|---|---|
| File |  | - |
| Progress | The bar below the file | - |
| Support Firmware |  | - |
| Firmware UpLoad | Asks before. The page says when the device is back, or why the file was refused | - |

### OTA Online Firmware Update

| Old label | Now | Setting |
|---|---|---|
| Firmware File |  | - |
| Current Version |  | - |
| Status | The line above the buttons. It also has the reason of a failed download | - |
| Check New Version |  | - |
| Firmware Update |  | - |
