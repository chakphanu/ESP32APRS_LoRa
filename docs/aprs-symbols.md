# APRS symbol pictures

`web/symbols.png` comes from [hessu/aprs-symbols](https://github.com/hessu/aprs-symbols) by Heikki Hannikainen, OH7LZB, commit
`f2286a9cd43eb6ba4501250b4c39fff111e3796c`. It is the 24 px sheets of the primary and the alternate table, one above the other,
reduced to 128 colors. The overlay sheet is not used.

## Licensing

The pictures have different owners. The full list is in
[COPYRIGHT.md](https://github.com/hessu/aprs-symbols/blob/f2286a9cd43eb6ba4501250b4c39fff111e3796c/COPYRIGHT.md) of that repository. In short:

- Original designs of OH7LZB: [CC BY-SA 2.0](https://creativecommons.org/licenses/by-sa/2.0/).
- Some are in the public domain, others under other CC BY or CC BY-SA licenses.
- Many are redrawn from the old APRS symbol set. Their licensing is **unknown**.
- Some are logos of Apple, Microsoft and Kenwood. Those companies own them.

## Build the file again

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
