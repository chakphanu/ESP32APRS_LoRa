# ข้อเสนอการส่งข้อมูล Sensor → Weather → APRS และ MQTT

สถานะเป็นแบบเสนอเพื่อพิจารณา อ้างโค้ดที่ 0acc7a6
[โครงสร้างที่ใช้จริง](firmware-weather.md) ยังใช้ Weather adapter อ่าน sen โดยตรง
เอกสารนี้ไม่เปลี่ยน firmware, protocol, schedule หรือค่าที่บันทึกไว้

## ข้อเสนอสำหรับ ESP32

ใช้พื้นที่เก็บ **ค่าล่าสุดที่เผยแพร่แล้ว** หนึ่งชุด มีเจ้าของการเขียนรายเดียวในแต่ละช่วง
ผู้อ่านขอสำเนาเมื่อถึงรอบของตนเอง ใช้ taskSensor และ taskAPRS ที่มีอยู่
เริ่มโดยไม่เพิ่ม task, broker, queue ต่อผู้รับ หรือการเรียก callback จาก sensor ไปยัง network

Sensor ให้ข้อมูลตรวจวัดพร้อมหน่วยและเวลาตาม mapping ที่ยอมรับแล้ว
Weather เป็นผู้ใช้ข้อมูลที่ต้องรักษาประวัติของตัวเอง ส่วน APRS กับ MQTT
รับผิดชอบว่าต้องเลือกมุมมองไหน จัดรูปอย่างไร และส่งเมื่อไร

~~~mermaid
flowchart LR
    subgraph S["taskSensor"]
        D["Drivers / bus leases"] --> C["SensorCore"]
        C --> R["Private working rows"]
    end
    R -->|commit| L[("Latest SensorSnapshot")]
    L -->|copy| W
    L -->|copy| O["Web / display / telemetry"]
    subgraph A["taskAPRS"]
        W["Weather adapter"] -->|one cycle| H["Weather history"]
        W --> F["Weather frame"]
        H -->|summary| F
        F --> P["APRS WX formatter"]
        F --> J["JSON formatter"]
        F --> G["WX log adapter"]
    end
    P --> Q["Existing TX queue"]
    J --> M["MQTT owner"]
    G --> SD["Storage"]
~~~

ลูกศร commit หมายถึงประกาศข้อมูลที่เสร็จแล้ว ลูกศร copy หมายถึงผู้อ่านดึงเมื่อพร้อม
ถ้าภายหลังต้องมีการแจ้งเตือน ให้ notification บอกเพียงว่าข้อมูลอาจเปลี่ยน
ผู้รับยังต้องอ่าน snapshot ใหม่ ไม่ส่ง pointer ของแถวที่กำลังถูกเขียน

## ยกตัวอย่างหนึ่งรอบ

สถานีใช้ช่อง 3 วัดอุณหภูมิ ช่อง 4 วัดความชื้น และช่อง 7 เก็บยอดฝนสะสม
ก่อนหน้านี้ Weather เห็นยอด 12.0 mm เมื่อเริ่มรอบใหม่ยอดเป็น 12.6 mm

| เหตุการณ์ | ผู้ทำงาน | สิ่งที่เปลี่ยน |
|---|---|---|
| ตัววัดอุณหภูมิและความชื้นตอบกลับใน transaction เดียว | Sensor | ประกาศสองแถวพร้อมกันเป็น revision 41 |
| ตัวนับฝนพร้อม | Sensor | ประกาศ revision 42 ช่อง 7 เป็น 12.6 mm ส่วนแถวอื่นคงเวลาวัดเดิม |
| ถึงรอบ WX เลข 80 | Weather | อ่าน revision 42 ครั้งเดียว เพิ่มฝน 0.6 mm และเลื่อนหน้าต่าง gust ครั้งเดียว |
| สร้างรายงาน APRS และ JSON แล้วบันทึก log | ผู้จัดรูปสามราย | อ่านข้อมูลรอบ 80 ชุดเดียวกัน เลือก sample หรือ average และรูปแบบของตน |
| Web เปิดดูซ้ำ หรือ APRS ต้องส่งใหม่ | Web หรือ TX | ไม่เลื่อนประวัติและไม่เพิ่มฝนอีกรอบ |
| มีข้อมูลใหม่ระหว่างจัดข้อความ | Sensor | ประกาศ revision 43 โดยไม่เปลี่ยนค่าที่กำลังใช้ในรอบ 80 |

