"""tools/factory_image.py puts the parts of a build at their addresses in one image."""
import json
import pathlib
import struct
import subprocess
import sys
import tempfile

TOOL = pathlib.Path(__file__).resolve().parents[2] / "tools/factory_image.py"


def entry(kind, subtype, offset):
    return struct.pack("<HBBII16sI", 0x50AA, kind, subtype, offset, 0x1000, b"name", 0)


def run(folder, parts, table, app=b"APP" * 100):
    images = []
    for number, (offset, data) in enumerate(parts + [("0x8000", table)]):
        path = folder / f"part{number}.bin"
        path.write_bytes(data)
        images.append({"offset": offset, "path": str(path)})
    (folder / "meta.json").write_text(json.dumps({"board": {"extra": {"flash_images": images}}}))
    (folder / "app.bin").write_bytes(app)
    return subprocess.run([sys.executable, TOOL, folder / "meta.json", "board", folder / "app.bin", folder / "out.bin"],
                          capture_output=True, text=True)


def main():
    boot, second, app = b"\xe9BOOT", b"BOOTAPP0", b"\xe9APP" * 100
    # The data partition comes first, so the app has to be found by its type.
    table = entry(1, 2, 0x9000) + entry(0, 0x10, 0x20000) + entry(0, 0x11, 0x40000) + b"\xff" * 32
    with tempfile.TemporaryDirectory() as made:
        folder = pathlib.Path(made)
        done = run(folder, [("0x1000", boot), ("0xe000", second)], table, app)
        assert done.returncode == 0, done.stderr
        image = (folder / "out.bin").read_bytes()
        assert len(image) == 0x20000 + len(app)
        for offset, data in ((0x1000, boot), (0x8000, table), (0xe000, second), (0x20000, app)):
            assert image[offset:offset + len(data)] == data, hex(offset)
        assert set(image[:0x1000]) == {0xFF} and set(image[0x1000 + len(boot):0x8000]) == {0xFF}

        # Parts that overlap and a table without an app are refused.
        assert run(folder, [("0x7ff0", b"x" * 64)], table).returncode != 0
        assert run(folder, [("0x1000", boot)], entry(1, 2, 0x9000) + b"\xff" * 32).returncode != 0
    print("Factory image passed")


main()
