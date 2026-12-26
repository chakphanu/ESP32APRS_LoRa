# Arduino core for the ESP32, ESP32-C3, ESP32-C6 and ESP32-S3.

# ESP32APRS LoRa Simple Project

ESP32APRS_LoRa is a Internet Gateway(IGate)/Dital Repeater(DiGi)/Tracker/Weather(WX)/Telemetry(TLM) with LoRa RF network in that is implemented for Espressif ESP32,ESP32-S3,ESP32C3 processor support.
 

## Feature
* Support (G)FSK Modem for D.I.Y
* Support GFSK9600(G3RUH) Modem for APRS(Test by Direwolf,VX8-DR,FTM-350,FTM-400DR TX Delay 100mS)
* Support AIS (Automatic Identification System) RX Only, IGate by APRS-CB recommend.
* Support APRS on AX.25 Protocol
* Support hardware: TTGO_LoRa32_V1,TTGO LoRa32(T3) V1.6,TTGO T-Beam V1.2,LILYGO T-Beam-S3 Supreme,T-Beam-S3 BPF,Heltec HTIT-Tracker,HT-CT62, Heltec LoRa V3 GPS,ESP32-Devkit and D.I.Y Mod GPIO
* Support APRS internet gateway (IGATE)
* Support APRS digital repeater (DIGI)
* Support APRS tracker (TRACKER)
* Support APRS Weather (WX)
* Support APRS telemetry (TLM)
* Support APRS Message (MSG)
* Support GNSS External mod select UART0-2 and TCP Client
* Support TNC External mod select UART0-2 and Yaesu packet
* Support APRS IGATE/DIGI/WX with fix position for move position from GNSS
* Using ESP-Arduino development on Visual studio code + Platform IO
* Support LoRa Chip SX1261,SX1262,SX1268,SX1273,SX1273,SX1276,SX1278,SX1279,SX1280,SX1281,SX1282
* Support Frequncy by LoRa Chip 137Mhz-1020Mhz
* Support monitor display information and statistices
* Support Wi-Fi multi station or WiFi Access point
* support Web Service config and control system
* support filter packet rx/tx on igate,digi,display
* support VPN wireguard
* support global time zone
* support PCF85063 RTC on the PMU I2C bus (NAWS4) to keep time between power cycles; the RTC is loaded at boot and updated from NTP/GPS
* support IP5306 PMU over I2C (aprs-lora-ht); the light-load auto shutdown is disabled at boot so the board keeps running at low current
* support web service auth login
* support BLUETOOTH BLE on the ESP32-S3. On the classic ESP32 (`ttgo-lora32-v1_8MB`, `esp32-sh1106_8MB`) Bluetooth does not work: the firmware never starts its serial port
* support PPPoS (PPP Over Serial GSM network)
* support MQTT
* support sending the log to a syslog server by UDP (NAWS4; off by default)
* support AT-Command config/ctl by channel UART,MSG,Bluetooth
* support Telemetry on IGate,Digi,Tracker
* support Automatic REBOOT by interval time
* display received and transmit packet on the LED and display OLED

