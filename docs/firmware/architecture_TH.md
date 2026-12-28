# โครงสร้างเฟิร์มแวร์ ESP32APRS LoRa

[English](architecture.md)

เอกสารนี้บอกว่าแต่ละงานอยู่ที่ใด ใครเป็นเจ้าของข้อมูล และกติกาที่ต้องรักษาเมื่อแก้โค้ด
เอกสารอื่นในโฟลเดอร์นี้ดูที่ [รายการเอกสาร](README_TH.md)

## ภาพรวม

### Task และการส่งข้อมูล

ข้อมูลข้าม task เป็นสำเนาเสมอ แต่ละคิวและ snapshot มีเจ้าของรายเดียว รูปแรกคือเส้นทางของ packet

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

รูปที่สองคือผู้ผลิตข้อมูลและผู้อ่าน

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

| Task | สร้างที่ | Priority | Core | มีเมื่อ |
|---|---|---|---|---|
| `taskAPRS` | `app/task_lifecycle.cpp` | 2 | 0 | ทุกเครื่อง |
| `taskAPRSPoll` | `app/task_lifecycle.cpp` | 3 | 0 | ทุกเครื่อง |
| `taskNetwork` | `app/task_lifecycle.cpp` | 0 (Xtensa), 1 (RISC-V) | 1 (Xtensa), 0 (RISC-V) | ทุกเครื่อง หยุดระหว่าง Mode B |
| `taskSensor` | `app/task_lifecycle.cpp` | 1 (Xtensa), 4 (RISC-V) | 1 (Xtensa), 0 (RISC-V) | ทุกเครื่อง |
| `taskGPS` | `gnss/task.cpp` | 5 | 0 | เปิด GNSS |
| `taskSerial` | `app/task_lifecycle.cpp` | 6 | 0 | เปิด external TNC |
| FIFO worker | `radio_init.cpp` ของ library | 5 | 0 | SX127x ที่ใช้ FIFO mode |
| `web_job` | `web/job.cpp` | 5 | ไม่กำหนด | ระหว่างงานเว็บที่นาน เช่น format |
| `loop()` | Arduino core | ตาม Arduino core | ตาม Arduino core | ทุกเครื่อง |

ขนาด stack และที่มาของตัวเลขอยู่ใน `include/main.h`

### ชั้นของโค้ด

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

ทิศทางการพึ่งพาที่ห้ามย้อนอยู่ใน [product line](product-line_TH.md) และ `tests/domain_layout` ตรวจทุกครั้ง

## จุดเริ่มอ่าน

การเลือก feature และ driver ต่อ product ดู [product line](product-line_TH.md)

`src/main.cpp` เป็นจุดประกอบระบบ เริ่มอ่านจาก `setup()` เมื่อตรวจ startup และ
`loop()` เมื่อตรวจงานตามเวลา ไฟล์นี้มีเพียงสองฟังก์ชันนั้น global object อยู่กับโมดูลเจ้าของ
ส่วนตัวแปรใน RTC memory รวมอยู่ใน `src/board/retained.cpp` ไฟล์เดียว เพื่อให้ลำดับใน memory
ไม่ขึ้นกับการแบ่งไฟล์

ตารางนี้ใช้ path จาก `src/` ส่วน API ที่ใช้ข้าม domain อยู่ใน `include/`
header ภายในโมดูลอยู่ข้างไฟล์ที่ใช้

