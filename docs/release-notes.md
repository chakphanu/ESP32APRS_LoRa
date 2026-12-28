# Release notes

[ภาษาไทย](release-notes_TH.md)

What changes for users, and what to check after an update. Newest first.

## Unreleased

### PPPoS: the card says what the modem is doing

- The card **PPPoS** of the DashBoard has a row **Status:** with the state (Off, Starting, Online, Stopping or
  Waiting), why the modem is not online, such as no SIM card or no answer of the modem, and the seconds to the next
  try. It is shown without login.
- For programs: `/api/v1/state` has `ppp_state` (`off`, `starting`, `online`, `stopping`, `waiting`), `ppp_reason`
  (empty, or a word such as `no_sim`, `no_network` or `link_lost`) and `ppp_retry` (seconds or `null`).
- Before the modem is started over, the VPN now stops sending through it, and takes the new connection when that
  stands.

### PPPoS: a silent modem is found within minutes

| | Before | Now |
|---|---|---|
| The Internet is asked over the modem | every 10 minutes | every minute, only while the modem carries the traffic |
| The modem is started over | after one silent answer | after three in a row |
| A start gave no connection | again after 10 minutes | again after 1, 2, 5, then each 10 minutes |

- If the Internet stays silent after a restart, the next restarts come after 3, 3, 5 and then each 10 minutes.
- With a refused SIM PIN, a SIM that asks for its PUK or invalid settings the wait stays 10 minutes. Each start tries the
  PIN once, and a SIM locks itself after three wrong ones. Correct a wrong PIN soon.
- One ping a minute is some 5 MB of mobile data in a month.

### VPN: the tunnel follows the modem when WiFi STA is turned off

On a device with a modem and the access point on, turning WiFi STA off left the tunnel on a link that was gone,
until a restart. Now it moves to the modem (PPP) in a few seconds, and a move that finds no link is tried again
every 10 s. To check after the update: turn WiFi STA off and look for a new handshake at the server. Keep a way to
reach the access point of the device while you try it.

### DashBoard: the battery

- Only a board with a battery: T-Beam S3 1W, BPF, Supreme and V1.2, Heltec V3 and Wireless Tracker, APRS LoRa HT, the
  buoy and NAWS4. The values are in a card **Power** above LAST HEARD.
- **VBat(V)** is what the board measures. **IBat(A)** and **VSolar(V)** need a sensor, such as an INA219: bind its row
  as **IBAT** or **VSOLAR** on the page WX. A row bound as **VBAT** wins over the measurement of the board, and
  NAWS4 needs it, because the board measures no battery itself.
- What is bound on the page WX is also in the weather report that goes on air and to APRS-IS.
- **Batt(%)** is the gauge of the AXP2101 (BPF, Supreme, V1.2). Other boards show none: a number worked out from the
  voltage would be wrong.
- The sign of IBat is that of the sensor, so it depends on how it is wired. To have charging positive and discharging
  negative where it reads the other way round, set **b** of **Factor** to -1 for that row on the page SENSOR.

### DashBoard: the sensors, and values above settings

- A card **Sensors** above LAST HEARD shows the sensors in use with their newest values; an old one is marked. It is
  there when a sensor is on. A row that **Power** shows is not repeated.
- On the pages WX, IGATE and SENSOR, what is looked at stands above the settings.

### VPN: set up from a WireGuard .conf file

- The page VPN has a choice **Setup**: **.conf file**, **Free service** or **Manual**. Nothing of the choice is stored;
  the page tells it from the stored values.
- Choose the standard `.conf` file of wg-quick, then **Save and restart**. The browser reads the file and checks it,
  asks once, saves the values and restarts the device. A file or value that is refused changes nothing.
- One `[Peer]` and one IPv4 network in `AllowedIPs` are taken, and a server name of up to 31 characters. IPv6 entries
  are left out. `DNS`, `ListenPort`, `Table`, `PreUp`, `PostUp` and the like are not used, and commands never run.
- Three new settings: **Preshared Key**, **Keepalive** (seconds, 0 is off) and **Allowed IPs** (empty is every address,
  as before). An update leaves them empty or 0, so a working tunnel stays as it is.
- A new setting **MTU** (576 to 1420 bytes, 0 is 1420 as before), also taken from the line `MTU` of the file. Use 1280 if
  an upload through the VPN stops, as on a mobile network that loses full packets.
- The other fields stand under **Manual fields**.
- The page shows the state of the tunnel, the age of the last handshake and a warning when the network of the tunnel
  overlaps that of the device. **Reconnect** sets the tunnel up again without a restart.
- The device looks up the name of the server again when the network under the tunnel comes back, and when there has
  been no handshake for 5 minutes. A setup that fails is tried again after 2 s, then after twice the wait, up to 60 s.
- There is still one tunnel. A change of the settings takes effect after a restart. If you open the pages through the
  present VPN, that page is lost when you replace it. With another server, the addresses of the free service stop
  working.
- The private key goes to the device over plain HTTP, as when it is typed in. Do it in a network that you trust.
- For programs: `/api/v1/state` has `vpn_state` (`off`, `waiting`, `connecting`, `online`, `offline`, `no_address`,
  `bad_key`), `vpn_handshake` (seconds or `null`) and `vpn_overlap`. `POST /api/v1/device/vpn` reconnects, and
  `GET` of it gives `public_key`, the own public key.
- Guide: [WireGuard for gw.in.th](wireguard-gw.in.th.md).

### DashBoard: a row for each radio and one for the Internet

- This changes how LAST HEARD counts. A row is now a call sign, object, packet type and radio. A station heard on RF1,
  on RF2 and from APRS-IS (also from a TNC or by KISS) has a row for each, with its own packet count.
- Before, there was one row. A copy from APRS-IS replaced the signal values of the radio, and a packet of the radio did
  not replace a row from APRS-IS.
- The table has 20 rows, 30 with PSRAM, so it fills sooner. A new row for the Internet takes a free row, else the
  oldest row from the Internet, and only without one the oldest row of a radio. So much APRS-IS traffic cannot push the
  stations of the radios out. The display of the device can show a call sign twice.

### DashBoard: the APRS symbols come from the device

The pictures of LAST HEARD were loaded from `http://aprs.nakhonthai.net`, which has no working HTTPS. A page opened
over HTTPS, as through a VPN hub, showed none. They are in the firmware now, as one file of about 26 KB, and no
browser asks another site for them. They are the set of [hessu/aprs-symbols](aprs-symbols.md), so some look a
little different. Overlay characters are not drawn, as before.

### DashBoard: how a packet was received

- LAST HEARD has two new columns for the latest packet: SNR (dB) and Airtime (s). A phone shows SNR only; the airtime
  is in the window of the station. `--` means the radio did not tell the value, such as the SNR outside LoRa. `-` means
  that the packet did not come by radio.
- Airtime is worked out, not measured: from the length on air, SF, BW, our preamble length and the coding rate in the
  header of the packet. The preamble of the sender is taken to be ours. Only LoRa has it. The coding rate comes from an
  SX127x or SX126x chip; an SX128x shows `--`. The coding rate of an SX126x is not tried on hardware yet.
