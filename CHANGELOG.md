# Changelog

What changed in the firmware, in short. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
[doc/release-notes.md](doc/release-notes.md) has the details, and what to check on a device after an update.
Released versions are on the [releases page](https://github.com/nakhonthai/ESP32APRS_LoRa/releases).

## Unreleased

Compared with `main` at `db96df86` (2026-12-20). The version number is still 0.9e.

This work was put into one commit. The documents name commits of its development, such as `aa6ad92`; those are not in
this repository.

### Before you update

- **Save a copy of the settings.** They are converted once at the first start, and an older version does not convert
  them back. Load the copy if you go back.
- **AT commands by APRS message are off** after the update, whatever the old switch was.
- **Every phone has to pair again once** if the Bluetooth PIN is used.
- **Log rows stay in RAM** and are gone after a restart. Check "Save to flash" on the page System for the old files.
- **The display goes dark** after the time in the settings, also on a busy channel.
- **Scripts:** AT commands refuse impossible values, and some old web addresses are gone. See "Removed".
- **Programs that read weather, MQTT or log data:** some units and values are different. See "Changed".

### Added

- New web pages with the old tabs and names, a dark theme, a layout for phones, and explanations in English or Thai.
  They use a JSON API under `/api/v1`. [web-ui-map.md](doc/web-ui-map.md) says where each old field is now.
- Signed AT commands over APRS, with the modes Off, Require signed and Insecure, and the script `tools/signed_at.py`.
  Risky settings are tried first and come back by themselves if nobody confirms them.
  See [signed-at-howto.md](doc/signed-at-howto.md).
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
  [architecture](doc/firmware-architecture.md) and how to [add a board, sensor or product](doc/firmware-extending.md)
  (both in Thai).

### Changed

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
  off with a full battery, and a restart waits for the frame on air.
- **USB, UART and Bluetooth:** lines lost on the USB port of the chip, AT replies in pieces, KISS frames written back to
  their TNC, and long lines cut over BLE.
- **WiFi and VPN:** the access point starts with its own name and password, the transmit power holds, and the station is
  rebuilt only when its gateway is silent.
- **Builds:** `esp32_c6_devkit` and `BV5DJ-board` build now. They never did before.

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

- **Tested on hardware:** the T-Beam S3 1W, with two boards for one hour as IGate and station. The last changes to the
  Bluetooth PIN are tested only on a computer. The other environments build, but were not tried on their boards.
- Bluetooth does not work on the classic ESP32 (`ttgo-lora32-v1_8MB`, `esp32-sh1106_8MB`).
- A phone that connects over Bluetooth and never pairs keeps other phones out while it is connected.
- A stronger open WiFi network with the name of yours can make the first connection fail.
- `firmware.factory.bin` of `ttgo-lora32-v1_8MB`, `esp32-sh1106_8MB` and `NAWS4-ESP32S3` names a flash that is too
  small. Upload with PlatformIO instead.
- The firmware takes about 21 to 24 KB more static RAM and about 5 % less flash (T-Beam S3 1W and T-Beam V1.2,
  compared with `aa6ad92`).
