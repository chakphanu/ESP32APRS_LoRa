# ค่าตั้งของหน้าเว็บเก่าอยู่ที่ไหน

[English](web-ui-map.md)

หน้าใหม่คง tab, หมวด และ label ของหน้าเก่าไว้ โดย tab จัดเป็นกลุ่ม ตารางนี้มีทุกช่องของ
หน้าเก่าช่องละครั้ง *Now* ว่างเมื่อ label ยังเหมือนเดิม
*Setting* คือชื่อใน settings API (`/api/v1/settings/<group>`) กลุ่มที่มี
หลายแถว เช่น sensor สิบตัว แสดงไว้ที่นี่ครั้งเดียว tests/web_settings เทียบ
label กับ `web/text.js`

ในทุกหน้า: "Apply Change" บันทึกหนึ่งหมวดและแจ้งผลข้างปุ่ม "Undo" คืน
ค่าที่เก็บไว้กลับมา ช่องที่อุปกรณ์ปฏิเสธจะถูกทำเครื่องหมายและอธิบาย

## ส่วนที่ตั้งใจให้ต่างจากเดิม

| หน้า | อะไร | เหตุผล |
|---|---|---|
| All | TX Channel, Location และกลุ่มสวิตช์ที่คล้ายกันอยู่ในแถวเดียว | สั้นกว่า และเป็นเรื่องเดียวกัน |
| All | มีบรรทัดด้านล่างบอกเมื่ออุปกรณ์ไม่ตอบ | ค่าบนหน้าอาจเป็นค่าเก่าในตอนนั้น |
| Logging | แท็บใหม่ของ NAWS4 อยู่ระหว่าง File กับ Memory แสดง debug log ขณะที่เกิดขึ้น กรองและดาวน์โหลดได้ มีเฉพาะเมื่อเปิด `Logging page` ในหน้า System | เดิมดูได้ทาง serial port เท่านั้น |
| Memory | แท็บใหม่อยู่ระหว่าง File กับ About (ต่อจาก Logging บน NAWS4) แสดงว่าใครจอง RAM ไว้เท่าไร และ stack ของแต่ละ task | เดิมหน้าเว็บบอกแค่ส่วนที่ใช้และว่าง |
| All | แท็บแบ่งเป็นสี่กลุ่ม กลุ่มละสี: DashBoard กับ MSG ตามด้วยหน้าของสถานี เครือข่าย และตัวเครื่อง | MSG ใช้บ่อย และหน้าที่เกี่ยวกันอยู่ด้วยกัน |
| All | LOG OUT เปิดหน้าต่าง login ของเบราว์เซอร์ ให้กดยกเลิกเพื่อคงสถานะ logged out | มีวิธีนี้เท่านั้นที่ทำให้เบราว์เซอร์ลืม login |
| All | เมนูเลือกภาษาข้าง Theme: คำอธิบาย คำเตือน และข้อผิดพลาดเป็นภาษาไทยหรืออังกฤษ ชื่อยังเป็นภาษาอังกฤษ ค่าที่เลือกบันทึกในอุปกรณ์ | ชื่อเป็นชื่อที่ใช้ในคู่มือและผู้ใช้คนอื่น |
| All | ถามก่อนออกจากหน้าที่มีค่าแก้แล้วยังไม่ได้บันทึก | กดผิด tab ทีเดียวสิ่งที่พิมพ์ก็หาย |
| MOD, WiFi | บรรทัดใต้ Enable บอกว่าอะไรใช้ port, bus หรือเครือข่ายอยู่ แม้จะปิดไว้ | GNSS, modem, จอ และการเปิดตั้งแต่จ่ายไฟ ไม่สนใจสวิตช์นี้ |
| MOD, System | บรรทัดใต้ขาบอกว่าอะไรอื่นใช้ขานี้ หรือบอร์ดต่อขานี้ไว้แล้ว | สองส่วนบนขาเดียวกันใช้งานไม่ได้ และไม่มีอะไรบอก |
| DashBoard | มี card เปิดขึ้นที่ไฟแต่ละดวงของ Modes Enabled และ Network Status เปิดได้ด้วยเมาส์ การแตะ หรือคีย์บอร์ด | เดิมรายละเอียดอยู่หน้าอื่น เช่น PPPoS Status ในหน้า About |
| DashBoard | card ของ PPPoS มีแถว Status บอกว่าโมเด็มกำลังทำอะไร เพราะอะไร และอีกกี่วินาทีจะลองใหม่ | เดิมไม่มีที่ใดบอกว่าโมเด็มไม่ online เพราะอะไร |
| DashBoard | บนโทรศัพท์ LAST HEARD มีหก column ส่วนที่เหลือเปิดได้ด้วย callsign | ใส่มากกว่านี้ไม่พอ |
| DashBoard | ปุ่มบนหัว LAST HEARD ขยายตารางเต็มความกว้าง card ด้านข้างจะหายไปจนกว่าจะกดอีกครั้ง browser จำค่าไว้ ไม่มีบนโทรศัพท์ | path ของ packet เคยตกเป็นหลายบรรทัด |
| DashBoard | LAST HEARD มีแถวแยกตามวิทยุแต่ละตัว และอีกแถวสำหรับ Internet สถานีเดียวจึงขึ้นสองครั้งได้ | UHF กับ VHF เป็นคนละ link และสำเนาจาก Internet เคยบังค่าที่วิทยุรับได้ |
| DashBoard | LAST HEARD มี SNR และ Airtime ส่วน Radio Info มี airtime ที่รับได้และจำนวน CRC error และหน้าของสถานีมีสถิติสัญญาณ | ของใหม่: แสดงว่า packet รับมาได้อย่างไร |
| DashBoard | LAST HEARD แสดงวันที่เฉพาะเมื่อไม่ใช่วันนี้ และหน่วยอยู่ในหัวตาราง | หนึ่งบรรทัดต่อหนึ่งสถานี |
| DashBoard | วิทยุทั้งสองตัวใช้ label เดียวกัน: Modem และ BW ไม่ใช่ Modem Mode และ Band Width | หนึ่งคำต่อหนึ่งสิ่ง |
| Radio | แสดงเฉพาะช่องของ modem ที่เลือก | ช่องอื่นไม่ได้ใช้ |
| Radio, DashBoard | TX Power คือของชิปวิทยุ "Output after external PA" อยู่ใต้ลงมาเมื่อบอร์ดมี | ตัวเลขเดิมเป็นผลรวมของทั้งสอง โดย gain ผิดบนบางบอร์ด |
| Radio | PA และ Max Power ไม่แสดงเมื่อรู้ output ของบอร์ด | ตารางของผู้ผลิตมาแทน |
| WX | "Weather now" อยู่เหนือค่าตั้ง | ของใหม่: แสดงว่ารายงานจะมีอะไร และเป็นส่วนที่เปิดดูบ่อย |
| DashBoard | VBat, IBat, Batt(%) และ VSolar ย้ายจากแถวบนไปอยู่ใน card Power ส่วน card Sensors แสดง sensor ที่ใช้อยู่ โดยไม่แสดงแถวที่ Power แสดงแล้ว | แถวบนเป็นเรื่องของตัวอุปกรณ์ และค่า sensor เคยดูได้เฉพาะในหน้าของมัน |
| IGATE | ตัวนับ INET2RF อยู่เหนือค่าตั้ง | ส่วนที่ไว้ดูอยู่เหนือส่วนที่ไว้ตั้ง |
| WX | sensor ที่ไม่ได้ใช้อยู่ใต้ "Show unused" | มี 26 แถว ซึ่งสถานีหนึ่งใช้ไม่กี่แถว |
| IGATE, DIGI, TRACKER, TLM | ช่องของ telemetry คือ CH A1 ถึง A5 และ B1 ถึง B8 ปิดอยู่ตอนแรก | ยาว และเปลี่ยนไม่บ่อย |
| SENSOR | sensor ที่ปิดอยู่จะพับไว้ มีตารางค่าอยู่ด้านบน | เป็นสิบกลุ่มยาว ซึ่งสถานีหนึ่งใช้ไม่กี่กลุ่ม |
| MSG | CHAT MESSAGE อยู่เหนือ Message Configuration | คนเปิดหน้านี้เพื่ออ่านและเขียน |
| MSG | มีคำเตือนใต้ AES Key ขณะเปิด Encryption ด้วย key ของอุปกรณ์ใหม่ | key นั้นเป็นที่รู้กันทั่ว |
| MSG | บนโทรศัพท์แต่ละข้อความเป็นบล็อก โดยข้อความอยู่ใต้ callsign | เดิมข้อความเหลือบรรทัดละคำเดียว |
| VPN | ช่องค่าใต้ Enable พับอยู่ใน Manual fields และใช้ไฟล์ .conf กรอกให้ได้ | ไม่ต้องพิมพ์ key และวิธีปกติคือใช้ไฟล์ |

