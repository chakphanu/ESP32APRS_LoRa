# สิทธิ์ของวิทยุเมื่อพักและตื่นบน T-Beam 1W

[English](radio-standby.md)

## วงจรของ T-Beam 1W

GPIO40 active high เปิดไฟของวิทยุ คิวส่งที่ว่างไม่ได้ยืนยันว่าไม่มี SPI หรือ interrupt รออยู่
การพักจึงต้องขอสิทธิ์จาก library วิทยุก่อนเสมอ deep sleep ของ Mode C ใช้กติกาเดียวกัน

[แผนผัง V1.0 หน้า 3 และ 4](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/T-Beam_1W_V1.0.pdf)
ผูก GPIO40 กับ LDO_EN ของโมดูลและทางเปิดไฟจากแบตเตอรี่
GPIO21 ควบคุม LNA และ GPIO1 เป็น DIO1 ของ SX1262
LoRa_IN มี VBUS อีกทางผ่าน D15 จึงต้องแยกการตรวจระดับขากับการวัดแรงดันของวงจร
[คู่มือบอร์ด](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/docs/en/t_beam_1w_sx1262/t_beam_1w_sx1262.md)
กำหนดการสลับทางรับส่งและแนะนำเวลาเตรียม PA มากกว่า 800 µs
การพักไม่เปลี่ยนกำลังส่ง รูปคลื่น หรือค่า ramp ของ modem

## สัญญาการทำงาน

```mermaid
sequenceDiagram
    participant P as Power FSM in loop()
    participant R as radio library
    participant H as rails and CPU
    P->>R: APRS_rest(Hold or Asleep)
    alt OnAir, Receiving or Busy
        R-->>P: refused, no radio rests
        Note over P: RadioBusy, asks again after 1 s
    else granted
        R-->>P: RestClaim for all radios
        Note over P,H: Mode A leaves a radio in use alone. Mode B holds it, with its supply on
        P->>H: cuts the supply of the unused parts, sleeps
        H-->>P: wake: timer, button, PMU or a received frame
        P->>H: restores the rails, waits 100 ms if they were cut
        P->>R: APRS_resume()
        R->>R: reads the pin level, then the frame that woke the device
    end
```

- Power FSM ถือสถานะของเครื่องเพียงแห่งเดียวและเป็นผู้ถาม library วิทยุเป็นผู้ตอบภายใต้ lock ของตัวเอง
  `APRS_rest(level)` ถามและพักในครั้งเดียว ไม่รอ lock หรือเฟรม พักทุกวิทยุหรือไม่พักเลย
  ไม่มี task, mutex หรือคิวใหม่สำหรับการพัก

  | ระดับ | ชิป | ใช้เมื่อ |
  |---|---|---|
  | `Hold` | ทำงานต่อ แต่ไม่มีใครสั่ง | หยุด CPU ใน light sleep |
  | `Asleep` | หยุดรับ ปิด PA พักสวิตช์ แล้วหลับ | ตัดไฟหรือ deep sleep |

- คำตอบ `OnAir`, `Receiving` หรือ `Busy` ไม่ใช่ความผิดพลาด Power FSM เลื่อนการพักด้วย
  `Reason::RadioBusy` แล้วถามใหม่ใน 1 วินาที `AT+POWERFSM?` แสดงเหตุผลนี้
- `RestClaim` ถือสิทธิ์ตัดไฟ `tryPowerOff()` ปฏิเสธเมื่อไม่มีสิทธิ์ระดับ `Asleep`
  เมื่อออกก่อนตัดไฟ destructor ให้วิทยุทำงานต่อ เมื่อตัดไฟแล้ว `commit()` ยกหน้าที่นั้นให้ `APRS_resume()`
  ซึ่งเรียกหลังไฟนิ่ง 100 ms หากคืนไฟไม่ได้ห้าครั้ง วิทยุทำงานต่อโดยไม่รอ
