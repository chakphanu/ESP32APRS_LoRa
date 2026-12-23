# โครงสร้างเฟิร์มแวร์ ESP32APRS LoRa

## จุดเริ่มอ่านหลังแยก domain

`src/main.cpp` เป็นจุดประกอบระบบ เริ่มอ่านจาก `setup()` เมื่อตรวจ startup และ
`loop()` เมื่อตรวจงานตามเวลา การนิยาม object ที่มี constructor หรือข้อมูลที่อยู่ใน RTC
อาจยังอยู่ในไฟล์นี้เพื่อคงลำดับการเริ่มต้น ให้ตามไปดูการใช้งานที่โมดูลเจ้าของ
ดู [แผนและสถานะ](../docs/superpowers/plans/2026-12-20-firmware-phase-4-5.md)
และ [ผลตรวจการย้ายแต่ละกลุ่ม](benchmarks/phase5-domain-extraction.md)

ตารางนี้ใช้ path จาก `src/` ส่วน API ที่ใช้ข้าม domain อยู่ใน `include/`
header ภายในโมดูลอยู่ข้างไฟล์ที่ใช้

| งาน | จุดเริ่มอ่าน | สิ่งที่ต้องรักษา |
|---|---|---|
| พลังงานและบอร์ด | `board/boot.cpp`, `board/i2c.cpp`, `board/battery.cpp`, `board/power.cpp`, `board/pmu_rails.cpp`, `board/led.cpp`, `drivers/ip5306.cpp`, `drivers/pcf85063.cpp` | แยกการอ่านแบตเตอรี่และการควบคุมไฟจากนโยบายพักระบบ คง GPIO และลำดับเปิดรางไฟตามรุ่น |
| Storage | `storage/log.cpp`, `storage/log_store.cpp`, `storage/sd.cpp`, `config/boot.cpp` | log อยู่ใน RAM และหายเมื่อ reboot, deep sleep หรือไฟดับ เขียน flash เฉพาะเมื่อเปิด `LOG_FLASH` ดู[บันทึก log ใน RAM](firmware-log.md) เริ่ม SD และตรวจการเสียบถอดในส่วน storage ส่วนการโหลด settings ใช้ LittleFS ระหว่าง boot |
| งานตามรอบ | `app/maintenance.cpp`, `app/input.cpp`, `display/runtime.cpp` | เริ่มจาก `loop()` คงจุดรับงานบันทึกก่อนและหลังงานที่อาจต้องรอ |
| อายุของ task และการเริ่มใหม่ | `app/task_lifecycle.cpp`, `app/power_lifecycle.cpp`, `app/restart.cpp`, `app/diag.cpp` | การเริ่ม network และ sensor หลังตื่นใช้พารามิเตอร์ชุดเดียวกับตอน boot ตรวจการคืนสิทธิ์เมื่อเข้า sleep ไม่ได้ restart ที่ตั้งใจทุกทางใช้ `systemRestart()` ซึ่งรอเฟรมบนอากาศและพักวิทยุก่อน ไม่เกิน 10 วินาที เฟรม LoRa ที่ยาวกว่านั้นจะถูกตัด เช่น 255 ไบต์ที่ SF12, 125 kHz, CR 4/8 ซึ่งใช้ 14 วินาที |
| Serial และ Bluetooth | `commands/serial.cpp`, `commands/bt.cpp`, `commands/text.cpp`, `commands/setting_commands.cpp` | parser ของ KISS ในแต่ละ stream อยู่แยกกัน ตัวจัดการ AT กลางอยู่ใน `commands/at_command.cpp` ส่วนคำสั่งที่อ่านหรือแก้ค่าตั้งหนึ่งค่าอยู่ในตารางเดียวใน `commands/setting_commands.cpp` |
| GNSS | `gnss/task.cpp`, `gnss/quality.cpp`, `gnss/parser.h` | taskGPS เป็นเจ้าของ TinyGPS++ เพียงรายเดียว (`gps` ประกาศใน `gnss/parser.h` และนิยามใน `main.cpp` เพื่อคงลำดับ constructor) ตรวจการเลือก UART, การเริ่ม TCP และ NMEA ภายใน task นี้ ส่วนการส่งไปหน้าเว็บดู `web/live.cpp` |
| ตำแหน่งที่เผยแพร่ | `include/position/data.h`, `include/position/gnss.h`, `include/position/ui.h`, `position/ui.cpp`, `aprs/position_read.h` | `gnss/quality.cpp` เผยแพร่ `PositionData` พร้อม `locationSeq`, validity bits และอายุ fix 10 s ผู้อ่านใช้ `copyLatest` หรือ `capturePosition` (รอไม่เกินสอง tick) ถือ `LocationCursor` ของตนเอง และแสดง `--` เมื่อ Busy ค่า SAT/HDOP ใช้ได้เมื่อ `qualityValid` และ speed/course เมื่อ `motionValid` เท่านั้น (`captureFixQuality` คืน Empty เมื่อไม่มี reading) ดู[ผลตรวจ](benchmarks/phase5-snapshot-publication.md) |
| Settings | `config/defaults.cpp`, `config/board_defaults.cpp`, `config/persistence.cpp`, `config/save_slot.h`, `config/file.cpp`, `config/json_fields.cpp`, `config/groups.cpp`, `config/normalize.cpp` | ผู้แก้ไขข้อมูลทำ snapshot ระหว่างถือ `Edit` แล้วปล่อย lock ให้ loop เขียน Flash ตรวจลำดับหยุดรับงานใน `Pause` ตารางใน `json_fields.cpp` บอก key, member และค่าเมื่อไฟล์ไม่มี key นั้น ใช้ทั้งตอนอ่านและบันทึก ห้ามเปลี่ยนชื่อ key ไฟล์รุ่นเก่าแปลงที่ `convertOldFile()` ตรวจกับไฟล์ตัวอย่างใน `tests/config` ส่วน `config/groups.cpp` บอกว่ากลุ่มของ settings แต่ละกลุ่มอยู่ที่ใดใน `Configuration` และ `checkSettings()` รายงานค่าที่หน้าเว็บจะไม่รับ โดยไม่แก้ค่า |
| กฎของ settings | `include/settings/schema.h`, `include/settings/groups.h`, `settings/schema.cpp`, `settings/radio.cpp`, `settings/server.cpp`, `settings/weather.cpp`, `settings/sensor.cpp` | ตารางเดียวบอกชนิด ช่วง และตัวเลือกของแต่ละค่า ไม่มี I/O และ lock ขีดจำกัดของชิปต้องตรงกับ RadioLib ซึ่ง `tests/radio_limits` ตรวจกับโค้ดจริงของ library |
| Web | `web/webservice.cpp`, `web/config_files.cpp`, `web/realtime.h`, `web/assets.cpp`, `web/api.cpp`, `web/api_settings.cpp`, `web/api_files.cpp`, `web/api_messages.cpp`, `web/api_about.cpp`, `web/request_guard.cpp`, `web/firmware_upload.cpp`, `web/firmware_online.cpp` | แยกการเขียนไฟล์ผ่านหน้า storage จากการบันทึก JSON ใช้สำเนาที่มีอายุเพียงพอสำหรับการตอบกลับแบบ async แก้ CSS และ JavaScript ใน `web/` ที่ root แล้ว `tools/web_assets.py` จะบีบอัดเข้า Flash ทุกครั้งที่ build ห้ามแก้ header ที่สร้างในโฟลเดอร์ build ดู[กติกาหน้าเว็บใหม่](#กติกาหน้าเว็บใหม่) |
| วิทยุ | `radio/poll.cpp`, `radio/power.cpp` และ `lib/LibAPRS_LoRa/` ที่ root | งาน poll เรียก radio driver และ AX.25 ใน library ดู[ผังไฟล์ สถานะ และการลองใหม่](#วิทยุ-rf1-และ-rf2) ตรวจ timing ของแต่ละโหมดกับ hardware ที่ตรงรุ่น |
| APRS รับและส่ง | `aprs/task.cpp`, `aprs/rx.cpp`, `aprs/tx.cpp` | คิวรับถือ frame และ RF metadata ชุดเดียวกัน คิวส่งคัดลอกข้อความ คิวรับกำหนดความลึกใน `aprs/rx.cpp` และคิวส่งกำหนดขนาดใน `include/aprs/tx.h` |
| ถอด packet และเก็บประวัติ | `aprs/packet.cpp`, `aprs/packet_type.cpp`, `aprs/parse_aprs.cpp`, `aprs/parse_{packet,position,mice,nmea,weather,telemetry,comment}.cpp`, `aprs/history.cpp`, `aprs/telemetry_owner.cpp` | ใช้ buffer ของผู้เรียกทำ TNC2 parser รับเฉพาะ packet และเขียนผลลง `pbuf_t` ของผู้เรียก อายุ pointer ระบุใน `include/pbuf.h` แต่ละ task ที่เพิ่มประวัติถือ `HistoryWorkspace` ของตัวเอง ดู[ผลทดสอบ parser](benchmarks/phase4-aprs-parser.md) การอ่านแถวและค่า telemetry ใช้ mutex เดียวกัน แยกจาก lock ของ messaging |
| สร้างรายงาน | `aprs/line.cpp`, `aprs/station.cpp`, `aprs/path.cpp`, `aprs/position_text.cpp`, `aprs/position.cpp`, `aprs/status.cpp`, `aprs/beacon.cpp`, `aprs/encoding.cpp`, `aprs/weather_report.cpp`, `aprs/telemetry.cpp`, `aprs/telemetry_frame.cpp` | ผู้ส่งถือ buffer และส่งความจุเข้าไป `LineWriter` คืนความยาวศูนย์เมื่อไม่พอดี `position_text.cpp` ไม่อ่าน config ส่วน `position.cpp` เลือกค่าและ `task.cpp` ส่งเข้าคิว ดู[ผลทดสอบ](benchmarks/phase4-aprs-format.md) |
| iGate และข้อความ | `aprs/igate.cpp`, `aprs/igate_uplink.cpp`, `aprs/downlink.cpp`, `aprs/downlink_rules.cpp`, `aprs/digirepeater.cpp`, `messaging/message.cpp`, `messaging/message_text.cpp`, `messaging/message_cipher.cpp`, `messaging/history.cpp` | `igate_uplink.cpp`, `downlink_rules.cpp` และ `message_text.cpp` ถือกฎและรูปข้อความแบบ Sans-I/O `downlink.cpp` ถือรายชื่อสถานีที่ได้ยินทางวิทยุและบรรทัดที่เพิ่งส่งจาก APRS-IS ออก RF ซึ่งว่างหลังเริ่มเครื่องใหม่ ส่วน config, คิว และ ACK/retry อยู่ใน `igate.cpp` กับ `message.cpp` |
| คำสั่ง AT ที่ลงลายเซ็น | `messaging/lms.cpp`, `messaging/signed_*.cpp`, `messaging/batch_sender.cpp`, `web/api_commands.cpp` | แกนแบบ Sans-I/O เชื่อมกับเครื่องใน `messaging/signed_at.cpp` ปิดเป็นค่าเริ่มต้น และเปิดได้จากหน้าเว็บเท่านั้น ดู[รูปแบบและข้อจำกัด](firmware-signed-at.md) |
| Network | `network/wifi.cpp`, `network/events.cpp`, `network/link.cpp`, `network/mqtt.cpp`, `network/ppp.cpp`, `network/ntp.cpp`, `network/wireguard_vpn.cpp` | `taskNetwork` อยู่ใน wifi.cpp ส่วน events.cpp บันทึกคำขอจาก event task ให้ `taskNetwork` ทำ เจ้าของ APRS-IS session อยู่ใน link.cpp และเจ้าของ MQTT client อยู่ใน mqtt.cpp domain อื่นใช้ `include/network/aprs_is.h` และ `include/network/mqtt.h` ดู[ผลตรวจ](benchmarks/phase5-network-ownership.md) |
| ขาและบัสร่วม | `board/bus_pins.cpp`, `bus/i2c.cpp`, `bus/i2c_device.cpp`, `bus/uart.cpp`, `board/adc.cpp` | แยกค่าที่ต้องการจากสิทธิ์ที่ได้จริง ผู้ใช้ต้องคืน lease ก่อนส่ง ACK พักงาน ดู[กติกาของบัส](firmware-bus-sensor.md) |
| Sensor worker | `sensors/worker.cpp`, `sensors/lifecycle.cpp`, `sensors/core.cpp`, `sensors/rows.cpp`, `sensors/row_table.h` | worker ถือ settings snapshot และออก ticket ทีละใบ core รับเวลาและผลเป็นข้อมูล ตรวจ generation ก่อนแก้แถว แถว `sen[]` ประกาศเฉพาะใน `sensors/row_table.h` สำหรับ domain sensor และ host test ของ domain นี้ ดู[ผลทดสอบ](benchmarks/phase4-sensor-core.md) |
| หน่วยของ sensor | `include/sensors/quantity.h` | ตารางเดียวของชื่อ หน่วย และจำนวนทศนิยมตามชนิดของแถว หน้าเว็บอ่านผ่าน `/api/v1/sensor_types` |
| Sensor snapshot | `include/sensors/snapshot.h`, `sensors/snapshot.cpp`, `sensors/publication.h` | เจ้าของแถวเผยแพร่ `SensorSnapshot` ผ่าน `Latest<T>` ผู้อ่านนอก domain ใช้ `copyCurrent` เมื่อส่งออก ลง log หรือแสดงบนจอ และ `copyLatest` สำหรับหน้าเว็บ กับ `inputsVersion` ที่จับพร้อม settings แล้วปล่อย guard ก่อนคัดลอก |
| Sensor dispatch | `sensors/sensor.cpp`, `sensors/binding.cpp` | เลือกแหล่งอ่าน ใช้ ticket ที่ worker ออกให้ ส่งค่าหรือผลล้มเหลวให้ core และเก็บแถวที่เผยแพร่ |
| I2C และ Modbus | `sensors/i2c/`, `sensors/modbus/`, `sensors/modbus.cpp` | [Driver ตามรุ่น](firmware-bus-sensor.md#แบ่ง-driver-ตามชื่อ-sensor-หรือรุ่น) เป็นเจ้าของคำสั่งและ register map ของตัวเอง ใช้สิทธิ์จาก owner ของบัส |
| Sensor ในเครื่อง | `sensors/battery.cpp`, `cpu_temperature.cpp`, `gnss.cpp`, `logic.cpp`, `pulse.cpp` | อ่านแบตเตอรี่ อุณหภูมิชิป ดาวเทียม ขาดิจิทัล และตัวนับ pulse แยกตามแหล่งข้อมูล |
| ADC และพัดลม | `sensors/adc.cpp`, `ntc.cpp`, `fan.cpp` | รวมการอ่านขา ใช้ [ADC owner](benchmarks/phase4-sensor-adc.md) ร่วมกับแบตเตอรี่และพัดลม ใช้สมการ NTC เดียวกัน |
| สภาพอากาศ | `weather/adapter.cpp`, `weather/fields.cpp`, `weather/rain.cpp`, `weather/aprs.cpp`, `weather/json.cpp`, `include/weather/report.h`, `aprs/weather_report.cpp` | taskAPRS เป็นเจ้าของรอบ WX, ประวัติและ `ReportFrame` เลื่อนประวัติครั้งเดียวต่อรอบแล้ว render APRS, MQTT และ log จาก frame เดียว ดู[ขอบเขต](firmware-weather.md) และ[การส่งข้อมูลข้าม task](sensor-weather-design.md) |
| Display | `display/panel_state.cpp`, `display/runtime.cpp`, `display/boot.cpp`, `display/queue.cpp`, `display/popup.cpp`, `popup_view.cpp`, `popup_layout.h`, `display/compass.cpp`, `display/screens/` | `panel_state.cpp` ตัดสินว่าจอแสดงอะไรและถึงเมื่อใด (Dark, Page, Popup, Parked บน `core/fsm.h` แบบ Sans-I/O) เฉพาะ loopTask เรียกผ่าน `runtime.cpp` task อื่นทำได้แค่ใส่คิว คิวเป็นเจ้าของสำเนา [popup](benchmarks/phase5-popup.md) จัดข้อความใน `popup_view.cpp` แบบ Sans-I/O เก็บตำแหน่งของแต่ละจอใน `popup_layout.h` และวาดใน `popup.cpp` แต่ละหน้าคอมไพล์แยกกัน ใช้ font และ bitmap ร่วมจาก `display/fonts.cpp` และ `display/icons.cpp` |

บน 1W [Fan FSM](benchmarks/phase4-fan.md) อยู่ใน `src/sensors/fan_fsm.h`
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
   ก่อน parser เปลี่ยนสำเนาของตัวเอง ดู [กฎเจ้าของ](benchmarks/phase4-telemetry.md)
   ดัชนีเดิมของแถวเป็นเพียงตำแหน่งที่ควรตรวจเป็นอันดับแรก ภายใต้ mutex ต้องตรวจชนิด
   ชื่อและ callsign รวม SSID ก่อนอัปเดต [ผลวัดการค้นหา](benchmarks/phase4-lookup.md)
   เมื่อส่งผ่าน iGate ให้ตาม policy ที่ `aprs/igate.cpp` แล้วตรวจการเขียนผ่าน `network/link.cpp`
3. **บันทึกและพักระบบ** ตัวแก้ไขส่ง snapshot ก่อนรอผล `loop()` เรียก
   `fw::settings::service()` ตั้งแต่ต้นรอบและระหว่างงานที่อาจต้องรอ
   `servicePowerLifecycle()` อยู่ท้ายรอบเพื่อให้การยกเลิก Mode B/C จบการทำงานในรอบนั้น
   ก่อนเริ่มรอบใหม่ ตรวจเหตุการณ์และเวลาที่รอใน `tests/config_save/` และ `tests/sensor_lifecycle/`

### จอและทรัพยากรที่ใช้ร่วมกัน

| หน้าจอ | ไฟล์ใน `src/display/screens/` |
|---|---|
| พิกัดและทิศทาง | `gps.cpp` |
| จำนวนและลำดับสถานี | `packet_count.cpp`, `last_heard.cpp` |
| ระบบและสถิติ | `system.cpp`, `statistics.cpp` |
| Wi-Fi และวิทยุ | `wifi.cpp`, `radio.cpp` |
| รายการ sensor | `sensors.cpp` |

`src/display/driver.h` ให้ชนิดของจอที่ใช้ตามบอร์ด ส่วน `src/main.cpp` สร้าง instance
ตามลำดับเดิม หลีกเลี่ยงการ include ไฟล์ font ที่นิยามทั้ง bitmap ในหลายหน่วย
ให้แต่ละหน้าใช้ declaration จาก `src/display/fonts.h`
เมื่อเพิ่มหน้าจอ ตรวจทั้งกรณีเปิด OLED, ST7735 และปิดจอ

### ขอบเขตของการตรวจ

การย้ายจากฐาน `569f3f6` คงกติกาการเลือกสถานี การจำแนก packet และอายุ driver เดิม
กรณีที่พบก่อนย้ายแยกทดสอบและแก้ภายหลังตามแผน ไฟล์ที่ระบุในบันทึกระยะแรกถึงระยะที่สาม
เป็นชื่อ ณ เวลาที่วัดผล ใช้ตารางด้านบนค้นหา implementation ปัจจุบัน

## หลักตัดสินใจตั้งแต่ระยะ 4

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

ยอมให้เวลาประมวลผลรวมของงานที่เทียบกันได้เพิ่ม **ไม่เกิน 5% สะสม** เพื่อให้โค้ดอ่านง่าย
ทดสอบได้ และมีเจ้าของข้อมูลชัดเจน ผลต่าง **1% ต่อ routine** เป็นสัญญาณให้ตรวจสาเหตุและสัดส่วน
ยอมรับ routine ที่เกิน 1% ได้เมื่อผลรวมอยู่ในงบและผ่านข้อกำหนด real-time ทั้งหมด
เกณฑ์นี้ใช้กับเวลาเท่านั้น ประเมิน RAM, stack, heap และ Flash ตามทรัพยากรที่เหลือจริงของแต่ละบอร์ด

1. วัดปลายทางปัจจุบันเทียบ commit `aa6ad92` ก่อน #27 เพื่อดูผลสะสมของทั้งสาย
   ใช้ `569f3f6` เมื่อแยกผลการย้าย domain และใช้ commit ก่อนหน้าเมื่อหาสาเหตุเฉพาะจุด
   เก็บผลต่างฐานแยกกัน งบ 5% ไม่เริ่มใหม่เมื่อเปลี่ยน commit หรือ domain
2. กำหนด workload ล่วงหน้า ระบุรุ่นบอร์ด ความถี่ CPU, toolchain, flags, อัตราและสัดส่วนเฟรม
   ขนาดข้อมูล จำนวนงานสำเร็จ และงานพร้อมกัน เช่น รับ RF สลับ Serial, iGate ใน LAN,
   sensor และจอ รวมช่วง burst แยกตามชุดการใช้งาน วัดซ้ำหลัง warm-up สลับลำดับฐานกับรุ่นใหม่
3. ให้ `T` เป็นเวลาที่ CPU ใช้ทำ workload เดียวกันรวมทุกคอร์ นับเวลา task และ ISR แต่ละครั้งเพียงครั้งเดียว
   แยก idle, sleep และเวลารอ I/O ออก รายงานต่อคอร์ควบคู่กับเวลาตั้งแต่รับจนส่งงานต่อสำเร็จ
   คำนวณ `100 * (T_new - T_base) / T_base` หากอัตรางานเสร็จต่างกันให้ตรวจ throughput และ drop ก่อน
   อย่าให้การทำงานไม่ครบหรือการข้ามข้อมูลที่เคยเกิดจาก bug ทำให้ตัวเลขดูดีขึ้น
4. เมื่อต้องประมาณจากหลายส่วน ใช้ `sum(count_i * exclusive_time_i)` ของงานที่ไม่ซ้อนกัน
   เช่น routine ที่ใช้เวลา 2% ของฐานและช้าลง 20% เพิ่มเวลารวมประมาณ 0.4% ถ้าส่วนอื่นคงเดิม
   ห้ามบวกเปอร์เซ็นต์ราย routine หรือนับเวลาของ callee ซ้ำกับ caller แสดงสมมติฐานเป็น INFERRED
   หากฐานทำงานไม่ครบหรือยังไม่มีการวัดรวมบนบอร์ด ให้ระบุส่วนที่ยังเทียบไม่ได้
5. ทวน p50/p95/p99, worst case, queue depth, drop และ deadline ของ ISR, DSP, UART และวิทยุแยกกัน
   แม้ผลรวมผ่านก็ต้องแก้หากพลาด deadline หรือข้อมูลผิด เมื่อผลแกว่งใกล้ 5% ให้ทดสอบเพิ่มก่อนสรุป

## กติกา FSM

ดู[โครงสร้าง bus และ sensor](firmware-bus-sensor.md) สำหรับผู้ถือ physical bus,
ขอบเขตของ SensorCore และการส่งมอบผลจาก adapter

ใช้ helper กลางที่ `include/core/fsm.h` สำหรับ FSM ที่ต้องใช้กลไกเดียวกัน
เจ้าของแต่ละ domain กำหนด `enum class` ของ state, event และเหตุผล ใช้ `switch` สำหรับกฎ
เก็บ instance ตามอายุงาน เช่น คนละ instance ต่อ stream แยกส่วนกลางออกจาก Arduino,
GPIO, clock, scheduler และการจัดข้อความ ดู[ผลเปรียบเทียบห้าวิธี](benchmarks/phase4-fsm.md)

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

ทดสอบกฎแบบ Sans-I/O ด้วยเวลาจำลอง ตรวจ hook order, timeout ข้ามรอบ, retry,
event มาถึงช้าและการยกเลิกซ้อนกับ ACK คง atomic handoff ของ ISR และ parser ที่มี state
ต่อ byte เมื่อย้ายแล้วไม่ได้ประโยชน์ชัดเจน หลีกเลี่ยง task กลางและคิวซ้ำกับ FreeRTOS ที่มีอยู่

## ขอบเขตโมดูลเมื่อจบระยะ 5.0

ไฟล์ `.inc` ในแผนที่ระยะแรกและระยะที่สองเป็นขั้นกลาง ทั้ง 38 ไฟล์ย้ายออกจาก
`src/` แล้วด้วยการแยกตามเจ้าของข้อมูล ให้แต่ละ `.cpp` include ความต้องการของตนเอง
ประกาศสิ่งที่ผู้เรียกต้องใช้ใน `.h` เก็บฟังก์ชันภายในที่ใช้แห่งเดียวใน `.cpp` เดียวกัน
ใช้ private header กับ helper ที่เหมาะจะเห็นตอนคอมไพล์หลายหน่วย เช่น logic เล็กที่อยู่ใน
loop ต่อ byte หลังตรวจ assembly แล้ว รักษาอายุข้อมูลเดิมและไม่ย้าย implementation
ทั้งชุดไปซ่อนใน header หรือ include `.cpp` เพื่อเลี่ยง linker

เกณฑ์การย้ายชุดล่าสุดอยู่ใน [แผนระยะ 4–5](../docs/superpowers/plans/2026-12-20-firmware-phase-4-5.md)
การพบ branch เพิ่มหนึ่งตำแหน่งในงานจอไม่ใช่เหตุเพียงพอที่จะต้องคง `.inc` ไว้
ให้วัดต่อ packet หรือการวาดหนึ่งครั้ง และแยกจากต้นทุนใน ISR หรือ loop ต่อ sample

- จัดกลุ่มตามหน้าที่ ใช้ชื่อไฟล์แบบ `snake_case` และ header ลงท้าย `.h` เท่านั้น
  ไฟล์ที่มาจาก LibAPRS และ vendored library คงชื่อเดิม ส่วน mock ใช้ชื่อของสิ่งที่แทน
  `tests/domain_layout` ปฏิเสธชื่อที่ผิดและมีรายการยกเว้น เก็บ header ภายในใกล้ implementation
  และเก็บสัญญาที่หลาย domain ใช้ร่วมกันไว้ใน `include/` หลีกเลี่ยงการเพิ่ม global ไว้ใน header

## ระยะที่สาม การใช้พื้นที่ TNC2 ร่วมภายใน task เดียว

`taskAPRS` จอง workspace หนึ่งชุดก่อนเข้า loop เรียก `packet2Raw()` ผ่าน
`include/aprs/packet.h` และ `src/aprs/packet.cpp` เมื่อรับเฟรมและเมื่อจัดเส้นทาง Digi ใหม่
ขั้นที่ใช้ pointer จาก `String::c_str()` ต้องอ่านจบก่อนแก้ข้อความหรือใช้พื้นที่เดิมอีกครั้ง
คิวส่ง คิวจอ และประวัติถือข้อมูลแยกกัน คงทาง KISS ที่ใช้เฟรมต้นฉบับเมื่อไม่มีข้อความ TNC2
ประวัติเปลี่ยนขนาดเฉพาะเมื่อจำเป็น ห้ามแทนที่ metadata จนกว่าจะเก็บสำเนาข้อความได้

ดู [การเปรียบเทียบ RAII](benchmarks/t-beam-1w-raii-876798a.md) และ
[ผลก่อนและหลังแยกตัวแปลง](benchmarks/t-beam-1w-phase3.md)
รอบแรกจำกัดการใช้พื้นที่ซ้ำภายใน task เดียว

## ระยะที่สาม รอบสอง ข้อมูลที่ใช้ร่วมกันระหว่าง task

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
ดู [ผลทดสอบและขอบเขตที่ยังต้องวัด](benchmarks/phase3-shared-history.md)

## ระยะที่สาม รอบสาม การเป็นเจ้าของเฟรมรับและการส่งออก KISS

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
ดู [การทดสอบก่อนและหลังแก้ KISS](benchmarks/phase3-kiss-ownership.md)

## กติกาหน้าเว็บใหม่

หน้าเว็บทั้งหมดอยู่ที่ `/app` เป็น JavaScript module ใน `web/` และอ่าน JSON จาก `/api/v1` ที่อยู่ของหน้าเก่า
พาไปหน้าใหม่ ตำแหน่งใหม่ของทุกช่องอยู่ใน [ตารางเทียบหน้าเก่ากับหน้าใหม่](web-ui-map.md)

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
  `web/help.js` เลือกภาษา และใช้ภาษาอังกฤษแทนข้อความไทยที่ไม่มี AT, serial และ log เป็นภาษาอังกฤษเท่านั้น
- ตอบข้อผิดพลาดด้วย `sendProblem()` ของ `web/api_reply.h` ซึ่งส่ง `error` เป็นภาษาอังกฤษคู่กับ `code` หนึ่งรหัสมีข้อความเดียว
  ห้ามใส่ข้อความจาก client ใน `Problem`

## ขอบเขตข้อมูลและการคอมไพล์

- `include/config.h` ประกาศ instance ร่วมของ application ไว้จุดเดียว นิยาม `Configuration config`
  ยังคงอยู่ใน `main.cpp` เพราะการย้ายไป `config.cpp` ทำให้เกิด global constructor แยกอีกตัว
  การประกาศร่วมไม่ได้เปลี่ยนสิทธิ์การเขียนหรือเพิ่มการล็อกค่าขณะรัน
- `include/network/aprs_is.h` เป็น API สำหรับอ่านสถานะและเขียนบรรทัด ส่วน socket อยู่ภายใน
  `network/link.cpp` เก็บ handshake และการรับข้อมูลใน network task ตามเดิม
- `include/commands/text.h` และ `include/radio/power.h` ให้ส่วนอื่นใช้ฟังก์ชันข้อความและกำลังส่ง
  โดยไม่ต้องดึง application ทั้งหมดเข้ามา header เดิมยังส่งต่อคำประกาศเพื่อรักษาความเข้ากันได้
- การจัดวางไฟล์อาจเปลี่ยนลำดับที่ linker วาง global object แม้ตัวฟังก์ชันเหมือนเดิม
  เมื่อย้ายไฟล์ที่มี `RTC_DATA_ATTR` ตรวจที่อยู่จริงของ `msgID`, ตัวนับและตารางจาก ELF
  และตรวจลำดับการเริ่มต้น `main.cpp` กับ `webservice.cpp` ใน linker map เสมอ

## เงื่อนไขของ build ใน `#if`

โค้ดใน function body อ่านเป็นเส้นทางเดียว: ใช้ค่าคงที่ใน `include/core/features.h`, `FW_HAS_...` ของ profile,
stub ว่างแบบ inline หรือ `secondRadio()` เงื่อนไขระดับไฟล์ (include, ประกาศ, ตาราง, นิยามทั้งก้อน) ใช้ได้
เมื่อค่าคงที่แทนไม่ได้ ชั้นทั่วไปไม่รู้จัก feature: สิ่งที่อยู่นอกชั้นส่งเข้ามาเป็นข้อมูล เช่น `ExternalUart` ที่ `main.cpp`
ส่งให้ `initUarts()` `tests/domain_layout` จำกัดจำนวนเงื่อนไขของ key ที่ล้างแล้ว และห้าม `src/bus` เอ่ยถึงโมเด็ม

ตารางนี้นับ `src`, `include` และ `lib/LibAPRS_LoRa` ณ commit `3cb3d22` ไม่นับ include guard และ profile ใน
`include/board/profiles/` เลขบรรทัดจะเลื่อนตามการแก้โค้ด

| key (จำนวน) | ไฟล์:บรรทัด | เหตุที่ยังอยู่ |
|---|---|---|
| `RF2` (47) | `include/config/second_radio.h:6`, `include/core/features.h:30` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `include/config.h:166,274` | layout ของ struct |
|  | `src/commands/setting_commands.cpp:378` | offsetof ของ rf1 ซึ่งไม่มีใน struct เมื่อปิด RF2 |
|  | `src/config/json_fields.cpp:657` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
|  | `src/radio/setup.cpp:34` | ตารางที่อ้าง APRS_init2 ซึ่ง library ประกาศเฉพาะ RF2 |
|  | `src/config/groups.cpp:17,55`, `src/config/json_fields.cpp:193,203,232,257,294,316,369,492`, `src/settings/digi.cpp:30`, `src/settings/igate.cpp:32`, `src/settings/message.cpp:14`, `src/settings/telemetry.cpp:20`, `src/settings/tracker.cpp:20`, `src/settings/weather.cpp:26` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/aprs/station.cpp:20`, `src/aprs/telemetry.cpp:97`, `src/aprs/tx.cpp:195`, `src/aprs/weather_report.cpp:32` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
|  | `lib/LibAPRS_LoRa/LibAPRS.cpp:13,32,96,131,173,188,193,198,213,247,341,465,473`, `lib/LibAPRS_LoRa/LibAPRSesp.h:84`, `lib/LibAPRS_LoRa/radio_init.cpp:297,315,326`, `lib/LibAPRS_LoRa/radio_internal.h:125,142`, `lib/LibAPRS_LoRa/radio_rf2.cpp:3` | โค้ด driver ใน lib/LibAPRS_LoRa (ยังไม่ได้ทำ) |
| `OLED` (41) | `include/display/present.h:5,14` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/display/driver.cpp:1`, `src/display/driver.h:5`, `src/main.cpp:155`, `include/board/i2c.h:16` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/board/i2c.cpp:19,58,93,120`, `src/board/i2c_recovery.cpp:29,48,87,115,125`, `src/config/defaults.cpp:312` | ยังไม่ได้ทำ: การจัดการบัสของจอบน I2C และค่าตั้งต้น |
|  | `src/display/boot.cpp:33,258,284`, `src/display/popup.cpp:30,42,401`, `src/display/runtime.cpp:19,44,55,77,95,138,181,202,226`, `src/display/screens/gps.cpp:60`, `src/display/screens/last_heard.cpp:20`, `src/display/screens/packet_count.cpp:21`, `src/display/screens/radio.cpp:41`, `src/display/screens/sensors.cpp:22`, `src/display/screens/statistics.cpp:27`, `src/display/screens/system.cpp:32`, `src/display/screens/wifi.cpp:21`, `src/display/warning.cpp:11,42` | ยังไม่ได้ทำ: จอสองชนิดใช้ API คนละ type ส่วนใหญ่อยู่ใน function เดียวกัน ต้องแยก function พร้อมงานจอ |
| `FW_HAS_DISPLAY` (25) | `include/main.h:262` | ข้อมูล logo ใน header: ยังไม่ได้ทำ |
|  | `src/config/groups.cpp:77`, `src/settings/system.cpp:106,136` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/display/compass.h:5`, `src/display/fonts.h:5`, `src/display/queue_internal.h:6`, `src/display/ui.h:15` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/display/boot.cpp:279,298` | ยังไม่ได้ทำ |
|  | `src/display/compass.cpp:4`, `src/display/fonts.cpp:4`, `src/display/popup.cpp:3`, `src/display/queue.cpp:4`, `src/display/runtime.cpp:13,156`, `src/display/screens/gps.cpp:3`, `src/display/screens/last_heard.cpp:3`, `src/display/screens/packet_count.cpp:3`, `src/display/screens/radio.cpp:3`, `src/display/screens/sensors.cpp:3`, `src/display/screens/statistics.cpp:3`, `src/display/screens/system.cpp:3`, `src/display/screens/wifi.cpp:3`, `src/display/warning.cpp:3` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
| `FW_HAS_AXP2101` (21) | `include/board/profile.h:72` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/main.cpp:74`, `src/sensors/i2c/axp2101.cpp:4`, `src/sensors/i2c/axp2101.h:16`, `include/board/pmu.h:5`, `include/board/pmu_bus.h:13,25`, `include/board/power.h:10` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/app/power_lifecycle.cpp:295,477,575`, `src/board/battery_voltage.cpp:11`, `src/board/pmu_bus.cpp:4`, `src/board/pmu_rails.cpp:11`, `src/board/power.cpp:15,223`, `src/display/screens/system.cpp:125,189`, `src/sensors/binding.cpp:19,35`, `src/sensors/sensor.cpp:99` | ยังไม่ได้ทำ: งาน PMU/แหล่งจ่าย รอเจ้าของโดเมน |
| `PPPOS` (17) | `include/core/features.h:18` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `include/config.h:474` | layout ของ struct |
|  | `include/network/ppp_link.h:6`, `include/network/ppp_uart.h:7` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/commands/setting_commands.cpp:299`, `src/config/groups.cpp:65`, `src/config/json_fields.cpp:445`, `src/settings/hardware.cpp:138,174` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/network/ppp_control.h:5` | ประกาศของจริงคู่กับ stub ว่าง (ต้นทางของ API นั้น) |
|  | `src/network/ppp.cpp:3` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/config/defaults.cpp:27`, `src/config/json_fields.cpp:647`, `src/config/serial_settings.cpp:31`, `src/web/api_about.cpp:62` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
|  | `src/network/events.cpp:37`, `src/network/wifi.cpp:228` | ยังไม่ได้ทำ: โค้ด PPP ที่ยังอยู่ใน network ควรย้ายไป src/network/ppp |
| `ST7735_160x80` (17) | `include/display/present.h:5` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/display/driver.h:47`, `src/display/popup_layout.h:81`, `src/main.cpp:163` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/settings/system.cpp:110` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/board/i2c_recovery.cpp:90` | ยังไม่ได้ทำ: การจัดการบัสของจอ |
|  | `src/display/boot.cpp:8,162,291`, `src/display/screens/gps.cpp:211`, `src/display/screens/last_heard.cpp:130`, `src/display/screens/packet_count.cpp:127`, `src/display/screens/radio.cpp:113`, `src/display/screens/sensors.cpp:85`, `src/display/screens/statistics.cpp:105`, `src/display/screens/system.cpp:140`, `src/display/screens/wifi.cpp:102` | ยังไม่ได้ทำ: จอสองชนิดใช้ API คนละ type ส่วนใหญ่อยู่ใน function เดียวกัน ต้องแยก function พร้อมงานจอ |
| `FW_HAS_AXP152` (17) | `include/board/profile.h:75` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/main.cpp:76`, `include/board/pmu.h:10`, `include/board/pmu_bus.h:13,19,25`, `include/board/power.h:8` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/app/power_lifecycle.cpp:315`, `src/board/pmu_bus.cpp:4,11`, `src/board/power.cpp:15,32,111,399,424,457,488` | ยังไม่ได้ทำ: งาน PMU/แหล่งจ่าย รอเจ้าของโดเมน |
| `MQTT` (16) | `include/core/features.h:6` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `include/config.h:502` | layout ของ struct |
|  | `src/network/mqtt_link.h:5`, `include/network/mqtt.h:3` | ประกาศของจริงคู่กับ stub ว่าง (ต้นทางของ API นั้น) |
|  | `src/main.cpp:53,431` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/commands/setting_commands.cpp:320`, `src/config/groups.cpp:46`, `src/config/json_fields.cpp:467`, `src/settings/hardware.cpp:76`, `src/web/api_settings.cpp:79` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/network/mqtt.cpp:3`, `src/settings/mqtt.cpp:4` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/aprs/task.cpp:53`, `src/aprs/weather_report.cpp:26`, `src/config/defaults.cpp:12` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
| `LOG_FILE` (15) | `include/core/features.h:12` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/web/log_page.h:11`, `include/commands/log_commands.h:8`, `include/storage/log.h:5` | ประกาศของจริงคู่กับ stub ว่าง (ต้นทางของ API นั้น) |
|  | `src/storage/log_format.h:3` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/commands/setting_commands.cpp:296`, `src/config/groups.cpp:74`, `src/settings/system.cpp:80,133` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/commands/log_commands.cpp:1`, `src/storage/log.cpp:3`, `src/storage/log_format.cpp:1`, `src/storage/log_ring.cpp:1`, `src/storage/log_store.cpp:1`, `src/web/log_page.cpp:1` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
| `SSD1306_72x40` (15) | `src/display/driver.h:9,24`, `src/display/popup_layout.h:143` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/display/boot.cpp:63,264`, `src/display/screens/gps.cpp:24,61`, `src/display/screens/last_heard.cpp:21`, `src/display/screens/packet_count.cpp:22`, `src/display/screens/radio.cpp:42`, `src/display/screens/sensors.cpp:23`, `src/display/screens/statistics.cpp:28`, `src/display/screens/system.cpp:33`, `src/display/screens/wifi.cpp:22`, `src/display/warning.cpp:19` | ยังไม่ได้ทำ: จอสองชนิดใช้ API คนละ type ส่วนใหญ่อยู่ใน function เดียวกัน ต้องแยก function พร้อมงานจอ |
| `BLUETOOTH` (14) | `include/core/features.h:24` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/web/api_dashboard.cpp:38`, `include/config.h:148` | layout ของ struct |
|  | `include/commands/bt.h:6` | ประกาศของจริงคู่กับ stub ว่าง (ต้นทางของ API นั้น) |
|  | `src/main.cpp:266` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/commands/setting_commands.cpp:107`, `src/config/groups.cpp:50`, `src/config/json_fields.cpp:427`, `src/settings/hardware.cpp:79`, `src/settings/wifi.cpp:83,149` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/commands/bt.cpp:3` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/config/defaults.cpp:42`, `src/web/api_dashboard.cpp:52` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
| `FW_IS_BUOY` (14) | `include/board/profile.h:93` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/app/input.h:5`, `src/app/power_lifecycle.h:10`, `include/board/battery.h:6`, `include/board/led.h:10` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/config/board_defaults.cpp:179` | ค่าจากโรงงานของบอร์ด |
|  | `src/app/input.cpp:44`, `src/app/power_lifecycle.cpp:661,763`, `src/board/battery.cpp:15,29,79,117`, `src/board/led.cpp:8` | ยังไม่ได้ทำ |
| `FW_HAS_IP5306` (12) | `include/board/profile.h:78` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/drivers/ip5306.cpp:8`, `include/board/i2c.h:14` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/board/bus_pins.cpp:91`, `src/board/i2c.cpp:8,58,100`, `src/board/i2c_recovery.cpp:8,32,51,118,129` | ยังไม่ได้ทำ: งาน PMU/แหล่งจ่าย รอเจ้าของโดเมน |
| `SDCARD` (11) | `include/core/features.h:37` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/web/api_dashboard.cpp:19`, `src/web/api_files.cpp:18`, `include/storage/sd.h:3` | include หรือประกาศที่ต้องมี library/type ของ feature |
|  | `src/storage/sd.cpp:3` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/main.cpp:136`, `src/web/api_dashboard.cpp:71`, `src/web/api_files.cpp:29,76,124,197` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
| `BOARD_HAS_PSRAM` (9) | `src/app/packet_storage.cpp:15,28`, `src/config/persistence.cpp:69`, `src/settings/pins.h:21`, `src/weather/adapter.cpp:43`, `src/web/api_dashboard.cpp:152`, `include/aprs/history.h:13,21`, `include/aprs/tx.h:5` | ขนาดตามหน่วยความจำของบอร์ด (capacity, ที่จอง): ยังไม่ได้ทำ รวมเป็นค่าคงที่เดียว |
| `PCF85063` (8) | `src/drivers/pcf85063.cpp:7` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/board/boot.cpp:9,47`, `src/gnss/clock.cpp:6,21`, `src/network/wifi.cpp:31,551`, `include/board/boot.h:5` | ยังไม่ได้ทำ: ใส่ stub ใน pcf85063.h ได้ |
| `STRIP_PIN` (6) | `src/board/bus_pins.cpp:118`, `src/gnss/task.cpp:156,279`, `src/main.cpp:82,84,123` | ยังไม่ได้ทำ: pixel ของบอร์ดควรมาจาก profile (FW_HAS_PIXELS) |
| `FW_HAS_FAN` (5) | `include/board/profile.h:84` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/board/fan_pwm.cpp:4`, `src/sensors/fan.cpp:14` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/web/api_dashboard.cpp:81` | helper คู่จริง/ว่าง: อ่าน field หรือเรียก library ที่ไม่มีเมื่อปิด feature |
|  | `src/sensors/ntc.cpp:10` | ยังไม่ได้ทำ |
| `NO_WIREGUARD` (4) | `include/core/features.h:43` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/config/groups.cpp:43` | ตารางของค่าที่บันทึก, AT, JSON และหน้าเว็บ (layout ของ settings) |
|  | `src/network/wireguard_vpn.cpp:12`, `src/settings/vpn.cpp:4` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
| `SH1106` (4) | `src/display/driver.cpp:17,56`, `src/display/driver.h:18`, `src/main.cpp:156` | driver ของจออีกตระกูล: object และ library คนละ type |
| `NV3022B3` (4) | `src/display/boot.cpp:16`, `src/display/driver.h:47,61`, `src/main.cpp:163` | รุ่นของ panel: คำสั่งตั้งค่าของ driver จอ |
| `FW_HAS_ENCODER` (4) | `include/board/profile.h:87` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/app/encoder.cpp:4`, `src/app/encoder.h:7` | ทั้งไฟล์ถูกตัดออก (driver หรือโค้ดที่ต้องมี library) |
|  | `src/app/input.cpp:157` | ยังไม่ได้ทำ |
| `BUOY` (2) | `include/board/profile.h:55,61` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
| `FW_HAS_PIXELS` (2) | `include/board/profile.h:90` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/main.cpp:82` | include หรือประกาศที่ต้องมี library/type ของ feature |
| `FW_HAS_BATTERY_ADC` (2) | `include/board/profile.h:81` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/sensors/binding.cpp:22` | ยังไม่ได้ทำ |
| `LORA_TRACKER` (2) | `include/board/profile.h:13` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/config/board_defaults.cpp:115` | ค่าจากโรงงานที่ไม่ใช่ hardware (ตามแผน board profiles) |
| `NAWS4` (2) | `include/board/profile.h:45` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/config/board_defaults.cpp:132` | ค่าจากโรงงานที่ไม่ใช่ hardware (ตามแผน board profiles) |
| `BV5DJ_BOARD` (2) | `include/board/profile.h:47` | ต้นทาง: ค่าคงที่หรือค่าตั้งต้นของ key |
|  | `src/config/board_defaults.cpp:174` | ค่าจากโรงงานที่ไม่ใช่ hardware (ตามแผน board profiles) |

ชั้นทั่วไปที่ยังรู้จัก feature (`include/core/features.h` เป็นต้นทางโดยตั้งใจ):

- bus: ไม่มี
- config: `config.h` (field ของ RF2, PPPOS, MQTT, BLUETOOTH), `defaults.cpp`, `groups.cpp`, `json_fields.cpp`,
  `serial_settings.cpp` (PPPOS อ่าน UART ของโมเด็ม), `board_defaults.cpp` (BUOY และชื่อบอร์ดสามชื่อ)
- board: `bus_pins.cpp` (IP5306, STRIP_PIN), `i2c.cpp` และ `i2c_recovery.cpp` (OLED/ST7735, IP5306), `power.cpp`,
  `pmu_bus.cpp`, `pmu_rails.cpp`, `battery_voltage.cpp` (AXP), `battery.cpp` และ `led.cpp` (BUOY), `boot.cpp` (PCF85063),
  `fan_pwm.cpp` (FAN ทั้งไฟล์)

key ของชิป, ESP-IDF และ toolchain (เลือกโค้ดที่อีกชิปหรือรุ่น library คอมไพล์ไม่ได้ แต่ละที่เป็นโค้ดคนละส่วน):

| key (จำนวน) | ไฟล์:บรรทัด |
|---|---|
| `ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED` (1) | `src/board/adc_driver.cpp:34` |
| `ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED` (1) | `src/board/adc_driver.cpp:43` |
| `ARDUINO_ARCH_ESP32` (1) | `src/settings/pins.h:52` |
| `ARDUINO_USB_CDC_ON_BOOT` (6) | `src/board/bus_pins.cpp:14,126`, `src/bus/uart.cpp:574,675`, `src/config/defaults.cpp:272`, `include/bus/serial_target.h:11` |
| `ARDUINO_USB_DFU_ON_BOOT` (2) | `src/board/bus_pins.cpp:14,126` |
| `ARDUINO_USB_MODE` (3) | `src/board/bus_pins.cpp:14,126`, `src/bus/uart.cpp:689` |
| `ARDUINO_USB_MSC_ON_BOOT` (2) | `src/board/bus_pins.cpp:14,126` |
| `CONFIG_ADC_ONESHOT_FORCE_USE_ADC2_ON_C3` (1) | `src/board/adc_driver.cpp:23` |
| `CONFIG_ESPTOOLPY_FLASHMODE_QIO` (1) | `src/settings/pins.h:16` |
| `CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND` (2) | `lib/LibAPRS_LoRa/LibAPRS.cpp:2,149` |
| `CONFIG_FREERTOS_UNICORE` (3) | `src/board/digital_input.cpp:10,165`, `src/board/ipc_stack.cpp:31` |
| `CONFIG_IDF_TARGET_ESP32` (18) | `src/board/adc_driver.cpp:59`, `src/board/tsens.cpp:16,78,91,92`, `src/commands/bt.cpp:8,18,50`, `src/commands/setting_commands.cpp:114`, `src/config/defaults.cpp:48`, `src/config/json_fields.cpp:434`, `src/main.cpp:266`, `src/settings/pins.h:52`, `src/settings/wifi.cpp:90,99,122,136`, `include/config.h:156` |
| `CONFIG_IDF_TARGET_ESP32C3` (3) | `src/board/adc_driver.cpp:23`, `src/settings/pins.h:36`, `lib/LibAPRS_LoRa/LibAPRS.cpp:38` |
| `CONFIG_IDF_TARGET_ESP32C6` (3) | `src/bus/i2c.cpp:65`, `src/settings/pins.h:40`, `lib/LibAPRS_LoRa/LibAPRS.cpp:38` |
| `CONFIG_IDF_TARGET_ESP32S3` (4) | `src/config/boot.cpp:8,21`, `src/settings/pins.h:44`, `lib/LibAPRS_LoRa/LibAPRS.cpp:40` |
| `CONFIG_SPIRAM_BOOT_INIT` (1) | `src/app/packet_storage.cpp:28` |
| `CONFIG_SPIRAM_MODE_OCT` (1) | `src/settings/pins.h:27` |
| `CONFIG_SPIRAM_USE_CAPS_ALLOC` (1) | `src/app/packet_storage.cpp:28` |
| `CONFIG_SPIRAM_USE_MALLOC` (1) | `src/app/packet_storage.cpp:28` |
| `ESP_ARDUINO_VERSION` (3) | `src/bus/uart.cpp:28,160`, `include/bus/serial_target.h:18` |
| `ESP_IDF_VERSION` (1) | `src/bus/i2c.cpp:32` |
| `ESP_IDF_VERSION_VAL` (1) | `src/bus/i2c.cpp:32` |
| `MBEDTLS_MD5_ALT` (1) | `include/main.h:152` |
| `SOC_HP_I2C_NUM` (1) | `src/bus/i2c.cpp:36` |
| `SOC_I2C_NUM` (3) | `src/bus/i2c.cpp:33`, `src/config/json_fields.cpp:377,752` |
| `SOC_PM_SUPPORT_RTC_SLOW_MEM_PD` (1) | `src/app/power_lifecycle.cpp:566` |
| `SOC_TEMP_SENSOR_SUPPORTED` (6) | `src/board/tsens.cpp:9,16,40,78,91,103` |
| `SOC_UART_HP_NUM` (1) | `src/bus/uart.cpp:28` |
| `SOC_UART_LP_NUM` (1) | `src/bus/uart.cpp:160` |
| `SOC_UART_NUM` (3) | `src/bus/uart.cpp:28`, `src/config/json_fields.cpp:397,757` |
| `USB_INT_PHY0_DM_GPIO_NUM` (1) | `src/board/bus_pins.cpp:125` |
| `__XTENSA__` (12) | `src/app/diag.cpp:28`, `src/app/maintenance.cpp:55`, `src/app/power_lifecycle.cpp:6,207,565,578,593,649`, `src/app/task_lifecycle.cpp:15,33`, `include/board/boot_pin.h:4`, `include/main.h:241` |
| `__cplusplus` (8) | `src/network/wireguard_vpn.cpp:34,222`, `include/main.h:147,166`, `include/webservice.h:41,46`, `include/wireguard_vpn.h:5,53` |
| `__has_include` (3) | `src/board/digital_input.cpp:13,110`, `src/settings/pins.h:4` |
| `configSUPPORT_STATIC_ALLOCATION` (7) | `src/board/adc.cpp:27,53,72,331`, `src/board/tsens.cpp:16,78,91` |
| `configUSE_MUTEXES` (7) | `src/board/adc.cpp:27,53,72,331`, `src/board/tsens.cpp:16,78,91` |

ชื่อบอร์ด (ที่เดียวต่อชื่อ คือสายเลือก profile):

| key (จำนวน) | ไฟล์:บรรทัด |
|---|---|
| `APRS_LORA_DONGLE` (1) | `include/board/profile.h:43` |
| `APRS_LORA_HT` (1) | `include/board/profile.h:41` |
| `ESP32C3_MINI` (1) | `include/board/profile.h:15` |
| `ESP32_C6_DEVKIT` (1) | `include/board/profile.h:9` |
| `ESP32_DIY_LoRa_GPS` (1) | `include/board/profile.h:29` |
| `ESP32_SH1106` (1) | `include/board/profile.h:19` |
| `HELTEC_HTIT_TRACKER` (1) | `include/board/profile.h:39` |
| `HELTEC_V3_GPS` (1) | `include/board/profile.h:37` |
| `HT_CT62` (1) | `include/board/profile.h:11` |
| `OWN_BOARD` (1) | `include/board/profile.h:49` |
| `TTGO_LORA32_V1` (1) | `include/board/profile.h:21` |
| `TTGO_LORA32_V1_6` (1) | `include/board/profile.h:23` |
| `TTGO_LORA32_V21` (1) | `include/board/profile.h:25` |
| `TTGO_T1` (1) | `include/board/profile.h:17` |
| `TTGO_T_Beam_V1_2` (1) | `include/board/profile.h:27` |
| `T_BEAM_S3_1W` (1) | `include/board/profile.h:35` |
| `T_BEAM_S3_BPF` (1) | `include/board/profile.h:33` |
| `T_BEAM_S3_SUPREME` (1) | `include/board/profile.h:31` |

ค่าปรับแต่ง, debug และ `#if 0` (ยังไม่ได้ตรวจว่ารวมได้หรือไม่):

| key (จำนวน) | ไฟล์:บรรทัด |
|---|---|
| `BOOT_PIN` (1) | `include/board/boot_pin.h:3` |
| `CORE_DEBUG_LEVEL` (4) | `src/config/boot.cpp:71`, `src/config/defaults.cpp:271`, `src/network/wifi.cpp:355,540` |
| `CUSTOM_FRAME_SIZE` (1) | `lib/LibAPRS_LoRa/AX25.h:15` |
| `DEBUG` (3) | `src/storage/log.cpp:188,194,205` |
| `KISS_RX_WITH_FCS` (3) | `lib/LibAPRS_LoRa/KISS.cpp:6,47`, `lib/LibAPRS_LoRa/KISS.h:7` |
| `PKGLISTSIZE` (1) | `include/aprs/history.h:20` |
| `TLMLISTSIZE` (1) | `include/aprs/history.h:12` |
| `VHF` (1) | `include/board/profiles/aprs_lora_dongle.h:12` |
| `WG_CLIENT_PRIVATE_KEY` (1) | `src/network/wireguard_vpn.cpp:48` |
| `WG_PEER_PUBLIC_KEY` (1) | `src/network/wireguard_vpn.cpp:48` |
| `_PROTOCOL_KISS` (1) | `lib/LibAPRS_LoRa/KISS.h:1` |

## วิทยุ RF1 และ RF2

`taskAPRSPoll` ใน `src/radio/poll.cpp` เรียก `APRS_poll()` ทุก 10 ms หนึ่งรอบทำงานของทั้งสองวิทยุ
ภายใต้ `radioMutex` ไฟล์ในตารางอยู่ที่ `lib/LibAPRS_LoRa/`

task ที่แก้ settings ของวิทยุเขียนผ่าน `fw::settings::Edit` เท่านั้น ไม่ต้องสั่งตั้งชิป ใช้ได้ทั้ง AT, หน้าเว็บ,
API, LoadCFG และ Factory `taskAPRSPoll` เห็น generation ใหม่ผ่าน `src/radio/setup.h` แล้วเทียบ `RadioConfig`
กับชุดที่ตั้งชิปครั้งล่าสุด เมื่อค่านิ่ง 300 ms หรือครบ 1 วินาที จะส่งเฟรมที่วิทยุรับไว้แล้วให้หมด จากนั้นเรียก
`APRS_init()` ด้วยสำเนาของค่าที่เทียบ ซึ่งมีที่เก็บประจำเพื่อให้ตั้งชิปได้แม้ heap เหลือน้อย การตั้งชิปแต่ละครั้งถามชิปก่อน ถ้าไม่ตอบภายใน 20 ms จะเลิกและลองใหม่หลัง 1, 2, 5, 10 แล้วทุก 30 วินาที (SX127x ให้ RadioLib หาเอง ราว 160 ms) งานนี้ยังรอชิปและ mutex จึงห้ามรันใน task ของ AsyncTCP

ก่อนส่งเฟรมให้วิทยุ `pkgTxSend()` ต้องถือ `fw::radio::SameSettings` ซึ่งเป็นจริงเมื่อค่าที่เก็บตรงกับชิป และกัน
ไม่ให้ทั้งสองเปลี่ยนจนวิทยุได้เฟรมครบ ระหว่างเปลี่ยนค่า packet รออยู่ใน `txQueue` `/api/v1/radio` บอกว่ากำลังรอ
ด้วย `radio_pending`

ถ้าค่าใหม่ยังไม่เข้ากันทั้งชุดตามกฎใน `src/settings/radio.cpp` ชิปจะใช้ค่าเดิมต่อไป การรอนี้อาจไม่จบเอง
คิวส่งจึงถาม `setupHeld()` และปฏิบัติต่อวิทยุนั้นเหมือนวิทยุที่ล้มเหลว ค่าที่ชิปใช้อยู่แล้วตั้งแต่ก่อนหน้าไม่นับว่าผิด

`include/board/profile.h` เลือก profile ของบอร์ดจาก `include/board/profiles/` ตาม flag ของ env และเป็นที่เดียวที่เลือก
ด้วยชื่อบอร์ด profile ถือชื่อ ขาที่ต่อบนบอร์ด รุ่นชิปวิทยุ และ `FW_HAS_...` ของส่วนที่ต้องมีโค้ดเฉพาะ
ขาที่ผู้ใช้ตั้งเองได้เป็นค่าตั้งต้นของเครื่องใหม่ โค้ดขณะรันอ่านจาก settings เท่านั้น ขาของชิ้นส่วนที่ติดบนบอร์ดถาวรและ
ไม่มีใน settings เช่น LED, ADC ของแบตเตอรี่, encoder และ SD card อ่านจาก profile โดยตรง ขาที่ผู้ใช้ห้ามใช้อยู่ใน
`taken`, `notSerial` และ `notAnalog` ซึ่ง `src/board/bus_pins.cpp` ใช้ตรวจ วิธีเพิ่มบอร์ดอยู่ใน `README.md` และ
`tests/board_profile` ตรวจว่าทุก env ได้ profile เดียวที่ถูกต้อง

ส่วน `drive` ใน profile เป็นที่เดียวที่บอกว่าบอร์ดมี PA หลังชิปหรือไม่ พร้อมกำลังของชิปจากโรงงาน กำลังสูงสุด
และเส้นโค้งของกำลังขาออก ช่วงของ setting, การโหลดไฟล์ และการตั้งชิปใช้ค่าสูงสุดนี้
จอใช้ `radioOutput()` จาก `include/board/radio_drive.h` เพื่อแสดงผลเท่านั้น env ใหม่ต้องเพิ่มแถวใน `tests/radio_drive` ด้วย

| ไฟล์ | เจ้าของและหน้าที่ |
|---|---|
| `LibAPRS.cpp` | lock, `RadioSlot`, SPI และ object อื่นที่มี constructor, `RadioRestoreGuard`, การ scan CAD, API ส่ง packet, HDLC และ `APRS_poll()` |
| `radio_rf1.cpp` | settings, `RadioRx`, state machine, ISR, FIFO worker, การส่งแบบรอจนจบ, การทิ้งเฟรมที่รอ และ `pollRf1()` ของ RF1 |
| `radio_rf2.cpp` | ชุดเดียวกันของ RF2 รวมเฟรมที่รอส่ง, `rf2TxActive`, `rf2TxDone` และ `pollRf2()` |
| `radio_init.cpp` | `APRS_init()`, `APRS_init2()`, การตรวจว่าชิปตอบ และการแยก error code ของ RadioLib |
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

Close รับได้ทุกสถานะและไปที่ Off ผู้เรียกต้องไม่ปิดวิทยุที่กำลังส่ง `APRS_init2()` จึงคืนค่าทันที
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

ดู [ขนาด stack และสิ่งที่ต้องวัดบนบอร์ด](benchmarks/phase5-radio-machine.md)
และ [ผลทดสอบ RF และ FIFO เดิมบน T-Beam 1W กับ QEMU](benchmarks/phase3-radio-rx.md)

## ระยะถัดไป

ดู [เป้าหมาย ลำดับงาน และเกณฑ์ตรวจรับ](firmware-roadmap.md) สำหรับสถานะล่าสุด

อย่าแยกฟังก์ชันย่อยเพียงเพื่อลดบรรทัดในไฟล์ โดยเฉพาะลูปต่อไบต์และต่อบิต
การเปลี่ยนสูตรเซ็นเซอร์ นโยบายคิว เวลา retry และรูปแบบ packet ควรตรวจแยกจากงานจัดโครงสร้าง

## บันทึกการย้ายระยะแรกและระยะที่สอง

ส่วนต่อจากนี้เป็นบันทึกของการย้าย ชื่อไฟล์ `.inc` และกติกาของไฟล์เหล่านั้นใช้เฉพาะช่วงนั้น
ปัจจุบันไม่มี `.inc` ใน `src/`

### แผนที่ไฟล์ระยะแรก

ระยะแรกเริ่มจากชุดรวม PR #26–44 ที่ `a9645f0` ระยะที่สองต่อจาก `88dd884`
ข้อมูลจากสองระยะนี้เก็บไว้เพื่อตรวจย้อนกลับและอธิบายเงื่อนไขที่ใช้วัดในตอนนั้น

```text
src/
  main.cpp
  aprs/
    packet_type.h
    packet_type.cpp
  board/
    power.cpp
  config/
    init.cpp
  display/
    display.inc
    compass.inc
    popup.inc
    screens/
      statistics.inc
      last_heard.inc
      packet_count.inc
      system.inc
      wifi.inc
      radio.inc
      sensors.inc
      gps.inc
  gnss/
    task.inc
  storage/
    log.inc
```

ผังนี้แสดงเฉพาะไฟล์ที่เกี่ยวข้องกับการย้ายครั้งแรก การอ่านและบันทึกค่าลงไฟล์
อยู่ใน `src/config/file.cpp` และ `src/config/json_fields.cpp`

| งาน | จุดเริ่มอ่าน | ขอบเขตและผู้ถือครองข้อมูล |
|---|---|---|
| เริ่มและหยุดระบบ | `src/main.cpp` | `setup()`, `loop()`, การสร้าง task และ queue รวมถึงอายุของ global object เดิม |
| การจำแนก APRS | `src/aprs/packet_type.cpp` | `uint16_t pkgType(const char *) noexcept` คืนชุด flag ของ firmware แยกจากเมธอด `ParseAPRS::pkgType` ที่คืน `uint8_t` |
| ค่าตั้งต้น | `src/config/defaults.cpp`, `src/config/board_defaults.cpp` | `defaultConfig()` ใช้ `Configuration config` ตัวเดียวกับ web และ AT โดยนิยาม object ที่เดิมใน `main.cpp` |
| พลังงาน | `src/board/power.cpp` | `setupPower()`, `PowerOn()`, `PowerOff()` ใช้ PMU และ I2C เดิม บัสและขา IRQ ของ PMU อยู่ใน profile ของบอร์ด (`include/board/profiles/`) |
| จอ | `src/display/display.inc` | รวมส่วนวาดจอเมื่อเปิด OLED หรือ ST7735 ใช้ display และคิวเดิม แต่ละหน้ามีไฟล์ของตัวเอง |
| GNSS | `src/gnss/task.inc` | `taskGPS()`, `gnssPrepareUart()` และ `gnssStartTask()` ใช้ UART และ parser ชุดเดิม |
| บันทึกข้อมูล | `src/storage/log.inc` | กลุ่ม log ของ tracker, IGate, Digi และ weather อยู่ภายใต้ `LOG_FILE` |

### กติกาการแยกระยะแรกและระยะที่สอง

- ใช้ `.cpp` เมื่อแยกคอมไพล์ได้โดยมีขอบเขตข้อมูลชัดเจน ไฟล์ `.inc` เป็นส่วนภายในของ
  translation unit เดิม ให้ include เพียงครั้งเดียวจากจุดเดิมใน `main.cpp`
  ส่วนย่อยของจอให้ผ่าน `display.inc` เท่านั้น การแก้ `.inc` ยังคอมไพล์ `main.cpp` ใหม่
- คงชื่อฟังก์ชันและ linkage ในระยะแรก สำหรับ API ใหม่ในอนาคตให้ใช้ namespace ตาม domain
  เช่น `fw::aprs` และ `fw::board` โดยแยกการเปลี่ยนชื่อจากการย้ายไฟล์
- เก็บ `pkgTxSend`, `sendQueuedInternet`, `suppressDigi` และ `prepareRxMessage` ร่วมกับ
  `taskAPRS` เพื่อให้ compiler เห็น implementation ทั้งหมด คง telemetry store กับผู้เรียก
  การทดลองแยก store เพิ่ม conditional branch ใน `dispWindow` บน T-Beam S3
- คงขอบเขตวิทยุใน `lib/LibAPRS_LoRa/` รวมถึง AX.25, KISS, DSP และ Radio HAL
  รักษา macro ของบอร์ดและตำแหน่งของ global constructor ไม่สร้าง task, queue หรือ buffer เพิ่มเพื่อจัดไฟล์

### เหตุผลของรายละเอียดที่มีผลต่อ compiler

เมื่อย้าย `pkgType()` ออกเป็นคนละไฟล์ compiler ของผู้เรียกมองไม่เห็นตัวฟังก์ชัน
การทดลองครั้งแรกพบคำสั่งกระโดดเพิ่มหนึ่งจุดใน `taskAPRS()` บน `ttgo-t-beam-v1_2`,
`t_beam_s3_supreme` และ `heltec_htit_tracker` ฟังก์ชันจำแนก packet อ่านข้อมูลผ่าน
ตัวชี้และใช้ฟังก์ชัน C ที่ไม่โยน exception จึงระบุ `noexcept` ทั้งใน header และ implementation
เพื่อให้ผู้เรียกเห็นเงื่อนไขนี้ด้วย หากจะเพิ่มการทำงานที่อาจโยน exception ต้องทบทวนสัญญานี้ก่อน

ชื่อไฟล์สั้นใน `board/pwr.inc`, `gnss/task.inc`, `storage/log.inc` และ `config/init.cpp`
ช่วยควบคุมความยาวข้อความ log เมื่อเปิด debug ใน Arduino-ESP32 รุ่นที่ทดสอบ
`log_printfv()` มีบัฟเฟอร์ 64 ไบต์และอาจใช้ heap เมื่อข้อความรวมชื่อไฟล์กับเลขบรรทัดยาวถึง 64 ไบต์
ตรวจผลหลัง preprocess เมื่อย้ายไฟล์ที่มี log บ่อย โดยใช้ชื่อและบรรทัดจริงเสมอ

### การตรวจระหว่างย้ายและรอบรวม

ในระยะ 5.0a–f ให้ทวน diff, host test และ compile เฉพาะส่วนที่กระทบ
เมื่อย้ายครบแล้วให้ตรวจรวมตามรายการนี้ใน 5.0g เทียบกับฐาน `569f3f6`
แล้วแยกงานแก้ bug เดิมออกเป็น commit ตาม domain

1. เปรียบเทียบกับฐานเดียวกันโดยใช้ environment, toolchain, build flags และ dependencies ชุดเดียวกัน
   เริ่มจาก `t_beam_s3_1w`, `NAWS4-ESP32S3`, `lora-tracker` และเพิ่มบอร์ดเมื่อต้องตรวจเงื่อนไขอื่น
2. ตรวจผล preprocess ของแต่ละบอร์ดโดยอนุญาตให้ชื่อไฟล์และเลขบรรทัดใน log เปลี่ยนตามจริง
   หลีกเลี่ยงการปลอมตำแหน่งด้วย `#line` ตรวจลำดับและจำนวน call, tail call, jump และ branch
   รายฟังก์ชันจาก GCC `-S` รวมทั้งขนาดโค้ดและข้อมูลที่ลิงก์จริงจาก ELF และ map
3. เปรียบเทียบ stack frame ด้วย `-fstack-usage` และตรวจจุดจัดสรรหน่วยความจำ
   ขนาด static RAM ไม่ใช่ค่า peak heap และ stack frame เดี่ยวไม่ใช่ stack สูงสุดของ task
   ใช้ผลวัด hot path บนบอร์ดจริงวิเคราะห์ส่วนต่าง แล้วตรวจงบสะสมจาก workload รวมตามเกณฑ์ข้างต้น
4. รัน host tests และ QEMU สำหรับ logic ที่แยกได้ ตรวจ script ที่อ้าง `src/main.cpp`
   โดยตรงก่อนย้าย callback, queue, smartbeacon, APRS-IS, sensor lifecycle หรือ packet conversion
   ตรวจการแสดงผล เวลา UART, RF และไฟเลี้ยงบน hardware แยกเมื่อมีอุปกรณ์

### ระยะที่สอง จัด implementation ตาม domain

ไฟล์ `src/main.cpp` ประกอบระบบที่ `setup()` ดูแลการนอนและปลุกที่ `loop()` และประสานงาน
`taskSerial()`, `taskAPRS()` กับ `taskNetwork()` จุดเข้าจาก task ไปยังส่วนประมวลผลแบ่งตามตารางนี้
ทุก path ในตารางเริ่มจาก `src/`

| Domain | ไฟล์หลัก | หน้าที่และข้อมูลที่ถือครอง |
|---|---|---|
| `app` | `diag.inc` | อ่าน stack watermark ของ task จาก handle ที่ application สร้าง |
| `aprs` | `packet_type.cpp`, `encoding.cpp`, `parse_*.cpp` | จำแนก packet, จัดรูปแบบ Base91 และพิกัด และถอดข้อมูล APRS |
| `aprs` | `rx.inc`, `tx.inc`, `raw.inc`, `packet.cpp` | สแนปช็อตข้อมูลรับ, คิวส่งและ mutex, ประวัติ Digi ระยะสั้น, บัฟเฟอร์ raw และการประกอบ TNC2 |
| `aprs` | `list.inc`, `telemetry_store.inc`, `telemetry.inc` | จัดการประวัติสถานีและตาราง telemetry ที่จองครั้งเดียวใน `setup()` และประกอบ telemetry |
| `aprs` | `beacon.inc`, `comp.inc`, `position.inc`, `status.inc`, `path.inc`, `weather_report.inc` | การตัดสินใจส่ง beacon, การบีบอัดพิกัดและ Mic-E, ข้อความตำแหน่งและรายงาน |
| `aprs` | `digirepeater.cpp`, `igate.cpp` | ตัดสินเส้นทาง Digi และการส่งต่อระหว่าง RF กับ APRS-IS |
| `board` | `led.cpp`, `power.cpp`, `pmu_rails.cpp` | LED และ Morse บนรุ่นที่รองรับ รวมถึงการจ่ายไฟ ขาและค่าคงที่ของแต่ละบอร์ดอยู่ใน `include/board/profiles/` |
| `commands` | `at_command.cpp`, `text.cpp`, `bt.inc` | การประมวลผล AT, การแยกข้อความ และการเริ่มต้น Bluetooth |
| `config` | `init.cpp`, `config.cpp` | ค่าเริ่มต้น การอ่าน บันทึกและกู้คืนไฟล์ภายใต้ mutex เดิม |
| `display` | `queue.inc`, `display.inc` | คิว popup ของจอและการวาดแต่ละหน้า |
| `drivers` | `ip5306.cpp`, `pcf85063.cpp` | ติดต่อไอซีจ่ายไฟและ RTC บน I2C |
| `gnss` | `task.inc`, `time.inc` | UART, GNSS client, parser และเวลา GPS |
| `messaging` | `message.cpp`, `history.cpp` | การส่งและรับข้อความ ประวัติ ACK และ retry เฉพาะหมายเลขข้อความเก็บใน RTC |
| `network` | `link.inc`, `send.inc`, `wifi.inc`, `ppp.inc`, `mqtt.inc`, `wireguard_vpn.cpp` | อายุของ APRS-IS client การส่งข้อความ การเชื่อมต่อและเหตุการณ์เครือข่าย |
| `radio` | `poll.inc`, `power.cpp` | เรียกวิทยุจาก task และแปลงกำลังส่งเพื่อแสดงผล การควบคุมชิปและ DSP ยังอยู่ใน `lib/LibAPRS_LoRa/` |
| `sensors` | `sensor.cpp`, `weather.cpp` | การอ่านเซ็นเซอร์ สะสมค่าฝนและสร้างข้อมูลสภาพอากาศ |
| `storage` | `log.inc`, `sd.inc` | เขียน log และตรวจสถานะ SD card |
| `web` | `webservice.cpp`, `live.cpp`, `live_queue.h`, `realtime.h`, `assets.cpp`, `api.cpp`, `api_settings.cpp`, `json_object.h`, `request_guard.cpp`, `firmware_upload.cpp` | HTTP, WebSocket, สแนปช็อต RF ล่าสุด อายุของ response และไฟล์ static ที่มี ETag |

ข้อสังเกตตอนย้าย:

- `aprs/encoding.h` เป็น header ภายในสำหรับการเข้ารหัส telemetry ในระยะที่สอง `packet2Raw()`
  และการบีบอัดตำแหน่งคอมไพล์ร่วมกับผู้เรียก การทดลองแยกทั้งหมดไปเป็นอีก translation unit
  เปลี่ยนจำนวน jump ใน packet conversion และเพิ่มการเรียกตัวทำลาย `String` ใน tracker บางบอร์ด

### วิธีตรวจระยะที่สอง

เทียบด้วย `git diff --histogram 88dd884..HEAD` เพื่อให้ Git จับคู่บล็อกเดิมที่ย้ายออกได้ชัด
ตรวจอย่างน้อย `t_beam_s3_1w`, `NAWS4-ESP32S3`, `lora-tracker`, `ttgo-t-beam-v1_2`,
`t_beam_s3_supreme` และ `heltec_htit_tracker` เพื่อครอบคลุม Xtensa, RISC-V, RF2 และจอหลายแบบ
ใช้คำสั่ง compile จริงของทุกไฟล์ใน `src/` จาก `pio run -v` แล้วสร้างผล `-S -fstack-usage`
แยกต่างหาก เทียบสัญลักษณ์ของ `commands/text.cpp`, `radio/power.cpp` และ `aprs/encoding.cpp`
กับผู้เรียกใน `main.cpp` เดิม ตรวจ weak symbol ที่ซ้ำกับ ELF หลัง link ก่อนนับรวม
การใช้ heap ของข้อความ debug ขึ้นกับความยาวข้อความรวมชื่อไฟล์ จึงต้องตรวจผล preprocess ด้วย