## Radio

### Radio Module

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `radio.enable` |
| Chip Type |  | `radio.chip` |
| Modem |  | `radio.mode` |
| Frequency |  | `radio.freq` |
| Offset Freq |  | `radio.freq_offset` |
| PA |  | `radio.pa_gain` |
| Max Power |  | `radio.max_power` |
| TX Power | TX Power (internal PA) | `radio.power` |
| LNA |  | `radio.lna_gain` |
| RX Boost |  | `radio.rx_boost` |
| CAD |  | `radio.cad` |
| Preamble Length |  | `radio.preamble` |
| BW |  | `radio.bandwidth` |
| AX.25 Protocol |  | `radio.ax25` |
| (new) | Truncate Long Frames | `radio.truncate` |
| TX Time Slot |  | `transmit.tx_timeslot` |

### LoRa Modem Configuration

| Old label | Now | Setting |
|---|---|---|
| Spread Factor |  | `radio.sf` |
| Sync Word |  | `radio.sync` |
| Coding Rate |  | `radio.cr` |
| Buttons VHF, UHF, AS923 | ปุ่มเดิม | - |

### GFSK Modem Configuration

| Old label | Now | Setting |
|---|---|---|
| Baud Rate |  | `radio.bitrate` |
| Shaping |  | `radio.shaping` |
| Encoding |  | `radio.encoding` |

### Radio Module 2

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `radio2.enable` |
| Chip Type |  | `radio2.chip` |
| Modem Mode |  | `radio2.mode` |
| Frequency |  | `radio2.freq` |
| Offset Freq |  | `radio2.freq_offset` |
| PA |  | `radio2.pa_gain` |
| Max Power |  | `radio2.max_power` |
| TX Power | TX Power (internal PA) | `radio2.power` |
| LNA |  | `radio2.lna_gain` |
| RX Boost |  | `radio2.rx_boost` |
| CAD |  | `radio2.cad` |
| Preamble Length |  | `radio2.preamble` |
| Band Width |  | `radio2.bandwidth` |
| AX.25 Protocol |  | `radio2.ax25` |
| (new) | Truncate Long Frames | `radio2.truncate` |

### LoRa Modem Configuration of radio 2

| Old label | Now | Setting |
|---|---|---|
| Spread Factor |  | `radio2.sf` |
| Sync Word |  | `radio2.sync` |
| Coding Rate |  | `radio2.cr` |
| Buttons VHF, UHF, AS923 | ปุ่มเดิม | - |

### GFSK Modem Configuration of radio 2

| Old label | Now | Setting |
|---|---|---|
| Baud Rate |  | `radio2.bitrate` |
| Shaping |  | `radio2.shaping` |
| Encoding |  | `radio2.encoding` |

## IGATE

