# สถาปัตยกรรม bus และ sensor

[English](bus-sensor.md)

เอกสารนี้ระบุการออกแบบและเหตุผล

## เหตุผลที่เริ่มจาก I2C

1. `setup()` เรียก `initEarlyHardware()` ก่อนอ่าน config บางบอร์ดใช้ `setupPower()`
   เปิด Wire หรือ Wire1 ให้ PMU ส่วน NAWS4 ทำใน `initPowerAfterSettings()` หลังอ่าน config
   เพราะวิทยุอาจใช้ขารีเซ็ตของ PMU จากนั้นจึงเรียก `initPrimaryI2c()` และ `initSecondaryI2c()`
   ต่อมาทั้ง display, RTC และ sensor มีโอกาสเข้าถึงบัสเดียวกัน
2. เมื่อ master เริ่มแล้ว `TwoWire::begin()` ใน [Arduino-ESP32 3.1.3](https://github.com/espressif/arduino-esp32/blob/3.1.3/libraries/Wire/src/Wire.cpp#L272-L311)
   และ [3.3.6](https://github.com/espressif/arduino-esp32/blob/3.3.6/libraries/Wire/src/Wire.cpp#L276-L315)
   อาจคืน true โดยข้ามการตั้งขาและความถี่ ดังนั้นต้องรู้ว่าบัสเริ่มครั้งแรกด้วยค่าใด
   และตรวจซ้ำเมื่อมีหลักฐานว่าขาถูกย้าย
3. บอร์ด NAWS4 ใช้ Wire ขา 13/14 และ BPF ใช้ Wire ขา 8/9 ให้ PMU
   ส่วน Supreme ใช้ Wire1 ขา 42/41 และ T-Beam v1.2 ใช้ Wire1 ขา 21/22
   ดูค่าปัจจุบันที่ `Profile::pmu` ใน `include/board/profiles/`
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

```mermaid
flowchart TB
    SET["Settings"] --> BIND["board binding"] --> HANDLE["device handle"] --> ADP
    SET --> IN["logical inputs"] --> CORE["SensorCore<br/>no I/O, no clock"]
    CORE -->|"plan(now): ReadRequest"| TASK["taskSensor"]
    TASK --> ADP["device adapter"]
    ADP <-->|lease| OWNER["bus owner"]
    OWNER <--> HAL["HAL"]
    ADP -->|ReadResult| TASK
    TASK -->|"apply(now)"| CORE
    CORE --> SNAP[("published snapshot")]
```

FSM ใช้ [Machine](../../include/core/fsm.h) ร่วมกัน แต่ละบัสและ sensor worker มี instance ของตนเอง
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

```mermaid
stateDiagram-v2
    [*] --> Closed
    Closed --> Starting: RequestStart, controller stopped
    Failed --> Starting: RequestStart, controller stopped
    Unverified --> Starting: RequestStart, controller stopped
    Closed --> Unverified: RequestStart, controller already runs
    Failed --> Unverified: RequestStart, controller already runs
    Starting --> Ready: BeginResult ok
    Starting --> Failed: BeginResult, controller stopped
    Starting --> Unverified: BeginResult, not proven
    Ready --> Failed: bus lost
    Ready --> Unverified: controller not proven
```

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

```mermaid
stateDiagram-v2
    [*] --> Boot
    Boot --> AwaitInputs: SetupComplete
    AwaitInputs --> Initializing: BeginInit
    Initializing --> InitPending: IssueInit
    InitPending --> Initializing: FinishInit, Cancel
    Initializing --> Ready: CompleteInit
    Ready --> Initializing: BeginInit, new inputs
    Ready --> ReadPending: IssueRead
    ReadPending --> Ready: FinishRead, Cancel
    Ready --> Parked: Park
    Parked --> Ready: CancelPark
    Parked --> AwaitInputs: Wake
    Parked --> Boot: Wake, setup was not complete
```

รูปแสดง Park จาก Ready แต่ worker พักได้จากทุกสถานะที่ไม่มีคำขอค้าง และ CancelPark พากลับสถานะเดิมนั้น

ผู้ใช้แก้ config ระหว่างอ่านได้ งานที่เริ่มแล้วต้องคืนขา DE, ปิด gate, คืน bus
และจบผลภายใต้ข้อมูลชุดเดิมก่อนรับรุ่นใหม่ การพักเครื่องต้องรอให้ถึงจุดเดียวกัน
คง atomic handoff ระหว่าง loop กับ worker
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

## แบ่ง driver ตามชื่อ sensor หรือรุ่น

หนึ่งรุ่นมีไฟล์ implementation ที่ตั้งชื่อตามรุ่น เช่น `i2c/si7021.cpp` กับ
`i2c/ina219.cpp` แม้ว่าทั้งสองใช้ address 0x40 เหมือนกัน
ให้เก็บวิธีเริ่มชิป คำสั่งอ่าน การแปลงหน่วยและวิธีรับมือข้อผิดพลาดเฉพาะรุ่นในไฟล์นั้น
ถ้า sensor ตัวเดียววัดได้ทั้งอุณหภูมิและความชื้น ให้ทั้งสองค่าอยู่ใน driver เดียว
การต่ออุปกรณ์รุ่นเดียวกันบน Wire และ Wire1 ให้สร้างคนละ instance ของ driver เดิม

ส่วนกลางประกอบระบบและกระจายงาน เก็บเฉพาะกฎที่ใช้ร่วมกัน
เช่น การถือสิทธิ์ตลอด transaction การเทียบตัวตนของแหล่งข้อมูล
การตรวจ generation การคืนช่องที่ไม่มีผู้ใช้ และการกำหนดเวลาอ่านครั้งต่อไป
อย่ารวมเมธอดเฉพาะชิปทุกตัวไว้ใน class เดียวแล้วกระจายเฉพาะเนื้อฟังก์ชันไปหลายไฟล์
ถ้ามีเพียงข้อมูลคงที่กับการถอด register ใช้ไฟล์ตามชื่อรุ่นที่คำนวณได้โดยไม่พึ่ง HAL
ไม่จำเป็นต้องสร้าง class หรือ task สำหรับทุกอุปกรณ์

### เลือกไฟล์ที่ต้องแก้

ชื่อไฟล์ต่อไปนี้อ้างอิงจาก `src/sensors/`

สำหรับ SHT ที่ใช้ port เดียวแต่รองรับหลายรุ่น `i2c/sht.cpp` เป็นเจ้าของการค้นหา
และเก็บผลที่ยืนยันแล้วต่อ controller ส่วน `sht2x.cpp`, `sht3x.cpp`, `sht4x.cpp`
และ `shtc1.cpp` ถือคำสั่งและการแปลงเฉพาะรุ่น แยกเฉพาะ CRC และรูปแบบที่ใช้ร่วมกัน
ใน `sht_profile.cpp` ส่วน `temperature_humidity.h` ส่งค่าที่ตรวจครบคู่แล้ว
ให้แถวของ AHT20 หรือ SHT ตามที่ ticket กำหนด

| เมื่อเปลี่ยน | ไปที่ | ขอบเขต |
|---|---|---|
| คำสั่งหรือการแปลงค่าของชิป I2C | `i2c/<รุ่น>.cpp` | แบ่ง driver ตามชื่อชิป ใช้ instance ตามแหล่งจริง |
| การอ่าน register ของ M701, M702 หรือ PZEM | `modbus/m701.cpp`, `modbus/m702.cpp`, `modbus/pzem.cpp` | แต่ละรุ่นเลือก block, word order และ scale ส่วน `modbus.cpp` ถือ lease, DE และ ModbusMaster PZEM อ่านด้วย function 0x04 และลอง 0x03 ในรอบเดียวกันเมื่อโมดูลตอบ exception 1 หรือ 2 แล้วจำต่อ slave (REQUIRES HARDWARE MEASUREMENT) |
| การแปลงอุณหภูมิ NTC | `ntc.cpp` | สมการล้วน ใช้จาก `adc.cpp` และ `fan.cpp` ตามวงจรของบอร์ด |
| การใช้ ADC และควบคุมพัดลม | `adc.cpp`, `fan.cpp` | การรวมช่องตามขาแยกจากการตัดสิน duty และการตั้ง LEDC บน 1W |
| การอ่านจากบอร์ด | `battery.cpp`, `cpu_temperature.cpp`, `gnss.cpp`, `logic.cpp` | ใช้แหล่งข้อมูลของแต่ละบอร์ด มีเพียงคำประกาศที่แชร์ผ่าน `local_inputs.h` |
| การนับ pulse | `pulse.cpp` | ตัวนับใน RTC, mux, ISR และการอ่านแล้วล้างอยู่ที่เดียวกัน |
| การตัดสินว่าแถวใดรับผล | `binding.cpp` | เลือก mask ก่อนเปิด transaction, driver ลงผลได้เฉพาะแถวที่ ticket อนุญาต |
| การเริ่มและอ่านผ่าน port | `sensor.cpp` | dispatch, fixed setup, การส่งผลเข้าสู่ core และการแสดงค่าตรวจสอบ |
| กำหนดเวลาและการเผยแพร่ผล | `worker.cpp`, `core.cpp`, `rows.cpp` | จัดลำดับงานจริงที่ worker ส่งเวลาเข้า core แล้วคำนวณ sample, ค่าเฉลี่ยและ deadline |

`PORT_DS1820` ยังคงพฤติกรรมเดิมเมื่อเปิด OneWire คือคืนสถานะสำเร็จโดยไม่มีการอ่าน
ยังไม่มี driver ที่ติดต่อ DS1820 จริง จึงไม่สร้างไฟล์ที่มีแต่ตัวแทนว่าง

## การแยก I2C adapter

`src/sensors/i2c/adapter.cpp` ติดต่อกับ worker ผ่าน
`initializeI2cSensor` และ `readI2cSensor` เท่านั้น
ตัวตนของ family กับการเลือก driver มาจาก header ที่สร้างจาก catalog ([Product line](product-line_TH.md#sensor-ตัวตนและ-driver))
ส่วนการคัดเลือก address ของแถวอยู่กับ `sensors/i2c_binding.h`
การอ่านข้อมูลหลายแถวใช้ผู้รับจาก `binding.cpp` และ ticket เดียวกับการวัดครั้งนั้น

### อายุที่แยกกัน

| ข้อมูล | เจ้าของ | สิ้นสุดหรือถูกทวนใหม่เมื่อ |
|---|---|---|
| ขาและความถี่ที่เริ่มใช้งาน | I2C owner | ตรวจ HAL ก่อนให้ lease ทุกครั้ง เปลี่ยนรุ่นการเริ่มเมื่อเริ่มสำเร็จและตรวจ hardware แล้วเท่านั้น |
| สิทธิ์คุยกับอุปกรณ์ | transaction หรือ vendor lease | สิ้นสุดเมื่ออ่านผลหรือทำคำสั่งครบ คืนก่อนส่ง ACK |
| ตัว driver | adapter ของตระกูลนั้น | คงไว้ตลอดการใช้งานของแหล่งเดียวกัน บางไลบรารีต้องใช้ object เดิมตลอด boot |
| ความพร้อมของชิป | ข้อมูลต่ออุปกรณ์ใน adapter | ตรวจการเริ่มสำเร็จภายใต้ lease ที่ยังใช้ได้ ทวนเมื่อกลับจากการตัดไฟหรือเมื่อ controller เริ่มใหม่ |
| สมการ ตัวนับ หน้าต่างเฉลี่ย และเวลาอ่าน | SensorCore ต่อแถว | ใช้ identity ของแถวและกฎ reset เดิม ไม่ล้างทั้งกลุ่มเมื่อเปลี่ยนเพียงชื่อ |

### ขอบเขตข้อมูลและหน่วยความจำ

แยกด้วยชนิดอุปกรณ์ หมายเลข controller และ address ที่มีผลจริง
ตรวจข้อมูลจากแถวแบบเต็มความกว้างก่อนแปลงให้ HAL ไม่สร้าง driver ต่อชนิดของค่าที่อ่าน
ตัวอย่างเช่น อุณหภูมิและความชื้นของ BME280 ที่ 0x76 บนบัสเดียวกันใช้ driver เดียว
ขณะที่ 0x77 หรือ 0x76 บนอีกบัสเป็นคนละแหล่ง
การอนุญาตขาและสิทธิ์ผู้ใช้ต้องตรวจทุกครั้งแม้จะมีตัว driver อยู่แล้ว

- BME280, BMP280 และ CCS811 ใช้ address ที่ตั้งในแถว
  ระหว่างเปลี่ยน settings ให้ดูแถวที่ยังเปิดอยู่ทั้งหมดก่อนคืนช่องที่หมดผู้ใช้
  ใช้ตารางคงที่รองรับได้ถึงจำนวนแถวที่เปิดพร้อมกัน
  ย้ายลำดับแถวหรือแก้สัมประสิทธิ์ต้องไม่สร้างอุปกรณ์ซ้ำ
- Si7021, INA219, AHT20, ADS1115 และ MCP342x มี address ตาม adapter
  ค่าตั้งของ ADS และ MCP เป็น channel ไม่ใช่เลขอุปกรณ์
  เก็บ driver ที่มี address คงที่ตาม controller ที่มีจริง
  ทวนการคืน resource ของไลบรารีก่อนทำลายหรือเริ่ม object ซ้ำ
- SHT คงลำดับการค้นหาของ firmware ผูกชนิดและ address ที่พบจริงกับ controller
  ตัวขอค้นหายังไม่ใช่อุปกรณ์ที่ตอบรับ ห้ามส่ง address สำหรับบอกสถานะไปที่ HAL
  แยกการรอให้พร้อมระหว่าง probe ออกจากการครองบัส
- แต่ละตระกูลรับสิทธิ์ผ่าน `I2cDevice` ของโครงการ
  ถ้า library จำ pointer ของ Wire ให้ใช้ได้เฉพาะขณะมี lease ที่ตรงกัน
  เก็บการเริ่ม master และวิธี recovery ไว้ที่เจ้าของบัส
  การไม่ตอบของอุปกรณ์หนึ่งตัวไม่ควรเริ่ม master ซ้ำ

### ลำดับ init และ retry

1. worker รับ snapshot และจบธุรกรรมเดิมก่อนสะสาง driver ที่เลิกใช้งาน
   คืน settings lock ก่อนเรียก library, allocator หรือ HAL
2. รอบ init ที่ลองแล้วอาจจบด้วยอุปกรณ์ยังไม่พร้อมได้
   ถ้ามีการเปิดแถวหรือเปลี่ยนแหล่งหลังจากนั้น ให้เริ่มอุปกรณ์ตามจริง
   ภายใต้คำขออ่านเดิมเมื่อถึงกำหนด ห้ามออก init ticket ซ้อน read ticket
3. หากยังไม่พร้อม ให้รักษาค่าเดิมและนัดลองใหม่ตามเงื่อนไข 30 s
   ถ้าเริ่มได้ให้อ่านต่อทันทีใต้ lease ที่ถูกต้อง
   เวลาวัดครั้งแรก 10 s หลัง reset และกำหนดเดิมของ warm wake ยังคงอยู่
4. หลัง Mode B สร้าง worker ใหม่ หรือหลังคืนรางไฟใน Mode A
   เก็บ object ที่ใช้ซ้ำได้ และให้ความพร้อมที่ตรวจใหม่เป็นเงื่อนไขของการอ่าน
   การยกเลิกการพักก่อนเปลี่ยนไฟและการแก้ชื่อหรือ unit อย่างเดียวไม่ใช่คำสั่งตัดไฟ
5. คำสั่งพิเศษต้องรักษาขอบเขตเดิม เช่น MCP ทำ general call reset ที่ Wire0
   ต้องไม่ส่งเพิ่มทุก channel หรือทุกครั้งที่ติด busy
   การยืนยันผลของ reset ต้องคำนึงถึงอุปกรณ์อื่นที่อยู่ร่วมบัสด้วย

### ตรวจเฉพาะตระกูล

ทวน BME/BMP/CCS คนละ address, การสลับ Si และ INA ระหว่างสองบัส,
SHT ที่ probe หลายครั้ง, AHT ที่ต้องรอพร้อม และการเลือก channel ของ ADC ภายนอก
แยกผล mock จากอุปกรณ์จริง ตรวจ failed begin, bus busy, recovery ระหว่างคำสั่ง,
warm, cold, POST, reload, กลับมาเปิดใช้ซ้ำและย้ายแถว
เก็บจำนวนครั้งสร้าง driver และจำนวนที่ยังอยู่หลังสลับเกินความจุตาราง
รักษากฎของ ADS1115 ทั้งการเลือกแรงขยาย การแปลงค่าและจำนวนการอ่าน
ทวนเลข address ตาม datasheet และที่มาของค่าตั้งก่อนเปลี่ยน

### ข้อควรระวังของ library และ address

การยืนยันว่าระบบปฏิเสธการอ่านด้วย driver ผิดตัวยังไม่เพียงพอ ต้องยืนยันด้วยว่าอ่านด้วยอุปกรณ์ที่ตั้งใหม่ได้
เมื่อพร้อม และการเริ่มไม่สำเร็จไม่ทำให้จำนวน object เพิ่มตามรอบ

[ตาราง address ของ TI ADS1115](https://www.ti.com/lit/ds/symlink/ads1115.pdf#page=20)
ระบุ address 7 บิตตั้งแต่ 0x48 (72 ในฐานสิบ) ถึง 0x4B ตามการต่อ ADDR ห้ามเก็บเลข channel ทับ address จริง

ตรวจ source ในเครื่องของ Adafruit Si7021 1.5.3, AHTX0 2.0.6 และ ADS1X15 2.6.2
พบว่าการทำลาย object ไม่ได้คืน BusIO ภายในครบทุกตัว
การใช้ซ้ำต้องแยกจากการเชื่อว่าชิปยังพร้อมหลัง sleep
แม้จะคง object เดิมไว้ การเรียก begin ของ library บางตระกูลยังอาจจองหรือคืน heap
ให้ทวนจำนวนจริงตอนเริ่ม ครั้งที่อ่านซ้ำ และตอน recovery แยกกัน
