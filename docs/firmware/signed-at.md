# Signed AT commands over APRS messages

[ภาษาไทย](signed-at_TH.md)

**Status: off by default. Choose the mode and upload the key on the Signed commands web page.** In Require signed
mode the firmware runs only batches whose signature matches the stored key. In [Insecure](#insecure-mode) mode it
runs the commands of any station. In Off mode every message is just a message.

The mode is held in one place only, `fw::CommandMode` (`include/command_mode.h`). It is stored in `cmdByMessage`
as the word `off`, `signed` or `insecure`. Any other word reads as Off. A `cmdOnMsgSigned` switch of the previous
version that was on becomes Require signed. The `cmdOnMsg` of versions older than that is not read.
So a firmware update can never lead into Insecure mode.

A step-by-step guide is in [signed-at-howto.md](../signed-at-howto.md).

The signature proves who gave the command, but it does not hide the content. Every station can read the commands
and the replies. So never send a password or a key through this channel.

| job | file |
|---|---|
| Verify the LMS signature | `src/messaging/lms.cpp`, SHA-256 of the chip in `lms_sha256.cpp` |
| Assemble parts, stop replay, ask for missing parts, remember keys | `src/messaging/signed_batch.cpp` |
| Take unsigned commands, drop duplicate messages and limit the rate | `src/messaging/plain_commands.cpp` |
| List of allowed commands, and build the single reply | `src/messaging/signed_commands.cpp` |
| Check the confirmation message of a trial | `src/messaging/signed_confirmation.cpp` |
| Reply, restart, and try values that can cut the contact | `src/messaging/signed_session.cpp` |
| Send a batch pasted on the web page one message at a time | `src/messaging/batch_sender.cpp` |
| Web page and its API | `web/commands.js`, `src/web/api_commands.cpp` |
| Create the key, export, sign | `tools/signed_at.py`, uses Python 3 on Linux or macOS |
| Connection to flash, messages, radio and AT commands | `src/messaging/signed_at.cpp` |
| Warning of Insecure mode on the screen and web page | `src/display/warning.cpp`, `web/app.js` |
| Test the core, and test it connected to the device | `tests/signed_at/run.sh`, `tests/signed_at_device/run.sh` |
| Test the commands together with the real value table | `tests/signed_at_values/run.sh` |
| Test the API and the web page | `tests/web_commands/run.sh`, `tests/web_pages/commands.test.mjs` |
| Test the warning | `tests/display_warning/run.sh`, `tests/i2c_display/run.sh`, `tests/web_pages/core.test.mjs` |

```mermaid
sequenceDiagram
    participant O as Owner (signed_at.py or web page)
    participant A as RF / APRS-IS
    participant B as signed_batch
    participant S as signed_session
    participant F as flash (NVS)
    O->>A: parts of the signed batch as APRS messages
    A->>B: parts, in any order
    B-->>O: asks for missing parts
    B->>B: checks the signature with the stored public key
    B->>F: stores the next index before anything runs
    B->>S: commands of the batch
    S-->>O: one reply for the batch
```

The whole core has no I/O and no clock of its own. The caller passes the time in.

## Insecure mode

It runs commands without checking who sent them. Any station, over radio or APRS-IS, can read, change and restart
the device, and a callsign can be faked. It is used only when the owner chooses it on the web page and agrees.
Signed batches still work if there is a key.

- A message to the message callsign of the device runs if it is `AT` or starts with `AT+`. One message can hold
  several commands separated by `^`. A message encrypted with the chat key is not run, and command messages do
  not enter the chat history.
- Values can be changed according to the same list as with a signature (`ruleOf()`), except four groups that
  always need a signature (`signedOnly` in `signed_commands.cpp`).
  - `WIFI*`, which can lock the owner out of the web page.
  - `CONTRAST`, `DIM`, `DISP_BRIGHTNESS`, `OLED_ENABLE`, `OLED_TIMEOUT`, which can make the warning on the screen
    dark or make it disappear.
  - Values that make the device transmit more often or more, until the channel is full. See
    [how much it can transmit](#how-much-a-stranger-can-make-the-device-transmit).
  - `RF_EN`, `RF_MODE`, `RF_POWER`, `RF_LNA` and the `RF1_*` of the same names, so that a stranger cannot turn on
    a transmitter that the owner turned off, make a station that only receives AIS transmit, or raise the power of
    a 1 W device. The maximum power and the gain of the PA and LNA have no AT command.
- Only values that can be changed can be read, plus `AT+TIME?`, `AT+RF_MODE?`, `AT+RF1_MODE?`, `AT+RF_STATUS?`,
  `AT+RF1_STATUS?`, `AT+DIGI_EN?` and `AT+DIGI_AUTO?`. Other queries, such as `AT+WIFI0SSID?`,
  `AT+HTTP_USERNAME?` and `AT+MQTT_USER?`, get `NOT ALLOWED`.
- A stranger can still cut the contact with the device for good, because they can confirm their own trial through
  APRS-IS or with the new values.
  - The remaining `RF_*` and `RF1_*` in the trial group. Another frequency, SF or sync word means that nobody
    hears the device.
  - `IGATE_EN=0` cuts the APRS-IS path.
  - A long `TX_TIMESLOT` makes transmissions and replies wait a long time.
  So for a device without Wi-Fi, someone has to go and fix it at the device.
- Save your own values before you turn on this mode. Values that are only in RAM, such as `RF_EN=0` or a lowered
  transmit power, are lost when a stranger sends `AT+RESET`, and their `AT+SAVECONFIG` saves values that the owner
  was only trying.
- A command of the owner wins over the trial of a stranger. A save on the web page, and a setting command or
  `AT+SAVECONFIG` over serial, Bluetooth or MQTT, ends that trial and restores the old values first, and then does
  its work (`OwnerActs`). A signed trial goes on.
- The reply is like the signed one but without `#00A` in front, for example `2/2 OK^1`. It is sent once, without
  a message number, because it is not known who asked.
- Commands of the trial group use the same `Session`. The device replies `TRIAL, CONFIRM WITH AT!7 WITHIN 10 MIN`,
  changes the values, and replies `CONFIRM WITH AT!7: 1/1 OK` with the new values. Confirm with the four character
  message `AT!7`. The digit changes on every trial, so an old confirmation that arrives late does not confirm a
  new trial. Any station can confirm it, but cannot confirm a signed trial.
- The same message from the same sender runs once. With the same message number it counts as a duplicate for
  10 minutes. Without a number it counts for 2 minutes. A duplicate message with a number gets an ack again.

| what is limited | at once | after that | when exceeded |
|---|---:|---:|---|
| command messages and replies | 6 | 1 per 2 minutes | not run, no reply, no ack, so the program of the sender sends again by itself |
| flash writes (`AT+SAVECONFIG` and trials) | 3 | 1 per 20 minutes | the whole message is not run, reply `NOT DONE, TRY AGAIN IN 17 MIN` |
| restarts (`AT+RESET` and trials) | 1 | 1 per 60 minutes | the same. A confirmed trial does not count |

The numbers are chosen so that several values can be adjusted one after another, while a stranger can make no more
than 72 writes and 24 restarts a day. A simulation of a sender that orders everything allowed without a pause for
ten days gave 208 restarts and 334 writes (`MEASURED` on the host).
Before a restart or a trial that is ordered by an unsigned message, the device writes the `ordered` marker in NVS,
and deletes it when the trial is confirmed or dropped. If it cannot write it, it replies
`NOT DONE, FLASH FAILED` and does nothing. After a restart, the two lower rows start from zero when this marker is
found, or when NVS cannot be read, so it cannot be told whether the marker is there.
So a restart from the web page, an update or a signed batch causes no wait. Power on or the reset button causes no
wait either. Three cases wait even without the marker: a hang or a crash (a command may be the cause and can do it
again), a power dip (brownout, which frequent transmission can cause when the battery is weak), and a wake from
deep sleep (otherwise a stranger could restart once and write flash three times every time the device wakes).
So a tracker that wakes from a deep sleep shorter than 20 minutes cannot save in this way.
Signed commands and the web page are not limited.

Leaving this mode saves all values in use, including values that a stranger changed but did not save, except an
unconfirmed trial, which is dropped. If the device restarts before you leave this mode, the unsaved values are
lost, and only what the stranger already saved remains. The device keeps no copy from before those changes, so it
cannot tell them apart from the changes of the owner. The web page says to check every settings page, or to load a
trusted settings file.

### How much a stranger can make the device transmit

These commands need a signature, because they set how often the device transmits, turn on more senders, or put on
air reports that the owner sends to APRS-IS only.

- Every command that ends in `INTERVAL`
- `INET2RF`, `INET2RFFILTER`, `IGATE_FILTER`
- `TRK_EN`, `TRK_GPS`, `TRK_SMARTBEACON`, `TRK_HSPEED`, `TRK_LSPEED`, `TRK_MINANGLE`, because SmartBeacon of a
  moving device can transmit every 7 seconds while turning
- `TLM0_EN` and `WX_EN`
- `DIGI_EN` and `DIGI_AUTO`, because they turn on a digipeater that the owner turned off, and then the device
  repeats the signals of other stations
- `IGATE_LOC2RF`, `DIGI_LOC2RF`, `TRK_LOC2RF`, `WX_2RF`, `TLM0_2RF`

Number of radio frames in 10 minutes (`MEASURED` on the host with the real transmit queue and a model of the
scheduling of `taskAPRS`. Every set of commands that fits in 67 characters was tried. The IGate has a radio beacon
and sensors in the beacon, factory default intervals, a queue of 10 slots, 0.7 seconds per frame.)

| commands that need no signature | worst single message |
|---|---:|
| all commands before the fix | 300 |
| when `TLM0_*INTERVAL` must be signed | 210 |
| when every `INTERVAL` must be signed | 111 (`TRK_EN` on a vehicle that keeps turning) |
| and the `TRK_*` above | 30 (`TLM0_EN`) |
| and `TLM0_EN` | 21 (`WX_EN`) |
| and `WX_EN` | 20 (`DIGI_EN`, `DIGI_BCN`, save, then restart) |
| now, and `DIGI_EN` | 9 (save, then restart) |

- A device that receives no command sends 5 frames in the same model. A restart makes the device send every report
  again. This can be done once an hour.
- `AT+RESET` needs no signature and stays that way. A device where the owner turned on IGate, digipeater, WX and
  telemetry sends 15 frames with nobody giving a command, and 30 frames when someone sends `AT+RESET`. This number
  comes from the settings of the owner. If it is too much, turn off the reports you do not use, or use Require
  signed mode.
- The factory default SF12/125 kHz takes 2.6-3.9 seconds of air time per frame of 60-100 bytes (calculated,
  CR 4/5, preamble 8). So 9 frames take 24-35 seconds out of 10 minutes (4-6%), and 30 frames take 79-118 seconds
  (13-20%), assuming that every frame has this length.
- A stranger can choose a slower mode. At SF12/10.4 kHz/CR 4/8 a frame of 60 bytes takes 46 seconds and one of
  100 bytes takes 71 seconds. A packet that waits more than 60 seconds is dropped, so in the model no more than
  4 frames of 60 bytes go out, or about 31% of the time.
- Replies are not in the table. There can be at most 11 more messages in 10 minutes, and one ack per message that
  has a number.
- If the owner has the digipeater on, a stranger can widen `DIGIFILTER` so that more packets are repeated. The
  number depends on the stations around.
- A radio that is turned on but waits because its values do not fit together starts to transmit when a stranger
  changes `RF_BW`, `RF_SF` or `RF_FREQ` so that they fit.

### Warning

The device warns all the time while it is in this mode, and does not warn in the other two modes. Every place
reads `config.message_commands` directly.

| where | what is seen |
|---|---|
| Web page | A red bar that cannot be closed, with a link to the settings page, following `commands_insecure` in `GET /api/v1/state`, which the web page asks every 10 seconds |
| Screen | The mark `AT!` at the top right (`!` on a 72x40 screen). `flushDisplay()` draws it over every page and popup. During screen rest and power saving the device shows this mark on a black background, while the other two modes turn the screen off. When the screen is turned off in the settings or the device is turned off, the screen is dark in every mode. The warnings on the web page and in the log remain |
| Screen at start | The full text for 5 seconds. Not shown on a wake from deep sleep |
| Serial port | One line at start and every 10 minutes, and one line for each command run with the name of the sender. Control characters are changed to `.` |

The lines of the serial port go out through `consoleStream()`, which is USB CDC if the build uses it, otherwise
UART0 when it is turned on and no other job uses it. Otherwise they go to the log, which a build with the log off
does not show.

Boards without a screen (`lora-tracker`, `ht-ct62`, `ttgo-t1`, `NAWS4-ESP32S3`) warn only on the web page and the
serial port. The factory default turns on UART0 only on `NAWS4-ESP32S3`. The other three boards have UART0 off and
the log off, so they warn only on the web page until UART0 is turned on.
This mode is not announced on air, because that would invite strangers.

## Signature

It uses LMS (RFC 8554) with the set `LMS_SHA256_M24_H10` and `LMOTS_SHA256_N24_W8` (RFC 9858).
This is a parameter set approved by NIST SP 800-208, but this project does not follow all requirements of
SP 800-208, for example about the device that holds the key. The signature resists a quantum computer and is verified with
SHA-256 only. One key can sign 1,024 times. The H5 set can sign 32 times and is 2 messages shorter.

The signed data has 6 lines, separated by LF, with no LF at the end.

```text
ESP32APRS signed AT 3
<ID of the destination device>
<callsign of the sending station>
<index, decimal>
<expiry hour counted from the year 1970, decimal>
<commands, separated by ^>
```

- The ID is the factory MAC (efuse) as 12 upper case hexadecimal digits. It is not secret, is unique, and does not
  change with the settings. So a batch made for one device cannot be used on another, even with the same key or a
  swapped callsign.
- The callsign of the sender is in upper case with `-0` removed. Another station cannot copy the batch and send it
  under its own name, so the reply goes back to the real sender of the command.
- A device that knows the time does not run an expired batch, but counts the index as used. The default is
  24 hours after signing, rounded up.
- A device that does not know the time yet does not run a batch with an expiry. It replies `NO CLOCK` and also
  counts the index as used.
- A device that has no way to know the time uses batches signed with `--no-expiry` (expiry hour 0). Such a batch
  stays valid until this index or a higher one is used. If it did not arrive, someone who recorded it can send it
  later. So you should send a new batch with only `AT` to use it up.

## Message format

One message is at most 67 characters: `#`, the index in base 32 (`0`-`9`, `A`-`V`) with 3 digits, 1 part
identifier, and at most 62 characters of content.

| part identifier | content |
|---|---|
| `a` `b` `c` | command parts 1-3 that are not the last part, as readable text |
| `0`-`3` | the last command part. The digit is the number of parts before it |
| `A`-`R` | the signature in Ascii85 (`!` to `u`, without the `z` short form). The H5 set goes up to `P` |

The first command part starts with the expiry hour as 4 base 32 digits and a checksum of 6 base 32 digits, and
then the commands. All commands of a batch can be 238 characters long. The checksum is the first 30 bits of the
SHA-256 of expiry hour + commands + signature text. It is only used to find which parts belong to one batch. It
gives no security.

The signature that is sent leaves out the index and the two type fields of RFC 8554, because the device already
knows them. 888 bytes remain, which makes 18 messages, plus 1 more message for short commands.

Send the messages without a message number (`{12`), so that the device does not ack every part.
If the program adds numbers by itself, the device acks only the parts that it accepted. A part that could not be
stored gets no ack.

| reply | meaning |
|---|---|
| `#00A 2/2 OK^1` | 2 of 2 commands ran successfully, followed by the reply of each command, cut at 67 characters |
| `#00A 1/3 OK^ERR` | A batch with only queries stops at the first command that fails |
| `#00A NOT DONE, ERR: AT+DIGI_EN=9` | This command failed. The whole batch has been cancelled |
| `#00A NOT DONE, Failed to Save Configuration` | The save failed and the values in RAM are back to the old ones. If the file `/last.cfg` was written but `/default.cfg` could not be written or deleted, the next start may use the new values from `/last.cfg` |
| `#00A ANOTHER TRIAL IS RUNNING` | A trial is already running. An unsigned message also gets this reply (without `#00A`) when it orders a restart during a signed trial |
| `#00A 0/2 NOT ALLOWED` | There is a command that is not in the list, there is a control character, or there is a command other than a restart after `AT+SAVECONFIG`. So the whole batch is not run |
| `#00A NOT DONE, digi_beacon interval out_of_range` | The web page does not accept this value either. The whole batch has been cancelled. It gives the group, name and reason of the first value that fails |
| `#00A NOT DONE, NO MEMORY` | There is no room to keep a copy of the old values, so the whole batch is not run |
| `#00A?BDz` | Parts B, D and the last command part (`z`) are missing |
| `#00A?*` | All parts are there but some are wrong. Send the whole batch again |
| `#00A WRONG SIGNATURE` | The signature does not match the key, ID, callsign of the sender, or content |
| `#00A EXPIRED` | The batch has expired. This index can no longer be used |
| `#00A NO CLOCK, SIGN WITHOUT EXPIRY` | The device does not know the time yet. This index can no longer be used |
| `#00A NOT STORED` | The flash write failed, so nothing ran. The same batch can be sent again |
| `#00A TRIAL, CONFIRM WITHIN 10 MIN` | New values are about to be tried. See the section on the trial of values |
| `#00A NOT STARTED, UNSAVED SETTINGS, SEND AT+RESET` | Some values are only in RAM, so the trial does not start. Send a signed `AT+RESET` first. See [trial of values](#trial-of-values-that-can-cut-the-contact) |
| `#00A CONFIRMED` | The tried values have been saved to flash |
| `#00A NOT SAVED YET, TRYING AGAIN` | The confirmation was received but the flash write failed. The device tries again by itself every 30 seconds |
| `#00A NOT CONFIRMED` | The confirmation message is wrong, or there is no such trial |

Replies to input that has not passed the check (`?`, `WRONG SIGNATURE` and `NOT CONFIRMED`) are sent once without
a message number. They are limited to 30 per hour per group of senders, and `NOT CONFIRMED` is counted apart from
the other two. The other replies are sent again until they get an ack. If the index has already been used, the
device does not reply.

## Receiving and limits

- Only an index that has not been used is accepted. After index n has run, an index lower than or equal to n can
  no longer be used. If you signed several batches, you must send them in order.
- The next index is stored in flash before the commands run. If the power fails in between, that batch may not
  have run, but it does not run again. There is one flash write per batch with a correct signature, so others
  cannot wear the flash.
- `KeyBook` remembers the next index of every key that has been used, up to 16 keys, and never forgets. If you
  upload key A, then B, then go back to A, the old batches of A cannot run again. When it is full, it refuses a new
  key. If reading flash fails, it must refuse, and never treat it as empty.
- A return to factory defaults (web page, button at start, or no settings file) stops using the key, but keeps the
  ID of the key and the next index in NVS. So the former owner cannot command the device of a new owner, and old
  batches do not work even if the same key is uploaded again. There is no AT command for factory defaults.
- There are 4 places for assembling parts, kept apart by sender and index. The first two are only for the same
  callsign as the device (any SSID). A batch that got a new part within 60 seconds does not lose its place.
  Otherwise the batch with the fewest parts is removed first.
- Copies of the same part with different content can be kept side by side, at most 6 parts in total per batch. Up
  to 64 combinations are tried with the checksum, and then the signature is verified once. There is a pause of
  5 seconds after no fitting combination is found, and of 10 seconds after a wrong signature.
- It asks for missing parts after 30 seconds of silence, when it has at least half of the signature. If no new part
  arrives, it waits 60, 120 and 240 seconds, at most 6 times per batch. A batch is dropped after 10 minutes without
  a new part, or after 60 minutes.
- The receiver uses 8.9 kB of heap only while it is turned on and has a key.

Someone who fakes the callsign can still block the sending, like jamming, but cannot command the device.
Result of a simulation of the number of packets that the blocker has to send (`MEASURED` on the host, not on air).

| way of blocking | before | now |
|---|---:|---:|
| fake the callsign of the sender to take a place | 6 per hour | 240 per hour |
| any station, when the owner uses a callsign different from the device | about 40 per hour | about 120 per hour |
| fake parts with the same index | 1 per sending | 7 per sending |

The last row is an accepted limit. 7 fake parts that arrive right after a real part push the real part out of the
store of 6 parts, so that batch does not run. With 6 or fewer it still runs every time. The effect is like
jamming, and no wrong command runs. The fix is to send the same batch again.

A message from APRS-IS that an IGate puts on air is a third-party packet, with the real sender inside.
`parseMessage()` removes one outer layer according to APRS101 page 86, so the signature is compared with the real
sender.

## Allowed commands

Only the commands in the list of `signed_commands.cpp` are allowed. So a new command cannot be used until someone
adds it. The script has the same list, and a test compares both sides with every command in the source.

| group | result | reason |
|---|---|---|
| queries that end in `?` | run | read only. Passwords and keys answer `***` |
| `AT`, `AT+SAVECONFIG`, `AT+RESET`, `AT+RESTART` | run | needed for use. A restart must be last and waits for the reply to go out first |
| `IGATE_*`, `DIGI_*`, `TRK_*`, `WX_*`, `TLM0_*` for beacon, position, path, filter and telemetry | run | daily work of the station. Can be changed back through the same channel |
| `RF2INET`, `INET2RF`, `*FILTER`, `DISP*`, `*_DISPLAY`, `TITLE`, `TIMEZONE`, `H_UP` | run | do not affect access to the device |
| [Commands that add transmissions](#how-much-a-stranger-can-make-the-device-transmit) from the two groups above | run when signed | can make the device transmit until the channel is full |
| `CONTRAST`, `DIM`, `DISP_BRIGHTNESS`, `OLED_ENABLE`, `OLED_TIMEOUT` | run when signed | can make the warning on the screen dark or make it disappear |
| `RF_*`, `RF1_*` for frequency and modulation | **trial** | a wrong value makes the radio unreachable |
| `RF_EN`, `RF_MODE`, `RF_POWER`, `RF_LNA` and the `RF1_*` of the same names | **trial** when signed | turning on the transmitter, the modes that can transmit and the transmit power are the responsibility of the owner |
| `IGATE_EN`, `TX_TIMESLOT` | **trial** | cuts the APRS-IS path or makes replies impossible |
| `WIFI_MODE`, `WIFI_POWER`, `WIFI0EN`-`WIFI4EN` | **trial** when signed | cuts the APRS-IS and web page of the owner |
| passwords, SSID, keys, `HTTP_*`, `BT_PIN` | not allowed | every station can read the message, and it changes who can access the device |
| `*_MYCALL`, `*_SSID`, `IGATE_MONICALL`, `HOST_NAME` | not allowed | they are the identity of the station and the APRS-IS account |
| `IGATE_HOST`, `APRS_PORT`, `NTP_HOST`, `GNSS_TCP_*`, `MQTT_*`, `EN_MQTT` | not allowed | a new destination server may get the stored password, or send commands into the device |
| `VPN`, `WG_*`, `PPP_*` | not allowed | changes the network route and accounts |
| `AT_CMD_*`, `BT_*`, `UART*`, `EXT_TNC_*`, `GNSS_*` | not allowed | they are channels that take AT commands, or forward commands to other devices |
| `*_GPIO`, `*_PIN`, `*_ACTIVE`, `I2C*`, `MODBUS_*`, `ONEWIRE_*`, `COUNTER*`, `RF_TYPE`, `RF1_TYPE` | not allowed | tied to the board circuit. A wrong value may damage the circuit or stop the device from starting |
| `PWR_*`, `RESET_TIMEOUT`, `STARTUP` | not allowed | makes the device sleep or restart so that it cannot be reached |
| `TIME`, `SYNCTIME` | not allowed | the time is used to decide the expiry |
| `WIFI_AP_CH` | not allowed | takes effect only after a restart, so it cannot be tried |
| `LOG`, `LOGREAD`, `WIFI_SCAN`, `MODEM` | not allowed | the reply does not fit in one message, or they are used only with a cable |

A batch that changes values is accepted or cancelled as a whole, signed or not. AT commands accept any number, but
`AT+DIGI_INTERVAL=0` makes the device transmit without stopping. So the device keeps a copy before it runs the
commands, and after that checks with `fw::settings::checkChange()`, which uses the same table as the web page,
before it saves, restarts or starts a trial. A value that was already wrong and that this batch did not touch does
not count, but a value that only now takes effect because this batch turns on a switch does count. After
`AT+SAVECONFIG` only a restart command may follow, because what has been saved cannot be cancelled.

The mode and the public key can be changed only from the web page. There is no AT command for the mode.
`setMode()` and `uploadKey()` refuse while the web password is still the factory default or empty. Note that
Bluetooth and MQTT can set `AT+HTTP_PASSWORD`, so the security equals that of the weakest channel that is open.

An uploaded settings file does not open this channel. The device always sets the mode in the file to Off before it
applies it, even for a backup of the same device, and tells the user to turn it on again on the web page. The key
is not in the settings file.
The upload also turns the mode off in RAM, otherwise the next save would write the old mode over the new file. It
turns the mode off in `/last.cfg` too, because the device uses this file when `/default.cfg` is missing or cannot
be read. A save with mode Off already writes both files.

The factory button on the device changes only RAM. The values in flash come back after a restart, but the mode does
not. If the loaded mode is not Off, `checkFactoryResetButton()` saves the loaded values with mode Off before it
applies the factory defaults. If the save fails, there is a message in the log and the mode is Off until the
restart.

## Trial of values that can cut the contact

The state is in `Session` and uses `include/core/fsm.h`.

| state | what happens | leaves when |
|---|---|---|
| `Idle` | runs ordinary batches | there is a batch with a command of the trial group |
| `Announced` | saving settings is forbidden. Announces `TRIAL` with the old values | the reply has left the queue, or after 60 seconds |
| `Applying` | runs the commands, keeps a copy of the new values for saving, then waits for every radio to use the new values | the radios are ready. Or a radio refuses the values or 60 seconds pass, which restarts with the old values |
| `OnTrial` | uses the new values from RAM and replies the result with the new values | a correct confirmation message is received, or after 10 minutes |
| `Saving` | writes flash, then allows saving again. If it fails, tries again every 30 seconds | success, or the same 10 minutes pass |
| `Restarting` | waits for the reply to go out, then restarts with the values from flash | |

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Announced: batch with a trial
    Idle --> Restarting: batch with a restart
    Announced --> Applying: reply sent or 60 s
    Announced --> Idle: not possible, settings unchanged
    Applying --> OnTrial: all radios use the new values
    Applying --> Restarting: refused or 60 s
    OnTrial --> Saving: confirmed
    OnTrial --> Restarting: no confirmation in 10 min
    Saving --> Idle: saved
    Saving --> Restarting: not saved in time
    Restarting --> [*]: starts with the values in flash
```

The owner can end an unsigned trial from any state, and it goes back to `Idle` without a restart (`OwnerActs`).

- If the new values make taskAPRS hang, a timer of `esp_timer` restarts the device by itself 3 minutes after the
  batch is received, or 11 minutes after the values are changed. The timer stops when the confirmation succeeds or
  the trial is dropped. It does not cut a config write, and it lets taskAPRS run first after a wake from light
  sleep.
- The trial does not set up the radio chip itself. `src/radio/setup.cpp` does it, the same as for any other change
  of values. So the chip always matches `config`, even if someone changes a value back at once. The web page shows
  `Applying` the same as `Announced`.
- Flash holds only the old values during the whole trial. A power cut or a restart for any reason brings the old
  values back.
- Starting a trial does not write flash, and it can start only when the values in use match flash. Values that are
  only in RAM can come from an AT command without `AT+SAVECONFIG`, a Factory button on the web or the button on the
  device that has not been saved, and a save that failed. If a trial started with such values, they would be lost
  at a restart or would become permanent. So the owner has to choose first. The way out is to send a signed
  `AT+RESET`, which throws away the unsaved values, and then to sign a new trial batch. In Insecure mode the
  unsaved values may come from a stranger. `AT+SAVECONFIG` would keep those values permanently, so use it only when
  you are sure that all unsaved values are your own.
- During a signed trial, nothing can save the settings, including the web page and `AT+SAVECONFIG`, because it is
  the owner's own batch.
- The owner does not have to wait for an unsigned trial. Changing the mode, saving, uploading or deleting a
  settings file, and updating the firmware on the web page end the trial at once with `OwnerActs`
  (`src/messaging/owner_acts.h`). The old values come back without a restart, and then that work goes on.
  If the page being saved shows the values of a stranger, the answer is 412 with the old values, and you must press
  save again. No reply goes out on the radio. While `OwnerActs` exists, taskAPRS skips `service()`, so no command
  runs in between. An `AT+RESET` that has already been answered still restarts the device.
- A confirmation saves only the values that the trial batch changed. The device takes two copies of 3.6 kB before
  it runs the commands (without the memory the trial does not start), and takes a new one in the same place right
  after they run. Values that others change after that are in RAM and they have to save them themselves after the
  trial. If someone changes a value before the values are changed, the trial does not start. A window of a few
  milliseconds remains, while the commands run, in which the changes cannot be told apart.
- A trial and a firmware update cannot run at the same time. The one that starts first wins, and the other is
  refused with a reason (`src/app/firmware_update.cpp`). The exception is an unsigned trial, which ends when the
  owner starts an update.
- The same applies to a message with `AT+RESET` or `AT+RESTART`. During an update it gets the reply
  `NOT DONE, FIRMWARE UPDATE RUNS`, and no command in that message runs. Once it has been accepted, an update
  cannot start until the device has restarted. Commands over serial and the web page do not change.
- A signed batch does not wait for an unsigned trial either. If the batch changes values, saves, runs a trial or
  restarts, the trial of the stranger ends first and then the batch runs (`readyForSigned()`), so the signature is
  not wasted. A batch with only queries runs without ending the trial.
- A trial batch cannot contain `AT+SAVECONFIG` or `AT+RESET`, and a trial cannot start on top of a signed trial.
- If a command fails or a value does not pass the check, the old values come back at once and the trial ends
  without a restart. If the radio refuses the values, the device restarts with the old values. The reply may not be
  able to go out on that radio.

### Confirm with one message

The script draws a random secret of 160 bits for each trial, and puts its hash in front of the commands in the
signed batch.

```text
AT+TRIAL=<hash, 39 base 32 digits>^AT+RF_FREQ=433.775
```

The hash is SHA-256 cut to 192 bits, of a text of 5 lines separated by LF with no LF at the end.

```text
ESP32APRS confirm trial 3
<ID of the key as 32 lower case hexadecimal digits>
<ID of the destination device>
<index, decimal>
<secret, 32 base 32 digits>
```

The confirmation message is `#00A!<secret>`, 37 characters long. This header takes 49 characters, so a trial batch
can hold 189 characters of commands. A trial batch without this header, or an ordinary batch with it, gets the
reply `NOT ALLOWED`.

- The signature covers the hash and is already tied to the device, key and index. The hash includes these three
  values too.
- It is accepted only while the new values are in use (`OnTrial`). A message that arrives before that has no
  effect, because the owner has no way yet to see that the new values work.
- It takes effect once. It can be sent again any number of times, and gets an ack and the `CONFIRMED` reply again,
  but nothing is saved again.
- A wrong message costs one SHA-256, does not change the state, gets no ack, and does not block the correct
  message, however many arrive.
- Once it is sent, every station sees the secret, but it can only confirm what the owner has already confirmed. A
  new trial uses a new secret.
- Someone who jams the signal can stop the confirmation from arriving. The device then goes back to the old values.

**Send the confirmation only after you have heard the device itself with the new values**, for example its beacon.
Confirming too early makes values that cannot be reached permanent.

- A reply has no proof of who sent it. Any station can fake `#00A 1/1 OK` under the name of the device. So a reply
  alone is not enough.
- `BatchSender` refuses a confirmation until there is a reply other than `TRIAL ...`, because a message that is
  sent again and again would confirm the new values as soon as they change.
- If you hear the device with the new values but miss the reply, you can send the confirmation line as an ordinary
  unencrypted chat message to that device.

## Web page

The Signed commands page is after Messages. Every route under `/api/v1/commands` needs a login, including reads.

- The This device card shows the ID of the device, the key, the number of signatures used, the next batch and the
  trial that is running. It has the mode choice and a field for a new key. While the web password is still the
  factory default, no mode other than Off can be chosen and no key can be stored. Before it enters Insecure, the
  web page asks again and tells what follows from it.
- The Send a batch card sends a batch of commands to another device. It works even if this device has no key.
- The confirmation field is separate from the field where the batch is pasted. It appears when the batch is a trial
  and there is already a reply other than `TRIAL ...`. The button works when the user ticks that they heard the
  device itself with the new values. The web page does not confirm by itself.

## Sending a batch from the web page

`BatchSender` takes the whole pasted output of `signed_at.py sign`. `--tnc2` is recommended, because it has the
callsigns of the sender and destination to check before sending. The signature is tied to the callsign of the
sender, so `--from` must be the message callsign of the device that will send.

- It refuses before sending if the batch is incomplete, several batches are mixed, a repeated part differs, the
  checksum is wrong, or the sender and destination do not match.
- It sends one message at a time when the transmit queue is empty, with a gap of at least 2-25 seconds (default
  10 seconds), and then waits for the reply.
- It sends again only the parts that the destination asks for. If there is no reply at all within 100 seconds, it
  sends the whole batch again, at most 3 rounds.
- It stops after sending 4 times the number of parts, after 45 minutes, or when the user cancels.
- A confirmation message is sent again every 30 seconds until `CONFIRMED` is received, at most 10 times.

Result of a simulation of both sides, 400 rounds, a single channel at SF12/125 kHz, a gap of 10 seconds, random
loss equal in both directions, no digipeater. An ordinary batch has 19 messages (`MEASURED` on the host).

| loss per message | got a reply | messages sent, average (95%) | time, average (95%) |
|---:|---:|---:|---:|
| 0% | 400/400 | 19.0 (19) | 187 seconds (187) |
| 10% | 400/400 | 21.4 (24) | 245 seconds (329) |
| 20% | 399/400 | 25.3 (38) | 318 seconds (506) |

The whole trial process is a batch of 20 messages, two replies, a confirmation message and `CONFIRMED`, with the
user pressing confirm as soon as the reply is seen. The time the user takes to decide has to be added.

| loss per message | success | messages sent, average (95%) | total time, average (95%) | confirmation done after the value change, average (95%, max) |
|---:|---:|---:|---:|---:|
| 0% | 400/400 | 21.0 (21) | 211 seconds (211) | 10 seconds (10, 10) |
| 10% | 399/400 | 23.8 (27) | 277 seconds (359) | 19 seconds (40, 100) |
| 20% | 399/400 | 28.2 (43) | 361 seconds (556) | 33 seconds (100, 220) |

The rounds that did not succeed went back to the old values. The limit of 10 minutes is counted from the value
change, so at least six minutes were left in every successful round.

The gap of 10 seconds is counted from the start of one message to the start of the next. At SF12 one message takes
4.1 seconds. So the 187 seconds of an ordinary batch are 77 seconds of batch on air, 18 silent gaps of 106 seconds
in total, and 3 seconds of reply. The silent gaps leave room for a digipeater to repeat the message (another
4.1 seconds) and for other stations to use the channel.

| mode | gap | channel use, without / with one digipeater | whole process, no loss |
|---|---:|---:|---:|
| SF12 | 10 seconds | 41% / 82% | 211 seconds |
| SF12 | 6 seconds | 68% / collides with the digipeater | 135 seconds |
| SF9 | 2 seconds | 29% / 57% | 43 seconds |

So at SF12 you should not reduce the gap, except on a channel with no other station and no digipeater. Faster modes
can reduce it, using about 2.5 times the air time of one message, and not less than 2 seconds.

## Using the script

```sh
tools/signed_at.py keygen --key ~/aprs.key
tools/signed_at.py export --key ~/aprs.key          # the SAT1:... line to upload
tools/signed_at.py sign --key ~/aprs.key --from N0CALL-7 --to N0CALL-10 --tnc2 \
    --device A1B2C3D4E5F6 "AT+DIGI_EN=1" "AT+SAVECONFIG"
tools/signed_at.py resend --key ~/aprs.key 00A BDz
tools/signed_at.py confirm --key ~/aprs.key 00A --tnc2   # only after a reply with the new values
tools/signed_at.py status --key ~/aprs.key
```

The script shows the destination device, the expiry time and the commands line by line, and then asks before it
signs. Use `--yes` in other scripts. It remembers `--device` for each destination callsign, so you give it only the
first time. `--valid` sets the lifetime in hours. `--no-expiry` is only for a device without a clock.
The script does not send by itself. Every `sign` command uses one index.

The secret of a trial is written to the key file together with the index, before the signature is made. `sign` does
not show this value. `confirm` first asks whether you have seen a reply with the new values. It can be printed
again as long as it is one of the latest 8 batches.

**Using an index twice lets others fake commands.** So the script stores the new index on disk before it makes the
signature, and also records it in another place, `~/.local/state/esp32aprs-signed-at/`, by the ID of the key.

- If there is no record of that key on this machine, the script does not sign and does not export. So copying the
  key file to another machine does not work.
- The lock is by the ID of the key, so two copies of the file with different names cannot be used at the same time.
- `takeover` moves the key to a new machine permanently. You must give the number of the last batch and type
  `MOVE`, and it skips a quarter of the indexes of the key. You must never use that key on the old machine again.
  If you are not sure, create a new key.
- If you restore the file from a backup on the same machine, the script stops and tells the value to use with
  `skip`. If you restore the whole disk, the record is old too and the script has no way to know. Create a new key.
- After NVS is erased, run `export` again before you upload. The exported line holds the next index. If you use an
  old line, someone who recorded old messages can send them again.

## Possible extension: replies that cannot be faked

Not done yet. The device has only the public key, so it cannot prove its own replies. A fake reply can make the
owner confirm values that cannot be reached, but cannot make a command of someone else run. So the web page and the
script warn, and refuse a confirmation before there is a reply with the new values.

1. `export` adds a 128 bit answer key to the public key, and the web page stores both values.
2. The last reply ends with a MAC of 40 bits (8 base 32 digits) over the index and the reply, checked with
   `signed_at.py check`.
3. It uses 16 B of NVS per key, about 400 B of Flash (`INFERRED`) and 8 characters of the reply. The exported line
   would be secret.

## What is left

`REQUIRES HARDWARE MEASUREMENT`: the time to verify a signature, the stack watermark of taskAPRS while saving, a
power cut during an NVS write, and the change of radio and Wi-Fi during a trial. The static sum of the stack frames
is in `include/main.h`.
