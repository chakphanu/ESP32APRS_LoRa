# เอกสารสำหรับผู้พัฒนาเฟิร์มแวร์

เริ่มที่[โครงสร้างเฟิร์มแวร์](architecture.md) คู่มือผู้ใช้อยู่ในโฟลเดอร์ [docs](..)

| เอกสาร | เนื้อหา |
|---|---|
| [architecture.md](architecture.md) | ภาพรวม, task, เจ้าของข้อมูล, FSM, วิทยุ และกติกาหน้าเว็บ |
| [product-line.md](product-line.md) | การเลือก board, feature และ driver ต่อ product |
| [extending.md](extending.md) | ขั้นตอนเพิ่ม board, product, sensor และ network provider |
| [bus-sensor.md](bus-sensor.md) | เจ้าของ I2C, UART และขอบเขตของ sensor |
| [local-sensors.md](local-sensors.md) | ตัวนับ pulse, ขาดิจิทัล และแหล่งข้อมูลในเครื่อง |
| [weather.md](weather.md) | ขอบเขตไฟล์และกฎของ weather |
| [weather-data-flow.md](weather-data-flow.md) | ข้อมูลจาก sensor และ GNSS ไปยัง APRS, MQTT และ log |
| [log.md](log.md) | log ใน RAM และการเขียนลง flash |
| [radio-standby.md](radio-standby.md) | วิทยุเมื่อพักและตื่น |
| [signed-at.md](signed-at.md) | รูปแบบและข้อจำกัดของคำสั่ง AT ที่ลงลายเซ็น |
