# Product line: ใครเป็นเจ้าของอะไร

[English](product-line.md)

เป้าหมายคือเพิ่ม hardware, เลือก optional driver ของ product หรือเพิ่ม provider หลัง contract เดิม
ได้โดยไม่แก้ application logic ที่ไม่เกี่ยว เอกสารนี้เป็นกติกาของการจัดวางนั้น รายละเอียดของ domain
อยู่ใน [โครงสร้างเฟิร์มแวร์](architecture_TH.md)
ขั้นตอนเพิ่ม board, product, sensor และ network provider อยู่ใน [การเพิ่มของใหม่](extending_TH.md)

## เจ้าของข้อมูล

| เรื่อง | เจ้าของรายเดียว |
|---|---|
| Board facts: สิ่งที่บัดกรีบนบอร์ด, ขา, ค่าเริ่มต้นของเครื่องใหม่ | `include/board/profiles/<board>.h` |
| เลขของ sensor input (`PORT_*`) ซึ่งถูกบันทึกถาวร | `include/sensor.h` |
| Product choices: board, feature, sensor, ชื่อ firmware | `custom_*` ของแต่ละ env ใน `platformio.ini` |
| Build decisions: requires, conflicts, sources, libs, defines, registration | `product/catalog.toml` ตัดสินโดย `tools/product.py` |
| ตัวตนของ sensor family: port และความหมายของ address | `ports`, `address` ของ part ใน catalog |
| ตัวตนของ sensor family: ชนิดที่อุปกรณ์หนึ่งตัวอ่านได้, address ตายตัว, register map | header ของ family (`quantities`, `deviceAddress`) |
| การเอาแผนไปใช้กับ PlatformIO | `tools/build_parts.py` |
| แปลง define เป็นค่า C++ | `include/core/features.h`, `include/display/present.h`, `include/board/profile.h` |
| Driver state: vendor object, buffer, retry, อายุ resource | adapter ของ domain เช่น `src/sensors/i2c/`, `src/network/`, `src/drivers/` |
| Runtime settings: ค่าที่ผู้ใช้ตั้งและบันทึก | `Configuration`, `src/config/`, `src/settings/` ไม่ขึ้นกับ catalog |
| Telemetry และค่าที่อ่านข้าม task | owner ของ domain เผยแพร่ snapshot; APRS telemetry อยู่กับ `aprs/telemetry_owner.cpp` |
| Lifecycle: boot, sleep, wake, restart, task | `src/app/` และลำดับการเรียกใน `src/main.cpp` |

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

แยกสี่เรื่องนี้เสมอ: compile ไว้, มี hardware จริง, ผู้ใช้เปิดใช้ และสถานะขณะทำงาน
การ compile ไม่ได้แปลว่ามีอุปกรณ์ และ sensor ภายนอกเสียบได้ทุกบอร์ด product ที่ส่งมอบจึงใช้
`custom_sensors = all` เป็นค่าเริ่มต้น

### Catalog กับ board profile พบกันอย่างไร

Profile บอกว่าบอร์ดมีอะไรด้วย `FW_HAS_...` ส่วน part ใน catalog บอกด้วย `board = "FW_HAS_..."` ว่า
ต้องใช้ library หรือ source ใด resolver อ่าน macro จาก header ของ profile จึงไม่มีรายชื่อบอร์ดชุดที่สอง
part ที่เป็น `board_only` เลือกหรือถอดจาก product ไม่ได้

### ข้อมูลใน board profile มีสี่ชนิด

| ชนิด | field | ใครเปลี่ยนได้ |
|---|---|---|
| Board facts: บัดกรีหรือต่อสายมาแล้ว | ชิปและขาวิทยุ, `drive` (PA, curve), `gnssSoldered`, `pmu`, `rails`, `battery`, `fan`, `leds`, `pixels`, `panel`, `sd`, `encoder`, ขา power/reset, `wired`, mask ของขา, `FW_HAS_...` | ไม่มี ต้องทำ profile ใหม่ |
| Board defaults: ค่าของเครื่องใหม่ | `accessPoint`, `radio.on`, `drive.factory`, gain/offset, `uart0/1`, `gnss`, `i2c`, `i2c1`, `display`, `atPort`, `bmeAddress` | ผู้ใช้ บนหน้าเว็บ |
| Optional expansion: สิ่งที่ผู้ใช้ต่อเพิ่ม | `header`, `unsetI2c`, sensor ภายนอก (`custom_sensors = all`), จอที่เสียบเพิ่ม | product และผู้ใช้ ตรวจตอน runtime |
| Model overrides: เลือกแบบของค่าเริ่มต้น | `Modem::Sim7000` (ชนิด module บนบอร์ด), `Preset::LoraTracker`, `Preset::Naws4`, `Preset::NoRadioBus` (ค่าเริ่มต้นของการใช้งานบอร์ดนั้น) | profile เลือก ค่าอยู่ใน `config/board_defaults.cpp` |

