#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS clipped monochrome capture."""

import argparse
from pathlib import Path
import struct


CAPTURE = struct.Struct("<8s10I12B167H")
SOURCE_ROWS = (0x80, 0x40, 0x20, 0x10, 0x08, 0xf8, 0x00, 0xa8, 0x50, 0xf8, 0x80)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMMONO01":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status, start, *statuses, final, remaining = values[1:11]
    a20, first, second, saved, baseline_ok, started, writes, premature, reboot, complete, restored, reserved = values[11:23]
    original, baseline, pixels = values[23:78], values[78:133], values[133:188]
    xms_before, xms_after = values[188:190]
    if any(v not in (0, 1) for v in
           (a20, saved, baseline_ok, started, premature, reboot, complete, restored)) \
            or writes > 3 or reserved or (remaining != 0xffffffff and remaining > 65536):
        raise ValueError("invalid capture flags or polling count")
    print(f"PCI BAR: {bar:08x}; initial status: {initial:08x}; baseline status: {baseline_status:08x}")
    print(f"XMS A20 query before/after: {xms_before:04x} {xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"Saved: {bool(saved)}; baseline verified: {bool(baseline_ok)}; transfer started: {bool(started)}")
    if started:
        print(f"Start status: {start:08x}; data writes: {writes}; premature idle: {bool(premature)}")
        for i, status in enumerate(statuses[:writes], 1):
            print(f"  Status after write {i}: {status:08x}")
    if complete:
        print(f"Final status: {final:08x}; polls remaining: {remaining}")
        print("Source byte and captured RGB565 pixels by row:")
        for row, source in enumerate(SOURCE_ROWS):
            print(f"  {row:2d} {source:02x}: " + " ".join(f"{p:04x}" for p in pixels[row * 5:(row + 1) * 5]))
    print(f"Original pixels restored and verified: {bool(restored)}; reboot required: {bool(reboot)}")
    if saved:
        print(f"Original pixels: {' '.join(f'{p:04x}' for p in original)}")
        print(f"Baseline pixels: {' '.join(f'{p:04x}' for p in baseline)}")


if __name__ == "__main__":
    main()
