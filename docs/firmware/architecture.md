# Firmware structure of ESP32APRS LoRa

[ภาษาไทย](architecture_TH.md)

This document tells where each job is, who owns the data, and the rules that must be kept when the code is
changed. For the other documents in this folder see the [document list](README.md).

## Overview

### Tasks and data flow

Data that crosses tasks is always a copy. Each queue and snapshot has a single owner. The first figure is the
path of a packet.

```mermaid
flowchart TB
    RF(["RF1 / RF2"]) <--> POLL["taskAPRSPoll<br/>radio, AX.25"]
    UART(["UART: KISS, AT"]) <--> SER["taskSerial"]
    POLL -->|frame + RF metadata| RXQ[("rxQueue")]
    SER -->|KISS frame| RXQ
    RXQ --> APRS["taskAPRS<br/>IGate, Digi, beacon,<br/>weather, telemetry"]
    BT(["Bluetooth:<br/>KISS, TNC2, AT"]) <--> APRS
    APRS --> TXQ[("txQueue")]
    NET["taskNetwork<br/>WiFi, PPP, VPN, NTP, MQTT, syslog"] -->|message for a heard station| TXQ
    TXQ --> SEND["pkgTxSend()<br/>in taskAPRS"]
    SEND -->|RF first| POLL
    SEND --> IS(["APRS-IS"])
    IS --> NET
```

The second figure shows the producers and the readers of the data.

```mermaid
flowchart LR
    GPS["taskGPS"] --> POS[("PositionData")]
    SEN["taskSensor"] --> SNAP[("SensorSnapshot")]
    RX["taskAPRS,<br/>taskNetwork"] --> HIST[("station and<br/>message history")]
    RX --> DQ[("display queue")]
    POS --> READ["taskAPRS<br/>web server<br/>loop(): display"]
    SNAP --> READ
    HIST --> READ
    DQ --> LOOP["loop()<br/>display, power,<br/>maintenance"]
    WEB["web, AT"] -->|settings snapshot| LOOP
    LOOP --> FS[("settings file")]
```

| Task | Created in | Priority | Core | Exists when |
|---|---|---|---|---|
| `taskAPRS` | `app/task_lifecycle.cpp` | 2 | 0 | every device |
| `taskAPRSPoll` | `app/task_lifecycle.cpp` | 3 | 0 | every device |
| `taskNetwork` | `app/task_lifecycle.cpp` | 0 (Xtensa), 1 (RISC-V) | 1 (Xtensa), 0 (RISC-V) | every device, stopped during Mode B |
| `taskSensor` | `app/task_lifecycle.cpp` | 1 (Xtensa), 4 (RISC-V) | 1 (Xtensa), 0 (RISC-V) | every device |
| `taskGPS` | `gnss/task.cpp` | 5 | 0 | GNSS is enabled |
| `taskSerial` | `app/task_lifecycle.cpp` | 6 | 0 | external TNC is enabled |
| FIFO worker | `radio_init.cpp` of the library | 5 | 0 | SX127x that uses FIFO mode |
| `web_job` | `web/job.cpp` | 5 | not set | during long web jobs, for example format |
| `loop()` | Arduino core | as the Arduino core sets | as the Arduino core sets | every device |

The stack sizes and where the numbers come from are in `include/main.h`.

### Layers of the code

```mermaid
flowchart TB
    MAIN["src/main.cpp, src/app<br/>boot order, task and power lifecycle"]
    DOMAIN["Domains<br/>aprs, messaging, gnss, position, weather, sensors,<br/>network, commands, display, web, storage"]
    RULES["Rules without I/O<br/>settings, *_rules, *_policy, *_fsm, core/fsm.h"]
    RES["Shared resources<br/>bus, board, config, rtos/latest.h"]
    HW["Drivers and libraries<br/>drivers, lib/LibAPRS_LoRa, RadioLib, ESP-IDF"]
    GEN["product/catalog.toml + platformio.ini<br/>choose files, libraries and tables at build time"]
    MAIN --> DOMAIN
    DOMAIN --> RULES
    DOMAIN --> RES
    RES --> HW
    GEN -.-> DOMAIN
    GEN -.-> HW
```

The dependency directions that must never be reversed are in [product line](product-line.md), and
`tests/domain_layout` checks them every time.

## Where to start reading

For the selection of features and drivers per product see [product line](product-line.md).

`src/main.cpp` is where the system is put together. Start reading at `setup()` to check the startup, and at
`loop()` to check the timed work. This file has only these two functions. Global objects stay with the module
that owns them. The variables in RTC memory are all in one file, `src/board/retained.cpp`, so that their order
in memory does not depend on how the files are split.

This table uses paths from `src/`. APIs that are used across domains are in `include/`.
Headers that are internal to a module are next to the files that use them.

