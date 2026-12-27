# Product line: who owns what

[ภาษาไทย](product-line_TH.md)

The goal is to add hardware, choose an optional driver of a product, or add a provider behind an existing
contract, without editing unrelated application logic. This document gives the rules of that layout. Domain
details are in [Firmware structure](architecture.md).
The steps to add a board, product, sensor and network provider are in [Adding new things](extending.md).

## Data owners

| Subject | Single owner |
|---|---|
| Board facts: what is soldered on the board, pins, default values of a new device | `include/board/profiles/<board>.h` |
| Sensor input numbers (`PORT_*`), which are saved permanently | `include/sensor.h` |
| Product choices: board, feature, sensor, firmware name | `custom_*` of each env in `platformio.ini` |
| Build decisions: requires, conflicts, sources, libs, defines, registration | `product/catalog.toml`, decided by `tools/product.py` |
| Identity of a sensor family: port and the meaning of the address | `ports`, `address` of the part in the catalog |
| Identity of a sensor family: types that one device can read, fixed address, register map | header of the family (`quantities`, `deviceAddress`) |
| Applying the plan to PlatformIO | `tools/build_parts.py` |
| Converting defines into C++ values | `include/core/features.h`, `include/display/present.h`, `include/board/profile.h` |
| Driver state: vendor object, buffer, retry, resource lifetime | adapter of the domain, such as `src/sensors/i2c/`, `src/network/`, `src/drivers/` |
| Runtime settings: values that the user sets and saves | `Configuration`, `src/config/`, `src/settings/`; does not depend on the catalog |
| Telemetry and values read across tasks | the owner of the domain publishes a snapshot; APRS telemetry is with `aprs/telemetry_owner.cpp` |
| Lifecycle: boot, sleep, wake, restart, task | `src/app/` and the call order in `src/main.cpp` |

```mermaid
flowchart LR
    INI["platformio.ini<br/>custom_board, custom_features,<br/>custom_sensors"] --> RES
    CAT["product/catalog.toml<br/>requires, sources, libs, defines"] --> RES
    PROF["board profile<br/>pins, FW_HAS_..."] --> RES
    RES["tools/product.py<br/>one plan for each env"] --> PARTS["tools/build_parts.py"]
    PARTS --> DEF["CPPDEFINES"]
    PARTS --> SRC["sources that build"]
    PARTS --> LIB["lib_deps, lib_ignore"]
    PARTS --> GEN["generated headers<br/>product_parts.h, sensor_families.h,<br/>sensor_drivers.h"]
    DEF --> FW["firmware"]
    SRC --> FW
    LIB --> FW
    GEN --> FW
    USER["settings of the user"] -.->|at run time| FW
```

Always keep these four things separate: compiled in, hardware really present, enabled by the user, and state at
run time. Compiled in does not mean that the device is there, and external sensors can be plugged into every
board. So shipped products use `custom_sensors = all` as the default.

### How the catalog and the board profile meet

The profile says what the board has with `FW_HAS_...`. A part in the catalog says with `board = "FW_HAS_..."`
which library or source it needs. The resolver reads the macros from the profile header, so there is no second
list of board names. A part that is `board_only` cannot be selected or removed from a product.

### The data in a board profile is of four kinds

| Kind | field | Who can change it |
|---|---|---|
| Board facts: already soldered or wired | radio chips and pins, `drive` (PA, curve), `gnssSoldered`, `pmu`, `rails`, `battery`, `fan`, `leds`, `pixels`, `panel`, `sd`, `encoder`, power/reset pins, `wired`, pin masks, `FW_HAS_...` | No one; a new profile must be made |
| Board defaults: values of a new device | `accessPoint`, `radio.on`, `drive.factory`, gain/offset, `uart0/1`, `gnss`, `i2c`, `i2c1`, `display`, `atPort`, `bmeAddress` | The user, on the web page |
| Optional expansion: things that the user adds | `header`, `unsetI2c`, external sensors (`custom_sensors = all`), an added display | product and user; checked at runtime |
| Model overrides: choosing the style of defaults | `Modem::Sim7000` (module type on the board), `Preset::LoraTracker`, `Preset::Naws4`, `Preset::NoRadioBus` (defaults for the use of that board) | selected by the profile; the values are in `config/board_defaults.cpp` |

`pixels.announces` says whether the pixel shows status (white at start, blue when a GNSS position is found) or
is used only for TX/RX.