| งาน | จุดเริ่มอ่าน | สิ่งที่ต้องรักษา |
|---|---|---|
| พลังงานและบอร์ด | `board/boot.cpp`, `board/i2c.cpp`, `board/battery.cpp`, `board/power.cpp`, `board/pmu_rails.cpp`, `board/axp2101.cpp`, `board/axp152.cpp`, `board/pmu_bus.cpp`, `board/pmu_state.cpp`, `board/battery_state.cpp`, `board/battery_voltage.cpp`, `board/led.cpp`, `drivers/ip5306.cpp`, `drivers/pcf85063.cpp` | แยกการอ่านแบตเตอรี่และการควบคุมไฟจากนโยบายพักระบบ คง GPIO และลำดับเปิดรางไฟตามรุ่น |
| Storage | `storage/log.cpp`, `storage/log_store.cpp`, `storage/log_ring.cpp`, `storage/log_format.cpp`, `storage/internal_volume.cpp`, `storage/card_volume.cpp`, `storage/sd.cpp`, `config/boot.cpp` | log อยู่ใน RAM และหายเมื่อ reboot, deep sleep หรือไฟดับ เขียน flash เฉพาะเมื่อเปิด `LOG_FLASH` ดู[บันทึก log ใน RAM](log_TH.md) เริ่ม SD และตรวจการเสียบถอดในส่วน storage ส่วนการโหลด settings ใช้ LittleFS ระหว่าง boot |
| งานตามรอบ | `app/maintenance.cpp`, `app/input.cpp`, `app/encoder.cpp`, `app/statistics.cpp`, `display/runtime.cpp` | เริ่มจาก `loop()` คงจุดรับงานบันทึกก่อนและหลังงานที่อาจต้องรอ |
| อายุของ task และการเริ่มใหม่ | `app/task_lifecycle.cpp`, `app/power_fsm.h`, `app/power_lifecycle.cpp`, `app/power_activity.cpp`, `app/restart.cpp`, `app/diag.cpp` | การเริ่ม network และ sensor หลังตื่นใช้พารามิเตอร์ชุดเดียวกับตอน boot ตรวจการคืนสิทธิ์เมื่อเข้า sleep ไม่ได้ restart ที่ตั้งใจทุกทางใช้ `systemRestart()` ซึ่งรอเฟรมบนอากาศและพักวิทยุก่อน ไม่เกิน 10 วินาที เฟรม LoRa ที่ยาวกว่านั้นจะถูกตัด เช่น 255 ไบต์ที่ SF12, 125 kHz, CR 4/8 ซึ่งใช้ 14 วินาที |
| บัญชีหน่วยความจำ | `app/memory_ledger.cpp`, `app/system_stacks.cpp`, `web/api_memory.cpp` | memory_ledger.cpp เป็นเจ้าของตารางขนาดคงที่ว่าใครจอง RAM เท่าไร เจ้าของแต่ละรายแจ้งขนาดที่รู้จริงตรงจุดที่จอง โดยไม่ใช้ heap และไม่ log ส่วนที่ไม่มีใครแจ้งแสดงเป็น unknown ผู้อ่านได้สำเนา เฉพาะรอบ maintenance เท่านั้นที่วัด stack ของ task ระบบ |
| Serial และ Bluetooth | `commands/serial.cpp`, `commands/bt.cpp`, `commands/text.cpp`, `commands/setting_commands.cpp`, `commands/radio_commands.cpp`, `commands/log_commands.cpp` | parser ของ KISS ในแต่ละ stream อยู่แยกกัน ตัวจัดการ AT กลางอยู่ใน `commands/at_command.cpp` ส่วนคำสั่งที่อ่านหรือแก้ค่าตั้งหนึ่งค่าอยู่ในตารางเดียวใน `commands/setting_commands.cpp` |
| GNSS | `gnss/task.cpp`, `gnss/quality.cpp`, `gnss/clock.cpp`, `gnss/parser.h` | taskGPS เป็นเจ้าของ TinyGPS++ เพียงรายเดียว (`gps` ประกาศใน `gnss/parser.h` และนิยามใน `gnss/task.cpp`) ตรวจการเลือก UART, การเริ่ม TCP และ NMEA ภายใน task นี้ ส่วนการส่งไปหน้าเว็บดู `web/live.cpp` |
| ตำแหน่งที่เผยแพร่ | `include/position/data.h`, `include/position/gnss.h`, `include/position/ui.h`, `position/ui.cpp`, `aprs/position_read.h` | `gnss/quality.cpp` เผยแพร่ `PositionData` พร้อม `locationSeq`, validity bits และอายุ fix 10 s ผู้อ่านใช้ `copyLatest` หรือ `capturePosition` (รอไม่เกินสอง tick) ถือ `LocationCursor` ของตนเอง และแสดง `--` เมื่อ Busy ค่า SAT/HDOP ใช้ได้เมื่อ `qualityValid` และ speed/course เมื่อ `motionValid` เท่านั้น (`captureFixQuality` คืน Empty เมื่อไม่มี reading) |
| Settings | `config/defaults.cpp`, `config/board_defaults.cpp`, `config/persistence.cpp`, `config/save_slot.h`, `config/file.cpp`, `config/json_fields.cpp`, `config/groups.cpp`, `config/normalize.cpp`, `config/serial_settings.cpp`, `config/pin_uses.cpp` | ผู้แก้ไขข้อมูลทำ snapshot ระหว่างถือ `Edit` แล้วปล่อย lock ให้ loop เขียน Flash ตรวจลำดับหยุดรับงานใน `Pause` ตารางใน `json_fields.cpp` บอก key, member และค่าเมื่อไฟล์ไม่มี key นั้น ใช้ทั้งตอนอ่านและบันทึก ห้ามเปลี่ยนชื่อ key ไฟล์รุ่นเก่าแปลงที่ `convertOldFile()` ตรวจกับไฟล์ตัวอย่างใน `tests/config` ส่วน `config/groups.cpp` บอกว่ากลุ่มของ settings แต่ละกลุ่มอยู่ที่ใดใน `Configuration` และ `checkSettings()` รายงานค่าที่หน้าเว็บจะไม่รับ โดยไม่แก้ค่า |
| กฎของ settings | `include/settings/schema.h`, `include/settings/groups.h`, `settings/schema.cpp` และหนึ่งไฟล์ต่อกลุ่มใน `settings/` เช่น `radio.cpp`, `tracker.cpp`, `digi.cpp`, `hardware.cpp` | ตารางเดียวบอกชนิด ช่วง และตัวเลือกของแต่ละค่า ไม่มี I/O และ lock ขีดจำกัดของชิปต้องตรงกับ RadioLib ซึ่ง `tests/radio_limits` ตรวจกับโค้ดจริงของ library |
| Web | `web/webservice.cpp`, `web/config_files.cpp`, `web/realtime.h`, `web/assets.cpp`, `web/api.cpp`, `web/api_settings.cpp`, `web/api_files.cpp`, `web/api_messages.cpp`, `web/api_about.cpp`, `web/api_dashboard.cpp`, `web/api_stations.cpp`, `web/api_device.cpp`, `web/login.cpp`, `web/job.cpp`, `web/live.cpp`, `web/log_page.cpp`, `web/api_log.cpp`, `web/request_guard.cpp`, `web/firmware_upload.cpp`, `web/firmware_online.cpp` | แยกการเขียนไฟล์ผ่านหน้า storage จากการบันทึก JSON ใช้สำเนาที่มีอายุเพียงพอสำหรับการตอบกลับแบบ async แก้ CSS และ JavaScript ใน `web/` ที่ root แล้ว `tools/web_assets.py` จะบีบอัดเข้า Flash ทุกครั้งที่ build ห้ามแก้ header ที่สร้างในโฟลเดอร์ build ดู[กติกาหน้าเว็บ](#กติกาหน้าเว็บ) |
| วิทยุ | `radio/poll.cpp`, `radio/setup.cpp`, `radio/chip_settings.cpp`, `radio/hooks.cpp`, `radio/power.cpp` และ `lib/LibAPRS_LoRa/` ที่ root | งาน poll เรียก radio driver และ AX.25 ใน library ดู[ผังไฟล์ สถานะ และการลองใหม่](#วิทยุ-rf1-และ-rf2) ตรวจ timing ของแต่ละโหมดกับ hardware ที่ตรงรุ่น |
| APRS รับและส่ง | `aprs/task.cpp`, `aprs/rx.cpp`, `aprs/tx.cpp` | คิวรับถือ frame และ RF metadata ชุดเดียวกัน คิวส่งคัดลอกข้อความ คิวรับกำหนดความลึกใน `aprs/rx.cpp` และคิวส่งกำหนดขนาดใน `include/aprs/tx.h` |
| ถอด packet และเก็บประวัติ | `aprs/packet.cpp`, `aprs/packet_type.cpp`, `aprs/parse_aprs.cpp`, `aprs/parse_{packet,position,mice,nmea,weather,telemetry,comment}.cpp`, `aprs/history.cpp`, `aprs/telemetry_owner.cpp` | ใช้ buffer ของผู้เรียกทำ TNC2 parser รับเฉพาะ packet และเขียนผลลง `pbuf_t` ของผู้เรียก อายุ pointer ระบุใน `include/pbuf.h` แต่ละ task ที่เพิ่มประวัติถือ `HistoryWorkspace` ของตัวเอง การอ่านแถวและค่า telemetry ใช้ mutex เดียวกัน แยกจาก lock ของ messaging |
| สร้างรายงาน | `aprs/line.cpp`, `aprs/station.cpp`, `aprs/path.cpp`, `aprs/position_text.cpp`, `aprs/position.cpp`, `aprs/status.cpp`, `aprs/beacon.cpp`, `aprs/encoding.cpp`, `aprs/weather_report.cpp`, `aprs/telemetry.cpp`, `aprs/telemetry_frame.cpp` | ผู้ส่งถือ buffer และส่งความจุเข้าไป `LineWriter` คืนความยาวศูนย์เมื่อไม่พอดี `position_text.cpp` ไม่อ่าน config ส่วน `position.cpp` เลือกค่าและ `task.cpp` ส่งเข้าคิว |
| iGate และข้อความ | `aprs/igate.cpp`, `aprs/igate_uplink.cpp`, `aprs/downlink.cpp`, `aprs/downlink_rules.cpp`, `aprs/digirepeater.cpp`, `messaging/message.cpp`, `messaging/message_text.cpp`, `messaging/message_cipher.cpp`, `messaging/history.cpp` | `igate_uplink.cpp`, `downlink_rules.cpp` และ `message_text.cpp` ถือกฎและรูปข้อความแบบ Sans-I/O `downlink.cpp` ถือรายชื่อสถานีที่ได้ยินทางวิทยุและบรรทัดที่เพิ่งส่งจาก APRS-IS ออก RF ซึ่งว่างหลังเริ่มเครื่องใหม่ ส่วน config, คิว และ ACK/retry อยู่ใน `igate.cpp` กับ `message.cpp` |
| คำสั่ง AT ที่ลงลายเซ็น | `messaging/lms.cpp`, `messaging/signed_*.cpp`, `messaging/plain_commands.cpp`, `messaging/batch_sender.cpp`, `web/api_commands.cpp` | แกนแบบ Sans-I/O เชื่อมกับเครื่องใน `messaging/signed_at.cpp` ปิดเป็นค่าเริ่มต้น และเปิดได้จากหน้าเว็บเท่านั้น ดู[รูปแบบและข้อจำกัด](signed-at_TH.md) |
| Network | `network/wifi.cpp`, `network/events.cpp`, `network/link.cpp`, `network/mqtt.cpp`, `network/ppp.cpp`, `network/ppp_link.cpp`, `network/ppp_fsm.h`, `network/vpn_fsm.h`, `network/name_servers.cpp`, `network/ntp.cpp`, `network/wireguard_vpn.cpp`, `network/syslog.cpp`, `network/syslog_format.cpp`, `app/log_lines.cpp`, `app/log_buffer.h` | `taskNetwork` อยู่ใน wifi.cpp ส่วน events.cpp บันทึกคำขอจาก event task ให้ `taskNetwork` ทำ เจ้าของ APRS-IS session อยู่ใน link.cpp และเจ้าของ MQTT client อยู่ใน mqtt.cpp domain อื่นใช้ `include/network/aprs_is.h`, `include/network/mqtt.h` และ `include/network/modem.h` (สถานะ modem โดยไม่มี type ของ vendor; `PPP.h` อยู่ใน `ppp.cpp` กับ `ppp_link.cpp` เท่านั้น) กฎ health ของ uplink อยู่ใน `network/uplink_policy.h` แบบ Sans-I/O เมื่อมี feature `syslog` ทุก task ใส่บรรทัด log ลงในประวัติของ `app/log_buffer.h` ผ่าน `app/log_lines.cpp` (เป็น static ไม่ใช้ heap แต่ละบรรทัดมีหมายเลข บรรทัดใหม่แทนที่บรรทัดเก่าสุด และบรรทัดสำคัญจำนวนหนึ่งเก็บไว้นานกว่า) ผู้อ่านได้สำเนาและถือ cursor ของตัวเอง ได้แก่ตัวส่งใน `taskNetwork` ซึ่งเป็นเจ้าของ UDP socket แต่ผู้เดียว และ `web/api_log.cpp` สำหรับหน้า Logging โค้ดในเส้นทางนี้ห้าม log |
| ขาและบัสร่วม | `board/bus_pins.cpp`, `bus/i2c.cpp`, `bus/i2c_lifecycle.cpp`, `bus/i2c_device.cpp`, `bus/uart.cpp`, `bus/uart_policy.cpp`, `board/i2c_recovery.cpp`, `board/adc.cpp`, `board/digital_input.cpp`, `board/gpio_isr.cpp` | แยกค่าที่ต้องการจากสิทธิ์ที่ได้จริง ผู้ใช้ต้องคืน lease ก่อนส่ง ACK พักงาน ดู[กติกาของบัส](bus-sensor_TH.md) |
| Sensor worker | `sensors/worker.cpp`, `sensors/lifecycle.cpp`, `sensors/core.cpp`, `sensors/rows.cpp`, `sensors/row_table.h` | worker ถือ settings snapshot และออก ticket ทีละใบ core รับเวลาและผลเป็นข้อมูล ตรวจ generation ก่อนแก้แถว แถว `sen[]` ประกาศเฉพาะใน `sensors/row_table.h` สำหรับ domain sensor และ host test ของ domain นี้ |
| หน่วยของ sensor | `include/sensors/quantity.h` | ตารางเดียวของชื่อ หน่วย และจำนวนทศนิยมตามชนิดของแถว หน้าเว็บอ่านผ่าน `/api/v1/sensor_types` |
| Sensor snapshot | `include/sensors/snapshot.h`, `sensors/snapshot.cpp`, `sensors/monitor.cpp`, `sensors/publication.h` | เจ้าของแถวเผยแพร่ `SensorSnapshot` ผ่าน `Latest<T>` ผู้อ่านนอก domain ใช้ `copyCurrent` เมื่อส่งออก ลง log หรือแสดงบนจอ และ `copyLatest` สำหรับหน้าเว็บ กับ `inputsVersion` ที่จับพร้อม settings แล้วปล่อย guard ก่อนคัดลอก |
| Sensor dispatch | `sensors/sensor.cpp`, `sensors/binding.cpp` | เลือกแหล่งอ่าน ใช้ ticket ที่ worker ออกให้ ส่งค่าหรือผลล้มเหลวให้ core และเก็บแถวที่เผยแพร่ |
| I2C และ Modbus | `sensors/i2c/`, `sensors/modbus/`, `sensors/modbus.cpp` | [Driver ตามรุ่น](bus-sensor_TH.md#แบ่ง-driver-ตามชื่อ-sensor-หรือรุ่น) เป็นเจ้าของคำสั่งและ register map ของตัวเอง ใช้สิทธิ์จาก owner ของบัส |
| Sensor ในเครื่อง | `sensors/battery.cpp`, `cpu_temperature.cpp`, `gnss.cpp`, `logic.cpp`, `pulse.cpp`, `pulse_plan.cpp` และ `board/tsens.cpp` | อ่านแบตเตอรี่ อุณหภูมิชิป ดาวเทียม ขาดิจิทัล และตัวนับ pulse แยกตามแหล่งข้อมูล |
| ADC และพัดลม | `sensors/adc.cpp`, `ntc.cpp`, `fan.cpp` | รวมการอ่านขา ใช้ ADC owner ร่วมกับแบตเตอรี่และพัดลม ใช้สมการ NTC เดียวกัน |
| สภาพอากาศ | `weather/adapter.cpp`, `weather/fields.cpp`, `weather/rain.cpp`, `weather/aprs.cpp`, `weather/json.cpp`, `include/weather/report.h`, `aprs/weather_report.cpp` | taskAPRS เป็นเจ้าของรอบ WX, ประวัติและ `ReportFrame` เลื่อนประวัติครั้งเดียวต่อรอบแล้ว render APRS, MQTT และ log จาก frame เดียว ดู[ขอบเขต](weather_TH.md) และ[การส่งข้อมูลข้าม task](weather-data-flow_TH.md) |
| Display | `display/panel_state.cpp`, `display/runtime.cpp`, `display/boot.cpp`, `display/queue.cpp`, `display/popup.cpp`, `popup_view.cpp`, `popup_layout.h`, `display/compass.cpp`, `display/screens/` | `panel_state.cpp` ตัดสินว่าจอแสดงอะไรและถึงเมื่อใด (Dark, Page, Popup, Parked บน `core/fsm.h` แบบ Sans-I/O) เฉพาะ loopTask เรียกผ่าน `runtime.cpp` task อื่นทำได้แค่ใส่คิว คิวเป็นเจ้าของสำเนา popup จัดข้อความใน `popup_view.cpp` แบบ Sans-I/O เก็บตำแหน่งของแต่ละจอใน `popup_layout.h` และวาดใน `popup.cpp` แต่ละหน้าคอมไพล์แยกกัน ใช้ font และ bitmap ร่วมจาก `display/fonts.cpp` และ `display/icons.cpp` |

บน 1W Fan FSM อยู่ใน `src/sensors/fan_fsm.h`
ใช้ helper กลางของโครงการ `fan.cpp` เป็น adapter ที่อ่าน NTC และสั่ง PWM
โดย sensor worker ถือสิทธิ์ขณะทำงานและ loop สั่งหยุดหลังได้รับการยืนยันการพัก
สถานะพัดลมเป็นอิสระจากการอนุญาตใช้ PA และ TX

### สามเส้นทางที่ควรตามเมื่อเปลี่ยนโค้ด

1. **เริ่มระบบ** ตาม `setup()` จากการจองคิวรับและทรัพยากร I2C ไปที่
   `allocatePacketStorage()` ใน `app/packet_storage.cpp` แล้วจึงเริ่ม hardware และโหลด config
   การตั้งค่า AP ชั่วคราวขึ้นกับเหตุผลที่ reset จากนั้นเริ่ม bus, power, จอ และ UART ตามรุ่น
   ตั้ง ADC owner หลังอนุมัติ UART และก่อนเตรียม Modbus
   ก่อนถึง `startBootTasks()` และ `initMaintenanceTimers()`
2. **รับ packet** ทั้ง callback จากวิทยุและจาก KISS นำข้อมูลเข้าคิวเดียวกัน
   `taskAPRS` รับข้อมูลของตัวเองแล้วจึงสร้าง TNC2 ประวัติและจอรับสำเนาที่แยกอายุจาก buffer ของ task
   จำแนกจาก information field ที่ขยายคำขอเสร็จแล้วเพียงครั้งเดียว ใช้ flag ร่วมในรอบรับ
   เก็บเส้นทางภายนอกไว้สำหรับการส่งต่อ ส่วนเจ้าของ telemetry ให้อ่านจาก TNC2 ต้นฉบับ
   ก่อน parser เปลี่ยนสำเนาของตัวเอง
   ดัชนีเดิมของแถวเป็นเพียงตำแหน่งที่ควรตรวจเป็นอันดับแรก ภายใต้ mutex ต้องตรวจชนิด
   ชื่อและ callsign รวม SSID ก่อนอัปเดต
   เมื่อส่งผ่าน iGate ให้ตาม policy ที่ `aprs/igate.cpp` แล้วตรวจการเขียนผ่าน `network/link.cpp`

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

3. **บันทึกและพักระบบ** ตัวแก้ไขส่ง snapshot ก่อนรอผล `loop()` เรียก
   `fw::settings::service()` ตั้งแต่ต้นรอบและระหว่างงานที่อาจต้องรอ
   `servicePowerLifecycle()` อยู่ท้ายรอบเพื่อให้การยกเลิก Mode B/C จบการทำงานในรอบนั้น
   ก่อนเริ่มรอบใหม่ ตรวจเหตุการณ์และเวลาที่รอใน `tests/config_save/` และ `tests/sensor_lifecycle/`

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

### ลำดับที่ setup() ต้องคงไว้

แต่ละแถวบอกว่าการเรียกทางซ้ายต้องมาก่อนการเรียกทางขวาใน `setup()` ของ `src/main.cpp`
`tests/boot_order/run.sh` อ่านตารางนี้เทียบกับลำดับจริง เมื่อเพิ่มการเรียกที่ต้องรอของอื่น
ให้เพิ่มชื่อในแถว อุปกรณ์เสริมที่เริ่มไม่สำเร็จเขียน log แล้ว `setup()` ทำต่อ
ส่วน AXP2101 ที่ไม่ตอบ บอร์ดที่พึ่ง chip นี้วนรอต่อไปตามเดิม

| ต้องมาก่อน | ผู้ใช้ | เหตุผล |
| --- | --- | --- |
| `initializeI2cOwners` | `initEarlyHardware`, `initPrimaryI2c` | บัสต้องมีเจ้าของก่อนมีใครขออนุมัติ |
| `initEarlyHardware`, `initPowerAfterSettings` | `initPrimaryI2c`, `PowerOn` | ตั้ง PMU และอนุมัติบัสของ PMU ก่อนเปิดไฟอุปกรณ์ |
| `loadBootConfiguration` | `initPowerAfterSettings`, `initPrimaryI2c`, `PowerOn`, `startStorage`, `initSecondaryI2c`, `initBootDisplay`, `publishSerialSettings`, `initModbus`, `startEncoder`, `startBootTasks` | ค่าตั้งต้องพร้อมก่อนผู้ใช้ค่า |
| `initPrimaryI2c` | `restoreClock`, `initBootDisplay`, `initializeAdc`, `startBootTasks` | อนุมัติบัสก่อนใช้อุปกรณ์บนบัส และจดขาที่ ADC ต้องเว้นก่อน |
| `PowerOn` | `startStorage`, `restoreClock`, `initBootDisplay`, `initModbus`, `sendGnssBootCommand`, `startBootTasks` | ไฟมาก่อนการ์ด นาฬิกา จอ sensor GNSS และวิทยุ |
| `initSecondaryI2c` | `startBootTasks` | อนุมัติบัสที่สองก่อน sensor |
| `checkFactoryResetButton` | `publishSerialSettings`, `startBootTasks` | การคืนค่าโรงงานแก้ config ก่อนมีผู้อ่าน |
| `publishSerialSettings` | `initUarts` | UART ใช้สำเนาค่าที่เผยแพร่แล้ว |
| `initUarts` | `initModbus`, `sendGnssBootCommand`, `startBootTasks` | port ต้องมีเจ้าของก่อนรับส่ง |
| `initRxQueue`, `allocatePacketStorage`, `countLostInSleep` | `startBootTasks` | task ใช้คิวและตารางตั้งแต่รอบแรก |
| `initializeAdc`, `initializeDigitalInputs`, `initializeTsens`, `initializeSnapshots`, `initializePositions`, `initModbus` | `startBootTasks` | task อ่านและเผยแพร่ผ่านเจ้าของเหล่านี้ |
| `startEncoder`, `installGpioIsrService` | `startBootTasks` | core ที่รับ GPIO interrupt ต้องกำหนดก่อน task ผูก handler |

### จอและทรัพยากรที่ใช้ร่วมกัน

| หน้าจอ | ไฟล์ใน `src/display/screens/` |
|---|---|
| พิกัดและทิศทาง | `gps.cpp` |
| จำนวนและลำดับสถานี | `packet_count.cpp`, `last_heard.cpp` |
| ระบบและสถิติ | `system.cpp`, `statistics.cpp` |
| Wi-Fi และวิทยุ | `wifi.cpp`, `radio.cpp` |
| รายการ sensor | `sensors.cpp` |

`src/display/driver.h` ให้ชนิดของจอที่ใช้ตาม product ส่วน `oled.cpp` หรือ `st7735.cpp`
สร้าง instance หลีกเลี่ยงการ include ไฟล์ font ที่นิยามทั้ง bitmap ในหลายหน่วย
ให้แต่ละหน้าใช้ declaration จาก `src/display/fonts.h`
เมื่อเพิ่มหน้าจอ ตรวจทั้งกรณีเปิด OLED, ST7735 และปิดจอ

## หลักตัดสินใจ

1. รักษาพฤติกรรม protocol, deadline ของวิทยุและ DSP, ความสอดคล้องของข้อมูล และอายุ resource
2. ในตัวเลือกที่ผ่านข้อแรก ให้เลือกโครงสร้างที่อธิบายเจ้าของข้อมูลได้ ทดสอบกฎของ domain
   แยกจาก I/O ได้ และแก้กฎแต่ละเรื่องเพียงจุดเดียว หลีกเลี่ยงการเพิ่มชั้นที่ไม่มีหน้าที่ชัดเจน
3. เพิ่ม static RAM, heap และ stack ตามความจำเป็นได้เมื่ออยู่ในงบและอธิบายประโยชน์ได้
   เช่น ให้ task ถือ workspace ของตนเอง รักษา snapshot จนส่งเสร็จ หรือเผื่อ stack ให้เส้นทางลึก
   หลีกเลี่ยงการรวม buffer ที่อายุทับกัน การซ่อน state ใน global หรือการคัดลอก logic เพื่อประหยัดไม่กี่ไบต์
   แยก stack frame ออกจาก stack ที่จองต่อ task และแยก heap ที่ถือค้างจาก peak ชั่วคราว
   คิดต้นทุนเมื่อใช้งานพร้อมกันสูงสุด รวมจำนวน task, slot, connection และสำเนาที่มีชีวิตพร้อมกัน
   ตัวอย่างเช่น เพิ่ม 128 ไบต์ต่อแถวในตาราง 30 แถวจะใช้เพิ่ม 3,840 ไบต์เมื่อจองครบทุกแถว
   เมื่อใช้เพิ่มก้าวกระโดด โตตามโหลด หรือเหลือพื้นที่น้อย ให้เปรียบเทียบทางเลือก วัด watermark,
   peak และ largest free block บนบอร์ดที่จำกัดที่สุด รวมทั้งตรวจการใช้งานซ้ำก่อนรับการเปลี่ยนแปลง
   ต้องกำหนดขอบเขตการใช้และพฤติกรรมเมื่อพื้นที่เต็ม ห้ามปล่อยให้หน่วยความจำโตไม่สิ้นสุด
4. ใช้ผลวัดเพื่อแก้จุดช้าที่มีผลจริง คงขอบเขตโมดูลที่ทำให้โค้ดดูแลง่ายเมื่อยังอยู่ในงบรวม
   ตรวจจำนวน call และ branch ตามความถี่ที่ทำงานจริง สำหรับ AT, Web และ startup ให้วัดเวลาตอบ
   และผลกระทบต่อการรับส่งพร้อมกัน

ตัวอย่าง AT ใช้ parser เดียวแยกชื่อและรูปแบบคำสั่ง ส่งผลให้ตัวจัดการของแต่ละ domain
อ่านหรือเปลี่ยนค่าที่ได้รับเป็น reference การตอบผ่าน UART, Bluetooth, MQTT หรือ APRS
เป็นหน้าที่ของ adapter รักษาอายุของ input ที่ยืมมาและคัดลอกเฉพาะข้อมูลที่ต้องข้าม task

## งบเวลาประมวลผลทั้งระบบ

ยอมให้ CPU usage ของงานที่เทียบกันได้เพิ่ม **ไม่เกิน 5 จุดสะสม** เพื่อให้โค้ดอ่านง่าย
เช่นจาก 1.1% ของหนึ่งคอร์เป็นไม่เกิน 6.1% ไม่ใช่ 5% ของเวลาเดิม CPU ที่ยังว่างเหลือถือว่าใช้ได้
ไม่ตัดการตรวจที่จำเป็นออกเพื่อลดงานเบื้องหลังที่อยู่ในงบ
ผลต่าง **1% ต่อ routine** เป็นสัญญาณให้ตรวจสาเหตุและสัดส่วน
ยอมรับ routine ที่เกิน 1% ได้เมื่อผลรวมอยู่ในงบและผ่านข้อกำหนด real-time ทั้งหมด
เกณฑ์นี้ใช้กับเวลาเท่านั้น ประเมิน RAM, stack, heap และ Flash ตามทรัพยากรที่เหลือจริงของแต่ละบอร์ด

1. วัดเทียบ commit ก่อนเริ่มงานชุดนั้นเพื่อดูผลสะสมของทั้งสาย ใช้ commit ก่อนหน้าเมื่อหาสาเหตุเฉพาะจุด
   เก็บผลต่างฐานแยกกัน งบ 5 จุดไม่เริ่มใหม่เมื่อเปลี่ยน commit หรือ domain
2. กำหนด workload ล่วงหน้า ระบุรุ่นบอร์ด ความถี่ CPU, toolchain, flags, อัตราและสัดส่วนเฟรม
   ขนาดข้อมูล จำนวนงานสำเร็จ และงานพร้อมกัน เช่น รับ RF สลับ Serial, iGate ใน LAN,
   sensor และจอ รวมช่วง burst แยกตามชุดการใช้งาน วัดซ้ำหลัง warm-up สลับลำดับฐานกับรุ่นใหม่
3. ให้ `T` เป็นเวลาที่ CPU ใช้ทำ workload เดียวกันรวมทุกคอร์ นับเวลา task และ ISR แต่ละครั้งเพียงครั้งเดียว
   แยก idle, sleep และเวลารอ I/O ออก รายงานต่อคอร์ควบคู่กับเวลาตั้งแต่รับจนส่งงานต่อสำเร็จ
   ตัดสินด้วย `100 * (T_new - T_base) / T_window` เป็นจุดของหนึ่งคอร์ รายงาน
   `100 * (T_new - T_base) / T_base` เป็นข้อมูลประกอบ
   หากอัตรางานเสร็จต่างกันให้ตรวจ throughput และ drop ก่อน
   อย่าให้การทำงานไม่ครบหรือการข้ามข้อมูลที่เคยเกิดจาก bug ทำให้ตัวเลขดูดีขึ้น
4. เมื่อต้องประมาณจากหลายส่วน ใช้ `sum(count_i * exclusive_time_i)` ของงานที่ไม่ซ้อนกัน
   เช่น routine ที่ใช้เวลา 2% ของฐานและช้าลง 20% เพิ่มเวลารวมประมาณ 0.4% ถ้าส่วนอื่นคงเดิม
   ห้ามบวกเปอร์เซ็นต์ราย routine หรือนับเวลาของ callee ซ้ำกับ caller แสดงสมมติฐานเป็น INFERRED
   หากฐานทำงานไม่ครบหรือยังไม่มีการวัดรวมบนบอร์ด ให้ระบุส่วนที่ยังเทียบไม่ได้
5. ทวน p50/p95/p99, worst case, queue depth, drop และ deadline ของ ISR, DSP, UART และวิทยุแยกกัน
   แม้ผลรวมผ่านก็ต้องแก้หากพลาด deadline หรือข้อมูลผิด เมื่อผลแกว่งใกล้ 5 จุดให้ทดสอบเพิ่มก่อนสรุป

## กติกา FSM

ดู[โครงสร้าง bus และ sensor](bus-sensor_TH.md) สำหรับผู้ถือ physical bus,
ขอบเขตของ SensorCore และการส่งมอบผลจาก adapter

ใช้ helper กลางที่ `include/core/fsm.h` สำหรับ FSM ที่ต้องใช้กลไกเดียวกัน
เจ้าของแต่ละ domain กำหนด `enum class` ของ state, event และเหตุผล ใช้ `switch` สำหรับกฎ
เก็บ instance ตามอายุงาน เช่น คนละ instance ต่อ stream แยกส่วนกลางออกจาก Arduino,
GPIO, clock, scheduler และการจัดข้อความ

| ขั้น | สัญญา |
|---|---|
| รับ event | owner ส่งเวลาแบบ unsigned และข้อเท็จจริงที่เกี่ยวข้องเข้ามา กำหนดผู้เขียน state เพียงรายเดียว |
| ตรวจ guard | ระบุผลเปลี่ยนสถานะ คงเดิม ปฏิเสธ เลื่อน หรือลองใหม่ พร้อมเหตุผลตามข้อมูลที่สังเกตได้ หากเกี่ยวกับสิทธิ์ผู้ใช้ ให้ adapter ตรวจสิทธิ์ก่อนส่ง event |
| เปลี่ยน state | เรียก `onExit` ขณะยังเป็น state เดิม บันทึก state ใหม่กับเวลาเริ่ม แล้วเรียก `onEntry` เฉพาะเมื่อเปลี่ยนจริง เลือกเว้น hook ที่ไม่มีงานได้ |
| ทำ I/O | coordinator ตรวจและขอสิทธิ์ resource จริง ทำงานนอก hook แล้วส่งผลเป็น event ให้กฎตัดสินต่อ งานที่ยังไม่สำเร็จต้องมีทาง retry หรือยกเลิก |
| ตรวจสถานะ | อ่าน snapshot เป็นสำเนา ประกอบด้วย state, event ล่าสุด เหตุผล เวลาเริ่ม state และจำนวน retry ให้เจ้าของจัดการ synchronization ก่อนส่งสำเนาข้าม task จัดข้อความหลังออกจาก lock |

ตัวอย่างการคืนระบบ เมื่อเปิดไฟสำเร็จแต่สร้าง worker ไม่ครบ ให้เข้า `Starting` แล้วลองเฉพาะงานที่ขาด
ใช้ `Awake` เมื่อยืนยันพร้อมครบจริง การวนรอหรือรับคำขอซ้ำไม่ควรเรียก entry hook ซ้ำ
ปฏิเสธการ dispatch ซ้อนระหว่างประมวลผล event เดียวกัน ให้ส่ง event ถัดไปหลังคืน control
การป้องกันเรียกซ้อนใน helper ไม่ให้สิทธิ์เรียกพร้อมกันจากหลาย task

FSM ของพลังงานใน `src/app/power_fsm.h` เป็นตัวอย่างนี้ Mode C และการปิดเครื่องไม่อยู่ในรูป
เพราะ deep sleep ไม่กลับมาทำงานต่อ เครื่องเริ่มใหม่จาก `setup()`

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

ทดสอบกฎแบบ Sans-I/O ด้วยเวลาจำลอง ตรวจ hook order, timeout ข้ามรอบ, retry,
event มาถึงช้าและการยกเลิกซ้อนกับ ACK คง atomic handoff ของ ISR และ parser ที่มี state
ต่อ byte เมื่อย้ายแล้วไม่ได้ประโยชน์ชัดเจน หลีกเลี่ยง task กลางและคิวซ้ำกับ FreeRTOS ที่มีอยู่

### โมเด็ม (PPP) และ VPN tunnel

สถานะทั้งสองอยู่ใน `network/ppp_fsm.h` และ `network/vpn_fsm.h` มี `taskNetwork` เท่านั้นที่ dispatch ส่วน event task
บันทึกเพียงข้อเท็จจริง คือ link มาหรือหลุด และรอได้นานเท่าไรก่อนลองครั้งต่อไป

**เรียก `PPP.end()` ได้เฉพาะใน `Stopping` หลัง release แล้วเท่านั้น** ลำดับตายตัวคือ `modemUp()` เป็น false ก่อน
จากนั้น VPN ปล่อย netif ของโมเด็มภายใต้ lwIP core lock (`vpnReleaseModem()`) แล้วจึงปิด driver เข้า `Starting`
ได้จากทางนี้ทางเดียว การเริ่มที่ล้มเหลวก็ปิดลงด้วยทางเดียวกัน `modemUp()` อ่าน atomic จึงเรียกได้จากทุก task ส่วน
`PPP.connected()`, `linkUp()` และ `cmd()` เป็นของ `taskNetwork` เพราะ `PPP.end()` ลบสิ่งที่ฟังก์ชันเหล่านี้อ่าน
ข้อยกเว้นเดียวอยู่ใน library คือ `PPP.begin()` ที่ล้มเหลวจะปิดตัวเอง ก่อนที่ netif ของมันจะมี address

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

tunnel ที่ถูก release แล้วอยู่ในสถานะ `Detached` socket ยังผูกกับหมายเลขของ netif เดิม และไม่ส่งอะไรออกไปจนกว่า
`wireguardif_changedevice()` จะผูกใหม่ ซึ่ง renewal ทำเมื่อ link กลับมา ไม่ผูกกับหมายเลข 0 เพราะ lwIP จะ route
ตาม default การที่ lwIP หา netif จากหมายเลขทุกครั้งที่ส่งยังเป็นการป้องกันชั้นที่สอง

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

## ขอบเขตโมดูล

แยกไฟล์ตามเจ้าของข้อมูล ห้ามใช้ `.inc` ใน `src/` ให้แต่ละ `.cpp` include ความต้องการของตนเอง
ประกาศสิ่งที่ผู้เรียกต้องใช้ใน `.h` เก็บฟังก์ชันภายในที่ใช้แห่งเดียวใน `.cpp` เดียวกัน
ใช้ private header กับ helper ที่เหมาะจะเห็นตอนคอมไพล์หลายหน่วย เช่น logic เล็กที่อยู่ใน
loop ต่อ byte หลังตรวจ assembly แล้ว รักษาอายุข้อมูลเดิมและไม่ย้าย implementation
ทั้งชุดไปซ่อนใน header หรือ include `.cpp` เพื่อเลี่ยง linker

การพบ branch เพิ่มหนึ่งตำแหน่งในงานจอไม่ใช่เหตุเพียงพอที่จะไม่แยกไฟล์
ให้วัดต่อ packet หรือการวาดหนึ่งครั้ง และแยกจากต้นทุนใน ISR หรือ loop ต่อ sample

- จัดกลุ่มตามหน้าที่ ใช้ชื่อไฟล์แบบ `snake_case` และ header ลงท้าย `.h` เท่านั้น
  ไฟล์ที่มาจาก LibAPRS และ vendored library คงชื่อเดิม ส่วน mock ใช้ชื่อของสิ่งที่แทน
  `tests/domain_layout` ปฏิเสธชื่อที่ผิดและมีรายการยกเว้น เก็บ header ภายในใกล้ implementation
  และเก็บสัญญาที่หลาย domain ใช้ร่วมกันไว้ใน `include/` หลีกเลี่ยงการเพิ่ม global ไว้ใน header
- อย่าแยกฟังก์ชันย่อยเพียงเพื่อลดบรรทัดในไฟล์ โดยเฉพาะลูปต่อไบต์และต่อบิต
- การเปลี่ยนสูตรเซ็นเซอร์ นโยบายคิว เวลา retry และรูปแบบ packet ควรตรวจแยกจากงานจัดโครงสร้าง

## การใช้พื้นที่ TNC2 ร่วมภายใน task เดียว

`taskAPRS` จอง workspace หนึ่งชุดก่อนเข้า loop เรียก `packet2Raw()` ผ่าน
`include/aprs/packet.h` และ `src/aprs/packet.cpp` เมื่อรับเฟรมและเมื่อจัดเส้นทาง Digi ใหม่
ขั้นที่ใช้ pointer จาก `String::c_str()` ต้องอ่านจบก่อนแก้ข้อความหรือใช้พื้นที่เดิมอีกครั้ง
คิวส่ง คิวจอ และประวัติถือข้อมูลแยกกัน คงทาง KISS ที่ใช้เฟรมต้นฉบับเมื่อไม่มีข้อความ TNC2
ประวัติเปลี่ยนขนาดเฉพาะเมื่อจำเป็น ห้ามแทนที่ metadata จนกว่าจะเก็บสำเนาข้อความได้

## ข้อมูลที่ใช้ร่วมกันระหว่าง task

| ข้อมูล | เจ้าของและวิธีเข้าถึง |
|---|---|
| `pkgList` และ `Telemetry` | `allocatePacketStorage()` ที่ `setup()` เรียก จองตารางคู่เดิมในตำแหน่ง RTC เดิมสำหรับ pointer เท่านั้น ส่วน `aprs/history.cpp` ใช้ mutex เดียวกันเพื่อคงความสัมพันธ์ของดัชนี |
| รายการบนจอและเว็บ | จอคัดสูงสุด 6 แถวโดยไม่เรียงตารางจริง เว็บเรียก `snapshotPacket()` ต่อแถวและส่งพื้นที่เก็บข้อความมาเอง ดัชนีอาจถูกใช้ซ้ำเมื่อประวัติเต็ม |
| `msgQueue` และ `msgID` | `messaging/history.cpp` จัดการ lock และการค้นหา ACK คัดลอกข้อความออกไปจัดรูปแบบแล้วตรวจรายการเดิมซ้ำก่อนนับ retry เว็บถือ `MessageHistorySnapshot` จนจัดหน้าเสร็จ |
| ข้อมูลรับ RF | `aprs/rx.cpp` คัดลอกค่า RF ไปกับข้อความในคิว แยก callback ของ KISS ออกจากวิทยุ `taskAPRS` ฝากข้อความให้หน้าเว็บผ่าน `showLive()` และวางสำเนาล่าสุดสำหรับ HTTP ที่ `web/realtime.h` |
| การพักหรือหยุด network | `taskNetwork` เปิดช่วงให้หยุดระหว่างรอบงาน หลังคืน resource ของรอบก่อนแล้ว `loop()` ต้องยึดช่วงนี้ก่อน suspend หรือ delete และคืนสิทธิ์เมื่อหยุดไม่สำเร็จ |

ใช้ `fw::TaskMutex` ใน task เท่านั้น โดยแยก lock ของประวัติสถานี ประวัติแชต และช่องข้อมูล HTTP
เมื่อจำเป็นต้องเปลี่ยนขนาดข้อความ ให้ขอพื้นที่นอก lock แล้วค้นหาแถวซ้ำก่อนเปลี่ยน pointer
คืนพื้นที่เดิมหลังปล่อย lock ห้ามถือ lock เหล่านี้ระหว่างส่งข้อมูล วาดจอ หรือรออุปกรณ์

## การเป็นเจ้าของเฟรมรับและการส่งออก KISS

1. `taskSerial` และ `taskAPRS` ถือ `KissParser` คนละชุดสำหรับ UART และ Bluetooth
   ตามลำดับ สถานะการรับ byte และการ escape ค้างอยู่ได้เฉพาะใน stream นั้น
2. `ax25_decode_body()` ตรวจ address, control และ PID ก่อนส่ง `AX25FrameView`
   ให้ callback ข้อมูลยังเป็นของ decoder และอ่านได้เฉพาะระหว่าง callback
3. `queueRxMessage()` คัดลอก body ที่ไม่มี FCS ลง `AX25Body` พร้อมจำนวน repeater และค่า RF
   แล้วส่งสำเนาผ่าน FreeRTOS queue ขนาด 5 ช่องโดยไม่รอ เมื่อเต็มให้ทิ้งเฟรมใหม่
4. `taskAPRS` เรียก `ax25_unpack()` เพื่อสร้าง `AX25Msg` สำหรับแอปและขยายคำขอ
   เช่น `?RSSI` บนข้อความของแอปเท่านั้น ทั้ง UART และ Bluetooth เรียก
   `kiss_wrapper()` จาก body เดิมของรายการที่ดึงออกจากคิว

ห้ามเก็บ pointer จาก callback ไว้ใช้หลัง callback จบ และห้ามประกอบ KISS ย้อนกลับจาก
ข้อความ TNC2 เพราะข้อมูลบางส่วน เช่น address flags และไบต์ NUL อาจไม่คงเดิม

## กติกาหน้าเว็บ

หน้าเว็บทั้งหมดอยู่ที่ `/app` เป็น JavaScript module ใน `web/` และอ่าน JSON จาก `/api/v1` ที่อยู่ของหน้าเก่า
พาไปหน้าใหม่ ตำแหน่งใหม่ของทุกช่องอยู่ใน [ตารางเทียบหน้าเก่ากับหน้าใหม่](../web-ui-map_TH.md)

- อ่านข้อมูลสาธารณะได้โดยไม่ต้อง login คำขอที่เปลี่ยนค่าในเครื่อง ส่งข้อมูลออกอากาศหรือเครือข่าย
  เขียนหรือลบไฟล์ หรือคืนค่ารหัส ต้อง login ทุกครั้ง คำตอบสาธารณะห้ามมีชื่อ WiFi ชื่อผู้ใช้ รหัสผ่าน หรือกุญแจ
  รายชื่อเส้นทางสาธารณะอยู่ใน `tests/web_guard/routes.py` และ `tests/web_api/test.cpp`
- `request_guard.cpp` ต้องลงทะเบียนก่อนทุกเส้นทาง ปฏิเสธคำขอเปลี่ยนค่าที่ browser แจ้งว่ามาจากเว็บอื่น (403)
  การเปลี่ยนค่าด้วย GET (405) และการเปลี่ยนค่าที่ยังไม่ login (401) ก่อนที่ library จะเก็บ body ลง heap
  ถ้าเพิ่ม GET ที่อ่าน argument นอก `/api/` ให้เพิ่ม path ใน `readsQuery()`
- `/api/v1/messages` ส่งข้อความในหน้าแชตรวมข้อความที่เครื่องถอดรหัสแล้ว จึงต้อง login หน้าเว็บถามทุก 2 วินาทีพร้อม
  เลข version ล่าสุด ถ้าตารางไม่เปลี่ยนเครื่องตอบเฉพาะเลข ห้ามใช้ event stream เพราะ library เป็นผู้ตอบเองก่อนตรวจ login
- หน้า DashBoard ถาม `/api/v1/statistics` ทุก 3 วินาที และอ่าน `/api/v1/stations` ใหม่เมื่อเลข `heard` เปลี่ยน
  เครื่องสร้างรายชื่อทีละแถวใน `web/stations.cpp` จึงไม่ต้องจอง buffer เท่ารายชื่อทั้งหมด
- ตรวจ login ผ่าน `fw::web::loggedIn()` ใน `web/login.h` เท่านั้น ชื่อหรือรหัสผ่านที่ว่างไม่ได้เปิดให้เข้าโดยไม่ login
  ถ้าไม่ผ่านให้ตอบด้วย `askLogin()` ซึ่งขอรหัสผ่าน (401) หรือบอกเวลาที่ต้องรอหลังใส่ผิดห้าครั้ง (429) ตาม `web/login_limit.h`
- header ของ Digest ใช้ได้ครั้งเดียวกับ address และ method ที่ระบุ `web/login_nonces.h` จำ nonce ที่ให้ไปไม่เกินหนึ่งชั่วโมง
  และนับ `nc` แบบยอมให้ request แซงกันได้ 64 เลข nonce ที่ไม่รู้จักแต่รหัสถูกตอบด้วย `stale=true` หน้าเว็บจึงไปต่อเอง
  ผลการตรวจอยู่กับ request (`request->login`) ห้ามตรวจ header เดิมซ้ำเอง
- หัวคำขอมาถึงก่อนการตรวจ login library ในโครงการจึงจำกัดที่ 4096 ไบต์ 64 บรรทัด และ 32 argument (431)
  ทดสอบคำขอทั้งก้อนผ่าน library จริงใน `tests/web_server`
- รายการที่ยาวไม่จำกัด เช่น รายชื่อไฟล์ ส่งทีละแถวด้วย `JsonList` ใน `web/json_list.h` ห้ามต่อ `String` ที่โตตามข้อมูล
- อัปเดต firmware ผ่าน `/update` ตอบผลก่อน แล้วจึง reboot เมื่อการเชื่อมต่อปิด ถ้าไม่สำเร็จจะตอบเหตุผลด้วยสถานะ 4xx หรือ 5xx
  การอัปเดตจาก server อยู่ใน `web/firmware_online.cpp`
- handler ทั้งหมดรันใน task `async_tcp` ซึ่งมี watchdog 5 วินาที ห้ามต่อ server อื่นหรือทำงานที่อาจนานกว่านั้นใน handler
  ให้ใช้ `startJob()` ใน `web/job.h` ซึ่งรันทีละงานใน task แยก หน้าเว็บถามผลจาก `/api/v1/device/job`
  งานที่อ่านจาก server ใช้ `HttpGet` ซึ่งมีเวลารวมและเวลาเงียบสูงสุด ตอนนี้มีสามงาน คือ ตรวจรุ่นใหม่ ติดตั้งจาก server และ format
  ระหว่าง format ห้าม handler เปิดไฟล์ (`storageFormats()`)
- คำตอบของ settings API บอกเพียงว่ารหัสผ่านหรือกุญแจตั้งไว้หรือไม่ (`set`) ไม่ส่งค่าออกไป ค่าที่ไม่ส่งมาคงเดิม
  และข้อความว่างลบค่า ยกเว้นช่องที่ห้ามว่าง
- คัดลอกค่าที่ใช้ภายใต้ `fw::settings::Read` แล้วปล่อยก่อนจัด JSON ลง buffer ขนาดคงที่
  คำตอบที่ยาวเกินให้แจ้งข้อผิดพลาด ห้ามส่งข้อความที่ถูกตัด
- เพิ่มหน้า settings โดยเพิ่มกลุ่มใน `src/settings/` และหนึ่งแถวใน `groups` ของ `src/config/groups.cpp` ถ้ามีสิ่งที่ต้องทำหลังบันทึก ให้เพิ่มแถวใน `effects` ของ `web/api_settings.cpp`
  ห้ามเขียนช่วงหรือตัวเลือกซ้ำใน JavaScript `web/form.js` วาดฟอร์มจากคำตอบของอุปกรณ์
- รายการที่มีหลายแถวใช้หนึ่งเส้นทางต่อแถว เช่น `sensor/1` ถึง `sensor/10` แต่ละแถวมี tag ของตัวเอง
  หน้าเว็บโหลด settings เมื่อผู้ใช้เปิดส่วนนั้น การดูค่าสดจึงไม่ถาม login
- ค่าที่กระจายอยู่หลายตำแหน่งใน `Configuration` ใช้ `place()` ใน `src/settings/placed.h` จัดลง draft เดียว
  ส่วนที่ IGate, Digi และ Tracker ใช้ร่วมกันอยู่ที่ `web/station.js`
- ค่าสดของ sensor และสภาพอากาศอ่านจาก snapshot ผ่าน `fw::sensor::captureMonitor()` และ `fw::wx::captureLive()`
  ค่าที่ไม่มีหรือใช้ไม่ได้ส่งเป็น `null` และแสดง `--` ห้ามแทนด้วย 0
- `/api/v1/settings` ต้อง login ทุกเส้นทางรวมการอ่าน ค่าลับใช้ `Kind::Secret` ซึ่งส่งเฉพาะว่าตั้งไว้หรือไม่
- ค่าเก่าที่ชิปปฏิเสธต้องคงเดิม แสดงพร้อมเครื่องหมาย และไม่ขวางการบันทึกค่าอื่น ห้ามแทนด้วยค่าอื่นเอง
- ข้อมูลสดที่หน้าเว็บรับโดยไม่ต้องขอมีเจ้าของเดียวคือ task ของ web server (`web/live.cpp`) task อื่นฝากสำเนาด้วย
  `fw::web::showLive()` และห้ามเรียก `AsyncWebSocket` หรือ `AsyncEventSource` เอง ข้อความออกในรอบ poll ของ client
  ราวทุกครึ่งวินาที แต่ละ stream รับไม่เกิน 4 client รายที่ห้าได้ที่ของรายเก่าสุดที่เงียบเกิน 30 วินาที
  ถ้าทุกรายยังตอบ ping อยู่ หน้าเว็บของเครื่องได้ที่ของโปรแกรม (client ที่ไม่ส่ง `Origin`) รายเก่าสุด
  นอกนั้นรายที่ห้าถูกปิดด้วยรหัส 1013
- เจ้าของโครงการกำหนดให้ packet และตำแหน่งเป็นข้อมูลสาธารณะ port 81 จึงไม่ถาม login และรับโปรแกรมที่ไม่ส่ง `Origin`
  ถ้ามี `Origin` ชื่อ host ต้องตรงกับ `Host` (ไม่เทียบ port) หน้าเว็บอื่นจึงอ่าน stream ไม่ได้ แต่โปรแกรมปลอม `Origin` ได้
  ห้ามเพิ่มข้อมูลที่ต้อง login ลงใน stream
- แสดงข้อความจากอากาศผ่าน text node เท่านั้น เก็บชื่อทุกชื่อบนหน้าเว็บ (label, หัวข้อ, ปุ่ม, ตัวเลือก, สถานะ) ใน `web/text.js`
  ซึ่งเป็นภาษาอังกฤษเสมอ และเก็บคำอธิบาย คำเตือน กับข้อผิดพลาดใน `web/help.en.js` คู่กับ `web/help.th.js`
  ข้อความใหม่ต้องมีทั้งสองไฟล์ในการแก้ครั้งเดียวกัน `tests/web_pages/check.py` บอก key ที่ขาดหรือเกิน
  `web/help.js` มีรายชื่อภาษา เลือกภาษาตามค่าตั้ง `web.language` และใช้ภาษาอังกฤษแทนข้อความที่ไม่มี
  ภาษาใหม่เพิ่มหนึ่งบรรทัดที่นั่นกับไฟล์ `web/help.<code>.js` ไม่ต้องแก้ firmware AT, serial และ log เป็นภาษาอังกฤษเท่านั้น
- ตอบข้อผิดพลาดด้วย `sendProblem()` ของ `web/api_reply.h` ซึ่งส่ง `error` เป็นภาษาอังกฤษคู่กับ `code` หนึ่งรหัสมีข้อความเดียว
  ห้ามใส่ข้อความจาก client ใน `Problem`

## ขอบเขตข้อมูลและการคอมไพล์

- `include/config.h` ประกาศ instance ร่วมของ application ไว้จุดเดียว นิยาม `Configuration config`
  อยู่ใน `src/config/active.cpp` แยกจากโค้ดที่อ่านและเขียนไฟล์ host test จึงลิงก์โค้ดนั้นกับ
  instance ของตัวเองได้ ไม่มี global constructor อื่นอ่านค่านี้
  การประกาศร่วมไม่ได้เปลี่ยนสิทธิ์การเขียนหรือเพิ่มการล็อกค่าขณะรัน
- `include/network/aprs_is.h` เป็น API สำหรับอ่านสถานะและเขียนบรรทัด ส่วน socket อยู่ภายใน
  `network/link.cpp` เก็บ handshake และการรับข้อมูลใน network task ตามเดิม
- `include/commands/text.h` และ `include/radio/power.h` ให้ส่วนอื่นใช้ฟังก์ชันข้อความและกำลังส่ง
  โดยไม่ต้องดึง application ทั้งหมดเข้ามา header เดิมยังส่งต่อคำประกาศเพื่อรักษาความเข้ากันได้
- การจัดวางไฟล์อาจเปลี่ยนลำดับที่ linker วาง global object แม้ตัวฟังก์ชันเหมือนเดิม
  เมื่อย้ายไฟล์ที่มี `RTC_DATA_ATTR` ตรวจที่อยู่จริงของ `msgID`, ตัวนับและตารางจาก ELF
  และเมื่อ global constructor หนึ่งอ่าน object ของไฟล์อื่น ตรวจลำดับใน linker map

## เงื่อนไขของ build ใน `#if`

โค้ดอ่านเป็นเส้นทางเดียว ใช้ `#if` เฉพาะเมื่อ library หรือ symbol ไม่มีบน target นั้น หรือ API ต่างกันจนคอมไพล์สองฝั่งไม่ได้
ลำดับที่เลือกใช้คือ:

1. `if constexpr` กับค่าใน `include/core/features.h` (`fw::feature`), `include/core/chip.h` (`fw::chip`),
   `include/display/present.h` (`fw::display`) และ `include/board/profile.h` (`hasFan`, `hasEncoder`, `hasIp5306`, profile)
2. field ของ config มีครบทุก env ตารางกรองแถวตอนคอมไพล์ด้วย `include/core/table.h`
3. ไฟล์ทั้งไฟล์ของ feature: `tools/build_parts.py` ไม่คอมไพล์เมื่อแผนของ env ไม่มีชิ้นส่วนนั้น แผนมาจาก
   `custom_*` ใน `platformio.ini` กับ `product/catalog.toml` ดู [product line](product-line_TH.md)
   ไฟล์ของชิ้นส่วนที่ board profile บอก (`FW_HAS_...`, `FW_IS_BUOY`) ยังมี guard ทั้งไฟล์ เพราะถ้าคอมไพล์ไว้เฉย ๆ
   gc-sections ตัดโค้ดออกได้แต่ unwind table และข้อความของไฟล์ยังติดไปใน image ทั้งนี้ feature ที่ปิดต้องไม่เพิ่มโค้ด
   library, global constructor หรือ buffer ให้ env นั้น string ของ config ที่เป็นของ feature นั้นจึงเหลือ 1 ไบต์
4. API ที่ต่างตามชิป: header เดียวต่อเรื่อง เช่น `include/board/sleep_wake.h`, `src/commands/bt_port.h`
5. เลือกบอร์ด: `custom_board = <ชื่อ>` ชี้ไฟล์ใน `include/board/profiles/` ตรง ๆ (build ส่งเป็น `FW_BOARD`)

ชั้นทั่วไปไม่รู้จัก feature: `ExternalUart` ส่งจาก `main.cpp` ให้ `initUarts()` และ `src/bus` ห้ามเอ่ยถึงโมเด็ม

เงื่อนไข `#if` ของ feature, บอร์ด และ PSRAM (define ของ catalog, `FW_HAS_...`, `FW_IS_...`, `BOARD_HAS_PSRAM`)
อยู่ได้เฉพาะชั้นที่ปรับให้เข้ากับ hardware หรือ library ซึ่งเป็นที่ที่ header หรือ symbol มีหรือไม่มีจริง

| ชั้น | เหตุ |
|---|---|
| `include/board/`, `src/board/`, `src/drivers/` | ข้อเท็จจริงของบอร์ด และ object ของชิปที่มีเฉพาะบางบอร์ด |
| `include/core/features.h`, `include/display/present.h` | ที่เดียวที่ flag กลายเป็นค่าของ C++ |
| header ของ contract ที่ feature ปิดได้ เช่น `commands/bt.h`, `network/modem.h`, `network/mqtt.h`, `storage/log.h` | ฟังก์ชันจริงคู่กับฟังก์ชันว่าง ผู้เรียกจึงไม่มีเงื่อนไข |
| private adapter ของจอ, PPP, MQTT, PMU, พัดลม, วิทยุ (`radio_internal.h`) และ packet storage | library หรือหน่วยความจำมีเฉพาะบาง product และบางไฟล์ host test คอมไพล์โดยไม่มี flag |

รายชื่อไฟล์จริงคือ `may_ask` ใน `tests/domain_layout` ซึ่ง fail เมื่อมีเงื่อนไขนอกรายการ หรือเมื่อรายการไม่มีใครใช้แล้ว
domain ที่พกพาได้ (aprs, messaging, position, weather, settings, radio, web, network) ไม่เอ่ยชื่อบอร์ดหรือ `FW_...`
เงื่อนไขของชิปและ ESP-IDF อยู่ที่ adapter ซึ่ง symbol ต่างกัน เช่น `board/sleep_wake.h`, `board/adc_driver.cpp`,
`src/commands/bt_port.h`

## วิทยุ RF1 และ RF2

`taskAPRSPoll` ใน `src/radio/poll.cpp` เรียก `APRS_poll()` ทุก 10 ms หนึ่งรอบทำงานของทั้งสองวิทยุ
ภายใต้ `radioMutex` ไฟล์ในตารางอยู่ที่ `lib/LibAPRS_LoRa/`

task ที่แก้ settings ของวิทยุเขียนผ่าน `fw::settings::Edit` เท่านั้น ไม่ต้องสั่งตั้งชิป ใช้ได้ทั้ง AT, หน้าเว็บ,
API, LoadCFG และ Factory `taskAPRSPoll` เห็น generation ใหม่ผ่าน `src/radio/setup.h` แล้วเทียบ `RadioConfig`
กับชุดที่ตั้งชิปครั้งล่าสุด เมื่อค่านิ่ง 300 ms หรือครบ 1 วินาที จะส่งเฟรมที่วิทยุรับไว้แล้วให้หมด จากนั้นเรียก
`APRS_init()` ด้วย `RadioSettings` ที่ `chipSettings()` คัดออกมาจากค่าที่เทียบ สำเนาอยู่บน stack จึงตั้งชิปได้แม้ heap เหลือน้อย การตั้งชิปแต่ละครั้งถามชิปก่อน ถ้าไม่ตอบภายใน 20 ms จะเลิกและลองใหม่หลัง 1, 2, 5, 10 แล้วทุก 30 วินาที (SX127x ให้ RadioLib หาเอง ราว 160 ms) งานนี้ยังรอชิปและ mutex จึงห้ามรันใน task ของ AsyncTCP

ก่อนส่งเฟรมให้วิทยุ `pkgTxSend()` ต้องถือ `fw::radio::SameSettings` ซึ่งเป็นจริงเมื่อค่าที่เก็บตรงกับชิป และกัน
ไม่ให้ทั้งสองเปลี่ยนจนวิทยุได้เฟรมครบ ระหว่างเปลี่ยนค่า packet รออยู่ใน `txQueue` `/api/v1/radio` บอกว่ากำลังรอ
ด้วย `radio_pending`

ถ้าค่าใหม่ยังไม่เข้ากันทั้งชุดตามกฎใน `src/settings/radio.cpp` ชิปจะใช้ค่าเดิมต่อไป การรอนี้อาจไม่จบเอง
คิวส่งจึงถาม `setupHeld()` และปฏิบัติต่อวิทยุนั้นเหมือนวิทยุที่ล้มเหลว ค่าที่ชิปใช้อยู่แล้วตั้งแต่ก่อนหน้าไม่นับว่าผิด

`include/board/profile.h` เลือก profile ของบอร์ดจาก `include/board/profiles/` ตาม flag ของ env และเป็นที่เดียวที่เลือก
ด้วยชื่อบอร์ด profile ถือชื่อ ขาที่ต่อบนบอร์ด รุ่นชิปวิทยุ และ `FW_HAS_...` ของส่วนที่ต้องมีโค้ดเฉพาะ
ขาที่ผู้ใช้ตั้งเองได้เป็นค่าตั้งต้นของเครื่องใหม่ โค้ดขณะรันอ่านจาก settings เท่านั้น ขาของชิ้นส่วนที่ติดบนบอร์ดถาวรและ
ไม่มีใน settings เช่น LED, ADC ของแบตเตอรี่, encoder และ SD card อ่านจาก profile โดยตรง ขาที่ผู้ใช้ห้ามใช้อยู่ใน
`taken`, `notSerial` และ `notAnalog` ซึ่ง `src/board/bus_pins.cpp` ใช้ตรวจ วิธีเพิ่มบอร์ดอยู่ใน[การเพิ่มของใหม่](extending_TH.md) และ
`tests/board_profile` ตรวจว่าทุก env ได้ profile เดียวที่ถูกต้อง

ส่วน `drive` ใน profile เป็นที่เดียวที่บอกว่าบอร์ดมี PA หลังชิปหรือไม่ พร้อมกำลังของชิปจากโรงงาน กำลังสูงสุด
และเส้นโค้งของกำลังขาออก ช่วงของ setting, การโหลดไฟล์ และการตั้งชิปใช้ค่าสูงสุดนี้
จอใช้ `radioOutput()` จาก `include/board/radio_drive.h` เพื่อแสดงผลเท่านั้น env ใหม่ต้องเพิ่มแถวใน `tests/radio_drive` ด้วย

| ไฟล์ | เจ้าของและหน้าที่ |
|---|---|
| `LibAPRS.cpp` | lock, `RadioSlot`, SPI และ object อื่นที่มี constructor, `RadioRestoreGuard`, การ scan CAD, API ส่ง packet, HDLC และ `APRS_poll()` |
| `radio_rf1.cpp` | settings, `RadioRx`, state machine, ISR, FIFO worker, การส่งแบบรอจนจบ, การทิ้งเฟรมที่รอ และ `pollRf1()` ของ RF1 |
| `radio_rf2.cpp` | ชุดเดียวกันของ RF2 รวมเฟรมที่รอส่ง, `rf2TxActive`, `rf2TxDone` และ `pollRf2()` |
| `radio_init.cpp` | `APRS_init()` ของทั้งสองวิทยุ, การตรวจว่าชิปตอบ และการแยก error code ของ RadioLib |
| `radio_receive.cpp` | เส้นทางรับที่ใช้ร่วมกัน, `claimReceiver()`, การอ่าน RSSI/SNR และ workspace ของ poll |
| `radio_machine.{h,cpp}` | กฎลำดับงานและสถานะของวิทยุแบบ Sans-I/O |
| `radio_policy.{h,cpp}` | `CadGate` และค่าเวลาทั้งหมดของ poll |
| `radio_payload.{h,cpp}`, `radio_settings.h`, `radio_rx.h` | การแปลง payload, สำเนา settings ที่ poll ใช้ และ atomic handoff จาก ISR |
| `radio_slot.h`, `radio_hal.{h,cpp}` | พื้นที่ของ driver หนึ่งตัวต่อวิทยุ และการเรียก RadioLib แยกตามรุ่น |
| `radio_internal.h` | header ภายในที่ไฟล์ข้างต้นใช้ร่วมกัน ห้าม include จากนอก library |

โค้ดที่ใช้ร่วมกันเข้าถึงวิทยุผ่าน `RadioPort` ของช่องนั้น (`rf1Port`, `rf2Port`) เท่านั้น
วาง object ที่มี constructor ไว้ใน `LibAPRS.cpp` เพื่อคงลำดับการเริ่มต้น
บริการที่ library ขอจากแอปประกาศใน `radio_hooks.h`

### Lock และข้อมูลข้าม task

- ถือ `radioMutex` ก่อน `fifoMutex` เสมอ `RadioMachine`, HAL และ `pollRx` ใช้ภายใต้ `radioMutex`
- สำเนา settings เขียนขณะถือทั้งสอง lock และอ่านขณะถือ lock ใดก็ได้ poll คัดลอกใหม่หลังแก้ settings เสร็จ
  โดยไม่รอผู้แก้หรือ FIFO worker
- `RadioRx`, `rf2TxActive`, `rf2TxDone` และ `ax25_stateTx` เป็น atomic ที่ ISR หรือ task อื่นใช้
  poll อ่านแล้วส่งเข้า `next()` เป็นข้อเท็จจริง เฟรมรอส่งของ RF2 มี `tx2Mutex` แยก
- ISR แจ้งสถานะเท่านั้น ตรวจ handler และ atomic helper จาก ELF หลัง link เมื่อแก้ส่วนนี้
  บอร์ดที่มี RF2 อาจ inline ต่างจากบอร์ดช่องเดียว

`RadioRx` มีหนึ่งตัวต่อวิทยุ เมื่อเปิดรับเป็น Listening เฟรมที่เสร็จแล้วเป็น Ready
และการเติม FIFO เป็น FifoPending ให้ worker ของช่องนั้น เมื่อ poll รับสิทธิ์อ่าน Ready
ช่องจะเป็น Disabled จนกว่าจะเปิดรับใหม่ จึงต้องคัดลอกข้อมูลออกก่อน rearm และไม่ล้าง flag หลัง decode

- FIFO worker จับ RSSI เมื่ออ่านส่วนแรก แล้วเผยแพร่เฟรมด้วย release ฝั่ง poll ใช้ acquire ก่อนอ่าน
  ห้ามเขียนบัฟเฟอร์เดิมซ้ำระหว่างรอ poll หลาย edge ก่อน worker ทำงานอาจรวมกัน
- `pollRx` เป็นข้อมูลชั่วคราวสำหรับ callback ที่เรียกทันที `src/aprs/rx.cpp` คัดลอกลงคิวพร้อม body
  worker และ ISR ไม่เขียน snapshot นี้
- RF1 ให้ worker ยืมเฟรม SX127x ที่ยาวผ่าน `TxFifoLoan` และเอาคืนก่อนใช้ workspace ซ้ำ
  ห้ามถือ `fifoMutex` ระหว่าง `transmit()` เพราะ worker ต้องเติมข้อมูล RF2 ไม่เติม FIFO ระหว่างส่ง

### State machine ของวิทยุ

แต่ละวิทยุมี `RadioMachine` หนึ่งตัวบน `include/core/fsm.h` ใช้ภายใต้ `radioMutex` เท่านั้น
`next()` เลือกงานของรอบจากข้อเท็จจริงและเวลา adapter ทำ I/O แล้วรายงานผลเป็น event

| สถานะ | ความหมาย | Event ที่รับ และสถานะถัดไป |
|---|---|---|
| Off | ไม่มี HAL object | Arm เป็น Listening, Fail เป็น Failed |
| Listening | เปิดรับอยู่ รวมช่วงรอ CAD backoff | Pause เป็น Paused, Fail เป็น Failed |
| Paused | ปิดตัวรับ poll ใช้ชิปอยู่ ต้องไม่ค้างเมื่อจบรอบ | Arm เป็น Listening, TxStart เป็น Transmitting, Fail เป็น Failed |
| Transmitting | กำลังส่ง ค้างข้ามรอบได้เฉพาะ RF2 | TxEnd เป็น Paused |
| Failed | มี HAL object แต่ชิปหายหรือ setup ไม่ครบ ไม่รับและไม่ส่ง | รอ setup ใหม่ |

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

Close รับได้ทุกสถานะและไปที่ Off ผู้เรียกต้องไม่ปิดวิทยุที่กำลังส่ง `APRS_init(2, ...)` จึงคืนค่าทันที
เมื่อ `rf2TxActive` ยังตั้งอยู่ event อื่นที่ไม่ตรงตารางถูกปฏิเสธโดยสถานะคงเดิม
firmware ทำงานต่อและ rearm ซ่อมสถานะจาก Off หรือ Paused ส่วน Transmitting ที่ชิปไม่ได้เริ่มส่งจบในรอบถัดไป

ลำดับงานในหนึ่งรอบเหมือนกันทั้งสองวิทยุ

1. กำลังส่ง ให้รอจนจบหรือครบเวลาจาก `txLimitMs()` ซึ่งคิดเวลาบนอากาศจาก settings บวก 3% และ 100 ms ใช้กับ RF1 ด้วย
2. ปิดใช้งาน ให้ setup ทำให้ชิป sleep แล้วลบ driver หนึ่งครั้ง เหมือนการบันทึกจากหน้าเว็บ รวมวิทยุที่ Failed
   เมื่อปิดใช้งานแล้ว กำลังส่งถูกปฏิเสธ หรือเฟรมเก่ากว่า 60 วินาทีนับจากเข้าคิวของ `taskAPRS` ให้ทิ้งเฟรมที่รอส่ง
   RF1 รายงานผ่าน `aprs_tx_callback(false)` วิทยุที่ Failed เก็บเฟรมไว้จน setup ใหม่สำเร็จ
3. ไม่มี driver หรือถึงเวลาลองใหม่ ให้ setup แล้วเลือกงานต่อในรอบเดิม ชิปที่ตรวจแล้วพบว่าไม่ได้รับอยู่ใช้ทางเดียวกัน
4. มีเฟรมที่รับเสร็จ ให้อ่านก่อนงานส่งและ watchdog
5. มีเฟรมรอส่ง ให้ตรวจ CAD เมื่อเปิดใช้ใน LoRa แล้วส่ง ระหว่าง backoff 200 ถึง 800 ms วิทยุยังรับอยู่ รอรวมไม่เกิน 3 วินาทีแล้วส่ง
6. ไม่มีงานและครบเวลา watchdog ให้ setup ใหม่ ถ้ายังไม่ครบแต่ผ่านไป 5 วินาที ให้ถามชิปว่ายังรับอยู่หรือไม่

`claimReceiver()` ปิดตัวรับก่อนส่ง และปฏิเสธเมื่อมีเฟรมรออ่านหรือ FIFO worker กำลังอ่าน เฟรมส่งจะรอรอบถัดไป
RF1 ส่งแบบรอจนจบในรอบเดียว RF2 ส่งแบบ async
วิทยุที่ setup ตั้งเป็น receive-only รับตามปกติ แต่ทิ้งเฟรมในขั้นที่ 5 และรายงานเหมือนขั้นที่ 2

### ลำดับ PA, RF switch และ LNA

LNA และ PA ต้องไม่เปิดพร้อมกัน และขาของ RF switch ต้องไม่ขยับขณะ PA เปิดอยู่ ไม่ว่าเฟรมจบแบบใด

- `RadioHal::finishTransmit()` สั่ง standby โดยไม่แตะ switch แล้วอ่านโหมดจากชิป เมื่อชิปยืนยันจึงขยับ switch
  ห้ามเรียก `standby()`, `transmit()` หรือ `finishTransmit()` ของ RadioLib ขณะชิปอาจกำลังส่ง เพราะทั้งสามขยับ
  switch ก่อนสั่งหยุด PA `RadioHal::transmit()` จึงรอจบเฟรมเอง
- หลัง `transmit()` หรือ `startTransmit()` คืน error ให้เรียก `finishTransmit()` ก่อนเปิดรับเสมอ ชิปอาจรับ SetTx ไปแล้ว
- ถ้าชิปไม่ยืนยัน switch ค้างที่ตำแหน่งส่ง LNA ปิดอยู่ วิทยุเป็น Failed และ setup ถัดไป reset ชิป
- `release()` หยุด PA และวางขาเดิมที่ระดับต่ำก่อนเปลี่ยน driver ขาที่ถูกถอดจาก settings จึงไม่ค้าง
- `begin()` ของ SX126x สำเร็จเมื่อชิปรับ DIO2 เป็น RF switch แล้ว และบน T-Beam 1W รับ PA ramp 1,700 us ด้วย
- ชิปที่ไฟตกเสียความถี่, ramp และการตั้ง DIO2 แต่ยังรับคำสั่งได้ ก่อนส่งทุกเฟรม poll จึงถามชิปว่ายังรับอยู่หรือไม่
  ถ้าไม่ ให้ setup ก่อนและเก็บเฟรมไว้ HAL อ่าน register ที่ reset ล้างหลังเปิดรับ และทั้งก่อนกับหลังสั่งส่งทุกครั้ง
  ได้แก่ OCP ของ SX127x, PA clamping ของ SX126x และเครื่องหมายใน sync word ที่สามของ SX128x
- ระหว่างรอจบเฟรมให้ใช้ `delay(1)` ห้ามใช้ `yield()` เพราะ idle task จะไม่ได้รันและ watchdog จะ reset บอร์ดขณะ PA เปิด
- RF2 จบเฟรมเมื่อมี interrupt และขา interrupt ยังสูง interrupt ของเฟรมรับที่มาช้าจึงไม่ตัดเฟรมที่กำลังส่ง

เฟรม G3RUH และ GFSK ส่ง preamble อย่างน้อย 32 bit ไม่ว่า settings เก็บค่าใด SX128x ใช้ 32 เสมอ
ตัวรับหา preamble 16 bit ตามเดิม

### Watchdog, ความผิดพลาด และการลองใหม่

ทุกครั้งที่เปิดรับจะเริ่มนับเวลาใหม่ 900 วินาที หรือ 60 วินาทีใน G3RUH ถ้าครบโดยไม่มีเฟรมและไม่มีงานส่ง
poll จะ setup วิทยุนั้นใหม่

RadioLib จบ `begin()` และ `beginFSK()` ที่ error แรก ค่าที่ยังไม่ได้ตั้งจึงเป็นค่าหลัง reset ซึ่งอาจรวมความถี่
`initRadio()` จึงถือว่า setup สำเร็จเมื่อได้ `NONE` เท่านั้น ยกเว้นกำลังส่งที่ถูกปฏิเสธ

| Error code จาก setup | ผล |
|---|---|
| ทุก code นอกจาก -13 รวม `SPI_CMD_*` (-705 ถึง -707) ที่บอกไม่ได้ว่าหยุดก่อนหรือหลังตั้งความถี่ | Failed |
| `INVALID_OUTPUT_POWER` (-13) | setup ซ้ำด้วยกำลังที่ชิปรับ แล้วเปิดรับ ส่งได้ตามตารางถัดไป `APRS_init()` คืน false |
| สร้าง FIFO worker ไม่สำเร็จ | Failed เพราะไม่มีใครอ่าน FIFO หรือคืนตัวรับให้การส่ง |

| ชิป | กำลังที่รับ (dBm) | เมื่อขอนอกช่วง |
|---|---|---|
| SX1272, SX1273 | 2 ถึง 20 | มากกว่า 20 ส่งที่ 20 น้อยกว่า 2 รับอย่างเดียว |
| SX1276, SX1278, SX1279 | 2 ถึง 17 และ 20 | 18 และ 19 ส่งที่ 17 มากกว่า 20 ส่งที่ 20 น้อยกว่า 2 รับอย่างเดียว |
| SX1262, SX1268 | -9 ถึง 22 | รับอย่างเดียว |
| SX1280, SX1281, SX1282 | -18 ถึง 13 | รับอย่างเดียว |

เมื่อกำลังถูกปฏิเสธ จะส่งได้เฉพาะเมื่อรู้กำลังจริงและไม่เกินค่าที่ขอ ห้ามปัดขึ้น และ log หนึ่งครั้งต่อ setup การ setup ซ้ำทำให้ค่าที่เหลือครบ รวม CRC, PA clamp
และ PA ramp 1,700 us ของ T-Beam 1W

หลัง `begin()` สำเร็จยังมี setter ที่ `initRadio()` ตรวจผลทุกตัว วิทยุต้องไม่ส่งด้วย modulation อื่นนอกจากที่ตั้งไว้

| Setter ที่ถูกปฏิเสธ | ผล |
|---|---|
| sync word, CRC, shaping, encoding, กำลังส่ง | log แล้วรับอย่างเดียว `APRS_radioStatus()` คืน code นั้น `APRS_init()` คืน false |
| ขีดจำกัดกระแส, RX gain, ความยาวรับ | log เท่านั้น การส่งตั้งความยาวของเฟรมเอง |
| ตัวใดก็ได้ที่คืน -2, -16 หรือ `SPI_CMD_*` ซ้ำสองครั้ง ยกเว้น RX gain ที่ log เท่านั้น | Failed และไม่เรียก setter ที่เหลือ |

RF1 ตั้ง CRC, ความยาว และ sync word ใหม่ก่อนส่งเฟรม FSK ทุกครั้ง ถ้าตัวใดไม่สำเร็จจะไม่ส่งและรายงานว่าส่งไม่ได้

ผลของ `startReceive()` และการคืนความยาวรับหลัง RF1 ส่ง FSK ตัดสินที่ `chipUsable()` เพราะชิปตั้งค่าครบแล้ว

| Error code หลัง setup | ผล |
|---|---|
| `CHIP_NOT_FOUND` (-2), `SPI_WRITE_FAILED` (-16) หรือ `SPI_CMD_*` (-705 ถึง -707) สองครั้งติดกัน | ชิปหายหรือไม่ทำตามคำสั่ง เข้า Failed |
| code อื่น เช่น `UNKNOWN`, `WRONG_MODEM` | ทำงานต่อและ log เพราะชิปที่ปกติอาจคืนค่านี้ |

- `confirmed()` เรียกซ้ำหนึ่งครั้งเมื่อได้ code ที่ชิปปกติอาจคืนครั้งเดียว ได้แก่ -2 จากสถานะ 0x00 หนึ่งครั้ง, -16 เพราะ RadioLib ตรวจ register
  ของ SX127x ตามนาฬิกาและ task ที่ถูกขัดจังหวะอาจตรวจไม่ทัน กับ -705 ถึง -707 เพราะสถานะที่ SX126x และ SX128x
  ส่งมาพร้อมคำสั่งเป็นของคำสั่งก่อนหน้า การเรียกที่ครอบต้องทำซ้ำได้ `begin()` ใช้กฎเดียวกัน ยกเว้น -2
  ที่ซ้ำเฉพาะ SX126x และ SX128x ที่ตอบ `chipAnswers()` เพื่อไม่ค้นหาชิปที่หายจริงสองรอบ
- ด้วยเหตุเดียวกัน `RadioHal::startReceive()` ของ SX126x และ SX128x ถาม `GetStatus` หลังสั่งเปิดรับ มิฉะนั้น
  SetRx ที่ล้มเหลวจะไม่ปรากฏ SX127x อ่าน register โหมดกลับเองจึงไม่ต้องถาม
- library ใช้ `RadioSettings` ซึ่งคัดลอกครบชุดจาก setup ล่าสุด ทั้งเมื่อ poll ทำ setup ซ้ำเองและเมื่อ encode เฟรม
  ห้ามอ่าน `config` ใน library เพราะผู้แก้อาจเขียนค่าไปครึ่งเดียว task ที่ส่งเฟรมอ่านรูปแบบเฟรมของสำเนานี้จาก
  `rf1Format` หรือ `rf2Format` ซึ่งเป็น atomic หนึ่งคำ จึงไม่ต้องรอ lock ที่ poll ถือตลอดเฟรม
- วิทยุที่เคยเปิดรับได้แล้วชิปหาย setup ใหม่ในรอบถัดไป ถ้า setup เองล้มเหลวให้รอ 1, 2, 5 และ 10 วินาที
  แล้วทุก 30 วินาที (`retryWaitMs()`) ไฟที่หายไปครู่เดียวจึงกลับมาใช้ได้เร็ว และวิทยุที่เสียจริงแทบไม่มีต้นทุน
  เริ่มนับใหม่เมื่อเปิดรับได้เท่านั้น การพักหรือการแก้ settings ไม่เริ่มนับใหม่
- เฟรมที่ส่งไม่จบเพราะชิปหายจะส่งซ้ำอีกหนึ่งครั้งหลัง setup ถ้าชิปยังดีอยู่จะไม่ส่งซ้ำ เพราะเฟรมอาจออกอากาศแล้ว
  เฟรมออกครบสองครั้งได้เฉพาะเมื่อไฟตกหลังเฟรมจบแต่ก่อนอ่านขา IRQ คือไม่เกิน 1 ms บน RF1 หรือหนึ่งรอบ poll บน RF2
  อายุสูงสุดของเฟรมอยู่ที่ `txAgeLimitMs` ใน `radio_policy.h` ใช้ร่วมกันทั้งคิวของ `taskAPRS` และวิทยุ
- เฟรมที่รอวิทยุ Failed ไม่กันการแก้ settings, การพักเครื่อง และการส่งทางอินเทอร์เน็ต ใช้ `APRS_txUnderWay()` ตรวจ
  ถ้ารูปแบบเฟรมเปลี่ยนให้ทิ้งเฟรมเดิม เมื่อคิวของ `taskAPRS` เต็ม packet เก่าสุดที่รอวิทยุนั้นเสียสิทธิ์ส่งทางวิทยุ
- RF2 setup ใหม่ทันทีเมื่อคืนความยาวรับหลังส่งไม่สำเร็จ ไม่ว่าได้ code ใด
- ก่อน setup วิทยุที่ Failed ให้ถาม SX126x หรือ SX128x ก่อนไม่เกินประมาณ 21 ms เพราะ RadioLib ค้นหา
  SX126x ที่เงียบนาน 10 วินาทีขึ้นไป SX127x เรียก `begin()` ตรง ใช้ไม่เกินประมาณ 160 ms และต้องให้
  RadioLib คุมขา reset เพราะระดับของ SX1272/73 กลับกับรุ่นอื่น
- setup หลังการพักแบบ Asleep หรือหลัง `release()` ที่ชิปไม่ทำตามก็ถามก่อนเช่นกัน เพราะไฟหรือชิปอาจหายไประหว่างนั้น
  ส่วน `release()` กับ `sleep()` รอ BUSY ครั้งละไม่เกิน 20 ms (`releaseBusyMs`) แล้วใช้ RESET การพักจึงถือ lock ไม่เกิน
  100 ms ต่อชิปที่ค้าง
- setup ครั้งแรกหลังเปิดเครื่องที่พบ SX126x เงียบยังรอเต็มเวลา วัดได้ 20.1 วินาทีบน SX1262 ที่ถูกค้าง reset
- SX126x และ SX128x รับแบบ single คือหยุดรับหลังแต่ละเฟรม ห้ามเปลี่ยนเป็น continuous เพราะ RadioLib อ่านความยาว
  ของเฟรมล่าสุดแต่อ่านข้อมูลจากต้นบัฟเฟอร์เสมอ สองเฟรมที่มาก่อน poll อ่านจะปนกัน LoRa header error หยุดการรับด้วย
  จึงให้แจ้งที่ขา interrupt เดียวกัน แล้ว poll เปิดรับใหม่
- `receiverRuns()` อ่านโหมดของชิปทุก 5 วินาทีขณะรอรับ ถ้าไม่ได้รับอยู่สองครั้งติดกันจะ setup ในรอบนั้นทันที
  ถ้ายังไม่สำเร็จให้ลองซ้ำตาม `retryWaitMs()` ไม่ถามระหว่างอ่านเฟรม, scan CAD, ส่ง หรือเมื่อ FIFO worker ใช้บัส
- การ scan CAD รอ interrupt ไม่เกินเวลาของ 16 symbol บวก 10 ms เช่น 534 ms ที่ SF12 BW125 setup ตั้งขีดจำกัดนี้
  จากค่าที่ชิปใช้จริง ถ้าไม่ได้ผลให้ถือเป็น scan ที่ล้มเหลว คือส่งต่อโดยไม่รอ แล้วการส่งหรือการเปิดรับจะพบความผิดพลาด
- `startTransmit()` ของ RadioLib มีลูปรอ BUSY ที่ไม่มีขีดจำกัด แต่ `setTx()` ก่อนหน้ารอ BUSY ไม่เกิน 1 วินาทีแล้วคืน -705
  จึงค้างได้เฉพาะเมื่อ BUSY กลับขึ้นค้างในช่วงไม่กี่ไมโครวินาทีระหว่างสองจุดนี้ ลูปหลัง calibration ใน `begin()`
  ของ SX126x เป็นแบบเดียวกันโดยมีช่วง 5 ms
- event ที่ถูกปฏิเสธและ error code มี log แยกกัน ไม่เกินหนึ่งบรรทัดต่อวิทยุต่อนาที เขียนหลังปล่อย `radioMutex`
  บอร์ดที่ตั้ง `CORE_DEBUG_LEVEL=0` ไม่มีบรรทัดนี้

### สถานะสำหรับ task อื่น

`APRS_radioStatus(channel)` ใน `radio_status.h` คืนสถานะ, `receiveOnly` และ code ที่อธิบาย Failed หรือ
receive-only เรียกได้จากทุก task โดยไม่รอ lock machine เผยแพร่ทั้งสามค่าเป็น atomic หนึ่งคำทุกครั้งที่เปลี่ยน
ใช้แสดงผลเท่านั้น ห้ามใช้ตัดสินงานของวิทยุ

| ขณะ | ผู้อ่านเห็น |
|---|---|
| setup รวมการลองใหม่ | Off พร้อม code ของความล้มเหลวครั้งก่อน จนรู้ผล อาจนาน 20 วินาทีเมื่อชิปเงียบ |
| ส่ง | Transmitting ส่วน Paused เห็นได้ช่วงสั้น รวมขณะ scan CAD |
| ปิดใช้งาน | สถานะเดิมจน poll รอบถัดไป แล้วเป็น Off โดยไม่มี code RF2 ที่กำลังส่งเป็น Transmitting จนจบ |

code คงอยู่จนเปิดรับได้อีกครั้งหรือปิดใช้งาน ความผิดพลาดของวิทยุที่ยังทำงานต่อไม่ปรากฏที่นี่ มีเฉพาะใน log

### ทดสอบวิทยุ

ทุกชุดรันบน host ด้วย `tests/<ชุด>/run.sh`

| ชุด | สิ่งที่ตรวจ |
|---|---|
| `radio_machine`, `radio_policy` | กฎทุกคู่ของสถานะกับ event, deadline ข้ามรอบ `millis()`, CAD, ขีดจำกัดของ log และผู้อ่านสถานะพร้อมกันภายใต้ TSan |
| `radio_oracle` | ลำดับการเรียก HAL ทุกโหมดเทียบ trace ใน `golden/` สำหรับ build ช่องเดียว สองช่อง และ T-Beam 1W |
| `radio_setup` | คำขอ setup หลังแก้ settings, เฟรมที่ค้าง และคำขอซ้ำระหว่าง setup |
| `radio_poll` | ลำดับงาน, CAD, watchdog, ชิปหาย, การปิดใช้งาน, setting ที่ถูกปฏิเสธ และการแก้รุ่นชิป |
| `radio_pa` | RadioLib จริงบน SX1262, SX1268, SX1278 และ SX1280 จำลอง ตรวจ PA, LNA และ switch ทุกขณะ โดยใส่ความผิดพลาดหนึ่งครั้งที่ทุก SPI transfer |
| `radio_rx`, `rf2_tx` | การรับ, FIFO, การส่ง RF2, timeout และ machine ที่สถานะผิด |
| `radio_payload`, `radio_codec`, `radio_slot`, `radio_hal`, `radio_settings` | ส่วนย่อยแยกตามไฟล์ |

`radio_oracle`, `radio_poll`, `radio_rx` และ `rf2_tx` คอมไพล์ทั้ง library กับ HAL จำลอง
เปลี่ยน golden เฉพาะเมื่อตั้งใจเปลี่ยน behavior และอธิบายทุกบรรทัดที่ต่างใน commit เดียวกัน
นาฬิกาจำลองหยุด scenario ที่รอไม่จบพร้อมข้อความ `endless wait` ห้ามถอดขีดจำกัดนี้ เพราะ trace จะโตจนดิสก์เต็ม
HAL จำลองไม่ยืนยันเวลา คลื่นวิทยุ หรือการคืนสภาพของชิปจริง