- The window of a station also has the airtime and the coding rate of the latest packet. For a station heard by radio
  it has the number of direct and digipeated frames, the minimum, average and maximum of RSSI and SNR, the total airtime.
- A digipeated packet (with a `*` in the path) has the signal of the digipeater. It is counted, and left out of
  the minimum, average and maximum. A third-party packet heard by radio counts for the gateway that sent it.
- The statistics are for each sending station and radio, not for each packet type. They are kept for 20 stations, 30
  with PSRAM; the one heard longest ago makes room for a new one. They are in RAM only (about 3.5 KB, 5 KB with PSRAM)
  and empty after a restart. There is no setting.
- Radio Info has `RX airtime (60 min)`: the airtime of the frames received in the last 55 to 60 minutes, in seconds and
  as a part of an hour. What the device sends itself is not in it. FSK and AIS frames have no airtime: after one it
  shows `--`. If only some frames tell their airtime, the number is too low.
- Radio Info also has `CRC error`, a new count for each radio since the start. Only LoRa frames are counted.
- For programs: `/api/v1/stations` has `snr`, `airtime` (ms) and `coding_rate` (5 to 8 for 4/5 to 4/8), each `null`
  when unknown. `/api/v1/station` has them too, and `signal` for a station heard by radio. `/api/v1/statistics` has
  `radios` with `rx_airtime` (ms) and `crc_errors`.

### Digipeater: a full path is dropped

Where the digipeater adds its call to a path (destination SSID trace, TRACEn-N) and the path has 8 hops already, the
packet is dropped and counted as dropped. Before, it wrote past the end of the path, which could garble the packet or
crash the device. A path of 7 hops takes the call as intended.

### FSK is always AX.25

APRS over FSK is defined on AX.25 frames. G3RUH and GFSK now send and receive AX.25, whatever **AX.25 Protocol** is set
to, and the page Radio hides the setting for these modes. Plain text over GFSK is gone: a station that still sends it is
not heard, and it has to switch AX.25 on. LoRa is not changed.

### FSK on an SX127x: a long frame can be cut instead of dropped

An SX127x sends at most 64 bytes in G3RUH and GFSK when it cannot be refilled during the transmit: radio 1 without
DIO1, and radio 2 always. A longer frame is not sent and counts as dropped. This stays the default.

- The new setting **Truncate Long Frames** of each radio sends such a frame with a shorter information field instead.
  The call signs and the path stay, and the frame is encoded again, so a receiver accepts it. As much as fits is kept,
  and the log says how many bytes were cut. If not one byte of information fits, the frame is dropped.
- Little is left. With plain letters as information: 43 bytes with GFSK and 36 with G3RUH without a path, 29 and 22 with
  two digipeaters. Other contents can differ by some bytes.
- A cut weather, telemetry or message packet can be read as a wrong value, and a cut message loses its number and is
  not acknowledged. A character of several bytes, such as a Thai one, can be cut in the middle.
- The page Radio shows the setting and a warning only where the limit holds: an SX127x in G3RUH or GFSK, for radio 1
  only when no DIO1 pin is set. LoRa and other chips are not changed.

### NAWS4: the core libraries are built for this station

- About 17 KB more RAM is free. The build of NAWS4 compiles the libraries of the Arduino core again, without what this
  station does not use.
- NAWS4 has no IPv6 any more.
- NAWS4 joins a Wi-Fi network only with WPA2 PSK or an open network. It does not join a network that offers only WPA3,
  for example some hotspots of a phone, and no network with a login of a user (WPA Enterprise). A network that offers
  WPA2 and WPA3 works as before.
- To build it, the computer needs the Internet at the first run: PlatformIO downloads ESP-IDF. The new libraries are
  written into the PlatformIO core folder. Another project there with the same platform builds its libraries again, so
  give each a folder of its own with `PLATFORMIO_CORE_DIR`.

### NAWS4: the log goes to a syslog server

- The page System has a card Syslog. It is off by default. With it on, every line of the log goes to the serial port as
  before and also by UDP to your server, as RFC 5424 with the facility local0 and the time in UTC. Level chooses the
  least important lines that are sent. Only the firmware of NAWS4 has this.
- The lines are not encrypted, so keep the server in your own network. UDP can lose lines. A line longer than 223
  characters is cut. The report of the chip, which the core prints at the start, is on the serial port only.
- The device keeps the last 24 lines. After a start it keeps the first 24 instead, until all of them are sent or
  Syslog is known to be off, at most for 120 seconds. Later, for example without an uplink, new lines push out the
  oldest ones; the last 8 errors, warnings and information lines stay longer, cut at 127 characters.
  `[syslog] N lines lost` says how many lines, of any level, are gone.
- To see the lines on a Linux PC, set Server Address to that of the PC and Server Port to 5514, allow UDP 5514 in its
  firewall, and run:

```sh
python3 -c 'import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("", 5514))
while True:
    print(s.recv(1024).decode(errors="replace"), flush=True)'
```

  To keep them, `rsyslog` can take them with `module(load="imudp")` and `input(type="imudp" port="5514")`.

### NAWS4: the page Logging shows the log of the device

- A new tab, Logging, shows every line of the debug log while it is written, also when Syslog is off. It needs the
  login. Only the firmware of NAWS4 has it.
- **The tab is off at first**, also after an update. Turn on `Logging page` on the page System; the tab comes at
  once and shows the lines from then on. Turning it off hides the tab.
- The device keeps the lines (about 7 KB of RAM) only while `Logging page` or Syslog is on. After both are off, a
  restart gives that RAM back.
- The device keeps only the last seconds of the log, so the browser collects the lines, up to 5000, while the page is
  open. Errors, warnings and information lines stay longer in the device. All is lost at a restart.
- A repeated error, warning or information line stands once, at its last time, with how often it came (x3).
- The page filters by level and by a word, pauses, clears and downloads what it has as a text file. A row tells when
  lines were missed or the device restarted.
- The log can hold the names of networks and the position. An open page counts as use, so the device does not go to
  standby. The page needs about 1.4 KB of RAM.

### VPN: the log tells whether the server answers

The log says when the VPN server answers, when the connection is lost, and that there is no answer, with the name and
the port of the server. This one comes after a minute, then less often, down to every ten minutes. It never writes a key.

### NAWS4 with a radio on GPIO 3

- GPIO 3 is the reset pin of the PMU. Some boards have DIO1 of an SX1262 there. If the PMU did not
  answer at the start, the firmware drove this pin against the radio. Now it reads the settings first,
  and leaves the pin alone if one of the two radios has it.
- Other NAWS4 boards still switch the PMU off and on in that case.

### Bluetooth: wrong PINs are limited, and a new PIN and the power hold at once

- After 5 wrong PINs no new phone can pair until the PIN is changed. The wrong ones are counted from
  one change of the PIN to the next, also across restarts and sleep. Before, the PIN could be guessed
  without a limit. Phones that have paired still connect.
- A phone that paired with an old PIN is forgotten, also when the PIN was changed while Bluetooth was
  off, by a factory reset or by a restored settings file. After this update every phone has to pair
  again once.