revision เดียวกันแปลว่าเป็นภาพที่ประกาศพร้อมกัน แต่ละแถวอาจวัดคนละเวลา
เช่น อุณหภูมิทุก 5 s และแบตเตอรี่ทุก 60 s จึงต้องเก็บเวลารายแถว
ถ้าข้าม revision บางชุดแล้วยอดฝนเพิ่มจาก 12.6 เป็น 13.2 mm ในแหล่งเดิม
ยังคิด delta ได้ 0.6 mm แต่จะระบุไม่ได้ว่าตกในนาทีไหนหากไม่มีข้อมูลช่วงย่อย

## ขอบเขตการเขียนและการอ่าน

| เจ้าของ | เขียนได้ | ขอบเขตที่ผู้อื่นใช้ |
|---|---|---|
| Sensor worker | raw input, calibration, sum, counter, deadline, sample, average, validity | อ่านค่าที่ประกาศแล้วเท่านั้น |
| Sensor publication adapter | snapshot ที่ commit แล้วและ revision | คัดลอกทั้งชุดหรือเฉพาะแถวตาม mask |
| Weather owner ใน taskAPRS | cycle, ตัวผูกช่องที่ใช้จริงและประวัติฝนกับ gust | สรุปรอบ WX และมุมมองเฉพาะรายงาน |
| APRS adapter | ตำแหน่ง, timestamp ของ object, หน่วยและสัญลักษณ์ของ APRS, TNC2 | คิวเดิมเป็นเจ้าของผลที่ส่งต่อแล้ว |
| MQTT adapter | topic, การเลือก sample/average, รูปแบบ JSON | ส่งผ่านผู้ถือ MQTT client ตามแผน network |
| Web, จอ, telemetry และ logger | buffer ผลลัพธ์ของตัวเอง | อ่าน snapshot แล้วคืนสิทธิ์ก่อนทำ I/O |

**ข้อยกเว้นที่ต้องรักษา** เมื่อ worker ยืนยันการพักแล้วหรือหยุดอยู่
loop เป็นผู้ถือสิทธิ์ชั่วคราวเพื่อ invalidate ก่อนปลุกตาม src/sensors/worker.cpp
ต้องประกาศสถานะ invalid ผ่านช่องทางเดียวกันก่อนส่งมอบสิทธิ์คืนให้ worker
ISR ของ pulse ยังแตะเฉพาะ counter ที่มีอยู่ ไม่เรียก Weather หรือ mutex ของ snapshot

## ข้อมูลและ API ที่เสนอ

ตัวอย่าง C++ นี้เป็นสัญญาประกอบการออกแบบ ชื่อ API ยังไม่มีใน firmware

~~~cpp
struct Observation {
    double sample;
    double average;
    uint32_t sampledMs;
    uint32_t averagedMs;
    uint32_t sampleSeq;
    uint32_t sourceEpoch;
};

struct SensorSnapshot {
    Observation rows[SENSOR_NUMBER];
    uint32_t inputsVersion;
    uint32_t revision;
    uint32_t publishedMs;
    uint16_t visible;
    uint16_t averaged;
};

enum class ReadStatus { Ok, Empty, Busy, ConfigChanged };
ReadStatus copyLatest(SensorSnapshot &out, uint32_t expectedInputsVersion);

struct WeatherCycle {
    uint32_t id;
    int64_t utc;
    int utcDay;
};

bool advance(WeatherHistory &state, const WeatherCycle &cycle,
             const SensorSnapshot &input, const WeatherPlan &plan);
void project(const SensorSnapshot &input, const WeatherPlan &plan,
             const WindowSummary &summary, Report view, WeatherData &out);
~~~

- inputsVersion มาจากเจ้าของ config เฉพาะการเปลี่ยนข้อมูลที่เกี่ยวกับ sensor
  เช่น ช่อง บัส สมการ หน่วย และช่วงเฉลี่ย Worker เลือก version นี้พร้อม input ที่ยอมรับ
  การเขียน wx_flage และการอ่าน Web ไม่ควรทำให้ version นี้เปลี่ยน
  ไม่ใช้ generation ของ ticket ใน SensorCore เป็นตัวแทน version ของ config ทุกชนิด
- revision เปลี่ยนเมื่อประกาศผล transaction หรือ invalidate
  sampleSeq ของแถวเปลี่ยนเฉพาะเมื่อแถวนั้นได้ sample ใหม่
  จึงแยกการวัดซ้ำที่ได้ค่าเท่ากันออกจากการอ่านผลเดิมซ้ำได้
- sourceEpoch บอกความต่อเนื่องของแหล่งวัด เปลี่ยนเมื่อเปลี่ยนต้นทางหรือยอดเริ่มนับใหม่
  ถ้าผู้ผลิตเก็บยอดฝนเดิมไว้หลังเปลี่ยน calibration ให้รักษาความต่อเนื่องตามกฎเดิม
  การเปลี่ยน sensor คนละช่องไม่ควรล้างประวัติฝนที่ยังใช้ได้
