# ขอบเขตของ weather

## ลำดับงาน

แยก src/sensors/weather.cpp เดิมที่ c338ea3 โดยเทียบ output ของรายงาน
และการเปลี่ยนสถานะในแต่ละรอบ ใช้ fixtures ที่ระบุเวลาและค่าตรวจวัดได้แน่นอน
จากนั้นที่ `fb00571` และ `e793807` แยก advance ออกจาก project และให้รายงานทุกทาง
อ่านจาก snapshot ของ sensor และ GNSS ชุดเดียวต่อรอบ ดู[การส่งข้อมูลข้าม task](sensor-weather-design.md)
คงลำดับการแก้เรื่อง protocol ตาม 4.5 และการปรับ persisted config ตาม 4.8b

## ส่วนที่แยก

| ส่วน | สิ่งที่เป็นเจ้าของ | ขอบเขตที่ไม่ควรข้าม |
|---|---|---|
| include/weather/data.h | WeatherData และ bit ของแต่ละ field | เป็นชนิดข้อมูลที่ใช้ได้ใน C++ มาตรฐาน |
| include/weather/binding.h | Binding, Plan และ fieldCount 26 ช่อง | ข้อมูลธรรมดา ไม่อ่าน config |
| include/weather/report.h | ReportPlan, ReportFrame และ API ของรอบ WX | taskAPRS เท่านั้นที่ใช้ frame |
| include/weather/logger.h | LogCell และ logValue ตามกฎ logger เดิม | Sans-I/O ใช้โดย storage |
| src/weather/core.h และ fields.cpp | readValue จาก Readings, advance, project, Summary และ Cycle | advance ครั้งเดียวต่อ cycle id ส่วน project ไม่เปลี่ยน state |
| src/weather/rain.cpp | กฎ delta ตาม sourceEpoch, ประวัติ 24 ชั่วโมงและยอดตั้งแต่เที่ยงคืน UTC | ใช้เวลาที่รับมา และพื้นที่ที่ผู้เรียกเป็นเจ้าของ |
| src/weather/aprs.cpp และ json.cpp | สร้าง payload ลง buffer ที่มี capacity พร้อมคืนความยาว | รับข้อมูลแบบ const ไม่อ่าน clock, config หรือบัส |
| src/weather/adapter.cpp | History, Summary ล่าสุด, cycle id, ReportFrame, ที่เก็บฝน และ facade เดิม | ไม่ถือ settings guard ระหว่าง copyCurrent, จอง หรือจัดข้อความ |
| src/aprs/weather_report.cpp | จับ ReportPlan, เลือกตำแหน่ง, TNC2 header และรอบ MQTT average | ไม่มี String หรือ heap ในทางรายงาน |

**แนวทาง abstraction** ใช้โครงสร้างข้อมูลและฟังก์ชันพารามิเตอร์ชัดเจน
แทนการสร้าง service ต่อ transport หรือเพิ่ม virtual call ต่อ field
core รับ `SensorSnapshot` ที่คัดลอกแล้ว ประวัติเป็น state ที่ส่งโดย reference
จึงทดสอบหลายสถานีแยกกันได้ ผู้เรียกใน firmware มีเพียง taskAPRS
`getRawWx` กับ `getWxJson` เป็น facade แบบ project-only ที่ไม่มีผู้เรียกใน firmware
คงส่วนประกอบ TNC2 และการส่ง MQTT ไว้ในชั้น APRS ตามเดิม

## หลักตรวจรับ

- เริ่มจากผลเดิมของทั้ง 26 field และลำดับที่สังเกตได้จริง ตรวจคาบ
  average, ค่าความดันเมื่อมีและไม่มีอุณหภูมิ, ลมกระโชกห้ารอบ, ฝน
  1,440 ช่องและช่วง 86,400 วินาที รวมกรณีจองประวัติไม่ได้
- คง reference ของ `collect` เดิมไว้ใน `tests/weather_core/legacy.*` เพื่อเทียบ byte
  ของ APRS และ JSON กับเส้นทางใหม่ ความต่างที่ตั้งใจต้องจัดประเภทใน
  [ผลตรวจ](benchmarks/phase5-snapshot-publication.md#oracle-และความต่างที่จัดประเภทแล้ว)
- แยกความแตกต่างเดิมของรายงาน APRS, JSON และ logger คงกฎ WX mask,
  การใช้ timestamp และกฎเลือกค่าของ logger ก่อนปรับ policy ภายหลัง
- ทดสอบ Busy, Empty, ConfigChanged, render ซ้ำโดยไม่ advance, ข้อความยาวตามด้วยสั้น
  ใน `frame.text` และฝนข้าม calibration กับขอบ interval
- ค่าที่เกินกำหนด (อายุเกินคาบอ่านบวก 30 s ตาม `sampleOverdue`) ไม่อยู่ในรายงาน MQTT และ log
  แต่ละรูปแบบแสดงเหมือนแถวที่ไม่ valid ฝนที่ตกระหว่างนั้นนับครั้งเดียวเมื่อตัวนับกลับมา
- sensor ชนิด Current ให้ค่าเป็น A และ Power เป็น W ทุกรุ่น driver แปลงหน่วยของชิปเอง
  field `I` ของ APRS, `Current` ของ MQTT และหน้า weather เป็น mA โดย `project` แปลงที่เดียว
  หน้า sensor, จอ และ log แสดงสองชนิดนี้ด้วยทศนิยมสามตำแหน่งตาม `readingDigits`
  ไฟล์ settings ที่ key `sensorUnits` ต่ำกว่ารุ่นนี้หรือไม่มี ถูกแปลงตอนโหลดโดย `config/normalize.cpp` แล้วบันทึกหนึ่งครั้ง
  หลังเริ่มระบบ รายการที่ผู้ใช้ต้องตรวจอยู่ใน [release notes](release-notes.md)
- ตรวจ formatter โดยไม่มี Arduino และทดสอบ adapter กับ caller จริง
  ทวน release ทั้งหกบอร์ดและนับ heap, เวลา และ stack บน 1W แยกจากผลจำลอง
  ห้ามส่ง packet จริงในงานวัดนี้