- In the KISS mode a packet of an app with less than 5 characters of information is sent too.
- A new PIN is used at once, not after a restart. Every phone is disconnected. Remove the device
  from the Bluetooth list of the phone and pair again.
- The transmit power of Bluetooth can be set on the page WiFi and with `AT+BT_POWER`, in dBm from
  -12 to 9. The old number had no effect and is not taken over. Without a change it stays at 9 dBm,
  the power that was used until now.

### No crash when WiFi is switched off while data is waiting

Data that had arrived over WiFi but was not read yet could crash the device when WiFi was switched
off or connected anew. This concerned APRS-IS, MQTT, GNSS over TCP and downloads of the web pages.

### Lines lost on the USB port, and a newer PlatformIO

The boards that were on Arduino 3.3.6 are now built with Arduino 3.3.13. On boards whose USB port is
that of the chip itself, answers and data on that port could be lost or come late while the log was
writing to it. In the test on a T-Beam S3 1W none is lost any more. A line of the log can still be
interrupted by data. The free memory is about 3 KB less.

To build the firmware yourself you now need PlatformIO Core 6.2.0 or newer (`pio upgrade`).

### An app in KISS mode over Bluetooth can transmit

A frame that an app sent in the KISS mode was taken for a received one: it came back to the app and
went on air only when the digipeater repeated it. It is now sent like a packet of the TNC2 mode, by
the switches RF1, RF2 and Internet of the IGate page. RF1 is off in the factory settings, so switch
it on to transmit what an app sends. Such a frame is no longer digipeated or listed as received.

### An external TNC in KISS mode does not get its own frames back

A frame from the serial port in KISS mode was written back to the same port, where a TNC could
transmit it again. It is still treated as received, as before.

### Apps find the device by its Bluetooth service

With a Bluetooth name of more than 8 characters, such as the factory name, the device did not
advertise its service, and an app that looks for the service did not list it. The name is now sent
in the scan response, so both are visible.

### No open WiFi network is joined by itself

When none of its networks was in reach, the device joined any open network around. It now joins
only the networks of the settings, also none that is open but has the name of a network with a
password. An open network that an older version joined is not joined again. To use an open
network, enter its name as a station with an empty password.

### A Bluetooth PIN now protects the BLE port

With a PIN set, a phone that had not paired could still send, in TNC2 mode on the air and in the
AT mode as commands, and receive. Now only a phone that has paired with the PIN can. Pair once
when the phone asks for it; a phone that had paired with the PIN keeps working. If the phone was
paired before the PIN was set, remove the device in the Bluetooth settings of the phone and pair
again. Some apps have to be connected again after the first pairing. Without a PIN nothing changes.

### The own WiFi network starts with its own password

When WiFi started, the device could show the network of the last settings, or one without a
password, for less than a tenth of a second before its own. It now starts with the name and the
password of the settings.

### A long press on the WiFi page always counts

The button that switches WiFi off or on sometimes only showed WiFi BUSY, because the network was
at work for some milliseconds. It now waits up to a second.

### Mode B stays awake while a computer is on USB

On boards whose USB port is that of the chip itself (ESP32-S3, C3 and C6) the device no longer
enters the light sleep of mode B while a computer is connected to that port. The sleep could
take the port away until the cable was plugged in again. A charger or a power bank does not
count, so the device sleeps there as before, and a board with a USB-UART bridge is not
affected. `AT+POWERFSM?` shows `reason=UsbHost`. Connect the cable while the device is awake;
a computer plugged in during a sleep may need the cable plugged again.

### Bluetooth stopped after an empty write

A phone or any other device that wrote an empty value to the BLE port could stop Bluetooth
until the next restart. An empty write is now ignored. In the Bluetooth mode None the second
write stopped it the same way; what arrives in that mode is now read and discarded.

### TNC2 over Bluetooth reads lines

In the TNC2 mode a packet now ends at CR or LF, or after a second without a byte from an app
that sends neither. Before, two packets sent shortly after each other became one. Only a line
with a `SOURCE>DESTINATION:information` header goes on air, so the bytes of a KISS app are no
longer transmitted as text.

### Received packets to a phone over BLE

A line of the TNC2 mode now ends with LF, so apps that read lines, such as APRSdroid, see it.
A line or KISS frame that is longer than one notification is sent in parts; before, BLE cut
the rest off.

### Bluetooth starts in KISS mode on a new device

The factory setting of the Bluetooth mode is now KISS instead of TNC2, which fits the UUIDs
that the device offers. Saved settings keep their mode.

### The age of a sensor value on the web page

The age on the sensor page began again from 0 after 49.7 days for a sensor that had stopped
answering. It now keeps counting.

### A frame to send dropped at SF12 with a narrow bandwidth

At SF12 and 31 kHz or less the longest frame takes about a minute, and a frame to send that
waited for a reception could reach its age limit of 60 s and be dropped. After 50 s it no longer
waits, although this may cut a very long frame that is being received.

### A frame lost after a long quiet time

After 15 minutes without a received frame the radio is set up again. In LoRa mode that could cut
a frame that was just coming in. The setup now waits for the end of the frame, never longer than
the longest frame takes at the current settings.

### A frame lost when the station had something to send

In LoRa mode the station could begin its channel check, or its own transmit, while another frame
was still coming in, and that frame was lost. It now waits for the end of the frame first. The
wait is never longer than the longest frame takes at the current settings, so noise cannot keep
the station from sending.

### A start that could end in a crash

A start of a two-core board (ESP32, ESP32-S3) could end in a crash and another restart while the
radio set up its interrupt, because a small stack of the system overflowed. That stack is larger
now, which takes 2 KB of memory.

### Web pages after switching WiFi on

When the device started with WiFi off and WiFi was switched on later, the web pages stayed
closed until the next restart. They open now as soon as WiFi is on.

### A dead sensor stays missing

A sensor that stopped answering could count as fresh again after 49.7 days of uptime, and its
last value was sent once more. It now stays left out until it gives a new reading.

### AIS messages that were cut short

In AIS mode a good message could be cut short or lost when a part of it looked like its end.
A message now ends where its sender ends it.

### DROP after a buoy slept on an empty battery

Packets that still waited to be sent when a buoy went to sleep on an empty battery were not
counted. They now count as DROP in the next telemetry report.

### The uptime on the web pages

The uptime on the dashboard began again from 0 after 49.7 days. It now keeps counting, from the
start of the device like the one on the display.

### The cause of the last restart

The page About and the log tell why the device started: a request of a user (web or AT command), a firmware update, the
restart timer, low memory, power on or the reset button, a low supply voltage, a crash or a watchdog. The chip cannot
tell power on from the reset button. `unknown software restart` means that no reason was stored, as after the first
update to this version. In `/api/v1/device/about` it is `start_cause`.

Last Crash on the same page shows what the chip kept in flash of the last crash: the task, the build, the cause and the
addresses for `addr2line` with the `.elf` file of that build. It stays over restarts and updates until the next crash.
After a crash the log has it too. Boards with 4 MB of flash have no room for it and show `-`. In the API it is
`last_crash`.

### Restart at low memory

