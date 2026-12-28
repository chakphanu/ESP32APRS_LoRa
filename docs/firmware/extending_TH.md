# เพิ่มของใหม่: board, product, sensor และ network provider

[English](extending.md)

เอกสารนี้บอกว่าต้องแตะไฟล์ใด เหตุผลของการจัดวางอยู่ใน [Product line](product-line_TH.md)
รันคำสั่งทั้งหมดจาก root ของ repo ก่อนรัน host suite ครั้งแรกให้ `pio run -e t_beam_s3_1w` หนึ่งครั้ง
เพราะหลาย suite ใช้ library จาก `.pio/libdeps/t_beam_s3_1w` แต่ละ suite รันด้วย `sh tests/<name>/run.sh`
และ exit code เป็น 0 เมื่อผ่าน ส่วน `tests/run_all.sh` รันทุก suite หรือเฉพาะชื่อที่ระบุ แล้วพิมพ์ suite ละหนึ่งบรรทัด
คือ PASS, FAIL พร้อมสาเหตุ, ERROR เมื่อรันไม่ได้ หรือ SKIP ถ้าใส่ `-q` จะพิมพ์เฉพาะที่ไม่ผ่าน exit code เป็น 0 เมื่อผ่านทั้งหมด,
1 เมื่อมี suite ไม่ผ่าน และ 2 เมื่อมี suite รันไม่ได้หรือไฟล์เปลี่ยนระหว่างรัน กำหนดจำนวนที่รันพร้อมกันด้วย `JOBS=12`
คำสั่งนี้ build suite ด้วย address sanitizer ซึ่งหยุดทันทีเมื่อเจอ use after free ส่วนการรัน `run.sh` ของ suite เองมีเฉพาะ sanitizer ที่ระบุในไฟล์นั้น

สิ่งที่ห้ามเปลี่ยนในทุกกรณี: เลข `PORT_*` และ `SENSOR_*` (ถูกบันทึกในเครื่องผู้ใช้), JSON key ของ settings
และ Web API, ชื่อไฟล์ board profile กับค่า `.file` ของบอร์ดเดิม (ใช้หา firmware บน server) และชื่อ part
ใน `custom_features` / `custom_sensors` (อยู่ใน ini ของผู้ใช้)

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

## 1. บอร์ดใหม่ที่ใช้ driver เดิม

ถ้าใช้เองเครื่องเดียว ตั้ง `custom_board = own_board` แล้วกำหนดขาบนหน้าเว็บ ไม่ต้องเพิ่มไฟล์

เพิ่ม `include/board/profiles/my_board.h`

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

- field ทั้งหมดและความหมายอยู่ใน `include/board/profile_types.h`
- อุปกรณ์บนบอร์ดที่ต้องมี code ของมันต้อง `#define FW_HAS_... 1` ก่อน `namespace` ด้วย เช่น
  `FW_HAS_BATTERY_ADC` คู่กับ `.battery`, `FW_HAS_PIXELS` คู่กับ `.pixels`, `FW_HAS_AXP2101` คู่กับ
  `.pmu` และ `.rails` catalog ดึง library และ source ตาม macro นี้ ดู `board = "FW_HAS_..."`

เพิ่ม env ใน `platformio.ini`

```ini
[env:my-board]
custom_board = my_board
custom_features = ssd1306
custom_firmware_name = MyBoard
platform = ${env.platform_old}
board = esp32dev
build_flags = ${esp32dev_base.build_flags}
```

env ใน `platformio.ini` คือ product ที่ส่งมอบ test จึงบังคับให้มีหนึ่งแถวในสามไฟล์นี้

| ไฟล์ (`EXPECTED`) | แถวของตัวอย่าง |
|---|---|
| `tests/product/test.py` | `"my-board": ("MyBoard", "OLED", OLED, "", ""),` |
| `tests/board_profile/test.py` | `"my-board": "my_board",` ตามด้วยชื่อ `FW_HAS_...` เช่น `BATTERY_ADC` |
| `tests/radio_drive/boards.py` | `"my-board": ["None 10 127"],` คือ PA, factory drive, highest drive (ตรวจจาก schematic) |

ตรวจและ build

```sh
python3 tools/product.py explain my-board
for t in product board_profile radio_drive config config_check wiring i2c_board ipc_stack domain_layout
do sh tests/$t/run.sh || break; done
sh tests/i2c_board/run_factory.sh
pio run -e my-board
```

## 2. Product ใหม่บนบอร์ดเดิม

**ใช้เอง ไม่ส่งมอบ:** สร้าง `my.ini` ของตัวเอง ไม่ต้องแตะ `platformio.ini` หรือ test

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

- `custom_features` เติม feature จาก catalog, `-vpn` ถอดค่าเริ่มต้น ของที่จำเป็นตามมาเอง `explain` บอก chain
- `custom_sensors` รับ `all`, `none`, ชื่อ part หรือ `all -ccs811` input ในเครื่องก็เป็น part (`adc`, `pulse`,
  `logic`, `gnss_sensor`, `battery`, `cpu_temperature`) แถวของ input ที่ไม่ได้เลือกยังอยู่ใน settings แต่ไม่ถูกอ่าน
- อย่าใส่ `-D` ของ feature ใน `build_flags` หรือ library ใน `lib_deps` build จะหยุดพร้อมบอกชื่อ option

**ส่งมอบ:** ใส่ env ใน `platformio.ini` พร้อม `custom_firmware_name` ที่ไม่ซ้ำ ต้องมี sensor ครบ (`all`)
แล้วเพิ่มแถวในสามไฟล์ของข้อ 1 ตัวอย่าง `[env:my-node]` ที่ `extends = env:ttgo-lora32-v1` กับ
`custom_features = log ssd1306`

