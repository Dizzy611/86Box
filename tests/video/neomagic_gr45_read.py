#!/usr/bin/env python3
"""Summarize an NM2093 GR45 readback capture."""

import argparse
from pathlib import Path
import struct
import sys


PIXELS = 85
HEADER = struct.Struct(f"<8s6I10B{4 * PIXELS + 2}H")
SAMPLE = struct.Struct("<IIBBB")
LABELS = ("initial", "8-bit control", "16-bit control", "16-bit fill completed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    expected_size = HEADER.size + 1 + len(LABELS) * SAMPLE.size
    if len(data) != expected_size:
        raise ValueError(f"expected {expected_size} bytes, got {len(data)}")
    values = HEADER.unpack_from(data)
    if values[0] != b"NMG45P01":
        raise ValueError("unsupported capture format")
    bar, initial_status, baseline_status, start, final, remaining = values[1:7]
    a20, first, second, saved, baseline_ok, started, seed_ok, reboot, complete, restored = values[7:17]
    flags = (a20, saved, baseline_ok, started, seed_ok, reboot, complete, restored)
    if any(value not in (0, 1) for value in flags):
        raise ValueError("invalid capture flags")
    original = values[17:17 + PIXELS]
    baseline = values[17 + PIXELS:17 + 2 * PIXELS]
    xms_before, xms_after = values[17 + 4 * PIXELS:19 + 4 * PIXELS]
    count = data[HEADER.size]
    if count > len(LABELS):
        raise ValueError("invalid sample count")
    if baseline_ok and any(pixel != 0xf800 for pixel in baseline):
        raise ValueError("baseline flag disagrees with captured pixels")
    if started or complete or (start, final, remaining) != (0xffffffff,) * 3:
        raise ValueError("unexpected copy-test fields")
    print(f"PCI BAR: {bar:08x}; initial/baseline status: {initial_status:08x}/{baseline_status:08x}")
    print(f"XMS A20 before/after: {xms_before:04x}/{xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"Pixels saved: {bool(saved)}; control-only writes unchanged: {bool(seed_ok)}; "
          f"16-bit fill verified: {bool(baseline_ok)}; "
          f"pixels restored: {bool(restored)}; reboot required: {bool(reboot)}")
    for index, label in enumerate(LABELS[:count]):
        status, control, gr40, gr42, gr45 = SAMPLE.unpack_from(
            data, HEADER.size + 1 + index * SAMPLE.size)
        print(f"{label}: MMIO status={status:08x}, control readback={control:08x}, "
              f"GR40={gr40:02x}, GR42={gr42:02x}, GR45={gr45:02x} "
              f"(GR45 low bits={gr45 & 3})")
    if count < len(LABELS):
        print(f"Incomplete: {count}/{len(LABELS)} samples captured.")
    if reboot:
        print("The engine did not become quiescent; reboot before using graphics.")
    if not (a20 and saved and seed_ok and baseline_ok and restored and count == len(LABELS) and not reboot):
        sys.exit(1)
    if len(original) != PIXELS:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
