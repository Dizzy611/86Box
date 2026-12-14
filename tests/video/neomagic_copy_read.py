#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS reverse overlapping copy capture."""

import argparse
from pathlib import Path
import struct


FORMATS = {
    b"NMCOPY01": (1, 85, 46, 0, 79),
    b"NMCOP201": (21, 66, 64, 1, 60),
    b"NM43CP01": (21, 70, 730, 1, 43),
    b"NM43W001": (21, 70, 730, 1, 43),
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
        if data[:8] in (b"NM43CP01", b"NM43W001"):
            pitch, copy_y, copy_x, source_offset = 1600, 596, 796, 0x000e9316
            capture_y = 577
            capture_base = capture_y * pitch + x * 2
            for stride in (4, 6, 8, 800, 1600):
                expected = list(expected_seed)
                known = 0
                for row in range(19):
                    for column in range(43):
                        destination = (copy_y - row - capture_y) * columns + (copy_x - column - x)
                        source = source_offset - row * stride - column * 2
                        relative = source - capture_base
                        source_row, source_remainder = divmod(relative, pitch)
                        source_col = source_remainder // 2
                        if relative >= 0 and source_remainder % 2 == 0 and \
                                0 <= source_row < rows and 0 <= source_col < columns:
                            expected[destination] = expected_seed[source_row * columns + source_col]
                            known += 1
                mismatches = sum(result[i] != expected[i] for i in range(len(result))
                                 if (1 <= i // columns <= 19 and
                                     24 <= i % columns <= 66))
                print(f"  Candidate source stride {stride} bytes: {mismatches} mismatches "
                      f"among {known} known source pixels")
            guards = sum(result[row * columns + col] != expected_seed[row * columns + col]
                         for row in range(rows) for col in range(columns)
                         if not (1 <= row <= 19 and 24 <= col <= 66))
            print(f"Changed destination guards: {guards}/{rows * columns - 19 * width}")
        else:
            expected = list(expected_seed)
            for row in range(first_row, rows - first_row):
                start = row * columns + 129 - width - x
                expected[start:start + width] = expected_seed[start - 2:start - 2 + width]
            print(f"Differences from reverse overlapping copy: "
                  f"{sum(a != b for a, b in zip(result, expected))}")
        for row in range(rows):
            print(f"  row {row:2d}: " + " ".join(
                f"{p:04x}" for p in result[row * columns:(row + 1) * columns]))
    print(f"Pixels restored: {bool(restored)}; reboot required: {bool(reboot)}")
    if len(original) != pixels:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