### [IGATE] Internet Gateway Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `igate.enable` |
| Station Callsign |  | `igate.callsign` |
| Station SSID |  | `igate.ssid` |
| Station Symbol: Table, Symbol | Station Symbol | `igate_beacon.symbol` |
| Item/Obj Name |  | `igate_beacon.object` |
| PATH |  | `igate_beacon.path` |
| Server Host |  | `server.server` |
| Server Port |  | `server.port` |
| Server Filter |  | `igate.server_filter` |
| Text Comment |  | `igate_beacon.comment` |
| Text Status |  | `igate_beacon.status` |
| Text Status: Interval | Text Status Interval | `igate_beacon.status_interval` |
| RF2INET |  | `igate.rf_to_inet` |
| INET2RF |  | `igate.inet_to_rf` |
| Time Stamp |  | `igate_beacon.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Beacon |  | `igate_beacon.beacon` |
| Interval |  | `igate_beacon.interval` |
| Location: Fix, GPS | Location | `igate_beacon.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `igate_beacon.via_rf` |
| TX Channel: RF2 | RF2 | `igate_beacon.via_rf2` |
| TX Channel: Internet | Internet | `igate_beacon.via_inet` |
| Latitude |  | `igate_beacon.latitude` |
| Longitude |  | `igate_beacon.longitude` |
| Altitude |  | `igate_beacon.altitude` |

### PHG

| Old label | Now | Setting |
|---|---|---|
| Radio TX Power, Antenna Gain, Height, Antenna/Direction | ตัวเลือกเดิม ซึ่งเติมค่าลงใน PHG Text | - |
| PHG Text |  | `igate_beacon.phg` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `igate_beacon.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `igate_channel.sensor` |
| Name |  | `igate_channel.name` |
| Unit |  | `igate_channel.unit` |
| Precision |  | `igate_channel.precision` |
| EQNS a | a | `igate_channel.factor_a` |
| EQNS b | b | `igate_channel.factor_b` |
| EQNS c | c | `igate_channel.factor_c` |
| (new) | Factor | `igate_channel.factor` |
| Offset |  | `igate_channel.offset` |

### [IGATE] Filter: Filter RF to Internet

| Old label | Now | Setting |
|---|---|---|
| Message |  | `rf_to_inet.pass_message` |
| Status |  | `rf_to_inet.pass_status` |
| Telemetry |  | `rf_to_inet.pass_telemetry` |
| Weather |  | `rf_to_inet.pass_weather` |
| Object |  | `rf_to_inet.pass_object` |
| Item |  | `rf_to_inet.pass_item` |
| Query |  | `rf_to_inet.pass_query` |
| Buoy |  | `rf_to_inet.pass_buoy` |
| Position |  | `rf_to_inet.pass_position` |
| ALL |  | `rf_to_inet.pass_all` |
| (new) | Mic-E | `rf_to_inet.pass_mice` |
| (new) | Third party | `rf_to_inet.pass_thirdparty` |

### [IGATE] Filter: Filter Internet to RF

| Old label | Now | Setting |
|---|---|---|
| Message |  | `inet_to_rf.pass_message` |
| Status |  | `inet_to_rf.pass_status` |
| Telemetry |  | `inet_to_rf.pass_telemetry` |
| Weather |  | `inet_to_rf.pass_weather` |
| Object |  | `inet_to_rf.pass_object` |
| Item |  | `inet_to_rf.pass_item` |
| Query |  | `inet_to_rf.pass_query` |
| Buoy |  | `inet_to_rf.pass_buoy` |
| Position |  | `inet_to_rf.pass_position` |
| (new) | Mic-E | `inet_to_rf.pass_mice` |
| (new) | Third party | `inet_to_rf.pass_thirdparty` |

## WX

### [WX] Weather Station

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `weather.enable` |
| Station Callsign |  | `weather.callsign` |
| Station SSID |  | `weather.ssid` |
| Object Name |  | `weather.object` |
| PATH |  | `weather.path` |
| Text Comment |  | `weather.comment` |
| Time Stamp |  | `weather.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `weather.interval` |
| Location: Fix, GPS | Location | `weather.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `weather.via_rf` |
| TX Channel: RF2 | RF2 | `weather.via_rf2` |
| TX Channel: Internet | Internet | `weather.via_inet` |
| Latitude |  | `weather.latitude` |
| Longitude |  | `weather.longitude` |
| Altitude |  | `weather.altitude` |

### SENSOR: Selection

สวิตช์ ช่อง sensor และ Sample หรือ Average ของแต่ละ field ตอนนี้เป็นตัวเลือกเดียว เช่น
"SENSOR#1 Temp (average)" หรือ "NONE" field ที่ไม่มี sensor อยู่ใต้ "Show unused"

| Old label | Now | Setting |
|---|---|---|
| Wind Course |  | `weather_sources.wind_dir` |
| Wind Speed |  | `weather_sources.wind_speed` |
| Wind Gust |  | `weather_sources.wind_gust` |
| Temperature |  | `weather_sources.temperature` |
| Rain 1hr |  | `weather_sources.rain` |
| Rain 24hr |  | `weather_sources.rain_24h` |
| Rain Midnight |  | `weather_sources.rain_midnight` |
| Humidity |  | `weather_sources.humidity` |
| Barometric |  | `weather_sources.pressure` |
| Luminosity |  | `weather_sources.luminosity` |
| Snow |  | `weather_sources.snow` |
| Soil Temperature |  | `weather_sources.soil_temp` |
| Soil Humidity |  | `weather_sources.soil_moisture` |
| Water Temperature |  | `weather_sources.water_temp` |
| Water TDS |  | `weather_sources.water_tds` |
| Water Level |  | `weather_sources.water_level` |
| PM 2.5 |  | `weather_sources.pm25` |
| PM 10 |  | `weather_sources.pm10` |
| Co2 |  | `weather_sources.co2` |
| CH2O |  | `weather_sources.ch2o` |
| TVOC |  | `weather_sources.tvoc` |
| UV |  | `weather_sources.uv` |
| SOUND |  | `weather_sources.sound` |
| VBAT |  | `weather_sources.battery_volt` |
| IBAT |  | `weather_sources.battery_current` |
| VSOLAR |  | `weather_sources.solar_volt` |

## DIGI

### [DIGI] Digital Repeater Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `digi.enable` |
| Auto Enable |  | `digi.backup` |
| Station Callsign |  | `digi.callsign` |
| Station SSID |  | `digi.ssid` |
| Station Symbol: Table, Symbol | Station Symbol | `digi_beacon.symbol` |
| PATH |  | `digi_beacon.path` |
| Text Comment |  | `digi_beacon.comment` |
| Text Status |  | `digi_beacon.status` |
| Text Status: Interval | Text Status Interval | `digi_beacon.status_interval` |
| Repeat Delay |  | `digi.repeat_delay` |
| Time Stamp |  | `digi_beacon.timestamp` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Beacon |  | `digi_beacon.beacon` |
| Interval |  | `digi_beacon.interval` |
| Location: Fix, GPS | Location | `digi_beacon.use_gnss` |
| TX Channel: RF, RF1 | RF1 | `digi_beacon.via_rf` |
| TX Channel: RF2 | RF2 | `digi_beacon.via_rf2` |
| TX Channel: Internet | Internet | `digi_beacon.via_inet` |
| Latitude |  | `digi_beacon.latitude` |
| Longitude |  | `digi_beacon.longitude` |
| Altitude |  | `digi_beacon.altitude` |

### PHG

| Old label | Now | Setting |
|---|---|---|
| Radio TX Power, Antenna Gain, Height, Antenna/Direction | ตัวเลือกเดิม ซึ่งเติมค่าลงใน PHG Text | - |
| PHG Text |  | `digi_beacon.phg` |

### Filter repeater

| Old label | Now | Setting |
|---|---|---|
| Message |  | `digi_filter.pass_message` |
| Status |  | `digi_filter.pass_status` |
| Telemetry |  | `digi_filter.pass_telemetry` |
| Weather |  | `digi_filter.pass_weather` |
| Object |  | `digi_filter.pass_object` |
| Item |  | `digi_filter.pass_item` |
| Query |  | `digi_filter.pass_query` |
| Buoy |  | `digi_filter.pass_buoy` |
| Position |  | `digi_filter.pass_position` |
| (new) | Mic-E | `digi_filter.pass_mice` |
| (new) | Third party | `digi_filter.pass_thirdparty` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `digi_beacon.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `digi_channel.sensor` |
| Name |  | `digi_channel.name` |
| Unit |  | `digi_channel.unit` |
| Precision |  | `digi_channel.precision` |
| EQNS a | a | `digi_channel.factor_a` |
| EQNS b | b | `digi_channel.factor_b` |
| EQNS c | c | `digi_channel.factor_c` |
| (new) | Factor | `digi_channel.factor` |
| Offset |  | `digi_channel.offset` |