The ESP32 and ESP32-S3 restart by themselves when less than 40,000 bytes of RAM are free at three looks, 10 s apart.
Before, the limit was 60,000. For the ESP32-C3 and C6 it is still 80,000.

### The memory of the rain history

The weather report takes the 11,520 bytes for the rain of the last 24 hours only when a sensor is set for Rain. Before,
every station with a weather report gave this memory away.

### The new page Memory

The tab Memory shows who has reserved how much RAM, and is renewed every 10 seconds. It has a bar for the whole
RAM of the chip (code in RAM, fixed data, heap used and free, and the rest for caches and the system), the heap with
its lowest free value since the start, its largest free block and the free memory below which the device restarts, a
list of the owners by size, and for each task how much of its stack was used at the worst moment. The stacks are
measured once a minute, those of the system only while the page is open.

Each owner stands with the size that it has really reserved: Fixed is a static object, Heap and PSRAM are blocks. What
the device cannot tell the owner of is shown as Unknown. Among it is what WiFi, the modem, the VPN, the connections
and the web server take, because the framework is built without heap tracing.

### The power chip of the NAWS4 (AXP152)

The driver switched the outputs DLDO1 (gyro) and DLDO2 (RS485 module) with the bits of ALDO1 and ALDO2, so these two
stayed on while the device rested. They go off now, as the data sheet says. The supply of the RS485 port is set to 5 V;
before, the driver refused that and the chip kept its own value, which is 5 V too. Each start wrote some errors into
the log for normal work of this chip (`setRegisterBit`, `Mistake ! LDO0 maximum output voltage`). They are gone or at
level Debug.

### Names of servers with WiFi and a modem

The system has one list of name servers for all links, and the link that comes up last writes it. With WiFi and the
modem up, names were asked at the servers of the mobile network, but over WiFi, where they do not answer. Each lookup
stopped the network task for some 14 seconds and failed: for the VPN, APRS-IS, MQTT and syslog, if their server is set
by name. Each link keeps its own name servers now, and those of the link that carries the traffic are used.

If the address of the VPN server is not found, the log says so (`VPN: no address found for ...`), and the device asks
again after 2 seconds, then after twice the wait, up to 60 seconds. Before, it tried only once a day.

### The memory on the web pages

RAM, PSRAM and the file system show used/free/total now, and the pages say so. Before, RAM and PSRAM showed
free/total beside a file system with used/total, without a word about it. All of them count 1024 bytes as one KByte; RAM used 1000. The total of the RAM is
the heap, what is left of the RAM of the chip after the caches, the code and the fixed data. In `/api/v1/dashboard` the value `ram` is still the free part.

### The VPN light on the dashboard

The light VPN was green as soon as the tunnel was set up, even if its server did not exist. It is green now only
if the server has answered in the last 210 seconds. Until then it shows "VPN (connecting)" in amber. In
`/api/v1/state` this is `vpn_waits`, and `vpn` means connected.

### Cards at the lights of the dashboard

Rest the mouse on a light under Modes Enabled or Network Status, and a card with its details opens. PPPoS shows the
same values as PPPoS Status on the page About, WX the present weather. A click or a tap keeps the card open until
the next one or Escape. The cards of VPN, PPPoS and MQTT need the login: they are filled at once if this tab of the browser has logged
in, and after "Show" otherwise. Call signs are no secret, so `/api/v1/dashboard` gives them to everybody now, as `igate_call`,
`digi_call`, `tracker_call` and `wx_call`, with the names of the objects and the settings of these cards.

### New web pages

The pages have the same tabs and names as before, in softer colors, with a dark theme and a layout for
phones. The tabs stand in four groups with a color each: DashBoard and MSG, the station, the network and the
device. [web-ui-map.md](web-ui-map.md) says where each old field is now. The browser
keeps the pages, so they open faster, and they no longer ask for the login to look at the dashboard.

- The menu beside Theme chooses the language of explanations, warnings and errors: English or Thai.
  The names of settings, pages and buttons stay English. The choice is stored in the device and
  counts for everybody who opens its pages, so it needs the login. "Auto" follows the browser.
- A field with a wrong value is marked and explained, and nothing of that section is saved.
- The addresses of the old pages lead to the new ones. `/delete`, `/format`, `/ota_url` and
  `/check_version` are gone; scripts use `POST /api/v1/files` and `/api/v1/device/update`,
  and read the result of a format or an update from `/api/v1/device/job`.
- A server that is slow or silent no longer restarts the device when it looks for a new version.
  The page About offers a version only when it is newer. Before, it called every other one new, an older one too.
  A download that broke off is never installed.
- After five wrong passwords a client has to wait before the next try, first 2 seconds and at last
  a minute (status 429). Pages that are logged in go on.
- LOG OUT works every time. A login that somebody has overheard on the network opens nothing: each
  request counts once, for its own address, and a login is renewed after an hour without a question.
- Two ways around this are closed: a login header of an unusual form could be used again, from
  another address too. The device now takes one `Authorization` header, in the form of browsers
  and curl (`--digest` or `-u`); a script that writes the header in another way gets status 401.
- The MSG page warns while Encryption is on with the key of a new device. That key is public. The
  device does not change it by itself.
- `/update` now answers with status 500 and the reason if it refuses a firmware file, and
  with 200 before the restart if it installs one. `/upload` and `/update` answer in JSON like
  `/api/v1`: `{"done":"..."}` or `{"error":"..."}`, each with a `code` that stays the same when
  the words change.

### AT commands by APRS message: Off, signed or insecure

The old switch MESSAGE let every station run AT commands, and it was on by default. After the
update no command from a message runs, whatever the switch was. The page Signed commands has
the new setting "Commands by APRS message":

- Off: every message is only text. This is the default.
- Require signed: only commands with your signature run. See [signed-at-howto.md](signed-at-howto.md).
- Insecure (no identity check): commands of every station run, as before but with a list of allowed
  commands and with limits. Call signs can be faked, so use it only for a short test. The web pages,
  the display and the serial port warn as long as it is on. A stranger can cut off the radio and
  APRS-IS for good, and a device without Wi-Fi then needs somebody at the device. What makes the
  device send more, such as the intervals, or switches a radio on or off or to another mode needs a signature.
  Save your own settings before you switch it on: a restart by a stranger drops what is not saved.
  A setting that you change yourself ends a trial of a stranger first, so it stays.

Insecure and Require signed need a web password of your own. Loading a settings file and a
factory reset set it to Off. `AT+AT_CMD_MSG=` is gone; `AT+AT_CMD_MSG?` answers 0, 1 or 2.

### Every quantity has one unit

A type of sensor now has one unit, whatever the sensor: current is in A, power in W, wind in km/h, temperature in
degrees C and dust in ug/m3. The INA219 used to give mA and mW, and an ADS1115 gave the steps of its converter
for every type but Voltage; it gives V now. The equation of a row still turns the reading of the input into the unit of
its type. The screen, the sensor page and the logs show current and power with three decimals. APRS weather (field `I`)
and MQTT (`Current`) still send mA. Field `I` is left out above 9999 mA; it used to send 9999.

The settings are converted once, at the first start with this version:

