# การส่งข้อมูล Sensor และ GNSS → Weather → APRS, MQTT และ log

สถานะเป็นแบบที่ใช้งานจริง ตรวจรวมที่ `2310bef` เทียบฐาน `9c38c23`
ข้อเสนอเดิมที่ `0acc7a6` ถูกแทนด้วยเอกสารนี้ ขอบเขตไฟล์ของ weather ดูที่
[ขอบเขตของ weather](firmware-weather.md) ผลวัดและการตรวจดูที่
[ผลการเผยแพร่ snapshot ระยะ 5](benchmarks/phase5-snapshot-publication.md)

## ภาพรวม

แต่ละข้อมูลมีผู้เขียนรายเดียวและที่เก็บ **ค่าล่าสุดที่เผยแพร่แล้ว** หนึ่งชุดใน `Latest<T>`
ผู้อ่านคัดลอกเมื่อถึงรอบของตนเอง ไม่เพิ่ม task, broker, queue ต่อผู้รับ หรือ callback
จาก sensor ไปยัง network

- taskSensor เป็นเจ้าของแถว `sen[]` ซึ่งประกาศเฉพาะใน `src/sensors/row_table.h`
  แล้วเผยแพร่ `fw::sensor::SensorSnapshot` (`include/sensors/snapshot.h`)
- taskGPS เป็นเจ้าของ TinyGPS++ (`gps` ประกาศเฉพาะใน `src/gnss/parser.h`)
  แล้วเผยแพร่ `PositionData` (`include/position/data.h`, `include/position/gnss.h`)
- taskAPRS เป็นเจ้าของรอบ WX, ประวัติฝนกับ gust และ `ReportFrame`
  (`include/weather/report.h`, `src/weather/adapter.cpp`)

~~~mermaid
flowchart LR
    subgraph S["taskSensor"]
        C["SensorCore + rows"] -->|publish| L[("Latest SensorSnapshot")]
    end
    subgraph G["taskGPS"]
        T["TinyGPS++"] -->|publish| P[("Latest PositionData")]
    end
    subgraph A["taskAPRS"]
        R["ReportPlan (one Read guard)"] --> F["ReportFrame"]
        L -->|copyCurrent| F
        P -->|capturePosition| F
        F -->|advance once| H["History + Summary"]
        H --> V["project"]
        F --> V
        V --> X["APRS WX"]
        V --> J["MQTT JSON"]
        F --> W["logWeather"]
    end
    L -->|copy| O["Web / display / telemetry / role logs"]
    P -->|copy| U["UI / tracker / IGate / Digi / BUOY"]
~~~

## ยกตัวอย่างหนึ่งรอบ

สถานีใช้ช่อง 3 วัดอุณหภูมิ ช่อง 4 วัดความชื้น และช่อง 7 เก็บยอดฝนสะสม
รอบก่อน Weather เห็นยอด 12.0 mm รอบนี้ยอดเป็น 12.6 mm

| เหตุการณ์ | ผู้ทำงาน | สิ่งที่เปลี่ยน |
|---|---|---|
| อุณหภูมิและความชื้นตอบใน transaction เดียว | Sensor | ประกาศสองแถวพร้อมกันเป็น revision 41 |
| ตัวนับฝนพร้อม | Sensor | ประกาศ revision 42 ช่อง 7 เป็น 12.6 mm แถวอื่นคงเวลาวัดเดิม |
| ถึงรอบ WX | taskAPRS | จับ plan ใต้ `Read` ครั้งเดียว ปล่อย guard แล้ว `copyCurrent` ได้ revision 42 |
| เลื่อนประวัติ | Weather | `advance` ครั้งเดียว เพิ่มฝน 0.6 mm และเลื่อนหน้าต่าง gust |
| สร้าง APRS, MQTT sample และ log | ผู้จัดรูปสามราย | ใช้ frame เดียวกัน เลือก sample หรือ average ตามกฎของตน |
| JSON average ทุก 600 s หรือ render ซ้ำ | taskAPRS | ใช้ `project` อย่างเดียว ไม่เลื่อนประวัติและไม่นับฝนซ้ำ |
| มีข้อมูลใหม่ระหว่างจัดข้อความ | Sensor | ประกาศ revision 43 โดยไม่เปลี่ยนค่าใน frame ของรอบนี้ |