## TRACKER

### [TRACKER] Tracker Position Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `tracker.enable` |
| Station Callsign |  | `tracker.callsign` |
| Station SSID |  | `tracker.ssid` |
| Item/Obj Name |  | `tracker.object` |
| PATH |  | `tracker.path` |
| Text Comment |  | `tracker.comment` |
| Text Status |  | `tracker.status` |
| Text Status: Interval | Text Status Interval | `tracker.status_interval` |
| Smart Beacon |  | `tracker_position.smart` |
| Compress |  | `tracker.compress` |
| Mic-E Type |  | `tracker.mice_type` |
| Time Stamp |  | `tracker.timestamp` |
| TX Channel: RF, RF1 | RF1 | `tracker.via_rf` |
| TX Channel: RF2 | RF2 | `tracker.via_rf2` |
| TX Channel: Internet | Internet | `tracker.via_inet` |
| Option: Telemetry | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ interval ใต้ Telemetry เป็นตัวเปิด telemetry | - |
| Option: Altutude | Altitude | `tracker.send_altitude` |
| RSSI Request |  | `tracker.ask_rssi` |
| SNR Request |  | `tracker.ask_snr` |
| Frequency Error Request |  | `tracker.ask_freq_error` |

### POSITION

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `tracker_position.interval` |
| Location: Fix, GPS | Location | `tracker_position.use_gnss` |
| Symbol Icon: Table, Symbol | Symbol Icon | `tracker_position.symbol` |
| Latitude |  | `tracker_position.latitude` |
| Longitude |  | `tracker_position.longitude` |
| Altitude |  | `tracker_position.altitude` |

### Smart beacon configuration

| Old label | Now | Setting |
|---|---|---|
| Move Symbol: Table, Symbol | Move Symbol | `tracker_position.symbol_moving` |
| Stop Symbol: Table, Symbol | Stop Symbol | `tracker_position.symbol_standing` |
| High Speed |  | `tracker_position.fast_speed` |
| Low Speed |  | `tracker_position.slow_speed` |
| Slow Interval |  | `tracker_position.standing_interval` |
| Max Interval |  | `tracker_position.moving_interval` |
| Min Interval |  | `tracker_position.turn_interval` |
| Min Angle |  | `tracker_position.turn_angle` |

### Telemetry (v=0->8280)

| Old label | Now | Setting |
|---|---|---|
| Interval |  | `tracker.telemetry_every` |
| CH A1 to A5: Sensor | Sensor | `tracker_channel.sensor` |
| Name |  | `tracker_channel.name` |
| Unit |  | `tracker_channel.unit` |
| Precision |  | `tracker_channel.precision` |
| EQNS a | a | `tracker_channel.factor_a` |
| EQNS b | b | `tracker_channel.factor_b` |
| EQNS c | c | `tracker_channel.factor_c` |
| (new) | Factor | `tracker_channel.factor` |
| Offset |  | `tracker_channel.offset` |