- A row whose unit was mA, mV, mW, F, m/s, mph or another known one gets a new equation and the unit of its type.
- An INA219 row for A or W is told from one for mA or mW by its unit, and without one by the size of its factor.
- A row of a plain input (ADC, counter, Modbus, MCP342x, ADS1115) that a weather field sends gets the type of this field.
- The channels of position telemetry get a factor, so that they send the same numbers as before.
- A row whose unit is not known keeps its equation and its unit.
- Constant and square of a Rain row on a counter are set to 0. They were added at every reading, with or without rain.

The sensor page says above a sensor whether you should look at it, and why. The button Checked, or a save of the
sensor, removes the note.

The type decides on the unit from now on, and the sensor page shows beside the equation the unit that it has to give.
Only the type Other has a unit of your own. It is for the plain inputs (ADC, counter, GPIO, Modbus, MCP342x and
ADS1115), and no weather field takes it. The weather page offers for each field only the sensors with its unit. A
sensor of another quantity that is already chosen stays, and the page says so.

**Save a copy of the settings before the update, and load that copy if you go back to an older version.** An older
version does not convert the settings back. Its INA219 readings are then 1000 times too large and those of an ADS1115 8000
or 16000 times. Counters are too large by their sample time. It also drops the factors of the telemetry channels and rounds small numbers. If you update again after
that, no row is converted a second time, and every row is marked for you to check.

Please check:

- What receives field `I` or the MQTT value `Current` from a row that already gave A, such as
  a PZEM with the factor 1. The value was 1000 times too small and is now right.
- An INA219 row with a factor for another shunt.
- Programs that read the log files: the unit of a column can be another one. The header line names it.

The power of an INA219 has the sign of its current now, and it is right above 65.5 W: 24 V and 3 A used to
show as -59 W. A reading right after the sensor lost its supply is left out instead of shown as 0. The INA219 is
not tested on hardware with this version, only with the register values of its data sheet. It has to have the
address 0x40 and the usual shunt of 0.1 ohm; for another shunt use the equation of the sensor.

### A reading that cannot be true is marked

The sensor page writes "out of range" after a reading that its quantity cannot have, such as a humidity of 130 %. The
same goes for an INA219 at the end of its range, 3.2 A in either direction: the true current and power can be larger.
Such a reading is still sent and logged.

### Counters measure per second

A sensor on a counter, such as wind speed or water flow, gives pulses per second now. It used to give the pulses since
the last reading, so its value changed with the sample time, and a late reading showed more wind. The equation of such
a row is converted with its sample time: 0.24 with a sample time of 10 s becomes 2.4. A row with the sample time 0 cannot be converted; check its
factor. It gives about one value a second now. The first value after a sleep has only the pulses since the device
woke up, and comes after ten seconds, or after the sample time if that is shorter. Rain is still the
sum of all pulses.
With a standby delay under 20 s the first value comes after half of the delay, at least after one
second, so that a device that sleeps soon still has one.

### Old sensor readings are left out

A reading that is older than its interval plus 30 seconds is no longer sent in APRS weather,
position telemetry and MQTT, and its cell in the logs is empty. The screen of the
device shows `--`, and the sensor page still shows the reading and marks it as old. It comes
back by itself with the next good reading. Position telemetry has no way to leave out one
channel, so one old reading leaves out all of them.

### The time stamp of weather reports follows the setting

A weather object switched the setting "time stamp" on, also for later reports without an object.
An object still has a time, but the setting stays as it is.

### Slow speed and the telemetry comment survive a restart

The slow speed of the tracker and the comment of the system telemetry were never saved. After every
restart they were 2 km/h and empty. Now they are saved. Set them once more after the update. A new
device keeps its defaults: 5 km/h and "SYSTEM STATUS".

### The start does not change settings any more

The device wrote its own choices into the settings: I2C on for a display, a UART on for GNSS or
off for the modem. The next save stored them. Now the pages and AT show what you have set, so a UART
that GNSS uses can be shown as off. It works as before. A UART that an older version has switched off
for the modem stays off in the file: switch it on yourself when you stop using the modem.

I2C bus 0 can now be off in the settings of a board with a display. The display works, but after you
switch the display off the sensors on this bus stop too. If you use such sensors, switch I2C on.

### A factory reset clears everything

About 30 settings kept their old value, for example the I/O pins of the radio on some boards, the
MQTT topic options and the beacon of the digipeater. Now a reset gives the settings of a new device.
A new device now starts with a bit rate of 9.6 kbps, which G3RUH and AIS use. A stored rate stays.
On the web page it also deletes `broken.cfg`, a damaged settings file that may hold your passwords.

### Impossible values in a settings file

Older versions and AT took values with which a device hangs or sends without a pause. Now the start
puts them right. The file changes with the next save.

- Beacon, weather and telemetry intervals below the limit of the web pages are raised to it: 10 s for
  IGate, digipeater, weather and telemetry, 5 s for the tracker, and 60 s standing, 10 s moving and
  1 s between turns for SmartBeacon. So is the time between the retries of a message, to 1 s. If you use a
  shorter one, for example 5 s for the IGate, the device now sends less often.
- An interval that the file lacks gets the factory value. It was 0.
- A sleep time of 0 becomes 600 s.
- A pin that the flash memory or the PSRAM needs is shown as -1, not used. That happens with a file of
  a board with another chip: check the pins if you load one.

The web pages now take GPIO 9 and 10 of an ESP32 if its flash does not need them, and refuse the
pins of the PSRAM: 16 and 17 on a T-Beam, 33 to 37 on a T-Beam 1W and other boards with octal PSRAM.

### AT commands refuse impossible values

A command that sets a value now follows the rules of the web pages, on the serial port, over Bluetooth, over MQTT
and in APRS messages. A refused value answers `ERR` and changes nothing. Commands used to take everything:
`AT+RF_FREQ=` set 0 MHz, `AT+WX_INTERVAL=65536` an interval of 0, and a text that was too long was cut.

A script has to change if it sends

- a number with a unit or in hexadecimal, such as `AT+RF_SYNC=0x12`, which used to set 0,
- an offset of the frequency beyond 1 MHz, which used to be set to 1 MHz,
- a bandwidth that the chip does not have, such as `AT+RF_BW=11`, or one before the mode that needs it,
- a number with a space before it, such as `AT+RF_FREQ= 433.775`,
- an empty call sign, symbol, host name, web user or web password, or an empty name for the own WiFi network,
- a call sign with its SSID, such as `AT+IGATE_MYCALL=N0CALL-10`: send `AT+IGATE_MYCALL=N0CALL` and `AT+IGATE_SSID=10`,
- a WiFi password of 1 to 7 characters, for the own network too,
- an interval below the limit of the web pages, see "Impossible values in a settings file" above,
- `AT+TX_TIMESLOT` above 60000 ms, or `AT+I2C_FREQ` and `AT+I2C1_FREQ` outside of 1000 to 800000 Hz,
- a switch before what it needs, such as `AT+EN_MQTT=1` before `AT+MQTT_HOST`.

`docs/atCommand.md` has the rules. Names and passwords of the WiFi networks (`AT+WIFI0SSID=` and so on)
no longer lose their first letter if they come without quotes.