`pixels.announces` บอกว่า pixel แสดงสถานะ (ขาวตอนเริ่ม, น้ำเงินเมื่อได้ตำแหน่ง GNSS) หรือใช้แค่ TX/RX

### Role ของ buoy กับ carrier

`custom_features = buoy` คือ role: access policy (เปิด AP เสมอ), ปุ่ม BOOT เป็น LED Morse, ตัดไฟเมื่อแบตหมด,
ค่าเริ่มต้นใน `board_defaults.cpp` และไม่รับ update จาก server (`board::firmwareFile` ว่าง) role นี้พาการต่อสายของ
carrier มาด้วย (`include/board/profiles/buoy_carrier.h`: ขา GNSS, power, วงจรแบต) ซ้อนบน profile ของบอร์ดใดก็ได้
`ht-ct62` กับ `ht-ct62-buoy` จึงใช้ `custom_board = ht_ct62` ตัวเดียวกัน ส่วน code อื่นถาม `fw::feature::buoy`
หรือ `FW_IS_BUOY` ของ `board/profile.h` เท่านั้น

### การ build ใช้แผนอย่างไร

`tools/build_parts.py` เป็น pre script ที่บางที่สุด: หา plan ของ env แล้ว

- ใส่ `CPPDEFINES` (รวม `FW_BOARD`) ก่อนที่ใครจะ clone env จึงถึง framework และ library ใน `lib/` ด้วย
- ไม่คอมไพล์ source ใน `plan.excluded`
- ส่ง `--wrap` ให้ linker สำหรับทุกฟังก์ชันใน `plan.wraps` คือ key `wraps` ของ part
- ตั้ง `lib_deps`, `lib_extra_dirs`, `lib_ignore` ใน project config ก่อน library finder ทำงาน
  PlatformIO ติดตั้งตัวที่ยังขาดเองตอน build แรก รอบต่อไปไม่ใช้ network สิ่งที่ env ของผู้ใช้เขียนเองยังอยู่
  PlatformIO 6.2 ลบ library ทั้งหมดของ env ที่ไม่มี `lib_deps` ใน ini ก่อน build ทุกครั้ง `[env]` จึงมี `lib_deps = SPI`
  ซึ่งเป็น library ของ framework และไม่ทำให้ติดตั้งอะไรเพิ่ม ห้ามลบบรรทัดนี้
- เขียน `$BUILD_DIR/generated/` คือ `plan.txt` และ header ของ composition เฉพาะเมื่อเนื้อหาเปลี่ยน และใส่
  folder นี้ใน `CPPPATH` แถวใหม่ใน `HEADERS` ของ `tools/product.py` คือ header ใหม่หนึ่งไฟล์ host test สร้างชุด
  เดียวกันด้วย `python3 tools/product.py generate ENV DIR [-c INI]`
- `copy_firmware.py` ใช้ชื่อ firmware จากแผน

`platformio.ini` จึงไม่มีชื่อ library ของ product ใน `lib_deps` ผลคือ `pio pkg install` ไม่ดึง library ของ product (build แรกหรือการทำ index
ของ IDE ดึงให้) เลือกแบบนี้แทนการเก็บรายการรวมใน ini ซึ่งจะเป็นรายการที่สองคู่กับ catalog
PlatformIO ไม่ถอน library ที่เลิกใช้ออกจาก `.pio/libdeps` ให้ แผนจึงใส่ชื่อ library ทุกตัวของ catalog
ที่ product ไม่เลือกลง `lib_ignore` เพื่อไม่ให้ library finder หยิบของเก่ามา build

```sh
python3 tools/product.py explain ht-ct62
python3 tools/product.py explain reduced_sensors -c tests/product/reduced.ini
pio run -c tests/product/reduced.ini -e reduced_sensors
```

### สิ่งที่ resolver ปฏิเสธ

ID ที่ไม่รู้จัก, source/define/port มีเจ้าของสองราย, dependency วน, capability ไม่มี provider,
conflict, capability ชนิด `one` (panel, pmu) มีสอง provider, ถอด part ที่ part อื่นต้องใช้,
platform ที่ไม่รู้จัก, `build_flags` ที่ตั้ง macro ของ catalog หรือ `FW_BOARD` เอง ข้อความบอก env และสายของ dependency
ส่วน `uplink` มีหลาย provider ได้
การชนของขาหรือ UART ที่ผู้ใช้เลือกเองยังตรวจตอน runtime เหมือนเดิม