## TLM

### System Telemetry

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `telemetry.enable` |
| Station Callsign |  | `telemetry.callsign` |
| Station SSID |  | `telemetry.ssid` |
| PATH |  | `telemetry.path` |
| Text Comment |  | `telemetry.comment` |
| Info Interval |  | `telemetry.names_interval` |
| Data Interval |  | `telemetry.interval` |
| TX Channel: RF, RF1 | RF1 | `telemetry.via_rf` |
| TX Channel: RF2 | RF2 | `telemetry.via_rf2` |
| TX Channel: Internet | Internet | `telemetry.via_inet` |

### Channel A1 to A5

| Old label | Now | Setting |
|---|---|---|
| Sensor Type |  | `telemetry_number.counter` |
| Parameter |  | `telemetry_number.name` |
| Unit |  | `telemetry_number.unit` |
| EQNS a | a | `telemetry_number.factor_a` |
| EQNS b | b | `telemetry_number.factor_b` |
| EQNS c | c | `telemetry_number.factor_c` |

### Channel B1 to B8

| Old label | Now | Setting |
|---|---|---|
| Type |  | `telemetry_bit.state` |
| Parameter |  | `telemetry_bit.name` |
| Unit |  | `telemetry_bit.unit` |
| Active: LOW, HIGH | Active | `telemetry_bit.active_high` |

## SENSOR

### Sensor Config: SENSOR#1 to #10

ประเภทเป็นตัวกำหนดหน่วย จึงมี Unit เฉพาะประเภท Other หน่วยของประเภทอื่นแสดงข้าง EQNS

| Old label | Now | Setting |
|---|---|---|
| SENSOR#n: switch | Enable | `sensor.enable` |
| Type |  | `sensor.type` |
| Name |  | `sensor.name` |
| Unit |  | `sensor.unit` |
| PORT |  | `sensor.input` |
| Addr/Reg/GPIO |  | `sensor.address` |
| Sample | Read every | `sensor.sample_time` |
| Average |  | `sensor.average_time` |
| EQNS a | a | `sensor.factor_a` |
| EQNS b | b | `sensor.factor_b` |
| EQNS c | c | `sensor.factor_c` |

## VPN

### Wireguard Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `vpn.enable` |
| Server Address |  | `vpn.server` |
| Server Port |  | `vpn.port` |
| Local Address |  | `vpn.vpn_address` |
| Netmask |  | `vpn.netmask` |
| Gateway |  | `vpn.gateway` |
| Public Server Key |  | `vpn.public_key` |
| Private Client Key |  | `vpn.private_key` |
| - | Preshared Key | `vpn.preshared_key` |
| - | Keepalive | `vpn.keepalive` |
| - | Allowed IPs | `vpn.allowed_ips` |
| - | MTU | `vpn.mtu` |

สิ่งใหม่ในหน้านี้: สถานะของ tunnel พร้อมปุ่ม Reconnect และตัวเลือก Setup (.conf file, Free service, Manual) ช่องค่าทั้งหมด
ใต้ Enable พับอยู่ใน Manual fields ไฟล์ .conf ถูกอ่านในเบราว์เซอร์และบันทึกด้วยปุ่ม Save and restart

### Helper: Free VPN Wireguard for Web Service

| Old label | Now | Setting |
|---|---|---|
| New Register | ปุ่มเดิม | - |
| Your External by AMPR URL, Fast Direct URL | link ทั้งสองอยู่เหนือปุ่ม | - |

## MQTT

### MQTT Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `mqtt.enable` |
| Server Address |  | `mqtt.server` |
| Server Port |  | `mqtt.port` |
| User |  | `mqtt.user` |
| Password |  | `mqtt.password` |
| Topic |  | `mqtt_topics.topic` |
| Topic Flag: TNC | TNC | `mqtt_topics.mqtt_packets` |
| Topic Flag: Weather | Weather | `mqtt_topics.mqtt_weather` |
| Topic Flag: Status, Telemetry, Sensor | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |
| Subscription |  | `mqtt_topics.subscribe` |
| Subscription Flag: AT-Command, TNC, Message | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |

## WiFi

### WiFi Access Point

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `wifi_own.enable` |
| WiFi AP SSID |  | `wifi_own.network` |
| WiFi AP PASSWORD |  | `wifi_own.wifi_password` |

### WiFi Multi Station

| Old label | Now | Setting |
|---|---|---|
| WiFi STA Enable |  | `wifi.enable` |
| WiFi RF Power |  | `wifi.wifi_power` |
| Station #1 to #5: Enable | Enable | `wifi_station.enable` |
| WiFi SSID |  | `wifi_station.network` |
| WiFi PASSWORD |  | `wifi_station.wifi_password` |

### Bluetooth Master (BLE)

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `bluetooth.enable` |
| NAME |  | `bluetooth.bt_name` |
| PIN |  | `bluetooth.bt_pin` |
| RF Power |  | `bluetooth.bt_power` |
| UUID |  | `bluetooth.bt_service` |
| UUID RX |  | `bluetooth.bt_receive` |
| UUID TX |  | `bluetooth.bt_send` |
| MODE |  | `bluetooth.bt_mode` |

## MOD

### Board Wiring

มีเฉพาะบอร์ดที่รู้การต่อสาย

| Old label | Now | Setting |
|---|---|---|
| (new) | Custom wiring | `wiring.custom_wiring` |

### UART0, UART1 (and UART2) Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `uart.enable` |
| RX GPIO |  | `uart.rx_pin` |
| TX GPIO |  | `uart.tx_pin` |
| Baudrate |  | `uart.baud_rate` |
| RTS/DE GPIO | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |

### 1-Wire Bus Modify

| Old label | Now | Setting |
|---|---|---|
| Enable, GPIO | เอาออกแล้ว: firmware ยังไม่มี driver สำหรับสิ่งนี้ | - |