### Only a settings file is taken as one

An upload of `default.cfg` or `last.cfg` is refused with a reason if it is damaged or is another JSON file.
The device used to take it and to start without its settings, even though it had a good copy.

### A good settings file is not replaced after an error

If the device has too little memory for the settings file, or the flash gives an error, it used to go back to factory settings for good.
Now it uses factory settings only until the next restart. It keeps the file and the key of the signed commands, and refuses to save.
If `default.cfg` and `last.cfg` are both damaged, the device still starts with factory settings, but keeps the longer file as `broken.cfg`.
This file can contain passwords. Delete it on the page File before you give the device away.

### Positions and frequencies stay exactly as set

The settings file kept too few digits, so a position could move by a few meters and a frequency by up to 61 Hz at the next restart.
The file now has nine digits of each number: 433.775 is `433.774994` there, which is the same number for the device.

### AT+WIFI? tells the mode in use

On a buoy, and after a power-on reset, the access point is on whatever the setting says. The answer now includes it.
It also used to answer `Mode:STA` for the own network of the device and `Mode:AP` for a client; the names are
right now.
`AT+WIFI_MODE?` still has the setting.

### Pins of the memory depend on the chip that is there

On NAWS4, GPIO 33 to 37 can be used again if the module has no octal PSRAM. An ESP32 with the flash inside, such as the PICO-D4
of some LoRa32 boards, now refuses GPIO 16 and 17, which stop the device.

### The radio waits for settings that fit together

After `AT+RF_TYPE` or `AT+RF_MODE` the other radio settings may not fit yet. The radio then keeps
its old settings, sends nothing and is shown as pending, until all of them fit. Before, the radio was set up with the mix. This does not cover a
restart: saved settings are used at the start as they are. Nor does it cover a radio that you switch off and on again,
but one that has been off since the start does wait.
To see what a radio waits for, ask `AT+RF_STATUS?` or `AT+RF1_STATUS?`. The answer is for example `waiting for RF_BW`.
The page Radio names that setting too, and says whether the radio waits or sends all the same. On the display the
radio page then shows the setting in place of the power.

### The radio goes on in Mode A

On the T-Beam 1W and the T-Beam V1.2 Mode A switched the radio off with the other parts, so the device heard
nothing until it woke up. A radio that is enabled keeps its supply now. It receives, and a packet is sent at once;
both wake the device. This takes more current in Mode A, which is not yet measured. For the old saving disable the
radio or use Mode C.

### The radio goes on in Mode B

A radio that is enabled keeps its supply in Mode B as well, on the T-Beam 1W and the T-Beam V1.2. On every board a
packet can now wake the device, as the settings page says, and that packet is read. If something wakes it twice in a
row without a packet, such as noise, every other sleep takes its full time until a packet comes. In G3RUH mode no packet
wakes the device, because there noise looks like the start of one too often. Frames that a PC sends by KISS do not count
as packets here.

On the V1.2, the Supreme and the BPF an event of the power chip, such as a cable that was plugged in, no longer ends
every later sleep at once.

On every board the sleep now waits for the end of a transmit and of a packet that is being read. None of this is
measured on a board yet, and it was not tried on an ESP32-C3 or ESP32-C6, where the pins of the radio need a special
setting to keep their level in this sleep.

### The T-Beam V1.2 switches the right parts off

The sleep used the supplies of the T-Beam Supreme on the V1.2 as well. Mode B switched its radio off and left the GNSS
on. Now it is the other way round. On the Supreme Mode A now switches off a radio that
is disabled. Both follow the schematics of LilyGO. They are not measured on a board.

### A device that was switched off stays off

After a sleep in Mode B the button that switches the device off left the timer of that sleep running, so the device
started again by itself. Not measured on a board.

### A supply comes on only with the right voltage

On the T-Beam V1.2, the Supreme and the BPF the program checks the voltage of each supply before it switches it on, at
the start and after a sleep. One lost write on the I2C bus could leave a supply on with the voltage of the power chip
itself. If the chip refuses three times, the supply stays as it is and the log names it. Not measured on a board.

### A radio is back sooner

A radio that lost its supply for a moment is back within seconds. It used to take up to 30 seconds.

A chip of the SX126x or SX128x family that does not answer no longer holds up the start or a change of the settings for
10 to 20 seconds. It is tried again after 1, 2, 5 and 10 seconds, then every 30 seconds. The second radio
is now watched for a silent receiver like the first one.

### A restart lets the radio finish

A restart from the web pages, by AT command or after an update waits for the frame on air, 10 seconds at most.

### The boot button never changes the settings file

The factory settings of the boot button are only for the time until the next restart. At the first
start after an update they were also written to the file. That no longer happens. Commands by
message still go off in the file.

### The IGate sends messages on RF only where they can arrive

With INET2RF and the filter for messages on, every message from the server went out on RF. These stay off now:

- A message, an ack or a rej for a station that was not heard on RF in the last 30 minutes, directly or through a
  digipeater. The SSID counts. A station inside a third-party packet or with TCPIP in its path was not heard. On a
  board with two radios only RF1 counts, because the messages go out on it.
- A message for the device itself. It is taken and answered as before.
- The same line again within 30 seconds, whatever its path. This holds for every type of packet, also for an ack: a
  station that missed the first one and repeats its message at once gets the next ack after the 30 seconds.

After a restart the list of heard stations is empty, so no message goes out until its station is heard again. The
list has room for 64 stations. Bulletins and announcements (`BLN`, `NWS-`) still go by the filter alone; a message
to `ALL`, `QST` or `CQ` does not go out any more. What was held back is counted in `/api/v1/statistics`:
`inet2rf_not_heard`, `inet2rf_own` and `inet2rf_repeated`. These are not in the number of dropped packets. The IGate
page shows them with the packets sent, on the card INET2RF.

### Telemetry counts in power Mode C

The counters of the telemetry (all packets, RF2INET, INET2RF, DIGI, DROP) showed 0 from the second deep sleep on.
Now a report shows what happened since the report before it, sleeps included, 255 at most as before.

### The IGate notices a dead connection and keeps packets for the next one

A connection to APRS-IS that broke without a word could stay "connected" for good. Now it is closed after two minutes
without a line from the server, and the device connects again. With a server that never sends its regular comment
line this takes 30 minutes. A server that takes no more data loses the connection after about 10 seconds; until then nothing waits for it. Before, it could
hold up the reception and the sending of packets for ten seconds.

A packet heard on RF while there is no login waits for it, 25 seconds at most, and the waiting packets take no more
than half of the queue. Before, it was lost. Two counters mean something else now, also in the telemetry:

- RF2INET counts a packet when it is written to the server, not when it is queued.
- DROP also counts the packets heard on RF that found no connection in time, no room in the queue, or a server that
  refuses the passcode. An IGate that is often without a network shows more of them than before. After a sleep in
  Mode C it starts with the packets that still waited when the device went to sleep.

### Packets of stations with letters in the SSID are read

A packet from APRS-IS whose sender has letters after the `-`, such as `WHO-IS` or a D-STAR gateway, was thrown away, so
the answers of these services never arrived. Now they are listed, shown and answered as any other. An SSID above 15 is
shown as it is. For the way to RF the rules above hold.