| Job | Where to start reading | What must be kept |
|---|---|---|
| Power and board | `board/boot.cpp`, `board/i2c.cpp`, `board/battery.cpp`, `board/power.cpp`, `board/pmu_rails.cpp`, `board/axp2101.cpp`, `board/axp152.cpp`, `board/pmu_bus.cpp`, `board/pmu_state.cpp`, `board/battery_state.cpp`, `board/battery_voltage.cpp`, `board/led.cpp`, `drivers/ip5306.cpp`, `drivers/pcf85063.cpp` | Keep battery reading and power control apart from the sleep policy. Keep the GPIOs and the order in which the power rails are turned on for each model |
| Storage | `storage/log.cpp`, `storage/log_store.cpp`, `storage/log_ring.cpp`, `storage/log_format.cpp`, `storage/internal_volume.cpp`, `storage/card_volume.cpp`, `storage/sd.cpp`, `config/boot.cpp` | The log is in RAM and is lost on reboot, deep sleep or power loss. Flash is written only when `LOG_FLASH` is enabled, see [logging in RAM](log.md). SD start and insert/remove detection are in the storage part. Settings are loaded with LittleFS during boot |
| Periodic work | `app/maintenance.cpp`, `app/input.cpp`, `app/encoder.cpp`, `app/statistics.cpp`, `display/runtime.cpp` | Start at `loop()`. Keep the points that take save requests before and after work that may have to wait |
| Task lifetime and restart | `app/task_lifecycle.cpp`, `app/power_fsm.h`, `app/power_lifecycle.cpp`, `app/power_activity.cpp`, `app/restart.cpp`, `app/diag.cpp` | Starting network and sensor after wake uses the same set of parameters as at boot. Check that leases are released when sleep cannot be entered. Every intended restart uses `systemRestart()`, which first waits for the frame on the air and parks the radios, for at most 10 seconds. A LoRa frame longer than that is cut off, for example 255 bytes at SF12, 125 kHz, CR 4/8, which takes 14 seconds |
| Memory ledger | `app/memory_ledger.cpp`, `app/system_stacks.cpp`, `web/api_memory.cpp` | memory_ledger.cpp owns a fixed table of who has reserved how much RAM. An owner notes its known size where it allocates, without heap or log; what nobody notes is shown as unknown. Readers get a copy. The maintenance pass alone measures the stacks of the system tasks |
| Serial and Bluetooth | `commands/serial.cpp`, `commands/bt.cpp`, `commands/text.cpp`, `commands/setting_commands.cpp`, `commands/radio_commands.cpp`, `commands/log_commands.cpp` | The KISS parser of each stream is separate. The central AT handler is in `commands/at_command.cpp`. The commands that read or change one setting are in one table in `commands/setting_commands.cpp` |
| GNSS | `gnss/task.cpp`, `gnss/quality.cpp`, `gnss/clock.cpp`, `gnss/parser.h` | taskGPS is the only owner of TinyGPS++ (`gps` is declared in `gnss/parser.h` and defined in `gnss/task.cpp`). Check UART selection, TCP start and NMEA inside this task. For sending to the web page see `web/live.cpp` |
| Published position | `include/position/data.h`, `include/position/gnss.h`, `include/position/ui.h`, `position/ui.cpp`, `aprs/position_read.h` | `gnss/quality.cpp` publishes `PositionData` with `locationSeq`, validity bits and a fix age of 10 s. Readers use `copyLatest` or `capturePosition` (which waits for at most two ticks), hold their own `LocationCursor`, and show `--` when Busy. SAT/HDOP values are usable only when `qualityValid`, and speed/course only when `motionValid` (`captureFixQuality` returns Empty when there is no reading) |
| Settings | `config/defaults.cpp`, `config/board_defaults.cpp`, `config/persistence.cpp`, `config/save_slot.h`, `config/file.cpp`, `config/json_fields.cpp`, `config/groups.cpp`, `config/normalize.cpp`, `config/serial_settings.cpp`, `config/pin_uses.cpp` | The one who changes data takes a snapshot while holding `Edit`, then releases the lock so that the loop can write Flash. Check the order in which `Pause` stops taking work. The table in `json_fields.cpp` gives the key, the member, and the value used when the file does not have that key. It is used for both reading and saving. Key names must never be changed. Files of older versions are converted in `convertOldFile()`, checked with the sample files in `tests/config`. `config/groups.cpp` tells where each settings group is in `Configuration`, and `checkSettings()` reports the values that the web page will not accept, without changing them |
| Settings rules | `include/settings/schema.h`, `include/settings/groups.h`, `settings/schema.cpp` and one file per group in `settings/`, such as `radio.cpp`, `tracker.cpp`, `digi.cpp`, `hardware.cpp` | One table gives the type, range and options of each value. There is no I/O and no lock. The chip limits must match RadioLib, which `tests/radio_limits` checks against the real code of the library |
| Web | `web/webservice.cpp`, `web/config_files.cpp`, `web/realtime.h`, `web/assets.cpp`, `web/api.cpp`, `web/api_settings.cpp`, `web/api_files.cpp`, `web/api_messages.cpp`, `web/api_about.cpp`, `web/api_dashboard.cpp`, `web/api_stations.cpp`, `web/api_device.cpp`, `web/login.cpp`, `web/job.cpp`, `web/live.cpp`, `web/log_page.cpp`, `web/api_log.cpp`, `web/request_guard.cpp`, `web/firmware_upload.cpp`, `web/firmware_online.cpp` | Keep file writing through the storage page apart from saving JSON. Use copies that live long enough for async replies. Edit CSS and JavaScript in `web/` at the root, then `tools/web_assets.py` compresses them into Flash at every build. The generated header in the build folder must never be edited. See [web page rules](#web-page-rules) |
| Radio | `radio/poll.cpp`, `radio/setup.cpp`, `radio/chip_settings.cpp`, `radio/hooks.cpp`, `radio/power.cpp` and `lib/LibAPRS_LoRa/` at the root | The poll task calls the radio driver and AX.25 in the library. See [file map, states and retries](#radios-rf1-and-rf2). Check the timing of each mode on the matching hardware |
| APRS receive and send | `aprs/task.cpp`, `aprs/rx.cpp`, `aprs/tx.cpp` | The receive queue holds the frame and its RF metadata together. The send queue copies the message. The depth of the receive queue is set in `aprs/rx.cpp` and the size of the send queue in `include/aprs/tx.h` |
| Packet decoding and history | `aprs/packet.cpp`, `aprs/packet_type.cpp`, `aprs/parse_aprs.cpp`, `aprs/parse_{packet,position,mice,nmea,weather,telemetry,comment}.cpp`, `aprs/history.cpp`, `aprs/telemetry_owner.cpp` | Use the buffer of the caller to make TNC2. The parser takes only the packet and writes the result to the `pbuf_t` of the caller. The lifetime of the pointers is stated in `include/pbuf.h`. Each task that adds history holds its own `HistoryWorkspace`. Reading rows and telemetry values uses the same mutex, apart from the lock of messaging |
| Report building | `aprs/line.cpp`, `aprs/station.cpp`, `aprs/path.cpp`, `aprs/position_text.cpp`, `aprs/position.cpp`, `aprs/status.cpp`, `aprs/beacon.cpp`, `aprs/encoding.cpp`, `aprs/weather_report.cpp`, `aprs/telemetry.cpp`, `aprs/telemetry_frame.cpp` | The sender holds the buffer and passes its capacity in. `LineWriter` returns a length of zero when the text does not fit. `position_text.cpp` does not read config. `position.cpp` selects the values and `task.cpp` puts them into the queue |
| iGate and messages | `aprs/igate.cpp`, `aprs/igate_uplink.cpp`, `aprs/downlink.cpp`, `aprs/downlink_rules.cpp`, `aprs/digirepeater.cpp`, `messaging/message.cpp`, `messaging/message_text.cpp`, `messaging/message_cipher.cpp`, `messaging/history.cpp` | `igate_uplink.cpp`, `downlink_rules.cpp` and `message_text.cpp` hold the rules and the message formats as Sans-I/O. `downlink.cpp` holds the list of stations heard on the radio and the lines just sent from APRS-IS to RF, which is empty after a restart. Config, queues and ACK/retry are in `igate.cpp` and `message.cpp` |
| Signed AT commands | `messaging/lms.cpp`, `messaging/signed_*.cpp`, `messaging/plain_commands.cpp`, `messaging/batch_sender.cpp`, `web/api_commands.cpp` | A Sans-I/O core is connected to the device in `messaging/signed_at.cpp`. It is off by default and can be turned on only from the web page. See [format and limits](signed-at.md) |
| Network | `network/wifi.cpp`, `network/events.cpp`, `network/link.cpp`, `network/mqtt.cpp`, `network/ppp.cpp`, `network/ppp_link.cpp`, `network/ppp_fsm.h`, `network/vpn_fsm.h`, `network/name_servers.cpp`, `network/ntp.cpp`, `network/wireguard_vpn.cpp`, `network/syslog.cpp`, `network/syslog_format.cpp`, `app/log_lines.cpp`, `app/log_buffer.h` | `taskNetwork` is in wifi.cpp. events.cpp records the requests from the event task for `taskNetwork` to carry out. The owner of the APRS-IS session is in link.cpp and the owner of the MQTT client is in mqtt.cpp. Other domains use `include/network/aprs_is.h`, `include/network/mqtt.h` and `include/network/modem.h` (modem status without vendor types; `PPP.h` is only in `ppp.cpp` and `ppp_link.cpp`). The uplink health rules are in `network/uplink_policy.h` as Sans-I/O. With the feature `syslog` every task puts its log lines into the history of `app/log_buffer.h` through `app/log_lines.cpp` (static, no heap; lines have numbers, a new one takes the place of the oldest, and a few important ones are kept longer). Readers get copies and keep their own cursor: the sender in `taskNetwork`, which alone owns the UDP socket, and `web/api_log.cpp` for the page Logging. Nothing on that path may log |
| Pins and shared buses | `board/bus_pins.cpp`, `bus/i2c.cpp`, `bus/i2c_lifecycle.cpp`, `bus/i2c_device.cpp`, `bus/uart.cpp`, `bus/uart_policy.cpp`, `board/i2c_recovery.cpp`, `board/adc.cpp`, `board/digital_input.cpp`, `board/gpio_isr.cpp` | Keep the wanted value apart from the lease that was really granted. Users must release the lease before they send the ACK for a work pause. See [bus rules](bus-sensor.md) |
| Sensor worker | `sensors/worker.cpp`, `sensors/lifecycle.cpp`, `sensors/core.cpp`, `sensors/rows.cpp`, `sensors/row_table.h` | The worker holds a settings snapshot and issues one ticket at a time. The core takes time and results as data and checks the generation before it changes a row. The `sen[]` rows are declared only in `sensors/row_table.h`, for the sensor domain and the host tests of this domain |
| Sensor units | `include/sensors/quantity.h` | One table of name, unit and number of decimals by row type. The web page reads it through `/api/v1/sensor_types` |
| Sensor snapshot | `include/sensors/snapshot.h`, `sensors/snapshot.cpp`, `sensors/monitor.cpp`, `sensors/publication.h` | The owner of the rows publishes `SensorSnapshot` through `Latest<T>`. Readers outside the domain use `copyCurrent` when they send it out, log it or show it on the screen, and `copyLatest` for the web page, with `inputsVersion` captured together with the settings; then they release the guard before copying |
| Sensor dispatch | `sensors/sensor.cpp`, `sensors/binding.cpp` | Select the read source, use the ticket that the worker issued, pass the value or the failure to the core, and keep the published rows |
| I2C and Modbus | `sensors/i2c/`, `sensors/modbus/`, `sensors/modbus.cpp` | [Drivers per model](bus-sensor.md#one-driver-per-sensor-name-or-model) own their commands and register maps, and use the lease from the owner of the bus |
| On-device sensors | `sensors/battery.cpp`, `cpu_temperature.cpp`, `gnss.cpp`, `logic.cpp`, `pulse.cpp`, `pulse_plan.cpp` and `board/tsens.cpp` | Read battery, chip temperature, satellites, digital pins and pulse counters, split by data source |
| ADC and fan | `sensors/adc.cpp`, `ntc.cpp`, `fan.cpp` | Pin reading is in one place. One ADC owner is shared with battery and fan. The same NTC equation is used |
| Weather | `weather/adapter.cpp`, `weather/fields.cpp`, `weather/rain.cpp`, `weather/aprs.cpp`, `weather/json.cpp`, `include/weather/report.h`, `aprs/weather_report.cpp` | taskAPRS owns the WX cycle, the history and `ReportFrame`. It moves the history once per cycle, then renders APRS, MQTT and the log from the same frame. See [scope](weather.md) and [data flow across tasks](weather-data-flow.md) |
| Display | `display/panel_state.cpp`, `display/runtime.cpp`, `display/boot.cpp`, `display/queue.cpp`, `display/popup.cpp`, `popup_view.cpp`, `popup_layout.h`, `display/compass.cpp`, `display/screens/` | `panel_state.cpp` decides what the screen shows and until when (Dark, Page, Popup, Parked on `core/fsm.h`, as Sans-I/O). Only loopTask calls it, through `runtime.cpp`; other tasks can only put items into the queue. The queue owns the copies. Popup text is formatted in `popup_view.cpp` as Sans-I/O, the positions for each screen are kept in `popup_layout.h`, and it is drawn in `popup.cpp`. Each page is compiled separately and uses the shared fonts and bitmaps from `display/fonts.cpp` and `display/icons.cpp` |

On the 1W, the Fan FSM is in `src/sensors/fan_fsm.h` and uses the central helper of the project. `fan.cpp` is the
adapter that reads the NTC and drives the PWM. The sensor worker holds the lease while it works, and the loop
commands a stop after the pause is confirmed. The fan state is independent of the permission to use the PA and
TX.

### Three paths to follow when you change code

1. **System startup**: follow `setup()` from the allocation of the receive queue and the I2C resources to
   `allocatePacketStorage()` in `app/packet_storage.cpp`, then the hardware start and the config load.
   The setting of the temporary AP depends on the reason for the reset. Then bus, power, screen and UART start
   as the model requires. The ADC owner is set after the UART is approved and before Modbus is prepared,
   before `startBootTasks()` and `initMaintenanceTimers()` are reached.
2. **Packet receive**: both the radio callback and the KISS callback put data into the same queue.
   `taskAPRS` receives its own data and then builds TNC2. History and screen get copies whose lifetime is
   separate from the buffer of the task.
   The classification is done only once, from the information field after the requests have been expanded.
   The flags are shared within one receive pass.
   The outer path is kept for forwarding. The telemetry owner reads from the original TNC2
   before the parser changes its own copy.
   The old index of a row is only the position to check first. Under the mutex, the type,
   the name and the callsign including the SSID must be checked before the update.
   When it is sent through the iGate, follow the policy in `aprs/igate.cpp`, then check the write through
   `network/link.cpp`.

   ```mermaid
   sequenceDiagram
       participant R as taskAPRSPoll or KISS
       participant Q as rxQueue
       participant A as taskAPRS
       participant T as txQueue
       participant O as RF / APRS-IS
       R->>Q: copy of the frame and RF metadata
       Note over R,Q: a full queue drops the newest frame
       Q->>A: one frame per pass
       A->>A: AX25Msg, then TNC2 in the workspace of the task
       A->>A: KISS mirror, MQTT, history, display, message, web
       A->>T: IGate line, after the filter of the IGate
       A->>T: Digi frame with the new path and a delay
       A->>O: pkgTxSend every 100 ms, RF before APRS-IS
       Note over A,O: a slot stays taken until every output has the packet or it is too old
   ```

3. **Save and sleep**: the one who edits submits a snapshot before it waits for the result. `loop()` calls
   `fw::settings::service()` at the start of a pass and between work that may have to wait.
   `servicePowerLifecycle()` is at the end of the pass, so that a cancel of Mode B/C finishes its work in that
   pass before a new one starts. Check the events and the waiting times in `tests/config_save/` and
   `tests/sensor_lifecycle/`.

   ```mermaid
   sequenceDiagram
       participant W as Web or AT
       participant C as config
       participant S as save slot
       participant L as loop()
       participant F as LittleFS
       W->>C: Edit takes the lock, changes the values
       W->>S: save() submits a snapshot
       W->>C: releases the lock
       L->>S: service() claims the snapshot
       L->>F: writes the file
       L->>S: result
       S-->>W: saved or failed
       Note over W,S: not claimed in time: the request is cancelled and save() fails
   ```

### The order that setup() has to keep

Each row says that the call on the left must come before the calls on the right in `setup()` of `src/main.cpp`.
`tests/boot_order/run.sh` reads this table and compares it with the real order. When you add a call that has to
wait for another one, add its name to a row. An optional peripheral that fails to start writes a log line and
`setup()` goes on. When the AXP2101 does not answer, a board that depends on this chip keeps waiting in a loop
as before.

| Must come first | Users | Reason |
| --- | --- | --- |
| `initializeI2cOwners` | `initEarlyHardware`, `initPrimaryI2c` | A bus must have an owner before anyone asks for approval |
| `initEarlyHardware`, `initPowerAfterSettings` | `initPrimaryI2c`, `PowerOn` | Set up the PMU and approve the PMU bus before the devices are powered |
| `loadBootConfiguration` | `initPowerAfterSettings`, `initPrimaryI2c`, `PowerOn`, `startStorage`, `initSecondaryI2c`, `initBootDisplay`, `publishSerialSettings`, `initModbus`, `startEncoder`, `startBootTasks` | The settings must be ready before the users of the values |
| `initPrimaryI2c` | `restoreClock`, `initBootDisplay`, `initializeAdc`, `startBootTasks` | Approve the bus before the devices on it are used, and record the pins that the ADC must leave alone first |
| `PowerOn` | `startStorage`, `restoreClock`, `initBootDisplay`, `initModbus`, `sendGnssBootCommand`, `startBootTasks` | Power comes before the card, clock, screen, sensors, GNSS and radio |
| `initSecondaryI2c` | `startBootTasks` | Approve the second bus before the sensors |
| `checkFactoryResetButton` | `publishSerialSettings`, `startBootTasks` | The factory reset changes config before there are readers |
| `publishSerialSettings` | `initUarts` | The UARTs use the published copy of the values |
| `initUarts` | `initModbus`, `sendGnssBootCommand`, `startBootTasks` | A port must have an owner before data is sent or received |
| `initRxQueue`, `allocatePacketStorage`, `countLostInSleep` | `startBootTasks` | The tasks use the queue and the tables from their first pass |
| `initializeAdc`, `initializeDigitalInputs`, `initializeTsens`, `initializeSnapshots`, `initializePositions`, `initModbus` | `startBootTasks` | The tasks read and publish through these owners |
| `startEncoder`, `installGpioIsrService` | `startBootTasks` | The core that takes the GPIO interrupts must be set before the tasks attach their handlers |

### Screens and shared resources

| Screen | Files in `src/display/screens/` |
|---|---|
| Coordinates and heading | `gps.cpp` |
| Station count and order | `packet_count.cpp`, `last_heard.cpp` |
| System and statistics | `system.cpp`, `statistics.cpp` |
| Wi-Fi and radio | `wifi.cpp`, `radio.cpp` |
| Sensor list | `sensors.cpp` |

`src/display/driver.h` gives the screen type that the product uses. `oled.cpp` or `st7735.cpp` creates the
instance. Avoid including a font file that defines a whole bitmap in several translation units; let each page
use the declarations from `src/display/fonts.h`.
When you add a screen, check the builds with OLED, with ST7735, and with the screen disabled.

## Decision principles

1. Keep the protocol behaviour, the radio and DSP deadlines, data consistency and resource lifetimes.
2. Among the options that pass the first rule, choose the structure that can explain who owns the data, that
   lets domain rules be tested apart from I/O, and where each rule is fixed in only one place. Avoid adding
   layers that have no clear job.
3. Static RAM, heap and stack may be increased as needed when they stay within budget and the benefit can be
   explained. For example, let a task hold its own workspace, keep a snapshot until sending is done, or leave
   extra stack for a deep path. Avoid merging buffers whose lifetimes overlap, hiding state in globals, or
   copying logic to save a few bytes. Keep the stack frame apart from the stack reserved per task, and keep
   heap that stays held apart from temporary peaks.
   Count the cost at the highest concurrent use, including the number of tasks, slots, connections and copies
   that are alive at the same time. For example, 128 more bytes per row in a table of 30 rows uses 3,840 more
   bytes when all rows are allocated. When use jumps, grows with load, or little space is left, compare the
   options, measure the watermark, the peak and the largest free block on the most limited board, and check
   repeated use before the change is accepted.
   The limit of use and the behaviour when space is full must be defined. Memory must never grow without bound.
4. Use measurements to fix slow spots that have a real effect. Keep the module boundaries that make the code
   easy to maintain while the total stays within budget. Check the number of calls and branches by how often
   they really run. For AT, Web and startup, measure the response time and the effect on concurrent receive and
   send.

For example, AT uses one parser to split the name and the form of a command, and passes the result to the
handler of each domain, which reads or changes the value it receives by reference. Replying through UART,
Bluetooth, MQTT or APRS is the job of the adapter. Keep the lifetime of borrowed input and copy only the data
that has to cross tasks.

## Processing time budget of the whole system

The CPU usage of comparable work may grow by **no more than 5 points in total** to make the code easy to read.
For example, from 1.1% of one core to no more than 6.1%, not 5% of the old time. CPU that is still idle may be
used. Necessary checks are not removed to reduce background work that is within budget.
A difference of **1% per routine** is a signal to check the cause and the proportion.
A routine above 1% may be accepted when the total is within budget and all real-time requirements are met.
This limit applies to time only. Judge RAM, stack, heap and Flash by the resources that each board really has
left.

1. Measure against the commit before that set of work began, to see the total effect of the whole line. Use the
   previous commit to find the cause at one spot. Keep the results against different baselines apart.
   The 5-point budget does not start again when the commit or the domain changes.
2. Define the workload in advance. State the board model, CPU frequency, toolchain, flags, frame rate and mix,
   data sizes, number of jobs completed, and concurrent jobs. For example RF receive alternating with Serial,
   iGate on the LAN, sensors and screen, including burst periods, split by use case. Measure repeatedly after
   warm-up and alternate the order of the base and the new version.
3. Let `T` be the CPU time spent on the same workload, summed over all cores. Count the time of each task and
   ISR only once. Take out idle, sleep and I/O wait time. Report per core together with the time from receive
   until the work is passed on successfully.
   Decide with `100 * (T_new - T_base) / T_window`, in points of one core. Report
   `100 * (T_new - T_base) / T_base` as supporting data.
   If the completion rates differ, check throughput and drops first.
   Do not let incomplete work, or data that used to be skipped because of a bug, make the numbers look better.
4. When an estimate has to be made from several parts, use `sum(count_i * exclusive_time_i)` over work that
   does not nest. For example, a routine that takes 2% of the base time and becomes 20% slower adds about 0.4%
   to the total if the other parts stay the same. Never add up per-routine percentages or count the time of a
   callee again in its caller. Show the assumptions as INFERRED.
   If the base does not complete all the work, or there is no total measurement on the board yet, state what
   cannot be compared yet.
5. Review p50/p95/p99, worst case, queue depth, drops and the deadlines of ISR, DSP, UART and radio separately.
   Even when the total passes, it must be fixed if a deadline is missed or data is wrong. When results vary
   close to 5 points, test more before you conclude.

## FSM rules

See [bus and sensor structure](bus-sensor.md) for the holder of the physical bus,
the scope of SensorCore and the hand-over of results from adapters.

Use the central helper in `include/core/fsm.h` for FSMs that need the same mechanism.
The owner of each domain defines an `enum class` for states, events and reasons, and uses `switch` for the
rules. Keep instances according to the lifetime of the work, for example one instance per stream. Keep the
common part apart from Arduino, GPIO, clock, scheduler and message formatting.

| Step | Contract |
|---|---|
| Take an event | The owner passes in an unsigned time and the related facts. There is only one writer of the state |
| Check guard | State the result: change state, stay, reject, defer or retry, with the reason based on observable data. If user permissions are involved, the adapter checks them before it sends the event |
| Change state | Call `onExit` while still in the old state, record the new state and its start time, then call `onEntry` only when the state really changes. Hooks with no work may be left out |
| Do I/O | The coordinator checks and takes the lease on the real resource, does the work outside the hooks, then sends the result as an event for the rules to decide on. Work that has not succeeded yet must have a way to retry or cancel |
| Check status | Read a snapshot as a copy, made of state, last event, reason, start time of the state and retry count. The owner handles synchronization before the copy is sent across tasks. Format text after leaving the lock |

Example of bringing the system back: when power-on succeeds but not all workers are created, enter `Starting`
and retry only the missing ones. Use `Awake` only when everything is really confirmed ready. Waiting in a loop
or getting the same request again should not call the entry hook again.
Reject a nested dispatch while the same event is being processed; send the next event after control has
returned. The protection against re-entry in the helper does not give permission for concurrent calls from
several tasks.

The power FSM in `src/app/power_fsm.h` is this example. Mode C and power off are not in the figure
because deep sleep does not come back to continue; the device starts again from `setup()`.

```mermaid
stateDiagram-v2
    Awake --> ParkedA: EnterA
    Starting --> ParkedA: EnterA
    ParkedA --> RestoreA: WakeCheckA, ForceA
    RestoreA --> Awake: RestoreResult ok
    RestoreA --> RestoreA: RestoreResult retry
    Awake --> SleepingB: EnterB
    Starting --> SleepingB: EnterB
    SleepingB --> RestoreB: WakeB
    RestoreB --> RestoreB: RestoreResult retry
    RestoreB --> Starting: RestoreResult ok
    Starting --> Awake: WorkerStartResult ok
    Awake --> Starting: WorkersMissing
```

Test the rules as Sans-I/O with simulated time. Check hook order, timeouts across rollover, retries,
events that arrive late, and cancels that overlap with ACKs. Keep the atomic handoff of ISRs and the parsers
that have per-byte state when moving them gives no clear benefit. Avoid a central task and queues that
duplicate what FreeRTOS already has.

### The modem link and the VPN tunnel

`network/ppp_fsm.h` and `network/vpn_fsm.h` hold the two states. Only `taskNetwork` dispatches. The event task only
records facts: the link came or went, and when the next attempt may follow.

**`PPP.end()` runs only in `Stopping`, after the release.** The order is fixed: `modemUp()` turns false, the VPN
releases the netif of the modem under the lwIP core lock (`vpnReleaseModem()`), then the driver is ended. `Starting`
follows only from there, and a failed start goes down the same way. `modemUp()` reads an atomic and may be called
from any task. `PPP.connected()`, `linkUp()` and `cmd()` belong to `taskNetwork`, because `PPP.end()` deletes what
they read. The one exception is inside the library: a `PPP.begin()` that fails ends itself, before its netif has had
an address.

```mermaid
stateDiagram-v2
    [*] --> Off
    Off --> Stopping: Restart
    Waiting --> Stopping: Restart
    Online --> Stopping: Restart
    Stopping --> Starting: Released
    Starting --> Online: Result ok
    Starting --> Waiting: Result not ok
    Starting --> Stopping: Failed
    Stopping --> Waiting: Released after Failed
    Off --> Waiting: Result, nothing was stopped
    Waiting --> Off: Result Disabled, Deselected
    Off --> Online: LinkUp
    Waiting --> Online: LinkUp
    Online --> Waiting: LinkDown
```

A released tunnel is `Detached`: its socket stays bound to the number of the netif that it had, and nothing is sent
until `wireguardif_changedevice()` binds it again, which the renewal does when a link comes back. The socket is not
bound to number 0, which lwIP would route by default. That lwIP looks the netif up by number at each send stays the
second protection.

```mermaid
stateDiagram-v2
    [*] --> Off
    Off --> Waiting: Wait
    Off --> Connecting: SetUp ok
    Waiting --> Connecting: SetUp ok
    Waiting --> Off: SetUp not ok
    Connecting --> Online: Answer yes
    Online --> Offline: Answer no
    Offline --> Online: Answer yes
    Connecting --> Detached: Release
    Online --> Detached: Release
    Offline --> Detached: Release
    Detached --> Connecting: Attach, no answer before
    Detached --> Online: Attach, answered before
```

## Module boundaries

Split files by data owner. `.inc` must never be used in `src/`. Each `.cpp` includes what it needs itself.
Declare what callers need in `.h`. Keep internal functions that are used in one place in the same `.cpp`.
Use a private header for helpers that should be visible at compile time to several translation units, such as
small logic inside a per-byte loop, after the assembly has been checked. Keep the old data lifetimes. Do not
move a whole implementation to hide it in a header, and do not include `.cpp` to get around the linker.

Finding one more branch in screen work is not a good enough reason not to split a file.
Measure per packet or per draw, and keep it apart from the cost in ISRs or per-sample loops.

- Group by job. File names use `snake_case` and headers end in `.h` only.
  Files that come from LibAPRS and vendored libraries keep their old names, and mocks use the name of what
  they replace. `tests/domain_layout` rejects wrong names and has a list of exceptions. Keep internal headers
  close to the implementation, and keep contracts that several domains share in `include/`. Avoid adding
  globals to headers.
- Do not split out small functions only to reduce the lines in a file, especially per-byte and per-bit loops.
- Changes to sensor formulas, queue policy, retry times and packet formats should be reviewed apart from
  restructuring work.

## Sharing the TNC2 space within one task

`taskAPRS` allocates one workspace before it enters its loop. It calls `packet2Raw()` through
`include/aprs/packet.h` and `src/aprs/packet.cpp` when it receives a frame and when it builds a new Digi path.
A step that uses a pointer from `String::c_str()` must finish reading before the text is changed or the same
space is used again. The send queue, the screen queue and the history hold their data separately. Keep the
KISS path that uses the original frame when there is no TNC2 text.
The history changes size only when needed. The metadata must not be replaced until a copy of the text can be
stored.

## Data shared between tasks

| Data | Owner and how to access |
|---|---|
| `pkgList` and `Telemetry` | `allocatePacketStorage()`, called by `setup()`, allocates the same pair of tables at the same RTC locations for the pointers only. `aprs/history.cpp` uses one mutex to keep the indexes related |
| Lists on screen and web | The screen picks at most 6 rows without sorting the real table. The web calls `snapshotPacket()` per row and passes in the space for the text. An index may be reused when the history is full |
| `msgQueue` and `msgID` | `messaging/history.cpp` handles the lock and the ACK search. It copies the text out to format it, then checks the same entry again before it counts a retry. The web holds a `MessageHistorySnapshot` until the page is built |
| RF receive data | `aprs/rx.cpp` copies the RF values into the queue with the message, keeping the KISS callback apart from the radio one. `taskAPRS` hands text to the web page through `showLive()` and places the latest copy for HTTP in `web/realtime.h` |
| Network pause or stop | `taskNetwork` opens a window for stopping between work rounds, after the resources of the previous round are released. `loop()` must take this window before it does suspend or delete, and give the permission back when the stop fails |

Use `fw::TaskMutex` in tasks only, with separate locks for station history, chat history and the HTTP data
slot. When a text has to change size, get the space outside the lock, then find the row again before the
pointer is changed. Release the old space after the lock is released. These locks must never be held while
sending data, drawing the screen or waiting for a device.

## Ownership of received frames and KISS output

1. `taskSerial` and `taskAPRS` each hold their own `KissParser`, for UART and Bluetooth
   respectively. The byte receive state and a pending escape exist only within that stream.
2. `ax25_decode_body()` checks address, control and PID before it passes an `AX25FrameView`
   to the callback. The data still belongs to the decoder and can be read only during the callback.
3. `queueRxMessage()` copies the body without the FCS into `AX25Body`, with the number of repeaters and the RF
   values, then sends the copy through a FreeRTOS queue of 5 slots without waiting. When it is full, the new
   frame is dropped.
4. `taskAPRS` calls `ax25_unpack()` to build the `AX25Msg` for the application, and expands requests
   such as `?RSSI` on the text of the application only. Both UART and Bluetooth call
   `kiss_wrapper()` with the original body of the item taken off the queue.

A pointer from a callback must never be stored for use after the callback ends, and KISS must never be rebuilt
from the TNC2 text, because some data, such as address flags and NUL bytes, may not stay the same.

## Web page rules

All web pages are at `/app`. They are JavaScript modules in `web/` and read JSON from `/api/v1`. The addresses
of the old pages lead to the new pages. The new place of every field is in the
[map of old and new pages](../web-ui-map.md).

- Public data can be read without login. A request that changes a value in the device, sends data on the air
  or on the network, writes or deletes a file, or resets the passwords needs a login every time. A public reply
  must never contain a WiFi name, a user name, a password or a key. The list of public routes is in
  `tests/web_guard/routes.py` and `tests/web_api/test.cpp`
- `request_guard.cpp` must be registered before every route. It rejects a change request that the browser
  reports as coming from another web site (403), a change with GET (405), and a change without login (401),
  before the library stores the body on the heap. If you add a GET that reads arguments outside `/api/`, add
  its path in `readsQuery()`
- `/api/v1/messages` sends the messages of the chat page, including messages that the device has decrypted, so
  it needs a login. The page asks every 2 seconds with the last version number. If the table has not changed,
  the device replies with the number only. An event stream must never be used, because the library answers it
  by itself before the login is checked
- The DashBoard page asks `/api/v1/statistics` every 3 seconds and reads `/api/v1/stations` again when the
  `heard` number changes. The device builds the list one row at a time in `web/stations.cpp`, so it does not
  need a buffer as large as the whole list
- Check the login only through `fw::web::loggedIn()` in `web/login.h`. An empty name or password does not
  allow access without login. When the check fails, reply with `askLogin()`, which asks for the password (401)
  or tells how long to wait after five wrong entries (429), as in `web/login_limit.h`
- A Digest header can be used only once, with the stated address and method. `web/login_nonces.h` remembers the
  nonces it has given out for at most one hour and counts `nc` so that requests may overtake each other by up
  to 64 numbers. An unknown nonce with a correct password is answered with `stale=true`, so the page goes on by
  itself. The result of the check stays with the request (`request->login`). The same header must never be
  checked again by your own code
- The request headers arrive before the login check, so the library in the project limits them to 4096 bytes,
  64 lines and 32 arguments (431). Test whole requests through the real library in `tests/web_server`
- A list with no length limit, such as a file list, is sent one row at a time with `JsonList` in
  `web/json_list.h`. A `String` that grows with the data must never be built up
- A firmware update through `/update` replies with the result first, then reboots when the connection closes.
  If it fails, it replies with the reason and a 4xx or 5xx status. The update from a server is in
  `web/firmware_online.cpp`
- All handlers run in the `async_tcp` task, which has a 5-second watchdog. A handler must never connect to
  another server or do work that may take longer than that. Use `startJob()` in `web/job.h`, which runs one job
  at a time in a separate task. The page asks for the result at `/api/v1/device/job`. A job that reads from a
  server uses `HttpGet`, which has a limit on the total time and on the silent time. There are three jobs now:
  check for a new version, install from the server, and format. During format, a handler must never open a file
  (`storageFormats()`)
- A reply of the settings API only says whether a password or key is set (`set`), and does not send the value
  out. A value that is not sent in stays as it was, and an empty text deletes the value, except for fields that
  must not be empty
- Copy the values that are used under `fw::settings::Read`, then release it before the JSON is formatted into a
  fixed-size buffer. A reply that is too long reports an error. A cut-off message must never be sent
- To add a settings page, add a group in `src/settings/` and one row in `groups` of `src/config/groups.cpp`. If
  something has to be done after saving, add a row in `effects` of `web/api_settings.cpp`.
  Ranges and options must never be written again in JavaScript. `web/form.js` draws the form from the reply of
  the device
- A list with many rows uses one route per row, such as `sensor/1` to `sensor/10`. Each row has its own tag.
  The page loads settings when the user opens that part, so looking at live values does not ask for a login
- Values that are spread over several places in `Configuration` are put into one draft with `place()` in
  `src/settings/placed.h`. The part that IGate, Digi and Tracker share is in `web/station.js`
- Live sensor and weather values are read from snapshots through `fw::sensor::captureMonitor()` and
  `fw::wx::captureLive()`. A value that is missing or not usable is sent as `null` and shown as `--`. It must
  never be replaced with 0
- Every route of `/api/v1/settings` needs a login, reading included. Secret values use `Kind::Secret`, which
  sends only whether the value is set
- An old value that the chip rejects must stay as it is, be shown with a mark, and not block saving of other
  values. It must never be replaced with another value on its own
- Live data that the page receives without asking has a single owner, the task of the web server
  (`web/live.cpp`). Other tasks leave a copy with `fw::web::showLive()` and must never call `AsyncWebSocket` or
  `AsyncEventSource` themselves. Messages go out in the poll round of the client, about every half second. Each
  stream takes at most 4 clients. A fifth one gets the place of the oldest one that has been silent for more
  than 30 seconds. If all of them still answer ping, the web page of the device gets the place of the oldest
  program (a client that sends no `Origin`). Otherwise the fifth one is closed with code 1013
- The project owner has decided that packets and positions are public data, so port 81 does not ask for a
  login and accepts programs that send no `Origin`. If there is an `Origin`, its host name must match `Host`
  (the port is not compared). So other web pages cannot read the stream, but a program can fake `Origin`.
  Data that needs a login must never be added to the stream
- Show text from the air only through text nodes. Keep every name on the web page (label, heading, button,
  option, status) in `web/text.js`, which is always English, and keep help texts, warnings and errors in
  `web/help.en.js` together with `web/help.th.js`. A new text must be in both files in the same change.
  `tests/web_pages/check.py` reports missing or extra keys. `web/help.js` has the list of
  languages, selects one by `web.language` of the settings and uses the English text in place of a missing one.
  A new language needs a line there and its own `web/help.<code>.js`, nothing in the firmware. AT, serial and log are in English only
- Reply to errors with `sendProblem()` of `web/api_reply.h`, which sends `error` in English together with
  `code`. One code has one message. Text from the client must never be put into `Problem`

## Data boundaries and compilation

- `include/config.h` declares the shared instance of the application in one place. The definition
  `Configuration config` is in `src/config/active.cpp`, apart from the code that reads and writes the file, so
  host tests can link that code with their own instance. No other global constructor reads this value.
  The shared declaration does not change who may write, and does not add locking of the values at run time
- `include/network/aprs_is.h` is the API to read the status and write lines. The socket stays inside
  `network/link.cpp`. The handshake and the data receive stay in the network task as before
- `include/commands/text.h` and `include/radio/power.h` let other parts use the text and transmit power
  functions without pulling in the whole application. The old header still passes the declarations on to stay
  compatible
- The file layout may change the order in which the linker places global objects, even when the functions are
  the same. When you move a file that has `RTC_DATA_ATTR`, check the real addresses of `msgID`, the counters
  and the tables in the ELF. When one global constructor reads an object of another file, check the order in
  the linker map

## Build conditions in `#if`

The code reads as one path. Use `#if` only when a library or symbol does not exist on that target, or the API
differs so much that both sides cannot compile. The order of choice is:

1. `if constexpr` with the values in `include/core/features.h` (`fw::feature`), `include/core/chip.h`
   (`fw::chip`), `include/display/present.h` (`fw::display`) and `include/board/profile.h` (`hasFan`,
   `hasEncoder`, `hasIp5306`, profile)
2. The config fields are all there in every env. Table rows are filtered at compile time with
   `include/core/table.h`
3. Whole files of a feature: `tools/build_parts.py` does not compile them when the plan of the env does not
   have that part. The plan comes from `custom_*` in `platformio.ini` and `product/catalog.toml`, see
   [product line](product-line.md).
   Files of parts that the board profile states (`FW_HAS_...`, `FW_IS_BUOY`) still have a whole-file guard,
   because if they were simply compiled, gc-sections could remove the code, but the unwind tables and strings
   of the file would still go into the image. A disabled feature must not add code, libraries, global
   constructors or buffers to that env. A config string that belongs to that feature is therefore only 1 byte
4. APIs that differ by chip: one header per topic, such as `include/board/sleep_wake.h`,
   `src/commands/bt_port.h`
5. Board selection: `custom_board = <name>` points directly to a file in `include/board/profiles/` (the build
   passes it as `FW_BOARD`)

The general layers do not know about features: `ExternalUart` is passed from `main.cpp` to `initUarts()`, and
`src/bus` must never mention the modem.

`#if` conditions for features, boards and PSRAM (catalog defines, `FW_HAS_...`, `FW_IS_...`, `BOARD_HAS_PSRAM`)
may exist only in the layers that adapt to hardware or libraries, which is where a header or symbol really is
there or not.

| Layer | Reason |
|---|---|
| `include/board/`, `src/board/`, `src/drivers/` | Facts of the board, and chip objects that exist only on some boards |
| `include/core/features.h`, `include/display/present.h` | The only places where a flag becomes a C++ value |
| Headers of contracts whose feature can be disabled, such as `commands/bt.h`, `network/modem.h`, `network/mqtt.h`, `storage/log.h` | The real function paired with an empty function, so callers have no conditions |
| Private adapters of screen, PPP, MQTT, PMU, fan, radio (`radio_internal.h`) and packet storage | The library or memory exists only in some products, and some host test files are compiled without the flags |

The list of real files is `may_ask` in `tests/domain_layout`, which fails when there is a condition outside the
list, or when an entry of the list is no longer used.
Portable domains (aprs, messaging, position, weather, settings, radio, web, network) do not name a board or
`FW_...`. Chip and ESP-IDF conditions are in the adapters where the symbols differ, such as
`board/sleep_wake.h`, `board/adc_driver.cpp`, `src/commands/bt_port.h`.

## Radios RF1 and RF2

`taskAPRSPoll` in `src/radio/poll.cpp` calls `APRS_poll()` every 10 ms. One pass serves both radios under
`radioMutex`. The files in the table are in `lib/LibAPRS_LoRa/`.

A task that changes radio settings writes them only through `fw::settings::Edit`. It does not have to tell the
chip to be set up. This works for AT, the web page, the API, LoadCFG and Factory. `taskAPRSPoll` sees the new
generation through `src/radio/setup.h` and compares `RadioConfig` with the set that the chip was last set up
with. When the values have been stable for 300 ms, or after 1 second, it sends all frames that the radios have
already accepted, then calls `APRS_init()` with the `RadioSettings` that `chipSettings()` picked from the
compared values. The copy is on the stack, so the chip can be set up even when little heap is left. Each chip
setup asks the chip first. If it does not answer within 20 ms, the setup is dropped and tried again after 1, 2,
5, 10 and then every 30 seconds (for SX127x, RadioLib finds out by itself, about 160 ms). This work still waits
for the chip and the mutex, so it must never run in the AsyncTCP task.

Before `pkgTxSend()` gives a frame to a radio, it must hold `fw::radio::SameSettings`, which is true when the
stored values match the chip, and which keeps both from changing until the radio has the whole frame. While
values are being changed, packets wait in `txQueue`. `/api/v1/radio` says that it is waiting with
`radio_pending`.

If the new values do not yet fit together as a set by the rules in `src/settings/radio.cpp`, the chip keeps
using the old values. This wait may never end by itself. So the send queue asks `setupHeld()` and treats that
radio like a failed radio. A value that the chip was already using before is not counted as wrong.

`include/board/profile.h` selects the board profile from `include/board/profiles/` by the flag of the env, and
is the only place that selects by board name. A profile holds the name, the pins wired on the board, the radio
chip model and the `FW_HAS_...` of parts that need specific code. Pins that the user can set are the default
values of a new device; the running code reads them from settings only. Pins of parts that are permanently on
the board and are not in the settings, such as LED, battery ADC, encoder and SD card, are read from the profile
directly. The pins that the user must not use are in `taken`, `notSerial` and `notAnalog`, which
`src/board/bus_pins.cpp` uses for checks. How to add a board is in [adding new things](extending.md), and
`tests/board_profile` checks that every env gets exactly one correct profile.

The `drive` part of a profile is the only place that says whether the board has a PA after the chip, with the
factory chip power, the maximum power and the output power curve. The setting range, file loading and chip
setup use this maximum value. The screen uses `radioOutput()` from `include/board/radio_drive.h` for display
only. A new env must also add a row in `tests/radio_drive`.

| File | Owner and job |
|---|---|
| `LibAPRS.cpp` | locks, `RadioSlot`, SPI and other objects with constructors, `RadioRestoreGuard`, CAD scan, the packet send API, HDLC and `APRS_poll()` |
| `radio_rf1.cpp` | settings, `RadioRx`, state machine, ISR, FIFO worker, blocking send, dropping of waiting frames and `pollRf1()` of RF1 |
| `radio_rf2.cpp` | the same set for RF2, including the frame waiting to be sent, `rf2TxActive`, `rf2TxDone` and `pollRf2()` |
| `radio_init.cpp` | `APRS_init()` of both radios, the check that the chip answers, and the sorting of RadioLib error codes |
| `radio_receive.cpp` | the shared receive path, `claimReceiver()`, RSSI/SNR reading and the workspace of poll |
| `radio_machine.{h,cpp}` | the rules for work order and radio state, as Sans-I/O |
| `radio_policy.{h,cpp}` | `CadGate` and all time values of poll |
| `radio_payload.{h,cpp}`, `radio_settings.h`, `radio_rx.h` | payload conversion, the copy of settings that poll uses, and the atomic handoff from the ISR |
| `radio_slot.h`, `radio_hal.{h,cpp}` | the space of one driver per radio, and the RadioLib calls split by model |
| `radio_internal.h` | internal header shared by the files above, must not be included from outside the library |

Shared code reaches a radio only through the `RadioPort` of that channel (`rf1Port`, `rf2Port`).
Place objects with constructors in `LibAPRS.cpp` to keep the order of initialization.
The services that the library asks of the application are declared in `radio_hooks.h`.

### Locks and data across tasks

- Always take `radioMutex` before `fifoMutex`. `RadioMachine`, the HAL and `pollRx` are used under `radioMutex`
- The settings copy is written while both locks are held and read while either lock is held. poll copies it
  again after the settings change is complete, without waiting for the editor or the FIFO worker
- `RadioRx`, `rf2TxActive`, `rf2TxDone` and `ax25_stateTx` are atomics used by the ISR or other tasks.
  poll reads them and passes them to `next()` as facts. The frame of RF2 waiting to be sent has its own
  `tx2Mutex`
- The ISR only reports status. Check the handler and the atomic helpers in the ELF after linking when you
  change this part. A board with RF2 may inline differently from a single-channel board

There is one `RadioRx` per radio. When receive is opened it is Listening, a completed frame makes it Ready,
and a FIFO fill makes it FifoPending for the worker of that channel. When poll takes the right to read Ready,
the channel is Disabled until receive is opened again. So the data must be copied out before rearm, and the
flag is not cleared after decode.

- The FIFO worker captures RSSI when it reads the first part, then publishes the frame with release. The poll
  side uses acquire before it reads. The same buffer must never be written again while it waits for poll.
  Several edges before the worker runs may be merged
- `pollRx` is temporary data for the callback that is called right away. `src/aprs/rx.cpp` copies it into the
  queue together with the body. The worker and the ISR do not write this snapshot
- RF1 lends long SX127x frames to the worker through `TxFifoLoan` and takes them back before the workspace is
  reused. `fifoMutex` must never be held during `transmit()`, because the worker has to fill the data. RF2 does not
  fill the FIFO while sending

### Radio state machine

Each radio has one `RadioMachine` on `include/core/fsm.h`, used under `radioMutex` only.
`next()` selects the work of the pass from facts and time. The adapter does the I/O and then reports the result
as an event.

| State | Meaning | Events accepted, and next state |
|---|---|---|
| Off | there is no HAL object | Arm to Listening, Fail to Failed |
| Listening | receive is open, including the CAD backoff wait | Pause to Paused, Fail to Failed |
| Paused | the receiver is closed and poll is using the chip; must not remain at the end of a pass | Arm to Listening, TxStart to Transmitting, Fail to Failed |
| Transmitting | sending; only RF2 may stay here across passes | TxEnd to Paused |
| Failed | there is a HAL object, but the chip is gone or setup is incomplete; no receive and no send | waits for a new setup |

```mermaid
stateDiagram-v2
    [*] --> Off
    Off --> Listening: Arm
    Off --> Failed: Fail
    Listening --> Paused: Pause
    Listening --> Failed: Fail
    Paused --> Listening: Arm
    Paused --> Transmitting: TxStart
    Paused --> Failed: Fail
    Transmitting --> Paused: TxEnd
    Failed --> Off: Close, then a new setup
```

Close is accepted in every state and goes to Off. The caller must not close a radio that is sending, so
`APRS_init(2, ...)` returns at once while `rf2TxActive` is still set. Other events that do not match the table
are rejected and the state stays the same. The firmware goes on, and rearm repairs the state from Off or
Paused. A Transmitting state in which the chip did not start to send ends in the next pass.

The order of work within one pass is the same for both radios.

1. While sending, wait until it finishes or until the time from `txLimitMs()` runs out, which is the time on
   air from the settings plus 3% and 100 ms. This applies to RF1 too
2. When disabled, setup puts the chip to sleep and then deletes the driver once, the same as a save from the
   web page, Failed radios included. When the radio is disabled, sending is rejected, or a frame is older than
   60 seconds counted from when it entered the queue of `taskAPRS`, the waiting frame is dropped. RF1 reports
   this through `aprs_tx_callback(false)`. A Failed radio keeps the frame until a new setup succeeds
3. When there is no driver or it is time to retry, run setup and then choose work in the same pass. A chip
   that was checked and found not receiving takes the same route
4. When there is a completed frame, read it before the send work and the watchdog
5. When a frame waits to be sent, check CAD if it is enabled in LoRa, then send. During the backoff of 200 to
   800 ms the radio still receives. After waiting for at most 3 seconds in total, send
6. When there is no work and the watchdog time has run out, run setup again. If it has not run out but 5
   seconds have passed, ask the chip whether it is still receiving

`claimReceiver()` closes the receiver before a send, and refuses when a frame is waiting to be read or the FIFO
worker is reading. The send frame waits for the next pass.
RF1 sends blocking, within one pass. RF2 sends async.
A radio that setup made receive-only receives as usual, but drops the frame in step 5 and reports it as in
step 2.

### Order of PA, RF switch and LNA

The LNA and the PA must never be on at the same time, and the pins of the RF switch must not move while the PA
is on, no matter how a frame ends.

- `RadioHal::finishTransmit()` commands standby without touching the switch, then reads the mode from the chip.
  It moves the switch only when the chip confirms. `standby()`, `transmit()` or `finishTransmit()` of RadioLib
  must never be called while the chip may be sending, because all three move the switch before they command the
  PA to stop. `RadioHal::transmit()` therefore waits for the end of the frame itself
- After `transmit()` or `startTransmit()` returns an error, always call `finishTransmit()` before receive is
  opened. The chip may already have accepted SetTx
- If the chip does not confirm, the switch stays in the transmit position with the LNA off, the radio is Failed,
  and the next setup resets the chip
- `release()` stops the PA and puts the old pins low before the driver is changed, so a pin that was removed
  from settings does not stay on
- `begin()` of SX126x succeeds once the chip has accepted DIO2 as the RF switch, and on the T-Beam 1W also the
  PA ramp of 1,700 us
- A chip that had a power drop loses the frequency, the ramp and the DIO2 setting but still accepts commands, so
  before every frame poll asks the chip whether it is still receiving. If not, it runs setup first and keeps the
  frame. The HAL reads registers that a reset clears after receive is opened, and both before and after every
  send command: the OCP of SX127x, the PA clamping of SX126x, and the mark in the third sync word of SX128x
- Use `delay(1)` while waiting for the end of a frame. `yield()` must never be used, because the idle task would
  not run and the watchdog would reset the board while the PA is on
- RF2 ends a frame when there is an interrupt and the interrupt pin is still high, so the late interrupt of a
  received frame does not cut the frame being sent

G3RUH and GFSK frames send a preamble of at least 32 bits, whatever value the settings hold. SX128x
always uses 32. The receiver looks for a 16-bit preamble as before.

### Watchdog, errors and retries

Every time receive is opened, a new count of 900 seconds starts, or 60 seconds in G3RUH. When it runs out with
no frame and no send work, poll sets up that radio again.

RadioLib ends `begin()` and `beginFSK()` at the first error, so values that were not set yet are the values
after reset, which may include the frequency. `initRadio()` therefore counts setup as successful only when it
gets `NONE`, except for a rejected transmit power.

| Error code from setup | Result |
|---|---|
| every code except -13, including `SPI_CMD_*` (-705 to -707), which cannot tell whether it stopped before or after the frequency was set | Failed |
| `INVALID_OUTPUT_POWER` (-13) | setup is repeated with a power that the chip accepts, then receive is opened. Sending is allowed as in the next table. `APRS_init()` returns false |
| the FIFO worker could not be created | Failed, because nobody would read the FIFO or give the receiver back to the send |

| Chip | Accepted power (dBm) | When the request is out of range |
|---|---|---|
| SX1272, SX1273 | 2 to 20 | above 20 is sent at 20; below 2 is receive only |
| SX1276, SX1278, SX1279 | 2 to 17 and 20 | 18 and 19 are sent at 17; above 20 is sent at 20; below 2 is receive only |
| SX1262, SX1268 | -9 to 22 | receive only |
| SX1280, SX1281, SX1282 | -18 to 13 | receive only |

When a power is rejected, sending is allowed only when the real power is known and is not above the requested
value. It must never be rounded up, and it is logged once per setup. The repeated setup sets all the remaining
values, including CRC, PA clamp and the PA ramp of 1,700 us of the T-Beam 1W.

After a successful `begin()` there are still setters, and `initRadio()` checks the result of every one. A radio
must never send with a modulation other than the one that was set.

| Rejected setter | Result |
|---|---|
| sync word, CRC, shaping, encoding, transmit power | logged, then receive only. `APRS_radioStatus()` returns that code. `APRS_init()` returns false |
| current limit, RX gain, receive length | logged only. A send sets the length of its frame itself |
| any setter that returns -2, -16 or `SPI_CMD_*` twice, except RX gain, which is logged only | Failed, and the remaining setters are not called |

RF1 sets CRC, length and sync word again before every FSK frame it sends. If any of them fails, it does not send
and reports that the send failed.

The results of `startReceive()`, and of restoring the receive length after an RF1 FSK send, are judged by
`chipUsable()`, because the chip is already fully set up.

| Error code after setup | Result |
|---|---|
| `CHIP_NOT_FOUND` (-2), `SPI_WRITE_FAILED` (-16) or `SPI_CMD_*` (-705 to -707), twice in a row | the chip is gone or does not obey commands; enter Failed |
| other codes, such as `UNKNOWN`, `WRONG_MODEM` | go on working and log, because a healthy chip may return these |

- `confirmed()` repeats a call once when it gets a code that a healthy chip may return once: -2 from a single
  0x00 status; -16 because RadioLib checks an SX127x register against the clock, and a task that was interrupted
  may check too late; and -705 to -707 because the status that SX126x and SX128x send with a command belongs to
  the previous command. The wrapped call must be safe to repeat. `begin()` uses the same rule, except that -2 is
  repeated only for SX126x and SX128x that answer `chipAnswers()`, so that a chip that is really gone is not
  searched for twice
- For the same reason, `RadioHal::startReceive()` of SX126x and SX128x asks `GetStatus` after it commands
  receive, otherwise a failed SetRx would not show. SX127x reads its mode register back itself, so it does not
  need to ask
- The library uses `RadioSettings`, copied as a complete set from the last setup, both when poll repeats setup by
  itself and when a frame is encoded. `config` must never be read in the library, because an editor may have
  written only half of the values. A task that sends a frame reads the frame format of this copy from
  `rf1Format` or `rf2Format`, which is one atomic word, so it does not wait for the lock that poll holds for a
  whole frame
- A radio that once received and then lost its chip is set up again in the next pass. If the setup itself fails,
  wait 1, 2, 5 and 10 seconds, then every 30 seconds (`retryWaitMs()`). So power that was gone for a moment comes
  back into use quickly, and a radio that is really broken costs almost nothing. The count starts again only
  when receive can be opened; a pause or a settings change does not restart it
- A frame that was not fully sent because the chip was lost is sent once more after setup. If the chip is still
  good, it is not sent again, because the frame may already have gone on the air. A frame can go out complete
  twice only when the power drops after the end of the frame but before the IRQ pin is read, that is within at
  most 1 ms on RF1 or one poll pass on RF2. The maximum age of a frame is `txAgeLimitMs` in `radio_policy.h`,
  shared by the queue of `taskAPRS` and the radios
- A frame that waits for a Failed radio does not block settings changes, device sleep or sending over the
  internet; this is checked with `APRS_txUnderWay()`. If the frame format changes, the old frame is dropped.
  When the queue of `taskAPRS` is full, the oldest packet waiting for that radio loses its right to be sent by
  radio
- RF2 runs setup again at once when restoring the receive length after a failed send, whatever code it gets
- Before the setup of a Failed radio, ask SX126x or SX128x first, for at most about 21 ms, because RadioLib
  searches for a silent SX126x for 10 seconds or more. SX127x calls `begin()` directly, which takes at most
  about 160 ms, and RadioLib has to control the reset pin, because the level of SX1272/73 is the opposite of the
  other models
- A setup after an Asleep pause, or after a `release()` that the chip did not follow, also asks first, because
  the power or the chip may have gone in between. `release()` and `sleep()` wait at most 20 ms each time for BUSY
  (`releaseBusyMs`) and then use RESET, so a pause holds the lock for at most 100 ms per stuck chip
- The first setup after power-on that finds a silent SX126x still waits the full time: 20.1 seconds was measured
  on an SX1262 held in reset
- SX126x and SX128x use single receive, that is, receive stops after each frame. It must not be changed to
  continuous, because RadioLib reads the length of the latest frame but always reads the data from the start of
  the buffer, so two frames that arrive before poll reads would be mixed. A LoRa header error stops receive too,
  so it is reported on the same interrupt pin, and poll opens receive again
- `receiverRuns()` reads the mode of the chip every 5 seconds while waiting to receive. If it is not receiving
  twice in a row, setup runs in that pass at once. If that does not succeed, it retries by `retryWaitMs()`. It
  does not ask while a frame is being read, during a CAD scan or a send, or while the FIFO worker uses the bus
- A CAD scan waits for the interrupt for no longer than the time of 16 symbols plus 10 ms, for example 534 ms at
  SF12 BW125. Setup sets this limit from the values that the chip really uses. If there is no result, it counts
  as a failed scan: the frame is sent without waiting, and then the send or the opening of receive will find the
  fault
- `startTransmit()` of RadioLib has a loop that waits for BUSY without a limit, but the `setTx()` before it
  waits for BUSY for at most 1 second and then returns -705. So it can hang only when BUSY goes high again and
  stays there in the few microseconds between these two points. The loop after calibration in `begin()` of
  SX126x is of the same kind, with a window of 5 ms
- Rejected events and error codes are logged separately, at most one line per radio per minute, written after
  `radioMutex` is released. A board that sets `CORE_DEBUG_LEVEL=0` does not have this line

### Status for other tasks

`APRS_radioStatus(channel)` in `radio_status.h` returns the state, `receiveOnly`, and the code that explains
Failed or receive-only. It can be called from any task without waiting for a lock. The machine publishes all
three values as one atomic word every time they change. Use it for display only; it must never be used to
decide radio work.

| During | The reader sees |
|---|---|
| setup, retries included | Off with the code of the previous failure until the result is known; this may take 20 seconds when the chip is silent |
| send | Transmitting. Paused can be seen for a short time, including during a CAD scan |
| disable | the old state until the next poll pass, then Off without a code. An RF2 that is sending stays Transmitting until it finishes |

The code stays until receive can be opened again or the radio is disabled. Errors of a radio that goes on
working do not show here; they are only in the log.

### Radio tests

Every suite runs on the host with `tests/<suite>/run.sh`.

| Suite | What it checks |
|---|---|
| `radio_machine`, `radio_policy` | the rule of every pair of state and event, deadlines across `millis()` rollover, CAD, the log limit, and concurrent status readers under TSan |
| `radio_oracle` | the order of HAL calls in every mode compared with the traces in `golden/`, for the single-channel, dual-channel and T-Beam 1W builds |
| `radio_setup` | setup requests after a settings change, pending frames, and repeated requests during setup |
| `radio_poll` | work order, CAD, watchdog, lost chip, disabling, rejected settings, and changing the chip model |
| `radio_pa` | the real RadioLib on a simulated SX1262, SX1268, SX1278 and SX1280, checks PA, LNA and switch at every moment, with one fault injected at every SPI transfer |
| `radio_rx`, `rf2_tx` | receive, FIFO, RF2 send, timeout, and a machine in a wrong state |
| `radio_payload`, `radio_codec`, `radio_slot`, `radio_hal`, `radio_settings` | small parts, one per file |

`radio_oracle`, `radio_poll`, `radio_rx` and `rf2_tx` compile the whole library with a mock HAL.
Change a golden file only when a change of behaviour is intended, and explain every differing line in the same
commit. The simulated clock stops a scenario that waits forever with the message `endless wait`. This limit must
never be removed, because the trace would grow until the disk is full.
The mock HAL does not confirm timing, radio waves, or the recovery of a real chip.