### RF GPIO Modify

| Old label | Now | Setting |
|---|---|---|
| RX ANTENNA |  | `radio_pins.rx_switch_pin` |
| TX ANTENNA |  | `radio_pins.tx_switch_pin` |
| RESET GPIO |  | `radio_pins.reset_pin` |
| NSS/CS GPIO |  | `radio_pins.cs_pin` |
| Active LOW, HIGH of these four | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |
| IRQ/DIO1 GPIO |  | `radio_pins.irq_pin` |
| BUSY/DIO0 GPIO |  | `radio_pins.busy_pin` |
| SCLK GPIO |  | `radio_pins.sclk_pin` |
| MISO GPIO |  | `radio_pins.miso_pin` |
| MOSI GPIO |  | `radio_pins.mosi_pin` |

### RF2 GPIO Modify

| Old label | Now | Setting |
|---|---|---|
| RX ANTENNA |  | `radio2_pins.rx_switch_pin` |
| TX ANTENNA |  | `radio2_pins.tx_switch_pin` |
| RESET GPIO |  | `radio2_pins.reset_pin` |
| NSS/CS GPIO |  | `radio2_pins.cs_pin` |
| Active LOW, HIGH of these four | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |
| IRQ/DIO1 GPIO |  | `radio2_pins.irq_pin` |
| BUSY/DIO0 GPIO |  | `radio2_pins.busy_pin` |
| SCLK, MISO, MOSI GPIO | เอาออกแล้ว: วิทยุ 2 ใช้ขาของวิทยุ 1 | - |

### I2C_0(OLED) and I2C_1 Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `i2c.enable` |
| SDA GPIO |  | `i2c.sda_pin` |
| SCL GPIO |  | `i2c.scl_pin` |
| Frequency |  | `i2c.clock` |

### Counter_0 and Counter_1 Modify

| Old label | Now | Setting |
|---|---|---|
| Enable, INPUT GPIO, Active | เอาออกแล้ว: ไม่มีอะไรอ่านค่านี้ | - |

### GNSS Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `gnss.enable` |
| PORT |  | `gnss.gnss_port` |
| AT Command |  | `gnss.gnss_command` |
| TCP Host |  | `gnss.server` |
| TCP Port |  | `gnss.port` |

### MODBUS Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `modbus.enable` |
| PORT |  | `modbus.uart` |
| Address |  | `modbus.modbus_address` |
| DE |  | `modbus.de_pin` |

### External TNC Modify

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `tnc.enable` |
| PORT |  | `tnc.uart_or_usb` |
| MODE |  | `tnc.protocol` |

### AT-COMMAND CHANNEL

| Old label | Now | Setting |
|---|---|---|
| MQTT |  | `commands.by_mqtt` |
| MESSAGE | อยู่ที่หน้า "Signed commands" ซึ่งมี link ที่นี่ | - |
| BLUETOOTH |  | `commands.by_bluetooth` |
| UART PORT |  | `commands.uart_or_usb` |

### PPP Over Serial (GSM/4G-LTE)

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `modem.enable` |
| GNSS |  | `modem.modem_gnss` |
| NAPT |  | `modem.share` |
| APN |  | `modem.apn` |
| PIN |  | `modem.sim_pin` |
| RX GPIO |  | `modem.rx_pin` |
| TX GPIO |  | `modem.tx_pin` |
| RESET GPIO |  | `modem.reset_pin` |
| Active: LOW, HIGH | Active | `modem.reset_high` |
| RESET DELAY |  | `modem.reset_time` |
| PORT |  | `modem.modem_uart` |
| Baudrate |  | `modem.baud_rate` |

## System

### System Setting

| Old label | Now | Setting |
|---|---|---|
| Host Name |  | `device.host_name` |
| LOCAL DATE/TIME, Time Update | ปุ่มตั้งนาฬิกาตามเวลาของเบราว์เซอร์ จึงไม่ต้องพิมพ์เวลา | - |
| NTP Host |  | `clock.ntp_server` |
| Auto REBOOT |  | `device.restart_every` |
| Time Zone |  | `clock.time_zone` |
| SYSTEM CONTROL: REBOOT, Factory Reset, Load Default | ปุ่มเดิม ตอนนี้ Factory Reset บันทึกและ restart ด้วย | - |

### Web Authentication

| Old label | Now | Setting |
|---|---|---|
| Web USER |  | `web_login.web_user` |
| Web PASSWORD |  | `web_login.web_password` |
| - | Language | `web.language` |

### Power Save Mode

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `power.enable` |
| PWR GPIO |  | `power.power_pin` |
| Output Active: LOW, HIGH | Output Active | `power.power_high` |
| Sleep Interval |  | `power.sleep_time` |
| StandBy Delay |  | `power.standby_delay` |
| Power Mode |  | `power.power_mode` |
| Event Activate: Tracker | Tracker | `wait.wait_tracker` |
| Telemetry |  | `wait.wait_telemetry` |
| Weather |  | `wait.wait_weather` |
| IGate |  | `wait.wait_igate` |
| Digi |  | `wait.wait_digi` |
| WiFi |  | `wait.wait_wifi` |
| Status, Query | เอาออกแล้ว: ไม่มีอะไรจบสองค่านี้ อุปกรณ์จึงจะไม่เคยหลับ | - |

### Syslog

| Old label | Now | Setting |
|---|---|---|
| - | Enable | `syslog.enable` |
| - | Server Address | `syslog.server` |
| - | Server Port | `syslog.port` |
| - | Level | `syslog.level` |
| - | Logging page | `syslog.log_page` |

### Log File

| Old label | Now | Setting |
|---|---|---|
| Activate: Tracker | Tracker | `log.log_tracker` |
| IGate |  | `log.log_igate` |
| DIGI |  | `log.log_digi` |
| Weather |  | `log.log_weather` |
| Save to flash |  | `log.log_flash` |

