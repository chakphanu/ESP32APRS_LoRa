# บันทึก log ใน RAM

[English](log.md)

log ของ tracker, IGate, Digi และ weather เก็บใน RAM เป็นค่าเริ่มต้น ไม่เขียน flash
ใช้กับทุก env ที่มี `LOG_FILE` ส่วน env อื่นไม่มี logger

**log ใน RAM หายทั้งหมดเมื่อ reboot, เข้า deep sleep, ไฟดับ, อัปเดต firmware หรือ crash**
tracker ที่ตื่นจาก deep sleep จึงเห็นเฉพาะแถวตั้งแต่ตื่นครั้งล่าสุด
เมื่อเต็มจะทิ้งแถวเก่าที่สุดก่อน

เปิด `LOG_FLASH` เพื่อให้ taskAPRS เขียนไฟล์รายเดือนใน LittleFS เพิ่มจาก RAM
การเขียนอยู่ในเส้นทางส่ง APRS และทำให้ flash สึก เวอร์ชันก่อนหน้าเคยวัดได้ p95 ราว 130 ms
และสูงสุด 156 ms ต่อแถว tracker บนบอร์ด ยังไม่ได้วัดซ้ำหลังเปลี่ยนการตรวจ header

เมื่อชื่อหรือหน่วยของคอลัมน์เปลี่ยน ระบบจะเพิ่ม header ก่อนเขียนแถวถัดไป หน่วยตรงกับแถว sensor
taskAPRS เป็นผู้เขียนเพียงรายเดียว เก็บ hash ของชื่อไฟล์กับ header และขนาดที่คาดไว้ใน RAM แยกต่อชนิด
หลังรีสตาร์ตหรือเมื่อขนาดไฟล์เปลี่ยนผิดคาด ระบบจะตรวจ header ล่าสุดจากส่วนท้ายไฟล์ในขอบเขตจำกัด
ถ้ายืนยันไม่ได้จะเขียน header ซ้ำ ผู้อ่าน CSV จึงต้องยึด header ล่าสุดก่อนแต่ละแถว

เวลาใน log มาจากนาฬิการะบบ โดย taskGPS ดูแลการปรับเวลาจาก GNSS
ความเร็วและทิศทางมาจากข้อมูลชุดเดียวกับตำแหน่ง ถ้า GNSS ไม่มีข้อมูลการเคลื่อนที่จะเว้นทั้งสองช่อง
เมื่อใช้ตำแหน่งคงที่จะบันทึกเป็นศูนย์

## การตั้งค่า

`config.log` (JSON `logFile`) เป็น bit mask

| bit | ค่า | ชื่อ | ความหมาย |
|---:|---:|---|---|
| 0 | 1 | `LOG_TRACKER` | เก็บแถว tracker |
| 1 | 2 | `LOG_IGATE` | เก็บแถว IGate |
| 2 | 4 | `LOG_DIGI` | เก็บแถว Digi |
| 3 | 8 | `LOG_WX` | เก็บแถว weather |
| 4 | 16 | `LOG_STATUS` | ไม่มีผู้ใช้ |
| 5 | 32 | `LOG_FLASH` | เขียนแถวที่เลือกลงไฟล์รายเดือนด้วย |

เมื่ออัปเกรด เครื่องที่เปิด log ไว้จะหยุดเขียนไฟล์จนกว่าจะเปิด bit 5 เพราะ config เดิมไม่มี bit นี้
ยกเว้นเครื่องที่เคยตั้ง mask ผ่าน `AT+LOG` ให้มี bit 5 ไว้ก่อน ไฟล์เดิมยังเปิด ดาวน์โหลด และลบได้ในหน้า Storage

## เจ้าของข้อมูล

| ส่วน | เจ้าของ | หน้าที่ |
|---|---|---|
| `storage/log_format.cpp` | ผู้เรียก | จัด header และแถวลง buffer ที่มีขนาดจำกัด ข้อความที่ไม่พอดีถูกทิ้งทั้งบรรทัด |
| `storage/log.cpp` | taskAPRS | ถือ workspace 1,152 ไบต์ จับ settings, เวลา และตำแหน่ง ส่งเข้า store และไฟล์ |
| `storage/log_ring.cpp` | `LogStore` | FIFO แบบ Sans-I/O ทุกแถวชี้ไป header และแถวถัดไปของชนิดเดียวกัน |
| `storage/log_store.cpp` | storage | จอง RAM, lock และตัวนับ |
| `web/log_page.cpp` | AsyncTCP | ตารางในหน้า Storage และ `/logram` |
| `commands/log_commands.cpp` | ผู้เรียก AT | `AT+LOGSTAT?` และ `AT+LOGREAD=` |

