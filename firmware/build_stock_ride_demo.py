#!/usr/bin/env python3
"""Build the pinned CC700 Pro music page with simulated tracks or Bluedroid."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

from inspect_stock_layout import DROM_BASE, IROM_BASE, stock_app
from repack_stock_app import repack


HERE = Path(__file__).resolve().parent
RENDER_PATCH = 0x4208B88B
RENDER_BEFORE = bytes.fromhex("166229ad028129c9e00800610cc992a00e")
RENDER_AFTER = bytes.fromhex("82a42380881182c8f5408811a008003df0")
RENDER_AFTER_BLUEDROID = bytes.fromhex("82a42380881182c8f6408811a008003df0")
KEY_QUEUE_PATCH = 0x4205A638
KEY_QUEUE_BEFORE = bytes.fromhex("a2c11c10112025defe261a0246d3ff")
KEY_QUEUE_AFTER = bytes.fromhex("82a42380881182c8f7408811a00800")
KEY_QUEUE_ENTRY = 0x422F7000
TIMER_LITERAL = 0x4207E250
TIMER_BEFORE = struct.pack("<I", 0x4208E5A8)
CODE_BASE = 0x422F4D20
RODATA_BASE = 0x3C741760
BLUEDROID_PATCHES = (
    # Grow the existing 560-byte registry by 512 bytes, with a zeroed
    # extension published only after memset has returned the destination.
    (0x420F5868, "a2a230", "a2a430"),
    (0x420F5871, "a907", "3df0"),
    (0x420F58C1, "c2a2300c0b81062be008000c1206e4ff000000",
                 "c2a4300c0b81062be00800a9070c121df03df0"),
)
SCAN_CALLBACK_SLOT = (0x421C4FB0, 0x421D0A08, "stock_music_gap_callback")
CALLBACK_SLOTS = (
    (0x421C4FC0, 0x421D08E4, "stock_music_gatt_callback"),
    (0x4203E54C, 0x421C9D90, "stock_music_sensor_tick"),
)


def idf_includes(database):
    entries = json.loads(database.read_text())
    for entry in entries:
        if Path(entry["file"]).name != "music_bluedroid.c":
            continue
        tokens = iter(shlex.split(entry["command"]))
        directory = Path(entry["directory"])
        flags = []
        for token in tokens:
            if token in ("-I", "-isystem"):
                flags.extend((token, str(directory / next(tokens))))
            elif token.startswith("-I") and len(token) > 2:
                flags.extend(("-I", str(directory / token[2:])))
        return flags
    raise ValueError("Use the compile database from the Bluedroid bench build")


def build(prefix, work, database=None, trace_bluetooth=False, incoming_link=False,
          power_key_controls=False):
    def run(tool, *args, output=False):
        return subprocess.run([prefix + tool, *map(str, args)], cwd=HERE,
                              check=True, capture_output=output, text=output)

    work = Path(work)
    objects = []
    sources = ["stock_music_view.c", "stock_ride_music_demo.c",
               "music_link.c", "stock_ride_music_entry.S"]
    extra_flags = []
    if database:
        sources.append("music_bluedroid.c")
        extra_flags = ["-DCC700_STOCK_BLUEDROID", "-DESP_PLATFORM",
                       "-D_GNU_SOURCE", *idf_includes(database)]
        if trace_bluetooth:
            extra_flags.append("-DCC700_TRACE_BLUETOOTH")
        if incoming_link:
            extra_flags.append("-DCC700_INCOMING_LINK")
        if power_key_controls:
            extra_flags.append("-DCC700_POWER_KEY_CONTROLS")
    for source in sources:
        obj = work / (source + ".o")
        run("gcc", "-Os", "-mlongcalls", "-mabi=windowed", "-ffreestanding",
            "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-Werror",
            *extra_flags, "-c", source, "-o", obj)
        objects.append(obj)
    elf = work / "music-demo.elf"
    link_flags = ["--defsym=music_bluedroid_integration=1"] if database else []
    run("ld", *link_flags, "-L", HERE, "-T", "stock_ride_music.ld", "--gc-sections",
        "-Map", work / "music-demo.map", "-o", elf, *objects)
    symbols = {}
    for line in run("nm", "--defined-only", elf, output=True).stdout.splitlines():
        entries = line.split()
        if len(entries) != 3:
            continue
        address, _, name = entries
        symbols[name] = int(address, 16)
    code, rodata, hook = [], [], []
    parts = [code, rodata, hook]
    for section, part in zip((".text", ".rodata", ".stock_render_patch"), parts):
        path = work / (section[1:] + ".bin")
        run("objcopy", "-O", "binary", "-j", section, elf, path)
        part.append(path.read_bytes())
    code, rodata, hook = (part[0] for part in parts)
    expected_hook = RENDER_AFTER_BLUEDROID if database else RENDER_AFTER
    expected_entry = 0x422F6000 if database else 0x422F5000
    if hook != expected_hook or symbols["stock_render_entry"] != expected_entry:
        raise ValueError("Renderer hook differs from the reviewed instructions")
    timer = symbols["stock_music_ride_timer"]
    if not CODE_BASE <= timer < CODE_BASE + len(code) or timer % 4:
        raise ValueError("Invalid timer entry point")
    patches = [
        (RENDER_PATCH, RENDER_BEFORE, hook),
        (TIMER_LITERAL, TIMER_BEFORE, struct.pack("<I", timer)),
    ]
    if power_key_controls:
        key_patch_path = work / "power-key-patch.bin"
        run("objcopy", "-O", "binary", "-j", ".stock_power_key_patch", elf, key_patch_path)
        key_patch = key_patch_path.read_bytes()
        if key_patch != KEY_QUEUE_AFTER or symbols["stock_power_key_entry"] != KEY_QUEUE_ENTRY:
            raise ValueError("Power key hook differs from the reviewed instructions")
        patches.append((KEY_QUEUE_PATCH, KEY_QUEUE_BEFORE, key_patch))
    if database:
        patches.extend((address, bytes.fromhex(before), bytes.fromhex(after))
                       for address, before, after in BLUEDROID_PATCHES)
        slots = CALLBACK_SLOTS if incoming_link else (*CALLBACK_SLOTS, SCAN_CALLBACK_SLOT)
        for address, before, name in slots:
            callback = symbols[name]
            if not CODE_BASE <= callback < CODE_BASE + len(code) or callback % 4:
                raise ValueError(f"Invalid entry point for {name}")
            patches.append((address, struct.pack("<I", before), struct.pack("<I", callback)))
    return code, rodata, patches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backup", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--tool-prefix", default=os.getenv("XTENSA_PREFIX", "xtensa-esp32s3-elf-"))
    parser.add_argument("--bluedroid", type=Path, metavar="COMPILE_COMMANDS_JSON",
                        help="build an integration image using the Bluedroid bench headers")
    parser.add_argument("--trace-bluetooth", action="store_true",
                        help="record music GATT events in RAM for diagnostics")
    parser.add_argument("--incoming-link", action="store_true",
                        help="attach to the BLE link opened by the Android bridge")
    parser.add_argument("--power-key-controls", action="store_true",
                        help="control music with the power key during a ride")
    args = parser.parse_args()
    if args.trace_bluetooth and not args.bluedroid:
        parser.error("--trace-bluetooth requires --bluedroid")
    if args.incoming_link and not args.bluedroid:
        parser.error("--incoming-link requires --bluedroid")
    if args.power_key_controls and not args.bluedroid:
        parser.error("--power-key-controls requires --bluedroid")
    try:
        app = stock_app(args.backup.read_bytes())
        with tempfile.TemporaryDirectory(prefix="cc700-stock-ride-demo-") as folder:
            payload = build(args.tool_prefix, folder, args.bluedroid,
                            args.trace_bluetooth, args.incoming_link, args.power_key_controls)
            image, starts = repack(app, *payload)
        if starts.get(IROM_BASE) != CODE_BASE:
            raise ValueError("Code payload address mismatch")
        if starts.get(DROM_BASE) != RODATA_BASE:
            raise ValueError("Data payload address mismatch")
        with args.output.open("xb") as output:
            output.write(image)
        mode = "Bluedroid integration" if args.bluedroid else "Simulated ride player"
        print(f"{mode}: {len(payload[0])} bytes of code and {len(payload[1])} bytes of data")
        print(f"Image SHA-256: {hashlib.sha256(image).hexdigest()}")
    except (KeyError, ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