- ระหว่างพัก taskAPRS เก็บ packet ไว้ในคิวและยังส่งทาง Internet ถามคิวซ้ำหลังได้สิทธิ์
  อายุเฟรม 60 วินาที ประวัติ digi และการหน่วงส่งคงเดิม
- เฟรมที่รอวิทยุซึ่งตั้งค่าไม่สำเร็จ เลื่อนการพักเฉพาะเมื่อจะลองใหม่ภายใน 1 วินาที `Hold` เก็บเฟรมไว้
  `Asleep` ทิ้งและรายงาน วิทยุที่เสียจึงไม่ทำให้แบตเตอรี่หมด
- Mode A ไม่แตะวิทยุที่ใช้งานอยู่ `APRS_radioInUse()` ตอบว่ามีวิทยุที่เปิดไว้หรือ driver ที่ยังไม่ปิด
  วิทยุนั้นคงไฟและทำงานต่อเต็มรูปแบบ ทั้งรับ ส่ง ตรวจชิปและตั้งค่าใหม่ เฟรมที่รับหรือส่งจะปลุกระบบ
  ไฟไม่ดับจึงเริ่ม TX ได้โดยไม่รอการปลุก การคง RX ใช้พลังงานขณะพักเพิ่ม ยังไม่ได้วัดกระแสจริง
- ถ้าไม่มีวิทยุที่ใช้งาน ให้ขอ `RadioRest::Asleep` ก่อนตัดไฟ และเรียก `APRS_resume()` หลังไฟนิ่ง
  วิทยุที่ถูกเปิดระหว่างนั้นปลุกระบบทันที เพื่อไม่ให้ setup ทำงานกับชิปที่ไม่มีไฟ
- `include/board/radio_supply.h` บอกว่าการพักตัดไฟวิทยุทางใด T-Beam 1W ใช้ GPIO40
  [T-Beam V1.2](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/LilyGo_TBeam_V1.2-lastest.pdf)
  ใช้ ALDO2 (`LORA_VCC`) ส่วน
  [T-Beam S3 Supreme](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/T-Beam-S3-Supreme/T-Beam-S3-Core.pdf)
  ใช้ ALDO3 วิทยุของ T-Beam BPF ไม่ได้ใช้ไฟจาก PMU แต่เปิดด้วย GPIO16 ซึ่งการพักไม่แตะ
  บอร์ดอื่นยังไม่ทราบ จึงตัดไฟตามเดิมโดยไม่ถามวิทยุใน Mode A
- `rails` ใน profile ของบอร์ด (`include/board/profiles/`) บอกว่ารางไฟของ AXP2101 แต่ละรางจ่ายให้อะไรในแต่ละบอร์ด
  `setupPower()` และการพักใช้ตารางเดียวกัน โค้ดการพักบอกเฉพาะหน้าที่ที่ต้องคงไฟ
  Mode A คง GNSS และวิทยุที่ใช้งาน Mode B คงเฉพาะวิทยุที่ใช้งาน ส่วน Mode C ตัดทุกราง
  ALDO3 ของ BPF จ่ายให้ขาต่อภายนอก จึงคงไว้ใน Mode A และ B ด้วยตามที่เคยเป็น
  ก่อนเปิดราง โค้ดอ่านแรงดันที่ตั้งไว้ใน PMU ถ้าไม่ใช่ 3300 mV จะตั้งและอ่านซ้ำ ถ้ายังไม่ตรงจะไม่เปิด
- Mode B หยุด CPU จึงถามวิทยุทุกครั้ง วิทยุที่ใช้งานได้ `RadioRest::Hold` และคงไฟ
  วิทยุที่ไม่ใช้งานและทราบแหล่งไฟได้ `RadioRest::Asleep` ก่อนตัดไฟ
  วิทยุที่ไม่เคยเสียไฟทำงานต่อทันทีหลังตื่น ไม่รอรางไฟอื่น ส่วนบอร์ดที่ยังไม่ทราบแหล่งไฟรอจนคืนไฟแล้ว