revision เดียวกันแปลว่าเป็นภาพที่ประกาศพร้อมกัน แต่ละแถวอาจวัดคนละเวลา
จึงเก็บเวลารายแถวใน `Observation`

## เจ้าของและขอบเขต

| เจ้าของ | เขียนได้ | ผู้อื่นใช้อย่างไร |
|---|---|---|
| Sensor worker | raw input, calibration, sum, counter, sample, average, validity | อ่าน `SensorSnapshot` หรือ `SampleSnapshot` ที่ประกาศแล้ว |
| GNSS task | parser, `locationSeq`, อายุ fix และ validity bits | อ่าน `PositionData` ผ่าน `copyLatest` หรือ `capturePosition` |
| Weather ใน taskAPRS | cycle id, `History`, `Summary`, `ReportFrame` | ไม่มีผู้อื่นเขียน frame |
| APRS adapter | TNC2 header, object, timestamp, การส่งเข้าคิว | คิว TX เป็นเจ้าของสำเนาหลังส่งต่อ |
| MQTT และ logger | topic, รูปแบบ JSON, คอลัมน์ CSV | อ่านจาก frame หรือ snapshot แล้วคืนสิทธิ์ก่อนทำ I/O |
| Web, จอ และ telemetry | buffer ผลลัพธ์ของตัวเอง | คัดลอก snapshot ใหม่ทุกครั้งที่ render ไม่เก็บค่าข้ามเฟรม |

ข้อยกเว้นเดิมยังอยู่ หลัง worker ที่พักแล้วถูกลบ loop ถอน snapshot ด้วย
`withdrawSnapshots()` ผู้อ่านจึงได้ `Empty` จนกว่าจะมีผลใหม่ ISR ของ pulse แตะเฉพาะ counter ไม่เรียก Weather หรือ mutex

## API ที่ใช้จริง

| สัญญา | ตำแหน่ง | หน้าที่ |
|---|---|---|
| `Latest<T>` | `include/rtos/latest.h` | static FreeRTOS mutex หนึ่งตัวต่อเจ้าของ ช่องเดียว ผู้อ่านเลือกเวลารอได้ |
| `ReadStatus { Ok, Empty, Busy, ConfigChanged }`, `Snapshot<T>` | `include/core/snapshot.h` | ค่าพร้อม revision และ `publishedMs` |
| `copyLatest`, `copySamples`, `requestedInputsVersion` | `include/sensors/snapshot.h` | สำเนาทั้งชุดหรือแบบย่อ ตรวจ `inputsVersion` ใช้กับจอและหน้าเว็บ |
| `copyCurrent` | `include/sensors/snapshot.h` | สำเนาเดียวกันโดยไม่มีแถวที่เกินกำหนด ใช้กับทุกอย่างที่ส่งออกหรือลง log |
| `capturePosition`, `captureFixQuality`, `kPositionReadWaitTicks = 2` | `include/position/gnss.h` | รอไม่เกินสอง tick แล้วคืน Busy |
| `LocationCursor` | `include/position/data.h` | ผู้อ่านถือ `locationSeq` ที่เห็นล่าสุดเอง |
| `ReportPlan`, `ReportFrame`, `readSensors`, `advanceCycle`, `renderAprs`, `renderJson` | `include/weather/report.h` | รอบ WX ของ taskAPRS |
| `advance`, `project`, `Summary`, `Cycle` | `src/weather/core.h` | Sans-I/O ทดสอบบน host |
| `logValue` | `include/weather/logger.h` | กฎเลือกค่าของ logger เดิม |

ขนาดบนเป้าหมายที่วัดได้ `Readings` 328 B, `SensorSnapshot` 336 B, `Samples` 96 B
และ `PositionData` 64 B

## หนึ่งรอบ WX

