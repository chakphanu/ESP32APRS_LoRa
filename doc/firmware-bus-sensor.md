# สถาปัตยกรรม bus และ sensor

**ลำดับที่เลือก** รักษางานรับค่าตั้งที่เริ่มไปแล้วให้ครบ จากนั้นจัดเจ้าของบัสที่ sensor พึ่งพา
วางแกนคำนวณกลาง แล้วต่อ adapter ทีละตระกูล ตรวจความคืบหน้าจริงจาก
[แผนระยะ 4–5](../docs/superpowers/plans/2026-12-20-firmware-phase-4-5.md)
เอกสารนี้ระบุการออกแบบและเหตุผล ส่วนผลทดสอบของแต่ละขั้นบันทึกแยกเมื่อทำเสร็จ

## เหตุผลที่เริ่มจาก I2C

1. `setup()` เรียก `initEarlyHardware()` ก่อนอ่าน config บางบอร์ดใช้ `setupPower()`
   เปิด Wire หรือ Wire1 ให้ PMU จากนั้นจึงเรียก `initPrimaryI2c()` และ `initSecondaryI2c()`
   ต่อมาทั้ง display, RTC และ sensor มีโอกาสเข้าถึงบัสเดียวกัน
2. เมื่อ master เริ่มแล้ว `TwoWire::begin()` ใน [Arduino-ESP32 3.1.3](https://github.com/espressif/arduino-esp32/blob/3.1.3/libraries/Wire/src/Wire.cpp#L272-L311)
   และ [3.3.6](https://github.com/espressif/arduino-esp32/blob/3.3.6/libraries/Wire/src/Wire.cpp#L276-L315)
   อาจคืน true โดยข้ามการตั้งขาและความถี่ ดังนั้นต้องรู้ว่าบัสเริ่มครั้งแรกด้วยค่าใด
   และตรวจซ้ำเมื่อมีหลักฐานว่าขาถูกย้าย
3. ที่ฐาน `e9b728c` บอร์ด NAWS4 ใช้ Wire ขา 13/14 และ BPF ใช้ Wire ขา 8/9 ให้ PMU
   ส่วน Supreme ใช้ Wire1 ขา 42/41 และ T-Beam v1.2 ใช้ Wire1 ขา 21/22
   ตรวจจาก `src/board/power.cpp` และ `src/board/pmu_pins.h`
   ความเร็วตอนเริ่มอาจต่างจากค่าที่ sensor ขอ จออาจเปลี่ยนความเร็วชั่วคราวด้วย
   จึงแยกการยืนยันขาออกจากการเลือกความเร็ว

## ใครถืออะไร

| ข้อมูลหรือ resource | เจ้าของ | วิธีใช้ข้ามขอบเขต |
|---|---|---|
| ค่าที่ผู้ใช้ต้องการ | settings ภายใต้ Edit/Read | AT และ Web แก้ต้นทางเดียวกัน การบันทึกและ reload คงรูปแบบเดิม |
| บัสที่เปิดจริง | owner ต่อ physical bus | เผยแพร่สถานะหลัง HAL ยืนยัน ตรวจผู้ใช้ที่ขอบัสและตัวตนของขาก่อนเริ่ม I/O |
| สิทธิ์ใช้บัส | mutex หรือกลไกของ transport นั้น | RAII ครอบเฉพาะ transaction ของอุปกรณ์ คืนสิทธิ์ทุกทางออกก่อนรอพัก |
| ค่าที่กำลังใช้วัด | sensor worker | ถือ snapshot เดียวถึงปลาย transaction รวม callback และสมการ แยกการรับค่าใหม่จากการเปลี่ยนบัสจริง |
| เวลาวัด ค่าเฉลี่ย สถานะการอ่าน และ retry | SensorCore | รับเวลาและผลอ่านเป็นข้อมูล ใช้ storage ต่อแถวชุดเดียว |
| Driver และค่าตอบจาก hardware | adapter ของอุปกรณ์ | ยืนยันชนิด bus, address, channel และความพร้อม คืน raw result และเหตุผิดพลาด |
| ผลที่เผยแพร่แล้ว | sensor owner | ส่งสำเนาที่สอดคล้องกันให้จอ Web telemetry WX และ log โดยไม่ส่ง pointer ไปยัง buffer ที่กำลังใช้ซ้ำ |

## สัญญาระหว่างองค์ประกอบ

```text
  Settings ---> board binding ---> device handle
      |                                  |
      v                                  v
  logical inputs                   device adapter <---> bus owner <---> HAL
      |                                  ^
      v                                  |
  SensorCore.plan(now) -- ReadRequest -> taskSensor
                                         |
  SensorCore.apply(now) <- ReadResult ---+
      |
      v
  published snapshot
```

FSM ใช้ [Machine](../include/core/fsm.h) ร่วมกัน แต่ละบัสและ sensor worker มี instance ของตนเอง
ไม่ส่ง event ทั้งระบบผ่าน task หรือ queue ใหม่ ส่วนที่ทำงานแบบ Sans-I/O รับเวลา เหตุการณ์
และผลลัพธ์จากภายนอก ไม่มี `millis()`, GPIO, Arduino, FreeRTOS หรือการรอในกฎ

### Device handle

ให้ board binding แปลงเลข port เดิม ขา และ address จาก config เป็น handle ของอุปกรณ์
ครั้งแรกที่เริ่มระบบหรือเมื่อได้รับค่าใหม่ `SensorCore` ใช้เพียงรหัสแหล่งข้อมูลเชิงตรรกะ
และช่องวัด ห้ามเลือก Wire, GPIO, หมายเลข controller หรือจัด mutex เอง
ไม่ส่ง hardware pointer ผ่าน `ReadRequest` หรือผลลัพธ์

ตัวอย่าง BME280 ที่ 0x76 และ 0x77 บน Wire1 ใช้ device handle คนละตัว
แต่ทั้งคู่ชี้ถึง bus owner ตัวเดียวกัน หากอ่านหลายค่าจาก 0x76 ให้ใช้การอ่านร่วมกัน
ห้ามให้ผลไหลไปแถวของ 0x77 เก็บเลข address ใน binding เพียงที่เดียวสำหรับงานที่กำลังใช้
การเปลี่ยน config ทำให้ต้องทวน binding ของอุปกรณ์นั้นก่อนใช้ต่อ

โปรโตคอลที่เขียนเองให้รับความสามารถที่ต้องใช้ เช่น อ่าน register หรือทำ write ตามด้วย
repeated START ผ่าน endpoint ของอุปกรณ์ ส่วนไลบรารีที่บังคับรับ `TwoWire*` ให้ชั้นเชื่อม
ไลบรารีรับ pointer จาก lease ที่สำเร็จเท่านั้น แม้ library เก็บ pointer ไว้ก็ต้องขอ lease
ทุกครั้งที่เข้า driver ห้ามส่ง raw pointer ออกไปให้ sensor logic จัดการ lifecycle เอง
ใช้กฎเดียวกันกับคำขอเริ่มต้น การอ่านปกติ และการกู้คืนเมื่อเกิดข้อผิดพลาด

### Bus FSM

เก็บวงจรชีวิตแยกตามอุปกรณ์ควบคุม เช่น Wire และ Wire1
เริ่มจาก Closed → Starting → Ready เมื่อยืนยันว่าเปิดสำเร็จ ถ้าล้มเหลวไป Failed
ถ้าบัสเปิดอยู่ก่อนแล้วแต่พิสูจน์ขาไม่ได้ให้เป็น Unverified
เมื่อเริ่มใช้ซ้ำตรวจความพร้อมโดยไม่เปิดใหม่ ตรวจเหตุผลของ pin conflict แยกจาก disabled
ของผู้ขอ การปิด sensor หนึ่งตัวไม่ควรปิดไฟหรือรีเซ็ตบัสร่วมของ PMU และจอ
ใช้สิทธิ์จริงของ mutex ตัดสินการใช้งานพร้อมกัน เลี่ยง flag ซ้ำและการ dispatch ทุก byte

ให้ board adapter เป็นผู้ตรวจข้อจำกัด GPIO, จำนวน controller และความสามารถของแต่ละ target
หาก profile ใหม่ใช้ขาไม่ตรงกับบัสที่เปิดจริง ให้งด I/O ของผู้ขอนั้นจนยืนยันการผูกใหม่ได้
ห้ามใช้ผลสำเร็จของ begin ซ้ำเป็นหลักฐาน remap ห้ามเรียก end หรือปรับ clock เพื่อทดสอบ
ขณะมีผู้ใช้อื่น ต้องคืน lease ก่อนทำงานข้ามบัส

### การพักและคืนไฟของบัสร่วม

- เปิด master ครั้งเดียวตาม profile ที่บอร์ดอนุมัติ ปล่อยให้บัส idle เมื่อไม่มีงาน
  คืน lease หลังจบ transaction รวมช่วงอ่านข้อมูลที่ driver เก็บใน buffer
  เรียก `Wire.end()` เฉพาะการเลิกใช้หรือการกู้คืนที่ owner ยืนยันสิทธิ์ได้
  เพราะ [Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/i2c.html)
  ปลด resource ของ controller เมื่อเรียก end
- ก่อนพัก ปิดรับงานใหม่ของอุปกรณ์ที่กำลังจะดับ รอ transfer เดิมรวม callback และผลลัพธ์สุดท้าย
  หากมีงานค้างให้เลื่อนการพัก รักษาทางสั่ง PMU ไว้จนคำสั่งเปลี่ยนรางไฟเสร็จ
  ตรวจว่าบัสและ pull-up ได้ไฟจากรางใด รวมกรณีที่อุปกรณ์ไม่มีไฟแต่ขาสัญญาณยังมีแรงดัน
  ตรวจจากวงจรและ datasheet ของอุปกรณ์จริงก่อนเลือกวิธี isolate หรือปรับ GPIO
- หลัง light sleep ให้ owner ยืนยัน controller และขาที่ใช้อยู่ก่อนให้ lease
  หากไฟของอุปกรณ์ถูกตัด ให้ adapter รอตามข้อกำหนด ตรวจเฉพาะอุปกรณ์ที่เกี่ยวข้อง
  และคืนค่าที่ชิปสูญเสียไป แยก `Bus Ready` จากสถานะพร้อมอ่านของอุปกรณ์แต่ละตัว
  เมื่อออกจาก deep sleep เริ่มตาม boot ใหม่ ดู [ESP-IDF Sleep Modes](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/system/sleep_modes.html)
- NACK จากอุปกรณ์ตัวเดียวไม่ใช่เหตุให้รีเซ็ตทั้งบัส หากเกิด timeout หรือสัญญาณค้าง
  ให้ตรวจไฟและระดับ SDA/SCL ก่อนตัดสินใจ recovery แบบจำกัดครั้ง ภายใต้สิทธิ์ของ owner
  ห้าม scan ทุก address หรือส่ง clock เพื่อกู้บัสขณะที่อุปกรณ์อื่นกำลังใช้
  ดู [ESP-IDF I2C](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/peripherals/i2c.html)
  และ [ข้อกำหนด I2C ของ NXP](https://www.nxp.com/docs/en/user-guide/UM10204.pdf)

สำหรับ UART ตรวจ physical channel กับผู้ใช้ PPP, GNSS, TNC, AT และ Modbus ก่อนจัดสิทธิ์
แยก alias USB CDC ออกจาก UART0 เก็บ DE ไว้จน post transmission เสร็จ
ส่วน SPI ต้องยืนยัน bus host, pin และ chip select ของ radio, SD และ TFT ตามรุ่น
คงการเติม FIFO และ timing ของ ISR ไว้จนมีหลักฐานรองรับการเปลี่ยน

### Sensor FSM

ใช้สถานะของ worker คุมการเริ่มต้น พร้อมอ่าน กำลังอ่าน และพัก
ให้ผลของการเริ่มอุปกรณ์หรือการอ่านเป็น event ที่ตรวจได้
คำขอที่ส่งออกไปบอกแหล่งข้อมูล แถวที่เกี่ยวข้องและรุ่นของค่าตั้ง
เมื่อผลมาถึงตรวจว่าเป็นคำขอที่กำลังรออยู่ ก่อนคำนวณและเลื่อนรอบ
อุปกรณ์หนึ่งตัวที่อ่านได้หลายค่าให้แจกผลเฉพาะแถวที่เข้าชุดกัน
ตัวอย่างเช่น BME280 คนละ address บน Wire เดียวกันเป็นคนละอุปกรณ์
การอ่าน ADC ขาหนึ่งไม่เลื่อนเวลาของอีกขา

ผู้ใช้แก้ config ระหว่างอ่านได้ งานที่เริ่มแล้วต้องคืนขา DE, ปิด gate, คืน bus
และจบผลภายใต้ข้อมูลชุดเดิมก่อนรับรุ่นใหม่ การพักเครื่องต้องรอให้ถึงจุดเดียวกัน
คง [atomic handoff ระหว่าง loop กับ worker](benchmarks/phase4-sensor-lifecycle.md)
ให้ worker เปลี่ยน state ของตนเอง ป้องกันการเรียก FSM ตัวเดียวกันจากสอง task

ใช้พื้นที่ขนาดคงที่ตามจำนวนช่องที่มีอยู่ หลีกเลี่ยง heap ระหว่างอ่านแต่ละครั้ง
เก็บการแปลง register และการใช้ library เฉพาะอุปกรณ์ใน adapter
ให้แกนกลางดูแลสมการ การเฉลี่ย การนับฝน และการตั้งเวลาเพียงแห่งเดียว
คงเลข port, ชนิดข้อมูลที่บันทึก, หน่วยและเงื่อนไขพิเศษของแต่ละ sensor ตามตัวอย่างที่รู้ผล

## วิธีตรวจรับ

- Host ป้อนเวลาและผลจากอุปกรณ์จำลอง ตรวจเปิดซ้ำ, เริ่มล้มเหลว, bus ถูกใช้งาน,
  เปลี่ยน config กลางรอบ, ปฏิเสธผลที่หมดอายุ, การยกเลิกและการคืน resource
- QEMU ใช้ FreeRTOS จริงบน S3 และ C3 ตรวจการส่งมอบระหว่าง worker กับ loop
  รวมกรณีรับค่าใหม่ขณะรอ ACK และเมื่อ network หรือ storage ไม่พร้อม
- บอร์ดจริงวัดความถี่การอ่าน ADC, heap, stack, เวลาถือบัสและเวลาอ่านภายใต้โหลดร่วม
  ตรวจ waveform ของขาและอุปกรณ์เฉพาะรุ่นเมื่อมี hardware นั้น
  แยกผลทดสอบ mock จากผลที่วัดได้บนขาจริง
