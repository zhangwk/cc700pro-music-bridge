#!/usr/bin/env python3
"""Print the ride layout evidence from the pinned CC700 Pro flash backup."""

import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


STOCK_HASH = "261805152eb9716ae6ff83a2773b2e3e45d950e0461867ab1ad63280ff77cfac"
IROM_BASE = 0x42000020
DROM_BASE = 0x3C300020

# Names from the stock diagnostic strings, tied to the function by the
# literal references in the disassembly below.
LABELS = {
    0x3C31E55B: "PageId:%d Dial Layout[%d]:%u",
    0x3C391CC4: "DeleteRideLayout",
    0x3C5E7710: "DynamicRideLayout_Register",
    0x3C5E76F3: "DynamicRideLayout_Unregister",
    0x3C5E76C2: "DynamicRideLayout_Handle",
    0x3C391CD5: "AppendRideLayout",
}

FUNCTIONS = (
    (0x4208A150, 0x4208A183, "DJI registration"),
    (0x4208A184, 0x4208A1B7, "Insta360 registration"),
    (0x4208A1B8, 0x4208A1CC, "Stock registration call sites"),
    (0x420F58D4, 0x420F5A1D, "Registry insertion"),
    (0x420F5A20, 0x420F5A4C, "Page index lookup"),
    (0x420F5C2C, 0x420F5D53, "Append and remove dispatch"),
    (0x4208E3A4, 0x4208E4F5, "Append to stock layout"),
    (0x4208B888, 0x4208B9C9, "Page renderer and stock component bounds"),
    (0x421D08E4, 0x421D0A08, "Stock GATT client event dispatch"),
    (0x421D1928, 0x421D1A8F, "Stock GAP and GATT registration"),
)


def stock_app(flash):
    if len(flash) != 16 * 1024 * 1024:
        raise ValueError("Expected the full 16 MiB flash backup")

    partitions = {}
    for offset in range(0x8000, 0x8C00, 32):
        magic, kind, subtype, address, size = struct.unpack_from("<HBBII", flash, offset)
        if magic != 0x50AA:
            break
        partitions[kind, subtype] = (address, size)

    if partitions.get((1, 0)) != (0xD000, 0x2000):
        raise ValueError("Unexpected OTA metadata partition")
    sequence, state, crc = struct.unpack_from("<I20xII", flash, 0xD000)
    # Espressif computes the sequence CRC with initial value UINT32_MAX.
    if (sequence, state) != (1, 2) or crc != zlib.crc32(flash[0xD000:0xD004], 0xFFFFFFFF):
        raise ValueError("Expected a valid OTA sequence selecting ota_0")
    if flash[0xE000:0xF000] != b"\xff" * 0x1000:
        raise ValueError("Unexpected second OTA record")

    if partitions.get((0, 0x10)) != (0x20000, 0x7D0000):
        raise ValueError("Unexpected ota_0 geometry")
    offset, size = partitions[0, 0x10]
    app = flash[offset:offset + size]
    if hashlib.sha256(app).hexdigest() != STOCK_HASH:
        raise ValueError("Application partition is outside the pinned stock baseline")
    return app


def image_segments(app):
    segments = {}
    offset = 24
    for _ in range(app[1]):
        address, size = struct.unpack_from("<II", app, offset)
        offset += 8
        segments[address] = app[offset:offset + size]
        offset += size
    digest_offset = (offset + 16) & ~15
    if app[digest_offset:digest_offset + 32] != hashlib.sha256(app[:digest_offset]).digest():
        raise ValueError("Application image digest is invalid")
    return segments, digest_offset


def print_evidence(flash, objdump):
    segments, digest_offset = image_segments(stock_app(flash))
    drom = segments[DROM_BASE]
    version = drom[16:48].split(b"\0", 1)[0].decode("ascii")
    print(f"OTA0 SHA-256  {STOCK_HASH}")
    print(f"App version   {version}")
    print(f"Image digest  verified at application offset 0x{digest_offset:x}")
    for address, segment in segments.items():
        print(f"Segment       0x{address:08x} through 0x{address + len(segment) - 1:08x}")
    for address, expected in LABELS.items():
        string = drom[address - DROM_BASE:].split(b"\0", 1)[0].decode("ascii")
        if string != expected:
            raise ValueError(f"Stock label mismatch at 0x{address:08x}")
        print(f"0x{address:08x}    {string}")

    component_table = 0x3C5E86CE - DROM_BASE
    for name, index, expected in (("DJI", 0x414, (0x414, 65, 138)),
                                  ("Insta360", 0x44A, (0x44A, 74, 139))):
        component = struct.unpack_from("<HHH", drom, component_table + 10 * index)
        if component != expected:
            raise ValueError(f"{name} entry mismatch in stock component table")
        print(f"{name:<13} component 0x{component[0]:03x}, view {component[1]}, data type {component[2]}")

    if objdump is None:
        return
    with tempfile.TemporaryDirectory(prefix="cc700-stock-layout-") as directory:
        binary = Path(directory) / "irom.bin"
        binary.write_bytes(segments[IROM_BASE])
        for start, stop, title in FUNCTIONS:
            print(f"\n{title}", flush=True)
            subprocess.run([
                objdump, "-D", "-b", "binary", "-m", "xtensa", f"--adjust-vma={IROM_BASE:#x}",
                f"--start-address={start:#x}", f"--stop-address={stop:#x}", str(binary),
            ], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backup", type=Path, help="full 16 MiB flash backup")
    parser.add_argument("--objdump", help="path to xtensa-esp32s3-elf-objdump")
    args = parser.parse_args()
    try:
        print_evidence(args.backup.read_bytes(), args.objdump)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