1. **จับ plan** `captureWeatherPlan` ถือ `fw::settings::Read` ครั้งเดียว คัดลอก binding 26 ช่อง,
   `requestedInputsVersion()`, `wx_interval`, ตำแหน่งคงที่, mycall/ssid/path, comment, object,
   timestamp, ช่องทางส่ง, MQTT, `LOG_WX` และคอลัมน์ของ logger ถ้า `Read` ล้มเหลวขณะ
   `editsAvailable()` ให้ข้ามรอบและลองใหม่ใน 10 s
2. **ปล่อย guard ก่อนทุกอย่าง** `copyCurrent`, `time()`, การจอง, การจัดข้อความ และ I/O
   ทำหลังปล่อย `Read` ถ้า `wx_flage` หรือ `wx_timestamp` ที่บันทึกไว้ไม่ตรง จึงขอ `Edit`
   แยกหนึ่งครั้ง รายงานใช้ค่าจาก plan จึงไม่ขึ้นกับลำดับการเขียน
3. **อ่าน sensor** `readSensors` คัดลอกลง frame เฉพาะ `Ok` ที่ version ตรงกับ plan
4. **เลือกตำแหน่ง** ตำแหน่งคงที่ใช้ค่าจาก plan โหมด GNSS ใช้ `capturePosition`
   ความสูงเปลี่ยนเมื่อ SAT > 5 และ HDOP < 5 จาก publication เดียวกันเท่านั้น
5. **เลื่อนประวัติ** `advanceCycle` สร้าง `Cycle{++id, time(), utcDay, rainStorage()}`
   แล้วเรียก `advance` ครั้งเดียว id ซ้ำหรือ id 0 ไม่เปลี่ยน state
6. **render** `formatWeatherReport` เขียน TNC2 ลง `frame.text[500]` ด้วยตัวต่อที่มีขอบเขต
   ถ้าเกินความจุคืนความยาว 0 จากนั้น logger ใช้ frame เดียวกัน และ MQTT sample
   render ทับ `frame.text` เดิม

รอบ MQTT average ทุก 600 s จับ plan และ snapshot ของตนเอง แล้วใช้ `renderJson(average)`
อย่างเดียว ไม่เรียก `advance`

## สถานะการอ่านและการลองใหม่

| สถานะ | ผล |
|---|---|
| `Ok` และแถว valid | ใช้เป็นข้อมูลใหม่ |
| `Empty`, `Busy` | ไม่เลื่อนประวัติ ไม่ render ไม่บันทึก ลองใหม่ใน 10 s |
| `ConfigChanged` หรือ version ไม่ตรง | เหมือน Busy และจับ plan ใหม่รอบถัดไป ไม่ผสมหน่วยใหม่กับ sample เก่า |
| GNSS `Busy`, `Empty` หรือไม่มี fix | ไม่ส่ง APRS ไม่บันทึก ไม่เลื่อนประวัติ ลองใหม่ใน 10 s ไม่ใช้พิกัดเก่า |
| แถว SAT/HDOP เมื่อ `captureFixQuality` คืน `Empty` | แถวเป็น invalid และล้าง sample, average กับหน้าต่างเฉลี่ย ลองใหม่ใน 30 s ค่าแรกหลังกลับมาเริ่ม average ใหม่ |
| แถว SAT/HDOP เมื่อ `Busy` หรือ sensor อื่นอ่านไม่สำเร็จ | คงค่าเดิมไว้และลองใหม่ใน 30 s |
| ค่าอายุเกินคาบอ่านบวก 30 s (`sampleOverdue`) | จอและหน้าเว็บยังแสดง หน้าเว็บบอกว่าเก่า ส่วน APRS, position telemetry, MQTT และ log ถือว่าแถวไม่ valid ถ้าไม่เหลือค่าเลย รายงานออกเหมือนไม่มี sensor ที่ valid ค่าใหม่ทำให้แถวกลับมาเอง คาบที่ใช้คือคาบตอนอ่านค่านั้น ถ้าขาดช่วงนานกว่าหน้าต่างเฉลี่ย ค่าก่อนหน้าไม่ร่วมใน average ส่วนฝนคงยอดสะสมไว้ |
| จองประวัติฝนไม่ได้ | ไม่นับฝนรอบนั้น แล้วลองจองใหม่ |

