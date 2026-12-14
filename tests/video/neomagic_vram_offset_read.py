#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS video-memory source-offset comparison."""

import argparse
from pathlib import Path
import struct


CAPTURE = struct.Struct("<8s10I16B1026H512s")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    second_offsets = {b"NMOFF001": "20h", b"NMOFF003": "30h"}
    if values[0] not in second_offsets:
        raise ValueError("unsupported capture format")
    second_offset = second_offsets[values[0]]
    (bar, initial, baseline_status, start1, start2, final2, remaining2, reserved_status,
     final1, remaining1) = values[1:11]
    (a20, first, second, saved, baseline_ok, started1, source_saved, source_verified,
     reboot, complete1, restored, source_restored, started2, complete2, first_matches,
     source_unchanged) = values[11:27]
    flags = (a20, saved, baseline_ok, started1, source_saved, source_verified, reboot,
             complete1, restored, source_restored, started2, complete2, first_matches,
             source_unchanged)
    if (any(v not in (0, 1) for v in flags) or reserved_status != 0xffffffff or
            any(n != 0xffffffff and n > 65536 for n in (remaining1, remaining2))):
        raise ValueError("invalid capture flags or polling count")
    original, baseline = values[27:283], values[283:539]
    pixels1, pixels2 = values[539:795], values[795:1051]
    xms_before, xms_after = values[1051:1053]
    if baseline_ok and any(pixel != 0xf800 for pixel in baseline):
        raise ValueError("baseline flag disagrees with captured pixels")
    print(f"PCI BAR: {bar:08x}; initial/baseline status: {initial:08x}/{baseline_status:08x}")
    print(f"XMS A20 before/after: {xms_before:04x}/{xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"Saved pixels: {bool(saved)}; baseline verified: {bool(baseline_ok)}; "
          f"source saved/verified: {bool(source_saved)}/{bool(source_verified)}")
    print(f"10h started/completed: {bool(started1)}/{bool(complete1)}; "
          f"status: {start1:08x}/{final1:08x}; polls remaining: {remaining1}; "
          f"matches prior result: {bool(first_matches)}; source unchanged: {bool(source_unchanged)}")
    print(f"{second_offset} started/completed: {bool(started2)}/{bool(complete2)}; "
          f"status: {start2:08x}/{final2:08x}; polls remaining: {remaining2}")
    for label, complete, pixels in (("10h", complete1, pixels1), (second_offset, complete2, pixels2)):
        if complete:
            print(f"{label} destination RGB565 pixels:")
            for row in range(16):
                print(f"  {row:2d}: " + " ".join(f"{p:04x}" for p in pixels[row * 16:(row + 1) * 16]))
    print(f"Pixels/source restored: {bool(restored)}/{bool(source_restored)}; reboot required: {bool(reboot)}")
    if len(original) != 256:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