- Mode B ไม่หลับขณะมี USB host ต่ออยู่กับพอร์ต USB ของชิปเอง (USB Serial/JTAG ของ S3, C3 และ C6)
  คือบอร์ดที่หัวต่อ USB เป็นพอร์ตของชิป ไม่ว่า console จะอยู่บนพอร์ตนั้นหรือบน UART0
  เพราะ light sleep ของ ESP-IDF ปิด USB pad โดยไม่ disconnect host จึงอาจเสียพอร์ตจนกว่าจะเสียบสายใหม่
  Power FSM เลื่อนด้วย `Reason::UsbHost` ถามก่อนพัก sensor และถามอีกครั้งในการตรวจครั้งสุดท้ายก่อนหยุดงาน
  แล้วถามใหม่ใน 1 วินาที เมื่อถอดสาย การตรวจรอบถัดไปจึงหลับตามปกติ `AT+POWERFSM?` แสดงเหตุผลนี้
  Mode A และ C ไม่เปลี่ยน ชิปที่ไม่มีพอร์ตนี้ เช่น ESP32 ไม่ถาม
- `usbHostConnected()` ใน `include/board/sleep_wake.h` เรียก `usb_serial_jtag_is_connected()` ของ ESP-IDF
  ซึ่งตอบจาก SOF ของ host ที่ tick hook ตรวจ hook ลงทะเบียนตอนเริ่มระบบ ไม่ต้องติดตั้ง driver
  หรือเปิด monitor ที่ชาร์จ แบตเตอรี่ และคอมพิวเตอร์ที่ suspend พอร์ตไม่ส่ง SOF จึงหลับได้ตามเดิม
  บอร์ดที่ไม่ได้ต่อ pad นี้ หรือ build ที่ยก PHY ให้ USB OTG ก็ไม่เห็น SOF เช่นกัน (CONFIRMED จาก source)
  C6 ยังไม่มี `SOC_USB_SERIAL_JTAG_SUPPORT_LIGHT_SLEEP` ใน ESP-IDF 5.5 จึงต้องปฏิเสธเหมือนกัน
  หลัง light sleep คำตอบเป็น "ไม่มี" จนกว่า host จะส่ง SOF อีกครั้ง การคืนระบบเลื่อนการตรวจไป
  StandBy Delay (ค่าเริ่มต้น 60 วินาที) จึงมีเวลาให้ host enumerate ยกเว้นเมื่อตั้งเป็น 0
  ถ้าเสียบคอมพิวเตอร์ระหว่างหลับ host อาจเลิก enumerate ก่อนเครื่องตื่น แล้วต้องเสียบใหม่ขณะเครื่องตื่น
  บน T-Beam S3 1W ไม่หลับขณะต่อคอมพิวเตอร์ และหลับตามปกติเมื่อไม่มี host (MEASURED)
  ส่วนการถอดและเสียบสายจริงยัง REQUIRES HARDWARE MEASUREMENT
- เฟรมที่รับได้ปลุก Mode B ทุกบอร์ด `APRS_wakePins()` บอกขาที่ขึ้น HIGH เมื่อรับเฟรมเสร็จ
  คือ DIO0 ของ SX127x และ DIO1 ของ SX126x, SX128x และ FIFO mode เฉพาะวิทยุที่กำลังรับ
  และไม่ใช่ G3RUH เพราะ sync word มีเพียงหนึ่งไบต์ สัญญาณรบกวนจึงทำให้ขานี้ขึ้นบ่อย (INFERRED ยังไม่ได้วัด)
  เครื่องที่ใช้ G3RUH จึงหลับใน Mode B จนครบเวลาหรือกดปุ่ม
  ใช้ `gpio_wakeup_enable()` แบบ level เหมือนกันทุกชิป เพราะ EXT0 ใช้ได้ขาเดียวและไม่มีบน C3
  ส่วน `esp_deep_sleep_enable_gpio_wakeup()` ใช้ได้เฉพาะ deep sleep