## Hardware screen short
![LILYGO_T_BEAM_BPF](https://lilygo.cc/cdn/shop/files/LILYGO-T-Beam-BPF_1.jpg) ![LILYGO_T_BEAM_SUPREME](docs/LILYGO_T_BEAM_SUPREME.jpg) ![HTIT_Tracker](docs/APRS_LoRa_Heltec_HTIT_Tracker_Quaterwave.jpg) ![APRS_LoRa_VHF](docs/APRS_LoRa_VHF_DIY.jpg)

## Web service screen short
![Map_LoRa_VHF](docs/TEST_APRS_LoRa_VHF.jpg)
![screen_dashboard](image/ESP32APRS_Screen_Dashboard.png) ![screen_radio](image/ESP32APRS_Screen_Radio.png) \
![screen_mod](image/ESP32APRS_Screen_Mod.png)

## WIKI How to install firmware
* [How to install firmware for TTGO LoRa32 V1.0](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-install-firmware-for-TTGO-LoRa32-V1.0)
* [How to install firmware for LILYGO T‐Beam SUPREME (M)](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-install-firmware-for-LILYGO-T%E2%80%90Beam-SUPREME-(M))
* [How to install firmware for HELTEC HTIT‐Tracker](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-install-firmware-for-HELTEC-HTIT%E2%80%90Tracker)
* [How to install firmware for ESP32‐DevKit,DI](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-install-firmware-for-ESP32%E2%80%90DevKit,DIY)

## WIKI How to configuration
* [How to config WX:Weather Station Report](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-config-WX:Weather-Station-Report)
* [How to config Telemetry on IGate Digi Tracker](https://github.com/nakhonthai/ESP32APRS_LoRa/wiki/How-to-config-Telemetry-on-IGate-Digi-Tracker)


## Documentation

| Subject | English | Thai |
|---|---|---|
| AT commands | [atCommand.md](docs/atCommand.md) | [atCommand_TH.md](docs/atCommand_TH.md) |
| Release notes, and what to check after an update | [release-notes.md](docs/release-notes.md) | [release-notes_TH.md](docs/release-notes_TH.md) |
| Where the settings of the old web pages are | [web-ui-map.md](docs/web-ui-map.md) | [web-ui-map_TH.md](docs/web-ui-map_TH.md) |
| Signed AT commands by APRS message, step by step | [signed-at-howto.md](docs/signed-at-howto.md) | [signed-at-howto_TH.md](docs/signed-at-howto_TH.md) |
| Inside the firmware, for developers | [firmware/README.md](docs/firmware/README.md) | [firmware/README_TH.md](docs/firmware/README_TH.md) |

## Building the firmware

### What you need

- PlatformIO Core 6.2.0 or newer. `pio --version` shows it, `pio upgrade` updates it.
- Python 3.11 or newer inside the PlatformIO installation (`tomllib`). `pio system info` shows which one it uses.
- Internet access and several GB of free disk space for the first build. It downloads the compiler, Arduino
  and the libraries. Later builds of the same environment need no network.

### 1. Choose the environment of your board

| Environment | Board | Flash | Arduino | File name starts with |
|---|---|---|---|---|
| `lora-tracker` | APRS LoRa Tracker Rev. 1 (HT-CT62) | 4 MB | 3.1.3 | `LoRaTracker` |
| `ht-ct62` | Heltec HT-CT62 | 4 MB | 3.1.3 | `HTCT62` |
| `ht-ct62-buoy` | Buoy with the HT-CT62 | 4 MB | 3.1.3 | `HTCT62_BUOY` |
| `esp32c3-mini` | ESP32-C3 with a 72x40 OLED | 4 MB | 3.1.3 | `ESP32C3mini` |
| `ttgo-t1` | TTGO T1 | 4 MB | 3.1.3 | `ttgo-t1` |
| `ttgo-lora32-v1` | TTGO LoRa32 V1 | 4 MB | 3.1.3 | `TTGO_LoRa32V1` |
| `ttgo-lora32-v1_6` | LilyGO T3 V1.6 (SX1276) | 4 MB | 3.1.3 | `TTGO_LoRa32_V16` |
| `ttgo-lora32-v21` | LilyGO T3 V1.6.1, sold as V2.1 (SX1278) | 4 MB | 3.1.3 | `TTGO_LORA32_V21` |
| `ttgo-t-beam-v1_2` | LilyGO T-Beam V1.2 (SX1278) | 4 MB | 3.1.3 | `TTGO_TBeam_V12` |
| `ESP32_DIY_LoRa_GPS` | ESP32 devkit, own wiring, with GNSS | 4 MB | 3.1.3 | `ESP32_DIY_LoRa_GPS` |
| `BV5DJ-board` | Board of BV5DJ, with SD card | 4 MB | 3.1.3 | `BV5DJ-board` |
| `esp32_c6_devkit` | ESP32-C6-DevKitC, own wiring | 8 MB | 3.3.13 | `esp32_c6_devkit` |
| `ttgo-lora32-v1_8MB` | TTGO LoRa32 V1 with 8 MB | 8 MB | 3.3.13 | `ttgo-lora32-v1_8MB` |
| `esp32-sh1106_8MB` | ESP32 devkit with SH1106 | 8 MB | 3.3.13 | `ESP32SH1106_8B` |
| `t_beam_s3_supreme` | LilyGO T-Beam Supreme (SX1262) | 8 MB | 3.3.13 | `TBEAM_S3_SUPREME` |
| `heltec_V3_GPS` | Heltec WiFi LoRa 32 V3 | 8 MB | 3.3.13 | `HELTEC_LoRa32_V3` |
| `heltec_htit_tracker` | Heltec Wireless Tracker V1.1 | 8 MB | 3.3.13 | `HTITTracker` |
| `t_beam_s3_bpf` | LilyGO T-Beam BPF | 16 MB | 3.3.13 | `TBEAM_S3_BPF` |
| `t_beam_s3_1w` | LilyGO T-Beam 1W | 16 MB | 3.3.13 | `TBEAM_S3_1W` |
| `aprs-lora-ht` | APRS LoRa HT | 16 MB | 3.3.13 | `LoRaHT` |
| `aprs-lora-dongle` | APRS LoRa Dongle | 16 MB | 3.3.13 | `LoRaDongle` |
| `NAWS4-ESP32S3` | NAWS4 weather station | 16 MB | 3.3.13 | `NAWS4` |

For a board that is not in the table see [Building for another board](#building-for-another-board).

`NAWS4-ESP32S3` compiles the libraries of the Arduino core again (`custom_sdkconfig` in `platformio.ini`). Its first
build downloads ESP-IDF, takes longer and writes into the PlatformIO core folder; give it a folder of its own with
`PLATFORMIO_CORE_DIR` if other projects use the same platform.

### 2a. Build on the command line

Run the commands in the folder of the project. Replace `t_beam_s3_1w` with your environment.

```sh
pio run -e t_beam_s3_1w                # build
pio run -e t_beam_s3_1w -t upload      # build and write it to the board on USB
pio device monitor                     # serial monitor, 115200 baud
```

With more than one board on USB add `--upload-port /dev/ttyACM0` (Windows: `COM5`) to the upload, and
`-p` with the same port to the monitor. Without `-e`, `pio run` builds only `default_envs` of `platformio.ini`.

### 2b. Or build in Visual Studio Code

1. Install [Visual Studio Code](https://code.visualstudio.com/) and its extension `PlatformIO IDE`, then restart it.
2. `File` -> `Open Folder` -> select the folder of this project.
3. Choose your environment in the status bar at the bottom (`Switch PlatformIO Project Environment`).
4. Click (✔) to build. Connect the board to USB and click (→) to upload.

### 3. The files of a build

| File | Use |
|---|---|
| `.pio/build/firmware/<name>_V<version>.bin` | The application, for example `TBEAM_S3_1W_V10a.bin`. For an update on the web page of a device that already runs this firmware. |
| `.pio/build/<environment>/firmware.factory.bin` | Bootloader, partition table and application in one file, to write at address `0x0` of an empty board. Only the environments with Arduino 3.3.13 make it. |

The web pages are part of the application. There is no file system image to upload.

### Building environments of both Arduino versions

The two Arduino versions use the same package names, so PlatformIO replaces one with the other when you change
from one group of the table to the other. That takes time and needs the network again. Do not build both
groups at the same time in one PlatformIO folder. To keep both, give each group a folder of its own:

```sh
PLATFORMIO_CORE_DIR=~/.platformio-3.1.3  pio run -e ttgo-lora32-v1
PLATFORMIO_CORE_DIR=~/.platformio-3.3.13 pio run -e t_beam_s3_1w
```

See the [firmware architecture and module ownership guide](docs/firmware/architecture.md) before moving
code between modules.

## Products and boards

An environment in `platformio.ini` is a product. Its options say what goes into the firmware,
and `product/catalog.toml` says which macros, libraries and sources each part needs. Do not put
`-D` flags of a feature into `build_flags` or its libraries into `lib_deps`; the build stops
with a message when a flag of the catalog is there.

| Option | Meaning |
|---|---|
| `custom_board` | A header of `include/board/profiles`, without `.h`. Required. |
| `custom_features` | For example `log sh1106 bluetooth ppp`. `-vpn` leaves out what is on by default. |
| `custom_sensors` | `all` (the default), `none`, names, or `all -name`. |
| `custom_firmware_name` | The start of the file name. Without it: the name of the environment. |
| `custom_shipping` | `no` keeps the binary out of the release folder and leaves `version.json` alone. |

To see why each part is in or out, and what the build gets from it:

```sh
python3 tools/product.py explain ht-ct62
```

The libraries of a product are installed by its first build, or when an IDE indexes it, not by
`pio pkg install`. A later build needs no network. `tests/product/reduced.ini` is a product with
one I2C sensor that is not shipped:

```sh
python3 tools/product.py explain reduced_sensors -c tests/product/reduced.ini
pio run -c tests/product/reduced.ini -e reduced_sensors
```

## Building for another board

[docs/firmware/extending.md](docs/firmware/extending.md) has the steps, with examples, for
a new board, product, sensor or network provider.

The board profile `include/board/profiles/<name>.h` has the name of the board, the pins that the
maker has wired, the radio chip and the parts that need code of their own (`FW_HAS_...`). No
file asks for the name of a board; `tests/domain_layout` checks it. For a board that is not in
the list, choose one of these ways:

- Set `custom_board = own_board` in your environment. Nothing is known about the board then,
  the radio starts off, and you set the pins on the web page.
- Copy the profile that is closest to `include/board/profiles/<your_board>.h`, change it, and
  set `custom_board = <your_board>`. To add the board for everybody, also add it to the lists
  in `tests/product/test.py`, `tests/board_profile/test.py` and `tests/radio_drive/boards.py`.

What is soldered on a board is in its profile and not in `custom_features`: a NeoPixel
(`FW_HAS_PIXELS` and `.pixels`) and a PCF85063 clock (`FW_HAS_PCF85063`).

`custom_features = buoy` makes a buoy of a board. The role brings the wiring of the carrier that
it was made for (`include/board/profiles/buoy_carrier.h`), so the pins of that carrier replace
those of the board.

An environment of your own from an older version, with flags such as `-DFW_BOARD=ht_ct62`,
`-DHT_CT62`, `-DPPPOS` or `-DSTRIP_PIN=1`, moves to these options. The build stops with a message until it does.

## KISS frame format

Serial and Bluetooth KISS data frames normally omit the two AX.25 FCS bytes.
For a legacy TNC that includes a little-endian FCS, add `-DKISS_RX_WITH_FCS=1`
to the environment's `build_flags` in `platformio.ini`. This applies to all
KISS inputs and discards frames whose FCS does not match. KISS output always
omits the FCS. Run `tests/ax25/run-kiss.sh` on the host to test both modes.

## RAM usage (internal memory / heap)

Boards built with `-DBOARD_HAS_PSRAM` keep large runtime buffers in PSRAM so
that the internal RAM stays available for the network stack, WiFi/LWIP and TLS:

* packet queues (`pkgList`, `Telemetry`, `txQueue`, `msgQueue`) are allocated
  with `ps_malloc()` at boot,
* every generated web page uses `allocateStringMemory()`, which allocates from
  PSRAM and only falls back to the internal heap when PSRAM is exhausted,
* the 24-hour rain history (`weather.cpp`, 1440 entries) is allocated on demand
  in PSRAM instead of living in `.bss`.

If a PSRAM allocation fails, all of the above fall back to the internal heap
instead of dereferencing a NULL pointer.

Note: task stacks stay in internal RAM on purpose. A task whose stack lives in
PSRAM may not run while the flash cache is disabled (config/LittleFS/OTA
writes), which would make those operations unsafe.

## PPP (4G/LTE modem) teardown fix

The `lora-tracker`, `ht-ct62` and `ht-ct62-buoy` environments use the patched copy in
`lib_extra/PPP`. In Arduino-ESP32 3.1.3,
`PPPClass::end()` destroys the `esp_netif` **before**
calling `esp_modem_destroy()`. When PPP is restarted at runtime (for example
after `taskNetwork()` reports `PPP Ping Fail!`), a `NETIF_PPP_STATUS` event
posted from the modem task can arrive with the already freed netif and the
firmware aborts with:

```
assert failed: on_ppp_notify_phase esp_netif_lwip_ppp.c:158
(obj->base.netif_type == PPP_LWIP_NETIF)
```

The patched copy destroys the modem first. Arduino-ESP32 3.3.13 already uses
this order, so the newer environments use the framework's own PPP library
to match its `esp_modem` API. Keep the 3.1.3 copy outside `lib/` so it does
not override the framework library in those builds.

`custom_features = ppp` takes that copy on Arduino-ESP32 3.1.3 by itself. The other PPP
environments use pioarduino 55.03.313 (Arduino-ESP32 3.3.13).
When upgrading, check the modem API and the teardown order again.
`PPPOS_Start()` also keeps a 30 second minimum interval between restarts.

Run `python3 tests/ppp/check.py` to check the resolved PlatformIO configuration.
After a build, pass the environment name to check the actual header, source
and linker map. For example, run these commands from the project root.

```sh
pio run -e lora-tracker
python3 tests/ppp/check.py lora-tracker
pio run -e t_beam_s3_1w
python3 tests/ppp/check.py t_beam_s3_1w
```

## Reducing firmware size (optional)

The firmware is built with `-Os`, `-ffunction-sections`, `-fdata-sections` and
`-Wl,--gc-sections`, so unused code is already removed. If you need more free
flash (for example on 4MB boards that keep two OTA partitions), change the
`custom_features` of an environment in `platformio.ini`:

| Change | Approx. saving on ESP32-C3 | What is removed |
|---|---|---|
| add `-vpn` | 70KB+ | WireGuard VPN client (`esp_wireguard` + libsodium) and its web page |
| remove `ppp` | 46KB | PPP over serial (GSM/4G modem) support and `esp_modem` |
| One radio family only | up to 30KB | Unused RadioLib SX126x/SX127x/SX128x drivers |

OTA-by-URL and the
remote version check use a small built-in HTTP GET client, therefore only
`http://` URLs are supported (HTTPS is not available in these trimmed builds).

## APRS Server service

- APRS SERVER of T2THAI at [aprs.dprns.com:14580](http://aprs.dprns.com:14501), CBAPRS at [aprs.dprns.com:24580](http://aprs.dprns.com:24501)
- APRS SERVER of T2THAI ampr host at [aprs.hs5tqa.ampr.org:14580](http://aprs.hs5tqa.ampr.org:14501)
- APRS MAP SERVICE [http://aprs.dprns.com](http://aprs.dprns.com)

## Developer/Support Information

- Author:	Mr.Somkiat Nakhonthai
- Callsign:	HS5TQA,Atten,Nakhonthai
- Country:	Bangkok,Thailand
- Github:	[https://github.com/nakhonthai](https://github.com/nakhonthai)
- Youtube:	[https://www.youtube.com/@HS5TQA](https://www.youtube.com/@HS5TQA)
- TikTok:   [https://www.tiktok.com/@hs5tqa](https://www.tiktok.com/@hs5tqa)
- Facebook:	[https://www.facebook.com/atten](https://www.facebook.com/atten)
- Telegram: [https://t.me/APRSTH](https://t.me/APRSTH)
- TelegramID: @HS5TQA
- WeChatID: HS5TQA

## Donate

To support the development of ESP32APRS you can make us a donation using [github sponsors](https://github.com/sponsors/nakhonthai). \
If you want to donate some hardware to facilitate APRS porting and development, [contact us](https://www.facebook.com/atten). \
<a href="https://www.paypal.me/0hs5tqa0"><img src="https://github.com/nakhonthai/ESP32IGate/raw/master/blue.svg" height="40"></a> 

## ESP32 Flash Download Tools
https://www.espressif.com/en/support/download/other-tools

## Credits & Reference

- Thank you for support device hardware (LiLyGo T-Beam-S3 Supreme,T-Beam-S3 BPF,HTIT-Tracker,NiceRF Module) by Mr.Chakphanu [E24OUW](https://github.com/chakphanu)
- Thank you for all library from github

## HITH
This project implement by APRS text (TNC2 Raw) only,It not support null string(0x00) in the package.
