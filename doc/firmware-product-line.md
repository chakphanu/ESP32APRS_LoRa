# Product line: ใครเป็นเจ้าของอะไร และย้ายตามลำดับไหน

เป้าหมายคือเพิ่ม hardware, เลือก optional driver ของ product หรือเพิ่ม provider หลัง contract เดิม
ได้โดยไม่แก้ application logic ที่ไม่เกี่ยว เอกสารนี้เป็นกติกาของการย้าย รายละเอียดของ domain
ยังอยู่ใน [โครงสร้างเฟิร์มแวร์](firmware-architecture.md)

## เจ้าของข้อมูล

| เรื่อง | เจ้าของรายเดียว |
|---|---|
| Board facts: สิ่งที่บัดกรีบนบอร์ด, ขา, ค่าเริ่มต้นของเครื่องใหม่ | `include/board/profiles/<board>.h` |
| เลขของ sensor input (`PORT_*`) ซึ่งถูกบันทึกถาวร | `include/sensor.h` |
| Product choices: board, feature, sensor, ชื่อ firmware | `custom_*` ของแต่ละ env ใน `platformio.ini` |
| Build decisions: requires, conflicts, sources, libs, defines, registration | `product/catalog.toml` ตัดสินโดย `tools/product.py` |
| การเอาแผนไปใช้กับ PlatformIO | `tools/build_parts.py` |
| แปลง define เป็นค่า C++ | `include/core/features.h`, `include/display/present.h`, `include/board/profile.h` |
| Driver state: vendor object, buffer, retry, อายุ resource | adapter ของ domain เช่น `src/sensors/i2c/`, `src/network/`, `src/drivers/` |
| Runtime settings: ค่าที่ผู้ใช้ตั้งและบันทึก | `Configuration`, `src/config/`, `src/settings/` ไม่ขึ้นกับ catalog |
| Telemetry และค่าที่อ่านข้าม task | owner ของ domain เผยแพร่ snapshot; APRS telemetry อยู่กับ `aprs/telemetry_owner.cpp` |
| Lifecycle: boot, sleep, wake, restart, task | `src/app/` และลำดับ object ใน `src/main.cpp` |

แยกสี่เรื่องนี้เสมอ: compile ไว้, มี hardware จริง, ผู้ใช้เปิดใช้ และสถานะขณะทำงาน
การ compile ไม่ได้แปลว่ามีอุปกรณ์ และ sensor ภายนอกเสียบได้ทุกบอร์ด product ที่ส่งมอบจึงใช้
`custom_sensors = all` เป็นค่าเริ่มต้น

### Catalog กับ board profile พบกันอย่างไร

Profile บอกว่าบอร์ดมีอะไรด้วย `FW_HAS_...` ส่วน part ใน catalog บอกด้วย `board = "FW_HAS_..."` ว่า
ต้องใช้ library หรือ source ใด resolver อ่าน macro จาก header ของ profile จึงไม่มีรายชื่อบอร์ดชุดที่สอง
part ที่เป็น `board_only` เลือกหรือถอดจาก product ไม่ได้ ข้อยกเว้นชั่วคราวดูตาราง adapter ด้านล่าง

### การ build ใช้แผนอย่างไร

`tools/build_parts.py` เป็น pre script ที่บางที่สุด: หา plan ของ env แล้ว

- ใส่ `CPPDEFINES` (รวม `FW_BOARD`) ก่อนที่ใครจะ clone env จึงถึง framework และ library ใน `lib/` ด้วย
- ไม่คอมไพล์ source ใน `plan.excluded`
- ตั้ง `lib_deps`, `lib_extra_dirs`, `lib_ignore` ใน project config ก่อน library finder ทำงาน
  PlatformIO ติดตั้งตัวที่ยังขาดเองตอน build แรก รอบต่อไปไม่ใช้ network สิ่งที่ env ของผู้ใช้เขียนเองยังอยู่
- เขียน `$BUILD_DIR/generated/plan.txt` เฉพาะเมื่อเนื้อหาเปลี่ยน ยังไม่มี header เพราะยังไม่มี C++ ที่อ่านแผน
- `copy_firmware.py` ใช้ชื่อ firmware จากแผน