- WeatherPlan มี mappingVersion ของตัวเองพร้อม inputsVersion ที่คาดไว้
  สร้างจากการอ่าน config เพียงครั้งเดียวต่อรอบ ถ้า source ของ rain หรือ gust เปลี่ยน
  เริ่มฐานของ field ที่เปลี่ยนใหม่โดยไม่ล้างประวัติ field อื่น
- ยึด sample และ average แบบ double ตามโค้ดเดิม ให้แต่ละ formatter แปลงหน่วยท้ายทาง
  ไม่เก็บค่าที่ clamp เป็น 99 สำหรับ APRS เป็นความชื้นต้นทางของ JSON หรือ log

## การ commit ข้าม task

1. ใช้ SensorCore และแถวทำงานเดิมระหว่างเริ่ม I/O และลงผลรายแถว
   หลัง finishRead ยอมรับ ticket ให้เผยแพร่ผลที่ลงสำเร็จและสถานะที่เกี่ยวข้องพร้อมกัน
   แถวที่วัดไม่สำเร็จยังคงค่าและเวลาเดิมตามนโยบาย retry
   อย่าใช้ผล success ของ trigger ตัดสินว่าแถวอื่นได้รับข้อมูลหรือไม่
2. ใช้ static FreeRTOS mutex หนึ่งตัวใน adapter กับ RAII ช่วงคัดลอกสั้น ๆ
   ไม่มี mutex ในฟังก์ชันคำนวณหรือ ISR และไม่มีการถือ settings lock ซ้อนกับ snapshot lock
   จองที่เก็บก่อนเริ่ม task ไม่จอง heap ตอนอ่านหรือ publish
3. ให้ผู้อ่านใช้ try-lock แล้วจัดการ Busy ตามงาน เช่น Web ส่งค่าที่ถืออยู่พร้อมอายุ
   หรือรอรอบถัดไป ถ้า writer พลาดการขอสิทธิ์ให้รวมรายการแถวที่เปลี่ยนไว้รอ publish
   ไม่ยืนยันการ invalidate ก่อน wake จนสถานะใหม่พร้อมอ่าน
   ต้องทวนเวลารอสูงสุดและการไม่อดสิทธิ์ของ writer ก่อนนำไปใช้
4. คัดลอกแล้วคืน lock ก่อนคำนวณ pressure, จัดข้อความ, เขียน SD หรือส่ง network
   ถ้า inputsVersion ไม่ตรง ให้ลองเมื่อ worker รับค่าใหม่แล้ว
   ห้ามเอาค่าเก่าไปแสดงพร้อมหน่วยใหม่ และไม่แทนความไม่พร้อมด้วยเลขศูนย์
5. ไม่ส่ง reference เข้า snapshot ที่ writer แก้ได้ การสลับ pointer A/B อย่างเดียว
   ยังไม่กำหนดว่าเมื่อไร writer กลับมาใช้ช่องเดิมได้
   ถ้าต้องถือข้าม task นาน ให้ส่งสำเนาที่มีเจ้าของชัดเจน

## การเดินเวลาของ Weather

- คงการเรียกจริงที่ taskAPRS ช่วงแรก ใช้จุดที่สร้าง WX รอบตามกำหนดเป็นผู้สร้าง cycle
  และให้ advance ทำงานได้ครั้งเดียวต่อ cycle ก่อนแยกทาง format และส่ง
  การ render ซ้ำ การส่งซ้ำ หรือการอ่าน JSON average รอบ 600 s ไม่เรียก advance
- ในรอบเดียว ให้เก็บ snapshot, plan และสรุปหน้าต่างไว้กับเจ้าของจนสร้างทุกผลลัพธ์เสร็จ
  project เลือก APRS, JSON sample, JSON average หรือมุมมอง logger
  ส่ง WeatherData ที่ใช้ชั่วคราวให้ formatter โดย const reference
  ถ้ารอบ JSON มาถึงต่างเวลาให้อ่านค่าล่าสุดและใช้เพียง summary ที่แหล่งยังตรงกัน
  ไม่ดึง snapshot ใหม่ตรงกลางการสร้างข้อความชุดเดียวกัน
- ฝนใช้ยอดสะสมของแหล่งเดิมและคำนวณผลต่างครั้งเดียว
  ถ้าต้องรักษาเหตุการณ์ทุกช่วงเวลา ต้องเก็บ time bucket หรือ event ครบตามความละเอียดนั้น
  snapshot ล่าสุดเพียงอย่างเดียวรับประกันรายละเอียดนั้นไม่ได้
