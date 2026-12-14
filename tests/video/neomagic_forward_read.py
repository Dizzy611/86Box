#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS forward 1x19 copy capture."""

import argparse
from pathlib import Path
import struct


FORMATS = {
    b"NMFWD001": (21, 5, 64, 1, 1),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) < 8 or data[:8] not in FORMATS:
        raise ValueError("unsupported capture format")
    rows, columns, x, first_row, width = FORMATS[data[:8]]
    pixels = rows * columns
    capture = struct.Struct(f"<8s6I10B{4 * pixels + 2}H")
    if len(data) != capture.size:
        raise ValueError(f"expected {capture.size} bytes, got {len(data)}")
    values = capture.unpack(data)
    bar, initial, baseline_status, start, final, remaining = values[1:7]
    (a20, first, second, saved, baseline_ok, started, seed_ok, reboot,
     complete, restored) = values[7:17]
    if (any(v not in (0, 1) for v in
            (a20, saved, baseline_ok, started, seed_ok, reboot, complete, restored)) or
            (remaining != 0xffffffff and remaining > 65536)):
        raise ValueError("invalid capture flags or polling count")
    original = values[17:17 + pixels]
    baseline = values[17 + pixels:17 + 2 * pixels]
    seeded = values[17 + 2 * pixels:17 + 3 * pixels]
    result = values[17 + 3 * pixels:17 + 4 * pixels]
    xms_before, xms_after = values[17 + 4 * pixels:19 + 4 * pixels]
    if baseline_ok and any(pixel != 0xf800 for pixel in baseline):
        raise ValueError("baseline flag disagrees with captured pixels")
    expected_seed = tuple((0x4a31 + i * 0x2d7) & 0xffff for i in range(pixels))
    if seed_ok and seeded != expected_seed:
        raise ValueError("seed flag disagrees with captured pixels")
    print(f"PCI BAR: {bar:08x}; initial/baseline status: {initial:08x}/{baseline_status:08x}")
    print(f"XMS A20 before/after: {xms_before:04x}/{xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"Pixels saved: {bool(saved)}; baseline/seed verified: {bool(baseline_ok)}/{bool(seed_ok)}")
    print(f"Copy started/completed: {bool(started)}/{bool(complete)}; "
          f"status: {start:08x}/{final:08x}; polls remaining: {remaining}")
    if complete:
        expected = list(expected_seed)
        for row in range(first_row, rows - first_row):
            expected[row * columns + 2] = expected_seed[row * columns]
        print(f"Differences from forward 1x19 copy: "
              f"{sum(a != b for a, b in zip(result, expected))}")
        print(f"Changed guards: {sum(result[i] != seeded[i] for i in range(pixels) if not (1 <= i // columns <= 19 and i % columns == 2))} of 86")
        for row in range(rows):
            print(f"  row {row:2d}: " + " ".join(
                f"{p:04x}" for p in result[row * columns:(row + 1) * columns]))
    print(f"Pixels restored: {bool(restored)}; reboot required: {bool(reboot)}")
    if len(original) != pixels:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
