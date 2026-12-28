# WireGuard สำหรับ gw.in.th

[English](wireguard-gw.in.th.md)

คู่มือนี้เชื่อมอุปกรณ์เข้ากับ WireGuard hub เช่น gw.in.th เพื่อให้ hub เข้าถึงหน้าเว็บของอุปกรณ์ได้ โดยใช้ไฟล์ `.conf`
มาตรฐานของ wg-quick ส่วน hub เองผู้ดูแลเป็นคนตั้งค่า

## ก่อนเริ่ม

- ขอไฟล์ `.conf` หนึ่งไฟล์สำหรับอุปกรณ์เครื่องนี้จากผู้ดูแล hub ห้ามใช้ไฟล์เดียวกันกับสองเครื่อง
- ไฟล์มี private key ให้เก็บเป็นความลับ ไม่ส่งต่อ และไม่วางไว้ในที่สาธารณะ
- เปลี่ยน web user และ password ที่หน้า **System** ก่อน เพราะ hub ทำให้หน้าเว็บเข้าถึงได้จากภายนอก
- อุปกรณ์ต้องมี Internet และเวลาปัจจุบัน (NTP หรือ GNSS)
- มี tunnel เดียว หากตอนนี้ใช้บริการฟรีอยู่ address สาธารณะของบริการนั้นจะใช้ไม่ได้เมื่อเปลี่ยน server
- เปิดหน้าเว็บจากเครือข่ายของตัวเอง ไม่ใช่ผ่าน VPN เพราะหน้าจะหลุดเมื่อเปลี่ยน VPN และ private key ถูกส่งไปยังอุปกรณ์
  ด้วย HTTP ธรรมดา

## ตั้งค่า

1. บันทึกสำเนาค่าตั้งจากหน้า **File** ไว้เป็นทางย้อนกลับ ไฟล์นี้มี key จึงต้องเก็บเป็นความลับ
2. เปิดหน้า **VPN** แล้วเลือก **.conf file** ที่ **Setup**
3. เลือกไฟล์ ค่าในไฟล์จะถูกเติมลงช่องตั้งค่า ตรวจและแก้ได้ private key กับ preshared key ถูกปิดบังไว้เหมือนการตั้งค่าแบบอื่น
   ไฟล์ที่ไม่มี preshared key จะลบ key เดิมที่เก็บไว้
   **Public Client Key** คือ public key ของ private key ที่ใช้อยู่ ฝั่ง server ต้องมีค่านี้
4. กด **Save and restart** แล้วยืนยัน รอจนหน้าเว็บบอกว่าอุปกรณ์กลับมาแล้ว
5. ดู **State** และ **Last Handshake** หากเป็น `Online` และ handshake ผ่านมาไม่เกินไม่กี่นาที แสดงว่า server ตอบ
6. เปิด address ของอุปกรณ์เครื่องนี้ที่ผู้ดูแล hub ให้มา

## ไฟล์

ค่าทั้งหมดในตัวอย่างเป็นค่าสมมติ

```ini
[Interface]
PrivateKey = <private key of this device, 44 characters>
Address = 10.0.0.2/32

[Peer]
PublicKey = <public key of the server, 44 characters>
PresharedKey = <preshared key, 44 characters>
AllowedIPs = 10.0.0.1/32
Endpoint = vpn.example.com:51820
PersistentKeepalive = 25
```

| บรรทัด | กติกา | ค่าตั้ง |
|---|---|---|
| `PrivateKey` | ต้องมี | Private Client Key |
| `Address` | ต้องมี, IPv4 หนึ่ง address; รายการ IPv6 ถูกตัดออก | Local Address, Netmask |
| `MTU` | ไม่บังคับ, 576 ถึง 1420 byte ค่าที่มากกว่านั้นใช้เป็น 1420 | MTU |
| `PublicKey` | ต้องมี | Public Server Key |
| `PresharedKey` | ไม่บังคับ | Preshared Key |
| `AllowedIPs` | ต้องมี, เครือข่าย IPv4 หนึ่งวง; รายการ IPv6 ถูกตัดออก | Allowed IPs, Gateway |
| `Endpoint` | ต้องมี, ชื่อหรือ IPv4 address พร้อม port; ชื่อยาวไม่เกิน 31 ตัวอักษร | Server Address, Server Port |
| `PersistentKeepalive` | ไม่บังคับ, 0 ถึง 65535 วินาที | Keepalive |

- ไฟล์ `.conf` ไม่มี netmask และ gateway แต่อุปกรณ์ต้องใช้ทั้งสองค่า `Address` ที่เป็น `/32` (หรือไม่ระบุ) จะได้
  netmask `/24` ส่วน gateway คือ address ใน `AllowedIPs` หากเป็น address เดียว (`/32`) มิฉะนั้นใช้ address แรกของ
  เครือข่าย address เดียวใน `AllowedIPs` ที่อยู่นอกเครือข่ายของ `Address` จะถูกปฏิเสธ
- มี `[Peer]` ได้เดียว อันที่สองจะถูกปฏิเสธ
- `DNS`, `ListenPort`, `Table`, `PreUp`, `PostUp`, `PreDown`, `PostDown`, `SaveConfig` และ `FwMark` ไม่ถูกใช้
  คำสั่งจะไม่ถูกรัน อุปกรณ์รับที่ port ของ server บวก 1
- บรรทัดอื่นนอกจากนี้จะถูกปฏิเสธพร้อมเลขบรรทัด

## เมื่อเชื่อมต่อไม่ได้

| State | ความหมาย | สิ่งที่ควรทำ |
|---|---|---|
| Off | ยังไม่ได้เปิด VPN | เปิด Enable แล้ว restart |
| Waiting | ยังไม่มีเครือข่ายหรือเวลาปัจจุบัน | ตรวจ WiFi หรือ modem และ NTP |
| Connecting | server ยังไม่ตอบ | รอหนึ่งนาที |
| Offline | server ไม่ตอบ | ตรวจชื่อ server, port, key และ firewall ต้องให้ UDP ผ่าน หากอยู่หลัง router ให้ตั้ง Keepalive มากกว่า 0 |
| Online แต่ upload ค้าง | packet ขนาดเต็มหายระหว่างทาง พบได้ในเครือข่ายมือถือบางแห่ง | ตั้ง MTU เป็น 1280 แล้ว restart |
| No address | หา address ของชื่อ server ไม่พบ | ตรวจชื่อและ Internet |
| Bad key | มี key ที่ใช้ไม่ได้ | โหลดไฟล์ใหม่ |

- ปุ่ม **Reconnect** สร้าง tunnel ใหม่โดยไม่ต้อง restart
- คำเตือนเรื่องเครือข่ายซ้อนกันหมายความว่า tunnel กับ LAN ใช้ address ชุดเดียวกัน ให้ขอ address อื่นจากผู้ดูแล
  หรือเปลี่ยน LAN
- หน้า **Logging** หรือ syslog server จะแสดงบรรทัดที่ขึ้นต้นด้วย `VPN:`

## ย้อนกลับ

เลือก **Free service** หรือ **Manual** ที่หน้า VPN หรือโหลดไฟล์ค่าตั้งที่บันทึกไว้แล้ว restart สำหรับบริการฟรี ปุ่ม
**New Register** จะล้าง Preshared Key, Keepalive และ Allowed IPs หากต้องการปิด VPN ให้ปิด **Enable**, กด **Apply Change**
แล้ว restart