### The buoy role and the carrier

`custom_features = buoy` is a role: access policy (the AP is always on), the BOOT button is a Morse LED, power
is cut when the battery is empty, default values in `board_defaults.cpp`, and no update from the server
(`board::firmwareFile` is empty). This role brings the wiring of the carrier with it
(`include/board/profiles/buoy_carrier.h`: GNSS pins, power, battery circuit), layered on the profile of any
board. So `ht-ct62` and `ht-ct62-buoy` use the same `custom_board = ht_ct62`. Other code asks only
`fw::feature::buoy` or `FW_IS_BUOY` of `board/profile.h`.

### How the build uses the plan

`tools/build_parts.py` is the thinnest possible pre script: it gets the plan of the env and then

- puts `CPPDEFINES` (including `FW_BOARD`) before anyone clones env, so they also reach the framework and the
  libraries in `lib/`
- does not compile the sources in `plan.excluded`
- gives the linker a `--wrap` for each function of `plan.wraps`, the key `wraps` of a part
- sets `lib_deps`, `lib_extra_dirs`, `lib_ignore` in the project config before the library finder runs.
  PlatformIO installs the missing ones itself at the first build; later builds do not use the network. What the
  user's env wrote itself stays.
  PlatformIO 6.2 deletes all libraries of an env that has no `lib_deps` in ini before every build. So `[env]`
  has `lib_deps = SPI`, which is a framework library and installs nothing more. This line must never be removed.
- writes `$BUILD_DIR/generated/`, that is `plan.txt` and the composition headers, only when the content changes,
  and puts this folder into `CPPPATH`. A new row in `HEADERS` of `tools/product.py` is one new header file.
  Host tests build the same set with `python3 tools/product.py generate ENV DIR [-c INI]`
- `copy_firmware.py` uses the firmware name from the plan

So `platformio.ini` has no product library name in `lib_deps`. As a result `pio pkg install` does not fetch
product libraries (the first build or the indexing of the IDE fetches them). This was chosen instead of keeping
a combined list in ini, which would be a second list next to the catalog.
PlatformIO does not remove unused libraries from `.pio/libdeps`, so the plan puts the name of every
catalog library that the product does not select into `lib_ignore`, so that the library finder does not pick up
and build an old one.

```sh
python3 tools/product.py explain ht-ct62
python3 tools/product.py explain reduced_sensors -c tests/product/reduced.ini
pio run -c tests/product/reduced.ini -e reduced_sensors
```

### What the resolver rejects

Unknown ID, a source/define/port with two owners, dependency cycle, capability with no provider,
conflict, a capability of the `one` kind (panel, pmu) with two providers, removing a part that another part
needs, unknown platform, and `build_flags` that set a catalog macro or `FW_BOARD` themselves. The message
names the env and the dependency chain.
`uplink` can have several providers.
Clashes of pins or UARTs that the user selects are still checked at runtime as before.

## Composition and lifecycle

A part that `src/main.cpp` must call declares `header` and `hooks = { stage = "function" }` in the catalog. The
stage names come from `STAGES` of `tools/product.py`. Each stage is a function in `product_parts.h` that calls
the parts of the product directly. A stage with no part is an empty function. So there is no table, function
pointer, array or `#if`. `main.cpp` still decides where each stage sits between the fixed steps. Add a stage
only when there is really a new call point.

| Stage | Call point | Parts now |
|---|---|---|
| `startStorage` | `setup()` after `PowerOn()`, before `logBootDiagnostics()` | `sd` |
| `restoreClock` | `setup()` after the start indication light, before `initBoardPins()` | `pcf85063` |
| `serviceScreen` | `loop()` after `serviceInput()` | `display` |
| `serviceStorage` | `loop()` before `servicePowerLifecycle()` | `sd` |

Order of the lifecycle

| Phase | Order and rules |
|---|---|
| Start | Board buses and power first, then storage and time, display, UART and the input owners, and tasks last; the network service starts in `taskNetwork`, which is its owner |
| Start fails | The part keeps its own failed state and releases what it reserved; other parts and boot continue: the card is not mounted, the clock is not set yet, or it runs without a display |
| Retry | Is in the `service...` of the part itself: SD follows the card switch (a board without a switch tries once), the display follows `panel_state`; the RTC is not retried and is written when NTP or GNSS gets the time |
| Sleep | `app/power_lifecycle.cpp` stops the users first and then releases in reverse order: network task and `mqttLink.parked()`, `darkenDisplay()`, sensor task, radio, rails; SD and RTC have no step of their own |
| Wake | light sleep brings back rails, radio and tasks, then `serviceScreen` draws the screen again; deep sleep is a new boot |
| Shutdown and restart | shutdown uses `darkenDisplay(true)` before deep sleep; `systemRestart()` pauses settings writes and rests the radio; no other part has to release anything |