### A line with a very long SSID no longer overwrites memory

A line of text from APRS-IS, or from LoRa in the text format, with more than four digits after the `-` of a call sign
wrote past the end of a buffer. That could restart the device. The rest of the digits is ignored now.

### A good AX.25 frame is no longer lost

A good AX.25 frame was lost when its checksum happened to match before its end, and a damaged frame hid
the one that followed it. The frame now ends at its closing flag.

### The web pages tell the power of the chip from that of an external PA

"TX Power (internal PA)" is what the radio chip gives, as before. The shown output was the sum of it and the
setting PA, up to 7 dB too much on the T-Beam 1W. Now "Output after external PA" comes from the table of the
maker, or is "not known". No setting has changed.

### T-Beam BPF: at most 12 dBm from the radio chip

This board has a power amplifier that takes 10 dBm, and 12 at most. The firmware set 20 dBm. A new
device now starts with 10. A stored power above 12 becomes 12 at the first start, and the page Radio
says so. The web page and `AT+RF_POWER` refuse more. The other boards keep their power.

### Boards with a power amplifier show two powers

On the T-Beam 1W, the T-Beam BPF and the LoRa HT the radio page of the display shows the power of the
radio chip, which is the setting, and after a `>` about what the amplifier makes of it. A `?` stands
for an output that nobody has published. The T-Beam 1W used to show 3 to 7 dB too much. The power
that is sent does not change.

### The clock from GNSS is exact

A clock set by GNSS was up to about a minute wrong, and so were the times in the log files and in beacons
with a time. Now it is right to the second. `AT+TIME=` had the same error.

Outside UTC the clock was also set again every ten seconds, because the time of the receiver was compared in local
time. Now it is set only if it is more than two seconds wrong. The uptime on the display
now counts from the start: with time from GNSS only it was counted from 1970, and after 31 days it began again.

### AT+AT_CMD_BLUETOOTH has an effect

`AT+AT_CMD_BLUETOOTH=0` was stored, but AT commands by Bluetooth ran all the same. Now they do not, and get no answer.
Every new device has 1. If you have set 0 before, the commands stop with this update; the switch BLUETOOTH on the
page MOD brings them back.

The mode AT of Bluetooth can be chosen on the page WiFi, too. Before, only `AT+BT_MODE=3` set it.

### AT+TIME refuses a wrong time

`AT+TIME=` took every text and set the clock to it. Now it needs an existing date from 2024 to 2099 and an existing time,
else it answers `ERR` and the clock stays as it is.

### Mode C sleeps also after an old AT command

`AT+PWR_SLEEP_ACTIVATE=255` made the device wait for two things that never happen, so mode C never slept.
Now the command refuses such a number, and a settings file that has one is put right at the start.
`AT+RF2INETFILTER`, `AT+INET2RFFILTER`, `AT+DIGIFILTER`, `AT+DISPFILTER`, `AT+MQTT_TOPIC_FLAG`,
`AT+WIFI_AP_CH`, `AT+RF_LNA` and `AT+PPP_MODEL` also take only numbers that mean something. For every packet toward the
Internet send 32768 or 34815, no longer 65535.

### AT+WX_TLM_INTERVAL and AT+IGATE_MONICALL are gone

These two settings never did anything, but the commands answered `OK`. Now they answer `ERR: this setting is gone`.

### AT commands keep a quote inside a text

AT cut every `"` out of a text, so a WiFi password with a `"` was stored wrong. Now only one pair around the
whole value is left out. A password that itself begins and ends with `"` needs one more pair. A quote on one side only
now belongs to the value: `AT+WIFI0PASS="abcdefgh` stores the `"` too. A name that must not be empty, such as
`AT+BT_NAME=` or `AT+MQTT_TOPIC=`, answers `ERR` without a value.

### The ESP32-C6 devkit builds

The environment `esp32_c6_devkit` never built: it asked for an SPI bus that the chip does not have. It uses
the one that is there now, and the same platform release as the other environments. It builds, but nobody has
tried it on hardware.

### The BV5DJ board builds

The environment `BV5DJ-board` did not build, because the pin that detects its SD card is not known. It builds
without that switch now: a card has to be in at the start, and is not noticed later. The pins of its radio are
not known either and have to be set. Nobody has tried it on hardware.

### A buoy has an environment of its own

`ht-ct62-buoy` builds the firmware for a buoy on the HT-CT62. Before, `-DBUOY` had to be added by hand. The page
About offers a buoy no update from the server any more, because that would put the normal firmware of the HT-CT62
on it. Upload a file that you have built instead. It builds, but nobody has tried it on hardware.

### The display goes dark in time

The time after which the display goes off counted from the last heard packet, so on a busy channel it stayed lit. Now
only the button and a message to your own call sign start it again. A packet shows its popup and then the page for the
rest of its time, or the dark panel. **A tracker or an IGate that was always lit now goes dark after the time in the
settings.** Set a longer time if you want to see the page.

- The first press on a dark panel shows the page that was there. Only the next press goes on to the next page.
- A press takes away the packets that wait for their popup, so the page stays. Messages to your own call sign come after
  the page was there for the time of a popup.
- A popup of the device's own packets goes away again, also on a dark panel. Of several of one kind only the newest is
  shown. Each popup stays for at least a second.
- A message to your own call sign is always shown, also when other packets wait.
- A dark panel is switched off. A TFT used to show the last page with little light; it is quite dark now.
- The panel also goes off when you switch the display off in the settings, and while the device saves power.
- On the Heltec V3 and the Heltec Wireless Tracker a sleep can switch off the supply of the panel. It is set up again
  after that. On the tracker this takes about a second, and only when there is
  something to show.
- With "Insecure" commands a dark panel stays on for the mark of the warning, but not if you switch the display off.

None of this has been tried on a panel yet, only in tests on a computer.

### Filter DX works

The setting was on the display part of the old web page, but nothing read it. Now a station that is
farther away than this many km opens no popup. 0 shows all, and so does a station whose
distance is not known. The distance starts at the GNSS position, or else at the
position of the IGate. Only popups change, not what is forwarded or listed.

A value that was set before now has an effect. If popups are missing, check this
setting.

### PZEM energy meters

The PZEM-004T v3 is now read with Modbus function 0x04, as its data sheet says. A module that
refuses it is read with 0x03, as before. If a PZEM stops working with this version, please
report it. This is not tested on hardware, only with frames from the data sheet and from users of the meter.

A lost or damaged answer is asked for once more, after half a second instead of two. An answer with
another number of registers is refused, so a PZEM-003 or PZEM-017 for direct current gives no reading instead
of a wrong one. Give each meter an address from 1 to 247: 0xF8 reaches every meter, and nobody has
confirmed that the answer to it is accepted.

### ADS1115 shows 0 V

An input at 0 V gave no reading, and the old value stayed. It reads 0 now. A few millivolts
below 0 also read 0, because the inputs measure against ground.

### Units in the log files

