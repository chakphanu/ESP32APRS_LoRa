# การรับข้อมูล sensor จากขาและแหล่งภายในเครื่อง

[English](local-sensors.md)

อ่านคู่กับ[ขอบเขตบัสและ sensor](bus-sensor_TH.md)
ทุกแหล่งทำงานบน sensor worker เดียวกัน ไม่มี task หรือ engine แยกต่อรุ่น

## ช่องนับ pulse และขาดิจิทัล

ใช้ตัวนับ RTC แยก CNT0 และ CNT1 ช่องหนึ่งรวม pulse จากหลายขาได้
ผลของ CNT และ LOGIC ลงแถวแรกที่เปิดในแต่ละ port
`tests/sensor_pulse` และ `tests/sensor_binding` คุมความหมายนี้

```mermaid
flowchart TB
    PIN(["pins of CNT0 / CNT1"]) -->|rising edge| ISR["ISR<br/>only counts"]
    ISR --> CNT[("RTC counter<br/>under pulseMux")]
    CFG["settings snapshot"] --> PLAN["planPulses()<br/>pins for each channel"]
    PLAN -->|release first, then attach| PIN
    CNT -->|read and clear| ROW["first enabled row<br/>of the channel"]
    ROW -->|rain| SUM["sum"]
    ROW -->|other types| RATE["pulses per second"]
```

### การแบ่งความรับผิดชอบ

- `src/sensors/worker.cpp` รับ snapshot ที่สมบูรณ์ ปิด settings guard
  และรอให้ transaction เดิมจบก่อนเปลี่ยนสิทธิ์ ห้ามแก้ GPIO จาก Web หรือจาก ISR
- นโยบายที่ทดสอบแบบ Sans-I/O คำนวณชุด GPIO ที่ต้องมีต่อ CNT0 และ CNT1
  จากแถวที่เปิดใน snapshot นั้น ตรวจเลขเต็มก่อนแปลงเป็นขา
  ไม่ตัดสินจาก label, ลำดับแถว, ค่าเฉลี่ย หรือสมการ
- `src/sensors/pulse.cpp` ถือ mux, ตัวนับ, ISR และชุดแหล่งที่ worker ยอมรับ
  ส่วน board adapter จัดสิทธิ์ขา ตรวจ HAL และควบคุมการลงทะเบียน interrupt
  GPIO ที่เรียกใช้งานจริงต้องผ่านกฎขาของบอร์ดและการจองร่วมกับ UART/ADC
- ตอนโหลด configuration ใหม่ให้หยุดใช้งานขาที่ถูกถอดก่อนขอขาอื่น
  คืนขาที่ต้องส่งให้ ADC ก่อน sync ของ ADC จากนั้นจึงขอขาที่ ADC เพิ่งปล่อย
  ถ้ากำลัง initialize ให้เริ่มขาเมื่อถึงคิวจริงและตรวจแถวที่เคยเริ่มไปแล้ว
  ตอน Ready ต้องผูกขาใหม่ทันทีที่ยอมรับ config โดยไม่รอรอบ sample ถัดไป
- ห้ามนับว่าพร้อมจนตรวจการถือสิทธิ์และการตั้งค่าได้ครบ ห้ามส่งศูนย์ทดแทนเมื่อขาขาด
  การขอสิทธิ์ไม่สำเร็จต้องไม่บล็อกการอ่าน sensor อื่น
  รักษา deadline เดิมของ worker และนัด retry ตามผลสำเร็จของแต่ละคำขอ

### กติกาเมื่อ config ซ้ำหรือเปลี่ยน