`platformio.ini` จึงไม่มี `lib_deps` ผลคือ `pio pkg install` ไม่ดึง library ของ product (build แรกหรือการทำ index
ของ IDE ดึงให้) เลือกแบบนี้แทนการเก็บรายการรวมใน ini ซึ่งจะเป็นรายการที่สองคู่กับ catalog
PlatformIO ไม่ถอน library ที่เลิกใช้ออกจาก `.pio/libdeps` ให้แล้ว แผนจึงใส่ชื่อ library ทุกตัวของ catalog
ที่ product ไม่เลือกลง `lib_ignore` เพื่อไม่ให้ library finder หยิบของเก่ามา build

```sh
python3 tools/product.py explain ht-ct62
python3 tools/product.py explain reduced_sensors -c tests/product/reduced.ini
pio run -c tests/product/reduced.ini -e reduced_sensors   # ยังไม่ผ่านจนถึงระยะ 07-08
```

### สิ่งที่ resolver ปฏิเสธ

ID ที่ไม่รู้จัก, source/define/port มีเจ้าของสองราย, dependency วน, capability ไม่มี provider,
conflict, capability ชนิด `one` (panel, pmu) มีสอง provider, ถอด part ที่ part อื่นต้องใช้,
platform ที่ไม่รู้จัก, `build_flags` ที่ตั้ง macro ของ catalog หรือ `FW_BOARD` เอง ข้อความบอก env และสายของ dependency
ส่วน `uplink` มีหลาย provider ได้
การชนของขาหรือ UART ที่ผู้ใช้เลือกเองยังตรวจตอน runtime เหมือนเดิม

## ทิศทางของ include

- `include/core/` ไม่ include domain ใด
- `include/<domain>/` เป็น contract ที่ application ใช้ ใช้ชนิดของโครงการเท่านั้น ไม่มี header ของ vendor
- `src/<domain>/` include contract ของ domain อื่นได้ ห้าม include header ภายในของ domain อื่น
- header ของ vendor อยู่ใน adapter `.cpp` หรือ private header ข้างไฟล์ที่ใช้
- มีเฉพาะ composition root (`main.cpp` และไฟล์ที่ generate) ที่รู้ว่า product เลือก provider ใด
- `board/profiles/` include เฉพาะ `profile_types.h` และกันเอง
- `lib/LibAPRS_LoRa` ไม่ include header ของ application
- `src/bus` ไม่รู้จักชื่อ feature (`tests/domain_layout` ตรวจอยู่)

## SDK guard อยู่ได้ที่ไหน

- header ที่แปลง flag เป็น `constexpr` ในตารางข้างบน และ `include/core/chip.h`
- compatibility ของชิปหรือ ESP-IDF เช่น `board/sleep_wake.h`, `board/adc_driver.cpp`, `board/tsens.cpp`
- private adapter ที่ library หรือ symbol ไม่มีบาง target เช่น `display/driver.h`, `commands/bt_port.h`
- build glue และ guard ทั้งไฟล์ที่ host test ต้องใช้

