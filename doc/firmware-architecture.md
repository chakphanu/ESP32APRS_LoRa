# โครงสร้างเฟิร์มแวร์ ESP32APRS LoRa

เอกสารนี้กำหนดขอบเขตของการแยก `src/main.cpp` ระยะแรกจากชุดรวม PR #26–44
ที่ `a9645f0` โดยรักษา API ลำดับเริ่มต้นอุปกรณ์ และพฤติกรรมของแต่ละบอร์ด

## แผนที่ไฟล์ระยะแรก

```text
src/
  main.cpp
  aprs/
    packet_type.h
    packet_type.cpp
  board/
    pmu_pins.h
    pwr.inc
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

ผังนี้แสดงเฉพาะไฟล์ที่เกี่ยวข้องกับการย้ายครั้งแรก ไฟล์เดิมอื่น ๆ ยังอยู่ที่เดิม
รวมถึง `src/config.cpp` ซึ่งอ่านและบันทึกค่าลงไฟล์

| งาน | จุดเริ่มอ่าน | ขอบเขตและผู้ถือครองข้อมูล |
|---|---|---|
| เริ่มและหยุดระบบ | `src/main.cpp` | `setup()`, `loop()`, การสร้าง task และ queue รวมถึงอายุของ global object เดิม |
| การจำแนก APRS | `src/aprs/packet_type.cpp` | `uint16_t pkgType(const char *) noexcept` คืนชุด flag ของ firmware แยกจากเมธอด `ParseAPRS::pkgType` ที่คืน `uint8_t` |
| ค่าตั้งต้น | `src/config/init.cpp` | `defaultConfig()` ใช้ `Configuration config` ตัวเดียวกับ web และ AT โดยนิยาม object ที่เดิมใน `main.cpp` |
| พลังงาน | `src/board/pwr.inc` | `setupPower()`, `PowerOn()`, `PowerOff()` ใช้ PMU และ I2C เดิม เก็บ pin ที่ defaults ใช้ร่วมกันใน `board/pmu_pins.h` |
| จอ | `src/display/display.inc` | รวมส่วนวาดจอเมื่อเปิด OLED หรือ ST7735 ใช้ display และคิวเดิม แต่ละหน้ามีไฟล์ของตัวเอง |
| GNSS | `src/gnss/task.inc` | `taskGPS()`, `gnssPrepareUart()` และ `gnssStartTask()` ใช้ UART และ parser ชุดเดิม |
| บันทึกข้อมูล | `src/storage/log.inc` | กลุ่ม log ของ tracker, IGate, Digi และ weather อยู่ภายใต้ `LOG_FILE` |

## กติกาการแยก

- จัดกลุ่มตามหน้าที่ ใช้ชื่อไฟล์แบบ `snake_case` เก็บ header ภายในใกล้ implementation
  และเก็บสัญญาที่หลาย domain ใช้ร่วมกันไว้ใน `include/` หลีกเลี่ยงการเพิ่ม global ไว้ใน header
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

## เหตุผลของรายละเอียดที่มีผลต่อ compiler

เมื่อย้าย `pkgType()` ออกเป็นคนละไฟล์ compiler ของผู้เรียกมองไม่เห็นตัวฟังก์ชัน
การทดลองครั้งแรกพบคำสั่งกระโดดเพิ่มหนึ่งจุดใน `taskAPRS()` บน `ttgo-t-beam-v1_2`,
`t_beam_s3_supreme` และ `heltec_htit_tracker` ฟังก์ชันจำแนก packet อ่านข้อมูลผ่าน
ตัวชี้และใช้ฟังก์ชัน C ที่ไม่โยน exception จึงระบุ `noexcept` ทั้งใน header และ implementation
เพื่อให้ผู้เรียกเห็นเงื่อนไขนี้ด้วย หากจะเพิ่มการทำงานที่อาจโยน exception ต้องทบทวนสัญญานี้ก่อน

ชื่อไฟล์สั้นใน `board/pwr.inc`, `gnss/task.inc`, `storage/log.inc` และ `config/init.cpp`
ช่วยควบคุมความยาวข้อความ log เมื่อเปิด debug ใน Arduino-ESP32 รุ่นที่ทดสอบ
`log_printfv()` มีบัฟเฟอร์ 64 ไบต์และอาจใช้ heap เมื่อข้อความรวมชื่อไฟล์กับเลขบรรทัดยาวถึง 64 ไบต์
ตรวจผลหลัง preprocess เมื่อย้ายไฟล์ที่มี log บ่อย โดยใช้ชื่อและบรรทัดจริงเสมอ

## การตรวจทุกครั้งที่ย้าย

1. เปรียบเทียบกับฐานเดียวกันโดยใช้ environment, toolchain, build flags และ dependencies ชุดเดียวกัน
   เริ่มจาก `t_beam_s3_1w`, `NAWS4-ESP32S3`, `lora-tracker` และเพิ่มบอร์ดเมื่อต้องตรวจเงื่อนไขอื่น
2. ตรวจผล preprocess ของแต่ละบอร์ดโดยอนุญาตให้ชื่อไฟล์และเลขบรรทัดใน log เปลี่ยนตามจริง
   หลีกเลี่ยงการปลอมตำแหน่งด้วย `#line` ตรวจลำดับและจำนวน call, tail call, jump และ branch
   รายฟังก์ชันจาก GCC `-S` รวมทั้งขนาดโค้ดและข้อมูลที่ลิงก์จริงจาก ELF และ map
