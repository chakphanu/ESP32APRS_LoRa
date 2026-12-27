# รูปสัญลักษณ์ APRS

`web/symbols.png` มาจาก [hessu/aprs-symbols](https://github.com/hessu/aprs-symbols) ของ Heikki Hannikainen, OH7LZB commit
`f2286a9cd43eb6ba4501250b4c39fff111e3796c` ใช้ sheet ขนาด 24 px ของตาราง primary และ alternate ต่อกันในแนวตั้ง แล้วลดเหลือ 128 สี
ไม่ได้ใช้ sheet ของ overlay

## ลิขสิทธิ์

รูปแต่ละตัวมีเจ้าของต่างกัน รายการเต็มอยู่ใน [COPYRIGHT.md](https://github.com/hessu/aprs-symbols/blob/f2286a9cd43eb6ba4501250b4c39fff111e3796c/COPYRIGHT.md)
ของ repository นั้น สรุปได้ดังนี้

- รูปที่ OH7LZB ออกแบบเอง: [CC BY-SA 2.0](https://creativecommons.org/licenses/by-sa/2.0/)
- บางรูปเป็น public domain บางรูปใช้สัญญา CC BY หรือ CC BY-SA แบบอื่น
- หลายรูปวาดใหม่จากชุดสัญลักษณ์ APRS เดิม ซึ่ง**ไม่ทราบ**สถานะลิขสิทธิ์
- บางรูปเป็น logo ของ Apple, Microsoft และ Kenwood ซึ่งบริษัทเหล่านั้นเป็นเจ้าของ

## สร้างไฟล์ใหม่

```sh
# in an empty folder, with the files of the commit above; needs Pillow, pngquant and oxipng
python3 - <<'PY'
from PIL import Image
sheet = Image.new("RGBA", (384, 288))
for table in (0, 1):
    sheet.paste(Image.open("aprs-symbols-24-%d.png" % table).convert("RGBA"), (0, 144 * table))
sheet.putdata([p if p[3] else (0, 0, 0, 0) for p in sheet.getdata()])
sheet.save("sheet.png")
PY
pngquant --speed 1 --strip -o symbols.png 128 sheet.png
oxipng -o max --zopfli --strip all symbols.png
```