- ลมกระโชกในโค้ดปัจจุบันใช้ค่าสูงสุดห้ารอบ ไม่ได้วัดทุกตัวอย่างในห้านาที
  ประวัติฝน 1,440 ช่องอาจครอบคลุมน้อยกว่า 24 ชั่วโมงหากบันทึกถี่กว่าหนึ่งนาที
  การเปลี่ยนเป็นหน้าต่างเวลาจริงต้องกำหนดวิธีรวมข้อมูลและตรวจหน่วยแยกจากงานย้าย
- ใช้ monotonic time แบบลบ unsigned สำหรับอายุภายใน boot และ UTC สำหรับขอบวัน
  ต้องกำหนดการเปิดเครื่องใหม่ การเลื่อนเวลา และการข้ามวันเมื่อนาฬิกาปรับย้อน
  ก่อนเปลี่ยนกฎสะสมที่มีอยู่

## ขนาดและต้นทุน

**MEASURED** คอมไพล์เฉพาะโครงข้อมูลตัวอย่างด้วย flags ของ target ทั้งหก
ที่ใช้ทวน firmware ตรวจขนาด symbol จาก object ของ GCC 13.2 และ 14.2
ได้ขนาดเหมือนกันบน S3, ESP32 รุ่นดั้งเดิม และ C3

| รายการ | ไบต์ | อายุ |
|---|---:|---|
| SensorData เดิม 10 แถว | 480 | เก็บไว้เป็น working rows ระหว่างย้าย |
| Observation 1 แถว | 32 | อยู่ใน SensorSnapshot |
| SensorSnapshot สำหรับ 10 แถว | 336 | เก็บหนึ่งชุดที่ผู้ผลิต ใช้อีกหนึ่งชุดที่ taskAPRS หากอ่านครบ |
| WeatherPlan ตัวอย่าง | 64 | 26 คู่ channel/average, version สองค่าและ interval |
| WindowSummary ตัวอย่าง | 20 | gust, rain สามช่วง และ cycle id |
| WeatherData ปัจจุบัน | 100 | ใช้ซ้ำได้เมื่อสร้างรายงานเรียงกัน |

**INFERRED** หากกันที่ไว้ถาวรให้ publisher และ taskAPRS คนละชุด
ต้องเผื่อ 672 B เพิ่มจาก working rows เดิมสำหรับ snapshot สองชุด
ยังไม่รวม mutex, metadata ของเจ้าของ, plan, summary, alignment ของส่วนรวม
และสำเนาของผู้ใช้อื่น ห้ามนำ 336 ไปลบจาก 480 แล้วสรุปว่าคืน RAM ได้
ผู้อ่านที่ต้องการเพียงช่องเดียวอาจขอเฉพาะช่องเดียว
ไม่ต้องคัดลอกประวัติฝน 11,520 B หรือ Configuration เต็มชุดไปให้ผู้รับ

## ลำดับย้ายที่แนะนำ

1. เพิ่ม copyLatest ใน sensor adapter และทดสอบกับผู้เขียนจริงก่อนเปิดทางผู้ใช้
   จุดตั้งต้นคือ src/sensors/core.cpp, worker.cpp และ rows.cpp
2. ให้ src/weather/adapter.cpp อ่านผ่าน API เดียวกัน แล้วแยก advance กับ project
   ใน src/weather/fields.cpp และ rain.cpp เก็บทางเดิมเทียบ byte และเวลาในชุดทดสอบ
3. ให้ APRS กับ JSON ใช้ข้อมูลรอบเดียวกัน ทวน logWeather ใน src/storage/log.cpp
   ซึ่งปัจจุบันเลือก average ด้วยเงื่อนไขต่างออกไป อย่าปรับนโยบายเงียบ ๆ
4. ย้าย Web, จอ และ telemetry ทีละผู้ใช้ แล้วปิดการเข้าถึง sen จากภายนอกเมื่อไม่มีผู้เรียก
   หากต้องการแจ้งเตือนจึงประเมิน task notification เพิ่มจากผลวัด

**เกณฑ์ตรวจรับ** ทวนเมื่ออัปเดตสองแถวพร้อมกันและเมื่อสำเร็จแถวเดียว เปลี่ยน config
ระหว่างรายงาน ปลุกแล้วอ่านก่อน sample ใหม่ อ่านหลายครั้งในเวลาเดียวกัน
และส่งซ้ำหลังคิวไม่ว่าง ตรวจว่าไม่เกิดการนับฝนซ้ำ ไม่มีประวัติข้ามแหล่ง
ไม่เปลี่ยนลำดับข้อมูลหรือสร้าง allocation ต่อรอบ วัด p50/p95 เวลาถือ lock
และเวลารวมต่อรายงานพร้อม stack watermark, largest block และ deadline บนบอร์ด
ใช้ [ผล weather เดิม](benchmarks/phase4-weather.md) เป็นฐานเทียบรายส่วน
