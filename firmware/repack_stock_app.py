#!/usr/bin/env python3
"""Exercise the pinned app's existing ESP32-S3 mappings with offline payloads."""

import argparse
import hashlib
from pathlib import Path
import struct

from inspect_stock_layout import DROM_BASE, IROM_BASE, stock_app


PAGE = 0x10000
OTA_ADDRESS = 0x7F0000
APP_SIZE = 0x7D0000
DROM_END = 0x3C750000  # Preserve the last DROM MMU page in the stock image.
IROM_END = 0x42300000  # The following shared MMU entry belongs to DROM.
SEGMENT_ORDER = (DROM_BASE, 0x3FC9F700, 0x40374000, IROM_BASE, 0x403773D4)


def align(value, boundary):
    return (value + boundary - 1) & -boundary


def checksum(data, initial):
    for byte in data:
        initial ^= byte
    return initial


def read_image(img):
    if len(img) < 24 or img[0] != 0xE9 or struct.unpack_from("<H", img, 12)[0] != 9 or img[23] != 1:
        raise ValueError("Expected an ESP32-S3 application image with an appended SHA-256")
    segments = []
    offset = 24
    value = 0xEF
    for _ in range(img[1]):
        if offset + 8 > len(img):
            raise ValueError("Truncated segment header")
        address, length = struct.unpack_from("<II", img, offset)
        offset += 8
        data = img[offset:offset + length]
        if len(data) != length or length % 4:
            raise ValueError("Invalid segment length")
        segments.append((address, offset, data))
        value = checksum(data, value)
        offset += length
    digest_at = align(offset + 1, 16)
    if digest_at > len(img) or img[digest_at - 1] != value:
        raise ValueError("Invalid image checksum")
    if hashlib.sha256(img[:digest_at]).digest() != img[digest_at:digest_at + 32]:
        raise ValueError("Invalid image digest")
    return segments, digest_at + 32


def append_segment(image, address, contents):
    image.extend(struct.pack("<II", address, len(contents)))
    offset = len(image)
    image.extend(contents)
    return offset


def mapped_range(value, size):
    mask = 0x1FFFFFF
    start = (value & mask) // PAGE
    stop = align((value & mask) + size, PAGE) // PAGE
    return set(range(start, stop))


def repack(app, code, rodata, irom_patches=()):
    segments, image_size = read_image(app)
    if tuple(address for address, _, _ in segments) != SEGMENT_ORDER:
        raise ValueError("Unexpected stock segment layout")
    additions = {IROM_BASE: code, DROM_BASE: rodata}
    limits = {IROM_BASE: IROM_END, DROM_BASE: DROM_END}
    source_irom = bytes(next(data for address, _, data in segments if address == IROM_BASE))
    patched_irom = bytearray(source_irom)
    patched_offsets = set()
    for address, before, after in irom_patches:
        offset = address - IROM_BASE
        changed = set(range(offset, offset + len(before)))
        if (offset < 0 or not before or len(before) != len(after) or
                source_irom[offset:offset + len(before)] != before or
                changed & patched_offsets):
            raise ValueError(f"Unexpected or overlapping stock bytes at {address:#010x}")
        patched_offsets |= changed
        patched_irom[offset:offset + len(before)] = after
    image = bytearray(app[:24])
    locations = {}
    for address, _, data in segments:
        if address in additions:
            if address == IROM_BASE and irom_patches:
                data = bytes(patched_irom)
            start = align(address + len(data), 16)
            extra = additions[address]
            if extra:
                locations[address] = start
                end = align(start + len(extra), 4)
                if end > limits[address]:
                    raise ValueError(f"Payload exceeds the existing mapping at {address:#010x}")
                data += bytes(start - address - len(data)) + extra + bytes(end - start - len(extra))
            # The preceding segments may grow. Match the segment's low address
            # bits by adding an ESP32 image padding segment before it if needed.
            padding = (address - (OTA_ADDRESS + len(image) + 8)) % PAGE
            if padding:
                padding_length = (padding - 8) % PAGE
                append_segment(image, 0, bytes(padding_length))
                image[1] += 1
        append_segment(image, address, data)

    value = 0xEF
    position = 24
    for _ in range(image[1]):
        _, length = struct.unpack_from("<II", image, position)
        position += 8
        value = checksum(memoryview(image)[position:position + length], value)
        position += length
    image.extend(bytes(align(len(image) + 1, 16) - len(image) - 1))
    image.append(value)
    image.extend(hashlib.sha256(image).digest())
    if len(image) > APP_SIZE:
        raise ValueError("Result exceeds the OTA application partition")

    packed, _ = read_image(image)
    active = [(address, offset, data) for address, offset, data in packed if address]
    if tuple(address for address, _, _ in active) != SEGMENT_ORDER:
        raise ValueError("Segment order changed")
    pages = set()
    for (address, offset, packed_data), (_, _, stock_data) in zip(active, segments):
        if address not in additions:
            if packed_data != stock_data:
                raise ValueError(f"Stock RAM segment changed at {address:#010x}")
            continue
        prefix = patched_irom if address == IROM_BASE else stock_data
        if packed_data[:len(prefix)] != prefix:
            raise ValueError(f"Unexpected mapped bytes at {address:#010x}")
        if (OTA_ADDRESS + offset) % PAGE != address % PAGE:
            raise ValueError(f"Unaligned flash mapping at {address:#010x}")
        mapped = mapped_range(address, len(packed_data))
        if pages & mapped:
            raise ValueError("IROM and DROM share an MMU entry")
        pages |= mapped
    if not (locations or irom_patches) and image != app[:image_size]:
        raise ValueError("A round trip did not reproduce the original stock app")
    return image, locations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backup", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--irom", type=Path, help="bytes to append to the code segment")
    parser.add_argument("--drom", type=Path, help="bytes to append to the read-only data segment")
    args = parser.parse_args()
    try:
        expected = stock_app(args.backup.read_bytes())
        image, locations = repack(expected, args.irom.read_bytes() if args.irom else b"",
                                  args.drom.read_bytes() if args.drom else b"")
        with args.output.open("xb") as output:
            output.write(image)
        for segment, location in locations.items():
            print(f"Segment {segment:#010x} payload starts at {location:#010x}")
        print(f"Verified {len(image):#x} image bytes, SHA-256 {hashlib.sha256(image).hexdigest()}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