- ขาที่ค้าง HIGH หรือสัญญาณรบกวนต้องไม่ทำให้เครื่องตื่นตลอด `src/app/false_wakes.h` ยอมให้ปลุก
  โดยไม่มี packet สองครั้งติดกัน จากนั้นให้หลับเต็มเวลาครั้งเว้นครั้งจนกว่าจะรับ packet ได้
- PMU ดึงขา IRQ ลง LOW ตั้งแต่เหตุการณ์แรกจนกว่าจะล้างสถานะ จึงล้างก่อนหลับทุกครั้ง
  และไม่ใช้ขานี้ปลุกถ้ายัง LOW อยู่
- ESP-IDF ปล่อยทุกขาของ C3 และ C6 ลอยใน light sleep (`CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND`)
  `APRS_rest()` จึงให้ NSS, RESET และขาสวิตช์สายอากาศคงระดับเดิม ยังไม่ได้วัดบนบอร์ด C3 หรือ C6
- Mode C และปุ่มปิดเครื่องพักวิทยุด้วย `Asleep` ก่อนตัดไฟ `systemRestart()` และแบตเตอรี่ต่ำของ BUOY
  เลื่อนไม่ได้ จึงรอเฟรมไม่เกิน 10 วินาทีด้วย `restRadios()` แล้วทำต่อ
  BUOY ที่มีจอจะดับจอก่อนตัดไฟ และไม่เปิดอีกใน deep sleep
- การปลุกด้วย level เปลี่ยนชนิด interrupt ของขาวิทยุ ถ้าปล่อยไว้ ISR จะทำงานไม่หยุด `RadioWake` จึงปิด
  interrupt ก่อนหลับ แล้วคืนแบบ rising edge หลัง esp_light_sleep_start คืนค่า รวมทางพลาดและ timer
  ดู [การปลุกด้วย GPIO ของ ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/api-reference/system/sleep_modes.html#gpio-wakeup-light-sleep-only)
  `APRS_resume()` อ่านระดับขาแทน interrupt ที่หายไป จึงอ่านเฟรมที่ปลุกเครื่องก่อนตั้งค่าใหม่
- งานวิทยุจัดการสิทธิ์ส่งจากสถานะของอุปกรณ์วิทยุและการคืนไฟที่เกี่ยวข้อง
  พัดลมใช้ FSM แยกใน sensor worker ตัดสินจาก NTC และการสั่ง PWM
  สถานะ ready เป็นข้อมูลสำหรับตรวจการทำงานของพัดลมเท่านั้น
  PA และ TX ไม่อ่านสถานะ อุณหภูมิหรือ duty ของพัดลมเพื่ออนุญาตส่ง
  การพักและปลุกของระบบส่งมอบสิทธิ์ให้แต่ละ domain ทำงานแยกกัน

## Code และการทดสอบ

กฎจัดลำดับ RX, TX, timeout และ reconfigure อยู่ใน `RadioMachine` แบบ Sans-I/O
ดู[กฎของวิทยุ](architecture_TH.md#วิทยุ-rf1-และ-rf2) `txSoon()` ในไฟล์เดียวกันตอบว่ามีเฟรม
บนอากาศหรือกำลังจะส่ง ชุดทดสอบ `radio_poll`, `radio_pa`, `power_lifecycle` และ `restart` ครอบคลุมการพัก

## สิ่งที่ยังไม่ได้วัดบนบอร์ด

- มีช่วงสั้นระหว่างการตรวจคิวครั้งสุดท้ายกับเวลาที่ SDK หยุดอีกคอร์ เฟรมที่เข้าคิวในช่วงนั้นอาจรอจนตื่น (INFERRED)
- ระดับจริงของ DIO1, RESET, BUSY, SPI CS, LNA และไฟเลี้ยง เมื่อใช้ USB และแบตเตอรี่แยกกัน
- เฟรมแรกหลังตื่นและเวลาที่ใช้จริงก่อนส่งได้ ผลจาก HAL จำลองไม่ยืนยันคุณสมบัติทางไฟฟ้า