```mermaid
flowchart LR
    REP["tracker, IGate, Digi, weather<br/>reports of taskAPRS"] --> FMT["log_format.cpp<br/>header and row"]
    FMT --> STORE[("LogStore in RAM<br/>PSRAM 64 KiB or 8 KiB")]
    FMT -->|only with LOG_FLASH| FILE[("monthly file<br/>in LittleFS")]
    STORE -->|one line for each lock| WEB["Storage page, /logram"]
    STORE -->|one line for each lock| AT["AT+LOGREAD, AT+LOGSTAT"]
    FILE --> DL["Storage page"]
```

- แถวแรกจอง PSRAM 64 KiB ถ้าไม่มีใช้ internal RAM 8 KiB และถือไว้จน reboot
  เครื่องที่ไม่เปิด log ไม่จอง จองไม่สำเร็จจะทิ้งแถว นับใน `NOMEM` และลองใหม่ทุก 10 นาที
  งานส่ง APRS ทำต่อตามปกติ
- ผู้อ่านคัดลอกครั้งละหนึ่งบรรทัดภายใต้ lock แล้วส่งหลังปล่อย lock ผู้อ่านที่วนอ่านจะหลีกให้
  แถวใหม่ที่รออยู่ taskAPRS จึงรอผู้อ่านแต่ละรายไม่เกินหนึ่งบรรทัด หรือการข้าม 16 แถว
- ห้ามจัดข้อความ จอง heap ทำ I/O หรือเขียน log ระหว่างถือ lock ของ store
- เว็บส่ง log ได้ครั้งละหนึ่งรายการ คำขอที่ซ้อนได้ 503

## หน้าเว็บและ AT

- System > Log File มีช่อง **Save to flash**
- Storage มีตาราง **RAM LOG** แสดงจำนวนแถวและเวลาแรกกับล่าสุด VIEW แสดง 100 แถวล่าสุด
  DOWNLOAD ให้ทุกแถวเป็น `trk-ram.csv`, `igate-ram.csv`, `digi-ram.csv` หรือ `wx-ram.csv`
  และ CLEAR RAM LOG ลบเฉพาะใน RAM ถ้าแถวถูกเขียนทับหรือลบระหว่างส่ง บรรทัดสุดท้ายขึ้นต้นด้วย `#`
  และบอกจำนวนแถวที่ขาด
- `AT+LOGREAD` ตอบเฉพาะบรรทัดที่ครบ และบอกจำนวนแถวที่ส่งกับที่พบในบรรทัดแรก แต่ละช่องทางส่งเพียง
  ความยาวที่รับได้ให้ `handleATCommand()` กฎการตัดแถวมีที่เดียวใน `log_commands.cpp`
  ดู[ตารางคำสั่ง](../atCommand_TH.md#คำสั่ง-log)

## ผลตรวจ

**MEASURED** build release เทียบ tree เดียวกันที่ถอดงาน log ออก หน่วยเป็นไบต์

| บอร์ด | static RAM | ต่าง | Flash | ต่าง |
|---|---:|---:|---:|---:|
| t_beam_s3_1w | 79,152 | +288 | 2,359,379 | +8,584 |
| NAWS4-ESP32S3 | 71,624 | +288 | 2,184,379 | +8,388 |
| heltec_htit_tracker | 77,804 | +288 | 2,231,443 | +8,248 |
| t_beam_s3_supreme | 78,732 | +288 | 2,255,935 | +8,536 |
| ttgo-lora32-v1_8MB (ไม่มี PSRAM) | 84,852 | +288 | 2,614,103 | +8,072 |
| lora-tracker, ttgo-t-beam-v1_2 (ไม่มี logger) | คงเดิม | 0 | คงเดิม | 0 |

heap ที่เพิ่มเมื่อมีแถวแรกคือ workspace 1,152 ไบต์ และ store ตามขนาดข้างต้น
stack frame บน S3 1W: `logTelemetry` 896 เป็น 544 ไบต์, `logWeather` 800 เป็น 128 ไบต์
และ `taskAPRS` 1,360 ไบต์เท่าเดิม

ตรวจบน host (**MEASURED**): เมื่อปิด `LOG_FLASH` ไม่มีการเรียก LittleFS จาก logger เมื่อเปิด
ผล 60,000 แถวสุ่มตรงกับ logger เดิมทุกไบต์ ผู้อ่านหนึ่งบรรทัดใน ring ที่เต็มใช้ p50 30 ns
จากเดิมที่ต้องไล่ข้ามแถวของชนิดอื่น 2,410 ns

**MEASURED** บน T-Beam 1W เมื่อปิด RF และเครือข่าย: เวลาก่อนถึง `pkgTxPush` ของ WX และ tracker
มี p50 ราว 2 ms จากเดิมราว 30 ms และไม่มีการเขียน flash

**REQUIRES HARDWARE MEASUREMENT**: เวลารอ lock เมื่อผู้อ่านชนกับ push พอดี, push ขณะดาวน์โหลดผ่านเว็บ,
stack high-water ของ AsyncTCP, ring ที่เต็ม, largest free block ของบอร์ดไม่มี PSRAM หลังจอง 8 KiB
และการดาวน์โหลดผ่านเบราว์เซอร์จริง