### PATH USER Define

| Old label | Now | Setting |
|---|---|---|
| PATH_1 to PATH_4 |  | `own_path.own_path` |

### Display Setting

| Old label | Now | Setting |
|---|---|---|
| OLED/TFT Enable |  | `display.enable` |
| Flip Rotate |  | `display.flip` |
| TX Display |  | `display.show_sent` |
| RX Display |  | `display.show_heard` |
| Head Up |  | `display.head_up` |
| TFT Brightness |  | `display.brightness` |
| Popup Delay |  | `display.popup_time` |
| OLED/TFT Sleep |  | `display.off_after` |
| RX Channel: RF | RF | `display.show_radio` |
| RX Channel: Internet | Internet | `display.show_inet` |
| Filter DX |  | `display.popup_distance` |

### Display Setting: Filter popup display

| Old label | Now | Setting |
|---|---|---|
| Message |  | `display_filter.pass_message` |
| Status |  | `display_filter.pass_status` |
| Telemetry |  | `display_filter.pass_telemetry` |
| Weather |  | `display_filter.pass_weather` |
| Object |  | `display_filter.pass_object` |
| Item |  | `display_filter.pass_item` |
| Query |  | `display_filter.pass_query` |
| Buoy |  | `display_filter.pass_buoy` |
| Position |  | `display_filter.pass_position` |
| (new) | Mic-E | `display_filter.pass_mice` |
| (new) | Third party | `display_filter.pass_thirdparty` |

## System, Signed commands

### (ใหม่)

สวิตช์ MESSAGE เดิมใต้ AT-COMMAND CHANNEL รันคำสั่งของใครก็ได้ที่รู้ callsign
"Run signed commands" มาแทนที่ System และ MOD มี link ไปยังหน้านี้ และหน้านี้ไม่มี tab ของตัวเอง

## DashBoard

### (ใหม่)

หน้านี้แสดงค่าอย่างเดียวและไม่เปลี่ยนอะไร ทุกคนอ่านได้โดยไม่ต้อง login แต่ชื่อ
ของเครือข่ายใต้ WiFi ซึ่งเป็นความลับ แสดงหลัง login เท่านั้น card ของไฟ VPN, PPPoS และ MQTT ก็เช่นกัน
เพราะมี address และหมายเลขของ modem ต้องกดปุ่ม "Show" เพื่อ login ส่วน callsign และค่าอื่นที่ส่งออกอากาศอยู่แล้ว ทุกคนเห็นได้ แถว Status ของ card PPPoS ดูได้โดยไม่ต้อง login


### Top row

| Old label | Now | Setting |
|---|---|---|
| Up Time |  | - |
| RAM(KByte) | ใช้ไป ว่าง และทั้งหมด เดิม: ว่างกับทั้งหมด | - |
| PSRAM(KByte) | ใช้ไป ว่าง และทั้งหมด เดิม: ว่างกับทั้งหมด | - |
| SPIFFS(KByte) | ใช้ไป ว่าง และทั้งหมด เดิม: ใช้ไปกับทั้งหมด | - |
| SD Card(MByte) |  | - |
| CPU(Mhz) |  | - |
| CPU.Temp |  | - |

### Power

เฉพาะบอร์ดที่มี battery

| Old label | Now | Setting |
|---|---|---|
| VBat(V) | แถว sensor ที่ผูกเป็น VBAT ในหน้า WX ใช้แทนค่าที่บอร์ดวัด | - |
| (ใหม่) | IBat(A): แถว sensor ที่ผูกเป็น IBAT ในหน้า WX | - |
| (ใหม่) | Batt(%): fuel gauge ของ AXP2101 | - |
| (ใหม่) | VSolar(V): แถว sensor ที่ผูกเป็น VSOLAR | - |

### Sensors

| Old label | Now | Setting |
|---|---|---|
| (ใหม่) | sensor ที่ใช้อยู่พร้อมค่าล่าสุด โดยไม่รวมแถวที่ Power แสดง | - |

### Modes Enabled

| Old label | Now | Setting |
|---|---|---|
| IGATE |  | - |
| DIGI |  | - |
| WX |  | - |
| TRACKER |  | - |

### Network Status

| Old label | Now | Setting |
|---|---|---|
| APRS-IS | แสดง "RX only" ด้วย หาก server ไม่รับ packet ของ callsign นี้ | - |
| VPN | VPN (connecting) จนกว่า server จะตอบ | - |
| PPPoS |  | - |
| MQTT |  | - |

### STATISTICS

| Old label | Now | Setting |
|---|---|---|
| RADIO RX |  | - |
| PACKET RX |  | - |
| PACKET TX |  | - |
| RF2INET |  | - |
| INET2RF |  | - |
| DIGI |  | - |
| DROP/ERR |  | - |

### GPS Info [View]

| Old label | Now | Setting |
|---|---|---|
| LAT |  | - |
| LON |  | - |
| ALT |  | - |
| SAT |  | - |

### Radio Info, Radio#2 Info

| Old label | Now | Setting |
|---|---|---|
| Frequency |  | - |
| Modem, Modem Mode | Modem | - |
| BW, Band Width | BW | - |
| SF/CR |  | - |
| Baud Rate |  | - |
| TX Power | TX Power (internal PA) | - |
| RX Gain |  | - |
| Fan |  | - |
| - | RX airtime (60 min) | - |
| - | CRC error | - |

### APRS-IS SERVER

| Old label | Now | Setting |
|---|---|---|
| HOST |  | - |
| PORT |  | - |

### WiFi

| Old label | Now | Setting |
|---|---|---|
| MODE |  | - |
| SSID | อยู่หลังปุ่ม "Show" | - |
| RSSI |  | - |

### Bluetooth

| Old label | Now | Setting |
|---|---|---|
| Master |  | - |
| NAME |  | - |
| MODE |  | - |