## Composition และ lifecycle

part ที่ `src/main.cpp` ต้องเรียกบอก `header` และ `hooks = { stage = "function" }` ใน catalog ชื่อ stage มาจาก
`STAGES` ของ `tools/product.py` แต่ละ stage เป็นฟังก์ชันใน `product_parts.h` ที่เรียก part ของ product ตรง ๆ
stage ที่ไม่มี part เป็นฟังก์ชันว่าง จึงไม่มี table, function pointer, array หรือ `#if` ส่วน `main.cpp` ยังเป็นผู้
กำหนดว่าแต่ละ stage อยู่ตรงไหนระหว่างขั้นคงที่ เพิ่ม stage เมื่อมีจุดเรียกใหม่จริงเท่านั้น

| Stage | จุดเรียก | part ตอนนี้ |
|---|---|---|
| `startStorage` | `setup()` หลัง `PowerOn()` ก่อน `logBootDiagnostics()` | `sd` |
| `restoreClock` | `setup()` หลังไฟแสดงการเริ่ม ก่อน `initBoardPins()` | `pcf85063` |
| `serviceScreen` | `loop()` หลัง `serviceInput()` | `display` |
| `serviceStorage` | `loop()` ก่อน `servicePowerLifecycle()` | `sd` |

ลำดับของ lifecycle

| ช่วง | ลำดับและกติกา |
|---|---|
| Start | บัสและไฟของบอร์ดก่อน, storage และเวลา, จอ, UART และ owner ของ input, ท้ายสุดคือ task; service ของเครือข่ายเริ่มใน `taskNetwork` ซึ่งเป็น owner |
| Start ล้ม | part เก็บสถานะล้มของตัวเองและคืนสิ่งที่จองไว้ part อื่นและ boot ไปต่อ: การ์ดไม่ mount, นาฬิกายังไม่ตั้ง, หรือทำงานแบบไม่มีจอ |
| Retry | อยู่ใน `service...` ของ part เอง: SD ตาม card switch (บอร์ดที่ไม่มี switch ลองครั้งเดียว), จอตาม `panel_state`; RTC ไม่ลองใหม่และถูกเขียนเมื่อ NTP หรือ GNSS ได้เวลา |
| Sleep | `app/power_lifecycle.cpp` หยุดผู้ใช้ก่อนแล้วคืนย้อนลำดับ: network task และ `mqttLink.parked()`, `darkenDisplay()`, sensor task, วิทยุ, rails; SD และ RTC ไม่มีขั้นของตัวเอง |
| Wake | light sleep คืน rails, วิทยุ และ task แล้ว `serviceScreen` วาดจอใหม่; deep sleep คือ boot ใหม่ |
| Shutdown และ restart | shutdown ใช้ `darkenDisplay(true)` ก่อน deep sleep; `systemRestart()` พักการเขียน settings และพักวิทยุ ไม่มี part อื่นต้องคืนอะไร |

sleep, wake และ shutdown ยังเรียกตรง เพราะมี part เดียวที่มีขั้นนี้และลำดับเทียบกับวิทยุและ rails สำคัญ
encoder, พัดลม, pixel และ Bluetooth มีผู้ทำรายเดียวต่อขั้น จึงเรียกตรงโดยไม่มีเงื่อนไขของ build ที่ผู้เรียก: encoder และพัดลมถาม
board fact ด้วย `if constexpr` (`app/encoder.h`, `sensors/worker.cpp`), pixel อยู่หลัง `LED_Status()` ของ `board/led.cpp`
และ `commands/bt.h` มีฟังก์ชันว่างเมื่อไม่ได้ build Bluetooth
บริการของเครือข่ายไม่ใช้ hooks: `taskNetwork` เรียก `mqttLink.service()`, `vpnClockSet()`,
`vpnRenewAt()` และ `vpnService()` ตรง (`app/` เรียกเพิ่มแค่ `mqttLink.parked()` ก่อนพัก task)

## Sensor: ตัวตนและ driver

`tools/product_sensors.py` สร้างสอง header จาก catalog แยกกันตามสิ่งที่ต้อง link

| Header | มีอะไร | ใครใช้ |
|---|---|---|
| `sensor_families.h` | `Family` และ `families[]` ของ **ทุก** family รวมตัวที่ product ไม่เลือก เป็นข้อมูลล้วน | `inputs.h`, `binding.cpp`, settings |
| `sensor_drivers.h` | `selected::<part>` และ table `addressedDrivers`, `i2cDrivers`, `modbusDrivers` ที่ชี้เฉพาะ driver ที่เลือก | dispatch ใน `src/sensors/` |