| สถานการณ์ | กติกาที่ใช้และเหตุผล |
|---|---|
| ช่องและขาเดียวกันหลายแถว | ลงทะเบียนครั้งเดียว คง callback จนไม่มีผู้ใช้ |
| ช่องเดียวหลายขา | รวม edge ของทุกขา ไม่ขึ้นกับแถวที่ร้องขออ่าน |
| ขาเดียวอยู่ใน CNT0 และ CNT1 | ปฏิเสธการตั้งค่าที่ขัดกัน เพราะ HAL มี callback ช่องเดียวต่อขา ไม่ยกให้ผู้ที่ลงทะเบียนทีหลังโดยเงียบ |
| เปลี่ยนเฉพาะชื่อ หน่วย หรือสมการ | ไม่เปลี่ยน ISR หรือล้าง raw ที่ค้าง การเก็บยอดในแถวเป็นหน้าที่ของ core ตามกฎเดิม |
| เปลี่ยนชุดขาที่นับรวม หรือปิดช่อง | ล้าง raw เฉพาะช่องที่เปลี่ยนหลังหยุด callback เก่า ป้องกันนำ pulse คนละชุดมารวมกัน หากเปลี่ยนเพียงบางขาอาจเสียยอดค้างของขาที่คงไว้ด้วย เพราะ counter แยกที่มารายขาไม่ได้ |
| ปลุกหรือสร้าง worker ใหม่โดยชุดขาคงเดิม | ไม่ถอดและไม่ล้างเพียงเพราะ lifecycle เปลี่ยน ทวนว่า tag ยังอยู่ รักษา RTC และตำแหน่งของตัวนับ ไม่มีการรับประกันว่า CPU นับ edge ระหว่าง light sleep ได้ |
| แปลง raw เป็นค่า | ชนิดอื่นนอกจากฝนได้ pulse ต่อวินาทีตามเวลาจริงตั้งแต่การอ่านครั้งก่อน เวลาเริ่มใหม่เมื่อผูกขาครบ เมื่อ worker เริ่ม และเมื่อตื่นจากการพัก pulse ก่อนเวลานั้นไม่นับในอัตรา แต่ฝนยังได้ครบและนับครั้งเดียว ช่วงที่สั้นกว่า 1 วินาทียังไม่ถึงกำหนดอ่าน |
| เริ่มต้นหลัง deep sleep | ครั้งแรกที่รับ config ไม่ล้างตัวนับ RTC จากการเทียบกับ state RAM ว่าง ข้อมูล RTC เดิมไม่มีตัวระบุขา จึงยังยืนยันที่มาของยอดก่อน reboot ไม่ได้เมื่อ config เปลี่ยน |

### การหยุด callback และการลงผล

Arduino-ESP32 3.1.3 และ 3.3.13 ใช้ callback ตารางเดียวต่อขา
`attachInterrupt` และ `detachInterrupt` ไม่มีผลสำเร็จส่งกลับ
ใน [ESP-IDF 5.3.2](https://github.com/espressif/esp-idf/blob/v5.3.2/components/esp_driver_gpio/src/gpio.c)
และ [5.5.2](https://github.com/espressif/esp-idf/blob/v5.5.2/components/esp_driver_gpio/src/gpio.c)
ISR อ่านตารางโดยไม่ถือ spinlock ของการเพิ่มและลบ handler ตลอด callback
[GPIO HAL](https://github.com/espressif/esp-idf/blob/v5.5.2/components/hal/gpio_hal.c)
ปิดและล้างสถานะ interrupt เฉพาะขานั้น แต่ callback บนอีก core อาจเริ่มไปแล้ว

ให้ adapter ใช้ผลตอบกลับของ IDF สำหรับการเพิ่มและถอด handler ที่ตนเป็นเจ้าของ
ปิด interrupt ก่อนและรอให้ callback ที่กำลังทำงานบน core อื่นเสร็จ
ผ่าน [IPC ของ ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/system/ipc.html)
เมื่อจำเป็นในทางเปลี่ยน binding เท่านั้น ไม่ถือ data lock หรือ settings guard ระหว่างรอ
ไม่ถอด service ร่วมของ radio หรือ encoder
ถ้าหยุดไม่สำเร็จ ให้เก็บสิทธิ์เดิมเพื่อจัดการต่อโดยไม่ประกาศ binding ใหม่
และไม่ถอน handler ของอุปกรณ์อื่น

คง ISR ไว้สำหรับเพิ่มตัวนับภายใต้ mux เท่านั้น
การอ่านแล้วล้างต้องไม่กิน pulse ที่เข้าระหว่างลงผล
เมื่อ ticket ถูกปฏิเสธห้ามทำยอดหาย ไม่เขียนทับค่าที่ ISR เพิ่มระหว่างนั้น
การฝากยอดในแถว การเก็บยอดฝน และการอ่านประวัติ WX มีเจ้าของแยกกัน

## แหล่งข้อมูลอื่น

- อุณหภูมิของชิปอ่านผ่าน `src/board/tsens.cpp` ที่เดียว ซึ่งถือ handle และ mutex ให้ sensor, Web และ telemetry
  ค่าที่ไม่ finite หรืออ่านไม่สำเร็จไม่ถูกใช้
- SAT/HDOP มาจาก snapshot ของ GNSS task ผ่าน `captureFixQuality()`
- แรงดันแบตเตอรี่มาจาก `measureBattery()` ของบอร์ด
- LOGIC ใช้แถวแรกที่เปิด และไม่อ่านขาที่ใช้ควบคุมอุปกรณ์อื่น
- DS1820 ยังไม่มี driver คงเลข port ไว้เพื่อให้ไฟล์ settings เดิมใช้ได้

ยังไม่ได้วัด edge, latency และการนับหลังตื่นบนวงจรจริง
