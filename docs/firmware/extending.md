# Adding new things: board, product, sensor and network provider

[ภาษาไทย](extending_TH.md)

This document says which files to touch. The reasons for the layout are in [Product line](product-line.md).
Run all commands from the root of the repo. Before the first host suite run, do `pio run -e t_beam_s3_1w` once,
because many suites use libraries from `.pio/libdeps/t_beam_s3_1w`. Each suite runs with
`sh tests/<name>/run.sh`, and its exit code is 0 if it passed. `tests/run_all.sh` runs all of them, or those that
you name, and prints one line for each: PASS, FAIL with the reason, ERROR if it could not run, or SKIP. With `-q` it prints only
what has not passed. Its exit code is 0 if all passed, 1 if a suite failed, and 2 if one could not run or a file
changed meanwhile. `JOBS=12` sets how many run at the same time. It builds the suites with the
address sanitizer, which stops at a use after free; a suite run by its own `run.sh` only has the sanitizers named there.

What must never change in any case: the `PORT_*` and `SENSOR_*` numbers (saved in users' devices), the JSON
keys of settings and the Web API, the board profile file names and the `.file` value of existing boards (used
to find firmware on the server), and the part names in `custom_features` / `custom_sensors` (they are in users'
ini files).

```mermaid
flowchart TD
    Q{"What is new?"}
    Q -->|a board with known chips| B["1. profile in include/board/profiles/<br/>and an env"]
    Q -->|another choice of parts| P["2. an env with custom_*"]
    Q -->|a sensor| S["3. PORT_*, header and .cpp of the family,<br/>part in the catalog"]
    Q -->|a network provider| N["4. adapter behind the contract,<br/>part in the catalog"]
    B --> E["python3 tools/product.py explain ENV"]
    P --> E
    S --> E
    N --> E
    E --> H["host suites of the domain"] --> R["pio run -e ENV"]
```

## 1. A new board that uses existing drivers

If it is one device for your own use, set `custom_board = own_board` and then set the pins on the web page.
No file needs to be added.

Add `include/board/profiles/my_board.h`

```cpp
#pragma once

// An ESP32 with an SX1278 module, wired by its maker.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "MY LORA BOARD",
    // RadioPins: cs, sclk, miso, mosi, reset, dio0 (BUSY of an SX126x), dio1
    .radio = {{.chip = RF_SX1278, .pins = {18, 5, 19, 27, 14, 26}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .i2c = {21, 22},
    .power = {-1, false},
    .wired = Wired::Radio | Wired::Uart0, // Only what a schematic shows.
    .header = pinMask(12, 13, 21, 22, 23, 25, 32, 33),
};

} // namespace fw::board
```

- All fields and their meaning are in `include/board/profile_types.h`
- A device on the board that needs its own code must also `#define FW_HAS_... 1` before `namespace`, for
  example `FW_HAS_BATTERY_ADC` with `.battery`, `FW_HAS_PIXELS` with `.pixels`, `FW_HAS_AXP2101` with
  `.pmu` and `.rails`. The catalog pulls libraries and sources by these macros, see `board = "FW_HAS_..."`

Add an env in `platformio.ini`

```ini
[env:my-board]
custom_board = my_board
custom_features = ssd1306
custom_firmware_name = MyBoard
platform = ${env.platform_old}
board = esp32dev
build_flags = ${esp32dev_base.build_flags}
```

An env in `platformio.ini` is a product that is shipped, so the tests require one row in each of these three
files.

| File (`EXPECTED`) | Row for the example |
|---|---|
| `tests/product/test.py` | `"my-board": ("MyBoard", "OLED", OLED, "", ""),` |
| `tests/board_profile/test.py` | `"my-board": "my_board",` followed by the `FW_HAS_...` names, such as `BATTERY_ADC` |
| `tests/radio_drive/boards.py` | `"my-board": ["None 10 127"],` which is PA, factory drive, highest drive (check from the schematic) |

Check and build

```sh
python3 tools/product.py explain my-board
for t in product board_profile radio_drive config config_check wiring i2c_board ipc_stack domain_layout
do sh tests/$t/run.sh || break; done
sh tests/i2c_board/run_factory.sh
pio run -e my-board
```

## 2. A new product on an existing board

**For your own use, not shipped:** make your own `my.ini`. There is no need to touch `platformio.ini` or the
tests.

```ini
[platformio]
extra_configs = platformio.ini

[env:my_node]
extends = env:ttgo-lora32-v1
custom_features = ssd1306 -vpn
custom_sensors = bme280
custom_firmware_name = MY_NODE
custom_shipping = no
```

```sh
python3 tools/product.py explain my_node -c my.ini
pio run -c my.ini -e my_node    # binary: .pio/build/firmware/not_shipped/
```

- `custom_features` adds features from the catalog, and `-vpn` removes a default. What is required follows by
  itself. `explain` shows the chain.
- `custom_sensors` accepts `all`, `none`, part names or `all -ccs811`. Local inputs are parts too (`adc`,
  `pulse`, `logic`, `gnss_sensor`, `battery`, `cpu_temperature`). The rows of inputs that are not selected are
  still in settings but are not read.
- Do not put the `-D` of a feature in `build_flags`, or its library in `lib_deps`. The build stops and names
  the option.

**Shipped:** put the env in `platformio.ini` with a `custom_firmware_name` that is not used by another env. It
must have all sensors (`all`). Then add rows in the three files of item 1. Example: `[env:my-node]` that
`extends = env:ttgo-lora32-v1` with `custom_features = log ssd1306`

```python
"my-node": ("MyNode", "OLED LOG_FILE", OLED + " log", "", ""),  # tests/product/test.py
"my-node": "ttgo_lora32_v1",                                    # tests/board_profile/test.py
"my-node": ["None 10 127"],                                     # tests/radio_drive/boards.py
```

A row of `tests/product` is: firmware name, macros, parts that are not base/sensor, extra libraries (keys of
`LIBS`), extra folders (keys of `DIRS`). Run the same set of suites as in item 1.

## 3. A new sensor that uses existing value types

The smallest example is the Modbus module `M703`, which gives CO2 and temperature, with no library.

In `include/sensor.h`, append after the existing numbers. Never insert or reorder.

```cpp
#define PORT_M703 35
#define SENSOR_PORT_NUM 35+1 // +1 for start from 0
```

`src/sensors/modbus/m703.h`

```cpp
#pragma once

#include "../modbus.h"

namespace fw::sensor::m703 {

// The register of each type that the module has, from its data sheet.
constexpr ModbusMeasurement measurement(uint16_t type)
{
    switch (type)
    {
    case SENSOR_CO2: return {0};
    case SENSOR_TEMPERATURE: return {1, -1, ModbusScale::DivideTen, true};
    default: return {-1};
    }
}

inline constexpr uint64_t quantities = measuredBy(measurement);
extern const ModbusDriver driver;

} // namespace fw::sensor::m703
```

`src/sensors/modbus/m703.cpp`

```cpp
#include "m703.h"

namespace fw::sensor::m703 {

// Slave, first register, count of registers.
const ModbusDriver driver = {
    [](unsigned, uint16_t address) { return ModbusQuery{address, 0, 2}; },
    [](unsigned, uint16_t type) { return measurement(type); },
};

} // namespace fw::sensor::m703
```

`product/catalog.toml`

```toml
[part.m703]
kind = "sensor"
requires = ["modbus"]
ports = ["PORT_M703"]
address = "unit"
usual_address = 1
sources = ["src/sensors/modbus/m703.cpp"]
header = "sensors/modbus/m703.h"
symbol = "fw::sensor::m703"
```

Files to change for the new port number

- `web/text.js`: add the name at the end of the list `input` (the order is the port number), such as
  `"M703, Modbus"`
- `tests/settings/test.cpp` `testSensor()`: the highest port numbers `34` and `35` are written literally
- `tests/web_settings/limits.txt`: the line `sensor.input  0..34 /1`

`sensor_families.h` and `sensor_drivers.h` are generated at build time by `tools/product_sensors.py`. There is
no need to change dispatch, binding, settings or API. See the result with
`python3 tools/product.py explain ttgo-lora32-v1` (`m703` and `modbus`) and the headers in
`.pio/build/<env>/generated/`

```sh
for t in product sensor_binding sensor_inputs sensor_rows sensor_lifecycle sensor_datasheets \
         settings web_settings web_api web_pages domain_layout
do sh tests/$t/run.sh || break; done
pio run -e ttgo-lora32-v1
```

Other address kinds use the same steps. The difference is in the descriptor; copy an existing driver.

| `address` | Example | Extra |
|---|---|---|
| `i2c` (the row selects the address) | `i2c/bme280` | `AddressedDriver` |
| `fixed`, `probed` | `i2c/aht20`, `i2c/sht` | `I2cDriver`, has `deviceAddress` in the header |
| `channel` (raw number) | `i2c/ads1115` | add a case in `include/sensors/raw_inputs.h` |

A driver on I2C with a vendor library must have `libs` in the catalog, an addition to `COMMON` of
`tests/product/test.py` and a mock header in `tests/sensor_inputs/mock/`, because the host test compiles every
file of `src/sensors/i2c/*.cpp`. A new value type (`SENSOR_*`) is outside this recipe.

## 4. Network provider

There are two contracts that the application sees.

- `include/network/modem.h`: `modemUp()`, `modemRssi()`, `modemInfo()`. The users are telemetry, the Web API,
  VPN and the Wi-Fi events. They do not see vendor types.
- `src/network/uplink_policy.h`: a Sans-I/O health rule that takes `Links { station, modem }` as `Interface`
  (`enabled`, `link`, `ip`). It is tested by `tests/uplink_policy`.

**Today there is one provider, PPP, and a second one cannot yet be added with its own files only.** Another
modem stack must have all of the following.

| What must be implemented | Declared in |
|---|---|
| `modemUp`, `modemRssi`, `modemInfo` | `include/network/modem.h` |
| `modemClaim()`: the UART that the stack uses itself | `include/network/ppp_uart.h` |
| `modemEnabled`, `modemInterface`, `resetPppStatus`, `PppRestart` | `src/network/ppp_control.h` |
| `onPppEvent()` returns `ModemEvent` | `src/network/ppp_events.h` |

And these shared files must be changed.

- All four headers are selected with `#ifdef PPPOS`, while in the catalog one define has one owner. So a new
  part cannot reuse `PPPOS`. The guard must change to a common macro, and a capability of the `"one"` kind must
  be added in `[capabilities]` to forbid selecting two stacks.
- Settings are tied to the name PPP: `fw::feature::pppos` (`include/core/features.h`), `externalUart()` in
  `src/config/serial_settings.cpp`, and `ppp_enable` / `ppp_serial` in `src/settings/hardware.cpp`
- A new kind of uplink that is not a modem (such as Ethernet) needs new members in `Links` and `Route`, changes
  in `sampleLinks()` in `src/network/wifi.cpp` and in the policy test, because the contract has slots only for
  station and modem.

Replacing the implementation of PPP itself (another library behind the same four headers) is possible by
changing only `sources` and `libs` of `[part.ppp]`. Check it with `tests/ppp`, `tests/ppp_uart`,
`tests/uplink_policy`, `tests/network_events` and `pio run -e NAWS4-ESP32S3`