ชนิดของ address ใน catalog บอกด้วยว่า family ต้องมี descriptor แบบใด: `i2c` เป็น `AddressedDriver` (create, destroy,
begin, read โดย `i2c/addressed.cpp` ถือ slot), `fixed`/`probed`/`channel` เป็น `I2cDriver` (initialize, read,
invalidate ต่อ controller), `unit`/`register` เป็น `ModbusDriver` (query, measurement) ส่วน `pin` และ `unused` คือ
input ในเครื่อง ซึ่งมีตัวละหนึ่งและต่างกันจริง จึงเรียกตรงภายใต้ `selected::<part>` แทน table

การเพิ่ม sensor บน I2C หรือ Modbus ที่ใช้ชนิดค่าที่มีอยู่จึงมีสามอย่าง: `PORT_*` ใน `include/sensor.h`, header กับ
`.cpp` ของ family และ part ใน catalog ไม่ต้องแก้ dispatch (ตัวที่ให้เลขดิบต้องเพิ่มใน `sensors/raw_inputs.h` ด้วย
และหน้าเว็บยังต้องการชื่อใน `web/text.js`)

family ที่ไม่ได้เลือกยังรักษา port และความหมายของ address ค่าตั้งของแถวไม่ถูกแก้ `portSupported(port)`
ใน `include/sensors/support.h` ตอบ false สำหรับ port ของ family ที่ไม่ได้เลือกและเลข port ที่ firmware ไม่รู้จัก
แถวนั้น worker ไม่ init และไม่อ่าน จึงไม่จองบัสหรือขา ไม่ retry และไม่มีค่า แถวดาวเทียมก็ไม่เติมค่าให้ สถานะนี้
ต่างจากแถวที่ปิด (`enable`), ค่าเก่าค้าง (`missing`) และการอ่านล้มเหลวหรือไม่มีอุปกรณ์ (ยัง retry และไม่มีค่า)
port UART, I2C ทั่วไป และ DS1820 ไม่มี family จึงทำงานอย่างเดิม
host test สร้าง header ทั้งสองด้วย `python3 tools/product_sensors.py DIR [SENSOR ...]`

## จาก selection ถึงผู้ใช้

ทุกแถวเริ่มจาก plan เดียวของ `tools/product.py` (`python3 tools/product.py explain ENV` แสดงเหตุผลของแต่ละ part)
env `NAWS4-ESP32S3` ครอบคลุม PPP, BME280, ไม่มีจอ และ RF2 พร้อมกัน

| เลือก | เข้า build | ลงทะเบียน | Settings และเว็บ | ผู้ใช้ปลายทาง |
| --- | --- | --- | --- | --- |
| `custom_features` มี `ppp` | `PPPOS`, `network/ppp*.cpp` | `taskNetwork` เป็น owner; `listenToEvents()` ครั้งเดียว; `modemClaim()` จองสายก่อน `initUarts()` | กลุ่ม `modem` จาก `from(feature::pppos)`; หน้าเว็บแสดงเมื่อ `system.modem` | `uplink_policy.h`, APRS-IS, สถานะ `ppp` และข้อมูล modem |
| `custom_sensors` มี `bme280` | `sensors/i2c/bme280.cpp` กับ library; ชื่อใน `sensor_drivers.h` | table `i2cDrivers` ที่ `sensors/i2c/adapter.cpp` อ่าน | แถว sensor ที่ใช้ `PORT_BME280_*`; เว็บแสดง port ที่ `portSupported()` เป็นจริง | snapshot ของ sensor แล้วจึงเป็น WX, telemetry, จอ, เว็บ และ MQTT |
| product ไม่มีจอ | `fw::display::present` เป็น false, source ของจอไม่เข้า build | `serviceScreen` ว่าง, ไม่มีคิว popup | `from(display::present)` ตัดกลุ่มจอ; `system.display` เป็น false | boot กะพริบ LED, `darkenDisplay()` เป็น stub |
| `custom_features` มี `rf2` | `RF2`, `radio_rf2.cpp` | `radioPorts` มี `rf2Port`; จำนวนคือ `feature::radios` | แถว `from(feature::rf2)` ของ `rf1*` และ `radio2_pins`; เว็บแสดงเมื่อ `system.radio2` | คิว TX ด้วย `RF2_CHANNEL`, รับ packet และหน้า dashboard |

## Resource ของ hardware