### LAST HEARD [RAW]

| Old label | Now | Setting |
|---|---|---|
| Time | เวลาของอุปกรณ์ เหมือนเดิม | - |
| ICON |  | - |
| Callsign |  | - |
| VIA LAST PATH |  | - |
| DX |  | - |
| PACKET |  | - |
| RSSI | RSSI (dBm) | - |
| - | SNR (dB) | - |
| FreqErr | FreqErr (Hz) | - |
| - | Airtime (s) | - |
| Page of a station (opened by Callsign) | หน้าต่างบนหน้าเดียวกัน สถานีที่รับได้ทางวิทยุจะมี airtime, coding rate, สถิติสัญญาณด้วย บนโทรศัพท์มี path, packet, frequency error และ airtime ซึ่งตารางไม่ได้แสดง | - |

## MSG

### Message Configuration

| Old label | Now | Setting |
|---|---|---|
| Enable |  | `message.enable` |
| My Callsign |  | `message.message_call` |
| TX Channel: RF, RF1 | RF1 | `message.via_rf` |
| TX Channel: RF2 | RF2 | `message.via_rf2` |
| TX Channel: Internet | Internet | `message.via_inet` |
| Encryption |  | `message.encrypt` |
| AES Key |  | `message.aes_key` |
| Send Retry |  | `message.retries` |
| Send Timeout |  | `message.ack_timeout` |
| PATH |  | `message.path` |

### CHAT MESSAGE

ตารางและสีเหมือนเดิม ข้อความเก่าสุดอยู่ก่อน อยู่เหนือค่าตั้ง ข้อความที่รับได้แสดงหมายเลขตามที่
ผู้ส่งเขียน รวมถึงตัวอักษร TO, MSG และ Send อยู่ใต้ตาราง มีคำแนะนำปรากฏเมื่อข้อความยาว
เกิน 67 byte บนอากาศ เพราะวิทยุอื่นอาจตัดข้อความ อุปกรณ์ยังส่งได้สูงสุด 255


## File

### Total space, Used space, Listing directory

พื้นที่แสดงอยู่เหนือรายการไฟล์

### RAM LOG

| Old label | Now | Setting |
|---|---|---|
| RAM LOG, ROWS, OLDEST, NEWEST |  | - |
| VIEW |  | - |
| DOWNLOAD |  | - |
| CLEAR RAM LOG |  | - |

### SD Card (boards with a slot)

| Old label | Now | Setting |
|---|---|---|
| Type, Size |  | - |
| SD FILE NAME, SIZE(Byte), DATE TIME | ตารางเดียวกับไฟล์ใน flash | - |
| DELETE |  | - |
| DOWNLOAD | กลับมาใช้ได้: ปุ่มเดิมไม่มี address ในอุปกรณ์ | - |

### Files

| Old label | Now | Setting |
|---|---|---|
| DIRECTORY | ชื่อของ directory ลงท้ายด้วย / ไฟล์ทุกไฟล์อยู่ใน directory แรก | - |
| FILE NAME |  | - |
| SIZE(Byte) |  | - |
| DATE TIME |  | - |
| DELETE | ถามก่อน | - |
| DOWNLOAD | บนโทรศัพท์: กดที่ชื่อ | - |

### UPLOAD FILE

| Old label | Now | Setting |
|---|---|---|
| File |  | - |
| UPLOAD |  | - |

## About

### System Information

| Old label | Now | Setting |
|---|---|---|
| Hardware Version |  | - |
| Firmware Version |  | - |
| RF Module |  | - |
| ESP32 Model |  | - |
| Revision |  | - |
| Chip ID |  | - |
| Flash |  | - |
| - | PSRAM in Chip (eFuse). PSRAM ที่อยู่ใน package ของชิป แม้ firmware ไม่ได้ใช้ | - |
| PSRAM | ใช้ไป ว่าง และทั้งหมด เดิม: ว่างกับทั้งหมด | - |
| FILE SYSTEM | ใช้ไป ว่าง และทั้งหมด เดิม: ใช้ไปกับทั้งหมด | - |
| - | Last Restart. สาเหตุที่เครื่องเริ่มทำงาน | - |
| - | Last Crash. task, build และ address ของ crash ครั้งล่าสุด | - |

### Developer/Support Information

| Old label | Now | Setting |
|---|---|---|
| Author |  | - |
| Callsign |  | - |
| Country |  | - |
| Github |  | - |
| Youtube |  | - |
| Facebook |  | - |
| Chat |  | - |
| Sponsors |  | - |
| Donate |  | - |

### WiFi Status

| Old label | Now | Setting |
|---|---|---|
| Mode |  | - |
| MAC |  | - |
| Channel |  | - |
| TX Power |  | - |
| SSID |  | - |
| Local IP |  | - |
| Gateway IP |  | - |
| DNS |  | - |

### PPPoS Status (boards with a modem)

| Old label | Now | Setting |
|---|---|---|
| Manufacturer |  | - |
| Model |  | - |
| IMEI |  | - |
| IMSI |  | - |
| Operator |  | - |
| RSSI |  | - |
| IP |  | - |
| Gateway |  | - |

### Manual Firmware Update

| Old label | Now | Setting |
|---|---|---|
| File |  | - |
| Progress | แถบใต้ไฟล์ | - |
| Support Firmware |  | - |
| Firmware UpLoad | ถามก่อน หน้าเว็บบอกเมื่ออุปกรณ์กลับมา หรือบอกว่าทำไมไฟล์ถูกปฏิเสธ | - |

### OTA Online Firmware Update

| Old label | Now | Setting |
|---|---|---|
| Firmware File |  | - |
| Current Version |  | - |
| Status | บรรทัดเหนือปุ่ม แสดงสาเหตุของการดาวน์โหลดที่ล้มเหลวด้วย | - |
| Check New Version |  | - |
| Firmware Update |  | - |