The header of a tracker, IGate or digi log names the unit of the sensor, which is what the column
has. It used to name the unit of the telemetry channel. If names or units change in the middle of
a month, the file gets a new header line before the next row, so a program that reads the
file has to expect more than one.

### Digits of the readings

The screen and the sensor page show each reading with the digits that suit it, for example CO2 and dust
as whole numbers and humidity with one digit after the point. The logs keep two or three digits.

### A failed chip gives no reading

A chip that answers with something that is not a number, or an equation whose result is too large,
now counts as a failed read. The last good reading stays until it is old, and the next try is
after 30 seconds.

### Temperatures below zero of the M701 and M702

These modules send a temperature below zero as a number with a sign. -5.0 degrees of an M702 used to show as
6548.6. This is not yet tested with a real module. The generic Modbus inputs still read a register
without a sign.

### APRS weather is rounded

Every number in APRS weather, and wind direction and solar radiation in MQTT, is rounded to the
nearest step. Some used to be cut: 12.7 ug/m3 of dust was sent as 12 and is 13 now, and 1013.29 hPa as
b10132 and is b10133 now. The weather page shows the value with its decimals.
Soil moisture and sound below zero are left out. They used to be sent as 0.

### TVOC of the CCS811 is in ug/m3

The chip gives ppb, and this number was sent and shown as ug/m3. It is multiplied by 4.5 now. This
is an approximation, since the right factor depends on the gas. The row, weather field `o` and position
telemetry get the larger number. A row that already has a factor for this keeps showing what it did.

### Custom wiring

The page MOD and `AT+CUSTOM_WIRING` tell whether a board is wired in another way than by its maker. After the
update it is on by itself for a device whose stored pins are not those of its board, so no pin changes. Switched
off, it gives the radio, the GNSS receiver and the other parts of the board their own pins back. It is there for
boards whose schematic is known.

While it is off, these pins are fixed: the pages show them only, and a command that would change one, such as
`AT+RF_NSS_GPIO=5`, answers `ERR`. Send `AT+CUSTOM_WIRING=1` before it, also in the same message. The pins on the
headers and the pins of boards without a known schematic can be changed as before. A radio pin that a board
does not have stays at -1, too: `AT+RF_TX_GPIO=21` answers `ERR` on the T-Beam 1W, where that pin switches the LNA.

The page MOD names the pins on the headers that are still free, on boards where they are known. A pin that another
port, bus or radio in use has as well, or a part of the board, is marked with who has it. It can be saved all the same.

### T-Beam Supreme: the page proposes the right address for a BME280

The BME280 on this board answers at 0x77, and the sensor page proposed 0x76. A sensor that is
already set up stays as it is.

### Inputs that do not fit the type

The sensor page says when an input can give no reading for a sensor, for example a BMP280 with the type Humidity.
It showed two dashes before, the same as for a sensor that does not answer.

### A telemetry channel has a factor

Each of the five channels of position telemetry can multiply its reading before it adds the offset, for example
with 1000 to send A as mA, or with 1.8 and the offset 32 to send Fahrenheit. The factor is 1 after the update,
so nothing changes on the air. An older version does not know the factor and drops it.

### An ADC pin can measure anything but rain

A sensor on an ADC pin can have every type now except Rain, for example SoilMoisture for a soil probe. The
equation turns millivolts into the unit of the type. Temperature and WaterTemp are still for an NTC thermistor
of 10 kOhm with a resistor of 10 kOhm: the NTC to ground and B 3950, but on the T-Beam 1W the NTC to 3.3 V and B 3380,
like the one of its fan. For a sensor such as the LM35 choose SoilTemp, which can also feed the air temperature. Until now such a sensor
got no reading and had to be set up as a voltage.

### A BUOY stays on with a battery sensor

A BUOY with a sensor on the battery input could switch off with a full battery, since the reading of that
sensor was too low and replaced the voltage that decides. A sensor no longer changes this voltage. This is
not yet tested on a board.

### A BUOY lets the radio finish before a low battery cut

Below 3.3 V a BUOY switches its supplies off, and below 3.0 V it sleeps for ten minutes. It did so in the middle of a
transmit as well. Now it waits for the end of the frame, 10 s at most, and turns the radio off first. A display gets
dark before the cut and stays dark in that sleep. Not measured on a board.

### One battery voltage

The sensor on the battery input and the dashboard show the same voltage now, since both use the factor
of the dashboard. On the Heltec boards the sensor shows about 0.2 V less than before: it showed
4.42 V when the dashboard had 4.20 V. On the BUOY it shows 1.67 times as much: 4.20 V where it showed 2.52 V.
If you corrected the voltage with the equation of the sensor, it still shows what it did. The equation a = 0, b = 1,
c = 0 gives the voltage of the dashboard.
On the T-Beam 1W the sensor no longer shows 0 V in the first seconds after the start. The factors are not yet
checked with a voltmeter on any of these boards.

### Position telemetry is rounded

A value is rounded to the nearest step. It used to be cut, so it can now be one step higher.

### Log rows stay in memory

The logs of tracker, IGate, digipeater and weather are now kept in RAM, not written to flash for every packet,
which wore the flash and delayed the sending. **The rows are gone after a restart, a deep sleep, a power cut or an
update.** To write the monthly files as before, check "Save to flash" on the page System (bit 32 of `AT+LOG`).
It is off after the update, unless `AT+LOG` had set this bit before. Files that are already there stay. The page
Storage shows the rows in RAM, and `AT+LOGSTAT?` and `AT+LOGREAD=` read them. See [log.md](firmware/log.md).

### Passwords, logins and other web sites

- By Bluetooth, MQTT and APRS message, a question for a password, PIN or private key answers `***`. Only the
  serial port tells it.
- A factory reset and a file upload through the web server need the login now. Before, anybody who reached the device could do both.
- A page of another web site cannot change anything on the device with your saved login. A change by GET is
  refused.
- Text of a received packet is shown as text and can no longer run as code in the browser.

### An old position is not used

A GNSS fix that is older than 10 seconds, or that the receiver marks as not valid, no longer counts. The tracker
used to go on sending its last position after the fix was lost; now it sends a status without position. Course,
speed, altitude of the weather station and the columns of the logs are left out in the same way, and the power
saving takes a device without a valid reading as not moving.

### APRS packets follow the standard more closely

Many errors in reading and writing APRS were corrected against APRS101, among them Mic-E and compressed
positions, weather reports (wind from due north is 360, humidity 100 %, temperatures below 0 F, rain, snow) and
speeds above 94 knots. Packets that were dropped or shown with wrong values are now read. SmartBeacon measures a
turn the short way round, so a heading that passes north no longer counts as a large turn.

### Messages

- A message with `|`, `~` or `{` is refused, because APRS reserves these characters.
- A message that came through an IGate is answered to its real sender, and an ack for your own message is
  recognised there.
- A rej from the addressee ends the retries. A message without a number is shown.

### Packets from APRS-IS on RF

A packet from the server now goes out with only its sender, destination and text inside the third-party form; the
path that it had on the Internet is left out. Server commands, general queries, packets with a path that forbids
RF and packets that would be cut are not sent. Packets go to APRS-IS only after the server has accepted the
passcode.
