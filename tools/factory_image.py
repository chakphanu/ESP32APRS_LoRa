"""Writes one image for a new board: bootloader, partition table, boot_app0 and the app, each at
the address that the build flashes it to, with 0xFF between them. For the platform that writes no
firmware.factory.bin of its own.

usage: factory_image.py METADATA.json ENV APP.bin OUT.bin
METADATA.json comes from: pio project metadata -e ENV --json-output-path METADATA.json
"""
import json
import pathlib
import struct
import sys

PARTITION_MAGIC = 0x50AA


def app_partition(table):
    """The first app partition of the table, which is the one that a new board starts."""
    for at in range(0, len(table) - 31, 32):
        magic, kind, _, offset, size = struct.unpack_from("<HBBII", table, at)
        if magic != PARTITION_MAGIC:
            break
        if kind == 0:
            return offset, size
    sys.exit("Error: the partition table has no app partition")


def main(metadata, env, app, out):
    images = json.loads(pathlib.Path(metadata).read_text())[env]["extra"]["flash_images"]
    parts = {}
    for image in images:
        offset = int(image["offset"], 16)
        if offset in parts:
            sys.exit(f"Error: duplicate flash offset {offset:#x}")
        parts[offset] = pathlib.Path(image["path"]).read_bytes()
    tables = [data for data in parts.values() if data[:2] == struct.pack("<H", PARTITION_MAGIC)]
    if len(tables) != 1:
        sys.exit("Error: the flash images do not have one partition table")
    offset, capacity = app_partition(tables[0])
    if offset in parts:
        sys.exit(f"Error: duplicate flash offset {offset:#x} at the app partition")
    firmware = pathlib.Path(app).read_bytes()
    if not firmware or len(firmware) > capacity:
        sys.exit(f"Error: app size {len(firmware)} must be between 1 and {capacity} bytes")
    parts[offset] = firmware

    image = bytearray()
    for offset, data in sorted(parts.items()):
        if offset < len(image):
            sys.exit(f"Error: the part at {offset:#x} overlaps the one before it")
        image += b"\xff" * (offset - len(image)) + data
    pathlib.Path(out).write_bytes(image)


if __name__ == "__main__":
    main(*sys.argv[1:])
