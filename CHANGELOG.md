# Changelog

What changed in the firmware, in short. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
[docs/release-notes.md](docs/release-notes.md) has the details, and what to check on a device after an update.
Released versions are on the [releases page](https://github.com/nakhonthai/ESP32APRS_LoRa/releases).

## Unreleased

Compared with `main` at `db96df86` (2026-12-20), which is 0.9e. The proposed version number is 1.0a.

### Since release candidate 3

- Fixed: each ping of the gateway and of the Internet lost 40 bytes of RAM. Without memory a ping never ended.
- Fixed: the device could crash when the modem started over while the VPN was in use.
- Fixed: a format of the flash during a download, a file list or a row of the log could crash the device. The format
  is now refused as busy while the files are in use.
- Fixed: `AT+WIFI_SCAN` while the station looked for a network could use freed memory. It now answers
  `ERR: WiFi busy` then.
- Fixed: each move of the VPN to another link left one more timer running.
- A modem without an answer is found sooner. While it carries the traffic the Internet is asked every minute instead of
  every 10, and three silent answers in a row start the modem over. A start that gave no connection is tried again after
  1, 2, 5 and then each 10 minutes, not always after 10. With a refused SIM PIN, a SIM that asks for its PUK or invalid
  settings the wait stays 10 minutes.
- The card PPPoS on the dashboard says in a row Status what the modem is doing, why it is not online and when it tries
  again. `/api/v1/state` has `ppp_state`, `ppp_reason` and `ppp_retry`.
- About and the log show the last crash that the chip kept in flash: task, build, cause and addresses.
- The VPN has a setting MTU, also read from a `.conf` file. With 1280 an upload works over a mobile network that loses
  full packets.
- Fixed: the VPN moves to the modem when WiFi STA is turned off while the access point stays on. Before, the
  tunnel was lost until a restart.
- The tabs stand in four groups with a color each, with MSG next to the DashBoard.
- The dashboard shows the battery of a board that has one in a card Power: voltage, current, charge and solar voltage.
- A card Sensors on the dashboard shows the sensors in use. `/api/v1/weather` has `energy_rows`, the sensor rows of
  the battery and solar values.
- What is looked at stands above the settings: Weather now, the counters of INET2RF and the sensor readings.
- The tab Logging is now off until it is turned on (page System, `Logging page`). With it and Syslog off, the
  log lines are not kept and about 7 KB of RAM is free.

### Since release candidate 2

- VPN from a WireGuard `.conf` file, with the own public key on the page and a fix for a narrow Allowed IPs.
- The APRS symbols of LAST HEARD come from the device, and a button gives that table the whole width.
- Fixes from a review of the code: hangs, lost packets, settings after a file error, and stale data.

### Breaking changes

These parts are not backward compatible with `main`.

**FSK is always AX.25**

- G3RUH and GFSK send and receive AX.25, whatever **AX.25 Protocol** is set to, as APRS defines it. Plain text over
  GFSK is gone: a station that sends it is no longer heard, and it hears AX.25 from this device.

**Going back to an older version**

- The settings are converted once at the first start, and an older version does not convert them back. Its INA219
  readings are then 1000 times too large, those of an ADS1115 8000 or 16000 times, and counters by their sample time.
  It also drops the factors of the telemetry channels. **Save a copy of the settings before the update** and load that
  copy when you go back.

**Behavior after the update, without a change of yours**

| What | Before | Now | What to do |
|---|---|---|---|
| AT commands by APRS message | on for every station | off, whatever the switch was | Choose a mode on the page Signed commands |
| Phones paired with a Bluetooth PIN | stay paired | have to pair again once | Remove the device on the phone, then pair |
| Bluetooth PIN | did not protect the port | only paired phones can send and receive | Pair each phone |
| Bluetooth power | the setting had no effect | in dBm, starts at 9, the old number is not taken over | Set it again if you want less |
| Log rows | files in flash | RAM only, gone after a restart | Check "Save to flash" on the page System |
| Display | stayed lit on a busy channel | dark after the time in the settings | Set a longer time |
| Filter DX | had no effect | hides popups of stations farther away | Check the value, 0 shows all |
| Open WiFi networks | joined by itself | only the networks of the settings | Add the network with an empty password |
| APRS-IS messages to RF | all that pass the filter | only to stations heard on RF in the last 30 minutes | Nothing, or see the release notes |
| LAST HEARD | one row for a station and packet type | a row for each radio and one for the Internet, each with its own count | Nothing |
| Intervals below the limit of the web pages | used | raised to the limit | Check a beacon faster than 10 seconds |
| Radio in the power modes A and B | off on some boards | stays on and takes more current | Disable the radio, or use Mode C |
| T-Beam BPF, power of the radio chip | up to 20 dBm | 12 dBm at most | Nothing |

**AT commands**

- A value that is not possible answers `ERR` and changes nothing. Before, it was cut, rounded or set to 0. This also
  refuses a number in hexadecimal or with a unit (`AT+RF_SYNC=0x12`), a space before a number, a call sign with its
  SSID, and an empty name where one is needed.
- The order counts: a switch is refused before what it needs, such as `AT+EN_MQTT=1` before `AT+MQTT_HOST`.
- A `"` on one side only belongs to the value. Before, every `"` was cut out.
- `AT+AT_CMD_MSG=`, `AT+WX_TLM_INTERVAL` and `AT+IGATE_MONICALL` are gone.
- `AT+WIFI?` names the mode in use, with `STA` and `AP` the right way round.
- `AT+BT_POWER` is in dBm: -12, -9, -6, -3, 0, 3, 6 or 9.
- `AT+AT_CMD_BLUETOOTH=0` is obeyed now.
- Passwords, PINs and private keys answer `***` except on the serial port.
- Pins that the maker of a board has wired are refused until `AT+CUSTOM_WIRING=1`.

**Web addresses and scripts**

- The old pages take no forms any more. A GET of an old page such as `/radio` leads to the new one, and a script that
  sent a form uses `/api/v1/settings/...`.
- Gone without a new page: `/default`, `/delete`, `/format`, `/ota_url`, `/check_version`, `/sidebarInfo`, `/sysinfo`,
  `/aprsinfo`, `/symbol`, `/eventHeard` and `/eventMsg`. Use `/api/v1/files`, `/api/v1/device/...`,
  `/api/v1/dashboard`, `/api/v1/stations` and `/api/v1/messages`.
- `/upload` and `/update` need the login and answer in JSON. A refused firmware file gives status 500.
- A login has to use one `Authorization` header in the form of browsers and curl. After five wrong passwords the answer
  is 429, and a busy device answers 503 with `Retry-After`: try again later.
- On the WebSocket `/ws`, `snr` and `freqErr` are `null` for a packet that is not LoRa.

**Data that other programs read**

- Sensors: an INA219 gives A and W instead of mA and mW, and counters give pulses per second.
- APRS field `I` and the MQTT value `Current` stay in mA. They were 1000 times too small for a row that gave A.
- Values are rounded instead of cut, so a number can be one step higher. Old readings are left out.
- The TVOC of the CCS811 is about 4.5 times larger, because it is in ug/m3 now.
- A log file can have more than one header line, and its header names the unit of the sensor.
- The telemetry counters RF2INET and DROP count other things. See "Changed".
- Lines of the Bluetooth mode TNC2 end with LF, and a packet to send needs a valid TNC2 header. So does a line of an
  external TNC.

**Building the firmware**

- PlatformIO Core 6.2.0 and Python 3.11 are the oldest that work.
- An environment of your own needs `custom_board`, `custom_features` and `custom_sensors` instead of flags such as
  `-DHT_CT62`, `-DOLED` or `-DPPPOS`. The build stops and names the new option. See the
  [README](README.md#products-and-boards).
- Patches of `src/main.cpp`, `src/webservice.cpp` and most other old files do not apply any more.

**Still compatible:** settings files of older versions load, the partitions and the names of the firmware files are the
same, so an update over the web page works, and bookmarks of the old pages lead to the new ones.

### Added

- **Battery on the dashboard:** a board with a battery has a card Power with VBat, and IBat and VSolar from the sensor
  rows bound on the page WX, which are then also in the weather report on air. Batt(%) comes from the gauge of an AXP2101 only; it is
  never worked out from the voltage. NAWS4 counts as a board with a battery. `/api/v1/system` has `battery`, and
  `/api/v1/dashboard` has `battery_percent`.
- **VPN from a WireGuard .conf file:** choose the file on the page VPN, then save and restart. New settings Preshared
  Key, Keepalive and Allowed IPs, the state of the tunnel with the age of the last handshake, a Reconnect button and a
  warning when the tunnel overlaps the LAN. Guide: [WireGuard for gw.in.th](docs/wireguard-gw.in.th.md).
- The page VPN fills its fields with the values of the chosen file, and shows the own public key, which the server
  must be told.
- **Truncate Long Frames**, a setting of each radio for an SX127x with G3RUH or GFSK. Such a radio sends at most 64
  bytes without DIO1, and radio 2 always. A longer frame is not sent, as before; with the box ticked the information
  field is shortened and the frame is encoded again. The page Radio warns of the limit. Off by default.
- About shows "PSRAM in Chip (eFuse)": what the ESP32-S3 has in its package, also when the firmware is built without
  PSRAM. Other chips show `--`.
- NAWS4 can send its log to a syslog server by UDP, set on the page System; off by default. The log also tells whether
  the VPN server answers.
- The lights of the dashboard open a card with details, by mouse, tap or keyboard. PPPoS shows what the page About does.
- A button on the heading of LAST HEARD gives the table the whole width. The browser remembers it.
- The APRS symbols of LAST HEARD come with the firmware and no longer from aprs.nakhonthai.net, so they also show
  over HTTPS and without the Internet. [Where they come from, and their licences](docs/aprs-symbols.md).
- LAST HEARD shows the SNR and the airtime of a packet. The window of a station has the coding rate, the number of
  direct and digipeated frames, the range of RSSI and SNR. Radio Info has the airtime received in
  the last hour and a count of CRC errors, which is new for each radio. All in RAM only. `/api/v1/stations`,
  `/api/v1/station` and `/api/v1/statistics` carry the same values.
- NAWS4 has a new tab Logging that shows the debug log of the device as it is written, also with syslog off. It
  is turned on with `Logging page` on the page System.
- New web pages with the old tabs and names, a dark theme, a layout for phones, and explanations in English or Thai.
  They use a JSON API under `/api/v1`. [web-ui-map.md](docs/web-ui-map.md) says where each old field is now.
- Signed AT commands over APRS, with the modes Off, Require signed and Insecure, and the script `tools/signed_at.py`.
  Risky settings are tried first and come back by themselves if nobody confirms them.
  See [signed-at-howto.md](docs/signed-at-howto.md).
- A log in RAM that the page Storage, `AT+LOGSTAT` and `AT+LOGREAD` can read.
- `AT+RF_STATUS?` and `AT+RF1_STATUS?` tell what a radio does or waits for; `AT+POWERFSM?` tells the state of the
  power saving on the serial port.
- `AT+CUSTOM_WIRING` and the switch on the page MOD: the pins that the maker of a board has wired are fixed until you
  say that your board is wired in another way. The page shows free pins and pins with two users.
- A factor for each channel of position telemetry.
- The sensor types UV, sound level, snow and Other. An ADC pin can measure every type except rain.
- The environment `ht-ct62-buoy` for a buoy.
- `product/catalog.toml` and `tools/product.py`: the options `custom_board`, `custom_features` and `custom_sensors` of
  an environment say what goes into a firmware. Each board has a profile in `include/board/profiles`.
- More than 130 test suites that run on a computer, without a board.
- The README explains how to build and upload the firmware. New guides describe the
  [architecture](docs/firmware/architecture.md) and how to [add a board, sensor or product](docs/firmware/extending.md).
- All documents in `docs` are in English and in Thai (`_TH`). `atCommand_EN.md` is now `atCommand.md`.

### Changed

- The VPN looks up its server again when the uplink returns and after 5 minutes without a handshake. A failed setup is
  tried again after 2 to 60 seconds.
- NAWS4 builds the libraries of the core again and has about 17 KB more free RAM. It has no IPv6, and joins Wi-Fi only
  with WPA2 PSK or open, not with WPA3 only or WPA Enterprise.
- The web server uses `ESP32Async/AsyncTCP` 3.6.1.
- **Units:** each type of sensor has one unit. Current is in A and power in W (an INA219 gave mA and mW), and counters
  give pulses per second. Existing rows are converted, and the sensor page marks those to check.
- **Old readings** are left out of weather, telemetry, MQTT and logs. So is a GNSS fix older than 10 seconds.
- **Rounding:** weather and position telemetry are rounded to the nearest step instead of cut.
- **TVOC** of the CCS811 is converted to ug/m3 with the factor 4.5, which is an approximation.
- **IGate, APRS-IS to RF:** a message goes out only to a station that RF heard in the last 30 minutes, never for the
  device itself, and the same line not twice within 30 seconds.
- **IGate, RF to APRS-IS:** packets wait up to 25 seconds for a login. RF2INET counts what was written to the server,
  and DROP also counts what found no connection.
- **Bluetooth** starts in KISS mode on a new device. KISS frames of an app are sent on air like TNC2 packets.
- **Radio:** settings that do not fit together yet wait, and the radio keeps the old ones. An enabled radio stays on in
  the power modes A and B, so a packet can wake the device. That takes more current, which is not measured yet.
- **Mode B** stays awake while a computer is on the USB port of the chip itself.
- **T-Beam BPF:** the radio chip gives 12 dBm at most, as its amplifier needs. A higher stored power is lowered.
- **WiFi:** the device joins only the networks of the settings. An open network needs a station entry of its own.
- **Filter DX** has an effect now: a station farther away than this opens no popup.
- **Cause of the last restart:** on the page About and in the log, such as a user request, an update or a crash.
- **Restart at low memory:** below 40,000 bytes of free RAM on the ESP32 and ESP32-S3, not 60,000.
- **Rain history:** its 11.5 KB of RAM are taken only with a rain sensor.
- **Memory:** a new tab shows who has reserved how much RAM, and the stack of each task.
- **Memory on the web pages:** RAM, PSRAM and the file system show used/free/total, not some free and some used.
- **Build:** PlatformIO Core 6.2.0 and Python 3.11 or newer are needed. The larger boards use the fixed release
  Arduino 3.3.13 instead of the moving `stable`; the 4 MB boards stay on 3.1.3. NimBLE-Arduino is fixed to 2.6.0.
- **Code:** `src/main.cpp` went from 15,521 to 127 lines. The code is split into modules by domain, with one owner for
  each radio, bus, UART and setting.

### Removed

- `AT+WX_TLM_INTERVAL` and `AT+IGATE_MONICALL`, which never did anything, and `AT+AT_CMD_MSG=`. The question
  `AT+AT_CMD_MSG?` still works.
- The web addresses `/delete`, `/format`, `/ota_url` and `/check_version`. Scripts use `/api/v1/files` and
  `/api/v1/device/...`.
- The build flags of boards and features in `build_flags`, such as `-DHT_CT62` and `-DPPPOS`. The build stops and names
  the new option.
- The library `Queue`, and the libraries for the ADS1115, AHT20, SHT and DS18B20. The first three sensors have
  drivers of their own now; nothing used the last one.

### Fixed

- **Crashes and hangs:** WiFi switched off while data waits, a stack of the system that was too small at the start, a
  silent update server, an empty Bluetooth write, a line with a very long SSID, and APRS sentences that end too early.
- **Lost packets:** slots of the send queue were free again only after 60 seconds; frames were lost during a channel
  check, a radio setup or a chip that did not answer; good AX.25 and AIS frames were cut at a false end.
- **Digipeater:** a packet with a path of 7 or 8 hops wrote past the end of the path when the own call had to be added.
  With 7 hops it is added now; with 8 the packet is dropped.
- **WiFi and modem together:** names of servers were looked up at the name servers of the modem, which do not answer
  over WiFi. Each lookup failed after some 14 seconds, and the VPN got no address of its server.
- **NAWS4:** the supply of the gyro and of the RS485 module stayed on while the device rested, and each start logged
  errors for normal work of the power chip.
- **APRS:** many errors against APRS101 in Mic-E, compressed positions, weather, objects, telemetry and messages, among
  them wind from the north, 100 % humidity, temperatures below 0 F and speeds above 94 knots.
- **APRS-IS:** a dead connection is noticed, packets go out only after the passcode was accepted, the third-party form
  follows the rules, and senders with letters in the SSID are read.
- **Settings:** numbers keep all digits, a good file is never replaced after an error, a factory reset clears
  everything, the start does not change settings, and impossible values are put right.
- **Long uptime:** timers, sensor ages and the uptime keep working past 49.7 days.
- **Clock:** time from GNSS and `AT+TIME=` was up to a minute wrong.
- **Sensors:** 0 V of an ADS1115, temperatures below zero of the M701 and M702, the power of an INA219, the Modbus
  function of the PZEM-004T v3, and a failed chip that gave a reading.
- **Power:** the T-Beam V1.2 switches the right parts off, Mode C keeps the telemetry counts, a buoy no longer switches
  off with a full battery, and a restart waits for the frame on air. NAWS4 no longer drives the reset pin of its PMU
  when a radio is connected to it.
- **USB, UART and Bluetooth:** lines lost on the USB port of the chip, AT replies in pieces, KISS frames written back to
  their TNC, and long lines cut over BLE.
- **WiFi and VPN:** the access point starts with its own name and password, the transmit power holds, and the station is
  rebuilt only when its gateway is silent. The VPN starts the random numbers that its keys need, and a wrong private key
  no longer restarts the device. The light VPN is green only while the server answers.
- **Online update:** the page About calls a version new only when it is newer, not when it is another one.
- **Builds:** `esp32_c6_devkit` and `BV5DJ-board` build now. They never did before.
- **VPN, Allowed IPs:** a received packet is checked by its source. The library compared its destination, so with the
  address of one host everything sent to the device was dropped while the handshake still succeeded.
- **APRS, 256 bytes:** an information field of 256 bytes is accepted, as APRS101 allows.
- **PPPoS:** the reset pulse of the driver had the wrong level, so a modem with a reset pin could stay in reset.
- **72x40 OLED:** the sensor screen drew rows below the display. It shows four rows.
- **Waits and retries:** waits for the radio and sensors have a limit, failed tasks and Bluetooth start again, and
  Web, MQTT and syslog connections that stall or fail recover.
- **Settings and files:** a partition is formatted only when it is clearly erased, a setting that is left out keeps
  its value, and a factory image with wrong offsets or sizes is refused.
- **Bad input:** acknowledgements with a misplaced separator, Modbus replies with a wrong CRC, too long KISS frames,
  incomplete GNSS sentences and telemetry out of range are dropped.
- **Stale data:** old sensor values, altitude and time of the GNSS receiver are not reported or used for the clock,
  and a weather report that was refused is sent again with its rain.

### Security

- A factory reset and an upload need the login. A page of another web site can change nothing, and the text of a
  received packet cannot run as code in the browser.
- After five wrong web passwords a client has to wait. A login that somebody has overheard opens nothing, and LOG OUT
  ends it.
- With a Bluetooth PIN only paired phones can send and receive. After five wrong PINs nobody can pair until the PIN is
  changed.
- Passwords, PINs and private keys are told only on the serial port, and stay out of the log.
- No open WiFi network is joined by itself.
- The page MSG warns while the public message key of a new device is in use.

### Known limits

- **Tested on hardware:** the T-Beam S3 1W, with two boards for one hour as IGate and station, and a NAWS4 as IGate
  with PPPoS and a WireGuard tunnel. The last changes to the Bluetooth PIN are tested only on a computer. The other
  environments build, but were not tried on their boards.
- Bluetooth does not work on the classic ESP32 (`ttgo-lora32-v1_8MB`, `esp32-sh1106_8MB`).
- The coding rate of an SX126x, and with it the airtime of its frames, is not tried on hardware.
- A phone that connects over Bluetooth and never pairs keeps other phones out while it is connected.
- A stronger open WiFi network with the name of yours can make the first connection fail.
- Opened over HTTPS, as through a VPN hub, the live packets and GNSS views get no data: they use `ws://` on port 81.
- The firmware takes about 21 to 24 KB more static RAM and about 5 % less flash (T-Beam S3 1W and T-Beam V1.2,
  compared with the code before the split).