การอ่านที่ถูกปฏิเสธไม่แตะ frame เดิม ทุกครั้งที่ลองใหม่เป็นรอบใหม่ที่จับ plan และ snapshot ใหม่

## ฝนและลมกระโชก

- ฝนผูกกับ `sourceEpoch` ของแถว ถ้าช่องหรือ epoch เปลี่ยน ให้ตั้งฐานใหม่เฉพาะแถวนั้นจาก
  ค่าที่ valid ครั้งแรก ไม่นับก้าวกระโดดนั้น และคงประวัติ 1,440 ช่องกับยอดตั้งแต่เที่ยงคืน
- epoch เดิมคงฐานเดิม ยอดสะสมที่ผู้ผลิตเก็บข้าม calibration จึงนับเฉพาะ pulse ใหม่
- แหล่งแรกหลังเริ่ม `History` ใหม่นับจาก 0 ตามกฎเดิม
- `advance` ไม่ใช้ `wx_interval` จึงไม่นับยอดสะสมซ้ำที่ขอบช่วง ฟิลด์ `r` ยังเป็นค่าแถวดิบ
- gust คือค่าสูงสุดห้ารอบที่ advance จริง รอบที่ Busy และการ render ไม่นับ
- `project` แสดง gust และฝนจาก `Summary` เมื่อ `summary.matches(input)` เท่านั้น
  และ clamp ความชื้น 99 เฉพาะมุมมอง APRS

## Logger

`logWeather(const WeatherLog&)` ใช้ frame เดียวกับรายงาน และเลือกค่าด้วย `logValue`
ซึ่งคงกฎเดิมของ logger โดยตั้งใจ

~~~text
sample  if (binding.average && averagerate <= samplerate) || !hasAverage(row)
average otherwise, including when binding.average is false
~~~

กฎนี้ต่างจาก APRS และ JSON แต่เป็นงานย้ายโครงสร้าง ไม่ใช่การแก้ behavior
log ของ tracker, IGate และ Digi ใช้ `copyCurrent` กับกฎ `*_tlm_avg` เดิม
(เลือก average เมื่อ `averagedMs > 0`) ถ้าแถวไม่ valid หรือ snapshot ไม่พร้อม ช่องนั้นว่าง
โดยจำนวนคอลัมน์และ header คงเดิม กฎนี้ใช้กับ log ทุกไฟล์แทนค่า `0.00` เดิม ถ้า `Read` ไม่ว่างจะใช้สำเนา plan
ล่าสุดของไฟล์นั้น (3 x 112 B ใน `.bss`)

## ความต่างจาก HEAD เดิมที่ตั้งใจ

- `getCSV2Wx` และ `src/weather/csv_adapter.cpp` ถูกลบ `getRawWx` กับ `getWxJson` เหลือเป็น
  facade แบบ project-only ที่ไม่มีผู้เรียกใน firmware ส่วน `getSensor` และ global
  `WeatherData weather` ถูกลบ
- รอบที่ snapshot ไม่พร้อมไม่ส่ง MQTT sample จาก `sen[]` เหมือนเดิม
- Mode B ตื่นแล้วได้ `Empty` จะลองใหม่ใน 10 s แทนการรายงานจากแถวเก่า
- รอบ MQTT average บังคับ `wx_timestamp` ของ object เช่นเดียวกับรายงาน APRS
- แถว SAT/HDOP ไม่ถูก sample ก่อน GNSS เผยแพร่ครั้งแรก แทนค่า 0
- ตัด calloc ของ TNC2 header ทำให้กรณีจองไม่ได้ได้ header เต็ม
- settings ไม่ว่างเมื่อมี mutex จะข้ามรอบ แทนการรายงานด้วย flags เดิม

รายการเทียบกับ oracle weather 80 กรณีอยู่ใน[บันทึกผล](benchmarks/phase5-snapshot-publication.md#oracle-และความต่างที่จัดประเภทแล้ว)

## งานที่ยังเปิด

- topic ของ MQTT sample ยังอ่าน `config.mqtt_topic` โดยไม่ถือ guard ตาม HEAD
- stack high-water, เวลา และ heap ของรอบจริง REQUIRES HARDWARE MEASUREMENT