```python
"my-node": ("MyNode", "OLED LOG_FILE", OLED + " log", "", ""),  # tests/product/test.py
"my-node": "ttgo_lora32_v1",                                    # tests/board_profile/test.py
"my-node": ["None 10 127"],                                     # tests/radio_drive/boards.py
```

แถวของ `tests/product` คือ ชื่อ firmware, macro, part ที่ไม่ใช่ base/sensor, library เพิ่ม (key ของ `LIBS`),
folder เพิ่ม (key ของ `DIRS`) รัน suite ชุดเดียวกับข้อ 1

## 3. Sensor ใหม่ที่ใช้ชนิดค่าที่มีอยู่

ตัวอย่างเล็กที่สุดคือ Modbus module `M703` ที่ให้ CO2 กับอุณหภูมิ ไม่มี library

`include/sensor.h` ต่อท้ายเลขเดิม ห้ามแทรกหรือเรียงใหม่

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

ไฟล์ที่ต้องแก้ตามเลข port ใหม่

- `web/text.js`: ต่อชื่อท้าย list `input` (ลำดับคือเลข port) เช่น `"M703, Modbus"`
- `tests/settings/test.cpp` `testSensor()`: เลข port สูงสุด `34` และ `35` เขียนตรง ๆ
- `tests/web_settings/limits.txt`: บรรทัด `sensor.input  0..34 /1`

`sensor_families.h` และ `sensor_drivers.h` สร้างใหม่ตอน build โดย `tools/product_sensors.py` ไม่ต้องแก้
dispatch, binding, settings หรือ API ดูผลที่ `python3 tools/product.py explain ttgo-lora32-v1` (`m703` และ
`modbus`) และ header ใน `.pio/build/<env>/generated/`

```sh
for t in product sensor_binding sensor_inputs sensor_rows sensor_lifecycle sensor_datasheets \
         settings web_settings web_api web_pages domain_layout
do sh tests/$t/run.sh || break; done
pio run -e ttgo-lora32-v1
```

ชนิด address อื่นใช้ขั้นเดียวกัน ต่างที่ descriptor ให้เลียนแบบ driver ที่มีอยู่

| `address` | ตัวอย่าง | เพิ่มเติม |
|---|---|---|
| `i2c` (แถวเลือก address) | `i2c/bme280` | `AddressedDriver` |
| `fixed`, `probed` | `i2c/aht20`, `i2c/sht` | `I2cDriver`, มี `deviceAddress` ใน header |
| `channel` (เลขดิบ) | `i2c/ads1115` | เพิ่ม case ใน `include/sensors/raw_inputs.h` |

driver บน I2C ที่มี vendor library ต้องมี `libs` ใน catalog, เพิ่มใน `COMMON` ของ `tests/product/test.py`
และมี mock header ใน `tests/sensor_inputs/mock/` เพราะ host test compile `src/sensors/i2c/*.cpp` ทุกไฟล์
ชนิดค่าใหม่ (`SENSOR_*`) อยู่นอกสูตรนี้

## 4. Network provider

contract ที่ application เห็นมีสองอย่าง

- `include/network/modem.h`: `modemUp()`, `modemRssi()`, `modemInfo()` ผู้ใช้คือ telemetry, Web API, VPN และ
  event ของ Wi-Fi โดยไม่เห็น type ของ vendor
- `src/network/uplink_policy.h`: กฎ health แบบ Sans-I/O รับ `Links { station, modem }` เป็น `Interface`
  (`enabled`, `link`, `ip`) ทดสอบด้วย `tests/uplink_policy`

**ปัจจุบันมี provider เดียวคือ PPP และยังเพิ่มตัวที่สองด้วยไฟล์ของตัวเองอย่างเดียวไม่ได้** modem stack อีกตัว
ต้องมีทั้งหมดนี้

| สิ่งที่ต้อง implement | ประกาศอยู่ที่ |
|---|---|
| `modemUp`, `modemRssi`, `modemInfo` | `include/network/modem.h` |
| `modemClaim()`: UART ที่ stack ใช้เอง | `include/network/ppp_uart.h` |
| `modemEnabled`, `modemInterface`, `resetPppStatus`, `PppRestart` | `src/network/ppp_control.h` |
| `onPppEvent()` คืน `ModemEvent` | `src/network/ppp_events.h` |

และต้องแก้ไฟล์กลาง

- header ทั้งสี่เลือกด้วย `#ifdef PPPOS` ส่วน catalog ให้ define หนึ่งตัวมีเจ้าของเดียว part ใหม่จึงใช้
  `PPPOS` ซ้ำไม่ได้ ต้องเปลี่ยน guard เป็น macro กลาง และเพิ่ม capability แบบ `"one"` ใน `[capabilities]`
  เพื่อห้ามเลือกสอง stack
- settings ผูกกับชื่อ PPP: `fw::feature::pppos` (`include/core/features.h`), `externalUart()` ใน
  `src/config/serial_settings.cpp`, และ `ppp_enable` / `ppp_serial` ใน `src/settings/hardware.cpp`
- uplink ชนิดใหม่ที่ไม่ใช่ modem (เช่น Ethernet) ต้องเพิ่มสมาชิกใน `Links` และ `Route`, `sampleLinks()` ใน
  `src/network/wifi.cpp` และ test ของ policy เพราะ contract มีช่องแค่ station กับ modem

การแทน implementation ของ PPP เอง (library อื่นหลังสี่ header เดิม) ทำได้โดยเปลี่ยน `sources` และ `libs`
ของ `[part.ppp]` เท่านั้น ตรวจด้วย `tests/ppp`, `tests/ppp_uart`, `tests/uplink_policy`, `tests/network_events`
และ `pio run -e NAWS4-ESP32S3`