"ขอ" คือ setting หรือ claim ที่ยังไม่ได้อะไร "จอง" คือ owner ยืนยันแล้วและผู้อื่นถูกปฏิเสธ
ค่าในกลุ่มที่ปิดอยู่ไม่จองอะไร รายละเอียดของ I2C อยู่ใน[สถาปัตยกรรม bus และ sensor](bus-sensor_TH.md#ใครถืออะไร)
ส่วน lock ของวิทยุอยู่ใน[โครงสร้างเฟิร์มแวร์](architecture_TH.md#lock-และข้อมูลข้าม-task)

| Resource | Owner | ใครขอได้ | อายุของการจอง และการคืน |
|---|---|---|---|
| UART controller | `src/bus/uart.cpp` | `serialPort()` ของ AT, TNC, GNSS | จองตอน boot (GNSS จองตอนเริ่มใช้ครั้งแรกได้) ถึง reboot แม้ start ล้ม การเปลี่ยนค่าได้ `PendingReboot` |
| UART ของ driver นอก bus | เดียวกัน | claim `ExternalUart` ที่มี `reserve` (ตอนนี้คือ modem) | จองก่อนพอร์ตอื่นถึง reboot ถ้าขาไม่ว่างตอน boot ไม่จอง driver ถาม `externalUartApproved()` ก่อนแตะขา start ล้มแล้วคืนขาของ library แต่ยังถือ controller |
| Modbus และขา DE | `ModbusLease` | ผู้อ่าน sensor | ต่อ transaction คืนใน destructor |
| USB CDC | core | AT, TNC ผ่าน route | ไม่จอง |
| Wire, Wire1 | `src/bus/i2c.cpp` | `I2cDevice` | ขาที่อนุมัติตอน boot ถึง reboot; สิทธิ์ใช้บัสต่อ transaction (lease) การกู้บัสเปลี่ยน generation |
| SPI ของวิทยุ, RF1 และ RF2 | `lib/LibAPRS_LoRa` | poll task ใต้ `radioMutex` | ขาตาม settings เมื่อ RF เปิด; สองวิทยุใช้สายร่วม แยก CS |
| SD บนสายของวิทยุ | `src/storage/sd.cpp` (`SPI` ของ core) | หน้าเว็บ dashboard และ files ผ่าน `storage::Volume`, hooks ของ part `sd` | CS จาก profile; ไม่มี lock ของโครงการ ตรวจ CS ของวิทยุเฉพาะตอน mount บน ESP32 เป็น controller เดียวกับวิทยุ HAL จึงเรียง transaction ให้ |
| SPI ของจอ ST7735 | `src/display/` (`TFT_SPI`) | task ของจอ | ขาจาก profile ถาวร บน S3 ใช้ controller เดียวกับวิทยุ เรียงคิวด้วย lock ของ HAL |
| GPIO ของ ADC, pulse, logic | `board/adc.cpp`, `board/digital_input.cpp` | sensor worker | `UartPinSet` ถือจน sensor ปล่อย; `UartPinExclusion` เฉพาะช่วง I/O |
| GPIO ที่ driver ถือเอง | driver (`PPP_MODEM_RST`, fan PWM) | ตัวเอง | ติด tag ใน periman ของ core |
| Interrupt | radio slot (DIO0/1), `digital_input` (pulse), `app/encoder.cpp` | owner เท่านั้น | วิทยุถอดเมื่อ configure ใหม่; pulse ถอดเมื่อ sensor ปล่อย; encoder ถาวร; PMU IRQ ใช้เป็น wake |
| Power pin และ PMU rails | `board/power.cpp`, `board/pmu_rails.cpp`, `board/axp152.cpp` | `app/power_lifecycle.cpp` | เปิดตอน boot ปิดและคืนตามลำดับ sleep/wake; I2C ของ PMU ใช้ lease |

การชนของค่าคงที่ปฏิเสธตอน build: catalog (`st7735` กับ `sd`) และ `static_assert` บน profile (ขา SD,
ขาจอบน SPI, ส่วนของบอร์ดทับขา header) การชนของค่าที่ผู้ใช้ตั้งยังตัดสินตอน boot หรือตอนเริ่มใช้โดย owner
ของ resource สายบัสร่วมและ CS คนละขาใช้ได้ การบันทึก setting ตรวจเพียงว่าขาใช้ได้กับชิปและไม่ใช่ขาที่บอร์ด
ต่อสายตายตัว หน้าเว็บบอกว่าใครใช้ขาอยู่แต่ไม่ปฏิเสธ คำสั่ง AT ไม่บอก

คำสั่ง AT ทางสายจบด้วย CR หรือ LF ได้ไม่เกิน 512 ไบต์ต่อบรรทัด ไม่รวมตัวจบ
ถ้าเว้นช่วงถึง 1 วินาที ใช้เวลารวมถึง 5 วินาที หรือยาวเกินกำหนด ให้ทิ้งจนจบบรรทัด
เมื่อใช้พอร์ตเดียวกับ TNC2 ให้ taskSerial อ่านเพียงทางเดียวและแยก AT หรือ AT+ ออกจาก packet
เมื่อเลือก KISS หรือ Yaesu ให้ใช้พอร์ตอื่นสำหรับ AT

## Health ของ uplink

`taskNetwork` เป็น owner รายเดียวของการ ping และการลองต่อใหม่ กฎอยู่ใน `src/network/uplink_policy.h`
link, IP, route และ reachability แยกกัน และ access point ไม่ใช่ uplink

- ping gateway เฉพาะเมื่อเปิด station และ station มี IP แล้ว ตอนไม่มี IP ไม่มี gateway ให้ถาม
  station retry ทุก 30 วินาทีต่อใหม่เองโดยไม่พึ่ง ping
- มีเพียง gateway ที่เงียบที่สร้าง Wi-Fi ใหม่ และ health pass ถัดไปรออย่างน้อย 60 วินาที แม้ NTP ขอให้
  ดูเร็วขึ้น การ ping ที่อยู่บน Internet ไม่สร้าง Wi-Fi ใหม่
- product ที่ไม่ compile PPP กับ product ที่ปิด PPP ใน settings ตัดสินเหมือนกัน และไม่ ping ออก Internet
- ping ที่อยู่ของ modem เองไม่ใช่หลักฐานว่าออก Internet ได้ จึงไม่ ping modem ถูก start ใหม่เมื่อ link หาย
  หรือเมื่อเป็น uplink เดียว (default route เป็นของมัน) และ Internet ไม่ตอบ ถ้า Wi-Fi ใช้ได้อยู่ด้วย
  ผล ping เป็นหลักฐานของ route เท่านั้น
- health pass สั่ง start modem ใหม่ได้ไม่เกินหนึ่งครั้งต่อ 600 วินาที cooldown 30 วินาที, retry เมื่อ settings
  ไม่ว่าง และการเลื่อน 60 วินาทีหลัง LOST_IP หรือ DISCONNECTED ยังเป็นของ owner เดิม
- lwIP มีรายการ name server ชุดเดียว และ link ที่ต่อติดหลังสุดเป็นผู้เขียน `src/network/name_servers.h` เก็บ server ของแต่ละ
  link แยกกัน แล้ว event task ให้ lwIP ใช้ชุดของ link ที่ข้อมูลออกจริง
- เมื่อ station หลุด VPN ต่อใหม่เฉพาะเมื่อ modem ใช้งานได้อยู่ (ถามสถานะ uplink ไม่ใช่ build flag)

## Settings: เก็บ, ตรวจ และนำไปใช้

ไม่มีรายการ field ชุดที่สอง แต่ละเรื่องอ่านจากตารางของมันเอง

| เรื่อง | เจ้าของ |
|---|---|
| ชื่อ key ในไฟล์ และค่าเมื่อไฟล์ไม่มี key | `src/config/json_fields.cpp` |
| ค่าของเครื่องใหม่ | `src/config/defaults.cpp`, `board_defaults.cpp` |
| กฎของค่า | `src/settings/*.cpp` ผ่าน `config/groups.cpp`; หน้าเว็บ, คำสั่ง AT และคำสั่งทางข้อความใช้ชุดเดียวกัน |
| กฎที่ AT มีเพิ่ม เพราะหน้าเว็บไม่มีช่องนั้น | `possible()` ใน `commands/setting_commands.cpp` |
| ค่าที่ load บังคับ | `fromJson()`: ขาของ memory, interval ต่ำสุด, gain และกำลังของวิทยุ, `pwrSleep`, mask ของ wait |
| ใครนำค่าไปใช้หลังบันทึก | `effects` ใน `web/api_settings.cpp`; ที่เหลือ owner อ่านเอง |
| ข้อจำกัดของ product | แถว `from(...)` ในตารางข้างบน |

เมื่อ mount ไม่สำเร็จ ให้ format อัตโนมัติเฉพาะเมื่ออ่าน partition ที่ต้องใช้ได้ครบและทุกไบต์เป็น 0xFF
หากยัง mount ไม่ได้ให้ใช้ค่าเริ่มต้นใน RAM งดบันทึกจนรีสตาร์ต และเก็บข้อมูลเดิมไว้
การเปิดไฟล์ไม่ได้หรืออ่านไม่ครบเป็นเหตุให้งดซ่อมไฟล์และงดเขียนทับ key ที่ product นี้ไม่ได้ใช้
ให้ใช้ backup แทนในขั้นตอนเหล่านี้ได้เมื่อยืนยันว่าไฟล์หลักหายหรือเสียจริง

product ที่ไม่มี feature ไม่โหลด key ของ feature นั้นเข้า `Configuration` จึงไม่มีอะไรทำงาน แต่ `saveConfiguration()`
คัดลอก key เหล่านั้นจากไฟล์เดิม (หรือสำเนา) กลับลงไฟล์ใหม่ product ที่มี feature จึงได้ค่าเดิมคืน ไม่ใช้ RAM ค้าง
การกลับไปค่าโรงงาน (`defaultConfig()`) ไม่คัดลอก รวมถึง password ส่วน key ที่ไม่มี product ใดรู้จักถูกทิ้งเหมือนเดิม
แถว sensor อยู่ในทุก build จึงรักษา port ที่ไม่มี driver ตามเดิม

ช่องว่างที่พบและยังคงไว้ตามเดิม:

- load ไม่ตรวจช่วงค่าอื่นนอกจากแถวข้างบน ไฟล์ที่ upload จึงมีค่าที่หน้าเว็บไม่รับได้ (`checkSettings()` รายงานใน log
  เมื่อเปิด debug เท่านั้น)
- แถว sensor: ช่วง address ของ I2C (0x08-0x77) และ channel 0-3 ตรวจตอนอ่านค่าเท่านั้น และไม่มีคำสั่ง AT
- บาง key ถูกเก็บและตั้งด้วย AT ได้ แต่ไม่มี code ใดอ่าน เช่น `WiFiAPCH`, `syncTime`, `pppModel`, `pppFlow`

### หน้าเว็บรู้จัก product จากไหน

ไม่มี catalog ฝั่ง JavaScript หน้าเว็บอ่านจาก firmware ทั้งหมด key เดิมไม่เปลี่ยน มีแต่เพิ่ม

| คำตอบ | บอกอะไร |
|---|---|
| `/api/v1/system` | feature ที่ build (`vpn`, `mqtt`, `bluetooth`, `radio2`, `modem`, `log`, `display` และ `syslog` เฉพาะเมื่อ build มา); แท็บและส่วนของหน้าที่ไม่มีถูกซ่อน และ group ที่ไม่มีตอบ 404 |
| `/api/v1/sensor_types` `inputs` | ทุก family ของ catalog: `ports`, `kind`, `address` ที่แถวใหม่ได้, `min`/`max` ที่ตอนอ่านบังคับ, `supported` |
| `/api/v1/sensors` | แถวที่ firmware ไม่มี driver มี `"supported":false` แถวอื่นไม่มี key นี้ |
| `/api/v1/state` | สถานะขณะทำงาน (`vpn`, `ppp`, `mqtt`, `aprs_is`) แยกจาก support |

usual address มีเจ้าของเดียว: `usual_address` ของ part ใน catalog และ `bmeAddress` ของ board profile สำหรับ
family บน I2C ที่ไม่ได้บอก

## ทิศทางของ include

- `include/core/` ไม่ include domain ใด
- `include/<domain>/` เป็น contract ที่ application ใช้ ใช้ชนิดของโครงการเท่านั้น ไม่มี header ของ vendor
- `src/<domain>/` include contract ของ domain อื่นได้ ห้าม include header ภายในของ domain อื่น
- composition และ lifecycle layer คือ `src/main.cpp`, `src/app/` และ `src/board/retained.cpp` (วางข้อมูลใน RTC memory)
  include header ใน `src/` ของ domain ได้ เพราะมีหน้าที่ต่อ พัก และวาง part เหล่านั้น
- header ใน `src/` ที่ยังใช้ข้าม domain อยู่ในรายการ `offered` ของ `tests/domain_layout`
- header ของ vendor อยู่ใน adapter `.cpp` หรือ private header ข้างไฟล์ที่ใช้
- มีเฉพาะ composition root (`main.cpp` และไฟล์ที่ generate) ที่รู้ว่า product เลือก provider ใด
- `board/profiles/` include เฉพาะ `profile_types.h` และกันเอง
- `lib/LibAPRS_LoRa` ไม่ include header ของ application ยกเว้น header ที่ไม่พึ่ง domain ใด: `core/features.h`,
  `core/fsm.h`, `board/profile.h`, `radio/chips.h`, `radio/rx_info.h` ค่า setting รับเป็น
  `fw::radio::RadioSettings` (`radio_settings.h`) ที่ `src/radio/chip_settings.cpp` สร้างจาก `Configuration`
- `src/bus` ไม่รู้จักชื่อ feature (`tests/domain_layout` ตรวจอยู่)

## Peripheral หนึ่งชนิดต่อ product

product มีจอ PMU และนาฬิกาอย่างละไม่เกินหนึ่ง จึงเลือกตอน build ด้วยไฟล์ของชิ้นส่วนใน catalog และเรียกตรง

- จอ: `src/display/driver.h` บอกชนิด object และขนาด; `oled.cpp` กับ `st7735.cpp` สร้าง object และมีส่วนที่
  ต่างกัน หน้าจอกับ popup เรียกชื่อเดียวกัน (`panelDrawable()`, `flushDisplay()`, `wipePanel()`) และรู้เพียง
  ค่า layout เป็นค่าคงที่
- PMU: `board/axp2101.cpp` กับ `board/axp152.cpp` สร้าง object และตั้งค่าชิป ผู้เรียกถามความสามารถ
  (`pmuMeasuresBattery`, `checkPmu()`, `cutPmuRails()`, `enableSwitchedRails()`) ไม่ถามชื่อชิป
  `board/pmu.h` ที่มีชนิดของ XPowers ใช้เฉพาะใน adapter IP5306 มีเพียง boost output (`drivers/ip5306.cpp`)
- นาฬิกา: `fw::board::keepTime()` ว่างเมื่อบอร์ดไม่มีชิป
- ไฟ status: `LED_Status()` ของ `board/led.cpp` เป็น pixel หรือ LED ตามบอร์ด

## SDK guard อยู่ได้ที่ไหน

- header ที่แปลง flag เป็น `constexpr` ในตารางข้างบน และ `include/core/chip.h`
- compatibility ของชิปหรือ ESP-IDF เช่น `board/sleep_wake.h`, `board/adc_driver.cpp`, `board/tsens.cpp`
- private adapter ที่ library หรือ symbol ไม่มีบาง target เช่น `display/driver.h`, `commands/bt_port.h`
- build glue และ guard ทั้งไฟล์ที่ host test ต้องใช้

ลำดับเลือกยังตาม[กติกา `#if`](architecture_TH.md#เงื่อนไขของ-build-ใน-if) application policy,
ตาราง settings และ packet logic ไม่ใช้ `#if` ของ feature ห้ามเปลี่ยน `#if` เป็น stub ว่างหรือ
switch กลางแบบกลไก `tests/domain_layout` ยอมให้มีเงื่อนไขของ feature และบอร์ดเฉพาะชั้นที่ปรับให้เข้ากับ
hardware และ library ตามรายการ `may_ask` ของมัน รายการที่ไม่มีใครใช้แล้วต้องลบ

## Contract ที่มีอยู่แล้วและเก็บไว้

| Domain | Contract |
|---|---|
| บัสและ serial | `include/bus/i2c_device.h` (`I2cDevice`, lease), `bus/i2c.h`, `bus/uart.h` (`ExternalUart`, `ModbusLease`, `serialPort()`), `bus/serial_route.h` |
| Board | `board/power.h`, `board/adc.h`, `board/digital_input.h`, `board/bus_pins.h`, `board/profile.h`, `board/led.h`, `board/rtc.h`, `board/pmu_*.h` |
| Sensor | `include/sensors/quantity.h`, `sensors/snapshot.h`, `sensors/lifecycle.h`; ภายใน domain คือ `SensorCore`/`Ticket`, `Reading`, `src/sensors/family.h`, `src/sensors/driver.h` |
| ข้าม task | `include/rtos/latest.h` (`Latest<T>`), `core/snapshot.h`, `core/fsm.h`, `core/table.h` |
| Network | `network/aprs_is.h`, `network/mqtt.h`, `network/ntp.h`, `network/modem.h` (`modemUp()`, `ModemInfo`), `network/ppp_uart.h` (`modemClaim()`), `src/network/link.h`, `src/network/uplink_policy.h` |
| Storage, log | `include/storage/volume.h`, `storage/log_store.h`, `storage/log.h`, `storage/weather_log.h` |
| Display | `include/display/queue.h`, `display/runtime.h`, `display/present.h` |
| Bluetooth | `include/commands/bt.h` |
| วิทยุ | `lib/LibAPRS_LoRa/LibAPRSesp.h`, `include/radio/`, `src/radio/setup.h` |
| Position, weather | `include/position/`, `include/weather/` |
| Settings, web | `include/settings/schema.h`, `settings/groups.h`, `include/web/` |