sleep, wake and shutdown are still direct calls, because only one part has this step and the order relative to
radio and rails matters.
encoder, fan, pixel and Bluetooth have one implementer per step, so they are called directly with no build
condition at the caller: encoder and fan ask the board fact with `if constexpr` (`app/encoder.h`,
`sensors/worker.cpp`), pixel is behind `LED_Status()` of `board/led.cpp`,
and `commands/bt.h` has empty functions when Bluetooth is not built.
Network services do not use hooks: `taskNetwork` calls `mqttLink.service()`, `vpnClockSet()`,
`vpnRenewAt()` and `vpnService()` directly (`app/` only also calls `mqttLink.parked()` before it parks the
task).

## Sensor: identity and driver

`tools/product_sensors.py` generates two headers from the catalog, split by what must be linked.

| Header | What it has | Who uses it |
|---|---|---|
| `sensor_families.h` | `Family` and `families[]` of **every** family, including those that the product does not select; plain data | `inputs.h`, `binding.cpp`, settings |
| `sensor_drivers.h` | `selected::<part>` and the tables `addressedDrivers`, `i2cDrivers`, `modbusDrivers` that point only to the selected drivers | dispatch in `src/sensors/` |

The address kind in the catalog also says which descriptor the family must have: `i2c` is `AddressedDriver`
(create, destroy, begin, read, where `i2c/addressed.cpp` holds the slot), `fixed`/`probed`/`channel` is
`I2cDriver` (initialize, read, invalidate per controller), `unit`/`register` is `ModbusDriver` (query,
measurement). `pin` and `unused` are local inputs, of which there is one each and which really differ, so they
are called directly under `selected::<part>` instead of a table.

So adding a sensor on I2C or Modbus that uses existing value types has three items: `PORT_*` in
`include/sensor.h`, the header and `.cpp` of the family, and the part in the catalog. The dispatch does not
need to be edited (one that gives raw numbers must also be added in `sensors/raw_inputs.h`, and the web page
still needs a name in `web/text.js`).

A family that is not selected still keeps its port and the meaning of the address, and the row settings are not
edited. `portSupported(port)` in `include/sensors/support.h` answers false for a port of a family that is not
selected and for a port number that the firmware does not know. The worker does not init or read that row. So
it reserves no bus or pin, does not retry and has no value, and the satellite rows do not fill in a value
either. This state differs from a closed row (`enable`), a stale old value (`missing`), and a read failure or
missing device (still retries and has no value).
UART ports, general I2C and DS1820 have no family, so they work as before.
Host tests generate both headers with `python3 tools/product_sensors.py DIR [SENSOR ...]`

## From selection to the user

Every row starts from a single plan of `tools/product.py` (`python3 tools/product.py explain ENV` shows the
reason of each part). The env `NAWS4-ESP32S3` covers PPP, BME280, no display and RF2 at once.

| Selection | Goes into the build | Registration | Settings and web | End consumer |
| --- | --- | --- | --- | --- |
| `custom_features` has `ppp` | `PPPOS`, `network/ppp*.cpp` | `taskNetwork` is the owner; `listenToEvents()` once; `modemClaim()` reserves the line before `initUarts()` | group `modem` from `from(feature::pppos)`; the web page shows it when `system.modem` | `uplink_policy.h`, APRS-IS, the `ppp` status and modem data |
| `custom_sensors` has `bme280` | `sensors/i2c/bme280.cpp` and its library; name in `sensor_drivers.h` | table `i2cDrivers` that `sensors/i2c/adapter.cpp` reads | sensor rows that use `PORT_BME280_*`; the web shows ports for which `portSupported()` is true | the sensor snapshot, and then WX, telemetry, display, web and MQTT |
| product without a display | `fw::display::present` is false; display sources are not in the build | `serviceScreen` is empty, no popup queue | `from(display::present)` removes the display group; `system.display` is false | boot blinks the LED, `darkenDisplay()` is a stub |
| `custom_features` has `rf2` | `RF2`, `radio_rf2.cpp` | `radioPorts` has `rf2Port`; the count is `feature::radios` | the `from(feature::rf2)` rows of `rf1*` and `radio2_pins`; the web shows them when `system.radio2` | TX queue with `RF2_CHANNEL`, packet receive and the dashboard page |