ลำดับเลือกยังตาม[กติกา `#if`](firmware-architecture.md#เงื่อนไขของ-build-ใน-if) application policy,
ตาราง settings และ packet logic ไม่ใช้ `#if` ของ feature ห้ามเปลี่ยน `#if` เป็น stub ว่างหรือ
switch กลางแบบกลไก และเพดานจำนวน `#if` ใน `tests/domain_layout` ห้ามเพิ่ม

## Contract ที่มีอยู่แล้วและเก็บไว้

| Domain | Contract |
|---|---|
| บัสและ serial | `include/bus/i2c_device.h` (`I2cDevice`, lease), `bus/i2c.h`, `bus/uart.h` (`ExternalUart`, `ModbusLease`, `serialPort()`), `bus/serial_route.h` |
| Board | `board/power.h`, `board/adc.h`, `board/digital_input.h`, `board/bus_pins.h`, `board/profile.h` |
| Sensor | `include/sensors/quantity.h`, `sensors/snapshot.h`, `sensors/lifecycle.h`; ภายใน domain คือ `SensorCore`/`Ticket` และ `Reading` |
| ข้าม task | `include/rtos/latest.h` (`Latest<T>`), `core/snapshot.h`, `core/fsm.h`, `core/table.h` |
| Network | `network/aprs_is.h`, `network/mqtt.h`, `network/ntp.h`, `network/ppp_uart.h` (`modemClaim()`), `src/network/link.h` |
| Storage, log | `include/storage/log_store.h`, `storage/log.h`, `storage/weather_log.h` |
| Display | `include/display/queue.h`, `display/runtime.h`, `display/present.h` |
| วิทยุ | `lib/LibAPRS_LoRa/LibAPRSesp.h`, `include/radio/`, `src/radio/setup.h` |
| Position, weather | `include/position/`, `include/weather/` |
| Settings, web | `include/settings/schema.h`, `settings/groups.h`, `include/web/` |

## ช่องว่างที่ต้องเติม (ให้แคบและเป็น static)

| Domain | สิ่งที่ยังไม่มี |
|---|---|
| Composition | header และ table ต่อ env จากแผน รองรับ provider ศูนย์ตัวโดยไม่มี array ขนาดศูนย์ |
| Sensor | descriptor ต่อ family (ports, ความหมายของ address, create/begin/read/destroy) แทน switch ใน `i2c_binding.h`, `i2c/adapter.cpp`, `i2c/addressed.cpp` |
| Uplink | สถานะแยก link, IP, route, reachability และ access point; lifecycle ของ provider; snapshot ของ modem แทน `pppStatus` |
| Radio, display, storage, PMU, RTC, Bluetooth | binding ต่อ domain ใน composition root; `storage` ที่ web ใช้แทน `SD.h`; PMU ที่ไม่เปิดเผยชนิดของ XPowers |
| Services | hook เริ่ม/พัก/ตื่น/หยุด ของ MQTT, VPN, NTP, log ให้ `app/` เรียก โดยคง task และลำดับเดิม |
| Settings, web | metadata ของ input และ capability ที่มาจากแผนเดียวกัน |

## ลำดับการย้ายและ adapter ชั่วคราว

ทุกขั้นต้องให้ service เดิมทำงานอยู่ และย้าย caller ครบก่อนลบของเก่า

1. ระยะ 01-02: กติกา, catalog, resolver, `custom_*` (ยังไม่เปลี่ยนการ build)
2. ระยะ 03: `build_parts.py` ใช้แผน, generate ต่อ env
3. ระยะ 04-06: แยกบอร์ดกับ product, เจ้าของ resource, contract และ static composition
4. ระยะ 07-08: sensor  5. ระยะ 09-10: uplink และ health policy  6. ระยะ 11-12: peripheral และ service
7. ระยะ 13-14: settings และ web  8. ระยะ 15-18: application, composition root, ลบ scaffolding, build ทุก env

| Adapter หรือหนี้ชั่วคราว | ลบในระยะ |
|---|---|
| `-DSTRIP_PIN` คู่กับ feature `pixels` (ขาควรอยู่ใน profile) | 04 |
| `pcf85063` เป็น product feature ทั้งที่เป็น board fact ของ NAWS4 | 04 |
| `-DBUOY` และ `profiles/buoy.h` ที่ปน role กับ board | 04 |
| `externalUartDriver = pppos` ใน `features.h` | 05 |
| switch ของ sensor และ `header`/`symbol` ใน catalog ที่ยังไม่มีใครใช้ | 07-08 |
| `ModbusMaster modbus` ใน `main.cpp` (product ที่ถอด `modbus` จะยัง link ไม่ได้จนถึงตอนนั้น) | 07 |
| `network/ppp_link.h` ที่ include `PPP.h`, stub ใน `ppp_control.h`, `pppStatus` ใน web | 09 |
| Wi-Fi health ที่ต่างกันตาม `PPPOS`, `events.cpp` ที่ถาม `feature::pppos` | 10 |
| `LibAPRSesp.h` include `config.h`; web ใช้ `SD.h` | 11 |
| `PubSubClient`, `SerialBT`, `PMU`, pixel เป็น global ใน `main.cpp` | 11-12, 16 |
| ตาราง address ใน `web/sensor.js` | 14 |

ระยะ 17 ตรวจตารางนี้ให้หมด การเปลี่ยน behavior ที่ตั้งใจ (Wi-Fi health, PPP health, VPN renewal)
แยก commit และไม่รวมกับการย้ายโครงสร้าง