3. เปรียบเทียบ stack frame ด้วย `-fstack-usage` และตรวจจุดจัดสรรหน่วยความจำ
   ขนาด static RAM ไม่ใช่ค่า peak heap และ stack frame เดี่ยวไม่ใช่ stack สูงสุดของ task
   หากต้องยอมรับต้นทุนที่เพิ่ม ให้ใช้ผลวัดงานเดียวกันบนบอร์ดจริงก่อนตัดสินเกณฑ์ประมาณ 1%
4. รัน host tests และ QEMU สำหรับ logic ที่แยกได้ ตรวจ script ที่อ้าง `src/main.cpp`
   โดยตรงก่อนย้าย callback, queue, smartbeacon, APRS-IS, sensor lifecycle หรือ packet conversion
   ตรวจการแสดงผล เวลา UART, RF และไฟเลี้ยงบน hardware แยกเมื่อมีอุปกรณ์

## ระยะถัดไป

ให้ `main.cpp` ดูแลการประกอบระบบและ lifecycle เป็นหลัก ทยอยแยก `app`, `radio`,
`network`, `sensors`, `commands`, `web` และ `drivers` เมื่อระบุเจ้าของ state และทดสอบขอบเขตได้แล้ว
แยกส่วนคำนวณที่ไม่ต้องใช้ I/O ออกจาก task ที่ดูแล hardware โดยคงจังหวะการทำงานเดิม
ยังไม่สร้างโฟลเดอร์ว่างหรือเปลี่ยนการสื่อสารระหว่าง task เพียงเพื่อให้ตรงกับผังเป้าหมาย

## แผนระยะที่สองจากฐาน 88dd884

จัด implementation ตามหน้าที่และให้ไฟล์ของแต่ละ domain ถือข้อมูลที่ใช้เฉพาะงานนั้น
เก็บ public header ที่มีผู้ใช้ข้ามโมดูลไว้ใน `include/` และคงชื่อ API เดิมในรอบนี้
ส่วนประสานงานระหว่าง task ยังอยู่ใน `main.cpp` เพื่อให้ตรวจลำดับการเริ่มระบบและการปลุกได้จากจุดเดียว

| Domain | ความรับผิดชอบ |
|---|---|
| `app` | การวัด stack และข้อมูลวินิจฉัยของระบบ |
| `aprs` | ประวัติสถานีและ telemetry, คิวเข้าออก, การจัดรูปแบบ packet, ตำแหน่ง, SmartBeacon, Digi, IGate และข้อความ |
| `commands` | ตัวประมวลผล AT |
| `config` | ตัวตั้งค่าเริ่มต้นและการอ่านเขียน configuration |
| `display` | คิว popup และการแสดงผล |
| `drivers` | อุปกรณ์ I2C รุ่น IP5306 และ PCF85063 |
| `gnss` | ข้อมูลจาก GPS, การตั้งเวลา และ UART |
| `network` | การเชื่อมต่อ APRS-IS, Wi-Fi, PPP, MQTT และ VPN |
| `radio` | การเรียก poll ของวิทยุจาก FreeRTOS |
| `sensors` | การอ่าน sensor, ตัวนับ และการควบคุมพัดลม |
| `storage` | การบันทึกและสถานะของ SD card |
| `web` | HTTP, WebSocket และหน้า configuration |

การย้ายครั้งนี้คงกติกาของระยะแรก ไม่รวมการเปลี่ยนนโยบายคิว สูตรคำนวณ โปรโตคอล หรือช่วงเวลาของ task