## Hardware resources

"Request" is a setting or claim that has not received anything yet. "Reserved" means that the owner has
confirmed and others are rejected. Values in a disabled group reserve nothing. I2C details are in
[Bus and sensor architecture](bus-sensor.md#who-holds-what),
and the radio locks are in [Firmware structure](architecture.md#locks-and-data-across-tasks).

| Resource | Owner | Who can ask | Lifetime of the reservation, and release |
|---|---|---|---|
| UART controller | `src/bus/uart.cpp` | `serialPort()` of AT, TNC, GNSS | Reserved at boot (GNSS can reserve at first use) until reboot, even if start fails. A change of the value gives `PendingReboot` |
| UART of a driver outside the bus | same | claim `ExternalUart` that has `reserve` (now the modem) | Reserved before other ports until reboot. If the pins are not free at boot, nothing is reserved. The driver asks `externalUartApproved()` before it touches the pins. A failed start releases the library pins but still holds the controller |
| Modbus and the DE pin | `ModbusLease` | sensor readers | Per transaction; released in the destructor |
| USB CDC | core | AT, TNC through a route | Not reserved |
| Wire, Wire1 | `src/bus/i2c.cpp` | `I2cDevice` | Pins approved at boot until reboot; the right to use the bus is per transaction (lease); bus recovery changes the generation |
| Radio SPI, RF1 and RF2 | `lib/LibAPRS_LoRa` | poll task under `radioMutex` | Pins by settings when RF is on; two radios share the lines with separate CS |
| SD on the radio lines | `src/storage/sd.cpp` (`SPI` of core) | web pages dashboard and files through `storage::Volume`, hooks of part `sd` | CS from the profile; no project lock; the radio CS is checked only at mount. On ESP32 it is the same controller as the radio, so the HAL orders the transactions |
| SPI of the ST7735 display | `src/display/` (`TFT_SPI`) | the display task | Pins from the profile, permanent. On S3 it uses the same controller as the radio; the HAL lock orders the access |
| GPIO of ADC, pulse, logic | `board/adc.cpp`, `board/digital_input.cpp` | sensor worker | `UartPinSet` holds until the sensor lets go; `UartPinExclusion` only during I/O |
| GPIO that a driver holds itself | driver (`PPP_MODEM_RST`, fan PWM) | itself | Tagged in periman of core |
| Interrupt | radio slot (DIO0/1), `digital_input` (pulse), `app/encoder.cpp` | owner only | The radio detaches on reconfigure; pulse detaches when the sensor lets go; the encoder is permanent; the PMU IRQ is used as wake |
| Power pin and PMU rails | `board/power.cpp`, `board/pmu_rails.cpp`, `board/axp152.cpp` | `app/power_lifecycle.cpp` | Turned on at boot; turned off and back on in the sleep/wake order; PMU I2C uses a lease |

Clashes of constant values are rejected at build time: the catalog (`st7735` with `sd`) and `static_assert` on
the profile (SD pins, display pins on SPI, board parts over header pins). Clashes of values that the user sets
are still decided at boot or at first use by the owner of the resource. Shared bus lines with different CS pins
are allowed. Saving a setting checks only that the pin works with the chip and is not a pin that the board has
hard-wired. The web page says who uses a pin but does not reject it. The AT command does not say.

Local AT accepts up to 512 bytes per line followed by CR or LF. A one-second idle gap, a five-second
total duration or excess input discards the line through its terminator. On a shared TNC2 port,
taskSerial reads each line once and routes AT and AT+ commands separately from packets.
Use a different endpoint for AT when KISS or Yaesu owns the stream.

## Health of the uplink

`taskNetwork` is the only owner of ping and reconnect attempts. The rules are in `src/network/uplink_policy.h`.
link, IP, route and reachability are separate, and the access point is not an uplink.

- Ping the gateway only when station is enabled and the station has an IP. Without an IP there is no gateway to
  ask. The station retry every 30 seconds reconnects by itself without depending on ping.
- Only a silent gateway rebuilds Wi-Fi, and the next health pass waits at least 60 seconds, even if NTP asks to
  look sooner. A ping to an address on the Internet does not rebuild Wi-Fi.
- A product that does not compile PPP and a product that disables PPP in settings decide the same way, and do
  not ping out to the Internet.
- A ping to the modem's own address is not evidence that the Internet can be reached, so it is not pinged. The
  modem is started again when the link is lost, or when it is the only uplink (the default route is its own) and
  the Internet does not answer. If Wi-Fi also works, the ping result is evidence about the route only.
- The health pass can order a modem start at most once per 600 seconds. The 30-second cooldown, the retry when
  settings are busy, and the 60-second postponement after LOST_IP or DISCONNECTED still belong to the same
  owner.
- lwIP has one list of name servers, and the link that comes up last writes it. `src/network/name_servers.h` keeps
  the servers of each link, and the event task gives lwIP those of the link that carries the traffic.
- When the station drops, VPN reconnects only if the modem is still usable (it asks the uplink state, not a
  build flag).

## Settings: store, check and apply

There is no second field list. Each subject is read from its own table.

| Subject | Owner |
|---|---|
| Key names in the file, and the values when the file has no key | `src/config/json_fields.cpp` |
| Values of a new device | `src/config/defaults.cpp`, `board_defaults.cpp` |
| Value rules | `src/settings/*.cpp` through `config/groups.cpp`; web page, AT commands and message commands use the same set |
| Extra rules of AT, because the web page has no such field | `possible()` in `commands/setting_commands.cpp` |
| Values that load forces | `fromJson()`: memory pins, minimum intervals, radio gain and power, `pwrSleep`, wait mask |
| Who applies a value after save | `effects` in `web/api_settings.cpp`; for the rest the owner reads it itself |
| Product limits | the `from(...)` rows in the table above |

After a failed mount, automatic formatting requires a successful scan of the entire target partition
with every byte erased (0xFF). If mounting still fails, use defaults in RAM and suspend saves until restart.
An open failure or interrupted read prevents repair and replacement of settings for omitted features.
Only use the backup for those operations if the primary is confirmed missing or damaged.

A product without a feature does not load the keys of that feature into `Configuration`, so nothing works, but
`saveConfiguration()` copies those keys from the old file (or the backup) back into the new file. So a product
that has the feature gets the old values back, with no standing RAM use. A return to factory settings
(`defaultConfig()`) does not copy them, including passwords. Keys that no product knows are dropped as before.
Sensor rows are in every build, so a port with no driver is kept as before.

Gaps that were found and are still kept as before:

- load does not check value ranges other than the rows above, so an uploaded file can have values that the web
  page does not accept (`checkSettings()` reports them in the log only when debug is on)
- Sensor rows: the I2C address range (0x08-0x77) and channel 0-3 are checked only when the value is read, and
  there is no AT command
- Some keys are stored and can be set by AT, but no code reads them, such as `WiFiAPCH`, `syncTime`,
  `pppModel`, `pppFlow`

### Where the web page learns about the product

There is no catalog on the JavaScript side. The web page reads everything from the firmware. Old keys do not
change; keys are only added.

| Answer | What it says |
|---|---|
| `/api/v1/system` | built features (`vpn`, `mqtt`, `bluetooth`, `radio2`, `modem`, `log`, `display`, and `syslog` only when it is built); tabs and page parts that do not exist are hidden, and a group that does not exist answers 404 |
| `/api/v1/sensor_types` `inputs` | every family of the catalog: `ports`, `kind`, the `address` that a new row gets, `min`/`max` that reading enforces, `supported` |
| `/api/v1/sensors` | a row for which the firmware has no driver has `"supported":false`; other rows do not have this key |
| `/api/v1/state` | run-time state (`vpn`, `ppp`, `mqtt`, `aprs_is`), separate from support |

The usual address has one owner: `usual_address` of the part in the catalog, and `bmeAddress` of the board
profile for I2C families that do not state one.

## Include directions

- `include/core/` includes no domain
- `include/<domain>/` is the contract that the application uses. It uses project types only, with no vendor
  header
- `src/<domain>/` can include the contracts of other domains, and must never include the private headers of
  another domain
- The composition and lifecycle layer is `src/main.cpp`, `src/app/` and `src/board/retained.cpp` (it places
  data in RTC memory). It can include headers in `src/` of domains, because its job is to connect, rest and
  place those parts
- Headers in `src/` that are still used across domains are in the `offered` list of `tests/domain_layout`
- Vendor headers are in the adapter `.cpp` or a private header next to the file that uses them
- Only the composition root (`main.cpp` and the generated files) knows which provider the product selected
- `board/profiles/` includes only `profile_types.h` and each other
- `lib/LibAPRS_LoRa` includes no application header, except headers that depend on no domain: `core/features.h`,
  `core/fsm.h`, `board/profile.h`, `radio/chips.h`, `radio/rx_info.h`. Setting values are taken as
  `fw::radio::RadioSettings` (`radio_settings.h`), which `src/radio/chip_settings.cpp` builds from
  `Configuration`
- `src/bus` does not know feature names (`tests/domain_layout` checks this)

## One peripheral of each kind per product

A product has at most one display, one PMU and one clock. So each is selected at build time by the part's files
in the catalog and called directly.

- Display: `src/display/driver.h` gives the object type and size; `oled.cpp` and `st7735.cpp` create the object
  and have the parts that differ. Screens and popups call the same names (`panelDrawable()`, `flushDisplay()`,
  `wipePanel()`) and know only the layout values as constants
- PMU: `board/axp2101.cpp` and `board/axp152.cpp` create the object and configure the chip. Callers ask for
  abilities (`pmuMeasuresBattery`, `checkPmu()`, `cutPmuRails()`, `enableSwitchedRails()`), not the chip name.
  `board/pmu.h`, which has XPowers types, is used only inside the adapter. IP5306 has only a boost output
  (`drivers/ip5306.cpp`)
- Clock: `fw::board::keepTime()` is empty when the board has no chip
- Status light: `LED_Status()` of `board/led.cpp` is a pixel or an LED, by board

## Where an SDK guard can be

- Headers that convert flags to `constexpr` in the table above, and `include/core/chip.h`
- Chip or ESP-IDF compatibility, such as `board/sleep_wake.h`, `board/adc_driver.cpp`, `board/tsens.cpp`
- Private adapters where the library or symbol is missing on some targets, such as `display/driver.h`,
  `commands/bt_port.h`
- Build glue, and whole-file guards that host tests need

The order of choice still follows the [`#if` rules](architecture.md#build-conditions-in-if). Application policy,
settings tables and packet logic do not use `#if` of features. Never turn `#if` mechanically into empty stubs or
a central switch. `tests/domain_layout` allows feature and board conditions only in the layers that adapt to
hardware and libraries, as listed in its `may_ask`. An entry that no one uses anymore must be removed.

## Contracts that already exist and are kept

| Domain | Contract |
|---|---|
| Bus and serial | `include/bus/i2c_device.h` (`I2cDevice`, lease), `bus/i2c.h`, `bus/uart.h` (`ExternalUart`, `ModbusLease`, `serialPort()`), `bus/serial_route.h` |
| Board | `board/power.h`, `board/adc.h`, `board/digital_input.h`, `board/bus_pins.h`, `board/profile.h`, `board/led.h`, `board/rtc.h`, `board/pmu_*.h` |
| Sensor | `include/sensors/quantity.h`, `sensors/snapshot.h`, `sensors/lifecycle.h`; inside the domain: `SensorCore`/`Ticket`, `Reading`, `src/sensors/family.h`, `src/sensors/driver.h` |
| Across tasks | `include/rtos/latest.h` (`Latest<T>`), `core/snapshot.h`, `core/fsm.h`, `core/table.h` |
| Network | `network/aprs_is.h`, `network/mqtt.h`, `network/ntp.h`, `network/modem.h` (`modemUp()`, `ModemInfo`), `network/ppp_uart.h` (`modemClaim()`), `src/network/link.h`, `src/network/uplink_policy.h` |
| Storage, log | `include/storage/volume.h`, `storage/log_store.h`, `storage/log.h`, `storage/weather_log.h` |
| Display | `include/display/queue.h`, `display/runtime.h`, `display/present.h` |
| Bluetooth | `include/commands/bt.h` |
| Radio | `lib/LibAPRS_LoRa/LibAPRSesp.h`, `include/radio/`, `src/radio/setup.h` |
| Position, weather | `include/position/`, `include/weather/` |
| Settings, web | `include/settings/schema.h`, `settings/groups.h`, `include/web/` |
